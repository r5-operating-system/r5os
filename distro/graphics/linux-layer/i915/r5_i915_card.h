/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card, a file, a buffer and a fence of r5_core.h, for r5_i915.c and
 * r5_i915_jobs.c.
 */
#ifndef R5_I915_CARD_H
#define R5_I915_CARD_H


#include "r5_drm_core.h"
#include "r5_i915.h"


struct r5_core_card {
	struct pci_dev* pci;
	struct drm_i915_private* i915;
	const struct pci_driver* driver;
	r5_gpu_intel_info block;
	/*	The numbers of buffers: open, close and new buffers come without the lock
		of the shell. */
	struct mutex lock;
	/* shows buffers to programs; no job goes through it */
	struct file* viewer;
	u64 submitted;			/* under the shell's lock */
};

struct r5_core_file {
	struct r5_core_card* card;
	struct r5_drm_file own;
	u32 addresses;			/* i915's number of the address space */
	u32 contextNumber;
	struct i915_gem_context* context;
};

struct r5_core_bo {
	struct r5_core_card* card;
	struct drm_i915_gem_object* object;
	struct r5_drm_bo own;
	u64 lastJob;			/* the last one that lists it */
};

struct r5_core_fence {
	struct r5_drm_fence own;
	struct i915_gem_context* context;
};


/* r5_i915_jobs.c */
int i915_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence);
int i915_fence_state(struct r5_core_fence* fence);
void i915_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie);
void i915_fence_put(struct r5_core_fence* fence);


#endif	/* R5_I915_CARD_H */
