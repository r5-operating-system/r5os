/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The private calls between an accelerant and a driver that runs the screens
 * itself, because the core from the card's maker does (docs/design/
 * GPU-LINUX-CORE.md, section 6). The engine r5_display_engine_kernel
 * (R5DisplayKernel.h) makes them; nobody else should. They are not part of the R5
 * GPU interface and may change with every build: accelerant and driver come
 * together, and GET_INFO tells when they do not.
 *
 * Only for root, on the node in /dev/graphics. Every struct is whole: no
 * pointers of the kernel, and what is not used is 0.
 */
#ifndef R5_SCREEN_CALLS_H
#define R5_SCREEN_CALLS_H


#include <stdint.h>


#define R5_SCREEN_VERSION			7u

/* The node of Intel's cards in /dev; "_" and the place on the bus follow. app_server
 * looks for it too. */
#define R5_SCREEN_NODE_INTEL		"graphics/intel_gpu"
/* The file of the driver behind that node. "intel_gpu" is another driver, without the
 * screens. */
#define R5_SCREEN_DRIVER_INTEL		"intel_gpu_screen"

/* B_DEVICE_OP_CODES_END (9999) + 0x6000; r5_gpu.h has the numbers from 0x5000 */
#define R5_SCREEN_OP_BASE			34575u

enum {
	R5_SCREEN_GET_INFO = R5_SCREEN_OP_BASE,	/* struct r5_screen_info */
	R5_SCREEN_DETECT,						/* struct r5_screen_connector */
	R5_SCREEN_BUFFER_CREATE,				/* struct r5_screen_buffer */
	R5_SCREEN_BUFFER_DELETE,				/* struct r5_screen_buffer */
	R5_SCREEN_COMMIT,						/* struct r5_screen_commit */
	R5_SCREEN_FLIP,							/* struct r5_screen_flip */
	R5_SCREEN_FLIP_PENDING,					/* struct r5_screen_flip */
	R5_SCREEN_CURSOR,						/* struct r5_screen_cursor */
	R5_SCREEN_CHANGES,						/* uint32_t */
	R5_SCREEN_GET_BRIGHTNESS,				/* struct r5_screen_brightness */
	R5_SCREEN_SET_BRIGHTNESS,				/* struct r5_screen_brightness */
	R5_SCREEN_WAIT_BLANK					/* uint32_t, a connector */
};

#define R5_SCREEN_MAX_CONNECTORS	16
#define R5_SCREEN_MAX_OUTPUTS		4
#define R5_SCREEN_MAX_MODES			128
#define R5_SCREEN_MAX_EDID			512

struct r5_screen_info {
	uint32_t	version;			/* R5_SCREEN_VERSION */
	uint32_t	connector_count;
	uint16_t	vendor;				/* of the card, PCI */
	uint16_t	device;
	uint32_t	max_width;			/* of a picture */
	uint32_t	max_height;
	char		core[32];			/* "amdgpu" */
	uint32_t	max_cursor;			/* the side of a pointer; 0: none */
	uint32_t	_pad;
};

#define R5_SCREEN_MODE_HSYNC_POSITIVE	0x1
#define R5_SCREEN_MODE_VSYNC_POSITIVE	0x2

/* As struct r5_display_mode. A commit takes only modes that DETECT gave. A built-in
 * panel has smaller sizes too: the card makes them as large as the panel. */
struct r5_screen_mode {
	uint32_t	clock;				/* kHz */
	uint16_t	h_active, h_sync_start, h_sync_end, h_total;
	uint16_t	v_active, v_sync_start, v_sync_end, v_total;
	uint32_t	flags;
};

struct r5_screen_connector {
	uint32_t	index;				/* in: 0 to connector_count - 1 */
	uint32_t	type;				/* enum r5_display_connector_type */
	uint32_t	connected;
	uint32_t	edid_size;
	uint32_t	mode_count;			/* the one that the screen prefers is first */
	uint32_t	hdr;				/* 1: a commit may ask for HDR here. The driver can
									 * do it, and the screen says that it takes PQ. */
	char		name[16];			/* "eDP-1" */
	struct r5_screen_mode	modes[R5_SCREEN_MAX_MODES];
	uint8_t		edid[R5_SCREEN_MAX_EDID];
};

/* What a pixel of 32 bits is: B, G, R, and one byte that nobody looks at; or, from
 * the lowest bit, 10 bits each of R, G and B, and two that nobody looks at. The
 * second one is only for HDR. */
#define R5_SCREEN_FORMAT_8		0u
#define R5_SCREEN_FORMAT_10		1u

/* A picture that a screen can show, in the memory of the caller. */
struct r5_screen_buffer {
	uint32_t	width;				/* in */
	uint32_t	height;				/* in */
	uint32_t	number;				/* out; in for BUFFER_DELETE; a multiple of 256 */
	uint32_t	bytes_per_row;
	uint64_t	bytes;
	uint64_t	address;
	int32_t		area;
	uint32_t	format;				/* in: R5_SCREEN_FORMAT_* */
};

/* How the colours go to the screen (docs/design/HDR.md). All 0 is an ordinary
 * picture: every commit says it anew, so nothing of HDR stays behind. */
struct r5_screen_colors {
	uint32_t	hdr;				/* 1: PQ, in the colours of BT.2020 */
	/* of the picture, for the screen, in cd/m2; 0: not known */
	uint32_t	brightest;
	uint32_t	brightest_average;	/* of a whole picture */
	uint32_t	darkest;			/* in 1/10000 cd/m2 */
	/* out: bits for each colour on the cable. A driver takes fewer when 10 do not
	 * fit, and does not refuse. 0: this driver does not say it. */
	uint32_t	depth;
	uint32_t	_pad;
};

struct r5_screen_output {
	uint32_t	connector;
	uint32_t	buffer;				/* its number */
	/* of the picture in that memory; all 0: as BUFFER_CREATE made it */
	uint32_t	width;
	uint32_t	height;
	uint32_t	bytes_per_row;
	struct r5_screen_mode	mode;
	struct r5_screen_colors	colors;
};

/* CHANGES gives another number after a cable went in or out, or when a screen says
 * something else about itself. It costs nothing to ask. DETECT tells what it is. */

/* WAIT_BLANK comes back at the start of the next blank of that screen: then the
 * picture of the last flip is there. An error when it shows nothing, and always
 * B_UNSUPPORTED with "display_retrace false" in the settings of the driver. */

/* Shows these, and turns every other screen off. All or nothing. */
struct r5_screen_commit {
	uint32_t	count;
	uint32_t	main_buffer;		/* R5_GPU_SCANOUT_MAIN gives this one; or 0 */
	struct r5_screen_output	outputs[R5_SCREEN_MAX_OUTPUTS];
};

/* Shows another picture of the same size from the next blank on. "buffer" is the
 * number of one, or display_offset of R5_GPU_SCANOUT_BO. When the one before is
 * not shown yet, it waits for that. */
struct r5_screen_flip {
	uint32_t	connector;
	uint32_t	buffer;
	uint32_t	pending;			/* out, of FLIP_PENDING */
	uint32_t	_pad;
};

/* The pointer on one screen. The buffer has rows of width * 4 bytes: B, G, R and
 * alpha, already multiplied. */
#define R5_SCREEN_CURSOR_LATER	0x1	/* only another place: do not wait for it */
struct r5_screen_cursor {
	uint32_t	connector;
	uint32_t	buffer;				/* 0: no pointer here */
	uint32_t	width;
	uint32_t	height;
	int32_t		x;					/* its top left on this screen */
	int32_t		y;
	uint32_t	flags;
	uint32_t	_pad;
};

/* The light behind a panel. 0 is the lowest that the panel can have, not off. A
 * screen that is off keeps it for later. */
struct r5_screen_brightness {
	uint32_t	connector;
	uint32_t	level;				/* 0 to max */
	uint32_t	max;				/* out, of GET_BRIGHTNESS */
	uint32_t	_pad;
};


#endif	/* R5_SCREEN_CALLS_H */
