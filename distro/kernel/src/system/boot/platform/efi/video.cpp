/*
 * Copyright 2016, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: the default mode is the display's preferred EDID mode, else the mode
// the firmware had set before the loader's console changed anything (as
// Linux and Windows Boot Manager do), instead of the largest mode the
// firmware offers. A firmware mode below 1024x768 is raised to the smallest
// mode of at least 1024x768. CHANGELOG.md, 7 Dec 2026.
// SPDX-SnippetEnd


#include "video.h"

#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd

#include <boot/kernel_args.h>
#include <boot/menu.h>
#include <boot/platform.h>
#include <boot/platform/generic/video.h>
#include <boot/stage2.h>
#include <boot/stdio.h>
#include <drivers/driver_settings.h>
#include <edid.h>
#include <util/list.h>

#include "efi_platform.h"
#include <efi/protocol/edid.h>
#include <efi/protocol/graphics-output.h>


//#define TRACE_VIDEO
#ifdef TRACE_VIDEO
#	define TRACE(x) dprintf x
#else
#	define TRACE(x) ;
#endif


struct video_mode {
	list_link	link;
	size_t		mode;
	size_t		width, height, bits_per_pixel, bytes_per_row;
};


static efi_guid sGraphicsOutputGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static efi_guid sEdidActiveGuid = EFI_EDID_ACTIVE_PROTOCOL_GUID;
static efi_graphics_output_protocol *sGraphicsOutput;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static efi_guid sEdidDiscoveredGuid = EFI_EDID_DISCOVERED_PROTOCOL_GUID;
static efi_guid sConsoleOutDeviceGuid = {0xd3b36f2c, 0xd551, 0x11d4,
	{0x9a, 0x46, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};
	// EFI_CONSOLE_OUT_DEVICE_GUID (UEFI specification)
static efi_handle sGraphicsOutputHandle;
static size_t sGraphicsOutputCount;

// The mode the firmware had set, remembered before console_init() changes
// the text mode (which can change the graphics mode too).
static bool sFirmwareModeKnown;
static bool sFirmwareModeBeforeConsole;
static uint32 sFirmwareMode;
static uint32 sFirmwareWidth;
static uint32 sFirmwareHeight;
static int sFirmwareDepth;

// The smallest mode the default choice accepts, either way round: the
// minimum the Windows UEFI GOP mode requirement asks of firmware, and the
// BIOS loader's default width (bios_ia32/video.cpp, kPreferredWidth).
static const uint32 kMinimumLongSide = 1024;
static const uint32 kMinimumShortSide = 768;
// SPDX-SnippetEnd
static size_t sGraphicsMode;
static struct list sModeList;
static uint32 sModeCount;
static bool sModeChosen;
static bool sSettingsLoaded;


static int
compare_video_modes(video_mode *a, video_mode *b)
{
	int compare = a->width - b->width;
	if (compare != 0)
		return compare;

	compare = a->height - b->height;
	if (compare != 0)
		return compare;

	return a->bits_per_pixel - b->bits_per_pixel;
}


static void
add_video_mode(video_mode *videoMode)
{
	video_mode *mode = NULL;
	while ((mode = (video_mode*)list_get_next_item(&sModeList, mode))
			!= NULL) {
		int compare = compare_video_modes(videoMode, mode);
		if (compare == 0) {
			// mode already exists
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Keep the firmware's own number for this size, so the mode it
			// set is found and not set again.
			if (sFirmwareModeKnown && videoMode->mode == sFirmwareMode) {
				mode->mode = videoMode->mode;
				mode->bytes_per_row = videoMode->bytes_per_row;
			}
			free(videoMode);
// SPDX-SnippetEnd
			return;
		}

		if (compare > 0)
			break;
	}

	list_insert_item_before(&sModeList, mode, videoMode);
	sModeCount++;
}


static video_mode*
closest_video_mode(uint32 width, uint32 height, uint32 depth)
{
	video_mode *bestMode = NULL;
	int64 bestDiff = 0;

	video_mode *mode = NULL;
	while ((mode = (video_mode*)list_get_next_item(&sModeList, mode)) != NULL) {
		if (mode->width > width) {
			// Only choose modes with a width less or equal than the searched
			// one; or else it might well be that the monitor cannot keep up.
			continue;
		}

		int64 diff = 2 * abs((int64)mode->width - width)
			+ abs((int64)mode->height - height)
			+ abs((int64)mode->bits_per_pixel - depth);

		if (bestMode == NULL || bestDiff > diff) {
			bestMode = mode;
			bestDiff = diff;
		}
	}

	return bestMode;
}


static void
get_mode_from_settings(void)
{
	if (sSettingsLoaded)
		return;

	void *handle = load_driver_settings("vesa");
	if (handle == NULL)
		return;

	const driver_settings *settings = get_driver_settings(handle);
	if (settings == NULL)
		goto out;

	sSettingsLoaded = true;

	for (int32 i = 0; i < settings->parameter_count; i++) {
		driver_parameter &parameter = settings->parameters[i];

		if (parameter.value_count < 3 || strcmp(parameter.name, "mode") != 0) continue;
		uint32 width = strtoul(parameter.values[0], NULL, 0);
		uint32 height = strtoul(parameter.values[1], NULL, 0);
		uint32 depth = strtoul(parameter.values[2], NULL, 0);

		// search mode that fits
		video_mode *mode = closest_video_mode(width, height, depth);
		if (mode != NULL) {
			sGraphicsMode = mode->mode;
			break;
		}
	}

out:
	unload_driver_settings(handle);
}


static int
depth_from_mode_info(efi_graphics_output_mode_information* info)
{
	if (info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
		return 32;
	} else if (info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor) {
		// seen this in the wild, but acts like RGB, go figure...
		return 32;
	} else if (info->PixelFormat == PixelBitMask
		&& info->PixelInformation.RedMask == 0x3FF00000
		&& info->PixelInformation.GreenMask == 0x000FFC00
		&& info->PixelInformation.BlueMask == 0x000003FF
		&& info->PixelInformation.ReservedMask == 0xC0000000) {
		return 30;
	} else if (info->PixelFormat == PixelBitMask
		&& info->PixelInformation.RedMask == 0xFF0000
		&& info->PixelInformation.GreenMask == 0x00FF00
		&& info->PixelInformation.BlueMask == 0x0000FF
		&& info->PixelInformation.ReservedMask == 0) {
		return 24;
	} else if (info->PixelFormat == PixelBitMask
		&& info->PixelInformation.RedMask == 0xF800
		&& info->PixelInformation.GreenMask == 0x07E0
		&& info->PixelInformation.BlueMask == 0x001F
		&& info->PixelInformation.ReservedMask == 0) {
		return 16;
	}

	return -1;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Finds the graphics output to use, like Linux's find_gop()
	(drivers/firmware/efi/libstub/gop.c): the first GOP whose current mode has
	a frame buffer, preferring one that is also a console output device. With
	the UEFI console splitter there can be GOPs that are not real hardware.
	Falls back to LocateProtocol(), the old choice, if no handle qualifies.
	\a _count is the number of GOPs with a frame buffer.
*/
static efi_graphics_output_protocol*
find_graphics_output(efi_handle* _handle, size_t* _count)
{
	*_handle = NULL;
	*_count = 0;

	efi_graphics_output_protocol* first = NULL;
	efi_handle firstHandle = NULL;
	bool firstIsConsole = false;
	efi_handle* handles = NULL;
	size_t count = 0;
	if (kBootServices->LocateHandleBuffer(ByProtocol, &sGraphicsOutputGuid,
			NULL, &count, &handles) == EFI_SUCCESS && handles != NULL) {
		for (size_t i = 0; i < count; i++) {
			efi_graphics_output_protocol* output = NULL;
			if (kBootServices->HandleProtocol(handles[i], &sGraphicsOutputGuid,
					(void**)&output) != EFI_SUCCESS || output == NULL
				|| output->Mode == NULL || output->Mode->Info == NULL) {
				continue;
			}

			efi_graphics_pixel_format format = output->Mode->Info->PixelFormat;
			if (format == PixelBltOnly || format >= PixelFormatMax)
				continue;

			(*_count)++;
			if (firstIsConsole)
				continue;

			void* consoleOut = NULL;
			if (kBootServices->HandleProtocol(handles[i],
					&sConsoleOutDeviceGuid, &consoleOut) == EFI_SUCCESS) {
				first = output;
				firstHandle = handles[i];
				firstIsConsole = true;
			} else if (first == NULL) {
				first = output;
				firstHandle = handles[i];
			}
		}
		kBootServices->FreePool(handles);
	}

	if (first != NULL) {
		*_handle = firstHandle;
		return first;
	}

	efi_graphics_output_protocol* output = NULL;
	if (kBootServices->LocateProtocol(&sGraphicsOutputGuid, NULL,
			(void**)&output) != EFI_SUCCESS)
		return NULL;
	return output;
}


/*!	Remembers the graphics output and the mode the firmware set. console_init()
	calls this before it sets the text mode, which some firmware does by
	changing the graphics mode; platform_init_video() calls it otherwise.
*/
void
r5_efi_video_remember_firmware_mode(bool beforeConsole)
{
	if (sFirmwareModeKnown)
		return;

	sGraphicsOutput = find_graphics_output(&sGraphicsOutputHandle,
		&sGraphicsOutputCount);
	if (sGraphicsOutput == NULL || sGraphicsOutput->Mode == NULL
		|| sGraphicsOutput->Mode->Info == NULL)
		return;

	efi_graphics_output_mode_information* info = sGraphicsOutput->Mode->Info;
	sFirmwareMode = sGraphicsOutput->Mode->Mode;
	sFirmwareWidth = info->HorizontalResolution;
	sFirmwareHeight = info->VerticalResolution;
	sFirmwareDepth = depth_from_mode_info(info);
	sFirmwareModeBeforeConsole = beforeConsole;
	sFirmwareModeKnown = true;
}


//! A whole EDID base block: the header and the checksum, like Linux's
//! drm_edid_block_valid() (drivers/gpu/drm/drm_edid.c).
static bool
decode_edid(efi_edid_protocol* protocol, edid1_info* info)
{
	static const uint8 kHeader[8] = {0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
		0x00};

	if (protocol == NULL || protocol->Edid == NULL
		|| protocol->SizeOfEdid < sizeof(edid1_raw)
		|| memcmp(protocol->Edid, kHeader, sizeof(kHeader)) != 0)
		return false;

	uint8 sum = 0;
	for (size_t i = 0; i < sizeof(edid1_raw); i++)
		sum += protocol->Edid[i];
	if (sum != 0)
		return false;

	edid_decode(info, (edid1_raw*)protocol->Edid);
	return true;
}


/*!	Reads the EDID of the display on \a handle: EDID Active, else EDID
	Discovered (UEFI specification, EFI_EDID_ACTIVE_PROTOCOL). If the handle
	has neither, takes the first EDID Active in the system, as the loader did
	before; \a _ofOutput is then false, since it can be another display's.
*/
static bool
read_edid(efi_handle handle, edid1_info* info, bool* _ofOutput)
{
	*_ofOutput = false;

	efi_edid_protocol* protocol = NULL;
	if (handle != NULL) {
		if (kBootServices->HandleProtocol(handle, &sEdidActiveGuid,
				(void**)&protocol) == EFI_SUCCESS
			&& decode_edid(protocol, info)) {
			*_ofOutput = true;
			return true;
		}

		protocol = NULL;
		if (kBootServices->HandleProtocol(handle, &sEdidDiscoveredGuid,
				(void**)&protocol) == EFI_SUCCESS
			&& decode_edid(protocol, info)) {
			*_ofOutput = true;
			return true;
		}
	}

	protocol = NULL;
	return kBootServices->LocateProtocol(&sEdidActiveGuid, NULL,
			(void**)&protocol) == EFI_SUCCESS
		&& decode_edid(protocol, info);
}


//! At least 1024x768, either way round (a portrait panel is 800x1280).
static bool
is_usable_size(uint32 width, uint32 height)
{
	return max_c(width, height) >= kMinimumLongSide
		&& min_c(width, height) >= kMinimumShortSide;
}


//! The mode with this size and the most bits per pixel (\a depth 0), or
//! with exactly \a depth bits per pixel, or NULL.
static video_mode*
find_video_mode(uint32 width, uint32 height, int depth)
{
	// sModeList is sorted largest first, and the most bits per pixel first
	// for one size.
	video_mode* mode = NULL;
	while ((mode = (video_mode*)list_get_next_item(&sModeList, mode)) != NULL) {
		if (mode->width == width && mode->height == height
			&& (depth == 0 || mode->bits_per_pixel == (size_t)depth))
			return mode;
	}
	return NULL;
}


//! The firmware's mode in the list: by its number, else by its size and
//! pixel format (the list keeps one mode of each size and depth).
static video_mode*
find_firmware_mode()
{
	if (!sFirmwareModeKnown)
		return NULL;

	video_mode* mode = NULL;
	while ((mode = (video_mode*)list_get_next_item(&sModeList, mode)) != NULL) {
		if (mode->mode == sFirmwareMode)
			return mode;
	}

	if (sFirmwareDepth <= 0)
		return NULL;
	return find_video_mode(sFirmwareWidth, sFirmwareHeight, sFirmwareDepth);
}


/*!	The smallest usable mode, if \a aspectWidth is not 0 only one with the
	aspect ratio \a aspectWidth : \a aspectHeight (within 2%).
*/
static video_mode*
smallest_usable_mode(uint32 aspectWidth, uint32 aspectHeight)
{
	video_mode* best = NULL;
	video_mode* mode = NULL;
	while ((mode = (video_mode*)list_get_next_item(&sModeList, mode)) != NULL) {
		if (!is_usable_size(mode->width, mode->height))
			continue;

		if (aspectWidth != 0 && aspectHeight != 0) {
			int64 a = (int64)mode->width * aspectHeight;
			int64 b = (int64)mode->height * aspectWidth;
			int64 difference = a > b ? a - b : b - a;
			if (difference * 50 > a)
				continue;
		}

		// The list is largest first, so a later mode of the same area has
		// fewer bits per pixel: keep the earlier one.
		if (best == NULL
			|| (uint64)mode->width * mode->height
				< (uint64)best->width * best->height)
			best = mode;
	}
	return best;
}


/*!	The default mode, in this order:
	1. The display's preferred timing (the first EDID detailed timing the
	   firmware offers), its native resolution. Windows asks firmware for this
	   mode (UEFI GOP mode test), and the BIOS loader picks it the same way
	   (bios_ia32/video.cpp, find_edid_mode()).
	2. The mode the firmware had set, like the Linux EFI stub without a
	   video= argument (gop.c, choose_mode(): cur_mode) and Windows Boot
	   Manager without "highestmode".
	3. If that mode is below 1024x768 or has no frame buffer: the smallest mode
	   of at least 1024x768, with the display's aspect ratio when the EDID
	   gives one. 1024x768 is the minimum of the Windows UEFI GOP requirement.
	4. The firmware's mode after all, else the largest mode.
*/
static video_mode*
choose_default_mode(const edid1_info* edid, const char** _reason)
{
	uint32 aspectWidth = 0;
	uint32 aspectHeight = 0;
	if (edid != NULL) {
		for (int32 i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; i++) {
			const edid1_detailed_monitor& monitor = edid->detailed_monitor[i];
			if (monitor.monitor_desc_type != EDID1_IS_DETAILED_TIMING)
				continue;

			uint32 width = monitor.data.detailed_timing.h_active;
			uint32 height = monitor.data.detailed_timing.v_active;
			if (aspectWidth == 0) {
				aspectWidth = width;
				aspectHeight = height;
			}

			video_mode* mode = find_video_mode(width, height, 0);
			if (mode != NULL) {
				*_reason = "display's preferred mode (EDID)";
				return mode;
			}
		}
	}

	video_mode* current = find_firmware_mode();
	if (current != NULL && is_usable_size(current->width, current->height)) {
		*_reason = "firmware's mode";
		return current;
	}

	video_mode* mode = smallest_usable_mode(aspectWidth, aspectHeight);
	if (mode == NULL && aspectWidth != 0)
		mode = smallest_usable_mode(0, 0);
	if (mode != NULL) {
		*_reason = "smallest mode of at least 1024x768";
		return mode;
	}

	if (current != NULL) {
		*_reason = "firmware's mode (no larger mode)";
		return current;
	}

	*_reason = "largest mode";
	return (video_mode*)list_get_first_item(&sModeList);
}
// SPDX-SnippetEnd


extern "C" status_t
platform_init_video(void)
{
	list_init(&sModeList);

	// we don't support VESA modes
	gKernelArgs.vesa_modes = NULL;
	gKernelArgs.vesa_modes_size = 0;

	gKernelArgs.edid_info = NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_efi_video_remember_firmware_mode(false);
	if (sGraphicsOutput == NULL || sGraphicsOutput->Mode == NULL) {
// SPDX-SnippetEnd
		dprintf("GOP protocol not found\n");
		gKernelArgs.frame_buffer.enabled = false;
		sGraphicsOutput = NULL;
		return B_ERROR;
	}

	TRACE(("looking for best graphics mode...\n"));
	for (size_t mode = 0; mode < sGraphicsOutput->Mode->MaxMode; ++mode) {
		efi_graphics_output_mode_information *info = NULL;
		size_t size;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (sGraphicsOutput->QueryMode(sGraphicsOutput, mode, &size, &info)
				!= EFI_SUCCESS || info == NULL)
			continue;
// SPDX-SnippetEnd
		TRACE(("  mode: %lu\n", mode));
		TRACE(("  width: %u\n", info->HorizontalResolution));
		TRACE(("  height: %u\n", info->VerticalResolution));

		int depth = depth_from_mode_info(info);
		if (depth == -1) {
			TRACE(("  pixel format: %x unsupported\n",
				info->PixelFormat));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			kBootServices->FreePool(info);
// SPDX-SnippetEnd
			continue;
		}
		TRACE(("  depth: %lu\n", depth));

		video_mode *videoMode = (video_mode*)malloc(sizeof(struct video_mode));
		if (videoMode != NULL) {
			videoMode->mode = mode;
			videoMode->width = info->HorizontalResolution;
			videoMode->height = info->VerticalResolution;
			videoMode->bits_per_pixel = depth;
			videoMode->bytes_per_row = info->PixelsPerScanLine * ((depth + 7) / 8);
			add_video_mode(videoMode);
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		kBootServices->FreePool(info);
// SPDX-SnippetEnd
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (list_get_first_item(&sModeList) == NULL) {
// SPDX-SnippetEnd
		sGraphicsOutput = NULL;
		gKernelArgs.frame_buffer.enabled = false;
		return B_ERROR;
	}

	gKernelArgs.frame_buffer.enabled = true;
	sModeChosen = false;
	sSettingsLoaded = false;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The EDID goes to the kernel as before. It chooses the mode only when it
	// is this output's, or when there is no other output it could be from.
	// The kernel_args block is taken only for a valid EDID, so nothing has
	// to be given back (kernel_args_free() frees only the last block).
	const edid1_info* choiceEdid = NULL;
	static edid1_info sEdid;
	bool ofOutput = false;
	if (read_edid(sGraphicsOutputHandle, &sEdid, &ofOutput)) {
		edid1_info* edidInfo
			= (edid1_info*)kernel_args_malloc(sizeof(edid1_info));
		if (edidInfo != NULL) {
			memcpy(edidInfo, &sEdid, sizeof(edid1_info));
			gKernelArgs.edid_info = edidInfo;
		}
		if (ofOutput || sGraphicsOutputHandle == NULL
			|| sGraphicsOutputCount <= 1)
			choiceEdid = &sEdid;
	}

	const char* reason = "";
	video_mode* mode = choose_default_mode(choiceEdid, &reason);
	sGraphicsMode = mode->mode;
	dprintf("video: default %lux%lu %lu bit, %s (firmware mode %u%s, "
		"%lu outputs, EDID %s)\n", mode->width, mode->height,
		mode->bits_per_pixel, reason, sFirmwareMode,
		sFirmwareModeBeforeConsole ? " before the console" : "",
		sGraphicsOutputCount, gKernelArgs.edid_info == NULL ? "none"
			: choiceEdid != NULL ? "used" : "not this output's");
// SPDX-SnippetEnd

	return B_OK;
}


extern "C" void
platform_switch_to_logo(void)
{
	if (sGraphicsOutput == NULL || !gKernelArgs.frame_buffer.enabled)
		return;

	if (!sModeChosen)
		get_mode_from_settings();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Like Linux's set_mode() (gop.c): leave the mode alone when it is already
	// the one chosen, and keep the current one when the change fails.
	if (sGraphicsMode != sGraphicsOutput->Mode->Mode) {
		efi_status status = sGraphicsOutput->SetMode(sGraphicsOutput,
			sGraphicsMode);
		if (status != EFI_SUCCESS) {
			dprintf("video: SetMode(%lu) failed (0x%lx), keeping mode %u\n",
				sGraphicsMode, (unsigned long)status,
				sGraphicsOutput->Mode->Mode);
		}
	}
// SPDX-SnippetEnd
	gKernelArgs.frame_buffer.physical_buffer.start =
		sGraphicsOutput->Mode->FrameBufferBase;
	gKernelArgs.frame_buffer.physical_buffer.size =
		sGraphicsOutput->Mode->FrameBufferSize;
	gKernelArgs.frame_buffer.width = sGraphicsOutput->Mode->Info->HorizontalResolution;
	gKernelArgs.frame_buffer.height = sGraphicsOutput->Mode->Info->VerticalResolution;
	int depth = depth_from_mode_info(sGraphicsOutput->Mode->Info);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (depth < 0) {
		gKernelArgs.frame_buffer.enabled = false;
		return;
	}
// SPDX-SnippetEnd
	gKernelArgs.frame_buffer.depth = depth;
	gKernelArgs.frame_buffer.bytes_per_row = sGraphicsOutput->Mode->Info->PixelsPerScanLine
			* ((depth + 7) / 8);

	video_display_splash(gKernelArgs.frame_buffer.physical_buffer.start);
}


bool
video_mode_hook(Menu *menu, MenuItem *item)
{
	Menu* submenu = item->Submenu();
	MenuItem* subitem = submenu->FindMarked();
	if (subitem != NULL) {
		sGraphicsMode = (size_t)subitem->Data();
		sModeChosen = true;
	}

	return true;
}


Menu*
video_mode_menu()
{
	Menu *menu = new(std::nothrow)Menu(CHOICE_MENU, "Select Video Mode");
	MenuItem *item;

	video_mode *mode = NULL;
	while ((mode = (video_mode*)list_get_next_item(&sModeList, mode)) != NULL) {
		char label[64];
		snprintf(label, sizeof(label), "%lux%lu %lu bit", mode->width,
			mode->height, mode->bits_per_pixel);

		menu->AddItem(item = new (std::nothrow)MenuItem(label));
		item->SetData((const void*)mode->mode);
		if (mode->mode == sGraphicsMode) {
			item->SetMarked(true);
			item->Select(true);
		}
	}

	menu->AddSeparatorItem();
	menu->AddItem(item = new(std::nothrow)MenuItem("Return to main menu"));
	item->SetType(MENU_ITEM_NO_CHOICE);

	return menu;
}


extern "C" void
platform_blit4(addr_t frameBuffer, const uint8 *data,
	uint16 width, uint16 height, uint16 imageWidth,
	uint16 left, uint16 top)
{
	panic("platform_blit4 unsupported");
	return;
}


extern "C" void
platform_set_palette(const uint8 *palette)
{
	panic("platform_set_palette unsupported");
	return;
}
