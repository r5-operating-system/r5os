/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The accelerant for a card whose driver runs the screens in the kernel, with the
	code of the card's maker. It knows nothing of the card: which screens there are
	and what they can do comes from the driver, through libr5display.

	What app_server does with the screens is in r5_screens.cpp, which radeon_hd has
	too. Here is the start, the main screen, its modes and its brightness. The main
	screen is the built-in one, or else the first that is there. Haiku's hooks for a
	program that wants the screen for itself (BWindowScreen) are not here: such a
	program may not open the driver's node.
*/


#include "r5_mode_list.h"
#include "r5_screens.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>

#include <algorithm>

#include <edid.h>
#include <R5DisplayKernel.h>
#include <r5_screen_calls.h>

#include "card_name.h"
#include "pci_card_name.h"


static const uint32 kMaxModes = R5_SCREEN_MAX_MODES;
// a row of a picture in memory from the driver, before a screen shows it
static const uint32 kRowPixels = 4096;

static int sNode = -1;
static r5_display_host sHost;
static r5_display_connector_info sMainInfo;
static r5_display_mode sMainModes[kMaxModes];
static uint32 sMainModeCount;
static uint8* sMainBits;
// of all memory from the driver, under the lock of r5_screens.cpp once it runs
static area_id sAreas[32];
static uint32 sAreaCount;


// #pragma mark - what r5_screens.cpp asks for


void
report(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	syslog(LOG_INFO, "r5_screen: %s\n", line);
}


void
output_marker(bool /*running*/)
{
	// the driver has one of its own (radeon_hd_screen_start)
}


/*!	The driver's number of a picture is its address here. Closing the node gives
	the memory back.
*/
status_t
r5_screens_memory(uint64 bytes, uint64 /*alignment*/, uint64* _offset,
	uint8** _cpu)
{
	r5_display_buffer buffer;
	area_id area;
	const uint32 rowBytes = kRowPixels * 4;
	status_t status = r5_display_kernel_buffer_create(sNode, kRowPixels,
		(bytes + rowBytes - 1) / rowBytes, &buffer, (void**)_cpu, &area);
	if (status != B_OK)
		return status;
	// one that does not fit in the list goes with the program
	if (sAreaCount < B_COUNT_OF(sAreas))
		sAreas[sAreaCount++] = area;
	*_offset = buffer.gpuAddress;
	return B_OK;
}


const char*
r5_screens_name(const core_output& output)
{
	return r5_display_kernel_name(sDisplay, output.connector);
}


uint64
r5_screens_memory_size()
{
	// every number there can be: the driver knows its own
	return 1ull << 32;
}


bool
r5_screens_can_hdr(uint32 connector)
{
	return r5_display_kernel_can_hdr(sDisplay, connector);
}


uint32
r5_screens_depth(uint32 connector)
{
	return r5_display_kernel_depth(sDisplay, connector);
}


uint32
r5_screens_modes(const core_output& output, r5_display_mode* modes, uint32 max)
{
	return r5_display_kernel_modes(sDisplay, output.connector, modes, max);
}


// #pragma mark - the main screen


static void
log_line(void* /*cookie*/, int level, const char* line)
{
	syslog(level <= R5_DISPLAY_LOG_WARN ? LOG_ERR : LOG_INFO, "r5_screen: %s\n",
		line);
}


/*!	The mode of the main screen that app_server means. The driver takes only the
	screen's own modes.
*/
static const r5_display_mode*
find_mode(const display_mode& wanted)
{
	r5_display_mode mode;
	memset(&mode, 0, sizeof(mode));
	mode.pixelClockKHz = wanted.timing.pixel_clock;
	mode.hActive = wanted.timing.h_display;
	mode.hTotal = wanted.timing.h_total;
	mode.vActive = wanted.timing.v_display;
	mode.vTotal = wanted.timing.v_total;
	return r5_mode_list_find(sMainModes, sMainModeCount, mode);
}


/*!	With another size the picture is black, and else it stays: app_server's part
	that draws with the card keeps it then. When the driver refuses the mode, what is
	shown stays, so nothing is cleared before it has accepted.
*/
static status_t
show_main(const r5_display_mode& mode)
{
	r5_display_output main;
	memset(&main, 0, sizeof(main));
	main.connector = sMainInfo.index;
	main.mode = mode;
	main.buffer.gpuAddress = sMainOwnAddress;
	main.buffer.width = mode.hActive;
	main.buffer.height = mode.vActive;
	main.buffer.bytesPerRow = r5_screens_row_bytes(mode);
	main.buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	const bool changes = !sHaveMain || sMain.buffer.width != main.buffer.width
		|| sMain.buffer.height != main.buffer.height;
	const status_t status = r5_screens_set_main(main);
	if (status == B_OK && changes) {
		memset(sMainBits, 0, (size_t)main.buffer.bytesPerRow
			* main.buffer.height);
	}
	return status;
}


/*!	Looks at every connector, and gives the main screen memory for the largest of
	its modes.
*/
static status_t
find_screens()
{
	r5_display_connector_info all[R5_SCREEN_MAX_CONNECTORS];
	uint32 count = 0;
	for (uint32 i = 0; i < r5_display_connector_count(sDisplay)
			&& i < R5_SCREEN_MAX_CONNECTORS; i++) {
		if (r5_display_detect(sDisplay, i, &all[count]) == 0)
			count++;
	}
	// The built-in screen first, then what is there: there are not more outputs
	// than kMaxOutputs.
	std::stable_sort(all, all + count, [](const r5_display_connector_info& a,
			const r5_display_connector_info& b) {
		bool aBuiltIn = a.type == R5_DISPLAY_CONNECTOR_EDP;
		bool bBuiltIn = b.type == R5_DISPLAY_CONNECTOR_EDP;
		if (a.connected != b.connected)
			return a.connected;
		return aBuiltIn && !bBuiltIn;
	});
	sMainModeCount = 0;
	if (count == 0)
		return B_ENTRY_NOT_FOUND;
	sMainInfo = all[0];
	sMainModeCount = sMainInfo.connected
		? r5_display_kernel_modes(sDisplay, sMainInfo.index, sMainModes,
			kMaxModes) : 0;
	sMainModeCount = r5_mode_list_tidy(sMainModes, sMainModeCount);
	if (sMainModeCount == 0)
		return B_ENTRY_NOT_FOUND;

	uint64 bytes = 0;
	for (uint32 i = 0; i < sMainModeCount; i++) {
		bytes = std::max(bytes, (uint64)r5_screens_row_bytes(sMainModes[i])
			* sMainModes[i].vActive);
	}
	status_t status = r5_screens_memory(bytes, 0, &sMainOwnAddress, &sMainBits);
	if (status != B_OK)
		return status;
	r5_display_kernel_set_main(sDisplay, (uint32)sMainOwnAddress);

	for (uint32 i = 0; i < count; i++) {
		output_note_connector(all[i]);
		if (i == 0 || sOutputCount == kMaxOutputs)
			continue;
		core_output& output = sOutputs[sOutputCount++];
		output.connector = all[i].index;
		output.type = all[i].type;
		output_take_edid(output, all[i]);
	}
	return B_OK;
}


/*!	The retrace semaphore of r5_screens.cpp. Here the card's own interrupt says when
	the main screen has a blank. While it is off, the clock wakes who waits.
*/
static status_t
blank_thread(void*)
{
	bool worked = false;
	while (atomic_get(&sDisplayStop) == 0) {
		if (r5_display_kernel_wait_blank(sNode, sMainInfo.index) != 0)
			snooze(sRetraceFallback);
		else if (!worked) {
			worked = true;
			report("retrace: from the card's interrupt");
		}
		retrace_wake_waiters();
	}
	return B_OK;
}


static void
start_blank_thread()
{
	// "display_retrace false": app_server then goes by the clock, as without this
	if (r5_display_kernel_wait_blank(sNode, sMainInfo.index) != 0
		&& errno == B_UNSUPPORTED) {
		report("retrace: off");
		return;
	}
	sRetraceSem = create_sem(0, "r5_screen retrace");
	if (sRetraceSem < 0)
		return;
	sRetraceThread = spawn_thread(blank_thread, "r5_screen retrace",
		B_URGENT_DISPLAY_PRIORITY, NULL);
	if (sRetraceThread < 0) {
		delete_sem(sRetraceSem);
		sRetraceSem = -1;
		return;
	}
	resume_thread(sRetraceThread);
}


// #pragma mark - general hooks


static void
uninit_accelerant_hook()
{
	r5_screens_stop();
	// The driver turns the screens off when the node closes. Its memory goes when
	// nobody sees it any more either.
	r5_display_close(sDisplay);
	sDisplay = NULL;
	while (sAreaCount > 0)
		delete_area(sAreas[--sAreaCount]);
	sMainBits = NULL;
	sHaveMain = false;
	sOutputsReady = false;
}


static status_t
init_accelerant_hook(int node)
{
	sNode = node;
	sHost.size = sizeof(sHost);
	sHost.log = log_line;
	r5_display_device device;
	memset(&device, 0, sizeof(device));
	device.kernelNode = node;
	r5_display_register_engine(&r5_display_engine_kernel);
	sDisplay = r5_display_open(&sHost, &device);
	status_t status = sDisplay != NULL && r5_display_start(sDisplay) == 0
		? find_screens() : B_ERROR;
	// Now, and not when app_server asks for a mode: from here on it would not go
	// on to another driver.
	if (status == B_OK)
		status = show_main(sMainModes[0]);
	if (status != B_OK) {
		report("no screen can be used: %s", strerror(status));
		uninit_accelerant_hook();
		return status;
	}
	sHardwareCursor = r5_display_cursor_max(sDisplay) != 0;
	sOutputsReady = true;
	report("%s shows %ux%u on %s, %" B_PRIu32 " more connectors",
		r5_display_engine_name(sDisplay), sMain.mode.hActive,
		sMain.mode.vActive, r5_display_kernel_name(sDisplay, sMainInfo.index),
		sOutputCount);
	start_blank_thread();
	if (sOutputCount > 0) {
		sOutputPollSem = create_sem(0, "r5_screen cables");
		sOutputPollThread = spawn_thread(outputs_poll_thread, "r5_screen cables",
			B_LOW_PRIORITY, NULL);
		if (sOutputPollThread >= 0)
			resume_thread(sOutputPollThread);
	}
	return B_OK;
}


static status_t
get_device_info(accelerant_device_info* info)
{
	memset(info, 0, sizeof(*info));
	info->version = B_ACCELERANT_VERSION;
	// without a name the field stays empty, and programs say that they do not know it
	uint16 vendor;
	uint16 device;
	r5_display_kernel_card(sDisplay, &vendor, &device);
	const char* name = NULL;
	if (vendor == 0x1002)
		name = amd_card_name(device);
	else if (vendor == 0x8086)
		name = intel_card_name(device);
	if (name != NULL)
		strlcpy(info->name, name, sizeof(info->name));
	else if (vendor == 0x1002 || vendor == 0x8086)
		pci_card_name(vendor, device, info->name);
	strlcpy(info->chipset, r5_display_engine_name(sDisplay),
		sizeof(info->chipset));
	strlcpy(info->serial_no, "None", sizeof(info->serial_no));
	return B_OK;
}


// #pragma mark - mode hooks


static uint32
mode_count()
{
	return sMainModeCount;
}


static status_t
list_modes(display_mode* modes)
{
	for (uint32 i = 0; i < sMainModeCount; i++)
		output_display_mode(sMainModes[i], &modes[i]);
	return B_OK;
}


static status_t
get_preferred_mode(display_mode* mode)
{
	output_display_mode(sMainModes[0], mode);
	return B_OK;
}


static status_t
set_mode(display_mode* mode)
{
	const r5_display_mode* found = mode->space == B_RGB32
			|| mode->space == B_RGBA32
		? find_mode(*mode) : NULL;
	if (found == NULL)
		return B_BAD_VALUE;
	status_t status = B_OK;
	if (memcmp(found, &sMain.mode, sizeof(*found)) != 0)
		status = show_main(*found);
	if (status == B_OK)
		output_display_mode(*found, mode);
	return status;
}


static status_t
get_mode(display_mode* mode)
{
	output_display_mode(sMain.mode, mode);
	return B_OK;
}


static status_t
get_frame_buffer(frame_buffer_config* config)
{
	config->frame_buffer = sMainBits;
	config->frame_buffer_dma = NULL;
	config->bytes_per_row = sMain.buffer.bytesPerRow;
	return B_OK;
}


static status_t
get_clock_limits(display_mode* mode, uint32* _low, uint32* _high)
{
	const r5_display_mode* found = find_mode(*mode);
	if (found == NULL)
		return B_BAD_VALUE;
	*_low = found->pixelClockKHz;
	*_high = found->pixelClockKHz;
	return B_OK;
}


static status_t
get_edid(void* info, size_t size, uint32* _version)
{
	if (sMainInfo.edidSize < sizeof(edid1_raw))
		return B_ENTRY_NOT_FOUND;
	if (size < sizeof(edid1_info))
		return B_BUFFER_OVERFLOW;
	edid_decode((edid1_info*)info, (const edid1_raw*)sMainInfo.edid);
	*_version = EDID_VERSION_1;
	return B_OK;
}


static uint32
dpms_capabilities_hook()
{
	return B_DPMS_ON | B_DPMS_OFF;
}


static status_t
get_brightness_hook(float* brightness)
{
	if (brightness == NULL)
		return B_BAD_VALUE;
	return r5_display_kernel_get_brightness(sNode, sMainInfo.index, brightness)
		== 0 ? B_OK : B_NOT_SUPPORTED;
}


static status_t
set_brightness_hook(float brightness)
{
	if (!(brightness >= 0 && brightness <= 1))
		return B_BAD_VALUE;
	return r5_display_kernel_set_brightness(sNode, sMainInfo.index, brightness)
		== 0 ? B_OK : B_ERROR;
}


extern "C" void* get_accelerant_hook(uint32 feature, void* data);


void*
get_accelerant_hook(uint32 feature, void* /*data*/)
{
	switch (feature) {
		case B_INIT_ACCELERANT:
			return (void*)init_accelerant_hook;
		case B_UNINIT_ACCELERANT:
			return (void*)uninit_accelerant_hook;
		case B_GET_ACCELERANT_DEVICE_INFO:
			return (void*)get_device_info;

		case B_ACCELERANT_MODE_COUNT:
			return (void*)mode_count;
		case B_GET_MODE_LIST:
			return (void*)list_modes;
		case B_GET_PREFERRED_DISPLAY_MODE:
			return (void*)get_preferred_mode;
		case B_SET_DISPLAY_MODE:
			return (void*)set_mode;
		case B_GET_DISPLAY_MODE:
			return (void*)get_mode;
		case B_GET_FRAME_BUFFER_CONFIG:
			return (void*)get_frame_buffer;
		case B_GET_PIXEL_CLOCK_LIMITS:
			return (void*)get_clock_limits;
		case B_GET_EDID_INFO:
			return (void*)get_edid;

		case B_DPMS_CAPABILITIES:
			return (void*)dpms_capabilities_hook;
		case B_GET_BRIGHTNESS:
			return (void*)get_brightness_hook;
		case B_SET_BRIGHTNESS:
			return (void*)set_brightness_hook;

		case R5_DISPLAY_SLEEP:
			// the driver turns them off itself, in its own part of the sleep
			return NULL;
		default:
			return r5_screens_hook(feature);
	}
}
