/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * The screens of a graphics card for app_server (r5_screens.cpp), shared by the
 * accelerants whose engine is behind R5Display.h. The accelerant opens the engine
 * and finds the first screens. Everything here stays inside the accelerant.
 */
#ifndef R5_SCREENS_H
#define R5_SCREENS_H

#include <Accelerant.h>
#include <OS.h>

#include <R5Display.h>
#include <r5_display_outputs.h>


#pragma GCC visibility push(hidden)


/*
 * The extended desktop (docs/DISPLAY-CORE.md, "Extended desktop"): every
 * connector except the main screen's is an output app_server can use as a
 * further screen (r5_display_outputs.h, R5_* accelerant hooks). The main
 * screen is the panel (or, without one, the first screen of the boot
 * commit) and keeps showing the boot frame buffer app_server draws into.
 *
 * At boot every connected screen shows the boot frame buffer (a mirror).
 * When app_server starts an output it gets a buffer of its own in VRAM and
 * one commit shows the main screen and every started output; Display Core
 * then only changes the plane of a screen whose timing stayed the same
 * (the box test, BOX_EXTENDED: no link training for the panel).
 *
 * Hot plug: R5 has no display interrupt, so a thread reads the hot-plug
 * pins (r5_display_hpd()) every 500 ms, as Linux falls back to polling,
 * and detects a connector again (EDID) only when its pin changed. A
 * screen that went away is taken out of the commit at once; app_server
 * sees the generation change and asks again.
 */
struct core_output {
	uint32				connector;
	uint32				type;
	bool				connected;
	bool				active;		// app_server's buffer on it
	bool				mirrored;	// the boot frame buffer on it
	uint32				hpdTries;
	uint32				edidSize;
	uint8				edid[512];
	uint32				modeCount;
	r5_display_mode		modes[R5_DISPLAY_OUTPUT_MAX_MODES];
	r5_display_mode		mode;
	uint8*				cpu;
	uint64				bufferBytes;
	r5_display_buffer	buffer;
	// The address of this output's own buffer (cpu); buffer.gpuAddress
	// differs from it while app_server shows a GPU buffer there (flip_hook)
	uint64				ownAddress;
	// A larger buffer for a mode that the engine refused: for the next one
	// that needs it, because memory is not given back
	uint8*				spareCpu;
	uint64				spareBytes;
	uint64				spareAddress;
	bool				flipLogged;
	r5_display_colors	colors;		// R5_SET_DISPLAY_HDR
	float				white;
	// Where app_server put this output on the desktop (the hardware
	// pointer, R5_DISPLAY_CURSOR_PLACES); placed false: no pointer on it
	bool				placed;
	int32				left;
	int32				top;
};


static const uint32 kMaxOutputs = 4;

extern struct r5_display* sDisplay;
extern bool sHardwareCursor;
extern core_output sOutputs[kMaxOutputs];
extern uint32 sOutputCount;
extern r5_display_connector_info sBootConnectors[8];
extern uint32 sBootConnectorCount;
extern bool sHaveMain;
extern r5_display_output sMain;
extern uint64 sMainOwnAddress;
extern uint64 sFbStart;
extern bool sOutputsReady;
extern thread_id sOutputPollThread;
extern sem_id sOutputPollSem;
extern int32 sDisplayStop;
extern sem_id sRetraceSem;
extern thread_id sRetraceThread;
extern uint32 sRetraceConnector;
extern bigtime_t sRetraceFallback;
extern bool sRetraceStats;


void output_note_connector(const r5_display_connector_info& connector);
void output_take_edid(core_output& output, const r5_display_connector_info& info);
void output_display_mode(const r5_display_mode& m, display_mode* mode);
status_t outputs_poll_thread(void*);
status_t retrace_thread(void*);
/* Wakes who waits for the retrace now. */
void retrace_wake_waiters();

/* Of a picture in this mode. */
uint32 r5_screens_row_bytes(const r5_display_mode& mode);
/* For an accelerant that can change the mode of the main screen. */
status_t r5_screens_set_main(const r5_display_output& main);
/* Whether the main screen is shown. */
bool r5_screens_run();
/* The hooks of r5_display_outputs.h, the retrace semaphore, the pointer, and
 * B_SET_DPMS_MODE with B_DPMS_MODE. NULL for another one. */
void* r5_screens_hook(uint32 feature);
/* Ends the threads for the cables and the retrace. */
void r5_screens_stop();


/* What the accelerant gives. */

void report(const char* format, ...);
/* Before (true) and after (false) a change that may hang the computer. */
void output_marker(bool running);
/* Memory that a screen can read, at sFbStart + *_offset for the engine. It is not
 * given back. */
status_t r5_screens_memory(uint64 bytes, uint64 alignment, uint64* _offset,
	uint8** _cpu);
/* What the screen on an output can do, the best first. The engine takes these.
 * Returns how many, at most max. */
uint32 r5_screens_modes(const core_output& output, r5_display_mode* modes,
	uint32 max);
/* The driver's name of the connector, as "DP-2", or "": then the outputs of a kind get
 * numbers in the order of the list. */
const char* r5_screens_name(const core_output& output);
/* Whether the driver can send HDR to the screen on a connector. */
bool r5_screens_can_hdr(uint32 connector);
/* Bits for a colour that the last commit sends there; 0: unknown. */
uint32 r5_screens_depth(uint32 connector);
/* A picture for a flip ends before this offset. */
uint64 r5_screens_memory_size();


#pragma GCC visibility pop

#endif
