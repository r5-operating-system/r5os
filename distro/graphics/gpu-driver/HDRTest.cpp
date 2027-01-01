/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	A test picture in HDR, step H2 of docs/design/HDR.md. Only with "gpu_hdr_test true"
	in the settings, once for each time that somebody writes the settings: half a minute
	after the last change of the screens and when the start has passed (StartCheck.h),
	for ten seconds, on the first screen that can do it. Then the desktop comes back.
	The log says how long each change took, how many bits go to the screen, and what the
	light of the panel does.

	Safe mode never comes here: it does not load a maker's driver.
*/


#include "HDRTest.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <KernelExport.h>
#include <StorageDefs.h>

#include <r5_start_mark.h>

#include "Driver.h"
#include "r5_drm_screen.h"
#include "r5_screen_calls.h"
#include "Shell.h"
#include "StartWatch.h"


static const bigtime_t kQuiet = 30000000;
static const bigtime_t kPart = 3300000;		// three of them
static const bigtime_t kAskAgain = 5000000;
static const char* const kFolder = "/boot/system/settings/kernel/drivers/";
static const uint32 kBrightest = 1000;		// cd/m2, of this picture
static const uint32 kAverage = 203;

// In 10 bits, on the PQ curve of SMPTE ST 2084:
//	code = 1023 * ((c1 + c2 * y) / (1 + c3 * y)) ^ m2, y = (light / 10000) ^ m1
// for a light of 100, 203, 400, 600 and 1000 cd/m2.
static const uint16 kGreys[] = { 520, 594, 668, 712, 769 };
// Red, green and blue at 203 cd/m2: as an ordinary screen has them (BT.709), and next
// to each the strongest of BT.2020. BT.709 is brought to BT.2020 with the matrix of
// ITU-R BT.2087.
static const uint16 kColors[][3] = {
	{ 545, 335, 225 }, { 594, 0, 0 },
	{ 479, 585, 355 }, { 0, 594, 0 },
	{ 296, 202, 582 }, { 0, 0, 594 }
};

static bool sIsWanted;
static bigtime_t sTime = B_INFINITE_TIMEOUT;
static r5_screen_commit sDesktop;
static r5_screen_commit sTest;


void
hdr_test_start(bool wanted)
{
	sIsWanted = wanted;
	hdr_test_forget();
}


void
hdr_test_forget()
{
	sTime = B_INFINITE_TIMEOUT;
	memset(&sDesktop, 0, sizeof(sDesktop));
}


void
hdr_test_saw(const r5_screen_commit& commit)
{
	if (!sIsWanted)
		return;
	sDesktop = commit;
	sTime = commit.count > 0 ? system_time() + kQuiet : B_INFINITE_TIMEOUT;
}


void
hdr_test_saw_flip(const r5_screen_flip& flip)
{
	for (uint32 i = 0; i < sDesktop.count; i++) {
		if (sDesktop.outputs[i].connector == flip.connector)
			sDesktop.outputs[i].buffer = flip.buffer;
	}
}


bigtime_t
hdr_test_time()
{
	return sTime;
}


void
hdr_test_woke()
{
	if (sTime != B_INFINITE_TIMEOUT)
		sTime = system_time() + kQuiet;
}


// #pragma mark - once


/*!	The file that says that the test was tried, and what is in it: when the settings
	were written. A picture that nobody can see does not come back at the next start.
*/
static void
mark_of(char* file, size_t size, char* text, size_t textSize)
{
	snprintf(file, size, "%s%s", kFolder, kMaker.name);
	struct stat info;
	const int64 written = stat(file, &info) == 0 ? info.st_mtime : 0;
	snprintf(text, textSize, "HDR test, settings of %" B_PRId64 "\n", written);
	snprintf(file, size, "%s%s_hdr_test", kFolder, kMaker.marks);
}


static bool
was_tried()
{
	char file[B_PATH_NAME_LENGTH / 4];
	char text[64];
	mark_of(file, sizeof(file), text, sizeof(text));
	return r5_start_mark_is_there(file, text);
}


static status_t
note_tried()
{
	char file[B_PATH_NAME_LENGTH / 4];
	char text[64];
	mark_of(file, sizeof(file), text, sizeof(text));
	return r5_start_mark_write(file, text);
}


// #pragma mark - the picture


static uint32
pixel(const uint16* color)
{
	return color[0] | (uint32)color[1] << 10 | (uint32)color[2] << 20;
}


/*!	From the top: five greys, the darkest left; a grey that rises evenly, which has
	steps when fewer than 10 bits arrive; and the colours in pairs.
*/
static void
fill(uint8* bits, uint32 bytesPerRow, uint32 width, uint32 height)
{
	for (uint32 y = 0; y < height; y++) {
		uint32* row = (uint32*)(bits + (size_t)y * bytesPerRow);
		const uint32 part = y * 3 / height;
		for (uint32 x = 0; x < width; x++) {
			if (part == 2) {
				row[x] = pixel(kColors[x * B_COUNT_OF(kColors) / width]);
				continue;
			}
			const uint16 grey = part == 0 ? kGreys[x * B_COUNT_OF(kGreys) / width]
				: x * kGreys[B_COUNT_OF(kGreys) - 1] / width;
			const uint16 color[] = { grey, grey, grey };
			row[x] = pixel(color);
		}
	}
}


// #pragma mark - the test


static void
keep_showing(int32* rests)
{
	const bigtime_t end = system_time() + kPart;
	while (system_time() < end && atomic_get(rests) == 0)
		snooze(50000);
}


/*!	Half the light of the panel for a while, and then as it was. It tells whether the
	brightness keys can work in HDR.
*/
static void
try_brightness(r5_drm_screen* screen, uint32 connector, int32* rests)
{
	r5_screen_brightness light;
	memset(&light, 0, sizeof(light));
	light.connector = connector;
	int answer = r5_drm_screen_brightness(screen, &light, 0);
	if (answer != R5_CORE_OK) {
		dprintf("%s: HDR test: no light to set: %s\n", kMaker.name,
			strerror(R5Shell::to_status(answer)));
		keep_showing(rests);
		return;
	}
	const uint32 before = light.level;
	light.level = before / 2;
	answer = r5_drm_screen_brightness(screen, &light, 1);
	dprintf("%s: HDR test: light from %" B_PRIu32 " to %" B_PRIu32 " of %" B_PRIu32
		": %s\n", kMaker.name, before, before / 2, light.max,
		strerror(R5Shell::to_status(answer)));
	keep_showing(rests);
	light.level = before;
	answer = r5_drm_screen_brightness(screen, &light, 1);
	if (answer != R5_CORE_OK) {
		dprintf("%s: HDR test: the light does NOT go back: %s\n", kMaker.name,
			strerror(R5Shell::to_status(answer)));
	}
}


static int
show(r5_drm_screen* screen, r5_screen_commit& commit, uint32 which, const char* what)
{
	const bigtime_t start = system_time();
	int answer = r5_drm_screen_commit(screen, &commit, 0);
	const bigtime_t took = system_time() - start;
	dprintf("%s: HDR test: %s: %s, %" B_PRId64 " ms, %" B_PRIu32 " bits, %d frames in "
		"100 ms\n", kMaker.name, what, strerror(R5Shell::to_status(answer)),
		took / 1000, commit.outputs[which].colors.depth,
		answer == R5_CORE_OK ? r5_drm_screen_frames(screen) : 0);
	return answer;
}


static void
show_desktop(r5_drm_screen* screen, uint32 which)
{
	if (show(screen, sDesktop, which, "the desktop again") == R5_CORE_OK)
		return;
	// app_server's own picture is only as large as the main screen, so that one alone.
	// The others come back when app_server sets a mode.
	sDesktop.count = 1;
	r5_screen_output& output = sDesktop.outputs[0];
	output.buffer = sDesktop.main_buffer;
	output.width = output.height = output.bytes_per_row = 0;
	show(screen, sDesktop, 0, "the main screen alone");
}


static void
test(r5_drm_screen* screen, uint32 which, const r5_screen_buffer& buffer,
	int32* rests)
{
	uint32 bytesPerRow;
	uint8* bits = (uint8*)r5_drm_screen_kernel_address(screen, buffer.number,
		&bytesPerRow);
	if (bits == NULL) {
		dprintf("%s: HDR test: the kernel cannot see the picture\n", kMaker.name);
		return;
	}
	fill(bits, bytesPerRow, buffer.width, buffer.height);

	sTest = sDesktop;
	r5_screen_output& output = sTest.outputs[which];
	output.buffer = buffer.number;
	output.width = output.height = output.bytes_per_row = 0;
	output.colors.hdr = 1;
	output.colors.brightest = kBrightest;
	output.colors.brightest_average = kAverage;
	// first only the calculation, as for every change
	int answer = r5_drm_screen_commit(screen, &sTest, 1);
	if (answer != R5_CORE_OK) {
		dprintf("%s: HDR test: the core refused it: %s\n", kMaker.name,
			strerror(R5Shell::to_status(answer)));
		return;
	}
	status_t status = note_tried();
	if (status != B_OK) {
		dprintf("%s: HDR test: not shown, because its mark cannot be written: %s\n",
			kMaker.name, strerror(status));
		return;
	}
	// the renderer may have given back what the screens show
	r5_drm_screen_keep(screen, 1);
	if (show(screen, sTest, which, "HDR") == R5_CORE_OK) {
		keep_showing(rests);
		try_brightness(screen, output.connector, rests);
		keep_showing(rests);
	}
	show_desktop(screen, which);
	r5_drm_screen_keep(screen, 0);
}


void
hdr_test_run(r5_drm_screen* screen, int32* rests)
{
	// A dark picture now would make somebody switch the computer off, and the driver
	// would get the blame.
	if (!start_watch_has_passed()) {
		sTime = system_time() + kAskAgain;
		return;
	}
	sTime = B_INFINITE_TIMEOUT;
	sIsWanted = false;
	if (was_tried()) {
		dprintf("%s: HDR test: shown before with these settings. Write the settings "
			"again to see it once more\n", kMaker.name);
		return;
	}
	uint32 which = 0;
	while (which < sDesktop.count
		&& r5_drm_screen_can_hdr(screen, sDesktop.outputs[which].connector) == 0)
		which++;
	if (which == sDesktop.count) {
		dprintf("%s: HDR test: no screen that can do it\n", kMaker.name);
		return;
	}

	r5_screen_buffer buffer;
	memset(&buffer, 0, sizeof(buffer));
	buffer.width = sDesktop.outputs[which].mode.h_active;
	buffer.height = sDesktop.outputs[which].mode.v_active;
	buffer.format = R5_SCREEN_FORMAT_10;
	int answer = r5_drm_screen_buffer_create_kernel(screen, &buffer);
	if (answer != R5_CORE_OK) {
		dprintf("%s: HDR test: no picture of 10 bits: %s\n", kMaker.name,
			strerror(R5Shell::to_status(answer)));
		return;
	}
	test(screen, which, buffer, rests);
	r5_drm_screen_buffer_delete(screen, buffer.number);
}
