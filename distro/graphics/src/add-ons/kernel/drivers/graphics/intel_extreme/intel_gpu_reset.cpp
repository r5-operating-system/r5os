/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Full GT reset for graphics version 9, as Linux 6.18 does it when it takes
 * over the GPU (intel_gt_sanitize() and __intel_gt_reset() in
 * gt/intel_reset.c, intel_engine_stop_cs() in gt/intel_engine_cs.c,
 * reset_csb_pointers() in gt/intel_execlists_submission.c). The backend
 * runs it at start, again when the fence does not land in time, and at
 * the end: the display engine is not part of these reset domains, so the
 * desktop keeps its picture.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"


static const uint32 kEngineBases[] = {
	INTEL_RENDER_RING_BASE,
	INTEL_BLT_RING_BASE,
	INTEL_BSD_RING_BASE,
	INTEL_VEBOX_RING_BASE,
};
static const char* const kEngineNames[] = { "rcs0", "bcs0", "vcs0", "vecs0" };

// intel_engine_stop_cs(): 1000 us; gen8_engine_reset_prepare(): 700 us;
// gen6_hw_domain_reset(): 500 us, two rounds, then 50 us.
static const bigtime_t kStopTimeout = 1000;
static const bigtime_t kReadyTimeout = 700;
static const bigtime_t kDomainTimeout = 500;

// reset_csb_pointers(): read and write pointers to the last entry (5)
static const uint32 kCsbPointerReset = 0xffff0505;


static void
clear_errors(intel_gpu& gpu)
{
	// gt/intel_gt.c intel_gt_clear_errors(), graphics version 9 part
	intel_gpu_write(gpu, INTEL_PGTBL_ER, 0);
	intel_gpu_write(gpu, INTEL_IPEIR_I965, 0);
	intel_gpu_write(gpu, INTEL_RING_EIR(INTEL_RENDER_RING_BASE), 0);
	uint32 fault = intel_gpu_read(gpu, INTEL_GEN8_RING_FAULT_REG);
	intel_gpu_write(gpu, INTEL_GEN8_RING_FAULT_REG,
		fault & ~INTEL_RING_FAULT_VALID);
}


static void
stop_engine(intel_gpu& gpu, uint32 base, const char* name)
{
	intel_gpu_write(gpu, INTEL_RING_MI_MODE(base),
		INTEL_MASKED_ENABLE(INTEL_STOP_RING));
	uint32 mode;
	if (!intel_gpu_wait(gpu, INTEL_RING_MI_MODE(base), INTEL_MODE_IDLE,
			INTEL_MODE_IDLE, kStopTimeout, &mode)) {
		INTEL_GPU_LOG("%s did not idle (MI_MODE 0x%08" B_PRIx32 ")\n", name,
			mode);
	}
	intel_gpu_read(gpu, INTEL_RING_MI_MODE(base));
}


static void
prepare_engine(intel_gpu& gpu, uint32 base, const char* name)
{
	// gen8_engine_reset_prepare()
	uint32 control = intel_gpu_read(gpu, INTEL_RING_RESET_CTL(base));
	uint32 request;
	uint32 mask;
	uint32 ack;
	if ((control & INTEL_RESET_CTL_CAT_ERROR) != 0) {
		request = INTEL_MASKED_DISABLE(INTEL_RESET_CTL_CAT_ERROR);
		mask = INTEL_RESET_CTL_CAT_ERROR;
		ack = 0;
	} else if ((control & INTEL_RESET_CTL_READY_TO_RESET) == 0) {
		request = INTEL_MASKED_ENABLE(INTEL_RESET_CTL_REQUEST_RESET);
		mask = INTEL_RESET_CTL_READY_TO_RESET;
		ack = INTEL_RESET_CTL_READY_TO_RESET;
	} else
		return;

	intel_gpu_write(gpu, INTEL_RING_RESET_CTL(base), request);
	uint32 last;
	if (!intel_gpu_wait(gpu, INTEL_RING_RESET_CTL(base), mask, ack,
			kReadyTimeout, &last)) {
		INTEL_GPU_LOG("%s: reset not ready (RESET_CTL 0x%08" B_PRIx32 ")\n",
			name, last);
	}
}


static bool
domain_reset(intel_gpu& gpu, uint32 domains)
{
	// gen6_hw_domain_reset()
	bool ok = true;
	for (int round = 0; round < 2; round++) {
		intel_gpu_write(gpu, INTEL_GEN6_GDRST, domains);
		uint32 last;
		if (!intel_gpu_wait(gpu, INTEL_GEN6_GDRST, domains, 0, kDomainTimeout,
				&last)) {
			INTEL_GPU_LOG("GDRST 0x%" B_PRIx32 " did not clear (0x%08" B_PRIx32
				")\n", domains, last);
			ok = false;
			break;
		}
	}
	spin(50);
	return ok;
}


static void
reset_csb_pointers(intel_gpu& gpu, uint32 base)
{
	// reset_csb_pointers(), twice per engine as in the trace
	intel_gpu_write(gpu, INTEL_RING_CONTEXT_STATUS_PTR(base), kCsbPointerReset);
	intel_gpu_write(gpu, INTEL_RING_CONTEXT_STATUS_PTR(base), kCsbPointerReset);
}


static bool
full_reset(intel_gpu& gpu)
{
	// __intel_gt_reset(ALL_ENGINES): gen8_engine_reset_prepare() per
	// engine, GDRST full, gen8_engine_reset_cancel() per engine
	for (size_t i = 0; i < B_COUNT_OF(kEngineBases); i++)
		prepare_engine(gpu, kEngineBases[i], kEngineNames[i]);

	bool ok = domain_reset(gpu, INTEL_GRDOM_FULL);

	for (size_t i = 0; i < B_COUNT_OF(kEngineBases); i++) {
		intel_gpu_write(gpu, INTEL_RING_RESET_CTL(kEngineBases[i]),
			INTEL_MASKED_DISABLE(INTEL_RESET_CTL_REQUEST_RESET));
	}
	return ok;
}


status_t
intel_gpu_reset(intel_gpu& gpu, bool stopFirst)
{
	// intel_gt_clear_error_registers(): Linux clears them at takeover and
	// in intel_gt_handle_error() before a hang reset
	for (size_t i = 0; i < B_COUNT_OF(kEngineBases); i++)
		intel_gpu_write(gpu, INTEL_RING_HWSTAM(kEngineBases[i]), ~0u);
	clear_errors(gpu);

	if (!stopFirst)
		return full_reset(gpu) ? B_OK : B_TIMED_OUT;

	// Intel A (13 Dec 2026): the second sanitize of the trace
	// (133.543604 to 133.544723), step by step:
	// 1. a full reset, then the CSB pointers of every engine
	bool ok = full_reset(gpu);
	for (size_t i = 0; i < B_COUNT_OF(kEngineBases); i++)
		reset_csb_pointers(gpu, kEngineBases[i]);

	// 2. the GuC is not loaded; Linux resets its domain anyway
	//    (intel_uc_reset_prepare() -> __intel_gt_reset(GUC))
	domain_reset(gpu, INTEL_GEN9_GRDOM_GUC);

	// 3. per engine: execlists_reset_prepare() -> intel_engine_stop_cs(),
	//    then execlists_sanitize() -> reset_csb_pointers()
	for (size_t i = 0; i < B_COUNT_OF(kEngineBases); i++) {
		stop_engine(gpu, kEngineBases[i], kEngineNames[i]);
		reset_csb_pointers(gpu, kEngineBases[i]);
	}

	// 4. the full reset of intel_gt_sanitize(), then the CSB pointers again
	//    (execlists_reset_finish() path)
	if (!full_reset(gpu))
		ok = false;
	for (size_t i = 0; i < B_COUNT_OF(kEngineBases); i++)
		reset_csb_pointers(gpu, kEngineBases[i]);

	return ok ? B_OK : B_TIMED_OUT;
}


void
intel_gpu_dump_engine(intel_gpu& gpu, const char* why)
{
	const uint32 base = INTEL_RENDER_RING_BASE;
	INTEL_GPU_LOG("rcs0 state (%s):\n", why);
	INTEL_GPU_LOG("  HEAD 0x%08" B_PRIx32 " TAIL 0x%08" B_PRIx32 " START 0x%08"
		B_PRIx32 " CTL 0x%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_RING_HEAD(base)),
		intel_gpu_read(gpu, INTEL_RING_TAIL(base)),
		intel_gpu_read(gpu, INTEL_RING_START(base)),
		intel_gpu_read(gpu, INTEL_RING_CTL(base)));
	INTEL_GPU_LOG("  ACTHD 0x%08" B_PRIx32 " IPEHR 0x%08" B_PRIx32
		" INSTDONE 0x%08" B_PRIx32 " MI_MODE 0x%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_RING_ACTHD(base)),
		intel_gpu_read(gpu, INTEL_RING_IPEHR(base)),
		intel_gpu_read(gpu, INTEL_RING_INSTDONE(base)),
		intel_gpu_read(gpu, INTEL_RING_MI_MODE(base)));
	INTEL_GPU_LOG("  EXECLIST_STATUS 0x%08" B_PRIx32 "_%08" B_PRIx32
		" CSB_PTR 0x%08" B_PRIx32 " ESR 0x%08" B_PRIx32 " EIR 0x%08" B_PRIx32
		"\n",
		intel_gpu_read(gpu, INTEL_RING_EXECLIST_STATUS_HI(base)),
		intel_gpu_read(gpu, INTEL_RING_EXECLIST_STATUS_LO(base)),
		intel_gpu_read(gpu, INTEL_RING_CONTEXT_STATUS_PTR(base)),
		intel_gpu_read(gpu, INTEL_RING_ESR(base)),
		intel_gpu_read(gpu, INTEL_RING_EIR(base)));
	INTEL_GPU_LOG("  PGTBL_ER 0x%08" B_PRIx32 " IPEIR 0x%08" B_PRIx32
		" RING_FAULT 0x%08" B_PRIx32 " GT_IIR0 0x%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_PGTBL_ER),
		intel_gpu_read(gpu, INTEL_IPEIR_I965),
		intel_gpu_read(gpu, INTEL_GEN8_RING_FAULT_REG),
		intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(0)));
	// Intel A (13 Dec 2026): the rest of what i915's error capture reads
	// for an engine (i915_gpu_error.c engine_record_registers())
	INTEL_GPU_LOG("  ACTHD 0x%08" B_PRIx32 "_%08" B_PRIx32 " BBADDR 0x%08"
		B_PRIx32 "_%08" B_PRIx32 " BBSTATE 0x%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_RING_ACTHD_UDW(base)),
		intel_gpu_read(gpu, INTEL_RING_ACTHD(base)),
		intel_gpu_read(gpu, INTEL_RING_BBADDR_UDW(base)),
		intel_gpu_read(gpu, INTEL_RING_BBADDR(base)),
		intel_gpu_read(gpu, INTEL_RING_BBSTATE(base)));
	INTEL_GPU_LOG("  DMA_FADD 0x%08" B_PRIx32 "_%08" B_PRIx32 " INSTPS 0x%08"
		B_PRIx32 " RING_MODE 0x%08" B_PRIx32 " HWS_PGA 0x%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_RING_DMA_FADD_UDW(base)),
		intel_gpu_read(gpu, INTEL_RING_DMA_FADD(base)),
		intel_gpu_read(gpu, INTEL_RING_INSTPS(base)),
		intel_gpu_read(gpu, INTEL_RING_MODE_GEN7(base)),
		intel_gpu_read(gpu, INTEL_RING_HWS_PGA(base)));
	INTEL_GPU_LOG("  PDP0 0x%08" B_PRIx32 "_%08" B_PRIx32 " EMR 0x%08"
		B_PRIx32 " ERROR 0x%08" B_PRIx32 " DONE 0x%08" B_PRIx32
		" SC_INSTDONE 0x%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_GEN8_RING_PDP_UDW(base, 0)),
		intel_gpu_read(gpu, INTEL_GEN8_RING_PDP_LDW(base, 0)),
		intel_gpu_read(gpu, INTEL_RING_EMR(base)),
		intel_gpu_read(gpu, INTEL_ERROR_GEN6),
		intel_gpu_read(gpu, INTEL_DONE_REG),
		intel_gpu_read(gpu, INTEL_GEN7_SC_INSTDONE));
	INTEL_GPU_LOG("  FAULT_TLB_DATA 0x%08" B_PRIx32 "_%08" B_PRIx32 "\n",
		intel_gpu_read(gpu, INTEL_GEN8_FAULT_TLB_DATA1),
		intel_gpu_read(gpu, INTEL_GEN8_FAULT_TLB_DATA0));
}
