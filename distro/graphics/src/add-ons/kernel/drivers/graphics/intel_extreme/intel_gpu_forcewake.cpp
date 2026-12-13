/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Forcewake for graphics version 9: keep the GT, render and media power
 * wells awake while the backend touches their registers. The order and the
 * values follow Linux 6.18 intel_uncore.c (fw_domains_reset(),
 * fw_domains_get_with_fallback(), fw_domains_put()) and the X1 trace:
 * reset all three, then GT, render and media each wait for a clear ack,
 * write the kernel bit, and wait for the ack.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"


struct forcewake_domain {
	uint32		set;
	uint32		ack;
	const char*	name;
};

static const forcewake_domain kForcewakeDomains[] = {
	{ INTEL_FORCEWAKE_GT_GEN9, INTEL_FORCEWAKE_ACK_GT_GEN9, "gt" },
	{ INTEL_FORCEWAKE_RENDER_GEN9, INTEL_FORCEWAKE_ACK_RENDER_GEN9, "render" },
	{ INTEL_FORCEWAKE_MEDIA_GEN9, INTEL_FORCEWAKE_ACK_MEDIA_GEN9, "media" },
};

// intel_uncore.c FORCEWAKE_ACK_TIMEOUT_MS
static const bigtime_t kForcewakeAckTimeout = 50000;


status_t
intel_gpu_forcewake_get(intel_gpu& gpu)
{
	// fw_domains_reset(): every domain to a known released state
	for (size_t i = 0; i < B_COUNT_OF(kForcewakeDomains); i++)
		intel_gpu_write(gpu, kForcewakeDomains[i].set, INTEL_FORCEWAKE_RESET);

	status_t status = B_OK;
	for (size_t i = 0; i < B_COUNT_OF(kForcewakeDomains); i++) {
		const forcewake_domain& domain = kForcewakeDomains[i];
		uint32 ack;
		if (!intel_gpu_wait(gpu, domain.ack, INTEL_FORCEWAKE_KERNEL, 0,
				kForcewakeAckTimeout, &ack)) {
			INTEL_GPU_LOG("forcewake %s: ack 0x%08" B_PRIx32 " did not clear\n",
				domain.name, ack);
		}
		intel_gpu_write(gpu, domain.set,
			INTEL_MASKED_ENABLE(INTEL_FORCEWAKE_KERNEL));
		if (!intel_gpu_wait(gpu, domain.ack, INTEL_FORCEWAKE_KERNEL,
				INTEL_FORCEWAKE_KERNEL, kForcewakeAckTimeout, &ack)) {
			INTEL_GPU_LOG("forcewake %s: no ack (0x%08" B_PRIx32 ")\n",
				domain.name, ack);
			status = B_TIMED_OUT;
		} else {
			INTEL_GPU_LOG("forcewake %s: ack 0x%08" B_PRIx32 "\n", domain.name,
				ack);
		}
	}
	return status;
}


void
intel_gpu_forcewake_put(intel_gpu& gpu)
{
	for (size_t i = 0; i < B_COUNT_OF(kForcewakeDomains); i++) {
		intel_gpu_write(gpu, kForcewakeDomains[i].set,
			INTEL_MASKED_DISABLE(INTEL_FORCEWAKE_KERNEL));
	}
}


// I6: the GT wakes from RC6 for the next work. As fw_domains_get_with_
// fallback(): each domain waits for its ack to clear, sets the kernel bit
// and waits for the ack; no domain reset (that is the first get only).
// Runs for every unpark, so only a failure is logged.
status_t
intel_gpu_forcewake_wake(intel_gpu& gpu)
{
	status_t status = B_OK;
	for (size_t i = 0; i < B_COUNT_OF(kForcewakeDomains); i++) {
		const forcewake_domain& domain = kForcewakeDomains[i];
		uint32 ack;
		if (!intel_gpu_wait(gpu, domain.ack, INTEL_FORCEWAKE_KERNEL, 0,
				kForcewakeAckTimeout, &ack)) {
			INTEL_GPU_LOG("forcewake %s: ack 0x%08" B_PRIx32 " did not clear\n",
				domain.name, ack);
		}
		intel_gpu_write(gpu, domain.set,
			INTEL_MASKED_ENABLE(INTEL_FORCEWAKE_KERNEL));
		if (!intel_gpu_wait(gpu, domain.ack, INTEL_FORCEWAKE_KERNEL,
				INTEL_FORCEWAKE_KERNEL, kForcewakeAckTimeout, &ack)) {
			INTEL_GPU_LOG("forcewake %s: no ack (0x%08" B_PRIx32 ")\n",
				domain.name, ack);
			status = B_TIMED_OUT;
		}
	}
	return status;
}
