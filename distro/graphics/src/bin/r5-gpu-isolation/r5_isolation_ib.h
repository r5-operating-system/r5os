/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The isolation command list. The program and scripts/check-pm4-emit.cpp
 * both include this, so the checker sees the words the program submits.
 */
#ifndef R5_ISOLATION_IB_H
#define R5_ISOLATION_IB_H

#include <stdint.h>


/* COPY_DATA reads dest. WRITE_DATA then writes dest. Both use the
 * caller's page tables, so a foreign dest faults that file.
 * Stick 31 hung in this COPY_DATA. (1 << 16) | (1 << 20) is
 * SRC_SEL 0 and DST_SEL 0, register to register.
 *
 * Mesa 25.3.6 src/amd/common/sid.h lines 129-144:
 *   COPY_DATA_SRC_SEL(x)   ((x) & 0xf)         SRC_MEM is 1
 *   COPY_DATA_DST_SEL(x)   ((x) & 0xf) << 8    DST_MEM is 5
 *   COPY_DATA_COUNT_SEL    (1 << 16)
 *   COPY_DATA_WR_CONFIRM   (1 << 20)
 * Memory to memory is SRC_SEL(1) | DST_SEL(5) | COUNT_SEL | WR_CONFIRM.
 *
 * The rest is NOPs of one word. AMD's own driver only takes a list with a
 * multiple of 8 words (Linux 7.3 amdgpu_kms.c, ib_size_alignment 32).
 */
#define R5_ISOLATION_AMD_DWORDS 16u

static inline void
r5_isolation_fill_ib(uint32_t* words, uint64_t dest, uint64_t readBack)
{
	words[0] = 0xc0044000u;
	words[1] = 1u | (5u << 8) | (1u << 16) | (1u << 20);
	words[2] = (uint32_t)dest;
	words[3] = (uint32_t)(dest >> 32);
	words[4] = (uint32_t)readBack;
	words[5] = (uint32_t)(readBack >> 32);
	words[6] = 0xc0033700u;
	words[7] = (5u << 8) | (1u << 20);
	words[8] = (uint32_t)dest;
	words[9] = (uint32_t)(dest >> 32);
	words[10] = 0xdeadbeefu;
	words[11] = 0xffff1000u;
	words[12] = 0xffff1000u;
	words[13] = 0xffff1000u;
	words[14] = 0xffff1000u;
	words[15] = 0xffff1000u;
}


/* The same list for an Intel GPU of graphics version 9 (I2b): an
 * unprivileged batch that runs through the file's own PPGTT. MI_COPY_MEM_MEM
 * copies dest to readBack, MI_STORE_DWORD_IMM then writes dest. A dest that
 * is not mapped in this file's address space reaches its scratch page:
 * the copy reads 0 and the store goes nowhere. Gen 9 has no recoverable
 * page fault, so nothing stops the job; the readback shows what it saw.
 *
 * Linux 7.3 drivers/gpu/drm/i915/gt/intel_gpu_commands.h:
 *   MI_INSTR(opcode, flags)   (((opcode) << 23) | (flags))
 *   MI_STORE_DWORD_IMM_GEN4   MI_INSTR(0x20, 2)
 *   MI_BATCH_BUFFER_END       MI_INSTR(0x0a, 0)
 * Mesa src/intel/genxml/gen90.xml, MI_COPY_MEM_MEM: opcode 0x2e, length 5,
 * dword 1-2 destination, dword 3-4 source; bits 21 and 22 (GGTT) stay 0.
 */
#define R5_ISOLATION_INTEL_DWORDS 12u

static inline void
r5_isolation_fill_batch_intel(uint32_t* words, uint64_t dest,
	uint64_t readBack)
{
	words[0] = (0x2eu << 23) | 3u;
	words[1] = (uint32_t)readBack;
	words[2] = (uint32_t)(readBack >> 32);
	words[3] = (uint32_t)dest;
	words[4] = (uint32_t)(dest >> 32);
	words[5] = (0x20u << 23) | 2u;
	words[6] = (uint32_t)dest;
	words[7] = (uint32_t)(dest >> 32);
	words[8] = 0xdeadbeefu;
	words[9] = 0x0au << 23;
	words[10] = 0;
	words[11] = 0;
}

#endif
