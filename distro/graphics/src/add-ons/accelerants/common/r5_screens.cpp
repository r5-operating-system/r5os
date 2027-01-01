/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * The screens of a graphics card for app_server, for an accelerant whose engine is
 * behind R5Display.h: further screens, flips, the pointer, the retrace semaphore,
 * and the screens off and on. It came from radeon_hd's r5_display_core.cpp, and
 * some comments still name that driver as the example. r5_screens.h says what the
 * accelerant gives.
 */

#include "r5_screens.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include <edid.h>

#include "r5_mode_list.h"


struct r5_display* sDisplay;
bool sHardwareCursor;

core_output sOutputs[kMaxOutputs];
uint32 sOutputCount;
r5_display_connector_info sBootConnectors[8];
uint32 sBootConnectorCount;
bool sHaveMain;
r5_display_output sMain;
uint64 sMainOwnAddress;
static bool sMainFlipLogged;
static float sMainWhite;
uint64 sFbStart;
bool sOutputsReady;
static pthread_mutex_t sOutputLock = PTHREAD_MUTEX_INITIALIZER;
static int32 sOutputGeneration = 1;
thread_id sOutputPollThread = -1;
sem_id sOutputPollSem = -1;
int32 sDisplayStop = 0;
// The screens are off for a sleep (display_sleep_hook()); sOutputLock held
static bool sDisplayAsleep = false;
// The screens are off by B_SET_DPMS_MODE (dpms_set_hook()), and the engine runs
// on; sOutputLock held
static bool sDisplayDark = false;


//!	What a hook changes now comes on the screens later. sOutputLock is held.
static inline bool
screens_are_off()
{
	return sDisplayAsleep || sDisplayDark;
}


static void cursor_program_locked();
static void outputs_unlock();
static void cursor_convert_locked();
static bool hdr_drop_locked(bool all);
static int commit_without_hdr_locked();


void
output_note_connector(const r5_display_connector_info& connector)
{
	if (sBootConnectorCount < B_COUNT_OF(sBootConnectors))
		sBootConnectors[sBootConnectorCount++] = connector;
}


void
output_take_edid(core_output& output, const r5_display_connector_info& info)
{
	output.connected = info.connected && info.edidSize >= 128;
	output.edidSize = output.connected ? info.edidSize : 0;
	memcpy(output.edid, info.edid, output.edidSize);
	output.modeCount = 0;
	if (!output.connected)
		return;
	output.modeCount = r5_mode_list_tidy(output.modes,
		r5_screens_modes(output, output.modes, B_COUNT_OF(output.modes)));
}


void
output_display_mode(const r5_display_mode& m, display_mode* mode)
{
	memset(mode, 0, sizeof(*mode));
	mode->timing.pixel_clock = m.pixelClockKHz;
	mode->timing.h_display = m.hActive;
	mode->timing.h_sync_start = m.hActive + m.hFrontPorch;
	mode->timing.h_sync_end = m.hActive + m.hFrontPorch + m.hSync;
	mode->timing.h_total = m.hTotal;
	mode->timing.v_display = m.vActive;
	mode->timing.v_sync_start = m.vActive + m.vFrontPorch;
	mode->timing.v_sync_end = m.vActive + m.vFrontPorch + m.vSync;
	mode->timing.v_total = m.vTotal;
	mode->timing.flags
		= ((m.flags & R5_DISPLAY_MODE_HSYNC_POSITIVE) != 0
			? B_POSITIVE_HSYNC : 0)
		| ((m.flags & R5_DISPLAY_MODE_VSYNC_POSITIVE) != 0
			? B_POSITIVE_VSYNC : 0);
	mode->space = B_RGB32;
	mode->virtual_width = m.hActive;
	mode->virtual_height = m.vActive;
	mode->flags = B_8_BIT_DAC;
}


// Shows the main screen and every output that is started or mirrored, or the
// main screen alone. Called with sOutputLock held.
static int
outputs_commit(bool mainOnly = false)
{
	if (screens_are_off())
		return 0;
		// it comes on the screens when they are on again
	// The engine refuses all of a commit for one screen that cannot have HDR any
	// more, for example another monitor on the same connector.
	hdr_drop_locked(false);
	r5_display_output list[1 + kMaxOutputs];
	uint32 count = 0;
	if (sHaveMain)
		list[count++] = sMain;
	for (uint32 i = 0; i < sOutputCount && !mainOnly; i++) {
		const core_output& output = sOutputs[i];
		if (!output.connected || (!output.active && !output.mirrored))
			continue;
		r5_display_output& entry = list[count++];
		entry.connector = output.connector;
		entry.mode = output.mode;
		entry.buffer = output.buffer;
		entry.colors = output.colors;
	}
	output_marker(true);
	int status = r5_display_commit(sDisplay, list, count);
	output_marker(false);
	report("commit of %" B_PRIu32 " screens: %s", count,
		status == 0 ? "done" : "FAILED");
	// A commit makes new streams without a pointer; Linux sets the cursor
	// of every CRTC again after a modeset (amdgpu_dm_atomic_commit_tail()).
	cursor_program_locked();
	return status;
}


status_t
outputs_poll_thread(void*)
{
	while (atomic_get(&sDisplayStop) == 0) {
		if (sOutputPollSem >= 0) {
			acquire_sem_etc(sOutputPollSem, 1, B_RELATIVE_TIMEOUT, 500000);
		} else {
			snooze(500000);
		}
		if (atomic_get(&sDisplayStop) != 0)
			break;
		pthread_mutex_lock(&sOutputLock);
		for (uint32 i = 0; i < sOutputCount && !sDisplayAsleep; i++) {
			core_output& output = sOutputs[i];
			int hpd = r5_display_hpd(sDisplay, output.connector);
			if (hpd < 0 || (hpd == 1) == output.connected) {
				output.hpdTries = 0;
				continue;
			}
			// A pin that stays high without an EDID (a cable half in) is
			// read again every 500 ms for 5 s, then every 5 s.
			output.hpdTries++;
			if (output.hpdTries > 10 && output.hpdTries % 10 != 0)
				continue;
			r5_display_connector_info info;
			if (r5_display_detect(sDisplay, output.connector, &info) != 0)
				continue;
			bool wasShown = output.active || output.mirrored;
			output_take_edid(output, info);
			if (hpd == 1 && !output.connected)
				continue;
			report("connector %" B_PRIu32 ": %s", output.connector,
				output.connected ? "plugged in" : "unplugged");
			if (!output.connected) {
				output.active = false;
				output.mirrored = false;
				if (wasShown)
					outputs_commit();
			}
			output.hpdTries = 0;
			atomic_add(&sOutputGeneration, 1);
		}
		outputs_unlock();
	}
	return B_OK;
}


static uint32
output_count_hook()
{
	return sOutputCount;
}


static status_t
get_output_hook(uint32 index, r5_display_output_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	if (index >= sOutputCount) {
		outputs_unlock();
		return B_BAD_INDEX;
	}
	const core_output& output = sOutputs[index];
	memset(info, 0, sizeof(*info));
	info->index = index;
	const char* kind = "Unknown";
	switch (output.type) {
		case R5_DISPLAY_CONNECTOR_HDMI: kind = "HDMI-A"; break;
		case R5_DISPLAY_CONNECTOR_DP: kind = "DP"; break;
		case R5_DISPLAY_CONNECTOR_EDP: kind = "eDP"; break;
		case R5_DISPLAY_CONNECTOR_DVI: kind = "DVI-D"; break;
		case R5_DISPLAY_CONNECTOR_VGA: kind = "VGA"; break;
	}
	// Numbered per kind, as Linux names connectors (HDMI-A-1, DP-1, DP-2).
	uint32 number = 1;
	for (uint32 i = 0; i < index; i++) {
		if (sOutputs[i].type == output.type)
			number++;
	}
	const char* name = r5_screens_name(output);
	if (name[0] != '\0')
		strlcpy(info->connector, name, sizeof(info->connector));
	else {
		snprintf(info->connector, sizeof(info->connector), "%s-%" B_PRIu32, kind,
			number);
	}
	info->connected = output.connected;
	info->active = output.active;
	info->hasEdid = output.connected;
	if (info->hasEdid)
		edid_decode(&info->edid, (const edid1_raw*)output.edid);
	for (uint32 i = 0; i < output.modeCount; i++)
		output_display_mode(output.modes[i], &info->modes[i]);
	info->modeCount = output.modeCount;
	outputs_unlock();
	return B_OK;
}


// The fields app_server compares (R5OutputHWInterface::_IsListed()), so a
// mode it accepts is one this accelerant accepts.
static bool
same_timing(const display_mode& a, const display_mode& b)
{
	return a.timing.pixel_clock == b.timing.pixel_clock
		&& a.timing.h_display == b.timing.h_display
		&& a.timing.h_total == b.timing.h_total
		&& a.timing.v_display == b.timing.v_display
		&& a.timing.v_total == b.timing.v_total;
}


static status_t
set_output_mode_hook(uint32 index, const display_mode* mode,
	r5_display_output_buffer* buffer)
{
	if (mode == NULL || buffer == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	if (index >= sOutputCount || !sOutputs[index].connected) {
		outputs_unlock();
		return B_NOT_ALLOWED;
	}
	core_output& output = sOutputs[index];
	const r5_display_mode* wanted = NULL;
	for (uint32 i = 0; i < output.modeCount && wanted == NULL; i++) {
		display_mode listed;
		output_display_mode(output.modes[i], &listed);
		if (same_timing(listed, *mode))
			wanted = &output.modes[i];
	}
	if (wanted == NULL) {
		outputs_unlock();
		return B_BAD_VALUE;
	}

	// The scanout reads linear rows of a multiple of 64 pixels.
	uint32 width = wanted->hActive;
	uint32 height = wanted->vActive;
	uint32 bytesPerRow = r5_screens_row_bytes(*wanted);
	uint64 bytes = (uint64)bytesPerRow * height;
	// VRAM from the pool is not given back; the buffer of an output is
	// kept for a later mode of the same size or smaller.
	const bool needsLarger = output.cpu == NULL || output.bufferBytes < bytes;
	if (needsLarger && (output.spareCpu == NULL || output.spareBytes < bytes)) {
		uint64 offset = 0;
		uint8* cpu = NULL;
		status_t status = r5_screens_memory(bytes, 64 * 1024, &offset, &cpu);
		if (status != B_OK || cpu == NULL) {
			report("output %" B_PRIu32 ": no VRAM for %" B_PRIu64 " bytes",
				index, bytes);
			outputs_unlock();
			return B_NO_MEMORY;
		}
		output.spareCpu = cpu;
		output.spareBytes = bytes;
		output.spareAddress = sFbStart + offset;
	}

	// All of what is shown now, with the address of a flip and app_server's
	// buffer: when the engine refuses the mode, it stays.
	const core_output previous = output;
	if (needsLarger) {
		output.cpu = output.spareCpu;
		output.bufferBytes = output.spareBytes;
		output.ownAddress = output.spareAddress;
		output.spareCpu = NULL;
		output.spareBytes = 0;
	}
	// A new mode shows the output's own buffer again (flip_hook).
	output.buffer.gpuAddress = output.ownAddress;
	// A picture that is on the screen is cleared after the engine accepted.
	const bool isShown = (previous.active || previous.mirrored)
		&& previous.buffer.gpuAddress == output.ownAddress;
	if (!isShown)
		memset(output.cpu, 0, bytes);
	output.mode = *wanted;
	output.buffer.width = width;
	output.buffer.height = height;
	output.buffer.bytesPerRow = bytesPerRow;
	output.buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	output.active = true;
	output.mirrored = false;
	memset(&output.colors, 0, sizeof(output.colors));
	report("output %" B_PRIu32 ": %ux%u, %" B_PRIu32 " kHz, buffer 0x%"
		B_PRIx64, index, width, height, wanted->pixelClockKHz,
		output.buffer.gpuAddress);
	status_t status = B_OK;
	if (outputs_commit() != 0 && commit_without_hdr_locked() != 0) {
		// Back to what was shown before. app_server asks with
		// R5_GET_DISPLAY_OUTPUT whether the screen is still on.
		output = previous;
		if (outputs_commit() != 0 && commit_without_hdr_locked() != 0
			&& (output.active || output.mirrored)) {
			output.active = false;
			output.mirrored = false;
			outputs_commit();
		}
		status = B_ERROR;
	} else {
		if (isShown)
			memset(output.cpu, 0, bytes);
		buffer->bits = output.cpu;
		buffer->bytesPerRow = bytesPerRow;
		buffer->width = width;
		buffer->height = height;
		buffer->space = B_RGB32;
	}
	atomic_add(&sOutputGeneration, 1);
	outputs_unlock();
	return status;
}


static status_t
output_off_hook(uint32 index)
{
	pthread_mutex_lock(&sOutputLock);
	if (index >= sOutputCount) {
		outputs_unlock();
		return B_BAD_INDEX;
	}
	core_output& output = sOutputs[index];
	if (output.active || output.mirrored) {
		output.active = false;
		output.mirrored = false;
		report("output %" B_PRIu32 ": off", index);
		outputs_commit();
		atomic_add(&sOutputGeneration, 1);
	}
	outputs_unlock();
	return B_OK;
}


static uint32
outputs_generation_hook()
{
	return (uint32)atomic_get(&sOutputGeneration);
}


// #pragma mark - Page flip


/*
 * GPU performance round 1, A2 and A3 (docs/GPU-ARCHITECTURE.md, "Scanout
 * buffers and page flip"): app_server shows a GPU buffer of its own
 * (R5_GPU_SCANOUT_BO, R5_GPU_SCANOUT_NEW) on a screen, at the next
 * vertical blank.
 * As Linux's amdgpu_dm_commit_planes() for a flip that is not async: only
 * the plane address changes (dc_update_planes_and_stream with flip_addr,
 * flip_immediate false, a fast update), so DCN latches it at the next
 * blank (DCSURF_FLIP_CONTROL SURFACE_FLIP_TYPE 0). Linux waits out the
 * blank before its target vblank because a flip carries a target; here the
 * caller flips only after the GPU finished the buffer, so the first blank
 * that latches it is the right one. R5 has no flip interrupt: the caller
 * polls flip_pending_hook (hubp_is_flip_pending).
 *
 * The flipped address is kept in the commit list, so a commit for another
 * screen (hot plug) keeps showing it; a mode change of the screen puts its
 * own buffer back.
 */
static r5_display_buffer*
flip_screen(uint32 index, uint32* connector, uint64* ownAddress,
	bool** logged)
{
	if (index == R5_DISPLAY_MAIN_SCREEN) {
		if (!sHaveMain)
			return NULL;
		*connector = sMain.connector;
		*ownAddress = sMainOwnAddress;
		*logged = &sMainFlipLogged;
		return &(sMain.buffer);
	}
	if (index >= sOutputCount || !sOutputs[index].connected
		|| !sOutputs[index].active)
		return NULL;
	*connector = sOutputs[index].connector;
	*ownAddress = sOutputs[index].ownAddress;
	*logged = &sOutputs[index].flipLogged;
	return &(sOutputs[index].buffer);
}


static status_t
flip_hook(uint32 index, uint64 displayOffset, uint32 width, uint32 height,
	uint32 bytesPerRow)
{
	pthread_mutex_lock(&sOutputLock);
	uint32 connector = 0;
	uint64 ownAddress = 0;
	bool* logged = NULL;
	r5_display_buffer* shown = flip_screen(index, &connector, &ownAddress,
		&logged);
	if (shown == NULL) {
		outputs_unlock();
		return B_BAD_INDEX;
	}
	const bool hdr = shown->format == R5_DISPLAY_FORMAT_XBGR2101010;
	if (hdr && displayOffset == R5_DISPLAY_FLIP_OWN) {
		// an ordinary picture, far too bright here
		outputs_unlock();
		return B_NOT_ALLOWED;
	}
	uint64 address = ownAddress;
	if (displayOffset != R5_DISPLAY_FLIP_OWN
		&& index == R5_DISPLAY_MAIN_SCREEN && !hdr) {
		// A screen that mirrors the main screen reads the boot frame buffer
		// too; it would get every second frame. In HDR that one has them all.
		for (uint32 i = 0; i < sOutputCount; i++) {
			if (!sOutputs[i].mirrored)
				continue;
			if (!*logged) {
				*logged = true;
				report("flip: screen %" B_PRId32 " refused, output %" B_PRIu32
					" mirrors it", (int32)index, i);
			}
			outputs_unlock();
			return B_NOT_ALLOWED;
		}
	}
	if (displayOffset != R5_DISPLAY_FLIP_OWN) {
		// Only the address changes: the plane keeps its size and pitch.
		uint64 bytes = (uint64)bytesPerRow * height;
		if (width != shown->width || height != shown->height
			|| bytesPerRow != shown->bytesPerRow || (displayOffset & 255) != 0
			|| displayOffset > r5_screens_memory_size()
			|| bytes > r5_screens_memory_size() - displayOffset) {
			if (!*logged) {
				*logged = true;
				report("flip: screen %" B_PRId32 " refused %" B_PRIu32 "x%"
					B_PRIu32 " pitch %" B_PRIu32 " at +0x%" B_PRIx64
					", the screen is %" B_PRIu32 "x%" B_PRIu32 " pitch %"
					B_PRIu32, (int32)index, width, height, bytesPerRow,
					displayOffset, shown->width, shown->height,
					shown->bytesPerRow);
			}
			outputs_unlock();
			return B_BAD_VALUE;
		}
		address = sFbStart + displayOffset;
	}
	r5_display_buffer wanted = *shown;
	wanted.gpuAddress = address;
	if (screens_are_off()) {
		shown->gpuAddress = address;
		outputs_unlock();
		return B_OK;
	}
	int status = r5_display_flip(sDisplay, connector, &wanted);
	if (status == 0)
		shown->gpuAddress = address;
	if (status != 0 || !*logged) {
		*logged = true;
		report("flip: screen %" B_PRId32 " connector %" B_PRIu32 " to 0x%"
			B_PRIx64 "%s: %s", (int32)index, connector, address,
			address == ownAddress ? " (own)" : "",
			status == 0 ? "done" : "FAILED");
	}
	outputs_unlock();
	return status == 0 ? B_OK : B_ERROR;
}


static int32
flip_pending_hook(uint32 index)
{
	pthread_mutex_lock(&sOutputLock);
	uint32 connector = 0;
	uint64 ownAddress = 0;
	bool* logged = NULL;
	int32 pending = B_BAD_INDEX;
	if (screens_are_off()) {
		pending = 0;
			// no screen reads a buffer now
	} else if (flip_screen(index, &connector, &ownAddress, &logged) != NULL) {
		pending = r5_display_flip_pending(sDisplay, connector);
		if (pending < 0)
			pending = B_ERROR;
	}
	outputs_unlock();
	return pending;
}


// #pragma mark - Hardware pointer


/*
 * The mouse pointer drawn by the display hardware (#5609), on with
 * "hardware_cursor true" in the radeon_hd settings. Linux 7.2.11 is the
 * reference: amdgpu_dm_plane_handle_cursor_update() gives Display Core a
 * VRAM buffer of linear ARGB8888 with premultiplied alpha, its pitch equal
 * to its width and 64, 128 or 256 pixels (dm_check_cursor_fb()), at most
 * max_cursor_size (256 on DCN 2.1), and the image's top left in the
 * screen's own pixels. Linux gives every new image a new buffer and lets
 * the old one go only after the display has moved off it; here three
 * buffers of the largest size take turns, and a buffer is written again
 * only a full frame after the display stopped reading it.
 *
 * app_server's cursor pixels are already premultiplied (CursorManager and
 * _AdoptDragBitmap() premultiply, and its software cursor blends them that
 * way), so they go to the display as they are; B_RGB32 is opaque.
 *
 * Haiku hands over the pointer's point and its hot spot; the top left is
 * the point less the hot spot less the screen's place on the desktop. The
 * pointer is set on the main screen and on every output app_server placed
 * (R5_DISPLAY_CURSOR_PLACES); an output that mirrors the boot frame buffer
 * shows it where the main screen does.
 *
 * Every DC call holds sOutputLock, as Linux holds dc_lock. A move or a
 * show never waits for it: a commit (link training on a hot plug) can hold
 * it for long while app_server holds its screen lock. The move is kept and
 * set by whoever lets go of the lock next (outputs_unlock()).
 */
static const uint32 kCursorMaxSide = 256;
static const int32 kCursorBuffers = 3;
static uint8* sCursorCpu[kCursorBuffers];
static uint64 sCursorGpu[kCursorBuffers];
static bigtime_t sCursorLeft[kCursorBuffers];	// when the display left it
static int32 sCursorShown = -1;		// the buffer of the image, -1: none
static uint32 sCursorSide;			// that image's width, height and pitch
// The same image for each screen in HDR, the main screen last. Memory is not given
// back, so it is asked for when the first screen is in HDR.
struct hdr_cursor {
	uint8*		cpu[kCursorBuffers];
	uint64		gpu[kCursorBuffers];
	r5_display_hdr_table table;		// for the white of this screen
};
static hdr_cursor sHDRCursors[kMaxOutputs + 1];
static int32 sCursorHotX;
static int32 sCursorHotY;
static int32 sCursorX;				// the pointer's point on the desktop
static int32 sCursorY;
static int32 sCursorVisible;
static int32 sCursorPending;		// a move or show waits for the lock
static int32 sMainLeft;
static int32 sMainTop;
static uint32 sCursorRefused;		// one report per refusal, not per move


/*!	Sets the pointer on one screen; sOutputLock is held. False when the
	screen refused the image. "hdr": that screen's own images, or NULL.
*/
static bool
cursor_program_on(uint32 connector, int32 left, int32 top, bool visible,
	const hdr_cursor* hdr = NULL)
{
	r5_display_cursor_state cursor;
	memset(&cursor, 0, sizeof(cursor));
	if (sCursorShown >= 0) {
		cursor.gpuAddress = hdr != NULL ? hdr->gpu[sCursorShown]
			: sCursorGpu[sCursorShown];
		cursor.width = sCursorSide;
		cursor.height = sCursorSide;
		cursor.bytesPerRow = sCursorSide * 4;
	}
	cursor.x = atomic_get(&sCursorX) - sCursorHotX - left;
	cursor.y = atomic_get(&sCursorY) - sCursorHotY - top;
	cursor.visible = visible && atomic_get(&sCursorVisible) != 0
		&& sCursorShown >= 0;
	return r5_display_cursor(sDisplay, connector, &cursor) == 0;
}


//!	Sets the pointer on every screen that shows something; sOutputLock held.
static void
cursor_program_locked()
{
	atomic_set(&sCursorPending, 0);
	if (!sHardwareCursor || sDisplay == NULL || !sHaveMain
		|| sCursorShown < 0 || screens_are_off())
		return;
	bool ok = cursor_program_on(sMain.connector, sMainLeft, sMainTop, true,
		sMain.colors.hdr ? &sHDRCursors[kMaxOutputs] : NULL);
	for (uint32 i = 0; i < sOutputCount; i++) {
		const core_output& output = sOutputs[i];
		if (!output.connected || (!output.active && !output.mirrored))
			continue;
		if (output.mirrored) {
			ok &= cursor_program_on(output.connector, sMainLeft, sMainTop,
				true);
		} else {
			ok &= cursor_program_on(output.connector, output.left, output.top,
				output.placed, output.colors.hdr ? &sHDRCursors[i] : NULL);
		}
	}
	if (!ok && sCursorRefused++ == 0)
		report("cursor: a screen refused the hardware pointer");
}


/*!	Lets go of sOutputLock, after setting a move or a show that came while
	it was held. A move that comes between the check and the unlock is set
	here too, unless another thread holds the lock by then; that one sets it.
*/
static void
outputs_unlock()
{
	while (true) {
		if (atomic_get(&sCursorPending) != 0)
			cursor_program_locked();
		pthread_mutex_unlock(&sOutputLock);
		if (atomic_get(&sCursorPending) == 0
			|| pthread_mutex_trylock(&sOutputLock) != 0)
			return;
	}
}


//!	The longest frame of the screens that show something; sOutputLock held.
static bigtime_t
cursor_frame_locked()
{
	bigtime_t longest = 16667;
	const r5_display_mode* modes[1 + kMaxOutputs];
	uint32 count = 0;
	if (sHaveMain)
		modes[count++] = &sMain.mode;
	for (uint32 i = 0; i < sOutputCount; i++) {
		if (sOutputs[i].connected
			&& (sOutputs[i].active || sOutputs[i].mirrored))
			modes[count++] = &sOutputs[i].mode;
	}
	for (uint32 i = 0; i < count; i++) {
		const r5_display_mode& mode = *modes[i];
		if (mode.pixelClockKHz == 0)
			continue;
		bigtime_t frame = (bigtime_t)mode.hTotal * mode.vTotal * 1000
			/ mode.pixelClockKHz;
		if (frame > longest)
			longest = frame;
	}
	return longest;
}


static status_t
cursor_buffers_locked()
{
	if (sCursorCpu[0] != NULL)
		return B_OK;
	// A page, as amdgpu's buffers; the display reads them through the frame
	// buffer window (sFbStart), like the outputs' buffers.
	uint64 bytes = kCursorMaxSide * kCursorMaxSide * 4;
	for (int32 i = 0; i < kCursorBuffers; i++) {
		uint64 offset = 0;
		uint8* cpu = NULL;
		if (r5_screens_memory(bytes, 4096, &offset, &cpu) != B_OK
			|| cpu == NULL) {
			report("cursor: no VRAM for the pointer (%" B_PRIu64 " bytes)",
				bytes);
			for (int32 j = 0; j < kCursorBuffers; j++)
				sCursorCpu[j] = NULL;
			return B_NO_MEMORY;
		}
		sCursorCpu[i] = cpu;
		sCursorGpu[i] = sFbStart + offset;
		sCursorLeft[i] = 0;
	}
	report("cursor: hardware pointer, buffers at 0x%" B_PRIx64 ", 0x%"
		B_PRIx64 " and 0x%" B_PRIx64 ", at most %" B_PRIu32 " pixels",
		sCursorGpu[0], sCursorGpu[1], sCursorGpu[2],
		r5_display_cursor_max(sDisplay));
	return B_OK;
}


//!	Memory for the pointer of a screen in HDR; sOutputLock held.
static status_t
cursor_hdr_buffers_locked(hdr_cursor& cursor)
{
	for (int32 i = 0; i < kCursorBuffers; i++) {
		if (cursor.cpu[i] != NULL)
			continue;
		uint64 offset = 0;
		uint8* cpu = NULL;
		if (r5_screens_memory(kCursorMaxSide * kCursorMaxSide * 4, 4096, &offset,
				&cpu) != B_OK || cpu == NULL)
			return B_NO_MEMORY;
		cursor.cpu[i] = cpu;
		cursor.gpu[i] = sFbStart + offset;
	}
	return B_OK;
}


/*!	The image of the buffer sCursorShown for one screen in HDR, over "from", with
	white at this light. It is made in ordinary memory: reading the memory of a
	card is slow.
*/
static void
cursor_convert_for(hdr_cursor& cursor, const uint32* from, float white)
{
	if (cursor.table.white != white)
		r5_display_hdr_table_make(&cursor.table, white);
	uint32 row[kCursorMaxSide];
	uint32* to = (uint32*)cursor.cpu[sCursorShown];
	for (uint32 y = 0; y < sCursorSide; y++) {
		memcpy(row, from + (size_t)y * sCursorSide, sCursorSide * 4);
		r5_display_image_to_hdr(row, sCursorSide, &cursor.table);
		memcpy(to + (size_t)y * sCursorSide, row, sCursorSide * 4);
	}
}


//!	The image that is shown, for every screen in HDR; sOutputLock held.
static void
cursor_convert_locked()
{
	if (sCursorShown < 0)
		return;
	const uint32* from = (const uint32*)sCursorCpu[sCursorShown];
	if (sMain.colors.hdr)
		cursor_convert_for(sHDRCursors[kMaxOutputs], from, sMainWhite);
	for (uint32 i = 0; i < sOutputCount; i++) {
		if (sOutputs[i].colors.hdr)
			cursor_convert_for(sHDRCursors[i], from, sOutputs[i].white);
	}
}


/*!	Shows an image of width x height 32-bit premultiplied pixels. alpha
	false: every pixel is opaque (B_RGB32).
*/
static status_t
cursor_set_image(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	const uint8* bits, uint32 bytesPerRow, bool alpha)
{
	uint32 max = r5_display_cursor_max(sDisplay);
	if (max > kCursorMaxSide)
		max = kCursorMaxSide;
	if (width == 0 || height == 0 || width > max || height > max
		|| bits == NULL)
		return B_BAD_VALUE;
	uint32 side = 64;
	while (side < width || side < height)
		side *= 2;

	pthread_mutex_lock(&sOutputLock);
	status_t status = cursor_buffers_locked();
	if (status != B_OK) {
		outputs_unlock();
		return status;
	}
	// The buffer the display left longest ago; it is written only a whole
	// frame after that, so the display reads no half-written image.
	int32 next = -1;
	for (int32 i = 0; i < kCursorBuffers; i++) {
		if (i != sCursorShown && (next < 0 || sCursorLeft[i] < sCursorLeft[next]))
			next = i;
	}
	bigtime_t ready = sCursorLeft[next] + cursor_frame_locked() + 1000;
	bigtime_t now = system_time();
	if (sCursorLeft[next] != 0 && now < ready)
		snooze(ready - now);

	uint32* target = (uint32*)sCursorCpu[next];
	memset(target, 0, (size_t)side * side * 4);
	for (uint32 y = 0; y < height; y++) {
		const uint32* source = (const uint32*)(bits + (size_t)y * bytesPerRow);
		uint32* row = target + (size_t)y * side;
		// B_RGBA32 is B, G, R, A in memory, as ARGB8888
		for (uint32 x = 0; x < width; x++)
			row[x] = alpha ? source[x] : (source[x] | 0xff000000);
	}
	int32 previous = sCursorShown;
	sCursorShown = next;
	sCursorSide = side;
	sCursorHotX = hotX;
	sCursorHotY = hotY;
	cursor_convert_locked();
	sCursorRefused = 0;
	cursor_program_locked();
	if (previous >= 0)
		sCursorLeft[previous] = system_time();
	if (sCursorRefused != 0) {
		// The pointer goes off on every screen; app_server draws it then.
		int32 visible = atomic_get(&sCursorVisible);
		atomic_set(&sCursorVisible, 0);
		cursor_program_locked();
		atomic_set(&sCursorVisible, visible);
		sCursorLeft[next] = system_time();
		sCursorShown = -1;
		status = B_ERROR;
	}
	outputs_unlock();
	return status;
}


static status_t
set_cursor_bitmap_hook(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	color_space space, uint16 bytesPerRow, const uint8* bits)
{
	if (space != B_RGBA32 && space != B_RGB32)
		return B_BAD_VALUE;
	if (bytesPerRow < (uint32)width * 4)
		return B_BAD_VALUE;
	return cursor_set_image(width, height, hotX, hotY, bits, bytesPerRow,
		space == B_RGBA32);
}


/*!	A BeOS cursor as two masks of one bit per pixel (AccelerantHWInterface
	makes them from the BeOS data: XOR is the colour bit, AND the inverse of
	the mask bit). AND 0 XOR 0 is white, 0 1 black; with AND 1 the BeOS mask
	bit is 0, which the Be Book calls transparent, whatever the colour bit.
*/
static status_t
set_cursor_shape_hook(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	const uint8* andMask, const uint8* xorMask)
{
	if (width == 0 || height == 0 || width > 64 || height > 64
		|| andMask == NULL || xorMask == NULL)
		return B_BAD_VALUE;
	uint32 maskBytesPerRow = (width + 7) / 8;
	uint32 image[64 * 64];
	for (uint32 y = 0; y < height; y++) {
		for (uint32 x = 0; x < width; x++) {
			uint32 byte = y * maskBytesPerRow + x / 8;
			uint8 bit = 0x80 >> (x % 8);
			bool andBit = (andMask[byte] & bit) != 0;
			bool xorBit = (xorMask[byte] & bit) != 0;
			uint32 pixel = 0;
			if (!andBit)
				pixel = xorBit ? 0xff000000 : 0xffffffff;
			image[y * width + x] = pixel;
		}
	}
	return cursor_set_image(width, height, hotX, hotY, (const uint8*)image,
		(uint32)width * 4, true);
}


static void
move_cursor_hook(uint16 x, uint16 y)
{
	atomic_set(&sCursorX, x);
	atomic_set(&sCursorY, y);
	atomic_set(&sCursorPending, 1);
	if (pthread_mutex_trylock(&sOutputLock) == 0)
		outputs_unlock();
}


static void
show_cursor_hook(bool visible)
{
	atomic_set(&sCursorVisible, visible ? 1 : 0);
	atomic_set(&sCursorPending, 1);
	if (pthread_mutex_trylock(&sOutputLock) == 0)
		outputs_unlock();
}


static status_t
cursor_places_hook(int32 mainLeft, int32 mainTop,
	const r5_display_cursor_place* places, uint32 count)
{
	if (count > 0 && places == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	sMainLeft = mainLeft;
	sMainTop = mainTop;
	for (uint32 i = 0; i < sOutputCount; i++)
		sOutputs[i].placed = false;
	status_t status = B_OK;
	for (uint32 i = 0; i < count; i++) {
		if (places[i].index >= sOutputCount) {
			status = B_BAD_INDEX;
			continue;
		}
		core_output& output = sOutputs[places[i].index];
		output.placed = true;
		output.left = places[i].left;
		output.top = places[i].top;
	}
	report("cursor: main screen at %" B_PRId32 ",%" B_PRId32 ", %" B_PRIu32
		" further screens placed", mainLeft, mainTop, count);
	cursor_program_locked();
	outputs_unlock();
	return status;
}


// #pragma mark - Retrace


/*
 * The retrace semaphore (B_ACCELERANT_RETRACE_SEMAPHORE): BScreen's
 * WaitForRetrace(), the compositor's paced frame and Vulkan's FIFO present
 * wait on it. radeon_hd has no display interrupt, so a thread reads where
 * the main screen is being scanned out (r5_display_scanout_position(),
 * Display Core's dc_stream_get_scanoutpos()), sleeps until its vertical
 * blank starts, and wakes the threads that wait at that moment, as
 * intel_extreme's release_vblank_sem() does from its interrupt. Without a
 * position it wakes them once per refresh by the clock. "display_retrace
 * false" in the radeon_hd settings turns it off; WaitForRetrace() then
 * reports B_UNSUPPORTED as before and the waiters pace by the clock.
 * r5_screen.accelerant has a thread of its own for it, with a driver that does
 * have the interrupt.
 */
sem_id sRetraceSem = -1;
thread_id sRetraceThread = -1;
uint32 sRetraceConnector;
bigtime_t sRetraceFallback = 16667;
// GPU performance round 1, I4: with gpu_debug, how late the wake comes after
// the blank starts and how often the thread runs per frame, every 10 s. It
// decides whether the display interrupt is worth its own design.
bool sRetraceStats = false;


void
retrace_wake_waiters()
{
	int32 count = 0;
	if (get_sem_count(sRetraceSem, &count) == B_OK && count < 0)
		release_sem_etc(sRetraceSem, -count, 0);
}


status_t
retrace_thread(void*)
{
	bigtime_t lastWake = 0;
	bool reported = false;
	bigtime_t statSince = system_time();
	uint32 statFrames = 0;
	uint32 statLoops = 0;
	uint32 statMissed = 0;
	bigtime_t statLate = 0;
	bigtime_t statLateMax = 0;
	while (atomic_get(&sDisplayStop) == 0) {
		r5_display_scanout where;
		pthread_mutex_lock(&sOutputLock);
		int status = r5_display_scanout_position(sDisplay, sRetraceConnector,
			&where);
		outputs_unlock();
		bigtime_t now = system_time();
		if (status != 0 || where.vTotal == 0 || where.hTotal == 0
			|| where.pixelClockKHz == 0 || where.vBlankStart >= where.vTotal) {
			if (!reported) {
				reported = true;
				report("retrace: no scanout position, paced by the clock");
			}
			snooze(sRetraceFallback);
			lastWake = system_time();
			retrace_wake_waiters();
			continue;
		}
		if (!reported) {
			reported = true;
			report("retrace: line %" B_PRIu32 " of %" B_PRIu32 ", blank %"
				B_PRIu32 "-%" B_PRIu32 ", %" B_PRIu32 " kHz", where.vPosition,
				where.vTotal, where.vBlankStart, where.vBlankEnd,
				where.pixelClockKHz);
		}
		double lineUs = (double)where.hTotal * 1000.0
			/ (double)where.pixelClockKHz;
		bigtime_t frameUs = (bigtime_t)(lineUs * where.vTotal);
		uint32 line = where.vPosition % where.vTotal;
		bool inBlank = where.vBlankStart > where.vBlankEnd
			? line >= where.vBlankStart || line < where.vBlankEnd
			: line >= where.vBlankStart && line < where.vBlankEnd;
		// Once per blank. A wake that came too late for the blank still
		// counts once a frame has passed, so no refresh is left out.
		statLoops++;
		if ((inBlank && now - lastWake > frameUs / 2)
			|| now - lastWake > frameUs + frameUs / 4) {
			lastWake = now;
			retrace_wake_waiters();
			if (sRetraceStats) {
				// lines already scanned in the blank, as time
				uint32 into = inBlank
					? (line + where.vTotal - where.vBlankStart) % where.vTotal
					: 0;
				bigtime_t late = inBlank ? (bigtime_t)(into * lineUs) : frameUs;
				statFrames++;
				statLate += late;
				if (late > statLateMax)
					statLateMax = late;
				if (!inBlank)
					statMissed++;
			}
		}
		if (sRetraceStats && now - statSince >= 10000000) {
			if (statFrames > 0) {
				report("retrace: 10 s frames %" B_PRIu32 " loops/frame %"
					B_PRIu32 ".%" B_PRIu32 " late us avg %" B_PRId64 " max %"
					B_PRId64 " by clock %" B_PRIu32, statFrames,
					statLoops / statFrames, (statLoops * 10 / statFrames) % 10,
					statLate / statFrames, statLateMax, statMissed);
			}
			statSince = now;
			statFrames = statLoops = statMissed = 0;
			statLate = statLateMax = 0;
		}
		uint32 lines = (where.vBlankStart + where.vTotal - line)
			% where.vTotal;
		if (lines == 0)
			lines = where.vTotal;
		bigtime_t sleep = (bigtime_t)(lines * lineUs);
		// Wake a little early and read the line again; snooze() can be
		// late by a scheduler tick.
		if (sleep > 1500)
			sleep -= 1000;
		snooze(sleep > 50 ? sleep : 50);
	}
	return B_OK;
}


static sem_id
retrace_semaphore_hook()
{
	return sRetraceSem;
}


// #pragma mark - Screens off and on


static void
output_ordinary(r5_display_buffer& buffer, r5_display_colors& colors,
	uint64 address)
{
	buffer.gpuAddress = address;
	buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	memset(&colors, 0, sizeof(colors));
}


static int
display_power(bool on)
{
	bigtime_t start = system_time();
	output_marker(true);
	int status = r5_display_power(sDisplay, on);
	output_marker(false);
	report("sleep: screens %s: %s, %" B_PRId64 " ms", on ? "on" : "off",
		status == 0 ? "done" : "FAILED", (system_time() - start) / 1000);
	return status;
}


/*!	Another screen may be why a commit fails, for example a monitor that was
	changed while the screens were off: the main screen alone. The others are then off;
	app_server sees that and starts each of them once more
	(R5OutputHWInterface::_Poll()). sOutputLock is held.
*/
static int
commit_main_alone()
{
	uint32 others = 0;
	for (uint32 i = 0; i < sOutputCount; i++) {
		if (sOutputs[i].connected && (sOutputs[i].active || sOutputs[i].mirrored))
			others++;
	}
	if (!sHaveMain || others == 0)
		return -1;
	report("screens on: the main screen alone, without %" B_PRIu32 " other(s)",
		others);
	int status = outputs_commit(true);
	if (status != 0)
		return status;
	for (uint32 i = 0; i < sOutputCount; i++) {
		sOutputs[i].active = false;
		sOutputs[i].mirrored = false;
	}
	atomic_add(&sOutputGeneration, 1);
	return 0;
}


/*!	Every screen in HDR to its own ordinary buffer, because they do not come on, or
	without "all" only those that cannot have HDR any more. The next flip of app_server
	is then refused, and it starts again from there; the generation has it flip soon
	(R5OutputHWInterface::_Poll()). Whether there was one; sOutputLock is held.
*/
static bool
hdr_drop_locked(bool all)
{
	bool any = sMain.colors.hdr && (all || !r5_screens_can_hdr(sMain.connector));
	if (any)
		output_ordinary(sMain.buffer, sMain.colors, sMainOwnAddress);
	for (uint32 i = 0; i < sOutputCount; i++) {
		core_output& output = sOutputs[i];
		if (!output.colors.hdr || (!all && r5_screens_can_hdr(output.connector)))
			continue;
		output_ordinary(output.buffer, output.colors, output.ownAddress);
		any = true;
	}
	if (any) {
		report("screens on: without HDR");
		atomic_add(&sOutputGeneration, 1);
	}
	return any;
}


/*!	After a commit that failed: once more without HDR on any screen. When that is not
	why, HDR stays as it was. sOutputLock is held.
*/
static int
commit_without_hdr_locked()
{
	const r5_display_buffer mainBuffer = sMain.buffer;
	const r5_display_colors mainColors = sMain.colors;
	r5_display_buffer buffers[kMaxOutputs];
	r5_display_colors colors[kMaxOutputs];
	for (uint32 i = 0; i < sOutputCount; i++) {
		buffers[i] = sOutputs[i].buffer;
		colors[i] = sOutputs[i].colors;
	}
	if (!hdr_drop_locked(true))
		return -1;
	const int status = outputs_commit();
	if (status == 0)
		return 0;
	sMain.buffer = mainBuffer;
	sMain.colors = mainColors;
	for (uint32 i = 0; i < sOutputCount; i++) {
		sOutputs[i].buffer = buffers[i];
		sOutputs[i].colors = colors[i];
	}
	return status;
}


/*!	The screens on again as they were, after a sleep with the engine first
	("engine"). It is tried twice, and then with the main screen alone: without a
	picture the computer is of no use to anybody. sOutputLock is held.
*/
static int
screens_back(bool engine)
{
	int status = -1;
	bool ready = !engine;
	for (int32 i = 0; i < 2 && status != 0; i++) {
		if (engine)
			ready = display_power(true) == 0;
		if (ready)
			status = outputs_commit();
		if (ready && status != 0 && hdr_drop_locked(true))
			status = outputs_commit();
	}
	if (status != 0 && ready)
		status = commit_main_alone();
	return status;
}


/*!	All screens off for a sleep, or on again (r5_display_outputs.h), also when
	they were off by dpms_set_hook() before: the power service sees by the
	picture whether the computer can be used. When they do not come on, they
	count as asleep: the other hooks leave an engine alone that does not run, and
	the next call for the screens tries it again.
*/
static status_t
display_sleep_hook(bool sleep)
{
	pthread_mutex_lock(&sOutputLock);
	status_t result = B_OK;
	bool back = !sleep && sDisplayAsleep;
	if (sleep && !sDisplayAsleep) {
		if (display_power(false) == 0)
			sDisplayAsleep = true;
		else {
			result = B_ERROR;
			back = true;
		}
	}
	if (back) {
		sDisplayAsleep = false;
		sDisplayDark = false;
			// or outputs_commit() does nothing
		if (screens_back(true) != 0) {
			sDisplayAsleep = true;
			result = B_DEV_NOT_READY;
		}
	}
	outputs_unlock();
	return result;
}


/*!	B_SET_DPMS_MODE: the screens go off without a sleep, by the timer or the lid.
	As Linux 7.2.11 does it (amdgpu_dm: a commit of 0 streams, and on again a
	commit of the same streams; docs/DISPLAY-CORE.md, "Only the screens off"):
	that turns off the backlight and the power of the panel too, and the engine
	runs on. A panel or monitor has one kind of off here, so B_DPMS_STAND_BY and
	B_DPMS_SUSPEND are that one.
*/
static status_t
dpms_set_hook(uint32 mode)
{
	bool dark = mode != B_DPMS_ON;
	status_t result = B_OK;
	pthread_mutex_lock(&sOutputLock);
	if (!sDisplayAsleep && dark != sDisplayDark) {
		// During a sleep: they are off, and come on with the wake.
		bigtime_t start = system_time();
		int status;
		if (dark) {
			output_marker(true);
			status = r5_display_commit(sDisplay, NULL, 0);
			output_marker(false);
			sDisplayDark = status == 0;
			if (status != 0)
				screens_back(false);
		} else {
			sDisplayDark = false;
				// or outputs_commit() does nothing
			status = screens_back(false);
			sDisplayDark = status != 0;
		}
		if (status != 0)
			result = B_ERROR;
		report("screens %s: %s, %" B_PRId64 " ms", dark ? "off" : "on",
			status == 0 ? "done" : "FAILED", (system_time() - start) / 1000);
	}
	outputs_unlock();
	return result;
}


static uint32
dpms_mode_hook()
{
	pthread_mutex_lock(&sOutputLock);
	uint32 mode = screens_are_off() ? B_DPMS_OFF : B_DPMS_ON;
	outputs_unlock();
	return mode;
}


static int32
main_built_in_hook()
{
	for (uint32 i = 0; i < sBootConnectorCount; i++) {
		if (sBootConnectors[i].index == sMain.connector)
			return sBootConnectors[i].type == R5_DISPLAY_CONNECTOR_EDP ? 1 : 0;
	}
	return 0;
}


static status_t
get_hdr_hook(uint32 index, r5_display_hdr_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	const uint8* edid = NULL;
	uint32 size = 0;
	if (index < sOutputCount && sOutputs[index].connected) {
		edid = sOutputs[index].edid;
		size = sOutputs[index].edidSize;
	}
	for (uint32 i = 0; index == R5_DISPLAY_MAIN_OUTPUT && i < sBootConnectorCount;
			i++) {
		if (sBootConnectors[i].index == sMain.connector) {
			edid = sBootConnectors[i].edid;
			size = sBootConnectors[i].edidSize;
		}
	}
	r5_display_hdr hdr;
	info->supported = r5_display_edid_hdr(edid, size, &hdr);
	info->brightest = hdr.brightest;
	info->brightestFull = hdr.brightestFull;
	info->darkest = hdr.darkest / 10000.0f;
	info->canShow = info->supported && r5_screens_can_hdr(
		index == R5_DISPLAY_MAIN_OUTPUT ? sMain.connector
			: sOutputs[index].connector);
	outputs_unlock();
	return edid != NULL ? B_OK : B_ENTRY_NOT_FOUND;
}


/*!	sOutputLock is held. While the screens are off it only counts for later, and the
	depth is unknown.
*/
static status_t
set_hdr_locked(uint32 index, r5_display_hdr_picture& picture)
{
	const bool isMain = index == R5_DISPLAY_MAIN_OUTPUT;
	uint32 connector = 0;
	uint64 ownAddress = 0;
	bool* logged = NULL;
	r5_display_buffer* shown = flip_screen(index, &connector, &ownAddress,
		&logged);
	if (shown == NULL)
		return B_BAD_INDEX;
	if (picture.hdr && !r5_screens_can_hdr(connector))
		return B_NOT_SUPPORTED;
	const bool own = picture.displayOffset == R5_DISPLAY_FLIP_OWN;
	const uint64 bytes = (uint64)picture.bytesPerRow * picture.height;
	const uint64 memory = r5_screens_memory_size();
	if (own ? picture.hdr : picture.width != shown->width
			|| picture.height != shown->height
			|| picture.bytesPerRow != shown->bytesPerRow
			|| (picture.displayOffset & 255) != 0 || bytes > memory
			|| picture.displayOffset > memory - bytes)
		return B_BAD_VALUE;
	hdr_cursor& cursor = sHDRCursors[isMain ? kMaxOutputs : index];
	if (picture.hdr && sHardwareCursor
		&& cursor_hdr_buffers_locked(cursor) != B_OK)
		return B_NO_MEMORY;

	r5_display_colors& colors = isMain ? sMain.colors : sOutputs[index].colors;
	float& white = isMain ? sMainWhite : sOutputs[index].white;
	const r5_display_buffer previous = *shown;
	const r5_display_colors previousColors = colors;
	const float previousWhite = white;
	output_ordinary(*shown, colors, own ? ownAddress
		: sFbStart + picture.displayOffset);
	if (picture.hdr) {
		shown->format = R5_DISPLAY_FORMAT_XBGR2101010;
		colors.hdr = true;
		colors.brightest = (uint16)picture.brightest;
		colors.brightestFull = (uint16)picture.brightestFull;
		colors.darkest = (uint32)(picture.darkest * 10000.0f + 0.5f);
		white = picture.white;
		cursor_convert_locked();
	}
	status_t status = B_OK;
	const bool refused = outputs_commit() != 0;
	if (refused && !picture.hdr) {
		// Never back to HDR: nobody converts pictures for it any more. This one stays
		// ordinary here, also when nothing helps, so that the next commit of anything
		// puts it right.
		hdr_drop_locked(true);
		if (outputs_commit() != 0 && commit_main_alone() != 0)
			status = B_ERROR;
	} else if (refused) {
		*shown = previous;
		colors = previousColors;
		white = previousWhite;
		cursor_convert_locked();
		status = B_ERROR;
		if (outputs_commit() != 0) {
			// at least the main screen, and app_server sees that the others are off
			hdr_drop_locked(true);
			if (outputs_commit() != 0)
				commit_main_alone();
		}
	}
	picture.depth = status == B_OK && !screens_are_off()
		? r5_screens_depth(connector) : 0;
	report("screen %" B_PRId32 ": HDR %s: %s, %" B_PRIu32 " bits", (int32)index,
		picture.hdr ? "on" : "off", status == B_OK ? "done" : "FAILED",
		picture.depth);
	return status;
}


static status_t
set_hdr_hook(uint32 index, r5_display_hdr_picture* picture)
{
	if (picture == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	status_t status = set_hdr_locked(index, *picture);
	outputs_unlock();
	return status;
}


static status_t
set_hdr_white_hook(uint32 index, float white)
{
	status_t status = B_BAD_INDEX;
	pthread_mutex_lock(&sOutputLock);
	if (index == R5_DISPLAY_MAIN_OUTPUT && sMain.colors.hdr) {
		sMainWhite = white;
		status = B_OK;
	} else if (index < sOutputCount && sOutputs[index].colors.hdr) {
		sOutputs[index].white = white;
		status = B_OK;
	}
	// The display may read the image while it changes: for one frame a part of the
	// pointer has the light of before.
	if (status == B_OK)
		cursor_convert_locked();
	outputs_unlock();
	return status;
}


uint32
r5_screens_row_bytes(const r5_display_mode& mode)
{
	return (((uint32)mode.hActive + 63) & ~63u) * 4;
}


/*!	Shows this on the main screen, also when the screens were off. When it cannot,
	what was shown stays.
*/
status_t
r5_screens_set_main(const r5_display_output& main)
{
	pthread_mutex_lock(&sOutputLock);
	const r5_display_output previous = sMain;
	const bool hadMain = sHaveMain;
	sMain = main;
	sHaveMain = true;
	sDisplayDark = false;
	status_t status = B_OK;
	if (outputs_commit() != 0 && commit_without_hdr_locked() != 0) {
		sMain = previous;
		sHaveMain = hadMain;
		if (hadMain && outputs_commit() != 0)
			commit_without_hdr_locked();
		status = B_ERROR;
	}
	outputs_unlock();
	return status;
}


bool
r5_screens_run()
{
	return sHaveMain;
}


void*
r5_screens_hook(uint32 feature)
{
	// The retrace semaphore needs only the main screen's commit.
	if (feature == B_ACCELERANT_RETRACE_SEMAPHORE)
		return sRetraceSem >= 0 ? (void*)retrace_semaphore_hook : NULL;
	// The flip of the main screen needs only that commit too.
	if (feature == R5_DISPLAY_FLIP)
		return sHaveMain ? (void*)flip_hook : NULL;
	if (feature == R5_DISPLAY_FLIP_PENDING)
		return sHaveMain ? (void*)flip_pending_hook : NULL;
	if (feature == R5_DISPLAY_SLEEP)
		return sHaveMain ? (void*)display_sleep_hook : NULL;
	if (feature == B_SET_DPMS_MODE)
		return sHaveMain ? (void*)dpms_set_hook : NULL;
	if (feature == B_DPMS_MODE)
		return sHaveMain ? (void*)dpms_mode_hook : NULL;
	if (feature == R5_DISPLAY_MAIN_BUILT_IN) {
		return sHaveMain && sBootConnectorCount > 0
			? (void*)main_built_in_hook : NULL;
	}
	if (feature == R5_GET_DISPLAY_HDR)
		return sHaveMain ? (void*)get_hdr_hook : NULL;
	if (feature == R5_SET_DISPLAY_HDR)
		return sHaveMain ? (void*)set_hdr_hook : NULL;
	if (feature == R5_SET_DISPLAY_HDR_WHITE)
		return sHaveMain ? (void*)set_hdr_white_hook : NULL;
	// Without Display Core (or when the VRAM check failed) there are no
	// further outputs and app_server keeps one screen.
	if (!sOutputsReady)
		return NULL;
	// #5609: the hardware pointer needs the VRAM check too (its buffers are
	// read through the frame buffer window) and an engine that has one.
	if (sHardwareCursor && sHaveMain && r5_display_cursor_max(sDisplay) > 0) {
		switch (feature) {
			case B_SET_CURSOR_SHAPE:
				return (void*)set_cursor_shape_hook;
			case B_SET_CURSOR_BITMAP:
				return (void*)set_cursor_bitmap_hook;
			case B_MOVE_CURSOR:
				return (void*)move_cursor_hook;
			case B_SHOW_CURSOR:
				return (void*)show_cursor_hook;
			case R5_DISPLAY_CURSOR_PLACES:
				return (void*)cursor_places_hook;
		}
	}
	switch (feature) {
		case R5_DISPLAY_OUTPUT_COUNT:
			return (void*)output_count_hook;
		case R5_GET_DISPLAY_OUTPUT:
			return (void*)get_output_hook;
		case R5_SET_DISPLAY_OUTPUT_MODE:
			return (void*)set_output_mode_hook;
		case R5_DISPLAY_OUTPUT_OFF:
			return (void*)output_off_hook;
		case R5_DISPLAY_OUTPUTS_GENERATION:
			return (void*)outputs_generation_hook;
	}
	return NULL;
}


void
r5_screens_stop()
{
	atomic_set(&sDisplayStop, 1);
	if (sOutputPollSem >= 0) {
		delete_sem(sOutputPollSem);
		sOutputPollSem = -1;
	}
	status_t ignored = B_OK;
	if (sOutputPollThread >= 0) {
		wait_for_thread(sOutputPollThread, &ignored);
		sOutputPollThread = -1;
	}
	if (sRetraceThread >= 0) {
		wait_for_thread(sRetraceThread, &ignored);
		sRetraceThread = -1;
	}
	if (sRetraceSem >= 0) {
		delete_sem(sRetraceSem);
		sRetraceSem = -1;
	}
	atomic_set(&sDisplayStop, 0);
}
