/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Two made-up drivers share a buffer. Its lock and fences are Linux's own
 * dma-resv.c, unchanged.
 */


#include <linux/dma-buf.h>
#include <linux/dma-fence.h>
#include <linux/dma-resv.h>
#include <linux/scatterlist.h>
#include <linux/sync_file.h>

#include "test.h"

static struct dma_resv sResv;
static int sPins, sMaps, sAttached, sReleased, sMapped, sTold;
static int sAttachError, sPinError, sMapError, sVmapError;
static struct device sDevice;
static char sMemory[16];


/* #pragma mark - who has the buffer */


static int
exporter_attach(struct dma_buf* buffer, struct dma_buf_attachment* attachment)
{
	if (sAttachError == 0)
		sAttached++;
	return sAttachError;
}


static void
exporter_detach(struct dma_buf* buffer, struct dma_buf_attachment* attachment)
{
	sAttached--;
}


static int
exporter_pin(struct dma_buf_attachment* attachment)
{
	dma_resv_assert_held(attachment->dmabuf->resv);
	if (sPinError == 0)
		sPins++;
	return sPinError;
}


static void
exporter_unpin(struct dma_buf_attachment* attachment)
{
	sPins--;
}


static struct sg_table*
exporter_map(struct dma_buf_attachment* attachment,
	enum dma_data_direction direction)
{
	struct sg_table* table;

	CHECK(!dma_resv_trylock(attachment->dmabuf->resv));
	if (sMapError != 0)
		return sMapError == 1 ? NULL : ERR_PTR(sMapError);
	table = kzalloc(sizeof(struct sg_table), GFP_KERNEL);
	if (table != NULL)
		sMaps++;
	return table;
}


static void
exporter_unmap(struct dma_buf_attachment* attachment, struct sg_table* table,
	enum dma_data_direction direction)
{
	sMaps--;
	kfree(table);
}


static void
exporter_release(struct dma_buf* buffer)
{
	CHECK(sAttached == 0 && sPins == 0 && sMaps == 0);
	sReleased++;
}


static int
exporter_vmap(struct dma_buf* buffer, struct iosys_map* map)
{
	if (sVmapError != 0)
		return sVmapError;
	sMapped++;
	iosys_map_set_vaddr(map, sMemory);
	return 0;
}


static void
exporter_vunmap(struct dma_buf* buffer, struct iosys_map* map)
{
	sMapped--;
}


/* one whose buffers move, and one whose buffers do not */
static const struct dma_buf_ops kMoving = {
	.attach = exporter_attach,
	.detach = exporter_detach,
	.pin = exporter_pin,
	.unpin = exporter_unpin,
	.map_dma_buf = exporter_map,
	.unmap_dma_buf = exporter_unmap,
	.release = exporter_release,
	.vmap = exporter_vmap,
	.vunmap = exporter_vunmap,
};
static const struct dma_buf_ops kStill = {
	.map_dma_buf = exporter_map,
	.unmap_dma_buf = exporter_unmap,
	.release = exporter_release,
};


static struct dma_buf*
export(const struct dma_buf_ops* ops, struct dma_resv* resv)
{
	DEFINE_DMA_BUF_EXPORT_INFO(info);

	info.ops = ops;
	info.size = 3 * PAGE_SIZE;
	info.flags = O_RDWR;
	info.priv = sMemory;
	info.resv = resv;
	return dma_buf_export(&info);
}


/* #pragma mark - who uses it */


static void
importer_told(struct dma_buf_attachment* attachment)
{
	CHECK(attachment->importer_priv == &sTold);
	sTold++;
}


static const struct dma_buf_attach_ops kImporter = {
	.allow_peer2peer = true,
	.invalidate_mappings = importer_told,
};


/* #pragma mark - fences */


static const char*
fence_name(struct dma_fence* fence)
{
	return "share";
}


static const struct dma_fence_ops kFence = {
	.get_driver_name = fence_name,
	.get_timeline_name = fence_name,
};
static DEFINE_SPINLOCK(sFenceLock);


static struct dma_fence*
add_fence(struct dma_resv* resv, enum dma_resv_usage usage)
{
	struct dma_fence* fence = kzalloc(sizeof(struct dma_fence), GFP_KERNEL);

	dma_fence_init(fence, &kFence, &sFenceLock, dma_fence_context_alloc(1), 1);
	dma_resv_lock(resv, NULL);
	CHECK(dma_resv_reserve_fences(resv, 1) == 0);
	dma_resv_add_fence(resv, fence, usage);
	dma_resv_unlock(resv);
	return fence;
}


static int
signal_later(void* fence)
{
	msleep(30);
	dma_fence_signal(fence);
	return 0;
}


static struct task_struct*
start_signal(struct dma_fence* fence)
{
	struct task_struct* task = kthread_create(signal_later, fence, "signal");

	wake_up_process(task);
	return task;
}


static void
finish_signal(struct task_struct* task, struct dma_fence* fence)
{
	kthread_stop(task);
	dma_fence_put(fence);
}


/* #pragma mark - tests */


static struct dma_buf* sNumbered;
static int sNumber;


static void
share_numbers(void)
{
	struct file* other;
	int number;

	sNumber = dma_buf_fd(sNumbered, O_CLOEXEC);
	CHECK(sNumber > 0 && dma_buf_get(sNumber) == sNumbered);
	CHECK(file_count(sNumbered->file) == 2);
	dma_buf_put(sNumbered);
	CHECK(dma_buf_get(sNumber + 100) == ERR_PTR(-EBADF));

	other = shmem_file_setup("other", 1, EMPTY_VMA_FLAGS);
	number = get_unused_fd_flags(0);
	fd_install(number, other);
	CHECK(dma_buf_get(number) == ERR_PTR(-EINVAL));
	CHECK(file_count(other) == 1 && close_fd(number) == 0);
}


static void
share_stranger(void)
{
	CHECK(dma_buf_get(sNumber) == ERR_PTR(-EBADF));
}


static void
test_moving(void)
{
	struct dma_buf* buffer = export(&kMoving, &sResv);
	struct dma_buf_attachment* plain;
	struct dma_buf_attachment* told;
	struct dma_fence* fence;
	struct sg_table* table;
	struct sg_table* second;
	struct task_struct* task;
	struct iosys_map map, again;

	CHECK(!IS_ERR(buffer) && buffer->resv == &sResv);
	CHECK(dma_buf_is_dynamic(buffer));
	CHECK(i_size_read(file_inode(buffer->file)) == 3 * PAGE_SIZE);

	sAttachError = -EOPNOTSUPP;
	CHECK(dma_buf_attach(buffer, &sDevice) == ERR_PTR(-EOPNOTSUPP));
	sAttachError = 0;
	CHECK(list_empty(&buffer->attachments));

	plain = dma_buf_attach(buffer, &sDevice);
	told = dma_buf_dynamic_attach(buffer, &sDevice, &kImporter, &sTold);
	CHECK(!IS_ERR(plain) && !IS_ERR(told) && sAttached == 2);
	CHECK(!plain->peer2peer && told->peer2peer);

	/* the one that is not told holds the buffer in place */
	table = dma_buf_map_attachment_unlocked(plain, DMA_BIDIRECTIONAL);
	CHECK(!IS_ERR(table) && sPins == 1 && sMaps == 1);
	second = dma_buf_map_attachment_unlocked(told, DMA_BIDIRECTIONAL);
	CHECK(!IS_ERR(second) && sPins == 1 && sMaps == 2);
	dma_resv_lock(buffer->resv, NULL);
	dma_buf_invalidate_mappings(buffer);
	CHECK(sTold == 1);
	dma_buf_unmap_attachment(told, second, DMA_BIDIRECTIONAL);
	dma_resv_unlock(buffer->resv);
	CHECK(sPins == 1);
	dma_buf_unmap_attachment_unlocked(plain, table, DMA_BIDIRECTIONAL);
	CHECK(sPins == 0 && sMaps == 0);

	/* what fails leaves nothing behind */
	sPinError = -ENOMEM;
	table = dma_buf_map_attachment_unlocked(plain, DMA_BIDIRECTIONAL);
	CHECK(table == ERR_PTR(-ENOMEM) && sMaps == 0);
	sPinError = 0;
	sMapError = 1;
	table = dma_buf_map_attachment_unlocked(plain, DMA_BIDIRECTIONAL);
	CHECK(table == ERR_PTR(-ENOMEM) && sPins == 0);
	sMapError = -EBUSY;
	table = dma_buf_map_attachment_unlocked(plain, DMA_BIDIRECTIONAL);
	CHECK(table == ERR_PTR(-EBUSY) && sPins == 0);
	sMapError = 0;

	/* the exporter still copies: only the one that is not told waits here */
	fence = add_fence(&sResv, DMA_RESV_USAGE_KERNEL);
	second = dma_buf_map_attachment_unlocked(told, DMA_BIDIRECTIONAL);
	CHECK(!IS_ERR(second) && !dma_fence_is_signaled(fence));
	dma_buf_unmap_attachment_unlocked(told, second, DMA_BIDIRECTIONAL);
	task = start_signal(fence);
	table = dma_buf_map_attachment_unlocked(plain, DMA_BIDIRECTIONAL);
	CHECK(!IS_ERR(table) && dma_fence_is_signaled(fence));
	finish_signal(task, fence);
	dma_buf_unmap_attachment_unlocked(plain, table, DMA_BIDIRECTIONAL);

	/* a job reads the buffer: the CPU may read too, but not write */
	fence = add_fence(&sResv, DMA_RESV_USAGE_READ);
	CHECK(dma_buf_begin_cpu_access(buffer, DMA_FROM_DEVICE) == 0);
	CHECK(!dma_fence_is_signaled(fence));
	task = start_signal(fence);
	CHECK(dma_buf_begin_cpu_access(buffer, DMA_TO_DEVICE) == 0);
	CHECK(dma_fence_is_signaled(fence));
	finish_signal(task, fence);
	CHECK(dma_buf_end_cpu_access(buffer, DMA_TO_DEVICE) == 0);

	/* one mapping for the CPU, however many use it */
	sVmapError = -ENOMEM;
	CHECK(dma_buf_vmap_unlocked(buffer, &map) == -ENOMEM);
	CHECK(iosys_map_is_null(&map));
	sVmapError = 0;
	CHECK(dma_buf_vmap_unlocked(buffer, &map) == 0 && map.vaddr == sMemory);
	CHECK(dma_buf_vmap_unlocked(buffer, &again) == 0 && sMapped == 1);
	CHECK(iosys_map_is_equal(&map, &again));
	dma_buf_vunmap_unlocked(buffer, &map);
	CHECK(sMapped == 1);
	dma_buf_vunmap_unlocked(buffer, &again);
	CHECK(sMapped == 0);

	get_dma_buf(buffer);
	dma_buf_put(buffer);
	dma_buf_detach(buffer, told);
	dma_buf_detach(buffer, plain);
	CHECK(sAttached == 0 && list_empty(&buffer->attachments));
	dma_buf_put(buffer);
	flush_delayed_fput();
	CHECK(sReleased == 1);
}


void
test_share(void)
{
	struct dma_buf* buffer;
	struct dma_buf_attachment* attachment;
	struct dma_fence* fence;
	struct dma_fence* found = NULL;
	struct iosys_map map;
	struct sg_table* table;

	sReleased = 0;
	sTold = 0;
	dma_resv_init(&sResv);
	test_moving();
	dma_resv_fini(&sResv);

	/* without a lock of its own the exporter gets one */
	buffer = export(&kStill, NULL);
	CHECK(!IS_ERR(buffer) && !dma_buf_is_dynamic(buffer));
	CHECK(dma_buf_vmap_unlocked(buffer, &map) == -EINVAL);
	attachment = dma_buf_attach(buffer, &sDevice);
	table = dma_buf_map_attachment_unlocked(attachment, DMA_TO_DEVICE);
	CHECK(!IS_ERR(table) && sPins == 0);
	dma_buf_unmap_attachment_unlocked(attachment, table, DMA_TO_DEVICE);
	dma_buf_detach(buffer, attachment);

	/* what waits on the buffer goes to another driver as one fence */
	fence = add_fence(buffer->resv, DMA_RESV_USAGE_WRITE);
	CHECK(dma_resv_get_singleton(buffer->resv, DMA_RESV_USAGE_WRITE, &found)
		== 0);
	CHECK(found == fence);
	dma_fence_put(found);
	dma_fence_signal(fence);
	dma_fence_put(fence);

	/* and from one program to another, as R5's shell does with a token */
	sNumbered = buffer;
	host_in_team(200, share_numbers);
	host_in_team(201, share_stranger);
	CHECK(sReleased == 1);
	lx_files_team_gone(200);
	flush_delayed_fput();
	CHECK(sReleased == 2);

	host_expect_warnings(1);
	CHECK(export(NULL, NULL) == ERR_PTR(-EINVAL));
}
