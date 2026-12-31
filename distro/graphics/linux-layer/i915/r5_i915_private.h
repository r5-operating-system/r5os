/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the files of R5 beside i915 have of each other.
 */
#ifndef R5_I915_PRIVATE_H
#define R5_I915_PRIVATE_H


#include <linux/types.h>

struct drm_device;
struct drm_file;
struct drm_i915_gem_exec_object2;
struct drm_i915_gem_execbuffer2;
struct drm_i915_private;
struct r5_i915_host;


/* r5_i915.c: who has the card, while i915 is on it */
extern const struct r5_i915_host* gR5I915Host;
/* whether i915 gave up the card, or one of its parts */
bool r5_i915_gave_up(struct drm_i915_private* card);

/*	r5_i915_place.c: nothing of the memory that the firmware set apart is for i915,
	between these two */
int r5_i915_leave_stolen(struct drm_i915_private* card);
void r5_i915_return_stolen(void);

/*	r5_i915_execbuffer.c: a job with its list in the kernel's memory. It never
	waits for another job: -EAGAIN and -ENOSPC say that it would have to. */
int r5_i915_execbuffer(struct drm_device* device, struct drm_file* file,
	struct drm_i915_gem_execbuffer2* job,
	const struct drm_i915_gem_exec_object2* buffers);


#endif	/* R5_I915_PRIVATE_H */
