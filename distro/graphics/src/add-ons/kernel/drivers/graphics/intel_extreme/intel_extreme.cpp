/*
 * Copyright 2006-2018, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Alexander von Gluck IV, kallisti5@unixzen.com
 *		Adrien Destugues, pulkomandy@pulkomandy.tk
 */


#include "intel_extreme.h"

#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

#include <boot_item.h>
#include <driver_settings.h>
#include <util/AreaKeeper.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// AutoLock.h asks for <lock.h> and gets the graphics one here (guard LOCK_H);
// this is the kernel's.
#include <kernel/lock.h>
#include <util/AutoLock.h>
// SPDX-SnippetEnd
#include <util/kernel_cpp.h>

#include <vesa_info.h>

#include "driver.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "intel_gpu.h"
#include "intel_gpu_regs.h"
// SPDX-SnippetEnd
#include "power.h"
#include "utility.h"


#define TRACE_INTELEXTREME
#ifdef TRACE_INTELEXTREME
#	define TRACE(x...) dprintf("intel_extreme: " x)
#else
#	define TRACE(x) ;
#endif

#define ERROR(x...) dprintf("intel_extreme: " x)
#define CALLED(x...) TRACE("intel_extreme: CALLED %s\n", __PRETTY_FUNCTION__)


static void
init_overlay_registers(overlay_registers* _registers)
{
	user_memset(_registers, 0, B_PAGE_SIZE);

	overlay_registers registers;
	memset(&registers, 0, sizeof(registers));
	registers.contrast_correction = 0x48;
	registers.saturation_cos_correction = 0x9a;
		// this by-passes contrast and saturation correction

	user_memcpy(_registers, &registers, sizeof(overlay_registers));
}


static void
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
read_settings(uint16 deviceID, bool& hardwareCursor, bool& renderRing,
	bool& renderFence, bool& renderKernel)
// SPDX-SnippetEnd
{
	hardwareCursor = false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	renderRing = false;
	renderFence = false;
	renderKernel = false;
// SPDX-SnippetEnd

	void* settings = load_driver_settings("intel_extreme");
	if (settings != NULL) {
		hardwareCursor = get_driver_boolean_parameter(settings,
			"hardware_cursor", true, true);

		unload_driver_settings(settings);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The three switches follow the device's row (intel_gpu_switch,
	// r5_gpu_checks.h): off unless named, as long as no Intel row is
	// release-supported; "gpu false" turns them off.
	// intel_ring true keeps the render engine for the R5 GPU backend
	// (docs/design/INTEL-GPU-PLAN.md, I1a): no legacy ring, so the
	// accelerant offers no 2D and no overlay hooks.
	// intel_fence true (I1b) wakes the render engine and lands one fence
	// (intel_gpu_fence.cpp); it needs the engine, so it turns intel_ring on
	// with it. intel_kernel true (I2b) keeps the engine running after that
	// fence for the R5 GPU interface (intel_gpu_r5.cpp); it needs the
	// fence, so it turns intel_fence on with it. The render node is
	// published only when gpu_render is true as well (driver.cpp).
	settings = load_driver_settings("intel_extreme");
	renderRing = intel_gpu_switch(settings, deviceID, "intel_ring") != 0;
	renderFence = intel_gpu_switch(settings, deviceID, "intel_fence") != 0;
	renderKernel = intel_gpu_switch(settings, deviceID, "intel_kernel") != 0;
	bool haveSettings = settings != NULL;
	if (settings != NULL)
		unload_driver_settings(settings);
	if (renderKernel)
		renderFence = true;
	if (renderFence)
		renderRing = true;
	// X1 stick 1 of 15 Dec 2026: the stick had no intel_extreme file, so
	// every switch was off and the log said nothing about the render
	// engine. One line says what the driver read, for a device of the
	// table (intel_gpu_device.cpp).
	if (intel_gpu_find_device(deviceID) != NULL) {
		ERROR("intel_gpu: switches ring %d fence %d kernel %d (%s)\n",
			renderRing, renderFence, renderKernel,
			haveSettings ? "intel_extreme settings"
				: "no intel_extreme settings file: all off");
	}
// SPDX-SnippetEnd
}


static int32
release_vblank_sem(intel_info &info)
{
	int32 count;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	if (get_sem_count(info.vblank_sem, &count) == B_OK
		&& count < 0) {
		release_sem_etc(info.vblank_sem, -count,
			B_DO_NOT_RESCHEDULE);
// SPDX-SnippetEnd
		return B_INVOKE_SCHEDULER;
	}

	return B_HANDLED_INTERRUPT;
}


static void
gen8_enable_interrupts(intel_info& info, pipe_index pipe, bool enable)
{
	ASSERT(pipe != INTEL_PIPE_ANY);
	ASSERT(info.device_type.Generation() >= 12 || pipe != INTEL_PIPE_D);

	const uint32 regMask = PCH_INTERRUPT_PIPE_MASK_BDW(pipe);
	const uint32 regEnabled = PCH_INTERRUPT_PIPE_ENABLED_BDW(pipe);
	const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(pipe);
	const uint32 value = enable ? PCH_INTERRUPT_VBLANK_BDW : 0;
	write32(info, regIdentity, ~0);
	write32(info, regEnabled, value);
	write32(info, regMask, ~value);
}


static uint32
gen11_enable_global_interrupts(intel_info& info, bool enable)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Off stays off while the other driver works on an interrupt, and once
	// the handler goes.
	InterruptsSpinLocker _(info.master_lock);
	if (enable && (info.gt_held || !info.irq_installed))
		return 0;
// SPDX-SnippetEnd
	write32(info, GEN11_GFX_MSTR_IRQ, enable ? GEN11_MASTER_IRQ : 0);
	return enable ? 0 : read32(info, GEN11_GFX_MSTR_IRQ);
}


static uint32
gen8_enable_global_interrupts(intel_info& info, bool enable)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// As above. From Gen 11 on this is the register of the display alone.
	InterruptsSpinLocker _(info.master_lock);
	if (enable && (!info.irq_installed || info.interrupts_asleep
			|| (info.gt_held && info.device_type.Generation() < 11)))
		return 0;
// SPDX-SnippetEnd
	write32(info, PCH_MASTER_INT_CTL_BDW, enable ? PCH_MASTER_INT_CTL_GLOBAL_BDW : 0);
	return enable ? 0 : read32(info, PCH_MASTER_INT_CTL_BDW);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
gen8_reset_irq_bank(intel_info& info, uint32 imr, uint32 ier, uint32 iir)
{
	// Linux GEN8_IRQ_RESET_NDX() / gen8_display_irq_reset(): mask, disable,
	// clear IIR twice with posting reads so no stale bit stays asserted.
	write32(info, imr, ~0u);
	read32(info, imr);
	write32(info, ier, 0);
	write32(info, iir, ~0u);
	read32(info, iir);
	write32(info, iir, ~0u);
	read32(info, iir);
}


// GEN11_GT_INTR_DW0 and _DW1 are cleared by writing back what was read.
static void
gen11_clear_gt_identity(intel_info& info, uint32 gtBits)
{
	if ((gtBits & GEN11_GT_DW0_IRQ) != 0)
		write32(info, GEN11_GT_INTR_DW0, read32(info, GEN11_GT_INTR_DW0));
	if ((gtBits & GEN11_GT_DW1_IRQ) != 0)
		write32(info, GEN11_GT_INTR_DW1, read32(info, GEN11_GT_INTR_DW1));
}


static void
gen8_clear_gt_identity(intel_info& info)
{
	for (int bank = 0; bank < INTEL_GEN8_GT_BANKS; bank++) {
		write32(info, INTEL_GEN8_GT_IIR(bank),
			read32(info, INTEL_GEN8_GT_IIR(bank)));
	}
}


/*!	Masks and clears every interrupt of the drawing engines. One that is left
	on and that nobody clears would come again without end.
	Linux gen8_gt_irq_reset() and the enables of gen11_gt_irq_reset().
*/
static void
reset_gt_interrupts(intel_info& info)
{
	if (info.device_type.Generation() >= 11) {
		write32(info, GEN11_RENDER_COPY_INTR_ENABLE, 0);
		write32(info, GEN11_VCS_VECS_INTR_ENABLE, 0);
		write32(info, GEN11_GPM_WGBOXPERF_INTR_ENABLE, 0);
		write32(info, GEN11_GUC_SG_INTR_ENABLE, 0);
		write32(info, GEN11_CRYPTO_RSVD_INTR_ENABLE, 0);
		read32(info, GEN11_CRYPTO_RSVD_INTR_ENABLE);
		gen11_clear_gt_identity(info, GEN11_GT_DW0_IRQ | GEN11_GT_DW1_IRQ);
		return;
	}
	for (int bank = 0; bank < INTEL_GEN8_GT_BANKS; bank++) {
		gen8_reset_irq_bank(info, INTEL_GEN8_GT_IMR(bank),
			INTEL_GEN8_GT_IER(bank), INTEL_GEN8_GT_IIR(bank));
	}
}


static inline void
gen8_note_unhandled_irq(intel_info& info, uint32 bits)
{
	intel_gpu* gpu = info.render_gpu;
	if (gpu != NULL) {
		atomic_add(&gpu->diag_disp_unhandled, 1);
		atomic_set(&gpu->diag_disp_last_iir, (int32)bits);
	}
}
// SPDX-SnippetEnd


/*!
	Checks interrupt status with provided master interrupt control register.
	For Gen8 to Gen11.
*/
static int32
gen8_handle_interrupts(intel_info& info, uint32 interrupt)
{
	int32 handled = B_HANDLED_INTERRUPT;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #5614: cap dprintf() inside the ISR so unexpected display/PCH/PCU
	// interrupts cannot stall a CPU; every bank is acknowledged below and
	// counted in gpu->diag_disp_unhandled for the 1/s trace line.
	static int32 sUnhandledLogs = 0;
	const bool logUnhandled = sUnhandledLogs < 8;
// SPDX-SnippetEnd
	if ((interrupt & PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_A)) != 0) {
		const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(INTEL_PIPE_A);
		uint32 identity = read32(info, regIdentity);
		if ((identity & PCH_INTERRUPT_VBLANK_BDW) != 0) {
			handled = release_vblank_sem(info);
			write32(info, regIdentity, identity | PCH_INTERRUPT_VBLANK_BDW);
		} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (logUnhandled && atomic_add(&sUnhandledLogs, 1) < 8)
				dprintf("gen8_handle_interrupts unhandled interrupt on pipe A\n");
			if (identity != 0) {
				gen8_note_unhandled_irq(info, identity);
				write32(info, regIdentity, identity);
			}
// SPDX-SnippetEnd
		}
		interrupt &= ~PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_A);
	}
	if ((interrupt & PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_B)) != 0) {
		const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(INTEL_PIPE_B);
		uint32 identity = read32(info, regIdentity);
		if ((identity & PCH_INTERRUPT_VBLANK_BDW) != 0) {
			handled = release_vblank_sem(info);
			write32(info, regIdentity, identity | PCH_INTERRUPT_VBLANK_BDW);
		} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (logUnhandled && atomic_add(&sUnhandledLogs, 1) < 8)
				dprintf("gen8_handle_interrupts unhandled interrupt on pipe B\n");
			if (identity != 0) {
				gen8_note_unhandled_irq(info, identity);
				write32(info, regIdentity, identity);
			}
// SPDX-SnippetEnd
		}
		interrupt &= ~PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_B);
	}
	if ((interrupt & PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_C)) != 0) {
		const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(INTEL_PIPE_C);
		uint32 identity = read32(info, regIdentity);
		if ((identity & PCH_INTERRUPT_VBLANK_BDW) != 0) {
			handled = release_vblank_sem(info);
			write32(info, regIdentity, identity | PCH_INTERRUPT_VBLANK_BDW);
		} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (logUnhandled && atomic_add(&sUnhandledLogs, 1) < 8)
				dprintf("gen8_handle_interrupts unhandled interrupt on pipe C\n");
			if (identity != 0) {
				gen8_note_unhandled_irq(info, identity);
				write32(info, regIdentity, identity);
			}
// SPDX-SnippetEnd
		}
		interrupt &= ~PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_C);
	}

	if ((interrupt & GEN8_DE_PORT_IRQ) != 0) {
		uint32 iir = read32(info, GEN8_DE_PORT_IIR);
		if (iir != 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			gen8_note_unhandled_irq(info, iir);
// SPDX-SnippetEnd
			write32(info, GEN8_DE_PORT_IIR, iir);
		}
		interrupt &= ~GEN8_DE_PORT_IRQ;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Linux display/intel_display_irq.c gen8_de_irq_handler(): acknowledge
	// GEN8_DE_MISC_IIR (bit 22) and i915_irq.c gen8_irq_handler(): GEN8_PCU_IIR
	// (bit 30) so neither can re-fire continuously on Gen 8/9.
	if ((interrupt & GEN8_DE_MISC_IRQ) != 0) {
		uint32 iir = read32(info, GEN8_DE_MISC_IIR);
		if (iir != 0) {
			gen8_note_unhandled_irq(info, iir);
			write32(info, GEN8_DE_MISC_IIR, iir);
		}
		interrupt &= ~GEN8_DE_MISC_IRQ;
	}

	if ((interrupt & GEN8_PCU_IRQ) != 0) {
		uint32 iir = read32(info, GEN8_PCU_IIR);
		if (iir != 0) {
			gen8_note_unhandled_irq(info, iir);
			write32(info, GEN8_PCU_IIR, iir);
		}
		interrupt &= ~GEN8_PCU_IRQ;
	}
// SPDX-SnippetEnd

	if (info.device_type.Generation() >= 11 && (interrupt & GEN11_DE_HPD_IRQ) != 0) {
		dprintf("gen8_handle_interrupts HPD\n");
		uint32 iir = read32(info, GEN11_DE_HPD_IIR);
		if (iir != 0) {
			dprintf("gen8_handle_interrupts HPD_IIR %" B_PRIx32 "\n", iir);
			write32(info, GEN11_DE_HPD_IIR, iir);
		}
		interrupt &= ~GEN11_DE_HPD_IRQ;
	}

	if ((interrupt & GEN8_DE_PCH_IRQ) != 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (logUnhandled && atomic_add(&sUnhandledLogs, 1) < 8)
			dprintf("gen8_handle_interrupts PCH\n");
// SPDX-SnippetEnd
		uint32 iir = read32(info, SDEIIR);
		if (iir != 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			gen8_note_unhandled_irq(info, iir);
			if (logUnhandled && atomic_add(&sUnhandledLogs, 1) < 8)
				dprintf("gen8_handle_interrupts PCH_IIR %" B_PRIx32 "\n", iir);
// SPDX-SnippetEnd
			write32(info, SDEIIR, iir);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (info.pch_info >= INTEL_PCH_ICP) {
// SPDX-SnippetEnd
				uint32 ddiHotplug = read32(info, SHOTPLUG_CTL_DDI);
				write32(info, SHOTPLUG_CTL_DDI, ddiHotplug);
				uint32 tcHotplug = read32(info, SHOTPLUG_CTL_TC);
				write32(info, SHOTPLUG_CTL_TC, tcHotplug);
			}
		}
		interrupt &= ~GEN8_DE_PCH_IRQ;
	}

	interrupt &= ~PCH_MASTER_INT_CTL_GLOBAL_BDW;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (interrupt != 0) {
		gen8_note_unhandled_irq(info, interrupt);
		if (logUnhandled && atomic_add(&sUnhandledLogs, 1) < 8)
			dprintf("gen8_handle_interrupts unhandled %" B_PRIx32 "\n", interrupt);
	}
// SPDX-SnippetEnd
	return handled;
}



/** Get the appropriate interrupt mask for enabling or testing interrupts on
 * the given pipe.
 *
 * The bits to test or set are different depending on the hardware generation.
 *
 * \param info Intel_extreme driver information
 * \param pipe pipe to use
 * \param enable true to get the mask for enabling the interrupts, false to get
 *               the mask for testing them.
 */
static uint32
intel_get_interrupt_mask(intel_info& info, pipe_index pipe, bool enable)
{
	uint32 mask = 0;
	bool hasPCH = info.pch_info != INTEL_PCH_NONE;

	// Intel changed the PCH register mapping between Sandy Bridge and the
	// later generations (Ivy Bridge and up).
	// The PCH register itself does not exist in pre-PCH platforms, and the
	// previous interrupt register of course also had a different mapping.

	if (pipe == INTEL_PIPE_A) {
		if (info.device_type.InGroup(INTEL_GROUP_SNB)
				|| info.device_type.InGroup(INTEL_GROUP_ILK))
			mask |= PCH_INTERRUPT_VBLANK_PIPEA_SNB;
		else if (hasPCH)
			mask |= PCH_INTERRUPT_VBLANK_PIPEA;
		else
			mask |= INTERRUPT_VBLANK_PIPEA;
	}

	if (pipe == INTEL_PIPE_B) {
		if (info.device_type.InGroup(INTEL_GROUP_SNB)
				|| info.device_type.InGroup(INTEL_GROUP_ILK))
			mask |= PCH_INTERRUPT_VBLANK_PIPEB_SNB;
		else if (hasPCH)
			mask |= PCH_INTERRUPT_VBLANK_PIPEB;
		else
			mask |= INTERRUPT_VBLANK_PIPEB;
	}

#if 0 // FIXME enable when we support the 3rd pipe
	if (pipe == INTEL_PIPE_C) {
		// Older generations only had two pipes
		if (hasPCH && info.device_type.Generation() > 6)
			mask |= PCH_INTERRUPT_VBLANK_PIPEC;
	}
#endif

	// On SandyBridge, there is an extra "global enable" flag, which must also
	// be set when enabling the interrupts (but not when testing for them).
	if (enable && info.device_type.InFamily(INTEL_FAMILY_SER5))
		mask |= PCH_INTERRUPT_GLOBAL_SNB;

	return mask;
}


static void
intel_enable_interrupts(intel_info& info, pipes which, bool enable)
{
	uint32 finalMask = 0;
	const uint32 pipeAMask = intel_get_interrupt_mask(info, INTEL_PIPE_A, true);
	const uint32 pipeBMask = intel_get_interrupt_mask(info, INTEL_PIPE_B, true);
	if (which.HasPipe(INTEL_PIPE_A))
		finalMask |= pipeAMask;
	if (which.HasPipe(INTEL_PIPE_B))
		finalMask |= pipeBMask;

	const uint32 value = enable ? finalMask : 0;

	// Clear all the interrupts
	write32(info, find_reg(info, INTEL_INTERRUPT_IDENTITY), ~0);

	// enable interrupts - we only want VBLANK interrupts
	write32(info, find_reg(info, INTEL_INTERRUPT_ENABLED), value);
	write32(info, find_reg(info, INTEL_INTERRUPT_MASK), ~value);
}


static bool
intel_check_interrupt(intel_info& info, pipes& which)
{
	which.ClearPipe(INTEL_PIPE_ANY);
	const uint32 pipeAMask = intel_get_interrupt_mask(info, INTEL_PIPE_A, false);
	const uint32 pipeBMask = intel_get_interrupt_mask(info, INTEL_PIPE_B, false);
	const uint32 regIdentity = find_reg(info, INTEL_INTERRUPT_IDENTITY);
	const uint32 interrupt = read32(info, regIdentity);
	if ((interrupt & pipeAMask) != 0)
		which.SetPipe(INTEL_PIPE_A);
	if ((interrupt & pipeBMask) != 0)
		which.SetPipe(INTEL_PIPE_B);
	return which.HasPipe(INTEL_PIPE_ANY);
}


static void
g35_clear_interrupt_status(intel_info& info, pipe_index pipe)
{
	// These registers do not exist on later GPUs.
	if (info.device_type.Generation() > 4)
		return;

	const uint32 value = DISPLAY_PIPE_VBLANK_STATUS | DISPLAY_PIPE_VBLANK_ENABLED;
	switch (pipe) {
		case INTEL_PIPE_A:
			write32(info, INTEL_DISPLAY_A_PIPE_STATUS, value);
			break;
		case INTEL_PIPE_B:
			write32(info, INTEL_DISPLAY_B_PIPE_STATUS, value);
			break;
		default:
			break;
	}
}


static void
intel_clear_pipe_interrupt(intel_info& info, pipe_index pipe)
{
	// On G35/G45, prior to clearing Display Pipe interrupt in IIR
	// the corresponding interrupt status must first be cleared.
	g35_clear_interrupt_status(info, pipe);

	const uint32 regIdentity = find_reg(info, INTEL_INTERRUPT_IDENTITY);
	const uint32 bit = intel_get_interrupt_mask(info, pipe, false);
	const uint32 identity = read32(info, regIdentity);
	write32(info, regIdentity, identity | bit);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
enum gt_hook_result {
	GT_NO_HOOK,
	GT_HOOK_CALLED,
	GT_HOOK_BUSY
		// it still works on its last call, so the master was off already
};


/*!	Gives the GT bits of the master register to the driver that acquired the
	card. Only GT_HOOK_CALLED sets \a _handled.
	The count goes up before the switch is read, and take_hook_away() turns the
	switch off before it reads the count, so one of the two sees the other.
	The master is held first, because intel_gt_interrupt_done() may come before
	the hook returns. When it is held already, this interrupt was on its way:
	the other driver still works on the bits.
*/
static gt_hook_result
call_gt_hook(intel_info& info, uint32 bits, int32& _handled)
{
	atomic_add(&info.gt_hook_running, 1);
	gt_hook_result result = GT_NO_HOOK;
	if (atomic_get(&info.gt_hook_on) != 0) {
		InterruptsSpinLocker locker(info.master_lock);
		result = info.gt_held ? GT_HOOK_BUSY : GT_HOOK_CALLED;
		if (result == GT_HOOK_CALLED) {
			info.gt_held = true;
			info.gt_held_since = system_time();
		}
		locker.Unlock();

		if (result == GT_HOOK_CALLED)
			_handled = info.gt_hook(info.gt_cookie, bits);
	}
	atomic_add(&info.gt_hook_running, -1);
	return result;
}
// SPDX-SnippetEnd


/*!
	Interrupt routine for Gen8 and Gen9.
	See Gen12 Display Engine: Interrupt Service Routine chapter.
*/
static int32
gen8_interrupt_handler(void* data)
{
	intel_info& info = *(intel_info*)data;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	intel_gpu* gpu = info.render_gpu;
	if (gpu != NULL)
		atomic_add(&gpu->irq_busy, 1);
// SPDX-SnippetEnd

	uint32 interrupt = gen8_enable_global_interrupts(info, false);
	if (interrupt == 0) {
		gen8_enable_global_interrupts(info, true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (gpu != NULL)
			atomic_add(&gpu->irq_busy, -1);
// SPDX-SnippetEnd
		return B_UNHANDLED_INTERRUPT;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// GT banks: the render backend's, when it runs (intel_fence)
	int32 gtHandled = B_HANDLED_INTERRUPT;
	if (gpu != NULL
		&& (interrupt & INTEL_GPU_GT_MASTER_BITS) != 0) {
		gtHandled = intel_gpu_handle_gt_interrupt(*gpu, interrupt);
		interrupt &= ~INTEL_GPU_GT_MASTER_BITS;
	}
	// or the bits go to the driver that acquired the card (intel_share.cpp)
	if (info.gt_taken && (interrupt & INTEL_GPU_GT_MASTER_BITS) != 0) {
		const gt_hook_result result = call_gt_hook(info,
			interrupt & INTEL_GPU_GT_MASTER_BITS, gtHandled);
		if (result == GT_NO_HOOK)
			gen8_clear_gt_identity(info);
		interrupt &= ~INTEL_GPU_GT_MASTER_BITS;
		// With the master off this card does not pull its line. Without MSI
		// another device on that line did, and "handled" would keep its
		// handler from being asked. The own drawing side never gets here.
		if (result == GT_HOOK_BUSY && interrupt == 0)
			return B_UNHANDLED_INTERRUPT;
	}
// SPDX-SnippetEnd

	int32 handled = gen8_handle_interrupts(info, interrupt);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (gtHandled == B_INVOKE_SCHEDULER)
		handled = B_INVOKE_SCHEDULER;
// SPDX-SnippetEnd

	gen8_enable_global_interrupts(info, true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (gpu != NULL)
		atomic_add(&gpu->irq_busy, -1);
// SPDX-SnippetEnd
	return handled;
}


/*!
	Interrupt routine for Gen11.
	See Gen12 Display Engine: Interrupt Service Routine chapter.
*/
static int32
gen11_interrupt_handler(void* data)
{
	intel_info& info = *(intel_info*)data;

	uint32 interrupt = gen11_enable_global_interrupts(info, false);

	if (interrupt == 0) {
		gen11_enable_global_interrupts(info, true);
		return B_UNHANDLED_INTERRUPT;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The GT first, as Linux's gen11_irq_handler() does. Without a driver for
	// them the bits are cleared, or the master register would report them
	// again at once.
	int32 gtHandled = B_HANDLED_INTERRUPT;
	const uint32 gtBits = interrupt & (GEN11_GT_DW0_IRQ | GEN11_GT_DW1_IRQ);
	if (gtBits != 0) {
		const gt_hook_result result = call_gt_hook(info, gtBits, gtHandled);
		if (result == GT_NO_HOOK)
			gen11_clear_gt_identity(info, gtBits);
		// as in gen8_interrupt_handler()
		if (result == GT_HOOK_BUSY && (interrupt & GEN11_DISPLAY_IRQ) == 0)
			return B_UNHANDLED_INTERRUPT;
	}
// SPDX-SnippetEnd

	int32 handled = B_HANDLED_INTERRUPT;
	if ((interrupt & GEN11_DISPLAY_IRQ) != 0)
		handled = gen8_handle_interrupts(info, read32(info, GEN11_DISPLAY_INT_CTL));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (gtHandled == B_INVOKE_SCHEDULER)
		handled = B_INVOKE_SCHEDULER;
// SPDX-SnippetEnd

	gen11_enable_global_interrupts(info, true);
	return handled;
}


static int32
intel_interrupt_handler(void* data)
{
	intel_info &info = *(intel_info*)data;

	pipes which;
	bool shouldHandle = intel_check_interrupt(info, which);

	if (!shouldHandle)
		return B_UNHANDLED_INTERRUPT;

	int32 handled = B_HANDLED_INTERRUPT;

	while (shouldHandle) {
		if (which.HasPipe(INTEL_PIPE_A)) {
			handled = release_vblank_sem(info);

			intel_clear_pipe_interrupt(info, INTEL_PIPE_A);
		}

		if (which.HasPipe(INTEL_PIPE_B)) {
			handled = release_vblank_sem(info);

			intel_clear_pipe_interrupt(info, INTEL_PIPE_B);
		}

#if 0
		// FIXME we don't have support for the 3rd pipe yet
		if (which.HasPipe(INTEL_PIPE_C)) {
			handled = release_vblank_sem(info);

			intel_clear_pipe_interrupt(info, INTEL_PIPE_C);
		}
#endif

		shouldHandle = intel_check_interrupt(info, which);
	}

	return handled;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
release_msi(intel_info& info)
{
	if (!info.use_msi)
		return;
	gPCI->disable_msi(info.pci->bus, info.pci->device, info.pci->function);
	gPCI->unconfigure_msi(info.pci->bus, info.pci->device,
		info.pci->function);
	info.use_msi = false;
}


static interrupt_handler
interrupt_handler_of(intel_info& info)
{
	if (info.device_type.Generation() >= 11)
		return gen11_interrupt_handler;
	if (info.device_type.Generation() >= 8)
		return gen8_interrupt_handler;
	return intel_interrupt_handler;
}


//! The one handler of the card, for the screen and for who acquired it.
static status_t
install_interrupt_handler(intel_info& info)
{
	if (info.irq_installed)
		return B_OK;

	status_t status = install_io_interrupt_handler(info.irq,
		interrupt_handler_of(info), (void*)&info, 0);
	info.irq_installed = status == B_OK;
	return status;
}


static void
remove_interrupt_handler(intel_info& info)
{
	if (!info.irq_installed)
		return;

	// before the master goes off, or a handler that still runs puts it back on
	info.irq_installed = false;

	// disable interrupt generation
	if (info.device_type.Generation() >= 8) {
		if (info.device_type.Generation() >= 11)
			gen11_enable_global_interrupts(info, false);
		gen8_enable_global_interrupts(info, false);
	} else {
		write32(info, find_reg(info, INTEL_INTERRUPT_ENABLED), 0);
		write32(info, find_reg(info, INTEL_INTERRUPT_MASK), ~0);
	}
	remove_io_interrupt_handler(info.irq, interrupt_handler_of(info), &info);
	release_msi(info);
}


/*!	Masks and clears everything of the display, for a card that is on without
	a screen. Gen 8 and later; the GT banks and the master are not touched.
*/
static void
mask_display_interrupts(intel_info& info)
{
	gen8_enable_interrupts(info, INTEL_PIPE_A, false);
	gen8_enable_interrupts(info, INTEL_PIPE_B, false);
	gen8_enable_interrupts(info, INTEL_PIPE_C, false);
	if (info.device_type.Generation() >= 12)
		gen8_enable_interrupts(info, INTEL_PIPE_D, false);
	gen8_reset_irq_bank(info, GEN8_DE_PORT_IMR, GEN8_DE_PORT_IER,
		GEN8_DE_PORT_IIR);
	gen8_reset_irq_bank(info, GEN8_DE_MISC_IMR, GEN8_DE_MISC_IER,
		GEN8_DE_MISC_IIR);
	gen8_reset_irq_bank(info, GEN8_PCU_IMR, GEN8_PCU_IER, GEN8_PCU_IIR);
	if (info.device_type.Generation() >= 11) {
		gen8_reset_irq_bank(info, GEN11_DE_HPD_IMR, GEN11_DE_HPD_IER,
			GEN11_DE_HPD_IIR);
		gen8_reset_irq_bank(info, GEN11_GU_MISC_IMR, GEN11_GU_MISC_IER,
			GEN11_GU_MISC_IIR);
	}
	if (info.device_type.Generation() < 11 || info.pch_info >= INTEL_PCH_ICP)
		gen8_reset_irq_bank(info, SDEIMR, SDEIER, SDEIIR);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t get_card(intel_info& info);
static void put_card(intel_info& info);
static void find_interrupt_vector(intel_info& info);
// SPDX-SnippetEnd


static void
init_interrupt_handler(intel_info &info)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	info.vblank_sem = create_sem(0, "intel extreme vblank");
	info.shared_info->vblank_sem = info.vblank_sem;
	if (info.vblank_sem < B_OK)
		return;
// SPDX-SnippetEnd

	status_t status = B_OK;

	// We need to change the owner of the sem to the calling team (usually the
	// app_server), because userland apps cannot acquire kernel semaphores
	thread_id thread = find_thread(NULL);
	thread_info threadInfo;
	if (get_thread_info(thread, &threadInfo) != B_OK
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
		|| set_sem_owner(info.vblank_sem, threadInfo.team)
			!= B_OK) {
// SPDX-SnippetEnd
		status = B_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	find_interrupt_vector(info);
// SPDX-SnippetEnd

	if (status == B_OK && info.irq != 0) {
		// we've gotten an interrupt line for us to use

		info.fake_interrupts = false;

		if (info.device_type.Generation() >= 8) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Before the handler: Gen 8 and 9 have no code that clears a GT
			// interrupt the firmware left on. R5's own drawing side starts
			// after this, and on an acquired card they belong to the other driver.
			if (!info.gt_taken && info.device_type.Generation() < 11)
				reset_gt_interrupts(info);
			// The handler acknowledges GEN8_DE_EDP_PSR, but not what is behind
			// it. R5 does not use panel self refresh, so nothing may come
			// from there (Linux gen11_display_irq_reset()).
			if (info.device_type.InGroup(INTEL_GROUP_ICL)) {
				write32(info, EDP_PSR_IMR, 0xffffffff);
				write32(info, EDP_PSR_IIR, 0xffffffff);
			}
			status = install_interrupt_handler(info);
// SPDX-SnippetEnd
			if (status == B_OK) {
				gen8_enable_interrupts(info, INTEL_PIPE_A, true);
				gen8_enable_interrupts(info, INTEL_PIPE_B, true);
				if (info.device_type.Generation() >= 11)
					gen8_enable_interrupts(info, INTEL_PIPE_C, true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// the driver does not use pipe D, and its handler would not
				// clear it
				if (info.device_type.Generation() >= 12)
					gen8_enable_interrupts(info, INTEL_PIPE_D, false);
				if (info.device_type.Generation() < 11) {
					// Linux gen8_display_irq_reset() / gen8_irq_reset():
					// mask and clear Pipe C, DE_PORT, DE_MISC, SDE and PCU
					// so firmware-enabled bits cannot storm on Gen 8/9.
					gen8_enable_interrupts(info, INTEL_PIPE_C, false);
					gen8_reset_irq_bank(info, GEN8_DE_PORT_IMR,
						GEN8_DE_PORT_IER, GEN8_DE_PORT_IIR);
					gen8_reset_irq_bank(info, GEN8_DE_MISC_IMR,
						GEN8_DE_MISC_IER, GEN8_DE_MISC_IIR);
					gen8_reset_irq_bank(info, SDEIMR, SDEIER, SDEIIR);
					gen8_reset_irq_bank(info, GEN8_PCU_IMR,
						GEN8_PCU_IER, GEN8_PCU_IIR);
				}
// SPDX-SnippetEnd
				gen8_enable_global_interrupts(info, true);

				if (info.device_type.Generation() >= 11) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (info.pch_info >= INTEL_PCH_ICP) {
// SPDX-SnippetEnd
						read32(info, SDEIIR);
						write32(info, SDEIER, 0xffffffff);
						write32(info, SDEIMR, ~SDE_GMBUS_ICP);
						read32(info, SDEIMR);
					}

					uint32 mask = GEN8_AUX_CHANNEL_A;
					mask |= GEN9_AUX_CHANNEL_B | GEN9_AUX_CHANNEL_C | GEN9_AUX_CHANNEL_D;
					mask |= CNL_AUX_CHANNEL_F;
					mask |= ICL_AUX_CHANNEL_E;
					read32(info, GEN8_DE_PORT_IIR);
					write32(info, GEN8_DE_PORT_IER, mask);
					write32(info, GEN8_DE_PORT_IMR, ~mask);
					read32(info, GEN8_DE_PORT_IMR);

					read32(info, GEN8_DE_MISC_IIR);
					write32(info, GEN8_DE_MISC_IER, GEN8_DE_EDP_PSR);
					write32(info, GEN8_DE_MISC_IMR, ~GEN8_DE_EDP_PSR);
					read32(info, GEN8_DE_MISC_IMR);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// Haiku switches GEN11_GU_MISC_GSE on here, and nothing ever
					// clears it: once it comes, the master register reports it
					// for good. R5 has no use for it.
					gen8_reset_irq_bank(info, GEN11_GU_MISC_IMR,
						GEN11_GU_MISC_IER, GEN11_GU_MISC_IIR);
// SPDX-SnippetEnd

					read32(info, GEN11_DE_HPD_IIR);
					write32(info, GEN11_DE_HPD_IER,
						GEN11_DE_TC_HOTPLUG_MASK | GEN11_DE_TBT_HOTPLUG_MASK);
					write32(info, GEN11_DE_HPD_IMR, 0xffffffff);
					read32(info, GEN11_DE_HPD_IMR);

					write32(info, GEN11_TC_HOTPLUG_CTL, 0);
					write32(info, GEN11_TBT_HOTPLUG_CTL, 0);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (info.pch_info >= INTEL_PCH_ICP) {
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
						if (info.pch_info <= INTEL_PCH_ADP)
// SPDX-SnippetEnd
							write32(info, SHPD_FILTER_CNT, SHPD_FILTER_CNT_500_ADJ);
						read32(info, SDEIMR);
						write32(info, SDEIMR, 0x3f023f07);
						read32(info, SDEIMR);

						uint32 ctl = read32(info, SHOTPLUG_CTL_DDI);
						// we enable everything, should come from the VBT
						ctl |= SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_A)
							| SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_B)
							| SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_C)
							| SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_D);
						write32(info, SHOTPLUG_CTL_DDI, ctl);
						ctl = read32(info, SHOTPLUG_CTL_TC);
						// we enable everything, should come from the VBT
						ctl |= SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC1)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC2)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC3)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC4)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC5)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC6);
						write32(info, SHOTPLUG_CTL_TC, ctl);
					}

					gen11_enable_global_interrupts(info, true);
				}
			}
		} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status = install_interrupt_handler(info);
// SPDX-SnippetEnd
			if (status == B_OK) {
				g35_clear_interrupt_status(info, INTEL_PIPE_A);
				g35_clear_interrupt_status(info, INTEL_PIPE_B);

				pipes which;
				which.SetPipe(INTEL_PIPE_A);
				which.SetPipe(INTEL_PIPE_B);
				intel_enable_interrupts(info, which, true);
			}
		}
	}
	if (status < B_OK) {
		// There is no interrupt reserved for us, or we couldn't install our
		// interrupt handler, let's fake the vblank interrupt for our clients
		// using a timer interrupt
		info.fake_interrupts = true;

		// TODO: fake interrupts!
		ERROR("Fake interrupt mode (no PCI interrupt line assigned\n");
		status = B_ERROR;
	}

	if (status < B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (!info.irq_installed)
			release_msi(info);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
		delete_sem(info.vblank_sem);
		info.vblank_sem = B_ERROR;
// SPDX-SnippetEnd
		info.shared_info->vblank_sem = B_ERROR;
	}
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Unmapping the aperture used to free what app_server's accelerant left
	behind. The aperture may now stay, so the driver remembers each piece.
*/
static status_t
remember_memory(intel_info& info, addr_t base)
{
	intel_aperture_memory* memory
		= (intel_aperture_memory*)malloc(sizeof(intel_aperture_memory));
	if (memory == NULL) {
		gGART->free_memory(info.aperture, base);
		return B_NO_MEMORY;
	}
	memory->base = base;

	MutexLocker _(info.memory_lock);
	memory->next = info.memory;
	info.memory = memory;
	return B_OK;
}


static void
forget_memory(intel_info& info, addr_t base)
{
	MutexLocker _(info.memory_lock);
	for (intel_aperture_memory** link = &info.memory; *link != NULL;
			link = &(*link)->next) {
		intel_aperture_memory* memory = *link;
		if (memory->base == base) {
			*link = memory->next;
			free(memory);
			return;
		}
	}
}


static void
free_screen_memory(intel_info& info)
{
	MutexLocker _(info.memory_lock);
	while (info.memory != NULL) {
		intel_aperture_memory* memory = info.memory;
		info.memory = memory->next;
		gGART->free_memory(info.aperture, memory->base);
		free(memory);
	}
	info.ring_buffer_base = 0;
	info.cursor_memory_base = 0;
	info.overlay_registers = NULL;
}
// SPDX-SnippetEnd


status_t
intel_free_memory(intel_info &info, addr_t base)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	// Userland may only free what it allocated, not the driver's own memory.
	if (base == 0 || base == info.ring_buffer_base
		|| base == info.cursor_memory_base
		|| base == (addr_t)info.overlay_registers)
		return B_NOT_ALLOWED;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (info.render_gpu != NULL && base == info.render_gpu->base)
		return B_NOT_ALLOWED;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t status = gGART->free_memory(info.aperture, base);
	if (status == B_OK)
		forget_memory(info, base);
	return status;
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
intel_free_user_memory(intel_info& info, addr_t base)
{
	if (intel_gpu_owns_ggtt(info, base))
		return B_NOT_ALLOWED;
	return intel_free_memory(info, base);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* Review of #5584: intel_gart clears a B_APERTURE_NEED_PHYSICAL run with
 * vm_page_allocate_page_run(VM_PAGE_ALLOC_CLEAR), through the kernel's
 * write-back map of RAM. The display plane, the CPU's write-combined
 * aperture and the GPU's uncached scanout mapping do not snoop the CPU
 * caches, so a dirty line written back later puts old zeros over a frame
 * (black 64-byte specks). i915 flushes an object when it pins it for the
 * display (i915_gem_object_pin_to_display_plane() -> flush_if_display(),
 * Linux 6.18 display/intel_fb_pin.c and gem/i915_gem_domain.c). R5 flushes
 * the whole run once, before the accelerant writes it through the aperture
 * and before the plane or the GPU use it. clflush acts on the physical line
 * whatever the mapping, but the aperture address is the BAR, not this RAM,
 * so the run is mapped write-back (the type of the kernel's own map, no
 * alias of another type) only for the flush. */
static void
intel_flush_new_run(phys_addr_t physical, size_t size)
{
	size_t bytes = (size + B_PAGE_SIZE - 1) & ~(size_t)(B_PAGE_SIZE - 1);
	void* cpu = NULL;
	area_id area = map_physical_memory("intel frame buffer flush", physical,
		bytes, B_ANY_KERNEL_ADDRESS | B_WRITE_BACK_MEMORY,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &cpu);
	if (area < B_OK) {
		ERROR("intel_gpu: no mapping to flush the new run (%s)\n",
			strerror(area));
		return;
	}
	intel_gpu_flush_range(cpu, bytes);
	delete_area(area);
}
// SPDX-SnippetEnd


status_t
intel_allocate_memory(intel_info &info, size_t size, size_t alignment,
	uint32 flags, addr_t* _base, phys_addr_t* _physicalBase)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// _base may point into shared_info, which app_server can write: the list
	// gets the driver's own copy of the address.
	addr_t base = 0;
	phys_addr_t physical = 0;
	const bool needPhysical = (flags & B_APERTURE_NEED_PHYSICAL) != 0;
	status_t status = gGART->allocate_memory(info.aperture, size, alignment,
		flags, &base, needPhysical ? &physical : _physicalBase);
	if (status == B_OK && needPhysical)
		intel_flush_new_run(physical, size);
	if (needPhysical && _physicalBase != NULL)
		*_physicalBase = physical;
	if (status == B_OK)
		status = remember_memory(info, base);
	if (status == B_OK)
		*_base = base;
	return status;
// SPDX-SnippetEnd
}


status_t
intel_extreme_init(intel_info &info)
{
	CALLED();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t cardStatus = get_card(info);
	if (cardStatus != B_OK)
		return cardStatus;
	const bool hasPCH = info.pch_info != INTEL_PCH_NONE;
// SPDX-SnippetEnd

	AreaKeeper sharedCreator;
	info.shared_area = sharedCreator.Create("intel extreme shared info",
		(void**)&info.shared_info, B_ANY_KERNEL_ADDRESS,
		ROUND_TO_PAGE_SIZE(sizeof(intel_shared_info)) + 3 * B_PAGE_SIZE,
		B_FULL_LOCK,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_CLONEABLE_AREA);
	if (info.shared_area < B_OK) {
		ERROR("error: could not create shared area!\n");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		put_card(info);
// SPDX-SnippetEnd
		return info.shared_area;
	}

	memset((void*)info.shared_info, 0, sizeof(intel_shared_info));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	info.vblank_sem = B_ERROR;
// SPDX-SnippetEnd

	// evaluate driver settings, if any

	bool hardwareCursor;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	bool renderRing;
	bool renderFence;
	bool renderKernel;
	read_settings(info.pci->device_id, hardwareCursor, renderRing,
		renderFence, renderKernel);
	if (info.gt_taken) {
		// the engines belong to who acquired the card, whatever the file says
		renderRing = renderFence = renderKernel = false;
	}
	info.legacy_ring = !renderRing && !info.gt_taken;
	info.render_gpu = NULL;

	memcpy(info.shared_info->register_blocks, info.register_blocks,
		sizeof(info.register_blocks));
// SPDX-SnippetEnd

	// reserve ring buffer memory (currently, this memory is placed in
	// the graphics memory), but this could bring us problems with
	// write combining...

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2006-2018, Haiku, Inc.
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	ring_buffer& primary = info.shared_info->primary_ring_buffer;
	info.ring_buffer_base = 0;
	// With intel_ring on, the render engine belongs to the R5 GPU backend:
	// no legacy ring is reserved, and primary.size stays 0, which tells the
	// accelerant to leave the ring registers alone.
	if (!info.legacy_ring) {
		ERROR("intel_ring: legacy ring off, render engine kept for the %s\n",
			info.gt_taken ? "driver that acquired it" : "R5 GPU backend");
	} else if (intel_allocate_memory(info, 16 * B_PAGE_SIZE, 0, 0,
			&info.ring_buffer_base) == B_OK) {
		primary.base = (uint8*)info.ring_buffer_base;
		primary.register_base = INTEL_PRIMARY_RING_BUFFER;
		primary.size = 16 * B_PAGE_SIZE;
		primary.offset = (addr_t)primary.base - info.aperture_base;
	}
// SPDX-SnippetEnd

	// no errors, so keep areas and mappings
	sharedCreator.Detach();

	aperture_info apertureInfo;
	gGART->get_aperture_info(info.aperture, &apertureInfo);

	info.shared_info->registers_area = info.registers_area;
	info.shared_info->graphics_memory = (uint8*)info.aperture_base;
	info.shared_info->physical_graphics_memory = apertureInfo.physical_base;
	info.shared_info->graphics_memory_size = apertureInfo.size;
	info.shared_info->frame_buffer = 0;
	info.shared_info->dpms_mode = B_DPMS_ON;
	info.shared_info->min_brightness = 2;
	info.shared_info->internal_crt_support = true;
	info.shared_info->pch_info = info.pch_info;
	info.shared_info->device_type = info.device_type;

	// Pull VBIOS info for later use
	info.shared_info->got_vbt = parse_vbt_from_bios(info.shared_info);

	/* at least 855gm can't drive more than one head at time */
	if (info.device_type.InFamily(INTEL_FAMILY_8xx))
		info.shared_info->single_head_locked = 1;

	if (info.device_type.InFamily(INTEL_FAMILY_SER5)) {
		info.shared_info->pll_info.reference_frequency = 120000;// 120 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 20000;		// 20 MHz
	} else if (info.device_type.InFamily(INTEL_FAMILY_9xx)) {
		info.shared_info->pll_info.reference_frequency = 96000;	// 96 MHz
		info.shared_info->pll_info.max_frequency = 400000;
			// 400 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 20000;		// 20 MHz
	} else if (info.device_type.HasDDI() && (info.device_type.Generation() <= 8)) {
		info.shared_info->pll_info.reference_frequency = 135000;// 135 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	} else if ((info.device_type.Generation() >= 9) &&
				info.device_type.InGroup(INTEL_GROUP_SKY)) {
		info.shared_info->pll_info.reference_frequency = 24000;	// 24 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	} else if (info.device_type.Generation() >= 9) {
		uint32 refInfo =
			(read32(info, ICL_DSSM) & ICL_DSSM_REF_FREQ_MASK) >> ICL_DSSM_REF_FREQ_SHIFT;
		switch (refInfo) {
			case ICL_DSSM_24000:
				info.shared_info->pll_info.reference_frequency = 24000;	// 24 MHz
				break;
			case ICL_DSSM_19200:
				info.shared_info->pll_info.reference_frequency = 19200;	// 19.2 MHz
				break;
			case ICL_DSSM_38400:
				info.shared_info->pll_info.reference_frequency = 38400;	// 38.4 MHz
				break;
			default:
				ERROR("error: unknown ref. freq. strap, using 24Mhz! %" B_PRIx32 "\n", refInfo);
				info.shared_info->pll_info.reference_frequency = 24000;	// 24 MHz
				break;
		}
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	} else {
		info.shared_info->pll_info.reference_frequency = 48000;	// 48 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	}

	info.shared_info->pll_info.divisor_register = INTEL_DISPLAY_A_PLL_DIVISOR_0;

#ifdef __HAIKU__
	strlcpy(info.shared_info->device_identifier, info.device_identifier,
		sizeof(info.shared_info->device_identifier));
#else
	strcpy(info.shared_info->device_identifier, info.device_identifier);
#endif

	// setup overlay registers

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	info.overlay_registers = NULL;
// SPDX-SnippetEnd
	status_t status = intel_allocate_memory(info, B_PAGE_SIZE, 0,
		intel_uses_physical_overlay(*info.shared_info)
				? B_APERTURE_NEED_PHYSICAL : 0,
		(addr_t*)&info.overlay_registers,
		&info.shared_info->physical_overlay_registers);
	if (status == B_OK) {
		info.shared_info->overlay_offset = (addr_t)info.overlay_registers
			- info.aperture_base;
		TRACE("Overlay registers mapped at 0x%" B_PRIx32 " = %p - %"
			B_PRIxADDR " (%" B_PRIxPHYSADDR ")\n",
			info.shared_info->overlay_offset, info.overlay_registers,
			info.aperture_base, info.shared_info->physical_overlay_registers);
		init_overlay_registers(info.overlay_registers);
	} else {
		ERROR("error: could not allocate overlay memory! %s\n",
			strerror(status));
	}

	// Allocate hardware status page and the cursor memory
	TRACE("Allocating hardware status page");

	if (intel_allocate_memory(info, B_PAGE_SIZE, 0, B_APERTURE_NEED_PHYSICAL,
			(addr_t*)&info.shared_info->status_page,
			&info.shared_info->physical_status_page) == B_OK) {
		// TODO: set status page
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	info.cursor_memory_base = 0;
	if (hardwareCursor) {
		if (intel_allocate_memory(info, B_PAGE_SIZE, 0,
				B_APERTURE_NEED_PHYSICAL, &info.cursor_memory_base,
				&info.shared_info->physical_cursor_memory) == B_OK) {
			info.shared_info->cursor_memory = (uint8*)info.cursor_memory_base;
		}
	}
// SPDX-SnippetEnd

	edid1_info* edidInfo = (edid1_info*)get_boot_item(VESA_EDID_BOOT_INFO,
		NULL);
	if (edidInfo != NULL) {
		info.shared_info->has_vesa_edid_info = true;
		memcpy(&info.shared_info->vesa_edid_info, edidInfo, sizeof(edid1_info));
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #5614 round 4: the X1 freezes with the render engine idle. R5 never
	// programs panel self refresh or the display DC states, which Linux
	// i915 manages (display/intel_psr.c, intel_display_power_well.c) and
	// which are the usual suspects for Gen 9 laptop freezes. Log what the
	// firmware left on: DC_STATE_EN (0x45504), and PSR control and status
	// of the eDP transcoder, which the X1's panel uses. Linux
	// display/intel_psr_regs.h: EDP_PSR_CTL and EDP_PSR_STATUS are
	// _SRD_CTL_A 0x60800 and _SRD_STATUS_A 0x60840 per transcoder from
	// Broadwell on, so 0x6f800 and 0x6f840 for TRANSCODER_EDP (0x64800 is
	// Haswell's HSW_SRD_CTL). Also the first DMC program dword (0x80000;
	// zero suggests no DMC firmware loaded). Reads only.
	if (info.device_type.Generation() == 9) {
		ERROR("intel_extreme: firmware display state DC_STATE_EN 0x%08"
			B_PRIx32 " EDP_PSR_CTL 0x%08" B_PRIx32 " EDP_PSR_STATUS 0x%08"
			B_PRIx32 " DMC word0 0x%08" B_PRIx32 "\n", read32(info, 0x45504),
			read32(info, 0x6f800), read32(info, 0x6f840),
			read32(info, 0x80000));
	}
// SPDX-SnippetEnd

	init_interrupt_handler(info);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// I1b: wake the render engine and land one fence. Generation 9 only;
	// the device table in intel_gpu_device.cpp decides the rest. A failure
	// is logged and leaves the display as it is.
	// I2b: with intel_kernel the engine keeps running after the fence and
	// the R5 GPU interface takes it over.
	if (renderFence) {
		if (info.device_type.Generation() == 9) {
			if (intel_gpu_fence_start(info, renderKernel) == B_OK
				&& renderKernel
				&& intel_gpu_kernel_start(info) != B_OK) {
				intel_gpu_fence_release(info);
			}
		} else {
			ERROR("intel_fence: graphics version %d is not supported\n",
				info.device_type.Generation());
		}
	}
// SPDX-SnippetEnd

	if (hasPCH) {
		if (info.device_type.Generation() == 5) {
			info.shared_info->fdi_link_frequency = (read32(info, FDI_PLL_BIOS_0)
				& FDI_PLL_FB_CLOCK_MASK) + 2;
			info.shared_info->fdi_link_frequency *= 100;
		} else {
			info.shared_info->fdi_link_frequency = 2700;
		}
		if (info.shared_info->pch_info >= INTEL_PCH_CNP) {
			// TODO read/write info.shared_info->hraw_clock
		} else {
			info.shared_info->hraw_clock = (read32(info, PCH_RAWCLK_FREQ)
				& RAWCLK_FREQ_MASK) * 1000;
			TRACE("%s: rawclk rate: %" B_PRIu32 " kHz\n", __func__, info.shared_info->hraw_clock);
		}
	} else {
		// TODO read info.shared_info->hraw_clock
		info.shared_info->fdi_link_frequency = 0;
	}

	if (info.device_type.InGroup(INTEL_GROUP_BDW)) {
		uint32 lcpll = read32(info, LCPLL_CTL);
		if ((lcpll & LCPLL_CD_SOURCE_FCLK) != 0)
			info.shared_info->hw_cdclk = 800000;
		else if ((read32(info, FUSE_STRAP) & HSW_CDCLK_LIMIT) != 0)
			info.shared_info->hw_cdclk = 450000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_450)
			info.shared_info->hw_cdclk = 450000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_54O_BDW)
			info.shared_info->hw_cdclk = 540000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_337_5_BDW)
			info.shared_info->hw_cdclk = 337500;
		else
			info.shared_info->hw_cdclk = 675000;
	} else if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		uint32 lcpll = read32(info, LCPLL_CTL);
		if ((lcpll & LCPLL_CD_SOURCE_FCLK) != 0)
			info.shared_info->hw_cdclk = 800000;
		else if ((read32(info, FUSE_STRAP) & HSW_CDCLK_LIMIT) != 0)
			info.shared_info->hw_cdclk = 450000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_450)
			info.shared_info->hw_cdclk = 450000;
		/* ULT type is missing
		else if (IS_ULT)
			info.shared_info->hw_cdclk = 337500;
		*/
		else
			info.shared_info->hw_cdclk = 540000;
	} else if (info.device_type.InGroup(INTEL_GROUP_SNB)
		|| info.device_type.InGroup(INTEL_GROUP_IVB)) {
		info.shared_info->hw_cdclk = 400000;
	} else if (info.device_type.InGroup(INTEL_GROUP_ILK)) {
		info.shared_info->hw_cdclk = 450000;
	}
	TRACE("%s: hw_cdclk: %" B_PRIu32 " kHz\n", __func__, info.shared_info->hw_cdclk);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	intel_display_watch_start(info);
// SPDX-SnippetEnd

	TRACE("%s: completed successfully!\n", __func__);
	return B_OK;
}


void
intel_extreme_uninit(intel_info &info)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// it reads registers, so it stops before they are unmapped
	intel_display_watch_stop(info);
// SPDX-SnippetEnd

	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The last user stops the interrupt before the render backend goes.
	// Another driver keeps it: then only the display's part is masked.
	if (info.card_users == 1)
		remove_interrupt_handler(info);
	else
		mask_display_interrupts(info);
	if (info.vblank_sem >= B_OK)
		delete_sem(info.vblank_sem);
	info.vblank_sem = B_ERROR;

	// now the R5 GPU interface and the render backend can go
	intel_gpu_kernel_stop(info);
	intel_gpu_fence_stop(info);

	free_screen_memory(info);
	delete_area(info.shared_area);
	info.shared_area = -1;
	info.shared_info = NULL;
	put_card(info);
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2006-2018, Haiku, Inc.
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - the card itself


static void
find_interrupt_vector(intel_info& info)
{
	// already found, by the screen or by acquire()
	if (info.irq_installed)
		return;

	// Find the right interrupt vector, using MSIs if available.
	info.irq = 0;
	info.use_msi = false;
	if (info.pci->u.h0.interrupt_pin != 0x00) {
		info.irq = info.pci->u.h0.interrupt_line;
		if (info.irq == 0xff)
			info.irq = 0;
	}
	// MSI is known to work from Gen5
	if (info.device_type.Generation() >= 5
		&& gPCI->get_msi_count(info.pci->bus, info.pci->device, info.pci->function) >= 1) {
		uint32 msiVector = 0;
		if (gPCI->configure_msi(info.pci->bus, info.pci->device,
				info.pci->function, 1, &msiVector) == B_OK
			&& gPCI->enable_msi(info.pci->bus, info.pci->device,
				info.pci->function) == B_OK) {
			TRACE("using message signaled interrupts\n");
			info.irq = msiVector;
			info.use_msi = true;
		}
	}
}


/*!	What the card needs whoever uses it: aperture, power, registers. Nothing of
	the screen. get_card() and put_card() count.
*/
static status_t
start_card(intel_info& info)
{
	info.aperture = gGART->map_aperture(info.pci->bus, info.pci->device,
		info.pci->function, 0, &info.aperture_base);
	if (info.aperture < B_OK) {
		ERROR("error: could not map GART aperture! (%s)\n",
			strerror(info.aperture));
		return info.aperture;
	}

	// enable power
	gPCI->set_powerstate(info.pci->bus, info.pci->device, info.pci->function,
		PCI_pm_state_d0);

	int mmioIndex = 1;
	if (info.device_type.Generation() >= 3) {
		// For some reason Intel saw the need to change the order of the
		// mappings with the introduction of the i9xx family
		mmioIndex = 0;
	}

	// memory mapped I/O

	// TODO: registers are mapped twice (by us and intel_gart), maybe we
	// can share it between the drivers

	phys_addr_t addr = info.pci->u.h0.base_registers[mmioIndex];
	uint64 barSize = info.pci->u.h0.base_register_sizes[mmioIndex];
	if ((info.pci->u.h0.base_register_flags[mmioIndex] & PCI_address_type) == PCI_address_type_64) {
		addr |= (uint64)info.pci->u.h0.base_registers[mmioIndex + 1] << 32;
		barSize |= (uint64)info.pci->u.h0.base_register_sizes[mmioIndex + 1] << 32;
	}
	AreaKeeper mmioMapper;
	info.registers_area = mmioMapper.Map("intel extreme mmio", addr, barSize,
		B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_CLONEABLE_AREA,
		(void**)&info.registers);
	if (mmioMapper.InitCheck() < B_OK) {
		ERROR("error: could not map memory I/O!\n");
		gGART->unmap_aperture(info.aperture);
		return info.registers_area;
	}

	bool hasPCH = (info.pch_info != INTEL_PCH_NONE);

	ERROR("Init Intel generation %d GPU %s PCH split.\n",
		info.device_type.Generation(), hasPCH ? "with" : "without");

	// The kernel's own copy; shared_info gets a copy for the accelerant
	// below, and the kernel never reads that one back.
	uint32* blocks = info.register_blocks;
	blocks[REGISTER_BLOCK(REGS_FLAT)] = 0;

	// setup the register blocks for the different architectures
	if (hasPCH) {
		// PCH based platforms (IronLake through ultra-low-power Broadwells)
		blocks[REGISTER_BLOCK(REGS_NORTH_SHARED)]
			= PCH_NORTH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)]
			= PCH_NORTH_PIPE_AND_PORT_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)]
			= PCH_NORTH_PLANE_CONTROL_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)]
			= PCH_SOUTH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)]
			= PCH_SOUTH_TRANSCODER_AND_PORT_REGISTER_BASE;
	} else {
		// (G)MCH/ICH based platforms
		blocks[REGISTER_BLOCK(REGS_NORTH_SHARED)]
			= MCH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)]
			= MCH_PIPE_AND_PORT_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)]
			= MCH_PLANE_CONTROL_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)]
			= ICH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)]
			= ICH_PORT_REGISTER_BASE;
	}

	// Everything in the display PRM gets +0x180000
	if (info.device_type.InGroup(INTEL_GROUP_VLV) || info.device_type.InGroup(INTEL_GROUP_CHV)) {
		// "I nearly got violent with the hw guys when they told me..."
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)] += VLV_DISPLAY_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)] += VLV_DISPLAY_BASE;
	}

	TRACE("REGS_NORTH_SHARED: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_NORTH_SHARED)]);
	TRACE("REGS_NORTH_PIPE_AND_PORT: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)]);
	TRACE("REGS_NORTH_PLANE_CONTROL: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)]);
	TRACE("REGS_SOUTH_SHARED: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)]);
	TRACE("REGS_SOUTH_TRANSCODER_PORT: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)]);

	// make sure bus master, memory-mapped I/O, and frame buffer is enabled
	set_pci_config(info.pci, PCI_command, 2, get_pci_config(info.pci,
		PCI_command, 2) | PCI_command_io | PCI_command_memory
		| PCI_command_master);

	// Enable clock gating
	intel_en_gating(info);

	// Enable automatic gpu downclocking if we can to save power
	intel_en_downclock(info);

	mmioMapper.Detach();
	return B_OK;
}


static status_t
get_card(intel_info& info)
{
	if (info.card_users == 0) {
		status_t status = start_card(info);
		if (status != B_OK)
			return status;
	}
	info.card_users++;
	return B_OK;
}


static void
put_card(intel_info& info)
{
	if (--info.card_users > 0)
		return;

	remove_interrupt_handler(info);
	gGART->unmap_aperture(info.aperture);
	delete_area(info.registers_area);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - sharing the card


bool
intel_render_wanted(intel_info& info)
{
	bool cursor, ring, fence, kernel;
	read_settings(info.pci->device_id, cursor, ring, fence, kernel);
	return ring;
}


/*!	Turns the card on for another drawing driver, or joins the screen that has
	it on already.
*/
status_t
intel_share_start(intel_info& info)
{
	status_t status = get_card(info);
	if (status != B_OK)
		return status;

	// The firmware may have left interrupts on. The GT ones first, and
	// gt_taken with them, so that the handler never meets one it neither
	// clears nor gives away.
	const bool install = !info.irq_installed;
	if (install) {
		if (info.device_type.Generation() >= 11)
			gen11_enable_global_interrupts(info, false);
		gen8_enable_global_interrupts(info, false);
		// there is no screen that wants these (or it has none to wait for)
		mask_display_interrupts(info);
	}
	reset_gt_interrupts(info);
	info.gt_taken = true;
	info.gt_held_longest = 0;
	info.gt_held_logged = 0;

	if (install) {
		find_interrupt_vector(info);
		status = info.irq != 0 ? install_interrupt_handler(info) : B_ERROR;
		if (status != B_OK) {
			ERROR("share: no interrupt (%s)\n", strerror(status));
			info.gt_taken = false;
			release_msi(info);
			put_card(info);
			return status;
		}
		gen8_enable_global_interrupts(info, true);
		if (info.device_type.Generation() >= 11)
			gen11_enable_global_interrupts(info, true);
	}
	return B_OK;
}


//! The master interrupt, for the hook that had the last word on it.
static void
master_on(intel_info& info)
{
	if (info.device_type.Generation() >= 11)
		gen11_enable_global_interrupts(info, true);
	else
		gen8_enable_global_interrupts(info, true);
}


/*!	True: a call of the hook waited for its end, and the master is still off.
	The screen waits as long as the master is off, so the longest time is kept,
	and a new one of a millisecond or more is logged each time it doubles.
*/
static bool
end_gt_interrupt(intel_info& info)
{
	InterruptsSpinLocker locker(info.master_lock);
	if (!info.gt_held)
		return false;
	info.gt_held = false;
	const bigtime_t held = system_time() - info.gt_held_since;
	if (held > info.gt_held_longest)
		info.gt_held_longest = held;
	const bool log = held >= 1000 && held >= 2 * info.gt_held_logged;
	if (log)
		info.gt_held_logged = held;
	locker.Unlock();

	if (log) {
		dprintf("intel_extreme: share: the interrupt was held for %" B_PRId64
			" us\n", held);
	}
	return true;
}


status_t
intel_gt_interrupt_done(intel_info& info)
{
	if (!end_gt_interrupt(info))
		return B_NOT_ALLOWED;
	master_on(info);
	return B_OK;
}


/*!	No call of the hook runs when this returns. True as for
	end_gt_interrupt(). call_gt_hook() has the other half of this.
*/
static bool
take_hook_away(intel_info& info)
{
	atomic_get_and_set(&info.gt_hook_on, 0);
	while (atomic_get(&info.gt_hook_running) != 0)
		snooze(20);
	info.gt_hook = NULL;
	info.gt_cookie = NULL;
	return end_gt_interrupt(info);
}


status_t
intel_set_gt_hook(intel_info& info, intel_gt_interrupt_hook hook, void* cookie)
{
	if (hook != NULL) {
		if (atomic_get(&info.gt_hook_on) != 0)
			return B_BUSY;
		info.gt_hook = hook;
		info.gt_cookie = cookie;
		atomic_get_and_set(&info.gt_hook_on, 1);
		return B_OK;
	}

	if (take_hook_away(info))
		master_on(info);
	return B_OK;
}


void
intel_share_stop(intel_info& info)
{
	const bool held = take_hook_away(info);

	// The other driver has done this already when it stopped in good order.
	reset_gt_interrupts(info);

	info.gt_taken = false;
	info.power_hook = NULL;
	if (held)
		master_on(info);
	put_card(info);
}


/*!	The other driver is gone without a release: its hook must not be called
	again. The card stays on and taken, because giving it back needs locks
	(see share_std_ops()). Takes master_lock only.
*/
void
intel_share_abandon(intel_info& info)
{
	const bool held = take_hook_away(info);
	info.power_hook = NULL;
	reset_gt_interrupts(info);
	if (held)
		master_on(info);
}


//	#pragma mark - sleep


/*!	On: as init_interrupt_handler() leaves them on graphics version 9, when there
	is a screen that wants them.
*/
void
intel_screen_interrupts(intel_info& info, bool on)
{
	mask_display_interrupts(info);
	if (on && info.open_count > 0 && info.irq_installed
		&& info.vblank_sem >= 0) {
		gen8_enable_interrupts(info, INTEL_PIPE_A, true);
		gen8_enable_interrupts(info, INTEL_PIPE_B, true);
	}
}


/*!	The handler stays where it is, and may still run on another processor: from
	now on nobody can switch the master on again.
*/
void
intel_interrupts_sleep(intel_info& info)
{
	InterruptsSpinLocker locker(info.master_lock);
	info.interrupts_asleep = true;
	locker.Unlock();
	gen8_enable_global_interrupts(info, false);
}


//! The firmware may have left some on, as at the start.
void
intel_interrupts_wake(intel_info& info)
{
	gen8_enable_global_interrupts(info, false);
	reset_gt_interrupts(info);
	intel_screen_interrupts(info, true);
	InterruptsSpinLocker locker(info.master_lock);
	info.interrupts_asleep = false;
	locker.Unlock();
	gen8_enable_global_interrupts(info, true);
}
// SPDX-SnippetEnd
