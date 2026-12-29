/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * i915's gem/i915_gem_execbuffer.c as it is, and one more way in. Its own way in
 * reads the list of buffers from the memory of a program; R5's shell has the
 * list in the kernel.
 *
 * i915 may make room in a program's addresses by waiting until a job is done.
 * The shell holds the lock of the card then, so here each of those places says
 * "no room" instead, and the shell asks again later.
 */


#include "i915_gem_evict.h"
#include "i915_vma.h"

#include "r5_i915_private.h"


static int
unbind_if_idle(struct i915_vma* place)
{
	return i915_vma_is_active(place) ? -ENOSPC : i915_vma_unbind(place);
}


static int
pin_if_idle(struct i915_vma* place, struct i915_gem_ww_ctx* locks, u64 size,
	u64 alignment, u64 flags)
{
	return i915_vma_pin_ww(place, locks, size, alignment,
		flags | PIN_NONBLOCK);
}


#define i915_vma_unbind(place)	unbind_if_idle(place)
#define i915_vma_pin_ww(place, locks, size, alignment, flags) \
	pin_if_idle(place, locks, size, alignment, flags)
#define i915_gem_evict_vm(places, locks, busy)	({ (void)(busy); -ENOSPC; })

#include "gem/i915_gem_execbuffer.c"

#undef i915_vma_unbind
#undef i915_vma_pin_ww
#undef i915_gem_evict_vm


int
r5_i915_execbuffer(struct drm_device* device, struct drm_file* file,
	struct drm_i915_gem_execbuffer2* job,
	const struct drm_i915_gem_exec_object2* buffers)
{
	const size_t count = job->buffer_count;
	struct drm_i915_gem_exec_object2* list;
	int status;

	if (!check_buffer_count(count))
		return -EINVAL;
	status = i915_gem_check_execbuffer(to_i915(device), job);
	if (status != 0)
		return status;

	/* with the room that i915_gem_execbuffer2_ioctl() leaves */
	list = kvmalloc_array(count + 2, eb_element_size(),
		__GFP_NOWARN | GFP_KERNEL);
	if (list == NULL)
		return -ENOMEM;
	memcpy(list, buffers, count * sizeof(*list));
	status = i915_gem_do_execbuffer(device, file, job, list);
	kvfree(list);
	return status;
}
