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


#define R5_SCREEN_VERSION			1u

/* B_DEVICE_OP_CODES_END (9999) + 0x6000; r5_gpu.h has the numbers from 0x5000 */
#define R5_SCREEN_OP_BASE			34575u

enum {
	R5_SCREEN_GET_INFO = R5_SCREEN_OP_BASE,	/* struct r5_screen_info */
	R5_SCREEN_DETECT,						/* struct r5_screen_connector */
	R5_SCREEN_BUFFER_CREATE,				/* struct r5_screen_buffer */
	R5_SCREEN_BUFFER_DELETE,				/* struct r5_screen_buffer */
	R5_SCREEN_COMMIT						/* struct r5_screen_commit */
};

#define R5_SCREEN_MAX_CONNECTORS	16
#define R5_SCREEN_MAX_OUTPUTS		4
#define R5_SCREEN_MAX_MODES			64
#define R5_SCREEN_MAX_EDID			512

struct r5_screen_info {
	uint32_t	version;			/* R5_SCREEN_VERSION */
	uint32_t	connector_count;
	uint16_t	vendor;				/* of the card, PCI */
	uint16_t	device;
	uint32_t	max_width;			/* of a picture */
	uint32_t	max_height;
	char		core[32];			/* "amdgpu" */
};

#define R5_SCREEN_MODE_HSYNC_POSITIVE	0x1
#define R5_SCREEN_MODE_VSYNC_POSITIVE	0x2

/* As struct r5_display_mode. A commit takes only modes that DETECT gave. */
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
	char		name[16];			/* "eDP-1" */
	struct r5_screen_mode	modes[R5_SCREEN_MAX_MODES];
	uint8_t		edid[R5_SCREEN_MAX_EDID];
};

/* A picture that a screen can show, in the memory of the caller. 32 bits per
 * pixel: B, G, R, and one byte that nobody looks at. */
struct r5_screen_buffer {
	uint32_t	width;				/* in */
	uint32_t	height;				/* in */
	uint32_t	number;				/* out; in for BUFFER_DELETE; never 0 */
	uint32_t	bytes_per_row;
	uint64_t	bytes;
	uint64_t	address;
	int32_t		area;
	uint32_t	_pad;
};

struct r5_screen_output {
	uint32_t	connector;
	uint32_t	buffer;				/* its number */
	struct r5_screen_mode	mode;
};

/* Shows these, and turns every other screen off. All or nothing. */
struct r5_screen_commit {
	uint32_t	count;
	uint32_t	_pad;
	struct r5_screen_output	outputs[R5_SCREEN_MAX_OUTPUTS];
};


#endif	/* R5_SCREEN_CALLS_H */
