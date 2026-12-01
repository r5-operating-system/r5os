/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 display outputs: the accelerant's further outputs, for app_server's
 * multi-screen support (docs/DISPLAY-CORE.md, "Extended desktop").
 * Private accelerant hooks, asked for with get_accelerant_hook(); an
 * accelerant without them returns NULL and app_server keeps one screen.
 * The main screen (the panel, or the first screen at boot) is not one of
 * these outputs.
 *
 * An output exists for every connector the accelerant can drive, also
 * while nothing is plugged in; "connected" follows the hot-plug detect.
 * The accelerant polls the HPD pins (Linux falls back to polling when a
 * connector has no HPD interrupt; R5 has no display interrupt handler) and
 * bumps the generation when an output changes. app_server polls the
 * generation and then asks again.
 *
 * radeon_hd implements them on libr5display (r5_display_core.cpp).
 */
#ifndef R5_DISPLAY_OUTPUTS_H
#define R5_DISPLAY_OUTPUTS_H


#include <Accelerant.h>
#include <GraphicsDefs.h>
#include <common/edid.h>
	// headers/private/graphics/common; not every user has that directory
	// on its include path


// Feature codes for get_accelerant_hook(); 'R5o' + number, outside
// Haiku's B_* range.
#define R5_DISPLAY_OUTPUT_COUNT			0x52356f01
#define R5_GET_DISPLAY_OUTPUT			0x52356f02
#define R5_SET_DISPLAY_OUTPUT_MODE		0x52356f03
#define R5_DISPLAY_OUTPUT_OFF			0x52356f04
#define R5_DISPLAY_OUTPUTS_GENERATION	0x52356f05

#define R5_DISPLAY_OUTPUT_MAX_MODES		8


typedef struct r5_display_output_info {
	uint32			index;
	char			connector[16];		// "HDMI-A-1"
	bool			connected;			// HPD high and an EDID was read
	bool			active;				// a mode is set and scanned out
	bool			hasEdid;
	edid1_info		edid;
	// The modes this output can drive now; the first is the preferred one.
	uint32			modeCount;
	display_mode	modes[R5_DISPLAY_OUTPUT_MAX_MODES];
} r5_display_output_info;


// What app_server draws into: the buffer the output scans out, in the
// app_server team (the accelerant runs there).
typedef struct r5_display_output_buffer {
	void*			bits;
	uint32			bytesPerRow;
	uint32			width;
	uint32			height;
	color_space		space;
} r5_display_output_buffer;


typedef uint32 (*r5_display_output_count_hook)(void);
typedef status_t (*r5_get_display_output_hook)(uint32 index,
	r5_display_output_info* info);
// Starts the output with one of its modes and returns its buffer. A mode
// the output does not list is B_BAD_VALUE.
typedef status_t (*r5_set_display_output_mode_hook)(uint32 index,
	const display_mode* mode, r5_display_output_buffer* buffer);
typedef status_t (*r5_display_output_off_hook)(uint32 index);
// Changes whenever an output was plugged in, unplugged, started or stopped.
typedef uint32 (*r5_display_outputs_generation_hook)(void);


#endif	// R5_DISPLAY_OUTPUTS_H
