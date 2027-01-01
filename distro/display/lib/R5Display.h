/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display: the vendor-neutral display interface of R5.
 *
 * Above: what a graphics driver (the accelerant) asks for - which screens
 * there are, put this mode and this buffer on that screen. Below: the
 * services the caller gives the display engine - registers, time, log,
 * GPU memory, firmware and the video BIOS. A vendor engine sits in between:
 * libr5display_amd (AMD Display Core) first, later others.
 *
 * Private for now (docs/DISPLAY-CORE.md): the calls may still change until
 * the AMD engine shows a picture and the second vendor has been designed.
 * Only then do they go into docs/LIBR5.md and become fixed.
 *
 * Plain C, so a C++ accelerant, the PC test and a later kernel user can all
 * call it.
 */
#ifndef R5_DISPLAY_H
#define R5_DISPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Services the caller provides ------------------------------------- */

enum r5_display_log_level {
	R5_DISPLAY_LOG_ERROR = 0,
	R5_DISPLAY_LOG_WARN = 1,
	R5_DISPLAY_LOG_INFO = 2,
	R5_DISPLAY_LOG_DEBUG = 3
};

struct r5_display_host {
	/* sizeof(struct r5_display_host); fields are only added at the end */
	uint32_t size;
	void *cookie;

	/* Registers, as a byte offset into the GPU's register BAR */
	uint32_t (*read32)(void *cookie, uint32_t byteOffset);
	void (*write32)(void *cookie, uint32_t byteOffset, uint32_t value);

	/* Time: a monotonic clock, and a busy or sleeping wait */
	uint64_t (*now_ns)(void *cookie);
	void (*delay_us)(void *cookie, uint32_t us);

	/* One finished log line, without a newline */
	void (*log)(void *cookie, int level, const char *line);

	/*
	 * GPU memory the engine itself needs (firmware windows, mailboxes).
	 * gpuAddress is the address the display hardware uses (on AMD the MC
	 * address); cpu is a CPU mapping of the same memory.
	 */
	int (*gpu_alloc)(void *cookie, uint64_t size, uint64_t alignment,
		uint64_t *gpuAddress, void **cpu);
	void (*gpu_free)(void *cookie, uint64_t gpuAddress, void *cpu);

	/* A firmware file by name; NULL data when it is not there */
	int (*firmware_load)(void *cookie, const char *name, const void **data,
		size_t *size);
	void (*firmware_release)(void *cookie, const void *data);

	/*
	 * Video BIOS command tables (AtomBIOS on AMD): run table `index` with
	 * its parameter block; return 0 when it ran. NULL when the host has no
	 * interpreter; the engine then uses the display firmware where it can.
	 */
	int (*bios_execute)(void *cookie, int index, uint32_t *params,
		int paramsSize);
	bool (*bios_table_revision)(void *cookie, int index, uint8_t *frev,
		uint8_t *crev);

	/*
	 * The EDID of a connector, when the host has it itself (for example a
	 * panel EDID from ACPI). `type` is enum r5_display_connector_type.
	 * Returns the number of bytes, or a negative error when the host has
	 * none; the engine then reads it over its own DDC or AUX. NULL: always
	 * the engine.
	 */
	int (*read_edid)(void *cookie, uint32_t connector, uint32_t type,
		uint8_t *buffer, size_t size);

	/*
	 * DisplayPort AUX done by the host, for tests that have no AUX hardware:
	 * native DPCD access, or I2C over AUX (flags R5_DISPLAY_AUX_*; address
	 * is then the I2C address). Returns the bytes moved or a negative
	 * error. NULL: the engine uses its own AUX engine (the normal case).
	 */
	int (*dp_aux)(void *cookie, uint32_t connector, uint32_t flags,
		uint32_t address, uint8_t *data, uint32_t size);
};

/* --- The device ---------------------------------------------------------- */

struct r5_display_device {
	uint16_t vendor;		/* PCI vendor, 0x1002 for AMD */
	uint16_t device;		/* PCI device */
	uint16_t subsystemVendor;
	uint16_t subsystemDevice;
	uint8_t revision;		/* PCI revision */
	uint32_t internalRevision;	/* vendor's own silicon revision */

	const void *videoBios;	/* the video BIOS image (AMD: from VFCT) */
	size_t videoBiosSize;

	/*
	 * Where the GPU sees memory, in display hardware addresses. On AMD:
	 * the frame buffer (VRAM carve-out) window, its physical start, the
	 * GART window and its page table, and the AGP window (bottom above top
	 * means off).
	 */
	uint64_t fbStart;
	uint64_t fbEnd;
	uint64_t fbPhysical;
	uint64_t gartStart;
	uint64_t gartEnd;
	uint64_t gartPageTable;	/* page directory address, with its flags */
	uint64_t agpStart;
	uint64_t agpEnd;
	uint32_t memoryWidth;	/* bits */
	bool scanoutFromSystemMemory;	/* AMD: "S/G display", GPU VM for scanout */

	/*
	 * The open node of a driver that runs the screens in the kernel
	 * (R5DisplayKernel.h). Only that engine looks at it.
	 */
	int kernelNode;
};

/* --- Modes, buffers and outputs ------------------------------------------ */

#define R5_DISPLAY_AUX_WRITE	0x1
#define R5_DISPLAY_AUX_I2C		0x2	/* I2C over AUX instead of DPCD */
#define R5_DISPLAY_AUX_MOT		0x4	/* I2C: keep the transaction open */

enum r5_display_connector_type {
	R5_DISPLAY_CONNECTOR_UNKNOWN = 0,
	R5_DISPLAY_CONNECTOR_HDMI,
	R5_DISPLAY_CONNECTOR_DP,
	R5_DISPLAY_CONNECTOR_EDP,
	R5_DISPLAY_CONNECTOR_DVI,
	R5_DISPLAY_CONNECTOR_VGA
};

#define R5_DISPLAY_MODE_HSYNC_POSITIVE	0x1
#define R5_DISPLAY_MODE_VSYNC_POSITIVE	0x2
#define R5_DISPLAY_MODE_INTERLACED		0x4

struct r5_display_mode {
	uint32_t pixelClockKHz;
	uint16_t hActive, hFrontPorch, hSync, hTotal;
	uint16_t vActive, vFrontPorch, vSync, vTotal;
	uint32_t flags;
	uint8_t hdmiVic;		/* CEA/CTA video code, 0 when none */
	uint8_t bitsPerColour;	/* 6, 8, 10 or 12; 0 means 8 */
};

enum r5_display_format {
	R5_DISPLAY_FORMAT_XRGB8888 = 1,	/* B, G, R, X in memory */
	R5_DISPLAY_FORMAT_ARGB8888 = 2,
	R5_DISPLAY_FORMAT_XBGR2101010 = 3	/* red is the lowest; for HDR only */
};

struct r5_display_buffer {
	uint64_t gpuAddress;	/* where the display hardware reads it */
	uint32_t width;
	uint32_t height;
	uint32_t bytesPerRow;
	uint32_t format;		/* enum r5_display_format */
};

struct r5_display_connector_info {
	uint32_t index;
	uint32_t type;		/* enum r5_display_connector_type */
	bool connected;
	uint32_t edidSize;
	uint8_t edid[512];
};

/*
 * What the numbers of a picture mean. All 0: ordinary. In HDR they are PQ (SMPTE ST
 * 2084) in the colours of BT.2020, in a buffer of 10 bits, and the light is what the
 * screen hears of the picture: 0 is unknown.
 */
struct r5_display_colors {
	bool hdr;
	uint16_t brightest;		/* cd/m2 */
	uint16_t brightestFull;	/* cd/m2, the whole screen */
	uint32_t darkest;		/* in 1/10000 cd/m2 */
};

struct r5_display_output {
	uint32_t connector;
	struct r5_display_mode mode;
	struct r5_display_buffer buffer;
	struct r5_display_colors colors;	/* only of an engine with HDR */
};

/* --- The calls ------------------------------------------------------------ */

struct r5_display;
struct r5_display_engine;

/*
 * Makes an engine known (for example r5_display_engine_amd from
 * libr5display_amd, <R5DisplayAmd.h>). Engines are tried in the order they
 * were registered. Returns 0, or -1 when the list is full.
 */
int r5_display_register_engine(const struct r5_display_engine *engine);

/*
 * Opens the engine for this device: the first registered engine whose
 * probe accepts it. NULL when no engine fits or it could not start; the host log says why.
 */
struct r5_display *r5_display_open(const struct r5_display_host *host,
	const struct r5_display_device *device);

/* Takes over the display hardware: firmware, clocks, the pipes. */
int r5_display_start(struct r5_display *display);

uint32_t r5_display_connector_count(struct r5_display *display);

/* Looks at the connector again (hot plug) and fills in what it found. */
int r5_display_detect(struct r5_display *display, uint32_t connector,
	struct r5_display_connector_info *info);

/*
 * Shows these outputs and turns every other one off. The engine computes
 * clocks, bandwidth and the pipe layout itself.
 */
int r5_display_commit(struct r5_display *display,
	const struct r5_display_output *outputs, uint32_t count);

/* Shows another buffer on a running output (a page flip). */
int r5_display_flip(struct r5_display *display, uint32_t connector,
	const struct r5_display_buffer *buffer);

void r5_display_close(struct r5_display *display);

/* The engine's name, such as "amd-dc 3.2.384 (DCN 2.1)". */
const char *r5_display_engine_name(struct r5_display *display);

/*
 * The preferred mode of an EDID (its first detailed timing). Vendor
 * neutral; returns false when the EDID has no detailed timing.
 */
bool r5_display_edid_preferred_mode(const uint8_t *edid, size_t size,
	struct r5_display_mode *mode);

/*
 * Every detailed timing of an EDID: the base block first (so the
 * preferred mode, when there is one, comes first), then the CTA-861
 * extension blocks. Vendor neutral. Returns how many were written to
 * modes, at most max.
 */
uint32_t r5_display_edid_modes(const uint8_t *edid, size_t size,
	struct r5_display_mode *modes, uint32_t max);

/*
 * What a screen says in its EDID about HDR (CTA-861: the HDR static metadata
 * and the colorimetry data block). The light is in cd/m2; 0 means that the
 * screen does not say it. The numbers are the screen's own and can be wrong.
 */
struct r5_display_hdr {
	bool pq;				/* takes the PQ curve (SMPTE ST 2084) */
	bool hlg;				/* takes the HLG curve */
	bool bt2020;			/* takes RGB in the colours of BT.2020 */
	uint16_t brightest;		/* a small part of the screen */
	uint16_t brightestFull;	/* the whole screen, held */
	uint32_t darkest;		/* in 1/10000 cd/m2 */
};

/*
 * Vendor neutral. Returns whether the screen takes HDR as R5 sends it: PQ in
 * the colours of BT.2020. "hdr" is filled in either way.
 */
bool r5_display_edid_hdr(const uint8_t* edid, size_t size,
	struct r5_display_hdr* hdr);

/*
 * An ordinary image for a screen in HDR, such as the pointer: B, G, R, A with
 * premultiplied alpha, in and out, in place. The numbers come out in the PQ curve,
 * 8 bits, in the colours of BT.2020. White gets the cd/m2 that the table was made
 * for; making one takes over 2,000 calls of pow(), so keep it.
 */
#define R5_DISPLAY_HDR_STEPS 1024
struct r5_display_hdr_table {
	float white;
	float light[256];
	float curve[R5_DISPLAY_HDR_STEPS + 1];
};
void r5_display_hdr_table_make(struct r5_display_hdr_table* table, float white);
void r5_display_image_to_hdr(uint32_t* pixels, size_t count,
	const struct r5_display_hdr_table* table);

/*
 * Whether a screen is plugged in, from the hot-plug detect pin alone: no
 * EDID read and nothing changes on a running output, so it can be polled.
 * 1 or 0; -1 when the engine cannot tell. r5_display_detect() then reads
 * the screen.
 */
int r5_display_hpd(struct r5_display *display, uint32_t connector);

/*
 * Where the scanout of a running output is now: the line and pixel the
 * screen is reading, and where its vertical blank starts and ends. Lines
 * count from 0 up to vTotal - 1 and wrap. The blank is the lines from
 * vBlankStart up to vTotal - 1 and from 0 up to vBlankEnd - 1 (AMD:
 * OTG_V_BLANK_START_END), so a caller can wait for the next retrace.
 */
struct r5_display_scanout {
	uint32_t vPosition;
	uint32_t hPosition;
	uint32_t vBlankStart;
	uint32_t vBlankEnd;
	uint32_t vTotal;
	uint32_t hTotal;
	uint32_t pixelClockKHz;
};

/*
 * Reads where the scanout of this connector's output is. Only reads; it
 * may be called as often as every frame. 0, or -1 when the connector shows
 * nothing or the engine cannot tell.
 */
int r5_display_scanout_position(struct r5_display *display, uint32_t connector,
	struct r5_display_scanout *where);

/*
 * Whether the last r5_display_flip() of this connector is still waiting for
 * its vertical blank: 1 while the display still reads the old buffer, 0 once
 * it reads the new one, -1 when the connector shows nothing or the engine
 * cannot tell. Register reads only; a caller polls it, since R5 has no
 * display interrupt (AMD: hubp_is_flip_pending through dc_plane_get_status,
 * as Linux's dm_pflip_high_irq learns it from the flip interrupt).
 */
int r5_display_flip_pending(struct r5_display* display, uint32_t connector);

/*
 * The mouse pointer of one connector's output, drawn by the display
 * hardware over the picture (AMD: the cursor of the display pipe, as Linux's
 * amdgpu_dm_plane_handle_cursor_update() sets it). The image is a buffer the
 * display reads: linear 32-bit ARGB with premultiplied alpha, each row as
 * long as the image is wide (bytesPerRow == width * 4), width and height at
 * most r5_display_cursor_max(). x and y are where the image's top left is,
 * in the output's own pixels; they may be negative or past the edge.
 * visible false, or gpuAddress 0, turns the pointer off on this output.
 * Every call sets the image and the place. 0, or -1 when the connector shows
 * nothing or the engine refuses the image; then the caller draws the pointer
 * itself.
 */
struct r5_display_cursor_state {
	uint64_t gpuAddress;
	uint32_t width;
	uint32_t height;
	uint32_t bytesPerRow;
	int32_t x;
	int32_t y;
	bool visible;
};

int r5_display_cursor(struct r5_display* display, uint32_t connector,
	const struct r5_display_cursor_state* cursor);

/*
 * The widest and highest pointer image r5_display_cursor() takes (AMD:
 * Display Core's max_cursor_size, 256 on DCN 2.1); 0 when the engine has no
 * hardware pointer.
 */
uint32_t r5_display_cursor_max(struct r5_display* display);

/*
 * The display hardware around a sleep in which the computer keeps running
 * at rest (S0ix). false turns every output off, the panel too, and gets the
 * engine ready to lose its registers. true sets the hardware up again; no
 * output shows anything until the next r5_display_commit(). In between the
 * caller makes no other call than r5_display_scanout_position() and
 * r5_display_flip_pending(), which then answer -1. 0, or -1 when the engine
 * cannot, or the hardware does not answer.
 */
int r5_display_power(struct r5_display* display, bool on);

/* --- For engines ---------------------------------------------------------- */

struct r5_display_engine {
	const char *name;
	/* true when this engine drives the device */
	bool (*probe)(const struct r5_display_device *device);
	void *(*open)(const struct r5_display_host *host,
		const struct r5_display_device *device);
	int (*start)(void *engine);
	uint32_t (*connector_count)(void *engine);
	int (*detect)(void *engine, uint32_t connector,
		struct r5_display_connector_info *info);
	int (*commit)(void *engine, const struct r5_display_output *outputs,
		uint32_t count);
	int (*flip)(void *engine, uint32_t connector,
		const struct r5_display_buffer *buffer);
	void (*close)(void *engine);
	const char *(*engine_name)(void *engine);
	/* may be NULL; fields are only added at the end */
	int (*hpd)(void *engine, uint32_t connector);
	/* may be NULL */
	int (*scanout_position)(void *engine, uint32_t connector,
		struct r5_display_scanout *where);
	/* may be NULL (15 Dec 2026) */
	int (*flip_pending)(void* engine, uint32_t connector);
	/* may be NULL (16 Dec 2026); both or neither */
	int (*cursor)(void* engine, uint32_t connector,
		const struct r5_display_cursor_state* cursor);
	uint32_t (*cursor_max)(void* engine);
	/* may be NULL (26 Dec 2026) */
	int (*power)(void* engine, bool on);
};

#ifdef __cplusplus
}
#endif

#endif /* R5_DISPLAY_H */
