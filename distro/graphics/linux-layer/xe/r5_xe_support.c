/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the layer lacks for xe alone (r5_xe_names.h), and what xe asks of files
 * that R5 leaves out. The settings per card in a folder of Linux (xe_configfs.c) are
 * what xe itself takes when nobody changed anything. The security processor and the
 * flash memory of a card (xe_heci_gsc.c, xe_nvm.c) are for other drivers of Linux,
 * which R5 does not have.
 */



#include <drm/drm_device.h>
#include <drm/drm_dumb_buffers.h>
#include <drm/drm_managed.h>

#include "xe_configfs.h"
#include "xe_heci_gsc.h"
#include "xe_nvm.h"


/* #pragma mark - things that go away with the device */


static void
unmap(void* address)
{
	iounmap(address);
}


static void __iomem*
map_until_the_end(struct device* device, void __iomem* address)
{
	if (address != NULL && devm_add_action_or_reset(device, unmap, address) != 0)
		return NULL;
	return address;
}


void __iomem*
pcim_iomap(struct pci_dev* card, int bar, unsigned long bytes)
{
	return map_until_the_end(&card->dev, ioremap(pci_resource_start(card, bar),
		bytes == 0 ? pci_resource_len(card, bar) : bytes));
}


void __iomem*
devm_ioremap_wc(struct device* device, resource_size_t start,
	resource_size_t bytes)
{
	return map_until_the_end(device, ioremap_wc(start, bytes));
}


void
__drmm_workqueue_release(struct drm_device* device, void* queue)
{
	destroy_workqueue(queue);
}


struct workqueue_struct*
drmm_alloc_ordered_workqueue(struct drm_device* device, const char* format,
	unsigned int flags, ...)
{
	struct workqueue_struct* queue;
	char name[32];
	va_list values;
	int error;

	va_start(values, flags);
	vsnprintf(name, sizeof(name), format, values);
	va_end(values);
	queue = alloc_ordered_workqueue("%s", flags, name);
	if (queue == NULL)
		return ERR_PTR(-ENOMEM);
	error = drmm_add_action_or_reset(device, __drmm_workqueue_release, queue);
	return error != 0 ? ERR_PTR(error) : queue;
}


/* #pragma mark - the rest */


/*	True, and with the lock, for whoever gives the last one back. The lock comes
	before the count can reach 0, so nobody finds the thing in between. */
bool
refcount_dec_and_mutex_lock(refcount_t* count, struct mutex* lock)
{
	int now = atomic_read(&count->refs);

	while (now != 1) {
		if (atomic_try_cmpxchg(&count->refs, &now, now - 1))
			return false;
	}
	mutex_lock(lock);
	if (refcount_dec_and_test(count))
		return true;
	mutex_unlock(lock);
	return false;
}


/*	Memory that the firmware kept for the graphics chip, on cards older than those
	that xe drives in R5: none. */
extern struct resource intel_graphics_stolen_res;
struct resource intel_graphics_stolen_res = { .start = 0, .end = -1 };


int
drm_mode_size_dumb(struct drm_device* device, struct drm_mode_create_dumb* asked,
	unsigned long lineAlign, unsigned long sizeAlign)
{
	return -EOPNOTSUPP;
}


/* #pragma mark - parts of a card for other drivers */


int
xe_heci_gsc_init(struct xe_device* xe)
{
	return 0;
}


void
xe_heci_gsc_irq_handler(struct xe_device* xe, u32 reasons)
{
}


void
xe_heci_csc_irq_handler(struct xe_device* xe, u32 reasons)
{
}


int
xe_nvm_init(struct xe_device* xe)
{
	return 0;
}


/* #pragma mark - settings per card */


int
xe_configfs_init(void)
{
	return 0;
}


void
xe_configfs_exit(void)
{
}


void
xe_configfs_check_device(struct pci_dev* card)
{
}


bool
xe_configfs_get_survivability_mode(struct pci_dev* card)
{
	return false;
}


bool
xe_configfs_primary_gt_allowed(struct pci_dev* card)
{
	return true;
}


bool
xe_configfs_media_gt_allowed(struct pci_dev* card)
{
	return true;
}


u64
xe_configfs_get_engines_allowed(struct pci_dev* card)
{
	return U64_MAX;
}


bool
xe_configfs_get_psmi_enabled(struct pci_dev* card)
{
	return false;
}


bool
xe_configfs_get_enable_multi_queue(struct pci_dev* card)
{
	return true;
}


u32
xe_configfs_get_ctx_restore_mid_bb(struct pci_dev* card,
	enum xe_engine_class kind, const u32** _commands)
{
	return 0;
}


u32
xe_configfs_get_ctx_restore_post_bb(struct pci_dev* card,
	enum xe_engine_class kind, const u32** _commands)
{
	return 0;
}
