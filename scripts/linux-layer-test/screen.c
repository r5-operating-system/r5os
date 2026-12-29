/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What i915 asks of its screen when there is none (r5_i915_no_screen.c). That
 * the names have the right shape is seen by the compiler; this looks at the
 * answers on which i915 goes one way or the other.
 */


#include <drm/drm_drv.h>
#include <drm/intel/i915_drm.h>

#include "display/intel_display_core.h"
#include "display/intel_display_device.h"
#include "display/intel_display_driver.h"
#include "display/intel_display_irq.h"
#include "display/intel_display_power.h"
#include "display/intel_display_reset.h"
#include "display/intel_overlay.h"

#include "test.h"


void
test_no_screen(void)
{
	struct drm_device* device = kzalloc_obj(*device);
	struct intel_display_irq_state state = {};
	struct intel_display* display;
	struct pci_dev* card = kzalloc_obj(*card);
	u32 first = 5, second = 5;

	BUG_ON(card == NULL || device == NULL);
	device->driver_features = ~0u;
	pci_set_drvdata(card, device);
	CHECK(!intel_display_driver_probe_defer(card));
	display = intel_display_device_probe(card, NULL);
	CHECK(!IS_ERR_OR_NULL(display) && display->drm == device);
	/* intel_uncore.c reads this one itself */
	CHECK(!HAS_FPGA_DBG_UNCLAIMED(display) && !HAS_DISPLAY(display));

	intel_display_device_info_runtime_init(display);
	CHECK(device->driver_features == ~(u32)(DRIVER_MODESET | DRIVER_ATOMIC));
	CHECK(!intel_display_device_present(display));
	CHECK(intel_display_driver_probe_noirq(display) == 0);
	CHECK(intel_display_driver_probe_nogem(display) == 0);
	CHECK(intel_display_driver_probe(display) == 0);

	/* i915 stops when this is NULL */
	CHECK(intel_display_power_get(display, POWER_DOMAIN_GT_IRQ) != NULL);
	CHECK(!intel_display_reset_test(display));
	CHECK(!intel_display_reset_supported(display));
	CHECK(!intel_display_irq_handler(display, &state));
	CHECK(gen11_gu_misc_irq_ack(display, ~0u) == 0);
	ilk_display_irq_master_disable(display, &first, &second);
	CHECK(first == 0 && second == 0);
	CHECK(!intel_overlay_available(display));
	CHECK(intel_overlay_attrs_ioctl(device, NULL, NULL) == -ENODEV);

	/* no memory of the firmware for the core */
	CHECK(resource_size(&intel_graphics_stolen_res) == 0);

	intel_display_device_remove(display);
	/* when the start went wrong before there was one */
	intel_display_device_remove(NULL);
	kfree(device);
	kfree(card);
}
