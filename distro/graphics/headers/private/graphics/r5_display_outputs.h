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
// 15 Dec 2026 (GPU performance round 1, A2 and A3): show another buffer on
// a screen at its next vertical blank, and ask whether that happened.
#define R5_DISPLAY_FLIP					0x52356f06
#define R5_DISPLAY_FLIP_PENDING			0x52356f07

// The screen index of the main screen in the two flip hooks; any other
// index is an output index as above (the output must be started).
#define R5_DISPLAY_MAIN_SCREEN			0xffffffffu
// The display offset that puts the screen's own buffer back: the boot frame
// buffer of the main screen, the buffer R5_SET_DISPLAY_OUTPUT_MODE returned
// for an output.
#define R5_DISPLAY_FLIP_OWN				0xffffffffffffffffull

// Of a television with many sizes and rates too (R5_SCREEN_MAX_MODES).
#define R5_DISPLAY_OUTPUT_MAX_MODES		128


typedef struct r5_display_output_info {
	uint32			index;
	char			connector[16];		// "HDMI-A-1"
	bool			connected;			// HPD high and an EDID was read
	bool			active;				// a mode is set and scanned out
	bool			hasEdid;
	edid1_info		edid;
	// The modes this output can drive now, one for each size and rate; the first
	// is the preferred one.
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
// the output does not list is B_BAD_VALUE. After an error the output shows what
// it did before, in the same buffer, when r5_display_output_info says that it is
// active; else it is off.
typedef status_t (*r5_set_display_output_mode_hook)(uint32 index,
	const display_mode* mode, r5_display_output_buffer* buffer);
typedef status_t (*r5_display_output_off_hook)(uint32 index);
// Changes whenever an output was plugged in, unplugged, started or stopped.
typedef uint32 (*r5_display_outputs_generation_hook)(void);
// Shows the buffer at displayOffset (r5_gpu_scanout.display_offset, a GPU
// buffer from R5_GPU_SCANOUT_BO) on the screen from its next
// vertical blank on; R5_DISPLAY_FLIP_OWN puts the screen's own buffer back.
// The buffer has the width, height and bytes per row of the screen's own
// buffer (a flip changes only the address, as Linux's fast plane update):
// another size is B_BAD_VALUE. A mode change of the screen puts its own
// buffer back; a commit for another screen (hot plug) keeps the shown one.
// The caller keeps the buffer until another one is shown and the flip is no
// longer pending.
typedef status_t (*r5_display_flip_hook)(uint32 index, uint64 displayOffset,
	uint32 width, uint32 height, uint32 bytesPerRow);
// 1 while the screen still shows the buffer before the last flip, 0 once it
// shows the new one, a negative error when the screen shows nothing.
typedef int32 (*r5_display_flip_pending_hook)(uint32 index);


// The hardware pointer (#5609, "hardware_cursor true" in the radeon_hd
// settings): B_MOVE_CURSOR gets a point on the desktop, and this hook says
// where each screen sits on it, so the accelerant shows the pointer on every
// screen it is over. The main screen's top left is (mainLeft, mainTop);
// every output app_server started is listed by its index with its top left.
// An output that is not listed shows no pointer; an output that still
// mirrors the main screen shows it where the main screen does. NULL when
// the accelerant has no hardware pointer; app_server then draws it.
#define R5_DISPLAY_CURSOR_PLACES		0x52356f08

typedef struct r5_display_cursor_place {
	uint32			index;
	int32			left;
	int32			top;
} r5_display_cursor_place;

typedef status_t (*r5_display_cursor_places_hook)(int32 mainLeft,
	int32 mainTop, const r5_display_cursor_place* places, uint32 count);


// Whether the main screen is the panel of the computer: 1 or 0. For touch,
// which belongs to the panel (docs/design/TOUCH.md, 2). The further outputs
// say it with their connector ("eDP-1").
#define R5_DISPLAY_MAIN_BUILT_IN		0x52356f09

typedef int32 (*r5_display_main_built_in_hook)(void);


// All screens off (true) for a sleep in S0ix, and on again (false) with the
// modes, buffers and places they had. While they are off the other hooks stay
// allowed: what they change is on the screens after the wake. An error on the
// way to sleep: the screens are on again. When they do not come on in two tries,
// the main screen comes on alone: B_OK, the outputs are not active, and the
// generation changes. B_DEV_NOT_READY, either way: that did not work either, and
// all count as off until the next (false) that works.
// NULL: the accelerant cannot do it.
#define R5_DISPLAY_SLEEP				0x52356f0a

typedef status_t (*r5_display_sleep_hook)(bool sleep);


// What a screen says in its EDID about HDR (r5_display_edid_hdr() in
// R5Display.h). \a output is the number of a further output, or
// R5_DISPLAY_MAIN_OUTPUT. The light is in cd/m2, 0 when the screen does not say
// it, and can be wrong.
#define R5_GET_DISPLAY_HDR				0x52356f0b
#define R5_DISPLAY_MAIN_OUTPUT			0xffffffff

typedef struct r5_display_hdr_info {
	bool		supported;		// the PQ curve, in the colours of BT.2020
	float		brightest;		// a small part of the screen
	float		brightestFull;	// the whole screen, held
	float		darkest;
	bool		canShow;		// this driver can send HDR to it now
} r5_display_hdr_info;

typedef status_t (*r5_get_display_hdr_hook)(uint32 output,
	r5_display_hdr_info* info);


// A screen in HDR, and back. The picture is a buffer of app_server's
// (R5_GPU_SCANOUT_NEW) of the size of the screen's mode: in HDR one with
// R5_GPU_SCANOUT_RGB10, whose numbers are PQ in the colours of BT.2020, and else an
// ordinary one or R5_DISPLAY_FLIP_OWN. From then on the flip hook takes buffers of
// the same kind and size, and in HDR not R5_DISPLAY_FLIP_OWN. The pointer of the
// display hardware gets the same colours. The light of the picture goes to the
// screen. In HDR a second call changes these. After an error the screen shows what
// it did before. A new mode of the screen is an ordinary picture again; other
// screens and the screens off and on do not change it.
#define R5_SET_DISPLAY_HDR				0x52356f0c

typedef struct r5_display_hdr_picture {
	bool		hdr;
	uint64		displayOffset;
	uint32		width;
	uint32		height;
	uint32		bytesPerRow;
	// in cd/m2; 0: not known
	float		brightest;
	float		brightestFull;
	float		darkest;
	float		white;			// of the pointer
	uint32		depth;			// out: bits for a colour on the cable, 0: unknown
} r5_display_hdr_picture;

typedef status_t (*r5_set_display_hdr_hook)(uint32 output,
	r5_display_hdr_picture* picture);

// Another light for the white of the pointer on a screen in HDR, in cd/m2.
#define R5_SET_DISPLAY_HDR_WHITE		0x52356f0d

typedef status_t (*r5_set_display_hdr_white_hook)(uint32 output, float white);


#endif	// R5_DISPLAY_OUTPUTS_H
