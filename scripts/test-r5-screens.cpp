/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of a mode that the card refuses on a second screen (r5_screens.cpp): the
 * screen keeps its picture, its buffer and the picture of a flip, and app_server
 * hears that it is still on. The engine here says yes or no as the test wants. And
 * what the hooks do with HDR, for the main screen and a second one.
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


static int32 sTables;		// that were made for the light of white
static bool sCanHDR = true;


void
r5_display_hdr_table_make(struct r5_display_hdr_table* table, float white)
{
	table->white = white;
	sTables++;
}


void
r5_display_image_to_hdr(uint32_t* pixels, size_t count,
	const struct r5_display_hdr_table* table)
{
	for (size_t i = 0; i < count; i++)
		pixels[i] ^= (uint32)table->white;
}


bool r5_screens_can_hdr(uint32) { return sCanHDR; }
uint32 r5_screens_depth(uint32) { return 10; }


int
r5_display_commit(struct r5_display*, const struct r5_display_output* outputs,
	uint32_t count)
{
	if (sRefusals > 0) {
		sRefusals--;
		return -1;
	}
	if (count > 0)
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
uint32_t r5_display_cursor_max(struct r5_display*) { return 256; }

static uint64 sPointers[16];	// the image that a connector shows


int
r5_display_cursor(struct r5_display*, uint32_t connector,
	const struct r5_display_cursor_state* cursor)
{
	sPointers[connector] = cursor->visible ? cursor->gpuAddress : 0;
	return 0;
}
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


static uint32
pointer_pixel(uint32 connector)
{
	return *(uint32*)(sMemory + sPointers[connector] - sFbStart);
}


/*!	HDR on both screens, and every way back. */
static void
test_hdr_on()
{
	r5_set_display_hdr_hook setHDR
		= (r5_set_display_hdr_hook)r5_screens_hook(R5_SET_DISPLAY_HDR);
	r5_set_display_hdr_white_hook setWhite = (r5_set_display_hdr_white_hook)
		r5_screens_hook(R5_SET_DISPLAY_HDR_WHITE);
	r5_display_flip_hook flip = (r5_display_flip_hook)r5_screens_hook(
		R5_DISPLAY_FLIP);
	r5_display_output_buffer second;
	sHardwareCursor = true;
	sDisplay = (r5_display*)&second;	// only looked at by the pointer
	sMain.buffer.width = 1920;
	sMain.buffer.height = 1080;
	sMain.buffer.bytesPerRow = 7680;
	sMain.buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	sMain.buffer.gpuAddress = sMainOwnAddress = 0x7000;
	sOutputs[0].connected = true;
	CHECK(set(kSmall, &second) == B_OK && sShownCount == 2);
	const uint64 own = sShown[1].buffer.gpuAddress;
	r5_display_cursor_place place = { 0, 1920, 0 };
	CHECK(((r5_display_cursor_places_hook)r5_screens_hook(
		R5_DISPLAY_CURSOR_PLACES))(0, 0, &place, 1) == B_OK);
	uint32 image[4] = { 0xff102030, 0, 0, 0 };
	((show_cursor)r5_screens_hook(B_SHOW_CURSOR))(true);
	CHECK(((set_cursor_bitmap)r5_screens_hook(B_SET_CURSOR_BITMAP))(2, 2, 0, 0,
		B_RGBA32, 8, (uint8*)image) == B_OK);
	const uint64 ordinary = sPointers[1];
	CHECK(ordinary != 0 && sPointers[7] == ordinary);

	r5_display_hdr_picture picture = {};
	picture.hdr = true;
	picture.displayOffset = 0x3000000;
	picture.width = 1920;
	picture.height = 1080;
	picture.bytesPerRow = 7680;
	picture.brightest = 617;
	picture.brightestFull = 400;
	picture.darkest = 0.0046f;
	picture.white = 200;

	// what cannot be: nothing changes
	sCanHDR = false;
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_NOT_SUPPORTED);
	sCanHDR = true;
	CHECK(setHDR(1, &picture) == B_BAD_INDEX);
	CHECK(setHDR(0, &picture) == B_BAD_VALUE);	// another size
	picture.displayOffset = R5_DISPLAY_FLIP_OWN;
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_BAD_VALUE);
	picture.displayOffset = 0x3000000;
	CHECK(setWhite(R5_DISPLAY_MAIN_OUTPUT, 300) != B_OK);
	sRefusals = 1;
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_ERROR);
	CHECK(!sShown[0].colors.hdr && sShown[0].buffer.gpuAddress == 0x7000
		&& sShown[0].buffer.format == R5_DISPLAY_FORMAT_XRGB8888);
	CHECK(sPointers[1] == ordinary);

	// the main screen; the second one and its pointer stay as they are
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_OK && picture.depth == 10);
	CHECK(sShown[0].colors.hdr && sShown[0].colors.brightest == 617
		&& sShown[0].colors.brightestFull == 400
		&& sShown[0].colors.darkest == 46);
	CHECK(sShown[0].buffer.format == R5_DISPLAY_FORMAT_XBGR2101010
		&& sShown[0].buffer.gpuAddress == sFbStart + 0x3000000);
	CHECK(!sShown[1].colors.hdr && sShown[1].buffer.gpuAddress == own
		&& sShown[1].buffer.format == R5_DISPLAY_FORMAT_XRGB8888);
	CHECK(sPointers[7] == ordinary && pointer_pixel(7) == 0xff102030);
	CHECK(sPointers[1] != ordinary && pointer_pixel(1) == (0xff102030 ^ 200));
	CHECK(setWhite(R5_DISPLAY_MAIN_OUTPUT, 300) == B_OK
		&& pointer_pixel(1) == (0xff102030 ^ 300));
	image[0] = 0xff405060;
	CHECK(((set_cursor_bitmap)r5_screens_hook(B_SET_CURSOR_BITMAP))(2, 2, 0, 0,
		B_RGBA32, 8, (uint8*)image) == B_OK);
	CHECK(pointer_pixel(7) == 0xff405060 && pointer_pixel(1) == (0xff405060 ^ 300));
	CHECK(sTables == 2);	// one for each white, not for each row or image

	// flips, but never to the ordinary picture
	CHECK(flip(R5_DISPLAY_MAIN_SCREEN, 0x3800000, 1920, 1080, 7680) == B_OK);
	CHECK(flip(R5_DISPLAY_MAIN_SCREEN, R5_DISPLAY_FLIP_OWN, 0, 0, 0)
		== B_NOT_ALLOWED);
	CHECK(sShown[0].buffer.gpuAddress == sFbStart + 0x3800000);

	// the second screen gets another mode, goes into HDR, and off and on
	CHECK(set(kFull, &second) == B_OK && sShown[0].colors.hdr
		&& sShown[0].buffer.gpuAddress == sFbStart + 0x3800000);
	picture.displayOffset = 0x2000000;
	CHECK(setHDR(0, &picture) == B_OK && sShown[1].colors.hdr);
	status_t (*power)(uint32)
		= (status_t (*)(uint32))r5_screens_hook(B_SET_DPMS_MODE);
	CHECK(power(B_DPMS_OFF) == B_OK && sShownCount == 0);
	CHECK(power(B_DPMS_ON) == B_OK && sShownCount == 2);
	CHECK(sShown[0].colors.hdr && sShown[1].colors.hdr);
	// it does not come back in HDR: then without
	CHECK(power(B_DPMS_OFF) == B_OK);
	sRefusals = 1;
	CHECK(power(B_DPMS_ON) == B_OK && sShownCount == 2);
	CHECK(!sShown[0].colors.hdr && !sShown[1].colors.hdr
		&& sShown[0].buffer.gpuAddress == 0x7000);
	CHECK(sPointers[1] == sPointers[7]);

	// a new mode is ordinary again, and so is the way back
	CHECK(setHDR(0, &picture) == B_OK && sShown[1].colors.hdr);
	CHECK(set(kSlow, &second) == B_OK && !sShown[1].colors.hdr
		&& sShown[1].buffer.format == R5_DISPLAY_FORMAT_XRGB8888);
	CHECK(setHDR(0, &picture) == B_OK);
	r5_display_hdr_picture back = {};
	back.displayOffset = R5_DISPLAY_FLIP_OWN;
	CHECK(setHDR(0, &back) == B_OK && !sShown[1].colors.hdr);
	CHECK(sShown[1].buffer.gpuAddress == sFbStart
		+ ((uint8*)second.bits - sMemory));

	// the way back is refused: HDR never stays, and nor does it on the other screen
	picture.displayOffset = 0x3000000;
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_OK);
	picture.displayOffset = 0x2000000;
	CHECK(setHDR(0, &picture) == B_OK);
	sRefusals = 1;
	CHECK(setHDR(0, &back) == B_OK && sShownCount == 2);
	CHECK(!sShown[0].colors.hdr && !sShown[1].colors.hdr);
	// twice: the main screen alone
	CHECK(setHDR(0, &picture) == B_OK);
	sRefusals = 2;
	CHECK(setHDR(0, &back) == B_OK && sShownCount == 1 && !sShown[0].colors.hdr);
	CHECK(setHDR(0, &back) == B_BAD_INDEX);
	// always: an error, and the next call puts it right
	CHECK(set(kFull, &second) == B_OK && setHDR(0, &picture) == B_OK);
	sRefusals = 3;
	CHECK(setHDR(0, &back) == B_ERROR && sShown[1].colors.hdr);
	CHECK(setHDR(0, &back) == B_OK && !sShown[1].colors.hdr);

	// a screen that cannot have HDR any more does not stop the others
	picture.displayOffset = 0x3000000;
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_OK);
	const uint32 generation = outputs_generation_hook();
	sCanHDR = false;
	CHECK(set(kSlow, &second) == B_OK && sShownCount == 2
		&& !sShown[0].colors.hdr && sShown[0].buffer.gpuAddress == 0x7000);
	CHECK(outputs_generation_hook() - generation == 2);
	sCanHDR = true;
	// a mode that only works without HDR elsewhere, and one that never works
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_OK);
	sRefusals = 1;
	CHECK(set(kFull, &second) == B_OK && !sShown[0].colors.hdr);
	CHECK(setHDR(R5_DISPLAY_MAIN_OUTPUT, &picture) == B_OK);
	sRefusals = 2;
	CHECK(set(kSlow, &second) != B_OK && sShown[0].colors.hdr
		&& sShown[1].mode.hTotal == 2200);
	// the same for a new mode of the main screen
	picture.displayOffset = 0x2000000;
	CHECK(setHDR(0, &picture) == B_OK);
	r5_display_output main = sMain;
	main.buffer.gpuAddress = 0x7000;
	main.buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	memset(&main.colors, 0, sizeof(main.colors));
	sRefusals = 1;
	CHECK(r5_screens_set_main(main) == B_OK && !sShown[1].colors.hdr);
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
	test_hdr_on();

	printf("screens ok\n");
	return 0;
}
