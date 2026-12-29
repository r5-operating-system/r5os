/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * "There is no screen", for i915. Its screen code (display/ and the files beside
 * it) is not built; this answers what the rest of i915 calls. intel_extreme
 * keeps the screen (docs/design/GPU-LINUX-CORE.md, section 5).
 *
 * i915 knows cards without a screen, and this does the same as its own code
 * then: a struct intel_display whose description is empty, and DRIVER_MODESET
 * off. The difference is that nothing here can touch a register: there is no
 * code for it.
 *
 * Built with i915's own headers, so the compiler compares every declaration.
 */


#include <drm/drm_drv.h>
#include <drm/intel/display_parent_interface.h>
#include <drm/intel/i915_drm.h>

#include "display/i9xx_display_sr.h"
#include "display/intel_crtc.h"
#include "display/intel_display.h"
#include "display/intel_display_clock_gating.h"
#include "display/intel_display_core.h"
#include "display/intel_display_device.h"
#include "display/intel_display_driver.h"
#include "display/intel_display_irq.h"
#include "display/intel_display_power.h"
#include "display/intel_display_reset.h"
#include "display/intel_display_rps.h"
#include "display/intel_dmc.h"
#include "display/intel_dpt.h"
#include "display/intel_fb.h"
#include "display/intel_frontbuffer.h"
#include "display/intel_gmbus.h"
#include "display/intel_overlay.h"
#include "display/intel_pch.h"
#include "display/intel_pps.h"
#include "display/intel_sbi.h"
#include "display/intel_sprite_uapi.h"
#include "gem/i915_gem_object_frontbuffer.h"
#include "gt/intel_ggtt_gmch.h"
#include "i915_bo.h"
#include "i915_display_pc8.h"
#include "i915_dpt.h"
#include "i915_drv.h"
#include "i915_dsb_buffer.h"
#include "i915_fb_pin.h"
#include "i915_hdcp_gsc.h"
#include "i915_initial_plane.h"
#include "i915_overlay.h"
#include "i915_switcheroo.h"
#include "i915_sysfs.h"
#include "i915_vgpu.h"


#define NOTHING(name) \
void \
name(struct intel_display* display) \
{ \
}


/* no pipes, and none of the "has_..." is set */
static const struct intel_display_device_info sNoScreen;

/*	What the screen code would call in the core. The core only passes these on, so
	nobody looks inside. */
const struct intel_display_bo_interface i915_display_bo_interface;
const struct intel_display_dpt_interface i915_display_dpt_interface;
const struct intel_display_dsb_interface i915_display_dsb_interface;
const struct intel_display_fb_pin_interface i915_display_fb_pin_interface;
const struct intel_display_frontbuffer_interface
	i915_display_frontbuffer_interface;
const struct intel_display_hdcp_interface i915_display_hdcp_interface;
const struct intel_display_initial_plane_interface
	i915_display_initial_plane_interface;
const struct intel_display_overlay_interface i915_display_overlay_interface;
const struct intel_display_pc8_interface i915_display_pc8_interface;

/*	The memory that the firmware sets apart for graphics. R5's first frame buffer
	is in it, so the core is told that there is none (section 5, patch P4), and
	it takes ordinary memory. A length of 0 is an end one below the start. */
struct resource intel_graphics_stolen_res = { .start = 0, .end = -1 };


/* #pragma mark - which screen */


struct intel_display*
intel_display_device_probe(struct pci_dev* card,
	const struct intel_display_parent_interface* parent)
{
	struct intel_display* display = kzalloc_obj(*display);

	if (display == NULL)
		return ERR_PTR(-ENOMEM);

	display->drm = pci_get_drvdata(card);
	display->parent = parent;
	DISPLAY_INFO(display) = &sNoScreen;
	return display;
}


void
intel_display_device_remove(struct intel_display* display)
{
	kfree(display);
}


void
intel_display_device_info_runtime_init(struct intel_display* display)
{
	/* before the card is registered, so no program has seen it with a screen */
	display->drm->driver_features &= ~(DRIVER_MODESET | DRIVER_ATOMIC);
}


bool
intel_display_device_present(struct intel_display* display)
{
	return false;
}


/* #pragma mark - start, stop, sleep */


bool
intel_display_driver_probe_defer(struct pci_dev* card)
{
	return false;
}


int
intel_display_driver_probe_noirq(struct intel_display* display)
{
	return 0;
}


int
intel_display_driver_probe_nogem(struct intel_display* display)
{
	return 0;
}


int
intel_display_driver_probe(struct intel_display* display)
{
	return 0;
}


int
intel_display_driver_pm_suspend(struct intel_display* display)
{
	return 0;
}


void
intel_display_driver_pm_suspend_late(struct intel_display* display,
	bool s2idle)
{
}


NOTHING(intel_display_driver_early_probe)
NOTHING(intel_display_driver_register)
NOTHING(intel_display_driver_unregister)
NOTHING(intel_display_driver_init_hw)
NOTHING(intel_display_driver_remove)
NOTHING(intel_display_driver_remove_noirq)
NOTHING(intel_display_driver_remove_nogem)
NOTHING(intel_display_driver_shutdown)
NOTHING(intel_display_driver_shutdown_late)
NOTHING(intel_display_driver_pm_resume_early)
NOTHING(intel_display_driver_pm_resume)
NOTHING(intel_display_driver_pm_runtime_suspend)
NOTHING(intel_display_driver_pm_runtime_suspend_late)
NOTHING(intel_display_driver_pm_runtime_resume_early)
NOTHING(intel_display_driver_pm_runtime_resume)
NOTHING(intel_display_driver_runtime_pm_enable)
NOTHING(intel_display_driver_runtime_pm_disable)


/* #pragma mark - parts of a screen */

NOTHING(i9xx_display_sr_save)
NOTHING(i9xx_display_sr_restore)
NOTHING(intel_dmc_suspend)
NOTHING(intel_dmc_resume)
NOTHING(intel_dpt_suspend)
NOTHING(intel_dpt_resume)
NOTHING(intel_gmbus_reset)
NOTHING(intel_overlay_reset)
NOTHING(intel_pps_unlock_regs_wa)
NOTHING(intel_sbi_init)
NOTHING(intel_sbi_fini)
NOTHING(ilk_display_rps_enable)
NOTHING(ilk_display_rps_disable)
NOTHING(intel_display_power_cleanup)
NOTHING(intel_display_reset_prepare)

/* settings of the clocks, that work around mistakes in a chip's screen part */
NOTHING(intel_display_bdw_clock_gating_disable_fbcq)
NOTHING(intel_display_bdw_clock_gating_kvm_notif)
NOTHING(intel_display_bdw_clock_gating_vblank_in_srd)
NOTHING(intel_display_bxt_init_clock_gating)
NOTHING(intel_display_cfl_init_clock_gating)
NOTHING(intel_display_disable_trickle_feed)
NOTHING(intel_display_g4x_init_clock_gating)
NOTHING(intel_display_gen6_init_clock_gating)
NOTHING(intel_display_glk_init_clock_gating)
NOTHING(intel_display_hsw_init_clock_gating)
NOTHING(intel_display_i965gm_init_clock_gating)
NOTHING(intel_display_ilk_init_clock_gating)
NOTHING(intel_display_ivb_init_clock_gating)
NOTHING(intel_display_kbl_init_clock_gating)
NOTHING(intel_display_skl_init_clock_gating)
NOTHING(intel_pch_init_clock_gating)


/*	While the card draws, the screen part must not go to its deepest sleep. It is
	not this code that lets it. The caller only looks whether there is an
	answer. */
struct ref_tracker*
intel_display_power_get(struct intel_display* display,
	enum intel_display_power_domain domain)
{
	return INTEL_WAKEREF_DEF;
}


void
__intel_display_power_put_async(struct intel_display* display,
	enum intel_display_power_domain domain, struct ref_tracker* wakeref,
	int delay)
{
}


/* #pragma mark - interrupts */

/*	The screen's interrupts are intel_extreme's, and so is the one handler of the
	card (section 5, patch P5). The handlers in i915_irq.c that call these are
	not installed. If one were, a screen interrupt would keep coming, because
	nobody takes it away here. */

NOTHING(intel_display_irq_reset)
NOTHING(intel_display_irq_postinstall)


void
intel_display_irq_ack(struct intel_display* display,
	struct intel_display_irq_state* state)
{
}


bool
intel_display_irq_handler(struct intel_display* display,
	const struct intel_display_irq_state* state)
{
	return false;
}


u32
i9xx_display_irq_enable_mask(struct intel_display* display)
{
	return 0;
}


/* on Gen 5 to 7 this is also what lets the drawing side through; R5 has none */
void
ilk_display_irq_master_disable(struct intel_display* display, u32* _display,
	u32* _south)
{
	*_display = 0;
	*_south = 0;
}


void
ilk_display_irq_master_enable(struct intel_display* display, u32 forDisplay,
	u32 south)
{
}


u32
gen11_gu_misc_irq_ack(struct intel_display* display, const u32 master)
{
	return 0;
}


void
gen11_gu_misc_irq_handler(struct intel_display* display, const u32 found)
{
}


/* #pragma mark - a reset of the card */


bool
intel_display_reset_supported(struct intel_display* display)
{
	return false;
}


bool
intel_display_reset_test(struct intel_display* display)
{
	return false;
}


void
intel_display_reset_finish(struct intel_display* display, bool testOnly)
{
}


/* #pragma mark - buffers that are on a screen: none */


bool
intel_has_pending_fb_unpin(struct intel_display* display)
{
	return false;
}


u32
intel_dumb_fb_max_stride(struct drm_device* device, u32 format, u64 modifier)
{
	return 0;
}


unsigned int
intel_rotation_info_size(const struct intel_rotation_info* info)
{
	/* only the screen asks for a buffer that is turned */
	WARN_ON_ONCE(1);
	return 0;
}


unsigned int
intel_remapped_info_size(const struct intel_remapped_info* info)
{
	WARN_ON_ONCE(1);
	return 0;
}


void
__intel_frontbuffer_invalidate(struct intel_frontbuffer* front,
	enum fb_op_origin origin, unsigned int bits)
{
}


void
__i915_gem_object_frontbuffer_invalidate(struct drm_i915_gem_object* object,
	enum fb_op_origin origin)
{
}


void
__i915_gem_object_frontbuffer_flush(struct drm_i915_gem_object* object,
	enum fb_op_origin origin)
{
}


void
i915_gem_object_frontbuffer_put(struct i915_frontbuffer* front)
{
}


/* #pragma mark - calls of programs, with i915's own answers for "not there" */


int
intel_crtc_get_pipe_from_crtc_id_ioctl(struct drm_device* device, void* data,
	struct drm_file* file)
{
	return -ENOENT;
}


int
intel_sprite_set_colorkey_ioctl(struct drm_device* device, void* data,
	struct drm_file* file)
{
	return -ENOENT;
}


bool
intel_overlay_available(struct intel_display* display)
{
	return false;
}


int
intel_overlay_put_image_ioctl(struct drm_device* device, void* data,
	struct drm_file* file)
{
	return -ENODEV;
}


int
intel_overlay_attrs_ioctl(struct drm_device* device, void* data,
	struct drm_file* file)
{
	return -ENODEV;
}


/* #pragma mark - four more files that are left out */

/* i915_switcheroo.c: turning one of a laptop's two cards off */


int
i915_switcheroo_register(struct drm_i915_private* card)
{
	return 0;
}


void
i915_switcheroo_unregister(struct drm_i915_private* card)
{
}


/*	gt/intel_ggtt_gmch.c: memory for cards from before 2010, through Linux's AGP
	code. i915 does not start such a card then. */

int
intel_ggtt_gmch_probe(struct i915_ggtt* table)
{
	return -ENODEV;
}


int
intel_ggtt_gmch_enable_hw(struct drm_i915_private* card)
{
	return -ENODEV;
}


void
intel_ggtt_gmch_flush(void)
{
}


/* i915_sysfs.c: Linux's files about a card */


void
i915_setup_sysfs(struct drm_i915_private* card)
{
}


void
i915_teardown_sysfs(struct drm_i915_private* card)
{
}


struct drm_i915_private*
kdev_minor_to_i915(struct device* entry)
{
	struct drm_minor* minor = dev_get_drvdata(entry);

	return to_i915(minor->dev);
}


/* i915_vgpu.c: a card that is shared out to guests of a virtual machine */


void
intel_vgpu_detect(struct drm_i915_private* card)
{
}


bool
intel_vgpu_active(struct drm_i915_private* card)
{
	return false;
}


void
intel_vgpu_register(struct drm_i915_private* card)
{
}


bool
intel_vgpu_has_full_ppgtt(struct drm_i915_private* card)
{
	return false;
}


bool
intel_vgpu_has_hwsp_emulation(struct drm_i915_private* card)
{
	return false;
}


bool
intel_vgpu_has_huge_gtt(struct drm_i915_private* card)
{
	return false;
}


int
intel_vgt_balloon(struct i915_ggtt* table)
{
	return 0;
}


void
intel_vgt_deballoon(struct i915_ggtt* table)
{
}
