/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Step I2b of docs/design/INTEL-GPU-PLAN.md: the R5 GPU interface on the
 * Intel render engine. This file fills r5_gpu_backend_ops for the shared GPU
 * core (r5gpu/r5_gpu_core.cpp), as radeon_hd/r5_gpu.cpp does on AMD; the
 * render node is /dev/gpu/intel_extreme/<n> (driver.cpp). Opt-in on every
 * Intel GPU: "intel_kernel true" and "gpu_render true" in the intel_extreme
 * driver settings. docs/GRAPHICS.md, "Intel GPU interface on Gen 9", is the
 * contract.
 *
 * How the core's model maps onto execlists:
 *
 *  - An address space (the core's file tree) is one 4-level PPGTT and one
 *    logical ring context with its own ring, as Linux gives each GEM
 *    context of ANV (intel_gpu_ppgtt.cpp, intel_gpu_execlists.cpp). Its
 *    hardware ID (the core's "VMID") is its slot + 1; the slot also names
 *    its 64-bit breadcrumb in the backend's fence page.
 *  - CS_SUBMIT writes one request into the context's ring: invalidate, the
 *    batches through the PPGTT, unprivileged, then the breadcrumb with the
 *    job's sequence and a user interrupt. Sequences are global and handed
 *    out in submit order.
 *  - Only one context is in the engine at a time (ELSP port 0; port 1
 *    stays empty, so nothing is ever preempted). When the CSB says the
 *    engine went idle, the context of the oldest unfinished request goes
 *    in next, with every request it has queued. A context can so finish a
 *    later sequence before another context's earlier one; user_seen is the
 *    highest sequence below which every request has finished, so the core
 *    never retires a job that did not run.
 *  - The ring of a context holds INTEL_GPU_CTX_RING_PAGES; the core never
 *    has more than kMaxJob jobs in flight, which fits (static_assert below),
 *    so a ring never overruns work the engine has not read yet.
 *  - Unmapped addresses point at the address space's own scratch page
 *    (read-only, zeros), as on Linux; Gen 9 has no recoverable page faults.
 *  - A hang (the core's watchdog, 10 s) resets the GT (the display is not
 *    in its reset domains), runs the I1b start again, rebuilds every
 *    context image with its PPGTT kept, and lands the I1b fence as the
 *    self-test. The core's hang policy (r5_hang.h) decides who is lost.
 *
 * SMAP: the kernel writes GPU memory only through kernel-only mappings
 * (gpu.cpu, a context's ctx_cpu, the page-table chunks), never through the
 * aperture, which intel_gart maps with user access for the accelerant.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"

#include "driver.h"
#include "r5_gpu_internal.h"
#include "r5_gpu_checks.h"

#include <driver_settings.h>
#include <kernel.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


extern "C" void r5_gpu_retire_wake();


static const uint32 kMaxPending = 128;
// Most batches in one request (the core's kMaxList)
static const uint32 kMaxBatches = 8;
static const uint64 kVaStart = 0x1000;			// page 0 stays unmapped
static const uint64 kVaEnd = 1ull << 48;		// 4-level PPGTT
static const uint32 kVmCapacity = INTEL_GPU_VM_CHUNKS
	* INTEL_GPU_VM_CHUNK_PAGES;
static const bigtime_t kStageWait = 500000;

static_assert(kMaxList <= kMaxBatches, "batches per request");
static_assert((uint64)(kMaxJob + 1) * 4 * (12 + 6 + 6 * kMaxBatches + 22)
	< (uint64)INTEL_GPU_CTX_RING_PAGES * B_PAGE_SIZE,
	"a context ring holds every job the core can have in flight");
static_assert(INTEL_GPU_MAX_VMS * 8 <= INTEL_GPU_STARTED_OFFSET
	&& INTEL_GPU_STARTED_OFFSET + INTEL_GPU_MAX_VMS * 8 <= B_PAGE_SIZE,
	"fence and started slots");


struct pending_request {
	uint64			sequence;
	intel_gpu_vm*	vm;
	uint32			bytes;
};


// #5614 (stick 4): compact ring buffer of recent submits, ELSP writes and
// CSB events, dumped on hang/mismatch and summarised at 1/s under gpu_debug.
enum {
	kTraceSubmit = 1,
	kTraceElsp = 2,
	kTraceCsb = 3,
	kTraceRingSize = 16,
};

struct intel_trace_entry {
	bigtime_t		at;
	uint8			kind;
	int8			slot;
	uint64			seq;
	uint32			a;
	uint32			b;
};

static intel_trace_entry sTraceRing[kTraceRingSize];
static uint32 sTraceHead = 0;
static uint32 sTraceCount = 0;
static uint32 sTraceLastCsbStatus = 0;
static uint32 sTraceLastCsbId = 0;
static uint32 sTraceCsbTotal = 0;
static int32 sActiveSlot = -1;
static timer sTraceTimer;
static int32 sTraceTimerArmed = 0;


static void
trace_record(uint8 kind, int8 slot, uint64 seq, uint32 a, uint32 b)
{
	intel_trace_entry& e = sTraceRing[sTraceHead];
	e.at = system_time();
	e.kind = kind;
	e.slot = slot;
	e.seq = seq;
	e.a = a;
	e.b = b;
	sTraceHead = (sTraceHead + 1) % kTraceRingSize;
	if (sTraceCount < kTraceRingSize)
		sTraceCount++;
}


static void
trace_dump(const char* why)
{
	if (sTraceCount == 0)
		return;
	uint32 start = (sTraceHead + kTraceRingSize - sTraceCount) % kTraceRingSize;
	INTEL_KERNEL_LOG("trace ring (%s, %" B_PRIu32 " entries):\n", why,
		sTraceCount);
	for (uint32 i = 0; i < sTraceCount; i++) {
		const intel_trace_entry& e = sTraceRing[(start + i) % kTraceRingSize];
		const char* name = e.kind == kTraceSubmit ? "SUBMIT"
			: (e.kind == kTraceElsp ? "ELSP" : "CSB");
		INTEL_KERNEL_LOG("  [%" B_PRId64 "] %s slot %d seq %" B_PRIu64
			" a 0x%08" B_PRIx32 " b 0x%08" B_PRIx32 "\n", e.at, name,
			(int)e.slot, e.seq, e.a, e.b);
	}
}


static intel_info* sIntelInfo = NULL;
static intel_gpu* sIntelGpu = NULL;
	// set while the R5 GPU interface runs (intel_gpu_kernel_start)
static intel_gpu_vm* sVms[INTEL_GPU_MAX_VMS];
static intel_gpu_vm* sActive = NULL;
	// the context in ELSP port 0; NULL when the engine is idle
static pending_request sPending[kMaxPending];
static uint32 sPendingHead = 0;
static uint32 sPendingCount = 0;
static uint64 sSequence = 0;
static uint32 sJobPasid = 0;
static int sSubmitDebug = 0;
static uint64 sTimestampHz = 0;
static r5_gpu_intel_info sIntelBlock;
// I6 (intel_power): forcewake only while the GT has work
static bool sPowerOn = false;
static bool sAwake = true;
// Review of boot i7d (14 Dec 2026): the GT parks once it was idle this
// long (intel_rest()); 0 while it has work or is parked
static bigtime_t sIdleSince = 0;
static timer sParkTimer;
static int32 sParkTimerArmed = 0;
static bool sParkTimerUsed = false;
static bool sTraceTimerUsed = false;
static int32 sIntelIrqWaiters = 0;
static bool sStagePBusy = false;
// X1 stick 2 (16 Dec 2026): the engine keeps the last context it ran
// loaded after it went idle, and saves it into that context's image at
// the next switch. sLastLoaded is that file context (NULL: the kernel
// context, or none after a reset); it is not freed before the engine has
// switched away from it, as Linux keeps ce->state pinned until the switch
// to the kernel context retired. sOutgoing: the file context the engine
// held before the last submit; the engine saves it at that switch, so it
// stays until the CSB says the new context ran (Linux moves ce at
// process_csb()'s schedule-out, not at the ELSP write). sKernelSwitch: the
// switch to the kernel context runs (intel_gpu_kernel_switch()), since
// sKernelSwitchAt.
static intel_gpu_vm* sLastLoaded = NULL;
static intel_gpu_vm* sOutgoing = NULL;
static bool sKernelSwitch = false;
static bigtime_t sKernelSwitchAt = 0;
static bool sKernelSwitchStuck = false;
static const bigtime_t kKernelSwitchTimeout = 1000000;


// The engine may still read or save this context: it runs, it is the one
// the engine holds, or the one it is switching away from.
static bool
vm_held(const intel_gpu_vm* vm)
{
	return vm == sActive || vm == sLastLoaded || vm == sOutgoing;
}


// No context in the engine any more (a reset, the start, the stop): no
// file context is held, and no switch runs.
static void
engine_forget()
{
	sActive = NULL;
	atomic_set(&sActiveSlot, -1);
	sLastLoaded = NULL;
	sOutgoing = NULL;
	sKernelSwitch = false;
	sKernelSwitchStuck = false;
}


// #5614 (round 3 review): 1/s repeating timer under gpu_debug so the trace
// line prints even when the GPU is idle or the retire thread is asleep, with
// no lock and no MMIO reads.
static int32
intel_trace_timer(timer* /*event*/)
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL || !gpu->kernel_on)
		return B_HANDLED_INTERRUPT;
	int32 dispUnh = atomic_get_and_set(&gpu->diag_disp_unhandled, 0);
	uint32 dispIir = (uint32)atomic_get(&gpu->diag_disp_last_iir);
	INTEL_KERNEL_LOG("trace: seq %" B_PRIu64 " active %" B_PRId32 " pend %"
		B_PRIu32 " last_csb 0x%08" B_PRIx32 "/0x%08" B_PRIx32 " csb_n %"
		B_PRIu32 " gt_irq %" B_PRId32 " usr_irq %" B_PRId32 " rtcr %" B_PRIu32
		" rtcr_to %" B_PRIu32 " csb_mis %" B_PRIu32 " disp_unh %" B_PRId32
		" disp_iir 0x%08" B_PRIx32 "\n", sSequence, atomic_get(&sActiveSlot),
		sPendingCount, sTraceLastCsbStatus, sTraceLastCsbId, sTraceCsbTotal,
		gpu->gt_interrupts, gpu->user_interrupts, gpu->diag_rtcr_total,
		gpu->diag_rtcr_timeouts, gpu->diag_csb_mismatch, dispUnh, dispIir);
	return B_HANDLED_INTERRUPT;
}


static void
intel_trace_timer_start()
{
	if (gpu_debug_enabled() && atomic_get_and_set(&sTraceTimerArmed, 1) == 0) {
		sTraceTimerUsed = true;
		add_timer(&sTraceTimer, intel_trace_timer, 1000000, B_PERIODIC_TIMER);
	}
}


static void
intel_trace_timer_stop()
{
	atomic_set(&sTraceTimerArmed, 0);
	if (sTraceTimerUsed)
		cancel_timer(&sTraceTimer);
}


// #pragma mark - settings


// Performance round 1, K11: false when intel_batch_flush says so.
static bool sBatchFlush = true;


void
gpu_cache_log_settings()
{
	bool debugOn = false;
	bool selftestOn = false;
	bool submitLogOn = false;
	bool traceOn = false;
	bool renderOn = false;
	uint32 hangTest = 0;
	bool batchFlush = true;
	void* settings = load_driver_settings("intel_extreme");
	r5_gpu_core_settings(settings);
	if (settings != NULL) {
		const char* hang = get_driver_parameter(settings, "gpu_hang_test",
			"0", "0");
		if (hang != NULL)
			hangTest = (uint32)strtoul(hang, NULL, 10);
		debugOn = get_driver_boolean_parameter(settings, "gpu_debug",
			false, true);
		traceOn = get_driver_boolean_parameter(settings, "gpu_trace",
			false, true);
		selftestOn = get_driver_boolean_parameter(settings, "gpu_selftest",
			false, true);
		submitLogOn = get_driver_boolean_parameter(settings, "gpu_submit_log",
			false, true);
		renderOn = r5_gpu_switch_named(settings, "gpu_render") != 0;
		// Performance round 1, K11: "intel_batch_flush false" leaves out
		// the clflush of each batch on a part with a shared LLC.
		batchFlush = get_driver_boolean_parameter(settings,
			"intel_batch_flush", true, true);
		unload_driver_settings(settings);
	} else
		renderOn = r5_gpu_switch_named(NULL, "gpu_render") != 0;
	sBatchFlush = batchFlush;
	sDebugOn = debugOn ? 1 : 0;
	sTraceOn = traceOn ? 1 : 0;
	sSelftestOn = selftestOn ? 1 : 0;
	sSubmitLogOn = submitLogOn ? 1 : 0;
	sRenderOn = renderOn ? 1 : 0;
	sDeferred = 0;
	// I4: gpu_hang_test <n> as on AMD; intel_hang_job() is the job.
	sHangTest = hangTest;
}


// #pragma mark - scheduling


static uint64
vm_fence(const intel_gpu_vm* vm)
{
	volatile uint64* fences
		= (volatile uint64*)intel_gpu_page(*sIntelGpu, INTEL_GPU_PAGE_FENCES);
	return fences[vm->slot];
}


static void
vm_fence_set(const intel_gpu_vm* vm, uint64 value)
{
	volatile uint64* fences
		= (volatile uint64*)intel_gpu_page(*sIntelGpu, INTEL_GPU_PAGE_FENCES);
	fences[vm->slot] = value;
}


static void
vm_free(intel_gpu_vm* vm)
{
	if (vm->slot < INTEL_GPU_MAX_VMS && sVms[vm->slot] == vm)
		sVms[vm->slot] = NULL;
	// A request of this space that is still queued (a reset dropped it)
	// counts as done; its pointer must not outlive the space.
	for (uint32 n = 0; n < sPendingCount; n++) {
		pending_request& request = sPending[(sPendingHead + n) % kMaxPending];
		if (request.vm == vm)
			request.vm = NULL;
	}
	if (sActive == vm) {
		sActive = NULL;
		atomic_set(&sActiveSlot, -1);
	}
	if (sLastLoaded == vm)
		sLastLoaded = NULL;
	if (sOutgoing == vm)
		sOutgoing = NULL;
	if (vm->ctx_area >= B_OK)
		delete_area(vm->ctx_area);
	if (vm->ctx_base != 0 && sIntelInfo != NULL)
		intel_free_memory(*sIntelInfo, vm->ctx_base);
	intel_gpu_vm_tables_free(*vm);
	delete vm;
}


// I6: with intel_power the backend holds forcewake only while the GT has
// work, as Linux's GT wakeref (gt/intel_gt_pm.c): the first work or
// register read unparks it, an empty queue on an idle engine parks it and
// lets the GT enter RC6. Without intel_power forcewake stays held from the
// start on, as before. With the GPU lock.
static void
intel_wake()
{
	intel_gpu* gpu = sIntelGpu;
	if (!sPowerOn || sAwake || gpu == NULL)
		return;
	if (intel_gpu_forcewake_wake(*gpu) != B_OK)
		gpu->diag_fw_timeouts++;
	sAwake = true;
	intel_gpu_power_unpark(*gpu);
}


// Parks now when nothing runs. With the GPU lock.
static void
intel_park()
{
	intel_gpu* gpu = sIntelGpu;
	if (!sPowerOn || !sAwake || gpu == NULL || sActive != NULL
		|| sPendingCount != 0 || sKernelSwitch)
		return;
	// X1 stick 2: only with the kernel context in the engine, as Linux
	// parks only after switch_to_kernel_context() retired
	if (sLastLoaded != NULL || sOutgoing != NULL)
		return;
	// A fault of the last work is read by the next retire pass
	// (intel_fault_take()); the GT stays awake until then.
	if ((intel_gpu_read(*gpu, INTEL_GEN8_RING_FAULT_REG)
			& INTEL_RING_FAULT_VALID) != 0)
		return;
	intel_gpu_power_park(*gpu);
	// __gt_park() calls intel_synchronize_irq() before dropping its
	// POWER_DOMAIN_GT_IRQ reference (Linux holds no forcewake across the GT
	// wakeref); R5 syncs here before releasing its held forcewake
	intel_gpu_power_sync_irq(*gpu, "park");
	intel_gpu_forcewake_put(*gpu);
	sAwake = false;
	sIdleSince = 0;
}


// The timer only wakes the retire thread, whose pass parks (intel_rest()
// through intel_progress()). Interrupt context, no GPU lock.
static int32
intel_park_timer(timer* /*event*/)
{
	atomic_set(&sParkTimerArmed, 0);
	intel_gpu_kernel_interrupt();
	return B_HANDLED_INTERRUPT;
}


static void
intel_park_timer_cancel()
{
	atomic_set(&sParkTimerArmed, 0);
	if (sParkTimerUsed)
		cancel_timer(&sParkTimer);
}


// Review of boot i7d (14 Dec 2026): the GT parked as soon as the queue was
// empty, after every batch, and each park took 2 bins off the frequency
// (intel_rps_park()), so the up events of the work in between never added
// up: boot 53 had 12 and 14 up events a second, no down event, and the
// clock stayed at 300 MHz, with a forcewake put and get around every
// batch. Linux parks only after the engine's switch to the kernel context
// has run and retired, and puts the engine wakeref with a delay
// (i915_active.c, intel_engine_pm_put_delay(engine, 2)). R5 parks after
// the GT was idle for one down evaluation
// interval (intel_gpu_power_park_delay(), 32 ms). A park counts as a down
// event, so it does not come more often than the hardware's own, and
// work that keeps coming, a frame at 60 Hz too, never parks. X1 stick 2
// (16 Dec 2026): then the switch to the kernel context, as Linux's, and
// the park once that has run. With the GPU lock.
static void
intel_rest()
{
	intel_gpu* gpu = sIntelGpu;
	if (!sPowerOn || !sAwake || gpu == NULL)
		return;
	if (sActive != NULL || sPendingCount != 0) {
		sIdleSince = 0;
		return;
	}
	bigtime_t now = system_time();
	if (sKernelSwitch) {
		// Review of 3a42355176: the retire thread sleeps without a timeout
		// when nothing is queued, so the timer brings it back for the
		// timeout check of intel_progress()
		bigtime_t left = sKernelSwitchAt + kKernelSwitchTimeout - now;
		if (left > 0 && atomic_get_and_set(&sParkTimerArmed, 1) == 0) {
			sParkTimerUsed = true;
			add_timer(&sParkTimer, intel_park_timer, left,
				B_ONE_SHOT_RELATIVE_TIMER);
		}
		return;
	}
	if (sIdleSince == 0)
		sIdleSince = now;
	bigtime_t delay = intel_gpu_power_park_delay();
	if (now - sIdleSince < delay) {
		if (atomic_get_and_set(&sParkTimerArmed, 1) == 0) {
			sParkTimerUsed = true;
			add_timer(&sParkTimer, intel_park_timer,
				sIdleSince + delay - now, B_ONE_SHOT_RELATIVE_TIMER);
		}
		return;
	}
	if (sLastLoaded != NULL) {
		// X1 stick 2: first the switch to the kernel context; its
		// breadcrumb's interrupt brings the retire pass back here, or the
		// timer for the timeout check
		intel_gpu_kernel_switch(*gpu);
		gpu->diag_kswitch++;
		sOutgoing = sLastLoaded;
		sKernelSwitch = true;
		sKernelSwitchAt = now;
		if (atomic_get_and_set(&sParkTimerArmed, 1) == 0) {
			sParkTimerUsed = true;
			add_timer(&sParkTimer, intel_park_timer, kKernelSwitchTimeout,
				B_ONE_SHOT_RELATIVE_TIMER);
		}
		return;
	}
	intel_park();
}


// Reads the CSB, retires finished requests from the head of the queue and
// puts the next context into the engine when it is idle. With the GPU lock.
static void
intel_progress()
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL || !gpu->kernel_on)
		return;
	// I6: the RPS events since the last look move the frequency
	if (sAwake)
		intel_gpu_power_work(*gpu);

	if (sActive != NULL || sKernelSwitch) {
		uint32 last = 0;
		uint32 lastId = 0;
		uint32 entries = 0;
		intel_gpu_csb_events(*gpu, &entries, sSubmitDebug != 0, &last,
			&lastId);
		if (entries != 0) {
			sTraceLastCsbStatus = last;
			sTraceLastCsbId = lastId;
			sTraceCsbTotal += entries;
			trace_record(kTraceCsb, sActive != NULL ? (int8)sActive->slot : -1,
				sSequence, last, lastId);
		}
		if (entries != 0 && (last & INTEL_CTX_STATUS_ACTIVE_IDLE) != 0) {
			uint32 expected = sKernelSwitch ? INTEL_GPU_KERNEL_CTX_ID
				: (INTEL_GPU_FIRST_FILE_CTX_ID + sActive->slot);
			if (lastId != expected) {
				gpu->diag_csb_mismatch++;
				static bool sCsbMismatchLogged = false;
				if (!sCsbMismatchLogged) {
					sCsbMismatchLogged = true;
					INTEL_KERNEL_LOG("CSB ACTIVE_IDLE context 0x%08" B_PRIx32
						", expected 0x%08" B_PRIx32 " (status 0x%08" B_PRIx32
						")\n", lastId, expected, last);
					trace_dump("csb mismatch");
				}
			}
			// Linux gen8_csb_parse() does not gate completion on the context
			// ID (that is gen12+); the engine is idle on ACTIVE_IDLE, so
			// always release sActive/sKernelSwitch to avoid stalling for 10 s.
			sActive = NULL;
			atomic_set(&sActiveSlot, -1);
			sOutgoing = NULL;
			if (sKernelSwitch) {
				// the engine saved the file context and holds the kernel's
				if (sKernelSwitchStuck) {
					INTEL_KERNEL_LOG(
						"kernel context switch finished late\n");
				}
				sKernelSwitch = false;
				sKernelSwitchStuck = false;
				sLastLoaded = NULL;
			}
		}
	} else {
		// Always drain any stray CSB entries while idle so a stale
		// ACTIVE_IDLE can never be mistaken for the next submit's completion.
		uint32 last = 0;
		uint32 lastId = 0;
		uint32 entries = 0;
		intel_gpu_csb_events(*gpu, &entries, false, &last, &lastId);
		if (entries != 0) {
			sTraceLastCsbStatus = last;
			sTraceLastCsbId = lastId;
			sTraceCsbTotal += entries;
			trace_record(kTraceCsb, -1, sSequence, last, lastId);
		}
	}
	if (sKernelSwitch && !sKernelSwitchStuck
		&& system_time() - sKernelSwitchAt > kKernelSwitchTimeout) {
		// Review of 3a42355176: the empty request did not finish in a
		// second, so the engine is stuck. Nothing goes on as if it were
		// idle: no submit and no park while sKernelSwitch stays set, the GT
		// stays awake. The reset is the core's (gpu_watchdog(), then
		// intel_reset(), intel_restart() and intel_selftest()), so the
		// files are told and every queued job is accounted for; it comes
		// with the next job, which waits here and times out. The restart
		// frees the closed spaces (engine_forget(), then vm_free()).
		INTEL_KERNEL_LOG("kernel context switch did not finish in 1 s: "
			"engine stuck, no submit or park until the GPU reset\n");
		intel_gpu_dump_engine(*gpu, "kernel switch");
		sKernelSwitchStuck = true;
	}

	// A destroyed address space goes once the engine has let go of it:
	// X1 stick 2, not while its context is the one the engine holds or
	// switches away from (vm_held()), even idle, because the engine saves
	// it at the switch
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		intel_gpu_vm* vm = sVms[i];
		if (vm != NULL && vm->dead && !vm_held(vm))
			vm_free(vm);
	}

	while (sPendingCount > 0) {
		const pending_request& head = sPending[sPendingHead];
		if (head.vm != NULL && vm_fence(head.vm) < head.sequence)
			break;
		if (head.vm != NULL) {
			if (head.vm->pending_bytes >= head.bytes)
				head.vm->pending_bytes -= head.bytes;
			else
				head.vm->pending_bytes = 0;
		}
		sPendingHead = (sPendingHead + 1) % kMaxPending;
		sPendingCount--;
	}

	if (sActive == NULL && sPendingCount == 0) {
		intel_rest();
		return;
	}
	if (sActive != NULL || sKernelSwitch)
		return;
	// The oldest unfinished request whose context has work the engine has
	// not been given yet. A context whose last submit is done but whose
	// breadcrumb is not visible yet is waited for, not submitted again.
	for (uint32 n = 0; n < sPendingCount; n++) {
		intel_gpu_vm* vm = sPending[(sPendingHead + n) % kMaxPending].vm;
		if (vm == NULL || vm->dead || vm->ctx_cpu == 0)
			continue;
		if (vm_fence(vm) >= vm->last_seq || vm->submitted_seq >= vm->last_seq)
			continue;
		intel_wake();
		intel_gpu_vm_submit(*gpu, *vm);
		vm->submitted_seq = vm->last_seq;
		trace_record(kTraceElsp, (int8)vm->slot, vm->last_seq, vm->tail,
			vm->pending_bytes);
		sActive = vm;
		atomic_set(&sActiveSlot, (int32)vm->slot);
		// the old context stays held until this one ran (the CSB above)
		if (sLastLoaded != vm)
			sOutgoing = sLastLoaded;
		sLastLoaded = vm;
		return;
	}
}


// X1 boot i7d (14 Dec 2026): Linux's waitboost, intel_rps_boost(): a
// client waits for a request that has not completed. The core calls this
// only when the client is about to sleep on an unfinished point, so any
// unfinished request is the one it waits for or one before it. Review of
// boot i7d: this asked for a request the engine had not taken yet, so a
// wait for the one batch that runs never boosted. With the GPU lock.
static int
intel_wait_boost()
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL)
		return 0;
	return intel_gpu_power_boost(*gpu, sPowerOn && sAwake && sPendingCount > 0)
		? 1 : 0;
}


static void
intel_wait_boost_end()
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL)
		return;
	intel_gpu_power_boost_end(*gpu);
}


static uint64
intel_seen()
{
	intel_progress();
	if (sPendingCount > 0)
		return sPending[sPendingHead].sequence - 1;
	return sSequence;
}


// With the GPU lock; drops it while waiting on fence_sem, then waits for
// any concurrent reset and re-checks the interface state before touching HW.
static bool
intel_wait_sequence(uint64 sequence, bigtime_t timeout)
{
	bigtime_t deadline = system_time() + timeout;
	while (true) {
		if (sLost || sGpuOff || sIntelGpu == NULL || !sIntelGpu->kernel_on)
			return false;
		if (intel_seen() >= sequence)
			return true;
		bigtime_t left = deadline - system_time();
		if (left <= 0)
			return false;
		sem_id sem = sIntelGpu->fence_sem;
		atomic_add(&sIntelIrqWaiters, 1);
		gpu_unlock();
		if (sem >= B_OK) {
			acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT,
				left < 5000 ? left : 5000);
		} else {
			snooze(left < 500 ? left : 500);
		}
		atomic_add(&sIntelIrqWaiters, -1);
		gpu_lock();
		gpu_wait_reset();
	}
}


static intel_gpu_vm*
vm_by_id(uint32 id)
{
	if (id == 0 || id > INTEL_GPU_MAX_VMS)
		return NULL;
	intel_gpu_vm* vm = sVms[id - 1];
	if (vm == NULL || vm->dead)
		return NULL;
	return vm;
}


static bool
intel_vm_ring_has_room(const intel_gpu_vm* vm, uint32 batches)
{
	if (vm == NULL)
		return false;
	const uint32 ringBytes = INTEL_GPU_CTX_RING_PAGES * B_PAGE_SIZE;
	const uint32 needBytes = intel_gpu_request_dwords(batches) * 4;
	// Worst-case wrap padding is needBytes - 4; keep at least 2 * needBytes
	// free so vm.emit can never overwrite unretired commands in this ring.
	return vm->pending_bytes + needBytes * 2 < ringBytes;
}


static bool
intel_queue(intel_gpu_vm* vm, const uint64* batches, uint32 count,
	uint32 pasid, uint64* _sequence)
{
	if (sIntelGpu == NULL || !sIntelGpu->kernel_on || vm == NULL
		|| vm->ctx_cpu == 0 || count == 0 || count > kMaxBatches
		|| sPendingCount >= kMaxPending
		|| !intel_vm_ring_has_room(vm, count))
		return false;
	uint64 sequence = ++sSequence;
	sIdleSince = 0;
	uint32 consumed = intel_gpu_vm_request(*sIntelGpu, *vm, batches, count,
		sequence);
	vm->pending_bytes += consumed;
	vm->pasid = pasid;
	pending_request& request
		= sPending[(sPendingHead + sPendingCount) % kMaxPending];
	request.sequence = sequence;
	request.vm = vm;
	request.bytes = consumed;
	sPendingCount++;
	trace_record(kTraceSubmit, (int8)vm->slot, sequence, vm->tail,
		vm->pending_bytes);
	if (sSubmitDebug != 0) {
		INTEL_KERNEL_LOG("submit seq %" B_PRIu64 " slot %" B_PRIu32 " %"
			B_PRIu32 " batches, first 0x%016" B_PRIx64 ", tail 0x%" B_PRIx32
			"\n", sequence, vm->slot, count, batches[0], vm->tail);
	}
	intel_progress();
	*_sequence = sequence;
	return true;
}


// #pragma mark - address spaces


static intel_gpu_vm*
vm_create()
{
	if (sIntelGpu == NULL || !sIntelGpu->kernel_on || sIntelInfo == NULL)
		return NULL;
	uint32 slot = INTEL_GPU_MAX_VMS;
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		if (sVms[i] == NULL) {
			slot = i;
			break;
		}
	}
	if (slot == INTEL_GPU_MAX_VMS) {
		INTEL_KERNEL_LOG("no free address space (%d in use)\n",
			(int)INTEL_GPU_MAX_VMS);
		return NULL;
	}
	intel_gpu_vm* vm = new(std::nothrow) intel_gpu_vm();
	if (vm == NULL)
		return NULL;
	vm->slot = slot;
	vm->ctx_area = -1;
	for (uint32 i = 0; i < INTEL_GPU_VM_CHUNKS; i++)
		vm->chunks[i].area = -1;
	if (intel_gpu_vm_tables_init(*vm) != B_OK) {
		delete vm;
		return NULL;
	}

	// The context image and its ring: GGTT memory, as Linux pins
	// ce->state and ce->ring in the GGTT; written through a kernel-only
	// write-back mapping (SMAP), as the I1b backend does.
	phys_addr_t physical = 0;
	status_t status = intel_allocate_memory(*sIntelInfo,
		INTEL_GPU_CTX_PAGES * B_PAGE_SIZE, 0, B_APERTURE_NEED_PHYSICAL,
		&vm->ctx_base, &physical);
	if (status != B_OK) {
		INTEL_KERNEL_LOG("no GGTT memory for a context (%s)\n",
			strerror(status));
		vm->ctx_base = 0;
		vm_free(vm);
		return NULL;
	}
	vm->ctx_physical = physical;
	vm->ctx_ggtt = vm->ctx_base - sIntelInfo->aperture_base;
	void* cpu = NULL;
	vm->ctx_area = map_physical_memory("intel gpu context", physical,
		INTEL_GPU_CTX_PAGES * B_PAGE_SIZE,
		B_ANY_KERNEL_ADDRESS | B_WRITE_BACK_MEMORY,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &cpu);
	if (vm->ctx_area < B_OK) {
		INTEL_KERNEL_LOG("no kernel mapping of a context (%s)\n",
			strerror(vm->ctx_area));
		vm_free(vm);
		return NULL;
	}
	vm->ctx_cpu = (addr_t)cpu;

	sVms[slot] = vm;
	vm_fence_set(vm, 0);
	intel_gpu_vm_context(*sIntelGpu, *vm);
	if (gpu_debug_enabled()) {
		INTEL_KERNEL_LOG("address space %" B_PRIu32 ": PML4 0x%" B_PRIxPHYSADDR
			", context GGTT 0x%08" B_PRIx32 "\n", slot, vm->pml4, vm->ctx_ggtt);
	}
	return vm;
}


static intel_gpu_vm*
vm_by_owner(uint32 owner)
{
	if (owner == 0)
		return NULL;
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		if (sVms[i] != NULL && sVms[i]->owner == owner)
			return sVms[i];
	}
	return NULL;
}


// #pragma mark - GET_INFO


static void
intel_read_topology(intel_gpu& gpu, r5_gpu_intel_info& block)
{
	// gen9_sseu_info_init() for a non-LP part: 3 slices, 4 subslices,
	// 8 EUs at most; the fuses say which are on
	block.max_slices = INTEL_GEN9_MAX_SLICES;
	block.max_subslices = INTEL_GEN9_MAX_SUBSLICES;
	block.max_eus_per_subslice = INTEL_GEN9_MAX_EUS_PER_SUBSLICE;
	uint32 fuse2 = intel_gpu_read(gpu, INTEL_GEN8_FUSE2);
	block.slice_mask = (fuse2 & INTEL_GEN8_F2_S_ENA_MASK)
		>> INTEL_GEN8_F2_S_ENA_SHIFT;
	uint32 subsliceDisable = (fuse2 & INTEL_GEN9_F2_SS_DIS_MASK)
		>> INTEL_GEN9_F2_SS_DIS_SHIFT;
	block.eu_total = 0;
	for (uint32 s = 0; s < INTEL_GEN9_MAX_SLICES; s++) {
		if ((block.slice_mask & (1u << s)) == 0)
			continue;
		block.subslice_mask[s] = ~subsliceDisable
			& ((1u << INTEL_GEN9_MAX_SUBSLICES) - 1);
		uint32 euDisable = intel_gpu_read(gpu, INTEL_GEN9_EU_DISABLE(s));
		for (uint32 ss = 0; ss < INTEL_GEN9_MAX_SUBSLICES; ss++) {
			if ((block.subslice_mask[s] & (1u << ss)) == 0)
				continue;
			uint32 eus = ~(euDisable >> (ss * 8)) & 0xff;
			block.eu_mask[s][ss] = (uint16)eus;
			block.eu_total += __builtin_popcount(eus);
		}
	}
	INTEL_KERNEL_LOG("topology: FUSE2 0x%08" B_PRIx32 ", slices 0x%" B_PRIx32
		", subslices 0x%" B_PRIx32 ", %" B_PRIu32 " EUs\n", fuse2,
		block.slice_mask, block.subslice_mask[0], block.eu_total);
}


static uint64
intel_read_timestamp_hz(intel_gpu& gpu)
{
	// gt/intel_gt_clock_utils.c gen9_read_clock_frequency()
	uint32 ctc = intel_gpu_read(gpu, INTEL_CTC_MODE);
	uint64 hz;
	if ((ctc & INTEL_CTC_SOURCE_PARAMETER_MASK)
			== INTEL_CTC_SOURCE_DIVIDE_LOGIC) {
		// read_reference_ts_freq()
		uint32 override = intel_gpu_read(gpu, INTEL_GEN9_TIMESTAMP_OVERRIDE);
		uint64 base = ((override & INTEL_GEN9_TS_US_COUNTER_DIVIDER_MASK) + 1)
			* 1000000ull;
		uint32 denominator
			= (override & INTEL_GEN9_TS_US_COUNTER_DENOMINATOR_MASK)
				>> INTEL_GEN9_TS_US_COUNTER_DENOMINATOR_SHIFT;
		hz = base + 1000000ull / (denominator + 1);
	} else {
		uint32 shift = (ctc & INTEL_CTC_SHIFT_PARAMETER_MASK)
			>> INTEL_CTC_SHIFT_PARAMETER_SHIFT;
		hz = (uint64)gpu.device->crystal_hz >> (3 - shift);
	}
	INTEL_KERNEL_LOG("CS timestamp %" B_PRIu64 " Hz (CTC_MODE 0x%08" B_PRIx32
		")\n", hz, ctc);
	return hz;
}


static status_t
intel_get_info(void* clientCookie, void* buffer, size_t length)
{
	gpu_client* client = (gpu_client*)clientCookie;
	intel_info* info = client != NULL ? (intel_info*)client->info : NULL;
	if (info == NULL || info->pci == NULL || buffer == NULL || length < 8)
		return B_BAD_VALUE;
	if (!is_user_address_range(buffer, length))
		return B_BAD_ADDRESS;
	uint32 claimed = 0;
	if (user_memcpy(&claimed, buffer, sizeof(claimed)) != B_OK)
		return B_BAD_ADDRESS;
	if (claimed > length)
		return B_BAD_VALUE;

	r5_gpu_info out;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = 1;
	out.api_major = R5_GPU_API_MAJOR;
	out.api_minor = R5_GPU_API_MINOR;
	out.vendor = R5_GPU_VENDOR_INTEL;
	out.device = info->pci->device_id;
	out.revision = info->pci->revision;
	bool render = gpu_render_enabled();
	gpu_lock();
	if (render && !sGpuOff)
		out.capabilities = R5_GPU_CAP_RENDER;
	if (gpu_gone(client))
		out.capabilities |= R5_GPU_CAP_LOST;
	if (gpu_gone(client) && client != NULL
		&& (client == sGuilty || client->guilty || client->faulted))
		out.capabilities |= R5_GPU_CAP_GUILTY;
	if (sAvailable && !sGpuOff)
		out.capabilities |= R5_GPU_CAP_AVAILABLE;
	/* The same release bit as radeon_hd: the default of a switch, on only
	 * on a release-supported row without "gpu false" (r5_gpu_checks.h).
	 * No Intel row is one yet, so it stays clear. */
	if (sAvailable && !sGpuOff
		&& r5_gpu_switch_named(NULL, "gpu_release") != 0)
		out.capabilities |= R5_GPU_CAP_RELEASE;
	// No VRAM; the whole per-file PPGTT, page 0 left out (I3a's VA_MAP
	// range, ANV's heaps start at 4 KiB)
	out.va_offset = kVaStart;
	out.va_max = kVaEnd;
	out.timestamp_hz = sTimestampHz;
	out.vendor_block_size = (uint32)sizeof(r5_gpu_intel_info);
	out.vendor_block_version = R5_GPU_INTEL_INFO_VERSION;
	out.bus = info->pci->bus;
	out.dev = info->pci->device;
	out.func = info->pci->function;
	out.subsystem_vendor = info->pci->u.h0.subsystem_vendor_id;
	out.subsystem_device = info->pci->u.h0.subsystem_id;
	out.gtt_bytes = gpu_gtt_limit();
	for (uint32 i = 0; i < sMaxBo; i++) {
		if (sBacking[i].live && sBacking[i].domain == R5_GPU_DOMAIN_GTT)
			out.gtt_usage += sBacking[i].bytes;
	}
	r5_gpu_intel_info block = sIntelBlock;
	gpu_unlock();

	size_t copy = sizeof(out);
	if (length < copy)
		copy = length;
	if (user_memcpy(buffer, &out, copy) != B_OK)
		return B_BAD_ADDRESS;
	if (length < sizeof(out) + sizeof(block))
		return B_OK;
	if (user_memcpy((uint8*)buffer + sizeof(out), &block, sizeof(block))
			!= B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


// #pragma mark - stage P on Intel


/* R5_GPU_STAGE_P on Intel (gpu_selftest true): the packet stage of the
 * self-test, through the same path as a program's CS_SUBMIT, on two
 * address spaces of the kernel's own. Each step is one request of
 * unprivileged MI commands (gt/intel_gpu_commands.h, Mesa's genxml gen9):
 * a store through the PPGTT, a copy between two mapped pages, a read of an
 * unmapped address (the scratch page gives zeros), the same address in a
 * second space, and both spaces queued at once. */

static const uint64 kStageBatchVa = 0x100000;
static const uint64 kStageDataVa = 0x101000;
static const uint64 kStageUnmappedVa = 0x40000000;
// MI_STORE_DWORD_IMM_GEN4 through the PPGTT (no MI_USE_GGTT)
static const uint32 kMiStoreDword = INTEL_MI_STORE_DWORD_IMM_GEN4;
// MI_COPY_MEM_MEM, opcode 0x2e, 5 dwords: destination, then source
static const uint32 kMiCopyMemMem = INTEL_MI_INSTR(0x2e, 3);

struct stage_space {
	intel_gpu_vm*	vm;
	area_id			area;
	uint32*			batch;
	uint32*			data;
	phys_addr_t		physical;
};

// The spaces of a stage P step that timed out: the engine may still reach
// their pages until the GT reset (intel_stage_left_close())
static stage_space sStageLeft[2] = {
	{ NULL, -1, NULL, NULL, 0 },
	{ NULL, -1, NULL, NULL, 0 }
};

static void intel_stage_left_close();


static bool
stage_space_open(stage_space& space)
{
	memset(&space, 0, sizeof(space));
	space.area = -1;
	space.vm = vm_create();
	if (space.vm == NULL)
		return false;
	void* cpu = NULL;
	space.area = create_area("intel gpu stage p", &cpu, B_ANY_KERNEL_ADDRESS,
		2 * B_PAGE_SIZE, B_CONTIGUOUS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (space.area < B_OK)
		return false;
	physical_entry entry;
	if (get_memory_map(cpu, B_PAGE_SIZE, &entry, 1) != B_OK)
		return false;
	space.physical = entry.address;
	space.batch = (uint32*)cpu;
	space.data = (uint32*)((addr_t)cpu + B_PAGE_SIZE);
	memset(cpu, 0, 2 * B_PAGE_SIZE);
	return intel_gpu_vm_set(*space.vm, kStageBatchVa,
			intel_gpu_pte(space.physical, false))
		&& intel_gpu_vm_set(*space.vm, kStageDataVa,
			intel_gpu_pte(space.physical + B_PAGE_SIZE, true));
}


static void
stage_space_close(stage_space& space)
{
	if (space.vm != NULL) {
		if (vm_held(space.vm))
			space.vm->dead = true;
		else
			vm_free(space.vm);
	}
	// The engine is idle or past these pages: every request was waited for
	// or the GT was reset.
	if (space.area >= B_OK)
		delete_area(space.area);
	space.vm = NULL;
	space.area = -1;
}


static uint32*
stage_store(uint32* cs, uint64 va, uint32 value)
{
	*cs++ = kMiStoreDword;
	*cs++ = (uint32)va;
	*cs++ = (uint32)(va >> 32);
	*cs++ = value;
	return cs;
}


static uint32*
stage_copy(uint32* cs, uint64 destination, uint64 source)
{
	*cs++ = kMiCopyMemMem;
	*cs++ = (uint32)destination;
	*cs++ = (uint32)(destination >> 32);
	*cs++ = (uint32)source;
	*cs++ = (uint32)(source >> 32);
	return cs;
}


static uint32*
stage_end(uint32* cs)
{
	*cs++ = INTEL_MI_BATCH_BUFFER_END;
	*cs++ = INTEL_MI_NOOP;
	return cs;
}


static bool
stage_run(stage_space& space, uint64* _sequence)
{
	__sync_synchronize();
	uint64 batch = kStageBatchVa;
	return intel_queue(space.vm, &batch, 1, 0, _sequence);
}


static void
stage_result(r5_gpu_stage_p* out, const char* name, uint32 status)
{
	if (out->count >= R5_GPU_P_STEPS)
		return;
	strlcpy(out->name[out->count], name, sizeof(out->name[0]));
	out->status[out->count] = status;
	out->count++;
	if (status != R5_GPU_P_OK && out->first_fail == 0)
		out->first_fail = out->count;
	INTEL_KERNEL_LOG("p%" B_PRIu32 " %s %s\n", out->count, name,
		status == R5_GPU_P_OK ? "ok"
			: status == R5_GPU_P_TIMEOUT ? "timeout" : "skipped");
}


// One step: run the batch of space, then check. A timeout ends the stage.
static bool
stage_step(r5_gpu_stage_p* out, const char* name, stage_space& space,
	bool (*check)(stage_space& a, stage_space& b), stage_space& other)
{
	uint64 sequence = 0;
	if (!stage_run(space, &sequence)) {
		stage_result(out, name, R5_GPU_P_ROOM);
		return false;
	}
	if (!intel_wait_sequence(sequence, kStageWait)) {
		stage_result(out, name, R5_GPU_P_TIMEOUT);
		return false;
	}
	bool ok = check(space, other);
	stage_result(out, name, ok ? R5_GPU_P_OK : R5_GPU_P_SKIP);
	return ok;
}


static bool
check_store(stage_space& a, stage_space&)
{
	return a.data[0] == 0xdeadbeef;
}


static bool
check_copy(stage_space& a, stage_space&)
{
	return a.data[1] == 0xdeadbeef;
}


static bool
check_scratch(stage_space& a, stage_space&)
{
	// the store before the copy put 0x5a5a5a5a there; the copy from an
	// unmapped address replaced it with the scratch page's zero
	return a.data[2] == 0;
}


static bool
check_second(stage_space& b, stage_space& a)
{
	return b.data[0] == 0xb0b0b0b0 && a.data[0] == 0xdeadbeef;
}


static status_t
intel_stage_p(void* /*info*/, void* result)
{
	r5_gpu_stage_p* out = (r5_gpu_stage_p*)result;
	out->count = 0;
	out->first_fail = 0;
	if (!gpu_selftest_enabled())
		return B_NOT_ALLOWED;
	if (sIntelGpu == NULL || !sIntelGpu->kernel_on || gpu_gone(NULL))
		return ECANCELED;
	if (sStagePBusy)
		return B_BUSY;
	sStagePBusy = true;
	struct StagePGuard {
		~StagePGuard() { sStagePBusy = false; }
	} stageGuard;

	stage_space a;
	stage_space b;
	memset(&b, 0, sizeof(b));
	b.area = -1;
	if (!stage_space_open(a)) {
		stage_space_close(a);
		stage_result(out, "spaces", R5_GPU_P_SKIP);
		return B_NO_MEMORY;
	}

	// p1: a store through the PPGTT
	stage_end(stage_store(a.batch, kStageDataVa, 0xdeadbeef));
	bool ok = stage_step(out, "ppgtt store", a, check_store, b);

	// p2: a copy between two places of the same page
	if (ok) {
		stage_end(stage_copy(a.batch, kStageDataVa + 4, kStageDataVa));
		ok = stage_step(out, "ppgtt copy", a, check_copy, b);
	}

	// p3: an unmapped address reads the space's scratch page (zeros)
	if (ok) {
		uint32* cs = stage_store(a.batch, kStageDataVa + 8, 0x5a5a5a5a);
		cs = stage_copy(cs, kStageDataVa + 8, kStageUnmappedVa);
		stage_end(cs);
		ok = stage_step(out, "scratch read", a, check_scratch, b);
	}

	// p4: the same addresses in a second space reach other pages
	if (ok) {
		if (!stage_space_open(b)) {
			stage_result(out, "second space", R5_GPU_P_SKIP);
			ok = false;
		} else {
			stage_end(stage_store(b.batch, kStageDataVa, 0xb0b0b0b0));
			ok = stage_step(out, "second space", b, check_second, a);
		}
	}

	// p5: both spaces queued at once, each in its own context
	if (ok) {
		a.data[3] = 0;
		b.data[3] = 0;
		stage_end(stage_store(a.batch, kStageDataVa + 12, 0xa1a1a1a1));
		stage_end(stage_store(b.batch, kStageDataVa + 12, 0xb1b1b1b1));
		uint64 first = 0;
		uint64 second = 0;
		if (!stage_run(a, &first)) {
			stage_result(out, "two spaces", R5_GPU_P_ROOM);
		} else if (!stage_run(b, &second)) {
			if (!intel_wait_sequence(first, kStageWait))
				stage_result(out, "two spaces", R5_GPU_P_TIMEOUT);
			else
				stage_result(out, "two spaces", R5_GPU_P_ROOM);
		} else if (!intel_wait_sequence(second, kStageWait)) {
			stage_result(out, "two spaces", R5_GPU_P_TIMEOUT);
		} else {
			stage_result(out, "two spaces", a.data[3] == 0xa1a1a1a1
				&& b.data[3] == 0xb1b1b1b1 ? R5_GPU_P_OK : R5_GPU_P_SKIP);
		}
	}

	// A step that timed out leaves its context in the engine; the core's
	// watchdog does not see kernel requests, so reset here, as a hang.
	bool timedOut = false;
	for (uint32 i = 0; i < out->count; i++) {
		if (out->status[i] == R5_GPU_P_TIMEOUT)
			timedOut = true;
	}
	bool stopped = sIntelGpu == NULL || !sIntelGpu->kernel_on;
	bool gone = stopped || sLost || sGpuOff;
	if (!timedOut || stopped) {
		// Close directly when the step finished or intel_gpu_kernel_stop()
		// already reset the GT.
		stage_space_close(b);
		stage_space_close(a);
	} else {
		// The step timed out while the interface is still up: park the
		// spaces in sStageLeft so the CS cannot DMA into freed pages.
		// When the GPU is not already lost or off, dump and trigger the
		// hang-policy reset (intel_selftest() closes sStageLeft after a
		// successful reset); otherwise keep them parked until
		// intel_gpu_kernel_stop() resets the GT or reboot.
		intel_stage_left_close();
		sStageLeft[0] = a;
		sStageLeft[1] = b;
		if (!gone) {
			intel_wake();
			intel_gpu_dump_engine(*sIntelGpu, "stage p timeout");
			gpu_hang_trigger("stage p timeout");
		}
	}
	return out->first_fail == 0 ? B_OK : B_ERROR;
}


static status_t
intel_stage_u(void* info)
{
	r5_gpu_stage_p result;
	memset(&result, 0, sizeof(result));
	return intel_stage_p(info, &result);
}


// #pragma mark - hang test (I4)


// gpu_hang_test: one batch whose MI_SEMAPHORE_WAIT polls a word that stays
// 0, the Intel form of AMD's WAIT_REG_MEM job (r5_hang_ib.h). It is a
// kernel job in the core's job list, so the watchdog sees it, and the hang
// policy resets the GT as for any hang. Writing 1 to the word lets the
// engine finish it, which hang_release does when the GPU is turned off.
static stage_space sHangSpace = { NULL, -1, NULL, NULL, 0 };
static uint64 sHangSequence = 0;


// The spaces of a stage P step that timed out, once the GT was reset (or
// the interface stops). With the GPU lock.
static void
intel_stage_left_close()
{
	for (uint32 i = 0; i < 2; i++) {
		if (sStageLeft[i].area >= B_OK || sStageLeft[i].vm != NULL)
			stage_space_close(sStageLeft[i]);
	}
}


static void
intel_hang_close()
{
	if (sHangSpace.area >= B_OK || sHangSpace.vm != NULL)
		stage_space_close(sHangSpace);
	sHangSpace.batch = NULL;
	sHangSpace.data = NULL;
	sHangSequence = 0;
}


static int
intel_hang_job(void* /*info*/, uint64_t* sequence)
{
	if (sequence == NULL)
		return B_BAD_VALUE;
	*sequence = 0;
	if (sIntelGpu == NULL || !sIntelGpu->kernel_on)
		return B_NO_INIT;
	if (sHangSequence != 0
		&& (intel_seen() < sHangSequence || sActive == sHangSpace.vm))
		return B_BUSY;
	intel_hang_close();
	int slot = -1;
	for (uint32 i = 0; i < kMaxJob && slot < 0; i++) {
		if (!sJobs[i].live)
			slot = (int)i;
	}
	if (slot < 0)
		return B_BUSY;
	if (!stage_space_open(sHangSpace)) {
		intel_hang_close();
		return B_NO_MEMORY;
	}
	uint32* cs = sHangSpace.batch;
	*cs++ = INTEL_MI_ARB_CHECK;
	// PPGTT address (no GLOBAL_GTT): the word in the space's data page
	*cs++ = INTEL_MI_SEMAPHORE_WAIT | INTEL_MI_SEMAPHORE_POLL
		| INTEL_MI_SEMAPHORE_SAD_EQ_SDD;
	*cs++ = 1;
	*cs++ = (uint32)kStageDataVa;
	*cs++ = (uint32)(kStageDataVa >> 32);
	stage_end(cs);
	uint64 assigned = 0;
	if (!stage_run(sHangSpace, &assigned)) {
		intel_hang_close();
		return B_BUSY;
	}
	memset(&sJobs[slot], 0, sizeof(sJobs[slot]));
	sJobs[slot].live = true;
	sJobs[slot].written = true;
	sJobs[slot].sequence = assigned;
	sJobs[slot].submitted = system_time();
	sHangSequence = assigned;
	*sequence = assigned;
	return B_OK;
}


// GPU off, with the GPU lock (sResetting may be true after a failed reset,
// or false on a second hang that went straight to OFF): if the engine still
// polls the hang word, write 1 and wait for its breadcrumb on the fence
// page without calling intel_progress() (no new submits, no park). Drop
// sGpuLock around the wait only while sResetting is true; when sResetting
// is false, keep sGpuLock held so the retire thread cannot enter and run
// intel_progress(). If the GT is wedged and does not finish within the
// deadline, keep sHangSpace pinned until GT stop.
static bool
intel_hang_done()
{
	return sIntelGpu == NULL || sHangSpace.vm == NULL || sHangSequence == 0
		|| vm_fence(sHangSpace.vm) >= sHangSequence;
}


static void
intel_hang_release()
{
	if (sHangSpace.area < B_OK && sHangSpace.vm == NULL)
		return;
	if (intel_hang_done()) {
		intel_hang_close();
		return;
	}
	if (sHangSpace.data != NULL) {
		((volatile uint32*)sHangSpace.data)[0] = 1;
		__sync_synchronize();
		bigtime_t deadline = system_time() + 200000;
		sem_id sem = sIntelGpu->fence_sem;
		atomic_add(&sIntelIrqWaiters, 1);
		while (!intel_hang_done()) {
			bigtime_t left = deadline - system_time();
			if (left <= 0)
				break;
			if (sResetting) {
				gpu_unlock();
				if (sem >= B_OK) {
					acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT,
						left < 10000 ? left : 10000);
				} else {
					snooze(left < 1000 ? left : 1000);
				}
				gpu_lock();
			} else if (sem >= B_OK) {
				acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT,
					left < 1000 ? left : 1000);
			} else {
				snooze(left < 1000 ? left : 1000);
			}
		}
		atomic_add(&sIntelIrqWaiters, -1);
	}
	if (intel_hang_done())
		intel_hang_close();
	else
		INTEL_KERNEL_LOG("hang release: GT still busy, keeping hang space\n");
}


bool
intel_gpu_owns_ggtt(const intel_info& info, addr_t base)
{
	if (base == 0)
		return false;
	if (info.render_gpu != NULL && info.render_gpu->base != 0) {
		addr_t start = info.render_gpu->base;
		addr_t size = (addr_t)INTEL_GPU_PAGE_COUNT * B_PAGE_SIZE;
		if (base >= start && base - start < size)
			return true;
	}
	if (!sReady)
		return false;
	gpu_lock();
	gpu_wait_reset();
	bool owned = false;
	const addr_t ctxSize = (addr_t)INTEL_GPU_CTX_PAGES * B_PAGE_SIZE;
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		if (sVms[i] != NULL && sVms[i]->ctx_base != 0) {
			addr_t start = sVms[i]->ctx_base;
			if (base >= start && base - start < ctxSize) {
				owned = true;
				break;
			}
		}
	}
	gpu_unlock();
	return owned;
}


// #pragma mark - reset


static void
intel_clear_queue(uint64 value)
{
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		if (sVms[i] != NULL) {
			vm_fence_set(sVms[i], value);
			sVms[i]->pending_bytes = 0;
			sVms[i]->submitted_seq = sVms[i]->last_seq;
		}
	}
	sPendingHead = 0;
	sPendingCount = 0;
	// after a reset (or at the start) the engine holds no file context
	engine_forget();
}


static status_t
intel_reset(void* /*info*/)
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL)
		return B_ERROR;
	intel_wake();
	intel_gpu_dump_engine(*gpu, "hang");
	// The GT reset with the engine stop, as I1b's timeout path; the display
	// is not in GDRST's render domains.
	status_t status = intel_gpu_reset(*gpu, true);
	engine_forget();
	INTEL_KERNEL_LOG("GT reset %s\n", status == B_OK ? "ok" : "failed");
	return status == B_OK ? B_OK : B_ERROR;
}


static status_t
intel_restart(void* /*info*/)
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL)
		return B_ERROR;
	bool allPassed = true;
	intel_gpu_bring_up(*gpu, allPassed);
	// I6: the start took forcewake and set the GT interrupts again, bank 2
	// (RPS) off; park and unpark put RPS back as it was. The RPS and RC6
	// registers are not in GDRST's domains (Linux does not set them
	// again after a reset either).
	sAwake = true;
	sIdleSince = 0;
	if (sPowerOn) {
		intel_gpu_power_park(*gpu);
		intel_gpu_power_unpark(*gpu);
	}
	// Every context gets a fresh image with its PPGTT kept; what was in
	// flight is gone, so every breadcrumb reads the last sequence.
	intel_clear_queue(sSequence);
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		intel_gpu_vm* vm = sVms[i];
		if (vm == NULL)
			continue;
		if (vm->dead)
			vm_free(vm);
		else if (vm->ctx_cpu != 0)
			intel_gpu_vm_context(*gpu, *vm);
	}
	INTEL_KERNEL_LOG("restart %s\n", allPassed ? "ok" : "failed");
	return allPassed ? B_OK : B_ERROR;
}


static status_t
intel_selftest(void* /*info*/)
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL)
		return B_ERROR;
	// After the GT reset no engine runs the hang job any more (I4), nor a
	// stage P step that timed out.
	intel_hang_close();
	intel_stage_left_close();
	bool allPassed = true;
	bool landed = intel_gpu_fence_run(*gpu, allPassed);
	// The fence context's CSB entries are read here, so that intel_progress
	// never takes its active-to-idle for a file context's.
	intel_gpu_csb_events(*gpu, NULL, false);
	engine_forget();
	intel_gpu_arm_user_interrupt(*gpu, true);
	INTEL_KERNEL_LOG("fence after reset %s\n",
		landed && allPassed ? "PASS" : "FAIL");
	return landed && allPassed ? B_OK : B_ERROR;
}


// #pragma mark - backend table


static void*
intel_device()
{
	if (sIntelGpu == NULL || !sIntelGpu->kernel_on)
		return NULL;
	return sIntelInfo;
}


static int
intel_read_reg(void* /*info*/, uint32_t offset, uint32_t* value)
{
	// The render engine's timestamp, low and high (R5_GPU_INTEL_REG_*);
	// nothing else.
	if (sIntelGpu == NULL || value == NULL
		|| (offset != R5_GPU_INTEL_REG_TIMESTAMP
			&& offset != R5_GPU_INTEL_REG_TIMESTAMP_HI))
		return B_NOT_ALLOWED;
	// I6: the timestamp needs the render well awake
	intel_wake();
	*value = intel_gpu_read(*sIntelGpu, offset);
	intel_rest();
	return B_OK;
}


static uint64_t
intel_encode_pte(uint64_t physical, uint32_t flags, int system)
{
	uint64 pte = intel_gpu_pte(physical, (flags & R5_GPU_VA_WRITE) != 0);
	// system 0 is the "VRAM" path, which on Intel is only the scanout
	// (intel_scanout()). The display engine does not snoop the LLC, so
	// i915 pins a plane's object with I915_CACHE_NONE, and
	// gen8_pte_encode() turns that into PPAT_UNCACHED. ANV writes an
	// imported buffer with the PTE's MOCS (isl mocs.external), so the
	// compositor's copy reaches memory.
	if (!system)
		pte = (pte & ~(uint64)INTEL_PPAT_CACHED) | INTEL_PPAT_UNCACHED;
	return pte;
}


static int
intel_vm_map(void* vm, uint64_t va, uint64_t pte)
{
	if (vm == NULL)
		return 0;
	return intel_gpu_vm_set(*(intel_gpu_vm*)vm, va, pte) ? 1 : 0;
}


static int
intel_vm_lookup(void* vm, uint64_t va)
{
	if (vm == NULL)
		return 0;
	return intel_gpu_vm_mapped(*(intel_gpu_vm*)vm, va) ? 1 : 0;
}


static int
intel_vm_flush()
{
	// Every request starts with the PIPE_CONTROL that invalidates the TLB
	// (emit_flush_rcs(EMIT_INVALIDATE)), as on Linux. Intel A (13 Dec
	// 2026): an unmap also invalidates at once through the MMIO register,
	// as Linux does when it unbinds (gt/intel_tlb.c mmio_invalidate_full():
	// GEN8_RTCR = 1, wait for bit 0 to clear, 4 ms), so a page that left an
	// address space is not read through a stale TLB entry by work that is
	// already running. A parked GT has no TLB to clear
	// (with_intel_gt_pm_if_awake()). The trace writes RTCR and BTCR = 1.
	// With the GPU lock.
	// Review of boot i7d: first the PTEs of every space out of the CPU
	// cache (intel_gpu_vm_set() flushes once per PT page)
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		if (sVms[i] != NULL)
			intel_gpu_vm_flush_pending(*sVms[i]);
	}
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL || !gpu->kernel_on || !sAwake)
		return 1;
	gpu->diag_rtcr++;
	gpu->diag_rtcr_total++;
	intel_gpu_write(*gpu, INTEL_GEN8_RTCR, INTEL_GEN8_RTCR_INVALIDATE);
	bigtime_t deadline = system_time() + 4000;
	while ((intel_gpu_read(*gpu, INTEL_GEN8_RTCR)
			& INTEL_GEN8_RTCR_INVALIDATE) != 0) {
		if (system_time() > deadline) {
			gpu->diag_rtcr_timeouts++;
			INTEL_GPU_LOG("rcs0 TLB invalidate timed out (RTCR 0x%08"
				B_PRIx32 ", active %d)\n",
				intel_gpu_read(*gpu, INTEL_GEN8_RTCR),
				sActive != NULL ? (int)sActive->slot : -1);
			break;
		}
		spin(10);
	}
	return 1;
}


static int
intel_vmid_prepare()
{
	return sIntelGpu != NULL && sIntelGpu->kernel_on ? 1 : 0;
}


static int
intel_vmid_per_file()
{
	return 1;
}


static void*
intel_shared_vm()
{
	return NULL;
}


static uint32_t
intel_commit_dwords(uint32_t count, int /*fileTree*/, uint32_t /*pasid*/)
{
	return intel_gpu_request_dwords(count);
}


static int
intel_user_room(uint32_t dwords)
{
	return sIntelGpu != NULL && sPendingCount < kMaxPending
		&& dwords <= intel_gpu_request_dwords(kMaxBatches) ? 1 : 0;
}


static uint64_t
intel_user_seen()
{
	if (sIntelGpu == NULL)
		return sSequence;
	return intel_seen();
}


static void
intel_set_debug(int on)
{
	sSubmitDebug = on;
}


static void
intel_set_job_pasid(uint32_t pasid, uint64_t /*client*/)
{
	sJobPasid = pasid;
}


static int
intel_user_submit(const uint64_t* va, const uint32_t* /*dwords*/,
	const uint32_t* vmid, const uint32_t* /*flags*/, uint32_t count,
	uint64_t /*fenceCtx*/, int32_t* /*preamble*/, uint64_t* sequence)
{
	if (count == 0 || count > kMaxBatches)
		return 0;
	for (uint32 i = 1; i < count; i++) {
		if (vmid[i] != vmid[0])
			return 0;
	}
	uint64 batches[kMaxBatches];
	for (uint32 i = 0; i < count; i++)
		batches[i] = va[i];
	uint64 assigned = 0;
	if (!intel_queue(vm_by_id(vmid[0]), batches, count, sJobPasid,
			&assigned))
		return 0;
	*sequence = assigned;
	return 1;
}


static int
intel_log_state(const char* why, char* line, uint32_t bytes)
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL || line == NULL || bytes == 0)
		return B_ERROR;
	intel_wake();
	const uint32 base = INTEL_RENDER_RING_BASE;
	snprintf(line, bytes, "intel %s: ACTHD 0x%08" B_PRIx32 " HEAD 0x%08"
		B_PRIx32 " TAIL 0x%08" B_PRIx32 " EXECLIST 0x%08" B_PRIx32 "_%08"
		B_PRIx32 " pending %" B_PRIu32 " seq %" B_PRIu64 "\n", why,
		intel_gpu_read(*gpu, INTEL_RING_ACTHD(base)),
		intel_gpu_read(*gpu, INTEL_RING_HEAD(base)),
		intel_gpu_read(*gpu, INTEL_RING_TAIL(base)),
		intel_gpu_read(*gpu, INTEL_RING_EXECLIST_STATUS_HI(base)),
		intel_gpu_read(*gpu, INTEL_RING_EXECLIST_STATUS_LO(base)),
		sPendingCount, sSequence);
	// review of boot i7d: the GT parks again when idle, as after
	// intel_read_reg()
	intel_rest();
	return B_OK;
}


static int intel_dump_awake(const char* why);


static int
intel_dump(const char* why)
{
	// The core calls this with NULL from every retire pass; only a reason
	// is a request to dump.
	if (why == NULL || sIntelGpu == NULL)
		return B_OK;
	intel_wake();
	int result = intel_dump_awake(why);
	// review of boot i7d: the GT parks again when idle
	intel_rest();
	return result;
}


static int
intel_dump_awake(const char* why)
{
	intel_gpu_dump_engine(*sIntelGpu, why);
	trace_dump(why);
	INTEL_KERNEL_LOG("%s: %" B_PRIu32 " requests pending, active slot %d, "
		"last sequence %" B_PRIu64 "\n", why, sPendingCount,
		sActive != NULL ? (int)sActive->slot : -1, sSequence);

	// Intel A (13 Dec 2026): which request the engine is in, and what the
	// GPU reads at the batch and at ACTHD through the context's PPGTT, so
	// a dump tells a missing mapping (scratch: zeros) from a real batch.
	intel_gpu_vm* vm = sActive;
	if (vm == NULL && sPendingCount > 0)
		vm = sPending[sPendingHead].vm;
	if (vm == NULL)
		return B_OK;
	intel_gpu& gpu = *sIntelGpu;
	volatile uint32* started = (volatile uint32*)((uint8*)intel_gpu_page(gpu,
		INTEL_GPU_PAGE_FENCES) + INTEL_GPU_STARTED_OFFSET + vm->slot * 8);
	INTEL_KERNEL_LOG("%s: slot %" B_PRIu32 " fence %" B_PRIu64 ", started %"
		B_PRIu32 ", last request %" B_PRIu64 ", ring emit 0x%" B_PRIx32
		" tail 0x%" B_PRIx32 "\n", why, vm->slot, vm_fence(vm), *started,
		vm->last_seq, vm->emit, vm->tail);
	const uint32 base = INTEL_RENDER_RING_BASE;
	struct { const char* name; uint64 va; } points[] = {
		{ "BBADDR", (uint64)intel_gpu_read(gpu, INTEL_RING_BBADDR_UDW(base))
			<< 32 | intel_gpu_read(gpu, INTEL_RING_BBADDR(base)) },
		{ "ACTHD", (uint64)intel_gpu_read(gpu, INTEL_RING_ACTHD_UDW(base))
			<< 32 | intel_gpu_read(gpu, INTEL_RING_ACTHD(base)) },
	};
	for (size_t i = 0; i < B_COUNT_OF(points); i++) {
		uint64 va = points[i].va & ~(uint64)3;
		uint64 entries[4];
		if (!intel_gpu_vm_walk(*vm, va, entries)) {
			INTEL_KERNEL_LOG("%s: %s 0x%" B_PRIx64 " not in the tables\n",
				why, points[i].name, va);
			continue;
		}
		bool scratch = entries[3] == vm->scratch_entry[0];
		INTEL_KERNEL_LOG("%s: %s 0x%" B_PRIx64 ": PML4E 0x%" B_PRIx64
			" PDPE 0x%" B_PRIx64 " PDE 0x%" B_PRIx64 " PTE 0x%" B_PRIx64
			"%s\n", why, points[i].name, va, entries[0], entries[1],
			entries[2], entries[3], scratch ? " (scratch: reads zeros)" : "");
		if (scratch || (entries[3] & INTEL_GEN8_PAGE_PRESENT) == 0)
			continue;
		void* cpu = NULL;
		area_id area = map_physical_memory("intel gpu hang dump",
			entries[3] & INTEL_GEN8_PTE_ADDRESS_MASK, B_PAGE_SIZE,
			B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA, &cpu);
		if (area < B_OK)
			continue;
		// eight dwords from the address, within the page
		uint32 offset = (uint32)(va & (B_PAGE_SIZE - 1)) & ~31u;
		const uint32* words = (const uint32*)((uint8*)cpu + offset);
		INTEL_KERNEL_LOG("%s: %s +0x%03" B_PRIx32 ": %08" B_PRIx32 " %08"
			B_PRIx32 " %08" B_PRIx32 " %08" B_PRIx32 " %08" B_PRIx32 " %08"
			B_PRIx32 " %08" B_PRIx32 " %08" B_PRIx32 "\n", why,
			points[i].name, offset, words[0], words[1], words[2], words[3],
			words[4], words[5], words[6], words[7]);
		delete_area(area);
	}
	return B_OK;
}


// K11: the GPU reads batches through a shared LLC (i915 marks such an
// object cache coherent and does not clflush it).
static int
intel_batches_coherent()
{
	if (sBatchFlush || sIntelGpu == NULL)
		return 0;
	return sIntelGpu->device->has_llc ? 1 : 0;
}


static int
intel_gtt_wc()
{
	// The GPU shares the LLC: GTT buffers stay cached, as i915 maps
	// them with I915_MAP_WB on such a part.
	return 0;
}


static int
intel_fault_take(uint32_t* pasid, uint32_t* vmid, uint64_t* addr)
{
	// gen8_check_faults(): a valid fault in RING_FAULT_REG, the address in
	// the TLB data registers. With scratch pages a PPGTT access does not
	// fault; this catches what does. It is the engine's context that
	// faulted, and only one is in the engine at a time.
	intel_gpu* gpu = sIntelGpu;
	if (gpu == NULL || !gpu->kernel_on)
		return 0;
	// I6: parked means no work since the pass that read the last fault
	// (intel_rest() does not park on a valid fault)
	if (!sAwake)
		return 0;
	uint32 fault = intel_gpu_read(*gpu, INTEL_GEN8_RING_FAULT_REG);
	if ((fault & INTEL_RING_FAULT_VALID) == 0)
		return 0;
	uint32 data0 = intel_gpu_read(*gpu, INTEL_GEN8_FAULT_TLB_DATA0);
	uint32 data1 = intel_gpu_read(*gpu, INTEL_GEN8_FAULT_TLB_DATA1);
	intel_gpu_write(*gpu, INTEL_GEN8_RING_FAULT_REG,
		fault & ~INTEL_RING_FAULT_VALID);
	*addr = ((uint64)(data1 & 0xf) << 44) | ((uint64)data0 << 12);
	*vmid = sActive != NULL ? sActive->slot + 1 : 0;
	*pasid = sActive != NULL ? sActive->pasid : 0;
	INTEL_KERNEL_LOG("fault 0x%08" B_PRIx32 " at 0x%016" B_PRIx64 "\n", fault,
		*addr);
	return 1;
}


static int
intel_fault_status(uint32_t* status)
{
	intel_wake();
	*status = sIntelGpu != NULL
		? intel_gpu_read(*sIntelGpu, INTEL_GEN8_RING_FAULT_REG) : 0;
	// review of boot i7d: the GT parks again when idle (not on a valid
	// fault, which intel_park() leaves for the retire pass)
	intel_rest();
	return B_OK;
}


static void
intel_irq_counts(uint32_t* msi, uint32_t* eop)
{
	*msi = sIntelGpu != NULL ? (uint32)sIntelGpu->gt_interrupts : 0;
	*eop = sIntelGpu != NULL ? (uint32)sIntelGpu->user_interrupts : 0;
}


static void
intel_ih_counts(uint32_t* msi, uint32_t* early, uint32_t* eop)
{
	*early = 0;
	intel_irq_counts(msi, eop);
}


static const char*
intel_log_prefix()
{
	return "intel_extreme";
}


static int
intel_va_fits(uint64_t va, uint64_t bytes)
{
	if (bytes == 0 || (va & (B_PAGE_SIZE - 1)) != 0
		|| (bytes & (B_PAGE_SIZE - 1)) != 0)
		return 0;
	return va >= kVaStart && va < kVaEnd && bytes <= kVaEnd - va ? 1 : 0;
}


static int
intel_ib_span(uint64_t va, uint32_t dwords, uint64_t* first, uint64_t* last)
{
	// A batch starts on a dword (MI_BATCH_BUFFER_START_GEN8 takes bits
	// 47:2) and lies inside the address space.
	if (dwords == 0 || (va & 3) != 0 || va < kVaStart || va >= kVaEnd
		|| (uint64)dwords * 4 > kVaEnd - va)
		return 0;
	*first = va & ~(uint64)(B_PAGE_SIZE - 1);
	*last = (va + (uint64)dwords * 4 - 1) & ~(uint64)(B_PAGE_SIZE - 1);
	return 1;
}


static void*
intel_file_vm_create(uint32_t* pages)
{
	intel_gpu_vm* vm = vm_create();
	if (vm == NULL)
		return NULL;
	*pages = vm->chunk_count * INTEL_GPU_VM_CHUNK_PAGES;
	return vm;
}


static void
intel_file_vm_destroy(void* cookie)
{
	intel_gpu_vm* vm = (intel_gpu_vm*)cookie;
	if (vm == NULL)
		return;
	intel_progress();
	if (vm_held(vm)) {
		// The engine still holds its context image; it goes at the next
		// progress after the switch out (intel_progress).
		vm->dead = true;
		return;
	}
	vm_free(vm);
}


static uint32_t
intel_vm_pages(void* vm)
{
	return vm != NULL ? ((intel_gpu_vm*)vm)->used : 0;
}


static uint32_t
intel_vm_capacity(void* vm)
{
	return vm != NULL ? kVmCapacity : 0;
}


/* GPU sensors design (docs/design/GPU-SENSORS.md): the card's name and PCI
 * ids for GET_ACTIVITY. Built-in Intel graphics has no temperature of its
 * own (i915_hwmon.c registers one only for discrete cards), so there is no
 * read_sensors; the busy time is the core's own measurement of rcs0. */
static int
intel_read_activity(void* info, void* buffer)
{
	intel_info* device = (intel_info*)info;
	r5_gpu_activity* out = (r5_gpu_activity*)buffer;
	if (device == NULL || out == NULL || device->pci == NULL)
		return B_BAD_VALUE;
	out->vendor = R5_GPU_VENDOR_INTEL;
	out->device = device->pci->device_id;
	const intel_gpu_device* row = intel_gpu_find_device(device->pci->device_id);
	if (row != NULL && row->name != NULL)
		strlcpy(out->name, row->name, sizeof(out->name));
	return B_OK;
}


/* Intel boot i7 (14 Dec 2026): ANV makes a kernel buffer for most Vulkan
 * objects (state pools, batches, queries, every VkDeviceMemory), where
 * RADV places small objects inside larger buffers. app_server on ANV
 * reached AMD's 512 handles per file after two minutes on the desktop.
 * Linux i915 has no handle count per file (an idr per drm_file) and no
 * buffer size cap below the memory region; the limit is the memory.
 * R5 keeps finite tables: 8192 slots, 4096 per file, the app_server
 * reserve of R5_SHARE_RESERVE, and a buffer as large as the GTT a file
 * may hold (gpu_gtt_limit(), a quarter of RAM; the per-file and total
 * GTT checks of BO_CREATE stay the memory limit, as on Linux). */
static const uint32 kIntelMaxBo = 8192;
static const uint32 kIntelMaxFileBo = 4096;


static void
intel_buffer_limits(r5_share_limits* limits)
{
	limits->max_bo = kIntelMaxBo;
	limits->max_file_bo = kIntelMaxFileBo;
	limits->reserve = R5_SHARE_RESERVE;
	uint64 gtt = gpu_gtt_limit();
	limits->max_bo_bytes = gtt > R5_SHARE_MAX_IMAGE_BYTES
		? gtt : R5_SHARE_MAX_IMAGE_BYTES;
}


static uint32_t
intel_as_shared_id()
{
	return 0;
}


static uint32_t
intel_as_bind(void* cookie, uint32_t owner, uint64_t /*retired*/,
	uint64_t /*tlbSeq*/)
{
	intel_gpu_vm* vm = (intel_gpu_vm*)cookie;
	if (vm == NULL || vm->dead || vm->ctx_cpu == 0)
		return 0;
	// Linux intel_ring_begin(): wait (B_WOULD_BLOCK in gpu_job_write) when
	// this context's ring does not have room for a max-size request + wrap.
	if (!intel_vm_ring_has_room(vm, kMaxBatches))
		return 0;
	vm->owner = owner;
	return vm->slot + 1;
}


static void
intel_as_unbind(int /*submitted*/, uint64_t /*sequence*/)
{
}


static void
intel_as_release(uint32_t /*owner*/, uint64_t /*retired*/)
{
	// The slot belongs to the address space and goes with file_vm_destroy.
}


static uint64_t
intel_as_busy_until(uint32_t owner)
{
	intel_gpu_vm* vm = vm_by_owner(owner);
	if (vm == NULL || sIntelGpu == NULL)
		return 0;
	return vm->last_seq > intel_seen() ? vm->last_seq : 0;
}


static void
intel_as_after_reset()
{
}


static void
intel_room_debug()
{
	INTEL_KERNEL_LOG("room: %" B_PRIu32 " of %" B_PRIu32 " requests pending, "
		"active slot %d\n", sPendingCount, kMaxPending,
		sActive != NULL ? (int)sActive->slot : -1);
}


// #pragma mark - the screen (#5434)


/* The physical page behind one GGTT page, read from the GGTT itself. On
 * graphics version 8 and later the GGTT is the upper half of BAR 0 (Linux
 * 6.18 gt/intel_ggtt.c gen8_gmch_probe(): "phys_addr = BAR0 + len / 2"),
 * 8-byte entries, bit 0 present (gen8_ggtt_pte_encode()); intel_gart
 * writes them (X1: "Gen 8 GTT at 0xe9800000"). The register mapping of
 * intel_extreme_init() covers the whole BAR. The caller reads its size from
 * that device's own area and the GGTT size from that device's aperture,
 * once per walk, so two devices never share them. */
static bool
intel_ggtt_sizes(intel_info& info, uint64* barBytes, uint64* ggttBytes)
{
	if (info.device_type.Generation() < 8)
		return false;
	area_info registers;
	aperture_info aperture;
	if (get_area_info(info.registers_area, &registers) != B_OK
		|| gGART->get_aperture_info(info.aperture, &aperture) != B_OK)
		return false;
	*barBytes = registers.size;
	*ggttBytes = aperture.size;
	return true;
}


static bool
intel_ggtt_page(intel_info& info, uint64 barBytes, uint64 ggttBytes,
	uint64 offset, uint64* phys)
{
	if (info.device_type.Generation() < 8)
		return false;
	uint64 index = offset >> 12;
	if (offset >= ggttBytes || (index + 1) * 8 > barBytes / 2)
		return false;
	uint64 pte = *(volatile uint64*)(info.registers + barBytes / 2
		+ index * 8);
	if ((pte & INTEL_GEN8_PAGE_PRESENT) == 0)
		return false;
	*phys = pte & INTEL_GEN8_PTE_ADDRESS_MASK;
	return true;
}


/* What the plane shows, as the accelerant left it in shared_info. */
struct intel_scanout_mode {
	uint32	width;
	uint32	height;
	uint32	pitch;
	uint32	space;
	uint64	offset;
};


static void
intel_scanout_read(const intel_shared_info& shared, intel_scanout_mode& mode)
{
	mode.width = shared.current_mode.virtual_width;
	mode.height = shared.current_mode.virtual_height;
	mode.pitch = shared.bytes_per_row;
	mode.space = shared.current_mode.space;
	mode.offset = shared.frame_buffer_offset;
}


/* R5_GPU_SCANOUT_BO on Intel: the frame buffer the display plane shows, so
 * that app_server's compositor can write it with a Vulkan copy (the
 * scanout of M11 step 3b; on AMD it follows a PM4 copy). The plane reads
 * frame_buffer_offset in the GGTT.
 *
 * Only a frame buffer in ordinary memory is handed out, never one in
 * stolen memory: i915 binds its own front buffers (shmem) through the GGTT
 * for the plane and the PPGTT for the engines, and nothing in Linux 6.18
 * or the X1 trace shows the render engine writing stolen memory through a
 * PPGTT. With gpu_compositor_scanout true the accelerant allocates the frame
 * buffer outside stolen memory, in one physical run (mode.cpp). intel_gart
 * maps stolen memory at the start of the aperture (reserved_size), so an
 * offset below that is refused.
 *
 * The core maps the range as one physical run, so every page is checked to
 * follow the one before it. vramOffset is the GGTT offset, which
 * intel_vram_phys() turns back into a physical address. The core lets only
 * app_server ask. shared_info is the accelerant's and its accelerant_lock
 * is a userland lock the kernel cannot take, so the values are read, the
 * GGTT walked, and the values read again: a set_display_mode() in between
 * is refused (app_server asks again after its next mode change). */
static int
intel_scanout(void* cookie, uint32_t* width, uint32_t* height,
	uint32_t* bytesPerRow, uint32_t* format, uint64_t* vramOffset,
	uint64_t* bytes)
{
	intel_info* info = (intel_info*)cookie;
	if (info == NULL || info->shared_info == NULL || width == NULL
		|| height == NULL || bytesPerRow == NULL || format == NULL
		|| vramOffset == NULL || bytes == NULL)
		return B_ERROR;
	intel_scanout_mode mode;
	intel_scanout_read(*info->shared_info, mode);
	if (mode.width == 0 || mode.height == 0 || mode.pitch < mode.width * 4u
		|| (mode.pitch & 63u) != 0
		|| (mode.space != B_RGB32 && mode.space != B_RGBA32)
		|| (mode.offset & 4095u) != 0) {
		INTEL_KERNEL_LOG("scanout refused: mode %" B_PRIu32 " x %" B_PRIu32
			" pitch %" B_PRIu32 " space 0x%" B_PRIx32 " offset 0x%" B_PRIx64
			"\n", mode.width, mode.height, mode.pitch, mode.space,
			mode.offset);
		return B_ERROR;
	}
	aperture_info aperture;
	if (gGART->get_aperture_info(info->aperture, &aperture) != B_OK)
		return B_ERROR;
	if (mode.offset < aperture.reserved_size) {
		INTEL_KERNEL_LOG("scanout refused: GGTT 0x%" B_PRIx64 " is in stolen "
			"memory (the first 0x%" B_PRIxSIZE "); gpu_compositor_scanout true "
			"puts the frame buffer in RAM at the next mode change\n", mode.offset,
			aperture.reserved_size);
		return B_ERROR;
	}
	uint64 barBytes = 0;
	uint64 ggttBytes = 0;
	if (!intel_ggtt_sizes(*info, &barBytes, &ggttBytes))
		return B_ERROR;
	uint64 mapped = ((uint64)mode.pitch * mode.height + 4095u)
		& ~(uint64)4095u;
	if (mode.offset + mapped > ggttBytes) {
		INTEL_KERNEL_LOG("scanout refused: 0x%" B_PRIx64 " + 0x%" B_PRIx64
			" past the GGTT\n", mode.offset, mapped);
		return B_ERROR;
	}
	uint64 first = 0;
	for (uint64 page = 0; page < mapped; page += 4096) {
		uint64 phys = 0;
		bool present = intel_ggtt_page(*info, barBytes, ggttBytes,
			mode.offset + page, &phys);
		if (present && page == 0)
			first = phys;
		if (!present || phys != first + page) {
			INTEL_KERNEL_LOG("scanout refused: GGTT 0x%" B_PRIx64 " is not "
				"one physical run (page 0x%" B_PRIx64 ")\n", mode.offset,
				page);
			return B_ERROR;
		}
	}
	intel_scanout_mode again;
	intel_scanout_read(*info->shared_info, again);
	if (memcmp(&mode, &again, sizeof(mode)) != 0) {
		INTEL_KERNEL_LOG("scanout refused: the mode changed while it was "
			"read\n");
		return B_ERROR;
	}
	*width = mode.width;
	*height = mode.height;
	*bytesPerRow = mode.pitch;
	*format = mode.space;
	*vramOffset = mode.offset;
	*bytes = mapped;
	INTEL_KERNEL_LOG("scanout GGTT 0x%" B_PRIx64 " phys 0x%" B_PRIx64 " %"
		B_PRIu32 " x %" B_PRIu32 " pitch %" B_PRIu32 "\n", mode.offset, first,
		mode.width, mode.height, mode.pitch);
	return B_OK;
}


/* The physical address of a scanout offset (the GGTT offset that
 * intel_scanout() handed out). */
static int
intel_vram_phys(void* cookie, uint64_t byteOffset, uint64_t* phys)
{
	intel_info* info = (intel_info*)cookie;
	uint64 page = 0;
	uint64 barBytes = 0;
	uint64 ggttBytes = 0;
	if (info == NULL || phys == NULL
		|| !intel_ggtt_sizes(*info, &barBytes, &ggttBytes)
		|| !intel_ggtt_page(*info, barBytes, ggttBytes,
			byteOffset & ~(uint64)4095u, &page))
		return B_ERROR;
	*phys = page | (byteOffset & 4095u);
	return B_OK;
}


r5_gpu_backend_ops gR5GpuOps = {
	intel_device,			// device
	intel_read_reg,			// read_reg
	NULL,					// vram_bytes: no VRAM
	intel_vram_phys,		// vram_phys: the scanout only (#5434)
	NULL,					// vram_alloc
	NULL,					// vram_free
	intel_encode_pte,		// encode_pte
	intel_vm_map,			// vm_map
	intel_vm_lookup,		// vm_lookup
	NULL,					// map_prt: no sparse binding in phase 1
	intel_vm_flush,			// vm_flush
	intel_vmid_prepare,		// vmid_prepare
	intel_vmid_per_file,	// vmid_per_file
	intel_shared_vm,		// shared_vm
	NULL,					// file_vm_init
	intel_commit_dwords,	// commit_dwords
	intel_user_room,		// user_room
	intel_user_seen,		// user_seen
	intel_set_debug,		// set_debug
	intel_set_job_pasid,	// set_job_pasid
	NULL,					// set_file_root
	NULL,					// set_shared_root
	NULL,					// touch_root
	intel_user_submit,		// user_submit
	intel_get_info,			// get_info
	NULL,					// debug_switch
	intel_stage_p,			// stage_p
	intel_stage_u,			// stage_u
	NULL,					// stage_r1: AMD's
	intel_log_state,		// log_state
	intel_dump,				// dump
	intel_gtt_wc,			// gtt_wc
	intel_fault_take,		// fault_take
	NULL,					// map_vram
	NULL,					// ring_waited
	NULL,					// ring_fill
	intel_scanout,			// scanout (#5434)
	intel_reset,			// reset_mode2: the GT reset on Intel
	intel_restart,			// restart
	intel_selftest,			// selftest
	intel_hang_job,			// hang_job (I4)
	intel_fault_status,		// fault_status
	intel_hang_release,		// hang_release (I4)
	NULL,					// drop_copies: VRAM only
	NULL,					// file_vm_free
	NULL,					// vram_alloc_raw
	intel_irq_counts,		// irq_counts
	intel_log_prefix,		// log_prefix
	intel_va_fits,			// va_fits
	intel_ib_span,			// ib_span
	NULL,					// ib_children: the LLC keeps batches coherent
	intel_file_vm_create,	// file_vm_create
	intel_file_vm_destroy,	// file_vm_destroy
	intel_vm_pages,			// vm_pages
	intel_as_shared_id,		// as_shared_id
	intel_as_bind,			// as_bind
	intel_as_unbind,		// as_unbind
	intel_as_release,		// as_release
	intel_as_busy_until,	// as_busy_until
	intel_as_after_reset,	// as_after_reset
	intel_room_debug,		// room_debug
	intel_ih_counts,		// ih_counts
	intel_vm_capacity,		// vm_capacity
	NULL,					// read_sensors: no GPU thermometer (above)
	intel_read_activity,	// read_activity
	intel_buffer_limits,	// buffer_limits (boot i7)
	intel_wait_boost,		// wait_boost (boot i7d)
	NULL,					// vm_map_batch: flushed per table page
	intel_batches_coherent,	// batches_coherent (round 1, K11)
	intel_wait_boost_end,	// wait_boost_end (#5614 review)
};


// #pragma mark - start and stop


status_t
intel_gpu_kernel_start(intel_info& info)
{
	intel_gpu* gpu = info.render_gpu;
	if (gpu == NULL || !gpu->engine_started) {
		INTEL_KERNEL_LOG("off: the fence did not pass\n");
		return B_ERROR;
	}
	if (!gIntelGpuNode || info.id != 0) {
		INTEL_KERNEL_LOG("off: no render node (intel_kernel and gpu_render "
			"are read when the driver loads)\n");
		return B_NOT_ALLOWED;
	}

	memset(&sIntelBlock, 0, sizeof(sIntelBlock));
	sIntelBlock.size = (uint32)sizeof(sIntelBlock);
	sIntelBlock.version = R5_GPU_INTEL_INFO_VERSION;
	sIntelBlock.device_id = info.pci->device_id;
	sIntelBlock.revision = info.pci->revision;
	sIntelBlock.graphics_ver = gpu->device->graphics_version * 10;
	sIntelBlock.platform = gpu->device->platform;
	sIntelBlock.flags = gpu->device->has_llc ? R5_GPU_INTEL_HAS_LLC : 0;
	sIntelBlock.mocs_version = R5_GPU_INTEL_MOCS_GEN9;
	intel_read_topology(*gpu, sIntelBlock);
	sIntelBlock.ppgtt_bytes = kVaEnd;
	// What intel_gart maps of the GGTT (intel_extreme_init() hands the
	// same number to the accelerant)
	sIntelBlock.ggtt_bytes = info.shared_info->graphics_memory_size;
	sIntelBlock.engine_count = 1;
	sIntelBlock.engine[0].engine_class = R5_GPU_INTEL_ENGINE_RENDER;
	sIntelBlock.engine[0].engine_instance = 0;
	sIntelBlock.engine[0].ring = R5_GPU_INTEL_RING_RENDER;
	sTimestampHz = intel_read_timestamp_hz(*gpu);

	// I6: intel_power true (off by default) turns RPS and RC6 on; the
	// backend then holds forcewake only while the GT has work
	// The switch follows the device's row like the others (r5_gpu_checks.h).
	void* settings = load_driver_settings("intel_extreme");
	bool powerWanted = r5_gpu_switch_named(settings, "intel_power") != 0;
	if (settings != NULL)
		unload_driver_settings(settings);
	sAwake = true;
	sPowerOn = powerWanted && intel_gpu_power_start(*gpu, sTimestampHz)
		== B_OK;

	gpu_lock();
	// The I1b fence context's CSB entries are not a file's (see
	// intel_progress).
	intel_gpu_csb_events(*gpu, NULL, false);
	sIntelInfo = &info;
	memset(sVms, 0, sizeof(sVms));
	intel_clear_queue(0);
	sSequence = 0;
	sIntelGpu = gpu;
	gpu->kernel_on = true;
	gpu_unlock();
	intel_gpu_arm_user_interrupt(*gpu, true);
	// I6: nothing runs yet, so the GT parks at once
	gpu_lock();
	intel_park();
	gpu_unlock();
	intel_trace_timer_start();

	INTEL_KERNEL_LOG("R5 GPU interface on: /dev/gpu/intel_extreme/0, "
		"%" B_PRIu32 " address spaces, GGTT %" B_PRIu64 " MiB\n",
		(uint32)INTEL_GPU_MAX_VMS, sIntelBlock.ggtt_bytes >> 20);
	// Not release-supported: "gpu not available: not release-supported",
	// and every switch stays opt-in.
	r5_gpu_report_checks(0, 1, 1);
	return B_OK;
}


// The shutdown hook runs on the shutting-down thread while the backend may
// be in intel_progress() on another. It takes the GPU lock, waiting at most
// timeout so a holder stuck at shutdown does not stop the restart. With the
// interface off (fence boots) nothing else touches the GPU and forcewake
// is taken as at the first get, with the domain reset. With it on, the
// backend may hold forcewake (sAwake, or always without intel_power), so
// only an asleep GT is woken, without the reset (fw_domains_get: the reset
// is for the first get only).
bool
intel_gpu_kernel_shutdown_begin(intel_gpu& gpu, bigtime_t timeout)
{
	if (!gpu.kernel_on) {
		intel_gpu_forcewake_get(gpu);
		return false;
	}
	bigtime_t deadline = system_time() + timeout;
	bool locked = gpu_try_lock(timeout);
	if (locked && sResetting) {
		bigtime_t left = deadline - system_time();
		if (left <= 0 || !gpu_wait_reset_timeout(left)) {
			dprintf("intel_extreme: shutdown timed out waiting for "
				"GT reset\n");
		}
	}
	if (sPowerOn && !sAwake) {
		intel_gpu_forcewake_wake(gpu);
		sAwake = true;
	}
	return locked;
}


// After the stop and forcewake_put: the backend sees the interface off, so
// a retire pass that waited for the lock touches nothing.
void
intel_gpu_kernel_shutdown_end(intel_gpu& gpu, bool locked)
{
	if (!gpu.kernel_on)
		return;
	gpu.kernel_on = false;
	sAwake = false;
	sIdleSince = 0;
	intel_park_timer_cancel();
	intel_trace_timer_stop();
	if (locked)
		gpu_unlock();
}


void
intel_gpu_kernel_stop(intel_info& info)
{
	intel_gpu* gpu = info.render_gpu;
	if (gpu == NULL)
		return;
	gpu_lock();
	gpu_wait_reset();
	if (sIntelGpu != gpu) {
		gpu_unlock();
		return;
	}
	// I6: awake for the stop, then RPS and RC6 off
	intel_wake();
	gpu->kernel_on = false;
	// Every file is lost; the engine stops before the context memory goes,
	// as the GGTT is unmapped next (intel_extreme_uninit()).
	gpu_lost(sIntelInfo, "intel_extreme uninit");
	intel_gpu_arm_user_interrupt(*gpu, false);
	if (sPowerOn)
		intel_gpu_power_stop(*gpu);
	sPowerOn = false;
	intel_park_timer_cancel();
	intel_trace_timer_stop();
	sIdleSince = 0;
	intel_gpu_reset(*gpu, true);
	engine_forget();
	// after the reset no engine reaches a timed-out stage P or hang space
	intel_stage_left_close();
	intel_hang_close();
	for (uint32 i = 0; i < INTEL_GPU_MAX_VMS; i++) {
		intel_gpu_vm* vm = sVms[i];
		if (vm == NULL)
			continue;
		if (vm->dead) {
			vm_free(vm);
			continue;
		}
		// The file still holds its tables; its context goes now.
		if (vm->ctx_area >= B_OK)
			delete_area(vm->ctx_area);
		if (vm->ctx_base != 0)
			intel_free_memory(info, vm->ctx_base);
		vm->ctx_area = -1;
		vm->ctx_base = 0;
		vm->ctx_cpu = 0;
	}
	sIntelGpu = NULL;
	gpu_unlock();
	INTEL_KERNEL_LOG("R5 GPU interface off\n");
}


void
intel_gpu_kernel_interrupt()
{
	intel_gpu* gpu = sIntelGpu;
	if (gpu != NULL && gpu->kernel_on) {
		r5_gpu_retire_wake();
		if (atomic_get(&sIntelIrqWaiters) > 0 && gpu->fence_sem >= B_OK)
			release_sem_etc(gpu->fence_sem, 1, B_DO_NOT_RESCHEDULE);
	}
}
