/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What scripts/test-r5-screens.cpp needs of Haiku's GraphicsDefs.h on a PC.
 */
#ifndef SCREENS_HOST_GRAPHICS_DEFS_H
#define SCREENS_HOST_GRAPHICS_DEFS_H


#include <OS.h>

typedef enum {
	B_RGB32 = 0x0008,
	B_RGBA32 = 0x2008
} color_space;


#endif	// SCREENS_HOST_GRAPHICS_DEFS_H
