/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of a mode that the card refuses on a second screen (r5_screens.cpp): the
 * screen keeps its picture, its buffer and the picture of a flip, and app_server
 * hears that it is still on. The engine here says yes or no as the test wants. And
 * what the hook says about HDR, for the main screen and a second one.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../distro/graphics/src/add-ons/accelerants/common/r5_screens.cpp"


#define CHECK(what) \
	do { \
		if (!(what)) { \
			fprintf(stderr, "fail line %d: %s\n", __LINE__, #what); \
			exit(1); \
		} \
	} while (false)


static uint8 sMemory[64 * 1024 * 1024];
static uint64 sMemoryUsed;
static uint32 sMemoryAsked;

// what the made-up engine shows, and how many of the next commits it refuses
static r5_display_output sShown[8];
static uint32 sShownCount;
static uint32 sRefusals;

static const r5_display_mode kSmall = { 74250, 1280, 110, 40, 1650, 720, 5, 5, 750,
	0, 0, 0 };
static const r5_display_mode kFull = { 148500, 1920, 88, 44, 2200, 1080, 4, 5, 1125,
	0, 0, 0 };
static const r5_display_mode kSlow = { 148500, 1920, 528, 44, 2640, 1080, 4, 5, 1125,
	0, 0, 0 };


// #pragma mark - the engine and the accelerant


// Here a screen has HDR when its EDID begins with 1. scripts/test-display-edid.c has
// the tests of the real one.
bool
r5_display_edid_hdr(const uint8_t* edid, size_t size, struct r5_display_hdr* hdr)
{
	memset(hdr, 0, sizeof(*hdr));
	if (edid == NULL || size == 0 || edid[0] != 1)
		return false;
	hdr->brightest = 617;
	hdr->brightestFull = 400;
	hdr->darkest = 46;
	return true;
}


int
r5_display_commit(struct r5_display*, const struct r5_display_output* outputs,
	uint32_t count)
{
	if (sRefusals > 0) {
		sRefusals--;
		return -1;
	}
	memcpy(sShown, outputs, count * sizeof(outputs[0]));
	sShownCount = count;
	return 0;
}


int
r5_display_flip(struct r5_display*, uint32_t connector,
	const struct r5_display_buffer* buffer)
{
	for (uint32 i = 0; i < sShownCount; i++) {
		if (sShown[i].connector == connector)
			sShown[i].buffer = *buffer;
	}
	return 0;
}


int r5_display_detect(struct r5_display*, uint32_t,
	struct r5_display_connector_info*) { return -1; }
int r5_display_hpd(struct r5_display*, uint32_t) { return 1; }
int r5_display_flip_pending(struct r5_display*, uint32_t) { return 0; }
int r5_display_power(struct r5_display*, bool) { return 0; }
int r5_display_cursor(struct r5_display*, uint32_t,
	const struct r5_display_cursor_state*) { return 0; }
uint32_t r5_display_cursor_max(struct r5_display*) { return 0; }
int r5_display_scanout_position(struct r5_display*, uint32_t,
	struct r5_display_scanout*) { return -1; }

bigtime_t system_time() { return 0; }
status_t snooze(bigtime_t) { return B_OK; }
status_t acquire_sem_etc(sem_id, int32, uint32, bigtime_t) { return B_OK; }
status_t release_sem_etc(sem_id, int32, uint32) { return B_OK; }
status_t get_sem_count(sem_id, int32*) { return B_ERROR; }
status_t delete_sem(sem_id) { return B_OK; }
status_t wait_for_thread(thread_id, status_t*) { return B_OK; }
void edid_decode(edid1_info*, const edid1_raw*) {}

void report(const char*, ...) {}
void output_marker(bool) {}
const char* r5_screens_name(const core_output&) { return "HDMI-A-1"; }
uint64 r5_screens_memory_size() { return sizeof(sMemory); }
uint32 r5_screens_modes(const core_output&, r5_display_mode*, uint32) { return 0; }


status_t
r5_screens_memory(uint64 bytes, uint64, uint64* _offset, uint8** _cpu)
{
	if (sizeof(sMemory) - sMemoryUsed < bytes)
		return B_NO_MEMORY;
	*_offset = sMemoryUsed;
	*_cpu = sMemory + sMemoryUsed;
	memset(*_cpu, 0xaa, bytes);
	sMemoryUsed += bytes;
	sMemoryAsked++;
	return B_OK;
}


// #pragma mark - the test


static status_t
set(const r5_display_mode& wanted, r5_display_output_buffer* buffer)
{
	display_mode mode;
	output_display_mode(wanted, &mode);
	memset(buffer, 0, sizeof(*buffer));
	return ((r5_set_display_output_mode_hook)r5_screens_hook(
		R5_SET_DISPLAY_OUTPUT_MODE))(0, &mode, buffer);
}


//!	As R5OutputHWInterface::_StillShown() asks it.
static bool
is_on()
{
	static r5_display_output_info info;
	CHECK(((r5_get_display_output_hook)r5_screens_hook(R5_GET_DISPLAY_OUTPUT))(0,
		&info) == B_OK);
	return info.connected && info.active;
}


static bool
is_clear(const r5_display_output_buffer& buffer)
{
	const uint8* bits = (const uint8*)buffer.bits;
	for (uint32 i = 0; i < buffer.bytesPerRow * buffer.height; i++) {
		if (bits[i] != 0)
			return false;
	}
	return true;
}


/*!	The main screen has HDR, the second one has not, and there is no third. */
static void
test_hdr()
{
	r5_display_connector_info panel = {};
	panel.index = sMain.connector;
	panel.connected = true;
	panel.edidSize = 256;
	panel.edid[0] = 1;
	output_note_connector(panel);
	sOutputs[0].edidSize = 128;

	r5_get_display_hdr_hook getHDR
		= (r5_get_display_hdr_hook)r5_screens_hook(R5_GET_DISPLAY_HDR);
	r5_display_hdr_info info;
	CHECK(getHDR(R5_DISPLAY_MAIN_OUTPUT, &info) == B_OK && info.supported);
	CHECK(info.brightest == 617 && info.brightestFull == 400);
	CHECK(info.darkest > 0.0045f && info.darkest < 0.0047f);
	CHECK(getHDR(0, &info) == B_OK && !info.supported && info.brightest == 0);
	CHECK(getHDR(1, &info) != B_OK && !info.supported);
	sOutputs[0].connected = false;
	CHECK(getHDR(0, &info) != B_OK);
}


int
main()
{
	sOutputs[0].connected = true;
	sOutputs[0].connector = 7;
	sOutputs[0].modeCount = 3;
	sOutputs[0].modes[0] = kFull;
	sOutputs[0].modes[1] = kSlow;
	sOutputs[0].modes[2] = kSmall;
	sOutputCount = 1;
	sOutputsReady = true;
	sFbStart = 0x10000000;
	// a panel is the main screen
	sHaveMain = true;
	sMain.connector = 1;
	sMain.mode = kFull;
	r5_display_output_buffer first, other;

	// refused before it ever was on: it is off, and the panel stays
	sRefusals = 1;
	CHECK(set(kSmall, &first) != B_OK && !is_on() && sShownCount == 1);
	CHECK(set(kSmall, &first) == B_OK && is_on() && is_clear(first));
	CHECK(sMemoryAsked == 1 && sShownCount == 2);
	const uint64 address = sShown[1].buffer.gpuAddress;
	CHECK(address == sFbStart + ((uint8*)first.bits - sMemory));

	// a larger one that is refused, twice: the picture, its place and app_server's
	// buffer stay, and the memory for it is asked once
	memset(first.bits, 0x55, first.bytesPerRow * first.height);
	for (int i = 0; i < 2; i++) {
		sRefusals = 1;
		CHECK(set(kFull, &other) != B_OK && is_on());
		CHECK(sShownCount == 2 && sShown[1].mode.hActive == 1280);
		CHECK(sShown[1].buffer.gpuAddress == address);
		CHECK(((uint8*)first.bits)[0] == 0x55 && sMemoryAsked == 2);
	}

	// also while a buffer of app_server's is shown
	r5_display_flip_hook flip = (r5_display_flip_hook)r5_screens_hook(
		R5_DISPLAY_FLIP);
	CHECK(flip(0, 0x2000000, first.width, first.height, first.bytesPerRow) == B_OK);
	const uint64 flipped = sShown[1].buffer.gpuAddress;
	CHECK(flipped != address);
	sRefusals = 1;
	CHECK(set(kFull, &other) != B_OK && is_on());
	CHECK(sShown[1].buffer.gpuAddress == flipped);
	CHECK(flip(0, R5_DISPLAY_FLIP_OWN, 0, 0, 0) == B_OK
		&& sShown[1].buffer.gpuAddress == address);

	// accepted: a clear buffer, the one that was kept
	CHECK(set(kFull, &other) == B_OK && is_on() && is_clear(other));
	CHECK(other.bits != first.bits && sMemoryAsked == 2);
	CHECK(sShown[1].mode.hTotal == 2200);

	// the same size in the same buffer: not cleared before the engine agrees
	memset(other.bits, 0x55, other.bytesPerRow * other.height);
	sRefusals = 1;
	CHECK(set(kSlow, &first) != B_OK && is_on());
	CHECK(((uint8*)other.bits)[0] == 0x55 && sShown[1].mode.hTotal == 2200);
	CHECK(set(kSlow, &first) == B_OK && first.bits == other.bits
		&& is_clear(first) && sShown[1].mode.hTotal == 2640);

	// the engine cannot go back either: then the output is really off
	sRefusals = 2;
	CHECK(set(kFull, &other) != B_OK && !is_on() && sShownCount == 1);

	test_hdr();

	printf("screens ok\n");
	return 0;
}
