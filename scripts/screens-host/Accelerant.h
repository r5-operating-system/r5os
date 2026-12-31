/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What scripts/test-r5-screens.cpp needs of Haiku's Accelerant.h on a PC.
 */
#ifndef SCREENS_HOST_ACCELERANT_H
#define SCREENS_HOST_ACCELERANT_H


#include <GraphicsDefs.h>

typedef struct {
	uint32	pixel_clock;
	uint16	h_display, h_sync_start, h_sync_end, h_total;
	uint16	v_display, v_sync_start, v_sync_end, v_total;
	uint32	flags;
} display_timing;

typedef struct {
	display_timing	timing;
	uint32			space;
	uint16			virtual_width, virtual_height;
	uint16			h_display_start, v_display_start;
	uint32			flags;
} display_mode;

enum {
	B_POSITIVE_HSYNC = 1,
	B_POSITIVE_VSYNC = 2,
	B_8_BIT_DAC = 4
};

enum {
	B_DPMS_ON = 1,
	B_DPMS_STAND_BY = 2,
	B_DPMS_SUSPEND = 4,
	B_DPMS_OFF = 8
};

// the hooks that r5_screens.cpp has, with numbers of the test
enum {
	B_ACCELERANT_RETRACE_SEMAPHORE = 1,
	B_MOVE_CURSOR,
	B_SET_CURSOR_SHAPE,
	B_SET_CURSOR_BITMAP,
	B_SHOW_CURSOR,
	B_DPMS_CAPABILITIES,
	B_DPMS_MODE,
	B_SET_DPMS_MODE
};

typedef status_t (*set_cursor_bitmap)(uint16 width, uint16 height, uint16 hotX,
	uint16 hotY, color_space space, uint16 bytesPerRow, const uint8* bits);
typedef void (*show_cursor)(bool show);


#endif	// SCREENS_HOST_ACCELERANT_H
