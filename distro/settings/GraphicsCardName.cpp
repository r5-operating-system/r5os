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
	return BString(device.name, sizeof(device.name));
}
