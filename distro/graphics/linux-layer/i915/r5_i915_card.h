/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card, a file, a buffer and a fence of r5_core.h, for r5_i915.c and
 * r5_i915_jobs.c.
 */
#ifndef R5_I915_CARD_H
#define R5_I915_CARD_H


#include <linux/dma-fence.h>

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
	struct file* file;
	struct drm_file* drm;
	u32 addresses;			/* i915's number of the address space */
	struct ring_context ring[R5_GPU_RING_MAX];
	struct list_head names;	/* of buffers, under the card's lock */
};

/* the number that a buffer has in one file */
struct name {
	struct list_head ofBuffer;
	struct list_head ofFile;
	struct r5_core_file* file;
	u32 number;
};

struct r5_core_bo {
	struct r5_core_card* card;
	struct drm_i915_gem_object* object;
	struct list_head names;
	u64 lastJob;			/* the last one that lists it */
};

struct r5_core_fence {
	struct dma_fence* fence;
	struct dma_fence_cb callback;
	struct i915_gem_context* context;
	void (*hook)(void* cookie);
	void* cookie;
};


/* r5_i915.c */
int to_answer(int status);
bool try_again(int status);
int name_of(struct r5_core_file* file, struct r5_core_bo* bo, u32* _number);

/* r5_i915_jobs.c */
int i915_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence);
int i915_fence_state(struct r5_core_fence* fence);
void i915_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie);
void i915_fence_put(struct r5_core_fence* fence);


#endif	/* R5_I915_CARD_H */
