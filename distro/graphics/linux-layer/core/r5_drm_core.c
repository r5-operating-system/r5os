/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The part of r5_core.h that is the same for every driver of Linux's DRM. The
 * rest is in i915/r5_i915*.c and amdgpu/r5_amdgpu*.c.
 */


#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <linux/delay.h>
#include <linux/file.h>
#include <linux/jiffies.h>
#include <linux/pci.h>

#include "r5_core.h"
#include "r5_drm_core.h"


/* how long a driver may still clean up after a card, in seconds */
#define LAST_WORK	30


int
r5_drm_answer(int status)
{
	switch (status) {
		case 0:
			return R5_CORE_OK;
		case -EAGAIN:
		case -EBUSY:
		case -ENOSPC:
			return R5_CORE_BUSY;
		case -ENOMEM:
			return R5_CORE_NO_MEMORY;
		case -EINVAL:
		case -E2BIG:
			return R5_CORE_BAD_VALUE;
		case -EIO:
			return R5_CORE_LOST;
		case -ENODEV:
		case -EOPNOTSUPP:
			return R5_CORE_NOT_SUPPORTED;
		default:
			return R5_CORE_FAILED;
	}
}


int
r5_drm_start_failed(struct pci_dev* pci, int status)
{
	/* every driver leaves its device here as soon as it has turned the card on */
	return pci_get_drvdata(pci) != NULL
		&& r5_drm_answer(status) == R5_CORE_NOT_SUPPORTED ? -EIO : status;
}


bool
r5_drm_try_again(int status)
{
	if (status != -EINTR && status != -ERESTARTSYS)
		return false;
	if (fatal_signal_pending(current))
		return false;
	usleep_range(50, 100);
	return true;
}


/* #pragma mark - files */


struct file*
r5_drm_open(struct drm_device* device)
{
	static const struct file_operations kNeverOpen = {};
	const struct file_operations* calls = device->driver->fops;
	struct file* file = anon_inode_getfile(device->driver->name, calls, NULL,
		O_RDWR | O_NONBLOCK);
	int status;

	if (IS_ERR(file))
		return file;
	file->f_inode->i_rdev = MKDEV(DRM_MAJOR, device->render->index);
	status = calls->open(file->f_inode, file);
	if (status == 0)
		return file;

	/* it was never open, so it is not closed either */
	file->f_op = &kNeverOpen;
	fput(file);
	return ERR_PTR(status);
}


int
r5_drm_file_open(struct drm_device* device, struct r5_drm_file* file)
{
	INIT_LIST_HEAD(&file->names);
	file->nameCount = 0;
	file->file = r5_drm_open(device);
	if (IS_ERR(file->file))
		return PTR_ERR(file->file);
	file->drm = file->file->private_data;
	return 0;
}


/* #pragma mark - numbers of buffers */


void
r5_drm_forget_file(struct r5_drm_file* file)
{
	struct r5_drm_name* name;
	struct r5_drm_name* next;

	list_for_each_entry_safe(name, next, &file->names, ofFile) {
		list_del(&name->ofBuffer);
		kfree(name);
	}
	INIT_LIST_HEAD(&file->names);
	file->nameCount = 0;
}


void
r5_drm_forget_bo(struct r5_drm_bo* bo)
{
	struct r5_drm_name* name;
	struct r5_drm_name* next;

	list_for_each_entry_safe(name, next, &bo->names, ofBuffer) {
		list_del(&name->ofFile);
		name->file->nameCount--;
		drm_gem_handle_delete(name->file->drm, name->number);
		kfree(name);
	}
	INIT_LIST_HEAD(&bo->names);
}


int
r5_drm_name_of(struct r5_drm_file* file, struct r5_drm_bo* bo, u32* _number)
{
	struct r5_drm_name* name;
	int status;

	list_for_each_entry(name, &bo->names, ofBuffer) {
		if (name->file == file) {
			*_number = name->number;
			return 0;
		}
	}
	name = kzalloc_obj(*name);
	if (name == NULL)
		return -ENOMEM;
	name->file = file;
	status = drm_gem_handle_create(file->drm, bo->object, &name->number);
	if (status != 0) {
		kfree(name);
		return status;
	}
	list_add(&name->ofBuffer, &bo->names);
	list_add(&name->ofFile, &file->names);
	file->nameCount++;
	*_number = name->number;
	return 0;
}


/* #pragma mark - fences */


static void
fence_done(struct dma_fence* unused, struct dma_fence_cb* callback)
{
	struct r5_drm_fence* fence = container_of(callback, struct r5_drm_fence,
		callback);

	fence->hook(fence->cookie);
}


void
r5_drm_fence_hook(struct r5_drm_fence* fence, void (*hook)(void* cookie),
	void* cookie)
{
	fence->hook = hook;
	fence->cookie = cookie;
	if (dma_fence_add_callback(fence->fence, &fence->callback, fence_done)
			!= 0)
		hook(cookie);
}


void
r5_drm_fence_put(struct r5_drm_fence* fence)
{
	if (fence->hook != NULL)
		dma_fence_remove_callback(fence->fence, &fence->callback);
	dma_fence_put(fence->fence);
}


/* #pragma mark - the card */


/*	A job that hung during the start can still be cleaned up by a thread of the
	driver after its start or its stop has returned. The device holds the card until
	that is over. In Linux the driver stays in memory then; R5 takes it away right
	after this, so it waits. */
static void
wait_for_last_work(struct pci_dev* pci)
{
	const unsigned long end = jiffies + LAST_WORK * HZ;

	rcu_barrier();
	while (kref_read(&pci->dev.kobj.kref) != 1) {
		if (time_after(jiffies, end)) {
			dev_err(&pci->dev, "the driver does not let go of the card\n");
			return;
		}
		msleep(1);
	}
}


void
r5_drm_release_card(struct pci_dev* pci)
{
	/* what the driver asked for as long as it has the card goes now */
	devres_release_all(&pci->dev);
	pm_runtime_put_noidle(&pci->dev);
	/* the list of cards keeps it until lx_pci_exit() */
	pci_dev_put(pci);
	wait_for_last_work(pci);
}
