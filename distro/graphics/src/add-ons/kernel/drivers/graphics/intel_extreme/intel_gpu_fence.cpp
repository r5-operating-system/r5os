/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Step I1b of docs/design/INTEL-GPU-PLAN.md: the first fence on the render
 * engine of a graphics version 9 GPU. Runs once when intel_extreme opens
 * the device with "intel_fence true" in its settings, after the display
 * interrupt (and its MSI vector) is installed. Every check writes one
 * syslog line "intel_fence: <check>: PASS" or "...: FAIL"; the last line is
 * "intel_fence: result PASS" or "intel_fence: result FAIL".
 *
 * When the fence does not land in time, the engine state is written to the
 * syslog, the GT is reset (the display engine is not in its reset domains)
 * and its interrupts masked, so the desktop goes on as without the switch.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"

#include <r5_shutdown.h>

#include <new>
#include <string.h>

#include "driver.h"


// The fence and the switch back to idle; a test, so a generous bound.
static const bigtime_t kFenceTimeout = 500000;
static const bigtime_t kIdleTimeout = 50000;
// gt/intel_gt_regs.h GFX_FLSH_CNTL_GEN6: GGTT writes are visible to the GPU
static const uint32 kGfxFlushControl = 0x101008;
// gt/intel_engine_regs.h HEAD_ADDR
static const uint32 kHeadAddressMask = 0x001ffffc;


static void
check(const char* name, bool pass, bool& allPassed)
{
	INTEL_GPU_LOG("%s: %s\n", name, pass ? "PASS" : "FAIL");
	if (!pass)
		allPassed = false;
}


static bool
context_idle(intel_gpu& gpu)
{
	volatile uint32* hwsp = intel_gpu_page(gpu, INTEL_GPU_PAGE_HWSP);
	uint32 write = hwsp[INTEL_HWS_CSB_WRITE_INDEX] & 0x7;
	if (write >= INTEL_GEN8_CSB_ENTRIES)
		return false;
	uint32 status = hwsp[INTEL_HWS_CSB_BUF0_INDEX + write * 2];
	return (status & INTEL_CTX_STATUS_ACTIVE_IDLE) != 0;
}


// Steps 1 to 5 up to the submit: forcewake, the probe resets, workarounds,
// MOCS, the kernel context and its ring, the engine and the GT interrupts.
// I2b runs it again as the restart after a reset.
void
intel_gpu_bring_up(intel_gpu& gpu, bool& allPassed)
{
	// 1. Forcewake, held for the whole stage
	status_t status = intel_gpu_forcewake_get(gpu);
	check("forcewake", status == B_OK, allPassed);

	// 2. Take over the GT the way Linux does at probe: reset, interrupts
	//    off, flush the GGTT, private PAT, and the second reset that also
	//    stops the engines, resets the GuC domain and the CSB pointers.
	status_t resetStatus = intel_gpu_reset(gpu, false);
	intel_gpu_irq_off(gpu);
	intel_gpu_write(gpu, kGfxFlushControl, 1);
	intel_gpu_write_pat(gpu);
	if (intel_gpu_reset(gpu, true) != B_OK)
		resetStatus = B_TIMED_OUT;
	check("reset", resetStatus == B_OK, allPassed);

	// 3. Workarounds and MOCS, read back
	status_t gtStatus = intel_gpu_gt_workarounds(gpu);
	status_t rcsStatus = intel_gpu_rcs_workarounds(gpu);
	check("workarounds", gtStatus == B_OK && rcsStatus == B_OK, allPassed);
	check("mocs", intel_gpu_mocs(gpu) == B_OK, allPassed);

	// 4. Context, ring and batches
	gpu.rpcs = intel_gpu_rpcs(gpu);
	INTEL_GPU_LOG("R_PWR_CLK_STATE 0x%08" B_PRIx32 "\n", gpu.rpcs);
	intel_gpu_build_ppgtt(gpu);
	intel_gpu_build_context(gpu);
	intel_gpu_build_ring(gpu);
	volatile uint32* target = intel_gpu_page(gpu, INTEL_GPU_PAGE_TARGET);
	target[0] = 0;

	// 5. Start the engine, turn the GT interrupts on
	intel_gpu_engine_start(gpu);
	intel_gpu_irq_on(gpu);
}


// Steps 5 to 8: submit the kernel context, wait for its breadcrumb, check.
bool
intel_gpu_fence_run(intel_gpu& gpu, bool& allPassed)
{
	int32 userBefore = gpu.user_interrupts;
	intel_gpu_submit(gpu);

	// 6. Wait for the breadcrumb: the interrupt releases the semaphore; the
	//    status page is polled too, so a missing interrupt shows as such
	//    and not as a hang.
	volatile uint32* hwsp = intel_gpu_page(gpu, INTEL_GPU_PAGE_HWSP);
	bigtime_t start = system_time();
	bigtime_t deadline = start + kFenceTimeout;
	bool landed = false;
	while (system_time() < deadline) {
		acquire_sem_etc(gpu.fence_sem, 1, B_RELATIVE_TIMEOUT, 1000);
		if (hwsp[INTEL_GEM_HWS_SEQNO] == gpu.seqno) {
			landed = true;
			break;
		}
	}
	bigtime_t elapsed = system_time() - start;
	if (landed) {
		bigtime_t idleDeadline = system_time() + kIdleTimeout;
		while (!context_idle(gpu) && system_time() < idleDeadline)
			snooze(1000);
	}
	intel_gpu_arm_user_interrupt(gpu, false);

	INTEL_GPU_LOG("seqno slot 0x%08" B_PRIx32 " after %" B_PRIdBIGTIME
		" us, %" B_PRId32 " user and %" B_PRId32 " GT interrupts\n",
		hwsp[INTEL_GEM_HWS_SEQNO], elapsed, gpu.user_interrupts,
		gpu.gt_interrupts);

	// 7. The checks
	uint32 entries;
	uint32 events = intel_gpu_csb_events(gpu, &entries);
	volatile uint32* regs = intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT + 1);
	uint32 savedHead = regs[INTEL_CTX_RING_HEAD] & kHeadAddressMask;
	INTEL_GPU_LOG("context: %" B_PRIu32 " CSB entries, events 0x%" B_PRIx32
		", saved ring head 0x%" B_PRIx32 ", tail 0x%" B_PRIx32 "\n", entries,
		events, savedHead, gpu.ring_tail);
	check("context", landed
		&& (events & INTEL_CTX_STATUS_IDLE_ACTIVE) != 0
		&& (events & INTEL_CTX_STATUS_ACTIVE_IDLE) != 0
		&& savedHead == gpu.ring_tail, allPassed);

	volatile uint32* target = intel_gpu_page(gpu, INTEL_GPU_PAGE_TARGET);
	uint32 scratch = target[0];
	INTEL_GPU_LOG("scratch 0x%08" B_PRIx32 "\n", scratch);
	check("scratch 0xDEADBEEF", scratch == 0xdeadbeef, allPassed);

	check("MSI breadcrumb", landed && gpu.info->use_msi
		&& gpu.user_interrupts > userBefore, allPassed);

	// I3c: the saved image of a passed run is the default context image
	if (landed && allPassed)
		intel_gpu_record_default(gpu);

	// 8. Timeout path: state into the syslog, reset, interrupts off
	if (!landed) {
		intel_gpu_dump_engine(gpu, "fence timeout");
		intel_gpu_reset(gpu, true);
		gpu.engine_started = false;
		INTEL_GPU_LOG("timeout: GT reset, display untouched\n");
	}
	return landed;
}


// I5: the stop at shutdown (docs/GRAPHICS.md, "Intel GPU interface on
// Gen 9"). Haiku calls no driver before a restart, so the render engine,
// the GT interrupts and forcewake ran on into the firmware's start. Linux
// stops them in i915_driver_shutdown(): intel_gt_suspend_prepare() and
// intel_gt_suspend_late() (gt/intel_gt_pm.c) turn RC6 off, the GT
// interrupts off, and sanitize the GT with a full reset. Not in the trace
// (it ends while Linux runs); the reset is the same handshake as at load,
// which is. Nothing is freed: the machine restarts or powers off next.
// The display engine is not in the reset domains, so the picture stays.
static bool sShutdownHooked = false;


static void
intel_gpu_shutdown_hook(bool reboot, void* cookie)
{
	intel_gpu* gpu = (intel_gpu*)cookie;
	if (gpu == NULL || !gpu->engine_started)
		return;
	// The GPU lock (at most 500 ms) and forcewake, without the domain
	// reset while the backend holds it (intel_gpu_r5.cpp)
	bool locked = intel_gpu_kernel_shutdown_begin(*gpu, 500000);
	bool interface = gpu->kernel_on;
	// I6: RPS and RC6 off (intel_rps_disable(), intel_rc6_disable()),
	// also when intel_power never turned them on
	intel_gpu_power_stop(*gpu);
	intel_gpu_irq_off(*gpu);
	status_t status = intel_gpu_reset(*gpu, true);
	intel_gpu_forcewake_put(*gpu);
	intel_gpu_kernel_shutdown_end(*gpu, locked);
	dprintf("intel_extreme: shutdown gpu stop %s, rc6 off, irq off, GT reset "
		"%s%s\n", reboot ? "reboot" : "power off",
		status == B_OK ? "ok" : "timeout",
		interface && !locked ? ", GPU lock not taken" : "");
}


status_t
intel_gpu_fence_start(intel_info& info, bool keepRunning)
{
	const uint16 deviceID = info.pci->device_id;
	const intel_gpu_device* device = intel_gpu_find_device(deviceID);
	if (device == NULL) {
		INTEL_GPU_LOG("device 0x%04x is not in the table, skipped\n", deviceID);
		INTEL_GPU_LOG("result FAIL\n");
		return B_NOT_SUPPORTED;
	}

	intel_gpu* gpu = new(std::nothrow) intel_gpu;
	if (gpu == NULL)
		return B_NO_MEMORY;
	memset(gpu, 0, sizeof(intel_gpu));
	gpu->info = &info;
	gpu->device = device;
	gpu->fence_sem = create_sem(0, "intel fence");
	gpu->cpu_area = -1;
	gpu->default_area = -1;

	status_t status = intel_allocate_memory(info,
		INTEL_GPU_PAGE_COUNT * B_PAGE_SIZE, 0, B_APERTURE_NEED_PHYSICAL,
		&gpu->base, &gpu->physical);
	if (status != B_OK) {
		INTEL_GPU_LOG("no aperture memory (%s)\n", strerror(status));
		INTEL_GPU_LOG("result FAIL\n");
		delete_sem(gpu->fence_sem);
		delete gpu;
		return status;
	}
	gpu->ggtt = gpu->base - info.aperture_base;

	// The kernel's own view of these pages. intel_gart maps the aperture
	// with user access for the accelerant, so writing through gpu->base
	// faults under SMAP (X1 stick, 12 Dec 2026). Write-back, as Linux maps
	// rings and contexts on a GPU with a last-level cache
	// (i915_coherent_map_type() -> I915_MAP_WB); the GGTT entries use PAT
	// index 0 (write-back, LLC), so the GPU snoops the CPU caches. It is
	// also the type of the kernel's own map of this RAM, so no alias of
	// another memory type exists.
	void* cpu = NULL;
	gpu->cpu_area = map_physical_memory("intel gpu backend",
		gpu->physical, INTEL_GPU_PAGE_COUNT * B_PAGE_SIZE,
		B_ANY_KERNEL_ADDRESS | B_WRITE_BACK_MEMORY,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &cpu);
	if (gpu->cpu_area < B_OK) {
		status = gpu->cpu_area;
		INTEL_GPU_LOG("no kernel mapping of the pages (%s)\n",
			strerror(status));
		INTEL_GPU_LOG("result FAIL\n");
		intel_free_memory(info, gpu->base);
		delete_sem(gpu->fence_sem);
		delete gpu;
		return status;
	}
	gpu->cpu = (addr_t)cpu;
	// I2b: the breadcrumb slots of the address spaces start at 0
	memset(intel_gpu_page(*gpu, INTEL_GPU_PAGE_FENCES), 0, B_PAGE_SIZE);
	info.render_gpu = gpu;

	INTEL_GPU_LOG("%s (0x%04x, graphics version %u): %d pages at GGTT 0x%08"
		B_PRIx32 ", physical 0x%" B_PRIxPHYSADDR ", %s irq %u\n", device->name,
		deviceID, device->graphics_version, (int)INTEL_GPU_PAGE_COUNT,
		gpu->ggtt, gpu->physical, info.use_msi ? "MSI" : "legacy", info.irq);

	bool allPassed = true;
	intel_gpu_bring_up(*gpu, allPassed);
	intel_gpu_fence_run(*gpu, allPassed);

	if (!keepRunning || !allPassed) {
		// The engine stays idle on its context; GT interrupts go off until
		// a later step needs them, forcewake is released.
		intel_gpu_irq_off(*gpu);
		intel_gpu_forcewake_put(*gpu);
	}
	// I2b keeps the engine, the GT interrupts and forcewake on; the R5 GPU
	// interface (intel_gpu_r5.cpp) arms the user interrupt. I5: they are
	// stopped before a restart or power off.
	if (keepRunning && allPassed && !sShutdownHooked
		&& r5_register_shutdown_hook(intel_gpu_shutdown_hook, gpu) == B_OK)
		sShutdownHooked = true;

	INTEL_GPU_LOG("result %s\n", allPassed ? "PASS" : "FAIL");
	return allPassed ? B_OK : B_ERROR;
}


// Called when intel_gpu_fence_start(info, true) succeeded but
// intel_gpu_kernel_start(info) failed: drop GT interrupts, forcewake and
// the shutdown hook so they do not stay on without a running interface.
void
intel_gpu_fence_release(intel_info& info)
{
	intel_gpu* gpu = info.render_gpu;
	if (gpu == NULL)
		return;
	if (sShutdownHooked) {
		r5_unregister_shutdown_hook(intel_gpu_shutdown_hook, gpu);
		sShutdownHooked = false;
	}
	intel_gpu_irq_off(*gpu);
	intel_gpu_forcewake_put(*gpu);
}


void
intel_gpu_fence_stop(intel_info& info)
{
	intel_gpu* gpu = info.render_gpu;
	if (gpu == NULL)
		return;
	if (sShutdownHooked) {
		r5_unregister_shutdown_hook(intel_gpu_shutdown_hook, gpu);
		sShutdownHooked = false;
	}

	// Linux at driver removal: back to the state of a fresh boot
	intel_gpu_forcewake_get(*gpu);
	intel_gpu_irq_off(*gpu);
	if (gpu->engine_started)
		intel_gpu_reset(*gpu, true);
	intel_gpu_forcewake_put(*gpu);

	info.render_gpu = NULL;
	if (gpu->default_area >= B_OK)
		delete_area(gpu->default_area);
	delete_area(gpu->cpu_area);
	intel_free_memory(info, gpu->base);
	delete_sem(gpu->fence_sem);
	delete gpu;
}
