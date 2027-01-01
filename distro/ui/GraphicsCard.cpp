/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What every program says about the graphics card: Information and Display in
 * Settings, Device Manager and ActivityMonitor.
 */


#include "R5UI.h"

#include <Catalog.h>
#include <Screen.h>
#include <String.h>

#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: Graphics card"


status_t
r5_graphics_card_name(BString* _name)
{
	if (_name == NULL)
		return B_BAD_VALUE;

	accelerant_device_info device;
	memset(&device, 0, sizeof(device));
	BScreen screen;
	if (!screen.IsValid())
		return B_ERROR;
	status_t status = screen.GetDeviceInfo(&device);
	if (status != B_OK)
		return status;

	// The three basic drivers (vesa, framebuffer, virtio) give their own name
	// here, not the card's. Only vesa knows something of the card, and puts
	// it in the other field.
	BString name(device.name, sizeof(device.name));
	if (name.IEndsWith(" driver")) {
		if (name.ICompare("VESA driver") != 0)
			return B_NAME_NOT_FOUND;
		name.SetTo(device.chipset, sizeof(device.chipset));
	}
	if (name.IsEmpty())
		return B_NAME_NOT_FOUND;
	*_name = name;
	return B_OK;
}


status_t
r5_graphics_driver_name(const char* maker, const char* driver,
	BString* _name)
{
	if (_name == NULL)
		return B_BAD_VALUE;

	if (driver == NULL || driver[0] == '\0') {
		*_name = B_TRANSLATE("R5 driver");
		return B_OK;
	}
	if (maker == NULL) {
		*_name = driver;
		return B_OK;
	}
	*_name = B_TRANSLATE_COMMENT("%maker% driver (%driver%)",
		"For example: Intel driver (i915)");
	_name->ReplaceFirst("%maker%", maker);
	_name->ReplaceFirst("%driver%", driver);
	return B_OK;
}
