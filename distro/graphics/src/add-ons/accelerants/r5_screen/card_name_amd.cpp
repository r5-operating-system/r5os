/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "card_name.h"

#include <radeon_hd_devices.h>


const char*
amd_card_name(uint16 device)
{
	for (const supported_device& known : kSupportedDevices) {
		if (known.pciID == device)
			return known.deviceName;
	}
	return NULL;
}
