/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Bookkeeping of the GPU core that does not depend on the GPU vendor:
 * the per-file memory limits, the reference count of a file's address
 * space, and the fence-context counter. Moved here unchanged from the
 * radeon_hd headers r5_vm.h and r5_cs.h (Intel GPU plan, step I2a), so
 * the core needs no radeon_hd header. Those two headers include this
 * one, so their users see the same functions.
 */

#ifndef R5_GPU_BOOK_H
#define R5_GPU_BOOK_H

#include <stddef.h>
#include <stdint.h>


/* A file's VRAM limit covers its buffers and its page-table pages.
 * 0 means the sum does not fit. The caller returns B_NO_MEMORY. */
static inline int
r5_vram_fits(uint64_t limit, uint64_t buffers, uint32_t pages, uint64_t add)
{
	uint64_t tables;
	if (pages > (uint32_t)(~0ull / 4096ull))
		return 0;
	tables = (uint64_t)pages * 4096ull;
	if (buffers > ~0ull - tables)
		return 0;
	if (buffers + tables > limit)
		return 0;
	if (add > limit - (buffers + tables))
		return 0;
	return 1;
}


/* A file's GTT limit (docs/GPU-ARCHITECTURE.md, "Memory limits per
 * address space": at most a quarter of system memory). GTT is locked
 * RAM. 0 means it does not fit; the caller returns B_NO_MEMORY. */
static inline int
r5_gtt_fits(uint64_t limit, uint64_t buffers, uint64_t add)
{
	if (buffers > limit)
		return 0;
	if (add > limit - buffers)
		return 0;
	return 1;
}


/* A file tree stays until the client and every parked buffer in it
 * have dropped their reference. The counters return on the last drop. */
struct r5_file_count {
	int32_t		trees;
	int32_t		pages;
	int32_t		refs;
};


static inline void
r5_file_count_open(struct r5_file_count* count, int32_t pages)
{
	if (count == NULL)
		return;
	count->trees++;
	count->pages += pages;
	count->refs++;
}


static inline void
r5_file_count_hold(struct r5_file_count* count)
{
	if (count == NULL || count->refs <= 0)
		return;
	count->refs++;
}


/* 1 when this drop frees the tree. */
static inline int
r5_file_count_drop(struct r5_file_count* count, int32_t pages)
{
	if (count == NULL || count->refs <= 0)
		return 0;
	count->refs--;
	if (count->refs > 0)
		return 0;
	count->trees--;
	count->pages -= pages;
	return 1;
}


struct r5_ctx_counter {
	uint64_t	next;
};


/* dma_fence_context_alloc. The first handed-out value is 1. */
static inline uint64_t
r5_ctx_handout(r5_ctx_counter* counter)
{
	if (counter == 0)
		return 0;
	if (counter->next == 0)
		counter->next = 1;
	uint64_t value = counter->next;
	counter->next++;
	return value;
}

#endif
