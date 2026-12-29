/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "GraphicsCardName.h"

#include <Screen.h>

#include <string.h>


BString
graphics_card_name()
{
	accelerant_device_info device;
	memset(&device, 0, sizeof(device));
	BScreen screen;
	if (!screen.IsValid() || screen.GetDeviceInfo(&device) != B_OK)
		return BString();

	// The three basic drivers (vesa, framebuffer, virtio) give their own name
	// here, not the card's. Only vesa knows something of the card, and puts
	// it in the other field.
	BString name(device.name, sizeof(device.name));
	if (!name.IEndsWith(" driver"))
		return name;
	if (name.ICompare("VESA driver") != 0)
		return BString();
	return BString(device.chipset, sizeof(device.chipset));
}
