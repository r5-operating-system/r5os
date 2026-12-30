/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The accelerant for a card whose driver runs the screens in the kernel, with the
	code of the card's maker. It knows nothing of the card: which screens there are
	and what they can do comes from the driver, through libr5display.

	For now it shows one screen, the built-in one if there is one. It has no hooks
	for a program that wants the screen for itself (BWindowScreen): such a program
	may not open the driver's node.
*/


#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>

#include <new>

#include <Accelerant.h>
#include <OS.h>

#include <edid.h>
#include <R5Display.h>
#include <R5DisplayKernel.h>

#include "card_name.h"
#include "pci_card_name.h"


static const uint32 kMaxModes = 64;

struct Screen {
	int							node;
	r5_display_host				host;
	r5_display*					display;
	r5_display_connector_info	main;
	r5_display_mode				modes[kMaxModes];
	uint32						modeCount;
	// what is shown; "area" is -1 before the first mode
	r5_display_output			shown;
	area_id						area;
	void*						bits;
};

static Screen* sScreen;


static void
log_line(void* /*cookie*/, int level, const char* line)
{
	syslog(level <= R5_DISPLAY_LOG_WARN ? LOG_ERR : LOG_INFO, "r5_screen: %s\n",
		line);
}


static void
to_display_mode(const r5_display_mode& from, display_mode* mode)
{
	memset(mode, 0, sizeof(*mode));
	mode->timing.pixel_clock = from.pixelClockKHz;
	mode->timing.h_display = from.hActive;
	mode->timing.h_sync_start = from.hActive + from.hFrontPorch;
	mode->timing.h_sync_end = mode->timing.h_sync_start + from.hSync;
	mode->timing.h_total = from.hTotal;
	mode->timing.v_display = from.vActive;
	mode->timing.v_sync_start = from.vActive + from.vFrontPorch;
	mode->timing.v_sync_end = mode->timing.v_sync_start + from.vSync;
	mode->timing.v_total = from.vTotal;
	if ((from.flags & R5_DISPLAY_MODE_HSYNC_POSITIVE) != 0)
		mode->timing.flags |= B_POSITIVE_HSYNC;
	if ((from.flags & R5_DISPLAY_MODE_VSYNC_POSITIVE) != 0)
		mode->timing.flags |= B_POSITIVE_VSYNC;
	mode->space = B_RGB32;
	mode->virtual_width = from.hActive;
	mode->virtual_height = from.vActive;
	mode->flags = B_8_BIT_DAC;
}


/*!	The mode of the screen that app_server means: of that size, with the clock that
	is nearest. The driver takes only the screen's own modes.
*/
static const r5_display_mode*
find_mode(const display_mode& wanted)
{
	const r5_display_mode* best = NULL;
	int64 bestDifference = 0;
	for (uint32 i = 0; i < sScreen->modeCount; i++) {
		const r5_display_mode& mode = sScreen->modes[i];
		if (mode.hActive != wanted.timing.h_display
			|| mode.vActive != wanted.timing.v_display)
			continue;
		int64 difference = llabs((int64)mode.pixelClockKHz
			- wanted.timing.pixel_clock);
		if (best == NULL || difference < bestDifference) {
			best = &mode;
			bestDifference = difference;
		}
	}
	return best;
}


/*!	The built-in screen, or else the first one that is there.
*/
static status_t
find_main()
{
	bool found = false;
	uint32 count = r5_display_connector_count(sScreen->display);
	for (uint32 i = 0; i < count; i++) {
		r5_display_connector_info info;
		if (r5_display_detect(sScreen->display, i, &info) != 0
			|| !info.connected)
			continue;
		if (found && info.type != R5_DISPLAY_CONNECTOR_EDP)
			continue;
		r5_display_mode modes[kMaxModes];
		uint32 modeCount = r5_display_kernel_modes(sScreen->display, i, modes,
			kMaxModes);
		if (modeCount == 0)
			continue;
		bool wasBuiltIn = found
			&& sScreen->main.type == R5_DISPLAY_CONNECTOR_EDP;
		if (wasBuiltIn)
			continue;
		sScreen->main = info;
		sScreen->modeCount = modeCount;
		memcpy(sScreen->modes, modes, sizeof(modes));
		found = true;
	}
	return found ? B_OK : B_ENTRY_NOT_FOUND;
}


/*!	Shows a new, black picture in this mode. When it cannot, what was shown stays.
*/
static status_t
show(const r5_display_mode& mode)
{
	r5_display_output next;
	memset(&next, 0, sizeof(next));
	next.connector = sScreen->main.index;
	next.mode = mode;
	void* bits;
	area_id area;
	status_t status = r5_display_kernel_buffer_create(sScreen->node, mode.hActive,
		mode.vActive, &next.buffer, &bits, &area);
	if (status != B_OK) {
		syslog(LOG_ERR, "r5_screen: no picture of %ux%u: %s\n", mode.hActive,
			mode.vActive, strerror(status));
		return status;
	}
	if (r5_display_commit(sScreen->display, &next, 1) != 0) {
		syslog(LOG_ERR, "r5_screen: the driver refused %ux%u\n", mode.hActive,
			mode.vActive);
		r5_display_kernel_buffer_delete(sScreen->node, &next.buffer);
		delete_area(area);
		return B_ERROR;
	}

	if (sScreen->area >= 0) {
		r5_display_kernel_buffer_delete(sScreen->node, &sScreen->shown.buffer);
		delete_area(sScreen->area);
	}
	sScreen->shown = next;
	sScreen->area = area;
	sScreen->bits = bits;
	return B_OK;
}


// #pragma mark - general hooks


static void
uninit_accelerant_hook()
{
	if (sScreen == NULL)
		return;
	r5_display_close(sScreen->display);
	// the driver turns the screen off when the node closes
	if (sScreen->area >= 0) {
		r5_display_kernel_buffer_delete(sScreen->node, &sScreen->shown.buffer);
		delete_area(sScreen->area);
	}
	delete sScreen;
	sScreen = NULL;
}


static status_t
init_accelerant_hook(int node)
{
	sScreen = new(std::nothrow) Screen;
	if (sScreen == NULL)
		return B_NO_MEMORY;
	memset(sScreen, 0, sizeof(*sScreen));
	sScreen->node = node;
	sScreen->area = -1;
	sScreen->host.size = sizeof(sScreen->host);
	sScreen->host.log = log_line;

	r5_display_device device;
	memset(&device, 0, sizeof(device));
	device.kernelNode = node;
	r5_display_register_engine(&r5_display_engine_kernel);
	sScreen->display = r5_display_open(&sScreen->host, &device);
	status_t status = sScreen->display != NULL
		&& r5_display_start(sScreen->display) == 0 ? find_main() : B_ERROR;
	if (status == B_OK) {
		// Now, and not when app_server asks for a mode: from here on it would
		// not go on to another driver.
		status = show(sScreen->modes[0]);
	}
	if (status != B_OK) {
		syslog(LOG_ERR, "r5_screen: no screen can be used: %s\n",
			strerror(status));
		uninit_accelerant_hook();
		return status;
	}
	syslog(LOG_INFO, "r5_screen: %s shows %ux%u\n",
		r5_display_engine_name(sScreen->display), sScreen->shown.mode.hActive,
		sScreen->shown.mode.vActive);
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
	r5_display_kernel_card(sScreen->display, &vendor, &device);
	const char* name = NULL;
	if (vendor == 0x1002)
		name = amd_card_name(device);
	else if (vendor == 0x8086)
		name = intel_card_name(device);
	if (name != NULL)
		strlcpy(info->name, name, sizeof(info->name));
	else if (vendor == 0x1002 || vendor == 0x8086)
		pci_card_name(vendor, device, info->name);
	strlcpy(info->chipset, r5_display_engine_name(sScreen->display),
		sizeof(info->chipset));
	strlcpy(info->serial_no, "None", sizeof(info->serial_no));
	return B_OK;
}


static sem_id
retrace_semaphore()
{
	return -1;
}


// #pragma mark - mode hooks


static uint32
mode_count()
{
	return sScreen->modeCount;
}


static status_t
list_modes(display_mode* modes)
{
	for (uint32 i = 0; i < sScreen->modeCount; i++)
		to_display_mode(sScreen->modes[i], &modes[i]);
	return B_OK;
}


static status_t
get_preferred_mode(display_mode* mode)
{
	to_display_mode(sScreen->modes[0], mode);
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
	status_t status = memcmp(found, &sScreen->shown.mode, sizeof(*found)) == 0
		? B_OK : show(*found);
	if (status == B_OK)
		to_display_mode(*found, mode);
	return status;
}


static status_t
get_mode(display_mode* mode)
{
	to_display_mode(sScreen->shown.mode, mode);
	return B_OK;
}


static status_t
get_frame_buffer(frame_buffer_config* config)
{
	config->frame_buffer = sScreen->bits;
	config->frame_buffer_dma = NULL;
	config->bytes_per_row = sScreen->shown.buffer.bytesPerRow;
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
	if (sScreen->main.edidSize < sizeof(edid1_raw))
		return B_ENTRY_NOT_FOUND;
	if (size < sizeof(edid1_info))
		return B_BUFFER_OVERFLOW;
	edid_decode((edid1_info*)info, (const edid1_raw*)sScreen->main.edid);
	*_version = EDID_VERSION_1;
	return B_OK;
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
		case B_ACCELERANT_RETRACE_SEMAPHORE:
			return (void*)retrace_semaphore;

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
		default:
			return NULL;
	}
}
