/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "card_name.h"

#include <intel_extreme_devices.h>


const char*
intel_card_name(uint16 device)
{
	for (const supported_device& known : kSupportedDevices) {
		if (known.device_id == device)
			return DeviceType(known.type).CardName();
	}
	return NULL;
}
