/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What R5's connection to a maker's driver needs whichever maker it is: all of
 * them are drivers of Linux's DRM.
 */
#ifndef R5_DRM_CORE_H
#define R5_DRM_CORE_H


#include <linux/dma-fence.h>
#include <linux/list.h>
#include <linux/types.h>

struct drm_device;
struct drm_file;
struct drm_gem_object;
struct file;
struct pci_dev;


/*	The card, opened as a program of Linux would. */
struct r5_drm_file {
	struct file* file;
	struct drm_file* drm;
	struct list_head names;		/* of buffers */
	u32 nameCount;
};

/*	A buffer, with a number in each file that used it. */
struct r5_drm_bo {
	struct drm_gem_object* object;
	struct list_head names;
};

struct r5_drm_name {
	struct list_head ofBuffer;
	struct list_head ofFile;
	struct r5_drm_file* file;
	u32 number;
};

struct r5_drm_fence {
	struct dma_fence* fence;
	struct dma_fence_cb callback;
	void (*hook)(void* cookie);
	void* cookie;
};


/* R5_CORE_* for an error number of Linux */
int r5_drm_answer(int status);
/*	What a start answers when the driver of Linux did not get through it. "Not a card
	for this driver" says that nobody touched the card, so it is only passed on when
	the driver never had it; after that the same number is a failure. Before the card
	is given back. */
int r5_drm_start_failed(struct pci_dev* pci, int status);
/*	The driver gave up a wait for a lock because a signal came. A program of R5
	does not ask again then, as it does on Linux; so the caller does. False when
	the program is being killed: it needs no answer. */
bool r5_drm_try_again(int status);

struct file* r5_drm_open(struct drm_device* device);
int r5_drm_file_open(struct drm_device* device, struct r5_drm_file* file);

/*	The caller of these three keeps others away from the numbers. */
/* before the file is closed; the numbers themselves go with it */
void r5_drm_forget_file(struct r5_drm_file* file);
/* before the buffer goes: no file has it any more */
void r5_drm_forget_bo(struct r5_drm_bo* bo);
/* the number of a buffer in a file; it gets one when it has none */
int r5_drm_name_of(struct r5_drm_file* file, struct r5_drm_bo* bo,
	u32* _number);

void r5_drm_fence_hook(struct r5_drm_fence* fence, void (*hook)(void* cookie),
	void* cookie);
/* takes the hook off, and gives the fence itself back */
void r5_drm_fence_put(struct r5_drm_fence* fence);

/*	What the bus of Linux does when a driver leaves a card, or does not take it. */
void r5_drm_release_card(struct pci_dev* pci);


#endif	/* R5_DRM_CORE_H */
