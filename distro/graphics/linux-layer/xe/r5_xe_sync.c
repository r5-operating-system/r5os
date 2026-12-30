/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_sync.c as it is, but what a job waits for, and who wants its fence, comes
 * from the shell and not from the memory of a program. No call of a program ends up
 * in here.
 */



#define xe_sync_entry_parse		linux_sync_entry_parse
#define xe_sync_entry_signal	linux_sync_entry_signal

#include "xe_sync.c"

#undef xe_sync_entry_parse
#undef xe_sync_entry_signal


/*	"addr" is the fence to wait for or, with DRM_XE_SYNC_FLAG_SIGNAL, the place
	where the new one goes. */
int xe_sync_entry_parse(struct xe_device* xe, struct xe_file* file,
	struct xe_sync_entry* sync, struct drm_xe_sync* from,
	struct drm_syncobj* unused, u64 number, unsigned int how);
int
xe_sync_entry_parse(struct xe_device* xe, struct xe_file* file,
	struct xe_sync_entry* sync, struct drm_xe_sync* from,
	struct drm_syncobj* unused, u64 number, unsigned int how)
{
	sync->type = DRM_XE_SYNC_TYPE_SYNCOBJ;
	sync->flags = from->flags;
	if ((from->flags & DRM_XE_SYNC_FLAG_SIGNAL) != 0)
		sync->addr = from->addr;
	else
		sync->fence = dma_fence_get((struct dma_fence*)(uintptr_t)from->addr);
	return 0;
}


void xe_sync_entry_signal(struct xe_sync_entry* sync, struct dma_fence* fence);
void
xe_sync_entry_signal(struct xe_sync_entry* sync, struct dma_fence* fence)
{
	struct dma_fence** place = (struct dma_fence**)(uintptr_t)sync->addr;

	if ((sync->flags & DRM_XE_SYNC_FLAG_SIGNAL) == 0)
		return;
	dma_fence_put(*place);
	*place = dma_fence_get(fence);
}
