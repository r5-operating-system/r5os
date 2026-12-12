/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * The Intel render backend of R5 (docs/design/INTEL-GPU-PLAN.md, step I1b):
 * wake the render engine of a graphics version 9 GPU, write its workarounds
 * and MOCS the way Linux i915 does, build one logical ring context and land
 * one fence. Opt-in with "intel_fence true" in the intel_extreme driver
 * settings. docs/GRAPHICS.md, "Intel fence on Gen 9", is the contract.
 */
#ifndef INTEL_GPU_H
#define INTEL_GPU_H


#include <KernelExport.h>
#include <OS.h>
#include <SupportDefs.h>


struct intel_info;


// One row per supported GPU. A device that is not here never gets the
// render backend, whatever the settings say.
enum {
	INTEL_GPU_ENGINE_RCS	= 1 << 0,
	INTEL_GPU_ENGINE_BCS	= 1 << 1,
	INTEL_GPU_ENGINE_VCS0	= 1 << 2,
	INTEL_GPU_ENGINE_VECS0	= 1 << 3,
};

struct intel_gpu_device {
	uint16		device_id;
	uint8		graphics_version;
	const char*	name;
	uint32		engines;
};


// Pages of the one aperture allocation the backend makes. GGTT and
// physical addresses are base + page * B_PAGE_SIZE.
enum {
	INTEL_GPU_PAGE_HWSP		= 0,	// engine status page (CSB, seqno)
	INTEL_GPU_PAGE_CONTEXT	= 1,	// 22 pages: PPHWSP, then register state
	INTEL_GPU_PAGE_RING		= INTEL_GPU_PAGE_CONTEXT + 22,
	INTEL_GPU_RING_PAGES	= 4,
	INTEL_GPU_PAGE_WA_CTX	= INTEL_GPU_PAGE_RING + INTEL_GPU_RING_PAGES,
	INTEL_GPU_PAGE_SCRATCH	= INTEL_GPU_PAGE_WA_CTX + 1,	// GT scratch
	INTEL_GPU_PAGE_NULL_STATE = INTEL_GPU_PAGE_SCRATCH + 1,
	INTEL_GPU_PAGE_BATCH	= INTEL_GPU_PAGE_NULL_STATE + 1,	// R5 test
	INTEL_GPU_PAGE_TARGET	= INTEL_GPU_PAGE_BATCH + 1,	// 0xDEADBEEF here
	INTEL_GPU_PAGE_PPGTT	= INTEL_GPU_PAGE_TARGET + 1,
		// PML4, PDP, PD, PT, scratch page
	INTEL_GPU_PPGTT_PAGES	= 5,
	INTEL_GPU_PAGE_COUNT	= INTEL_GPU_PAGE_PPGTT + INTEL_GPU_PPGTT_PAGES
};


struct intel_gpu {
	intel_info*					info;
	const intel_gpu_device*		device;

	// The aperture allocation: its aperture address (only for the GGTT
	// offset and for freeing it, never to touch the pages), GGTT offset
	// and physical address. intel_gart maps the aperture with user access
	// (the accelerant clones it), so a kernel access through base faults
	// under SMAP. The kernel uses cpu, its own kernel-only mapping of the
	// same physical pages.
	addr_t			base;
	uint32			ggtt;
	phys_addr_t		physical;
	addr_t			cpu;
	area_id			cpu_area;

	uint32			rpcs;
	uint32			ring_tail;
	uint32			seqno;

	// interrupt side
	sem_id			fence_sem;
	int32			user_interrupts;
	int32			gt_interrupts;
	bool			irq_on;

	bool			engine_started;
};


#define INTEL_GPU_LOG(format...)	dprintf("intel_fence: " format)


// Register access for the backend: flat GT registers, below 16 MiB.
uint32 intel_gpu_read(intel_gpu& gpu, uint32 reg);
void intel_gpu_write(intel_gpu& gpu, uint32 reg, uint32 value);
bool intel_gpu_wait(intel_gpu& gpu, uint32 reg, uint32 mask, uint32 value,
	bigtime_t timeout, uint32* _last = NULL);
	// polls until (reg & mask) == value or the timeout (microseconds) ends

// Kernel view of a page of the backend's allocation (the kernel-only
// mapping), and its GGTT address
static inline uint32*
intel_gpu_page(intel_gpu& gpu, uint32 page)
{
	return (uint32*)(gpu.cpu + page * B_PAGE_SIZE);
}

static inline uint32
intel_gpu_ggtt(intel_gpu& gpu, uint32 page)
{
	return gpu.ggtt + page * B_PAGE_SIZE;
}

static inline phys_addr_t
intel_gpu_physical(intel_gpu& gpu, uint32 page)
{
	return gpu.physical + (phys_addr_t)page * B_PAGE_SIZE;
}


// intel_gpu_device.cpp
const intel_gpu_device* intel_gpu_find_device(uint16 deviceID);

// intel_gpu_forcewake.cpp
status_t intel_gpu_forcewake_get(intel_gpu& gpu);
void intel_gpu_forcewake_put(intel_gpu& gpu);

// intel_gpu_reset.cpp
status_t intel_gpu_reset(intel_gpu& gpu, bool stopFirst);
	// stopFirst: stop the engines, reset the GuC domain and the CSB
	// pointers too (the second reset of the trace, and every later one)
void intel_gpu_dump_engine(intel_gpu& gpu, const char* why);

// intel_gpu_irq.cpp
void intel_gpu_irq_off(intel_gpu& gpu);
void intel_gpu_irq_on(intel_gpu& gpu);
int32 intel_gpu_handle_gt_interrupt(intel_gpu& gpu, uint32 master);
void intel_gpu_arm_user_interrupt(intel_gpu& gpu, bool arm);

// intel_gpu_workarounds.cpp
void intel_gpu_write_pat(intel_gpu& gpu);
status_t intel_gpu_gt_workarounds(intel_gpu& gpu);
status_t intel_gpu_mocs(intel_gpu& gpu);
status_t intel_gpu_rcs_workarounds(intel_gpu& gpu);
uint32 intel_gpu_rpcs(intel_gpu& gpu);

// intel_gpu_ppgtt.cpp
void intel_gpu_build_ppgtt(intel_gpu& gpu);

// intel_gpu_execlists.cpp
void intel_gpu_build_context(intel_gpu& gpu);
void intel_gpu_build_ring(intel_gpu& gpu);
void intel_gpu_engine_start(intel_gpu& gpu);
void intel_gpu_submit(intel_gpu& gpu);
uint32 intel_gpu_csb_events(intel_gpu& gpu, uint32* _entries);

// intel_gpu_fence.cpp: called by intel_extreme.cpp. Start sets
// info.render_gpu when it got its memory; stop undoes all of it and must
// run after the interrupt handler is removed.
status_t intel_gpu_fence_start(intel_info& info);
void intel_gpu_fence_stop(intel_info& info);

// Master interrupt bits of the GT banks (GEN8_MASTER_IRQ bits 0..6)
#define INTEL_GPU_GT_MASTER_BITS	0x7f


#endif	// INTEL_GPU_H
