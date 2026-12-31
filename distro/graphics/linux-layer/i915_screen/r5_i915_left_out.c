/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * i915's answers for the parts of its screen code that R5 leaves out: protected
 * films (HDCP) and panels on DSI, because the headers that they stand on are GPL;
 * and the sound of Valleyview, a card that R5 does not start. intel_acpi.c is GPL
 * itself.
 *
 * Built with i915's own headers, so the compiler compares every declaration.
 */


#include <drm/intel/display_parent_interface.h>

#include <lx/haiku.h>

#include "display/icl_dsi.h"
#include "display/intel_bios.h"
#include "display/intel_acpi.h"
#include "display/intel_display_core.h"
#include "display/intel_display_types.h"
#include "display/intel_dp_hdcp.h"
#include "display/intel_dsi.h"
#include "display/intel_dsi_dcs_backlight.h"
#include "display/intel_hdcp.h"
#include "display/intel_lpe_audio.h"
#include "display/vlv_dsi.h"
#include "display/vlv_dsi_pll.h"
#include "i915_drv.h"
#include "i915_hdcp_gsc.h"
#include "i915_irq.h"
#include "i915_vgpu.h"


/* #pragma mark - protected films */

/*	No connector gets the property for it, so nothing ever asks. */
const struct intel_display_hdcp_interface i915_display_hdcp_interface;


bool
is_hdcp_supported(struct intel_display* display, enum port port)
{
	return false;
}


int
intel_hdcp_init(struct intel_connector* connector,
	struct intel_digital_port* port, const struct intel_hdcp_shim* way)
{
	return -EOPNOTSUPP;
}


int
intel_dp_hdcp_init(struct intel_digital_port* port,
	struct intel_connector* connector)
{
	return -EOPNOTSUPP;
}


int
intel_hdcp_disable(struct intel_connector* connector)
{
	return 0;
}


void
intel_hdcp_enable(struct intel_atomic_state* state,
	struct intel_encoder* encoder, const struct intel_crtc_state* pipe,
	const struct drm_connector_state* connector)
{
}


void
intel_hdcp_update_pipe(struct intel_atomic_state* state,
	struct intel_encoder* encoder, const struct intel_crtc_state* pipe,
	const struct drm_connector_state* connector)
{
}


void
intel_hdcp_atomic_check(struct drm_connector* connector,
	struct drm_connector_state* before, struct drm_connector_state* after)
{
}


void
intel_hdcp_component_init(struct intel_display* display)
{
}


void
intel_hdcp_component_fini(struct intel_display* display)
{
}


void
intel_hdcp_cancel_works(struct intel_connector* connector)
{
}


void
intel_hdcp_cleanup(struct intel_connector* connector)
{
}


void
intel_hdcp_handle_cp_irq(struct intel_connector* connector)
{
}


/* #pragma mark - panels on DSI */

int r5_i915_irq_install(struct drm_i915_private* i915);


/*	i915_driver.c calls this one in the place of intel_irq_install()
	(scripts/linux-layer-files.sh). i915 has read the card's table by now, and has
	not touched a screen: the last place to leave a panel on DSI as it is. Without
	its code that panel would go black. */
int
r5_i915_irq_install(struct drm_i915_private* i915)
{
	if (intel_bios_is_dsi_present(i915->display, NULL)) {
		lx_haiku_log("i915: this computer has a panel on DSI, which Intel's own "
			"driver cannot show here yet\n");
		return -EOPNOTSUPP;
	}
	return intel_irq_install(i915);
}


void
icl_dsi_init(struct intel_display* display,
	const struct intel_bios_encoder_data* about)
{
}


void
vlv_dsi_init(struct intel_display* display)
{
}


void
icl_dsi_frame_update(struct intel_crtc_state* pipe)
{
}


int
vlv_dsi_min_cdclk(const struct intel_crtc_state* pipe)
{
	return 0;
}


int
intel_dsi_dcs_init_backlight_funcs(struct intel_connector* connector)
{
	return -ENODEV;
}


bool
bxt_dsi_pll_is_enabled(struct intel_display* display)
{
	return false;
}


void
assert_dsi_pll_enabled(struct intel_display* display)
{
}


/* #pragma mark - memory */

/*	Linux reads from the bridge how much memory the firmware sets apart for graphics,
	in a file that is GPL. Without it i915 takes ordinary memory, does not go on with
	the firmware's picture, and does not keep a smaller copy of the picture (FBC). A
	length of 0 is an end one below the start. */
struct resource intel_graphics_stolen_res = { .start = 0, .end = -1 };


/* no computer around this one keeps a part of the table of addresses */
int
intel_vgt_balloon(struct i915_ggtt* table)
{
	return 0;
}


void
intel_vgt_deballoon(struct i915_ggtt* table)
{
}


/* #pragma mark - sound of Valleyview */


int
intel_lpe_audio_init(struct intel_display* display)
{
	return -ENODEV;
}


void
intel_lpe_audio_teardown(struct intel_display* display)
{
}


void
intel_lpe_audio_irq_handler(struct intel_display* display)
{
}


void
intel_lpe_audio_notify(struct intel_display* display,
	enum transcoder transcoder, enum port port, const void* eld, int clock,
	bool isDP)
{
}


/* #pragma mark - the names of the screens for the firmware */

/*	The firmware gets a list of screens without names. OpenBSD does the same. */


void
intel_register_dsm_handler(void)
{
}


void
intel_unregister_dsm_handler(void)
{
}


void
intel_acpi_device_id_update(struct intel_display* display)
{
}


void
intel_acpi_assign_connector_fwnodes(struct intel_display* display)
{
}


void
intel_acpi_video_register(struct intel_display* display)
{
}


void
intel_dsm_get_bios_data_funcs_supported(struct intel_display* display)
{
}
