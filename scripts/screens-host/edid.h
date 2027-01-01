/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What scripts/test-r5-screens.cpp needs of Haiku's edid.h on a PC.
 */
#ifndef SCREENS_HOST_EDID_H
#define SCREENS_HOST_EDID_H


#include <OS.h>

typedef struct {
	uint8	raw[128];
} edid1_raw;

typedef struct {
	int		unused;
} edid1_info;

void edid_decode(edid1_info* edid, const edid1_raw* raw);


#endif	// SCREENS_HOST_EDID_H
