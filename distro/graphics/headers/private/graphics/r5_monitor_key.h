/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * The key a monitor is remembered by (docs/DISPLAY-CORE.md, round 10), the
 * same in app_server and on the Settings Display page: vendor, product and
 * serial from the monitor_info BScreen::GetMonitorInfo() gives, as
 * "VVV-pppp-serial". Only letters, digits and '-' so it fits one word of
 * the radeon_hd settings line "multi_screen_place <key> <x> <y>". The idea
 * of a per-monitor key is the one of air/OS DisplayLayout::MakeKey(); the
 * code is R5's own.
 */
#ifndef R5_MONITOR_KEY_H
#define R5_MONITOR_KEY_H


#include <Accelerant.h>

#include <stdio.h>
#include <string.h>


static inline void
r5_monitor_key(const monitor_info* info, char* key, size_t size)
{
	if (key == NULL || size == 0)
		return;
	key[0] = 0;
	if (info == NULL || info->vendor[0] == 0)
		return;
	snprintf(key, size, "%.3s-%04x-%.32s", info->vendor,
		(unsigned)(info->product_id & 0xffff), info->serial_number);
	size_t length = strlen(key);
	while (length > 0 && key[length - 1] == '-')
		key[--length] = 0;
	for (char* c = key; *c != 0; c++) {
		if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z')
				|| (*c >= '0' && *c <= '9') || *c == '-'))
			*c = '_';
	}
}


#endif	// R5_MONITOR_KEY_H
