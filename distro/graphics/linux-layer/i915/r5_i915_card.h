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


/* what a ring of the shell is for i915 */
struct ring {
	u64 flags;				/* of a job: which engine */
	u16 engineClass;		/* R5_GPU_INTEL_ENGINE_* */
	u16 instance;
};

struct r5_core_card {
	struct pci_dev* pci;
	struct drm_i915_private* i915;
	const struct pci_driver* driver;
	r5_gpu_intel_info block;
	struct ring ring[R5_GPU_RING_MAX];
	u32 ringCount;
	/*	The numbers of buffers: open, close and new buffers come without the lock
		of the shell. */
	struct mutex lock;
	/* the jobs that were given to i915, the oldest first; also under "lock" */
	struct list_head jobs;
	struct delayed_work watch;	/* looks how long they run */
	/*	For good: no job goes to i915 any more. Written with both locks. */
	bool resting;
	struct mutex submitting;	/* a job is on its way to i915 */
	/* shows buffers to programs; no job goes through it */
	struct file* viewer;
	u64 submitted;			/* under the shell's lock */
};

/* The jobs of one ring come one after the other; those of two rings do not wait
 * for each other, so each ring has a context of its own. */
struct ring_context {
	struct i915_gem_context* context;
	u32 number;				/* i915's number of it in the file */
};

struct r5_core_file {
	struct r5_core_card* card;
	struct r5_drm_file own;
	u32 addresses;			/* i915's number of the address space */
	struct ring_context ring[R5_GPU_RING_MAX];
};

struct r5_core_bo {
	struct r5_core_card* card;
	struct drm_i915_gem_object* object;
	struct r5_drm_bo own;
	u64 lastJob;			/* the last one that lists it */
	bool isForScreen;		/* no cache keeps what is written */
	bool isOffered;			/* to the screens, r5_drm_screen.h */
};

struct r5_core_fence {
	struct r5_core_card* card;
	struct r5_drm_fence own;
	struct i915_gem_context* context;
	struct list_head link;	/* in "jobs" of the card */
	u64 ranBefore;			/* of its context, when its turn came */
	bool hasTurn;
	bool ranTooLong;		/* the last time that somebody looked */
};


/* r5_i915_jobs.c */
int i915_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence);
int i915_fence_state(struct r5_core_fence* fence);
void i915_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie);
void i915_fence_put(struct r5_core_fence* fence);
void i915_watch_jobs(struct work_struct* work);


#endif	/* R5_I915_CARD_H */
