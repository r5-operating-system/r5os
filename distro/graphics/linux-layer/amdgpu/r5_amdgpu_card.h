/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card, a file, a buffer and a fence of r5_core.h, and what the files of R5
 * beside amdgpu have of each other.
 */
#ifndef R5_AMDGPU_CARD_H
#define R5_AMDGPU_CARD_H


#include "r5_amdgpu.h"
#include "r5_drm_core.h"

struct amdgpu_bo_list;
struct amdgpu_device;
struct drm_amdgpu_info;


struct r5_core_card {
	struct pci_dev* pci;
	struct amdgpu_device* amd;
	const struct pci_driver* driver;
	struct r5_amdgpu_host host;
	r5_gpu_amd_info block;
	/* what programs may use, and amdgpu's kind of engine (AMDGPU_HW_IP_*) of each */
	r5_gpu_engine_table engines;
	u32 kind[R5_GPU_RING_MAX];
	u64 videoMemory;
	u64 visibleMemory;		/* the part that the computer sees; 0: all of it */
	/*	The numbers of buffers: open, close and new buffers come without the lock
		of the shell. */
	struct mutex lock;
	/* shows buffers to programs; no job goes through it */
	struct file* viewer;
	bool lost;
};

struct r5_core_file {
	struct r5_core_card* card;
	struct r5_drm_file own;
	u32 context;			/* amdgpu's number of it */
	/* of the last job in that context, for each ring */
	struct dma_fence* last[R5_GPU_RING_MAX];
	/* contexts of before a mistake, until their jobs are done */
	struct list_head old;
	/*	Every buffer that has a number in the file, as amdgpu wants them with a
		job. NULL: to be made. Under the card's lock. */
	struct amdgpu_bo_list* list;
};

struct r5_core_bo {
	struct r5_core_card* card;
	struct r5_drm_bo own;
};

struct r5_core_fence {
	struct r5_drm_fence own;
};


/* r5_amdgpu.c */
int amdgpu_core_lost(struct r5_core_card* card);

/* r5_amdgpu_info.c: amdgpu's answer about the card, into the kernel's memory */
int r5_amdgpu_info(struct r5_core_card* card, struct drm_amdgpu_info* question,
	void* answer, u32 size);

/*	r5_amdgpu_cs.c: a job whose list is in the kernel's memory. It never waits for
	another job: -EBUSY says that it would have to. */
int r5_amdgpu_cs(struct r5_core_file* file, const struct r5_core_job* job,
	struct dma_fence** _fence);

/* r5_amdgpu_jobs.c */
int amdgpu_new_context(struct r5_core_file* file);
void amdgpu_old_contexts_put(struct r5_core_file* file, bool all);
void amdgpu_list_put(struct r5_core_file* file);
void amdgpu_last_put(struct dma_fence** last);
int amdgpu_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence);
int amdgpu_core_fence_state(struct r5_core_fence* fence);
void amdgpu_core_fence_hook(struct r5_core_fence* fence,
	void (*hook)(void* cookie), void* cookie);
void amdgpu_core_fence_put(struct r5_core_fence* fence);


#endif	/* R5_AMDGPU_CARD_H */
