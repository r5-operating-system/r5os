/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * The per-process GTT of the backend's one context. Linux 6.18 gives the
 * kernel context of a graphics version 9 GPU a 4-level PPGTT (48-bit,
 * gt/gen8_ppgtt.c) whose every entry starts at the scratch chain. The
 * fence test runs only privileged batches through the global GTT, so the
 * PPGTT here is just that chain: PML4 -> PDP -> PD -> PT -> scratch page,
 * each entry the next level's physical address | present | writable
 * (gen8_pde_encode() for PPAT_CACHED_PDE, index 0 of the private PAT).
 * The context image gets the PML4 address in PDP0 (ASSIGN_CTX_PML4()).
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"

#include <string.h>


void
intel_gpu_build_ppgtt(intel_gpu& gpu)
{
	for (uint32 level = 0; level < INTEL_GPU_PPGTT_PAGES; level++) {
		uint32 page = INTEL_GPU_PAGE_PPGTT + level;
		uint64* entries = (uint64*)intel_gpu_page(gpu, page);
		if (level == INTEL_GPU_PPGTT_PAGES - 1) {
			// the scratch page itself
			memset(entries, 0, B_PAGE_SIZE);
			continue;
		}
		uint64 next = (uint64)intel_gpu_physical(gpu, page + 1)
			| INTEL_GEN8_PAGE_PRESENT | INTEL_GEN8_PAGE_RW;
		for (uint32 i = 0; i < INTEL_GEN8_PTES_PER_PAGE; i++)
			entries[i] = next;
	}
}
