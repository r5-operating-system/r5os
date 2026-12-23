/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * The Intel render backend of R5 (docs/design/INTEL-GPU-PLAN.md, step I1b):
 * wake the render engine of a graphics version 9 GPU, write its workarounds
 * and MOCS the way Linux i915 does, build one logical ring context and land
 * one fence. Opt-in with "intel_fence true" in the intel_extreme driver
 * settings. docs/GRAPHICS.md, "Intel fence on Gen 9", is the contract.
 *
 * Step I2b puts the R5 GPU interface on top of it ("intel_kernel true"):
 * every open render node file gets its own 4-level PPGTT and its own
 * logical ring context, as Linux gives each GEM context of ANV its own
 * (intel_gpu_r5.cpp). docs/GRAPHICS.md, "Intel GPU interface on Gen 9".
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
	// I2b: what the row tells GET_INFO and the support level
	uint32		platform;		// R5_GPU_INTEL_PLATFORM_* (r5_gpu.h)
	bool		has_llc;		// the GPU shares the CPU's last-level cache
	uint32		r5_level;		// R5_GPU_LEVEL_* (r5_gpu_checks.h)
	uint32		crystal_hz;		// CS timestamp source when CTC_MODE says crystal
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
	INTEL_GPU_PAGE_FENCES	= INTEL_GPU_PAGE_PPGTT + INTEL_GPU_PPGTT_PAGES,
		// I2b: one 64-bit breadcrumb per address space (its slot); from
		// INTEL_GPU_STARTED_OFFSET on, one "started" word per slot (Intel A)
	INTEL_GPU_PAGE_COUNT	= INTEL_GPU_PAGE_FENCES + 1
};


// I2b: the address space of one render node file. Its page tables live in
// system memory, in kernel-only chunks; its logical ring context (register
// state with the PML4 in PDP0, then the ring) in the global GTT. The kernel
// writes both only through its own kernel-only mappings (SMAP).
enum {
	INTEL_GPU_VM_CHUNK_PAGES	= 16,
	INTEL_GPU_VM_CHUNKS			= 64,	// 1024 table pages at most
	INTEL_GPU_CTX_IMAGE_PAGES	= 22,	// PPHWSP, then the register state
	INTEL_GPU_CTX_RING_PAGES	= 8,
	INTEL_GPU_CTX_PAGES	= INTEL_GPU_CTX_IMAGE_PAGES + INTEL_GPU_CTX_RING_PAGES,
	INTEL_GPU_MAX_VMS			= 64,
	// Intel A (13 Dec 2026): the initial breadcrumb of a request writes
	// the low 32 bits of its sequence here, slot * 8 into the fences page
	INTEL_GPU_STARTED_OFFSET	= 2048,
	// Execlists context IDs (ccid): kernel context is 0x20 (trace), file
	// context in slot n is 0x21 + n
	INTEL_GPU_KERNEL_CTX_ID		= 0x20,
	INTEL_GPU_FIRST_FILE_CTX_ID	= 0x21,
};

struct intel_gpu_pt_chunk {
	area_id			area;
	addr_t			cpu;
	phys_addr_t		physical;
};

struct intel_gpu_vm {
	uint32			slot;		// fence slot; the hardware ID is slot + 1
	uint32			owner;		// the core's tree number (as_bind)
	uint32			pasid;		// the file of the last submit
	bool			dead;		// destroyed while the engine still held it

	// Page tables: table page n is page n % 16 of chunks[n / 16].
	intel_gpu_pt_chunk	chunks[INTEL_GPU_VM_CHUNKS];
	uint32			chunk_count;
	uint32			used;
	phys_addr_t		pml4;
	phys_addr_t		scratch[4];		// page, PT, PD, PDP
	uint64			scratch_entry[4];	// the entry that points at each
	// Review of boot i7d: PTEs written since the last flush, all in one PT
	// page (intel_gpu_vm_flush_pending()), and the last PT walked to, for
	// va >> 21 + 1 (0: none); a PT is never freed before the space goes
	uint64*			flush_start;
	uint64*			flush_end;
	uint64			walk_key;
	uint64*			walk_table;

	// Logical ring context
	addr_t			ctx_base;	// aperture address, only to free it
	uint32			ctx_ggtt;
	phys_addr_t		ctx_physical;
	addr_t			ctx_cpu;	// kernel-only mapping
	area_id			ctx_area;
	uint32			emit;		// next ring write, in bytes
	uint32			tail;		// end of the last request, in bytes
	uint64			last_seq;
	uint64			submitted_seq;	// highest sequence written to ELSP
	uint32			pending_bytes;	// ring bytes occupied by unretired work
	bool			force_restore;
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
	uint32			csb_head;	// I2b: the last CSB entry read

	// interrupt side
	sem_id			fence_sem;
	int32			user_interrupts;
	int32			gt_interrupts;
	bool			irq_on;

	// The command streamer's error bits (RING_EIR) the interrupt handler
	// saw; 0 again at the next engine start. intel_hang_state() reads it.
	int32			cs_error;

	bool			engine_started;
	bool			kernel_on;	// I2b: the R5 GPU interface runs

	// I3c: the default context image (engine->default_state in Linux),
	// the kernel context's image after its first run, kept until the
	// driver stops. NULL until recorded.
	area_id			default_area;
	uint32*			default_image;

	// I6: the PM interrupt bits (GT bank 2) the handler saw since the
	// backend last looked; intel_gpu_power_work() takes them
	int32			pm_iir;
	bool			power_on;	// intel_power: RPS and RC6 run
	// X1 stick 2 (16 Dec 2026): the next write into the kernel context's
	// ring after the fence request (intel_gpu_kernel_switch()), set by
	// intel_gpu_build_ring(); and the GT interrupt handlers running now,
	// so a park waits for them as Linux's intel_synchronize_irq()
	uint32			kernel_emit;
	int32			irq_busy;
	// Stick 3 & 4 (#5614): diagnostic counters folded into 1/s power & trace
	uint32			diag_kswitch;
	uint32			diag_rtcr;			// reset every 1 s by power line
	uint32			diag_rtcr_total;	// cumulative across the whole boot
	uint32			diag_rtcr_timeouts;
	uint32			diag_fw_timeouts;
	uint32			diag_csb_mismatch;
	int32			diag_disp_unhandled;	// per-second unhandled DE/PCH/PCU IRQs
	int32			diag_disp_last_iir;		// last unhandled DE/PCH/PCU/master bits
};


#define INTEL_GPU_LOG(format...)	dprintf("intel_fence: " format)
#define INTEL_KERNEL_LOG(format...)	dprintf("intel_kernel: " format)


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
// One GPU switch: named value, else on only for a release-supported row;
// "gpu false" turns it off (r5_gpu_checks.h). settings may be NULL.
int intel_gpu_switch(void* settings, uint16 deviceID, const char* name);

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
// mfence, clflush of every 64-byte line, mfence (drm_clflush_virt_range());
// for page tables and for a new frame buffer run (intel_extreme.cpp)
void intel_gpu_flush_range(const void* cpu, size_t bytes);

// intel_gpu_execlists.cpp
void intel_gpu_build_context(intel_gpu& gpu);
void intel_gpu_record_default(intel_gpu& gpu);
	// I3c: after the first passed fence, keeps the kernel context's saved
	// image as the default image of every file context (Linux's
	// __engines_record_defaults()). Once per boot; a reset keeps it.
void intel_gpu_build_ring(intel_gpu& gpu);
void intel_gpu_engine_start(intel_gpu& gpu);
void intel_gpu_submit(intel_gpu& gpu);
uint32 intel_gpu_csb_events(intel_gpu& gpu, uint32* _entries,
	bool log = true, uint32* _lastStatus = NULL, uint32* _lastId = NULL);
	// the CSB entries from gpu.csb_head to the write pointer, OR-ed;
	// csb_head moves past them. _lastStatus/_lastId: the newest entry.

// I2b, intel_gpu_execlists.cpp: the context and ring of one address space
void intel_gpu_vm_context(intel_gpu& gpu, intel_gpu_vm& vm);
	// a fresh context with the vm's PML4 and an empty ring: a copy of the
	// default image (I3c, lrc_init_state()), or restore inhibited while
	// there is none; the next submit forces the restore
uint32 intel_gpu_request_dwords(uint32 batches);
uint32 intel_gpu_vm_request(intel_gpu& gpu, intel_gpu_vm& vm,
	const uint64* batches, uint32 count, uint64 sequence);
	// one request: invalidate, the batches through the PPGTT, unprivileged,
	// then the breadcrumb (sequence into the vm's fence slot) and the user
	// interrupt; returns the ring bytes consumed (including wrap padding)
void intel_gpu_vm_submit(intel_gpu& gpu, intel_gpu_vm& vm);
	// ELSP port 0: the vm's context up to its tail. Only on an idle engine.
uint32 intel_gpu_kernel_switch(intel_gpu& gpu);
	// X1 stick 2: an empty request on the kernel context (ccid 0x20), so
	// the engine's last context is the kernel's before the GT parks, as
	// Linux's switch_to_kernel_context(). Only on an idle engine. Returns
	// the sequence its breadcrumb writes to the status page.

// I2b, intel_gpu_ppgtt.cpp: the per-file PPGTT (gt/gen8_ppgtt.c)
status_t intel_gpu_vm_tables_init(intel_gpu_vm& vm);
void intel_gpu_vm_tables_free(intel_gpu_vm& vm);
bool intel_gpu_vm_set(intel_gpu_vm& vm, uint64 va, uint64 pte);
void intel_gpu_vm_flush_pending(intel_gpu_vm& vm);
	// the PTEs intel_gpu_vm_set() wrote out of the CPU cache; before the
	// GPU may walk them (every submit, every TLB invalidate)
	// pte 0 points va back at the scratch page; false: no table page left
bool intel_gpu_vm_mapped(intel_gpu_vm& vm, uint64 va);
bool intel_gpu_vm_walk(intel_gpu_vm& vm, uint64 va, uint64 entries[4]);
	// Intel A: the PML4E, PDPE, PDE and PTE of va, for a hang dump
uint64 intel_gpu_pte(phys_addr_t physical, bool writable);

// intel_gpu_fence.cpp: called by intel_extreme.cpp. Start sets
// info.render_gpu when it got its memory; stop undoes all of it and must
// run after the interrupt handler is removed. keepRunning (I2b, "intel_kernel
// true"): after a passed fence the engine, its interrupts and forcewake
// stay on for the R5 GPU interface.
status_t intel_gpu_fence_start(intel_info& info, bool keepRunning);
void intel_gpu_fence_release(intel_info& info);
void intel_gpu_fence_stop(intel_info& info);

// I2b, intel_gpu_fence.cpp: the fixed start and the fence, also after a
// reset (the restart and the self-test of the hang policy)
void intel_gpu_bring_up(intel_gpu& gpu, bool& allPassed);
bool intel_gpu_fence_run(intel_gpu& gpu, bool& allPassed);
	// true when the breadcrumb landed; a timeout resets the GT

// I2b, intel_gpu_r5.cpp: the backend of the R5 GPU core
status_t intel_gpu_kernel_start(intel_info& info);
void intel_gpu_kernel_stop(intel_info& info);

/* intel_display_watch.cpp: intel_hotplug_log true, read only (#5263). */
void intel_display_watch_start(intel_info& info);
void intel_display_watch_stop(intel_info& info);
void intel_gpu_kernel_interrupt();
bool intel_gpu_kernel_shutdown_begin(intel_gpu& gpu, bigtime_t timeout);
void intel_gpu_kernel_shutdown_end(intel_gpu& gpu, bool locked);
	// the shutdown hook (intel_gpu_fence.cpp): the GPU lock and forcewake
	// around the stop; begin's result goes to end
	// from the interrupt handler: a breadcrumb or a context switch
extern bool gIntelGpuNode;
	// driver.cpp: /dev/gpu/intel_extreme/0 is published (intel_kernel and
	// gpu_render true)

// I6, intel_gpu_forcewake.cpp: forcewake again after a release, without
// the domain reset of the first get (fw_domains_get_with_fallback()); logs
// only a missing ack
status_t intel_gpu_forcewake_wake(intel_gpu& gpu);

// I6, intel_gpu_power.cpp: RPS and RC6 ("intel_power true"). Start and the
// rest run with forcewake held.
status_t intel_gpu_power_start(intel_gpu& gpu, uint64 timestampHz);
	// the trace's order at load: RC6 off, the frequency limits, RPS, the
	// PCODE frequency table, RC6; ends unparked (busy)
void intel_gpu_power_unpark(intel_gpu& gpu);
	// the GT gets work: RC6 timers off, RPS from the last frequency, the
	// PM interrupts on
void intel_gpu_power_park(intel_gpu& gpu);
	// the GT is idle: PM interrupts off, the idle frequency, straight to
	// RC6; forcewake can be released after it
void intel_gpu_power_work(intel_gpu& gpu);
	// unparked: the PM interrupts seen since the last call move the
	// frequency (rps_work()); one log line a second at most
bool intel_gpu_power_boost(intel_gpu& gpu, bool hasWork);
	// while unparked with work in flight, increments the live waiter count,
	// raises the request to the highest frequency (intel_rps_boost()), and
	// returns true; returns false without counting otherwise
void intel_gpu_power_boost_end(intel_gpu& gpu);
	// decrements the live waiter count when a counted wait ends
	// (intel_rps_dec_waiters())
bigtime_t intel_gpu_power_park_delay();
	// how long the GT stays unparked when idle: one down evaluation
	// interval (review of boot i7d)
void intel_gpu_power_stop(intel_gpu& gpu);
	// RPS and RC6 off, PM interrupts off (shutdown, driver stop)
void intel_gpu_power_interrupt(intel_gpu& gpu, uint32 iir);
	// from the interrupt handler: bank 2 bits; masks them until the work
	// ran
void intel_gpu_power_sync_irq(intel_gpu& gpu, const char* where);
	// bounded wait until gen8_interrupt_handler() is not running; logs on
	// timeout (Linux's intel_synchronize_irq() around park)

// Master interrupt bits of the GT banks (GEN8_MASTER_IRQ bits 0..6)
#define INTEL_GPU_GT_MASTER_BITS	0x7f

// True when base falls inside an allocation owned by the render backend.
bool intel_gpu_owns_ggtt(const intel_info& info, addr_t base);


#endif	// INTEL_GPU_H
