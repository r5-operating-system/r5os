/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * GT interrupts for graphics version 9: the four GT banks behind the gen8
 * master interrupt register, whose handler (and MSI vector) the display
 * part of intel_extreme already installs. Values follow Linux 6.18
 * gt/intel_gt_irq.c (gen8_gt_irq_reset(), gen8_gt_irq_postinstall(),
 * gen8_gt_irq_handler()) and the X1 trace.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"


// Per engine: user interrupt, command streamer master error, context
// switch, semaphore wait (gen8_gt_irq_postinstall(): irqs | GT_CS_MASTER_
// ERROR_INTERRUPT, dmask = irqs | GT_CONTEXT_SWITCH_INTERRUPT | GT_WAIT_
// SEMAPHORE_INTERRUPT with irqs = GT_RENDER_USER_INTERRUPT).
static const uint32 kEngineIrqs = INTEL_GT_RENDER_USER_INTERRUPT
	| INTEL_GT_CS_MASTER_ERROR_INTERRUPT | INTEL_GT_CONTEXT_SWITCH_INTERRUPT
	| INTEL_GT_WAIT_SEMAPHORE_INTERRUPT;
// The bits that stay unmasked while nobody waits for a breadcrumb
// (engine->irq_keep_mask): RING_IMR 0xfffff6f7 in the trace.
static const uint32 kKeepMask = INTEL_GT_CS_MASTER_ERROR_INTERRUPT
	| INTEL_GT_CONTEXT_SWITCH_INTERRUPT | INTEL_GT_WAIT_SEMAPHORE_INTERRUPT;


static void
bank_off(intel_gpu& gpu, int bank)
{
	// gen8_gt_irq_reset() -> GEN8_IRQ_RESET_NDX(): IMR, IER, then IIR twice
	intel_gpu_write(gpu, INTEL_GEN8_GT_IMR(bank), ~0u);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IMR(bank));
	intel_gpu_write(gpu, INTEL_GEN8_GT_IER(bank), 0);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(bank), ~0u);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(bank));
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(bank), ~0u);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(bank));
}


static void
bank_on(intel_gpu& gpu, int bank, uint32 enable, uint32 unmask)
{
	// GEN8_IRQ_INIT_NDX(): the IIR must be clear, then IER, then IMR
	intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(bank), ~0u);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IER(bank), enable);
	intel_gpu_write(gpu, INTEL_GEN8_GT_IMR(bank), ~unmask);
	intel_gpu_read(gpu, INTEL_GEN8_GT_IMR(bank));
}


void
intel_gpu_irq_off(intel_gpu& gpu)
{
	gpu.irq_on = false;
	for (int bank = 0; bank < INTEL_GEN8_GT_BANKS; bank++)
		bank_off(gpu, bank);
}


void
intel_gpu_irq_on(intel_gpu& gpu)
{
	// gen8_gt_irq_postinstall(): all four bits enabled and unmasked per
	// engine; the user interrupt is gated in RING_IMR instead. That gives
	// IER 0x09090909 / IMR 0xf6f6f6f6 on banks 0 (RCS, BCS) and 1 (VCS0,
	// VCS1), nothing on bank 2 (PM, GuC), 0x909 / 0xfffff6f6 on bank 3
	// (VECS), as in the trace.
	const uint32 bank0 = kEngineIrqs << INTEL_GEN8_RCS_IRQ_SHIFT
		| kEngineIrqs << INTEL_GEN8_BCS_IRQ_SHIFT;
	const uint32 bank1 = kEngineIrqs << INTEL_GEN8_VCS0_IRQ_SHIFT
		| kEngineIrqs << INTEL_GEN8_VCS1_IRQ_SHIFT;
	const uint32 bank3 = kEngineIrqs << INTEL_GEN8_VECS_IRQ_SHIFT;

	bank_on(gpu, 0, bank0, bank0);
	bank_on(gpu, 1, bank1, bank1);
	bank_on(gpu, 2, 0, 0);
	bank_on(gpu, 3, bank3, bank3);

	gpu.irq_on = true;
}


int32
intel_gpu_handle_gt_interrupt(intel_gpu& gpu, uint32 master)
{
	int32 handled = B_HANDLED_INTERRUPT;

	// gen8_gt_irq_handler(): read each pending bank's IIR and write it back
	if ((master & (INTEL_GEN8_GT_RCS_IRQ | INTEL_GEN8_GT_BCS_IRQ)) != 0) {
		uint32 iir = intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(0));
		if (iir != 0) {
			intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(0), iir);
			atomic_add(&gpu.gt_interrupts, 1);
			// execlists_irq_handler() (gt/intel_execlists_submission.c):
			// a command streamer error stays masked until the reset, and
			// the reset comes from thread context (gpu_watchdog())
			if ((iir & (INTEL_GT_CS_MASTER_ERROR_INTERRUPT
					<< INTEL_GEN8_RCS_IRQ_SHIFT)) != 0) {
				uint32 eir = intel_gpu_read(gpu,
					INTEL_RING_EIR(INTEL_RENDER_RING_BASE)) & 0xffff;
				if (eir != 0) {
					intel_gpu_write(gpu,
						INTEL_RING_EMR(INTEL_RENDER_RING_BASE), ~0u);
					intel_gpu_write(gpu,
						INTEL_RING_EIR(INTEL_RENDER_RING_BASE), eir);
					atomic_or(&gpu.cs_error, (int32)eir);
					if (gpu.kernel_on) {
						intel_gpu_kernel_interrupt();
						handled = B_INVOKE_SCHEDULER;
					}
				}
			}
			bool user = (iir & (INTEL_GT_RENDER_USER_INTERRUPT
				<< INTEL_GEN8_RCS_IRQ_SHIFT)) != 0;
			if (user)
				atomic_add(&gpu.user_interrupts, 1);
			if (gpu.kernel_on) {
				// I2b: the R5 GPU core retires; a breadcrumb or a context
				// switch (the CSB has news) wakes its retire thread. The
				// fence run after a reset polls (intel_gpu_fence_run()).
				if (user || (iir & (INTEL_GT_CONTEXT_SWITCH_INTERRUPT
						<< INTEL_GEN8_RCS_IRQ_SHIFT)) != 0) {
					intel_gpu_kernel_interrupt();
					handled = B_INVOKE_SCHEDULER;
				}
			} else if (user && gpu.fence_sem >= B_OK) {
				release_sem_etc(gpu.fence_sem, 1, B_DO_NOT_RESCHEDULE);
				handled = B_INVOKE_SCHEDULER;
			}
		}
	}
	if ((master & (INTEL_GEN8_GT_VCS0_IRQ | INTEL_GEN8_GT_VCS1_IRQ)) != 0) {
		uint32 iir = intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(1));
		if (iir != 0)
			intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(1), iir);
	}
	if ((master & (INTEL_GEN8_GT_PM_IRQ | INTEL_GEN8_GT_GUC_IRQ)) != 0) {
		uint32 iir = intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(2));
		if (iir != 0) {
			// I6: mask PM events in IMR(2) before clearing IIR(2), as
			// Linux's gen8_gt_irq_handler() -> gen6_rps_irq_handler()
			if (gpu.power_on && gpu.kernel_on) {
				intel_gpu_power_interrupt(gpu, iir);
				handled = B_INVOKE_SCHEDULER;
			}
			intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(2), iir);
		}
	}
	if ((master & INTEL_GEN8_GT_VECS_IRQ) != 0) {
		uint32 iir = intel_gpu_read(gpu, INTEL_GEN8_GT_IIR(3));
		if (iir != 0)
			intel_gpu_write(gpu, INTEL_GEN8_GT_IIR(3), iir);
	}

	return handled;
}


// RING_IMR of the render engine: arm and disarm the user interrupt
// (gen8_logical_ring_enable_irq() / _disable_irq()).
void
intel_gpu_arm_user_interrupt(intel_gpu& gpu, bool arm)
{
	uint32 unmask = kKeepMask;
	if (arm)
		unmask |= INTEL_GT_RENDER_USER_INTERRUPT;
	intel_gpu_write(gpu, INTEL_RING_IMR(INTEL_RENDER_RING_BASE), ~unmask);
	intel_gpu_read(gpu, INTEL_RING_IMR(INTEL_RENDER_RING_BASE));
}
