/*
 * Copyright 2001-2016 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus, superstippi@gmx.de
 *		DarkWyrm, bpmagic@columbus.rr.com
 *		Axel Dörfler, axeld@pinc-software.de
 *		Michael Lotz, mmlr@mlotz.ch
 *		John Scipione, jscipione@gmail.com
 */


//!	Accelerant based HWInterface implementation


#include "AccelerantHWInterface.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "GPUCopy.h"
#include "HDRScreen.h"
#include "compose_period.h"
#include <r5_monitor_key.h>
#include <OS.h>
#include <r5_display_outputs.h>
// SPDX-SnippetEnd

#include <new>

#include <dirent.h>
#include <edid.h>
#include <driver_settings.h>
#include <graphic_driver.h>
#include <image.h>
#include <safemode_defs.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <syscalls.h>
#include <syslog.h>
#include <unistd.h>

#include <Accelerant.h>
#include <Cursor.h>
#include <Directory.h>
#include <FindDirectory.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Locker.h>
#include <string.h>
#include "Compositor.h"
// SPDX-SnippetEnd
#include <Path.h>
#include <PathFinder.h>
#include <String.h>
#include <StringList.h>

#include "AccelerantBuffer.h"
#include "MallocBuffer.h"
#include "Overlay.h"
#include "RGBColor.h"
#include "ServerConfig.h"
#include "ServerCursor.h"
#include "ServerProtocol.h"
#include "SystemPalette.h"


using std::nothrow;


#ifdef DEBUG_DRIVER_MODULE
#	include <stdio.h>
#	define ATRACE(x) printf x
#else
#	define ATRACE(x) ;
#endif


const int32 kDefaultParamsCount = 64;


bool
operator==(const display_mode& a, const display_mode& b)
{
	return memcmp(&a, &b, sizeof(display_mode)) == 0;
}


bool
use_fail_safe_video_mode()
{
	char buffer[B_FILE_NAME_LENGTH];
	size_t size = sizeof(buffer);

	status_t status = _kern_get_safemode_option(
		B_SAFEMODE_FAIL_SAFE_VIDEO_MODE, buffer, &size);
	if (status == B_OK) {
		if (!strncasecmp(buffer, "true", size)
			|| !strncasecmp(buffer, "yes", size)
			|| !strncasecmp(buffer, "on", size)
			|| !strncasecmp(buffer, "enabled", size)) {
			return true;
		}
	}

	return false;
}


//	#pragma mark - AccelerantHWInterface


AccelerantHWInterface::AccelerantHWInterface()
	:
	HWInterface(),
	fCardFD(-1),
	fAccelerantImage(-1),
	fAccelerantHook(NULL),
	fEngineToken(NULL),
	fSyncToken(),

	// required hooks
	fAccGetModeCount(NULL),
	fAccGetModeList(NULL),
	fAccGetFrameBufferConfig(NULL),
	fAccSetDisplayMode(NULL),
	fAccGetDisplayMode(NULL),
	fAccGetPixelClockLimits(NULL),

	// optional accelerant hooks
	fAccGetTimingConstraints(NULL),
	fAccProposeDisplayMode(NULL),
	fAccSetCursorShape(NULL),
	fAccSetCursorBitmap(NULL),
	fAccMoveCursor(NULL),
	fAccShowCursor(NULL),

	// dpms hooks
	fAccDPMSCapabilities(NULL),
	fAccDPMSMode(NULL),
	fAccSetDPMSMode(NULL),

	// brightness hooks
	fAccSetBrightness(NULL),
	fAccGetBrightness(NULL),

	// overlay hooks
	fAccOverlayCount(NULL),
	fAccOverlaySupportedSpaces(NULL),
	fAccOverlaySupportedFeatures(NULL),
	fAccAllocateOverlayBuffer(NULL),
	fAccReleaseOverlayBuffer(NULL),
	fAccGetOverlayConstraints(NULL),
	fAccAllocateOverlay(NULL),
	fAccReleaseOverlay(NULL),
	fAccConfigureOverlay(NULL),

	fModeCount(0),
	fModeList(NULL),

	fBackBuffer(NULL),
	fFrontBuffer(new (nothrow) AccelerantBuffer()),

	fInitialModeSwitch(true),

	fRetraceSemaphore(-1),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fModeGuard(NULL),
	fComposeDrain(NULL),
	fComposeDrainCookie(NULL),
	fComposeDrainLock("compose drain"),
	fComposeDrainCalls(0),
	fBootPicture(NULL),
	fBootWidth(0),
	fBootHeight(0),
// SPDX-SnippetEnd

	fRectParams(new (nothrow) fill_rect_params[kDefaultParamsCount]),
	fRectParamsCount(kDefaultParamsCount),
	fBlitParams(new (nothrow) blit_params[kDefaultParamsCount]),
	fBlitParamsCount(kDefaultParamsCount)
{
	fDisplayMode.virtual_width = 0;
	fDisplayMode.virtual_height = 0;
	fDisplayMode.space = B_RGB32;

	// NOTE: I have no clue what I'm doing here.
	//fSyncToken.counter = 0;
	//fSyncToken.engine_id = 0;
	memset(&fSyncToken, 0, sizeof(sync_token));
}


AccelerantHWInterface::~AccelerantHWInterface()
{
	delete[] fRectParams;
	delete[] fBlitParams;

	delete[] fModeList;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	free(fBootPicture);
// SPDX-SnippetEnd
}


/*!	Opens the first available graphics device and initializes it.

	\return B_OK on success or an appropriate error message on failure.
*/
status_t
AccelerantHWInterface::Initialize()
{
	status_t ret = HWInterface::Initialize();

	if (!fRectParams || !fBlitParams)
		return B_NO_MEMORY;

	if (ret >= B_OK) {
		for (int32 i = 0; fCardFD != B_ENTRY_NOT_FOUND; i++) {
			fCardFD = _OpenGraphicsDevice(i);
			if (fCardFD < 0) {
				ATRACE(("Failed to open graphics device\n"));
				continue;
			}

			if (_OpenAccelerant(fCardFD) == B_OK)
				break;

			close(fCardFD);
			// _OpenAccelerant() failed, try to open next graphics card
		}

		return fCardFD >= 0 ? B_OK : fCardFD;
	}
	return ret;
}


/*!	Proceeds with a recursive scan, avoiding vesa and framebuffer devices.


	\return Whether a device path matching the \a deviceNumber is found.
*/
bool
AccelerantHWInterface::_RecursiveScan(const char* directory, int deviceNumber, int &count,
	char *_path)
{
	ATRACE(("_RecursiveScan directory: %s\n", directory));

	BEntry entry;
	BDirectory dir(directory);
	while (dir.GetNextEntry(&entry) == B_OK) {
		BPath path;
		entry.GetPath(&path);
		if (!strcmp(path.Path(), "/dev/graphics/vesa")
			|| !strcmp(path.Path(), "/dev/graphics/framebuffer")) {
			continue;
		}

		if (entry.IsDirectory()) {
			if (_RecursiveScan(path.Path(), deviceNumber, count, _path))
				return true;
		} else {
			if (count == deviceNumber) {
				strlcpy(_path, path.Path(), PATH_MAX);
				return true;
			}
			count++;
		}
	}
	return false;
}


/*!	Opens a graphics device for read-write access.

	The \a deviceNumber is relative to the number of graphics devices that can
	be opened. One represents the first card that can be opened (not necessarily
	the first one listed in the directory).

	Graphics drivers must be able to be opened more than once, so we really get
	the first working entry.

	\param deviceNumber Number identifying which graphics card to open
	       (1 for first card).

	\return The file descriptor of the opened graphics device.
*/
int
AccelerantHWInterface::_OpenGraphicsDevice(int deviceNumber)
{
	int device = -1;
	int count = 0;
	if (!use_fail_safe_video_mode()) {
		char path[PATH_MAX];
		if (_RecursiveScan("/dev/graphics/", deviceNumber, count, path))
			device = open(path, B_READ_WRITE | O_CLOEXEC);
	}

	// Open VESA or Framebuffer driver if we were not able to get a better one.
	if (device == -1 && count < deviceNumber) {
		device = open("/dev/graphics/vesa", B_READ_WRITE | O_CLOEXEC);
		if (device > 0) {
			// store the device, so that we can access the planar blitter
			fVGADevice = device;
		} else {
			device = open("/dev/graphics/framebuffer", B_READ_WRITE | O_CLOEXEC);
		}

		if (device < 0)
			return B_ENTRY_NOT_FOUND;
	}

	return device;
}


status_t
AccelerantHWInterface::_OpenAccelerant(int device)
{
	char signature[1024];
	if (ioctl(device, B_GET_ACCELERANT_SIGNATURE,
			&signature, sizeof(signature)) != B_OK) {
		return B_ERROR;
	}

	ATRACE(("accelerant signature is: %s\n", signature));

	fAccelerantImage = -1;

	BString leafPath("/accelerants/");
	leafPath << signature;
	BStringList addOnPaths;
	BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, leafPath.String(),
		addOnPaths);
	int32 count = addOnPaths.CountStrings();
	for (int32 i = 0; i < count; i++) {
		const char* path = addOnPaths.StringAt(i).String();
		struct stat accelerantStat;
		if (stat(path, &accelerantStat) != 0)
			continue;

		ATRACE(("accelerant path is: %s\n", path));

		fAccelerantImage = load_add_on(path);
		if (fAccelerantImage >= 0) {
			if (get_image_symbol(fAccelerantImage, B_ACCELERANT_ENTRY_POINT,
					B_SYMBOL_TYPE_ANY, (void**)(&fAccelerantHook)) != B_OK) {
				ATRACE(("unable to get B_ACCELERANT_ENTRY_POINT\n"));
				unload_add_on(fAccelerantImage);
				fAccelerantImage = -1;
				return B_ERROR;
			}

			init_accelerant initAccelerant;
			initAccelerant = (init_accelerant)fAccelerantHook(
				B_INIT_ACCELERANT, NULL);
			if (!initAccelerant || initAccelerant(device) != B_OK) {
				ATRACE(("InitAccelerant unsuccessful\n"));
				unload_add_on(fAccelerantImage);
				fAccelerantImage = -1;
				return B_ERROR;
			}

			break;
		}
	}

	if (fAccelerantImage < B_OK)
		return B_ERROR;

	if (_SetupDefaultHooks() != B_OK) {
		syslog(LOG_ERR, "Accelerant %s does not export the required hooks.\n",
			signature);

		uninit_accelerant uninitAccelerant = (uninit_accelerant)
			fAccelerantHook(B_UNINIT_ACCELERANT, NULL);
		if (uninitAccelerant != NULL)
			uninitAccelerant();

		unload_add_on(fAccelerantImage);
		return B_ERROR;
	}

	return B_OK;
}


status_t
AccelerantHWInterface::_SetupDefaultHooks()
{
	// required
	fAccGetModeCount
		= (accelerant_mode_count)fAccelerantHook(B_ACCELERANT_MODE_COUNT, NULL);
	fAccGetModeList = (get_mode_list)fAccelerantHook(B_GET_MODE_LIST, NULL);
	fAccGetFrameBufferConfig = (get_frame_buffer_config)fAccelerantHook(
		B_GET_FRAME_BUFFER_CONFIG, NULL);
	fAccSetDisplayMode
		= (set_display_mode)fAccelerantHook(B_SET_DISPLAY_MODE, NULL);
	fAccGetDisplayMode
		= (get_display_mode)fAccelerantHook(B_GET_DISPLAY_MODE, NULL);
	fAccGetPixelClockLimits = (get_pixel_clock_limits)fAccelerantHook(
		B_GET_PIXEL_CLOCK_LIMITS, NULL);

	if (!fAccGetFrameBufferConfig || !fAccGetModeCount || !fAccGetModeList
			|| !fAccSetDisplayMode || !fAccGetDisplayMode || !fAccGetPixelClockLimits) {
		return B_ERROR;
	}

	// optional
	fAccGetTimingConstraints = (get_timing_constraints)fAccelerantHook(
		B_GET_TIMING_CONSTRAINTS, NULL);
	fAccProposeDisplayMode = (propose_display_mode)fAccelerantHook(
		B_PROPOSE_DISPLAY_MODE, NULL);
	fAccGetPreferredDisplayMode = (get_preferred_display_mode)fAccelerantHook(
		B_GET_PREFERRED_DISPLAY_MODE, NULL);
	fAccGetMonitorInfo
		= (get_monitor_info)fAccelerantHook(B_GET_MONITOR_INFO, NULL);
	fAccGetEDIDInfo = (get_edid_info)fAccelerantHook(B_GET_EDID_INFO, NULL);

	// cursor
	fAccSetCursorShape
		= (set_cursor_shape)fAccelerantHook(B_SET_CURSOR_SHAPE, NULL);
	fAccSetCursorBitmap
		= (set_cursor_bitmap)fAccelerantHook(B_SET_CURSOR_BITMAP, NULL);
	fAccMoveCursor = (move_cursor)fAccelerantHook(B_MOVE_CURSOR, NULL);
	fAccShowCursor = (show_cursor)fAccelerantHook(B_SHOW_CURSOR, NULL);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fR5CursorPlaces = fAccelerantHook(R5_DISPLAY_CURSOR_PLACES, NULL);
// SPDX-SnippetEnd

	// dpms
	fAccDPMSCapabilities
		= (dpms_capabilities)fAccelerantHook(B_DPMS_CAPABILITIES, NULL);
	fAccDPMSMode = (dpms_mode)fAccelerantHook(B_DPMS_MODE, NULL);
	fAccSetDPMSMode = (set_dpms_mode)fAccelerantHook(B_SET_DPMS_MODE, NULL);

	// brightness
	fAccGetBrightness = (get_brightness)fAccelerantHook(B_GET_BRIGHTNESS, NULL);
	fAccSetBrightness = (set_brightness)fAccelerantHook(B_SET_BRIGHTNESS, NULL);

	return B_OK;
}


void
AccelerantHWInterface::_UpdateHooksAfterModeChange()
{
	// overlay
	fAccOverlayCount = (overlay_count)fAccelerantHook(B_OVERLAY_COUNT, NULL);
	fAccOverlaySupportedSpaces = (overlay_supported_spaces)fAccelerantHook(
		B_OVERLAY_SUPPORTED_SPACES, NULL);
	fAccOverlaySupportedFeatures = (overlay_supported_features)fAccelerantHook(
		B_OVERLAY_SUPPORTED_FEATURES, NULL);
	fAccAllocateOverlayBuffer = (allocate_overlay_buffer)fAccelerantHook(
		B_ALLOCATE_OVERLAY_BUFFER, NULL);
	fAccReleaseOverlayBuffer = (release_overlay_buffer)fAccelerantHook(
		B_RELEASE_OVERLAY_BUFFER, NULL);
	fAccGetOverlayConstraints = (get_overlay_constraints)fAccelerantHook(
		B_GET_OVERLAY_CONSTRAINTS, NULL);
	fAccAllocateOverlay
		= (allocate_overlay)fAccelerantHook(B_ALLOCATE_OVERLAY, NULL);
	fAccReleaseOverlay
		= (release_overlay)fAccelerantHook(B_RELEASE_OVERLAY, NULL);
	fAccConfigureOverlay
		= (configure_overlay)fAccelerantHook(B_CONFIGURE_OVERLAY, NULL);
}


status_t
AccelerantHWInterface::Shutdown()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	HDRScreen::Stop(this);
// SPDX-SnippetEnd
	if (fAccelerantHook != NULL) {
		uninit_accelerant uninitAccelerant
			= (uninit_accelerant)fAccelerantHook(B_UNINIT_ACCELERANT, NULL);
		if (uninitAccelerant != NULL)
			uninitAccelerant();

		fAccelerantHook = NULL;
	}

	if (fAccelerantImage >= 0) {
		unload_add_on(fAccelerantImage);
		fAccelerantImage = -1;
	}

	if (fCardFD >= 0) {
		close(fCardFD);
		fCardFD = -1;
	}

	return B_OK;
}


/*!	Finds the mode in the mode list that is closest to the mode specified.
	As long as the mode list is not empty, this method will always succeed.
*/
status_t
AccelerantHWInterface::_FindBestMode(const display_mode& compareMode,
	float compareAspectRatio, display_mode& modeFound, int32 *_diff) const
{
	int32 bestDiff = 0;
	int32 bestIndex = -1;
	for (int32 i = 0; i < fModeCount; i++) {
		display_mode& mode = fModeList[i];
		float aspectRatio = 0;

		if (compareAspectRatio != 0 && mode.timing.v_display != 0)
			aspectRatio = mode.timing.h_display / mode.timing.v_display;

		// compute some random equality score
		// TODO: check if these scores make sense
		int32 diff
			= 1000 * abs(mode.timing.h_display - compareMode.timing.h_display)
			+ 1000 * abs(mode.timing.v_display - compareMode.timing.v_display)
			+ abs(mode.timing.h_total * mode.timing.v_total
					- compareMode.timing.h_total * compareMode.timing.v_total)
				/ 100
			+ abs((int)(mode.timing.pixel_clock - compareMode.timing.pixel_clock))
				/ 100
			+ (int32)(500 * fabs(aspectRatio - compareAspectRatio))
			+ 100 * abs((int)(mode.space - compareMode.space));

		if (bestIndex == -1 || diff < bestDiff) {
			bestDiff = diff;
			bestIndex = i;
		}
	}

	if (bestIndex < 0)
		return B_ERROR;

	modeFound = fModeList[bestIndex];
	if (_diff != 0)
		*_diff = bestDiff;

	return B_OK;
}


/*!	This method is used for the initial mode set only - because that one
	should really not fail.

	Basically we try to set all modes as found in the mode list the driver
	returned, but we start with the one that best fits the originally
	desired mode.

	The mode list must have been retrieved already.
*/
status_t
AccelerantHWInterface::_SetFallbackMode(display_mode& newMode) const
{
	// At first, we search the closest display mode from the list of
	// supported modes - if that fails, we just take one

	if (_FindBestMode(newMode, 0, newMode) == B_OK
		&& fAccSetDisplayMode(&newMode) == B_OK) {
		return B_OK;
	}

	// That failed as well, this looks like a bug in the graphics
	// driver, but we have to try to be as forgiving as possible
	// here - just take the first mode that works!

	for (int32 i = 0; i < fModeCount; i++) {
		newMode = fModeList[i];
		if (fAccSetDisplayMode(&newMode) == B_OK)
			return B_OK;
	}

	// Well, we tried.
	return B_ERROR;
}


status_t
AccelerantHWInterface::SetMode(const display_mode& mode)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 review: after the frame that may use the old back buffer
	// Review after M11: published and cleared with release and acquire
	// (SetModeGuard), so this thread sees the whole locker.
	BLocker* guard = __atomic_load_n(&fModeGuard, __ATOMIC_ACQUIRE);
	if (guard != NULL)
		guard->Lock();
	struct GuardUnlock {
		BLocker* guard;
		~GuardUnlock()
		{
			if (guard != NULL)
				guard->Unlock();
		}
	} guardUnlock = { guard };
// SPDX-SnippetEnd
	AutoWriteLocker _(this);
	// TODO: There are places this function can fail,
	// maybe it needs to roll back changes in case of an
	// error.

	// prevent from doing the unnecessary
	if (fModeCount > 0 && fFrontBuffer.IsSet() && fDisplayMode == mode) {
		// TODO: better comparison of display modes
		return B_OK;
	}

	// some safety checks
	// TODO: more of those!
	if (!_IsValidMode(mode))
		return B_BAD_VALUE;

	if (!fFrontBuffer.IsSet())
		return B_NO_INIT;

	// just try to set the mode - we let the graphics driver
	// approve or deny the request, as it should know best

	display_mode newMode = mode;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// start splash: before the first switch changes the screen
	bool r5InitialSwitch = fInitialModeSwitch;
	if (r5InitialSwitch)
		_CopyBootPicture();
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #5434: the mode change may move the frame buffer. No compose runs
	// now (this write lock), the last one has finished (the drain), and
	// the scanout the GPU copy held is given back, so no GPU copy writes
	// the old pages.
	_DrainCompose();
	// a new mode begins with an ordinary picture
	HDRScreen::Stop(this);
	GPUCopy::FrameBufferGone();
// SPDX-SnippetEnd
	status_t status = B_ERROR;
	if (!use_fail_safe_video_mode() || !fInitialModeSwitch)
		status = fAccSetDisplayMode(&newMode);
	if (status != B_OK) {
		ATRACE(("setting display mode failed\n"));
		if (!fInitialModeSwitch)
			return status;

		if (fModeList == NULL) {
			status = _UpdateModeList();
			if (status != B_OK)
				return status;
		}

		// If this is the initial mode switch, we try a number of fallback
		// modes first, before we have to fail

		status = use_fail_safe_video_mode()
			? B_ERROR : _SetFallbackMode(newMode);
		if (status != B_OK) {
			// The driver doesn't allow us the mode switch - this usually
			// means we have a driver that doesn't allow mode switches at
			// all.
			// All we can do now is to ask the driver which mode we can
			// use - this is always necessary for VESA mode, for example.
			if (fAccGetDisplayMode(&newMode) != B_OK)
				return B_ERROR;

			// TODO: check if the mode returned is valid!
			if (!_IsValidMode(newMode))
				return B_BAD_DATA;

			// TODO: if the mode switch before fails as well, we must forbid
			//	any uses of this class!
			status = B_OK;
		}
	}

	fDisplayMode = newMode;
	fInitialModeSwitch = false;

	// update frontbuffer
	fFrontBuffer->SetDisplayMode(fDisplayMode);
	if (_UpdateFrameBufferConfig() != B_OK) {
		// TODO: if this fails, we're basically toasted - we need to handle this
		//	differently to crashing later on!
		return B_ERROR;
	}

	// Update the frame buffer used by the on-screen KDL
#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
	uint32 depth = (fFrameBufferConfig.bytes_per_row
		/ fFrontBuffer->Width()) << 3;
	if (fDisplayMode.space == B_RGB15)
		depth = 15;

	_kern_frame_buffer_update((addr_t)fFrameBufferConfig.frame_buffer,
		fFrontBuffer->Width(), fFrontBuffer->Height(),
		depth, fFrameBufferConfig.bytes_per_row);
#endif

	_UpdateHooksAfterModeChange();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// start splash: the switch cleared the screen (VESA in QEMU); the boot
	// picture is back at once, so nothing black shows until the compositor
	// draws it
	if (r5InitialSwitch)
		_ShowBootPicture();
// SPDX-SnippetEnd

	// update backbuffer if necessary
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	bool r5PitchChanged = fBackBuffer.IsSet()
		&& fFrontBuffer->BytesPerRow() != fBackBuffer->BytesPerRow();
	// Step 4: with more than one screen the back buffer is the desktop.
	uint32 r5BackWidth = fFrontBuffer->Width();
	uint32 r5BackHeight = fFrontBuffer->Height();
	if (R5CountOutputs() > 0) {
		r5BackWidth = max_c(r5BackWidth, (uint32)fR5DesktopWidth);
		r5BackHeight = max_c(r5BackHeight, (uint32)fR5DesktopHeight);
		r5PitchChanged = false;
	}
// SPDX-SnippetEnd
	if (!fBackBuffer.IsSet()
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		|| fBackBuffer->Width() != r5BackWidth
		|| fBackBuffer->Height() != r5BackHeight
// SPDX-SnippetEnd
		|| r5PitchChanged
		|| (fFrontBuffer->ColorSpace() == B_RGB32 && fBackBuffer.IsSet())) {
		// NOTE: backbuffer is always B_RGBA32, this simplifies the
		// drawing backend implementation tremendously for the time
		// being. The color space conversion is handled in CopyBackToFront()

		fBackBuffer.Unset();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// The GPU back buffer has the front buffer's size; a desktop of more
		// than one screen gets memory, or with gpu_multi_scanout (GPU
		// performance round 1, A3) a GPU buffer of its own pitch.
		RenderingBuffer* gpuBack = R5CountOutputs() > 0
			? (GPUCopy::MultiScanoutWanted() ? GPUCopy::BackBuffer(
				r5BackWidth, r5BackHeight, r5BackWidth * 4) : NULL)
			: GPUCopy::BackBuffer(fFrontBuffer->Width(),
				fFrontBuffer->Height(), fFrontBuffer->BytesPerRow());
		if (gpuBack != NULL)
			fBackBuffer.SetTo(gpuBack);
		else
			fBackBuffer.SetTo(new(nothrow) MallocBuffer(r5BackWidth,
				r5BackHeight));
// SPDX-SnippetEnd

		status = fBackBuffer.IsSet()
			? fBackBuffer->InitCheck() : B_NO_MEMORY;
		if (status < B_OK) {
			fBackBuffer.Unset();
			return status;
		}
		// clear out backbuffer, alpha is 255 this way
		memset(fBackBuffer->Bits(), 255, fBackBuffer->BitsLength());
	}

	// update color palette configuration if necessary
	if (fDisplayMode.space == B_CMAP8)
		_SetSystemPalette();
	else if (fDisplayMode.space == B_GRAY8)
		_SetGrayscalePalette();

	// notify all listeners about the mode change
	_NotifyFrameBufferChanged();

	return status;
}


void
AccelerantHWInterface::GetMode(display_mode* mode)
{
	if (mode && LockParallelAccess()) {
		*mode = fDisplayMode;
		UnlockParallelAccess();
	}
}


status_t
AccelerantHWInterface::_UpdateModeList()
{
	fModeCount = fAccGetModeCount();
	if (fModeCount <= 0)
		return B_ERROR;

	delete[] fModeList;
	fModeList = new(nothrow) display_mode[fModeCount];
	if (!fModeList)
		return B_NO_MEMORY;

	if (fAccGetModeList(fModeList) != B_OK) {
		ATRACE(("unable to get mode list\n"));
		return B_ERROR;
	}

	return B_OK;
}


status_t
AccelerantHWInterface::_UpdateFrameBufferConfig()
{
	if (fAccGetFrameBufferConfig(&fFrameBufferConfig) != B_OK) {
		ATRACE(("unable to get frame buffer config\n"));
		return B_ERROR;
	}

	fFrontBuffer->SetFrameBufferConfig(fFrameBufferConfig);

	return B_OK;
}


status_t
AccelerantHWInterface::GetDeviceInfo(accelerant_device_info* info)
{
	get_accelerant_device_info GetAccelerantDeviceInfo
		= (get_accelerant_device_info)fAccelerantHook(
			B_GET_ACCELERANT_DEVICE_INFO, NULL);
	if (!GetAccelerantDeviceInfo) {
		ATRACE(("No B_GET_ACCELERANT_DEVICE_INFO hook found\n"));
		return B_UNSUPPORTED;
	}

	return GetAccelerantDeviceInfo(info);
}


status_t
AccelerantHWInterface::GetModeList(display_mode** _modes, uint32* _count)
{
	AutoReadLocker _(this);

	if (_count == NULL || _modes == NULL)
		return B_BAD_VALUE;

	status_t status = B_OK;

	if (fModeList == NULL)
		status = _UpdateModeList();

	if (status >= B_OK) {
		*_modes = new(nothrow) display_mode[fModeCount];
		if (*_modes) {
			*_count = fModeCount;
			memcpy(*_modes, fModeList, sizeof(display_mode) * fModeCount);
		} else {
			*_count = 0;
			status = B_NO_MEMORY;
		}
	}
	return status;
}


status_t
AccelerantHWInterface::GetPixelClockLimits(display_mode *mode, uint32* _low,
	uint32* _high)
{
	if (mode == NULL || _low == NULL || _high == NULL)
		return B_BAD_VALUE;

	AutoReadLocker _(this);
	return fAccGetPixelClockLimits(mode, _low, _high);
}


status_t
AccelerantHWInterface::GetTimingConstraints(
	display_timing_constraints* constraints)
{
	if (constraints == NULL)
		return B_BAD_VALUE;

	AutoReadLocker _(this);

	if (fAccGetTimingConstraints)
		return fAccGetTimingConstraints(constraints);

	return B_UNSUPPORTED;
}


status_t
AccelerantHWInterface::ProposeMode(display_mode* candidate,
	const display_mode* _low, const display_mode* _high)
{
	if (candidate == NULL || _low == NULL || _high == NULL)
		return B_BAD_VALUE;

	AutoReadLocker _(this);

	if (fAccProposeDisplayMode == NULL)
		return B_UNSUPPORTED;

	// avoid const issues
	display_mode high, low;
	high = *_high;
	low = *_low;

	return fAccProposeDisplayMode(candidate, &low, &high);
}


status_t
AccelerantHWInterface::GetPreferredMode(display_mode* preferredMode)
{
	status_t status = B_NOT_SUPPORTED;

	if (fAccGetPreferredDisplayMode != NULL) {
		status = fAccGetPreferredDisplayMode(preferredMode);
		if (status == B_OK)
			return B_OK;
	}

	if (fAccGetEDIDInfo != NULL) {
		edid1_info info;
		uint32 version;
		status = fAccGetEDIDInfo(&info, sizeof(info), &version);
		if (status < B_OK)
			return status;
		if (version != EDID_VERSION_1)
			return B_NOT_SUPPORTED;

		if (fModeList == NULL) {
			status = _UpdateModeList();
			if (status != B_OK)
				return status;
		}

		status = B_NOT_SUPPORTED;
		display_mode bestMode;
		int32 bestDiff = INT_MAX;

		// find preferred mode from EDID info
		for (uint32 i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; ++i) {
			if (info.detailed_monitor[i].monitor_desc_type
					!= EDID1_IS_DETAILED_TIMING)
				continue;

			// construct basic mode and find it in the mode list
			const edid1_detailed_timing& timing
				= info.detailed_monitor[i].data.detailed_timing;
			if (timing.h_active < 640 || timing.v_active < 350)
				continue;

			float aspectRatio = 0.0f;
			if (timing.h_size > 0 && timing.v_size > 0)
				aspectRatio = 1.0f * timing.h_size / timing.v_size;

			display_mode modeFound;
			display_mode mode;

			mode.timing.pixel_clock = timing.pixel_clock * 10;
			mode.timing.h_display = timing.h_active;
			mode.timing.h_sync_start = timing.h_active + timing.h_sync_off;
			mode.timing.h_sync_end = mode.timing.h_sync_start
				+ timing.h_sync_width;
			mode.timing.h_total = timing.h_active + timing.h_blank;
			mode.timing.v_display = timing.v_active;
			mode.timing.v_sync_start = timing.v_active + timing.v_sync_off;
			mode.timing.v_sync_end = mode.timing.v_sync_start
				+ timing.v_sync_width;
			mode.timing.v_total = timing.v_active + timing.v_blank;

			mode.space = B_RGB32;
			mode.virtual_width = mode.timing.h_display;
			mode.virtual_height = mode.timing.v_display;

			// TODO: eventually ignore detailed modes for the preferred one
			// if there are more than one usable?
			int32 diff;
			if (_FindBestMode(mode, aspectRatio, modeFound, &diff) == B_OK) {
				status = B_OK;
				if (diff < bestDiff) {
					bestMode = modeFound;
					bestDiff = diff;
				}
			}
		}

		if (status == B_OK)
			*preferredMode = bestMode;
	}

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
int32
AccelerantHWInterface::R5BuiltIn() const
{
	r5_display_main_built_in_hook hook
		= (r5_display_main_built_in_hook)R5AccelerantHook(
			R5_DISPLAY_MAIN_BUILT_IN);
	return hook != NULL ? hook() : -1;
}


status_t
AccelerantHWInterface::R5GetHDR(r5_display_hdr_info* info) const
{
	r5_get_display_hdr_hook hook
		= (r5_get_display_hdr_hook)R5AccelerantHook(R5_GET_DISPLAY_HDR);
	return hook != NULL ? hook(R5_DISPLAY_MAIN_OUTPUT, info) : B_NOT_SUPPORTED;
}


//!	The same key as r5_screen_key() makes for this screen.
void
AccelerantHWInterface::R5MonitorKey(char* key, size_t size) const
{
	if (size == 0)
		return;
	key[0] = '\0';
	monitor_info info;
	if (const_cast<AccelerantHWInterface*>(this)->GetMonitorInfo(&info) == B_OK)
		r5_monitor_key(&info, key, size);
}


status_t
AccelerantHWInterface::R5StartHDR(float white, port_id desktop)
{
	if (!fFrontBuffer.IsSet() || (fDisplayMode.space != B_RGB32
			&& fDisplayMode.space != B_RGBA32))
		return B_NOT_SUPPORTED;
	HDRScreen::Setup setup = {};
	setup.output = R5_DISPLAY_MAIN_OUTPUT;
	setup.width = fFrontBuffer->Width();
	setup.height = fFrontBuffer->Height();
	setup.bytesPerRow = fFrontBuffer->BytesPerRow();
	setup.period = compose_period(fDisplayMode.timing.pixel_clock,
		fDisplayMode.timing.h_total, fDisplayMode.timing.v_total);
	setup.ordinary = R5_DISPLAY_FLIP_OWN;
	setup.setHDR = (r5_set_display_hdr_hook)R5AccelerantHook(R5_SET_DISPLAY_HDR);
	setup.setWhite = (r5_set_display_hdr_white_hook)R5AccelerantHook(
		R5_SET_DISPLAY_HDR_WHITE);
	setup.flip = (r5_display_flip_hook)R5AccelerantHook(R5_DISPLAY_FLIP);
	setup.flipPending = (r5_display_flip_pending_hook)R5AccelerantHook(
		R5_DISPLAY_FLIP_PENDING);
	if (!GPUCopy::ExportFront(setup.width, setup.height, setup.bytesPerRow,
			setup.source))
		return B_ERROR;
	return HDRScreen::Start(this, setup, white, desktop);
}
// SPDX-SnippetEnd


status_t
AccelerantHWInterface::GetMonitorInfo(monitor_info* info)
{
	status_t status = B_NOT_SUPPORTED;

	if (fAccGetMonitorInfo != NULL) {
		status = fAccGetMonitorInfo(info);
		if (status == B_OK)
			return B_OK;
	}

	if (fAccGetEDIDInfo == NULL)
		return status;

	edid1_info edid;
	uint32 version;
	status = fAccGetEDIDInfo(&edid, sizeof(edid), &version);
	if (status < B_OK)
		return status;
	if (version != EDID_VERSION_1)
		return B_NOT_SUPPORTED;

	memset(info, 0, sizeof(monitor_info));
	strlcpy(info->vendor, edid.vendor.manufacturer, sizeof(info->vendor));
	if (edid.vendor.serial != 0) {
		snprintf(info->serial_number, sizeof(info->serial_number), "%" B_PRIu32,
			edid.vendor.serial);
	}
	info->product_id = edid.vendor.prod_id;
	info->produced.week = edid.vendor.week;
	info->produced.year = edid.vendor.year;
	info->width = edid.display.h_size;
	info->height = edid.display.v_size;

	for (uint32 i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; ++i) {
		edid1_detailed_monitor *monitor = &edid.detailed_monitor[i];

		switch (monitor->monitor_desc_type) {
			case EDID1_SERIAL_NUMBER:
				strlcpy(info->serial_number, monitor->data.serial_number,
					sizeof(info->serial_number));
				break;

			case EDID1_MONITOR_NAME:
				// There can be several of these; in this case we'll just
				// overwrite the previous entries
				// TODO: we could append them as well
				strlcpy(info->name, monitor->data.monitor_name,
					sizeof(info->name));
				break;

			case EDID1_MONITOR_RANGES:
			{
				edid1_monitor_range& range = monitor->data.monitor_range;

				info->min_horizontal_frequency = range.min_h;
				info->max_horizontal_frequency = range.max_h;
				info->min_vertical_frequency = range.min_v;
				info->max_vertical_frequency = range.max_v;
				info->max_pixel_clock = range.max_clock * 10000;
				break;
			}

			case EDID1_IS_DETAILED_TIMING:
			{
				edid1_detailed_timing& timing = monitor->data.detailed_timing;
				info->width = timing.h_size / 10.0;
				info->height = timing.v_size / 10.0;
			}

			default:
				break;
		}
	}

	return B_OK;
}


sem_id
AccelerantHWInterface::RetraceSemaphore()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU performance round 1, C3: WaitForRetrace() asks every frame; once
	// the semaphore is known it is read without the write lock, which
	// MoveCursorTo() and the readers would otherwise wait for.
	sem_id known = atomic_get(&fRetraceSemaphore);
	if (known != -1)
		return known;
	// SPDX-SnippetEnd

	AutoWriteLocker _(this);

	if (fRetraceSemaphore != -1)
		return fRetraceSemaphore;

	accelerant_retrace_semaphore AccelerantRetraceSemaphore =
		(accelerant_retrace_semaphore)fAccelerantHook(
			B_ACCELERANT_RETRACE_SEMAPHORE, NULL);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	sem_id semaphore;
	if (!AccelerantRetraceSemaphore)
		semaphore = B_UNSUPPORTED;
	else
		semaphore = AccelerantRetraceSemaphore();
	atomic_set(&fRetraceSemaphore, semaphore);

	return semaphore;
	// SPDX-SnippetEnd
}


status_t
AccelerantHWInterface::WaitForRetrace(bigtime_t timeout)
{
	sem_id sem = RetraceSemaphore();
	if (sem < 0)
		return sem;

	return acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT, timeout);
}


status_t
AccelerantHWInterface::SetDPMSMode(uint32 state)
{
	AutoWriteLocker _(this);

	if (!fAccSetDPMSMode)
		return B_UNSUPPORTED;

	return fAccSetDPMSMode(state);
}


uint32
AccelerantHWInterface::DPMSMode()
{
	AutoReadLocker _(this);

	if (!fAccDPMSMode)
		return B_UNSUPPORTED;

	return fAccDPMSMode();
}


uint32
AccelerantHWInterface::DPMSCapabilities()
{
	AutoReadLocker _(this);

	if (!fAccDPMSCapabilities)
		return B_UNSUPPORTED;

	return fAccDPMSCapabilities();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Set once a brightness call failed or took too long. Desktop restores the
// stored brightness at every start, so a hook that hangs once must not be
// called again in this session (stick 74: 30 s per slider move, and a start
// that never got past the restore).
static int32 sBrightnessOff = 0;
static const bigtime_t kBrightnessSlow = 1000000;
// SPDX-SnippetEnd


status_t
AccelerantHWInterface::SetBrightness(float brightness)
{
	AutoReadLocker _(this);

	if (!fAccSetBrightness)
		return B_UNSUPPORTED;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (atomic_get(&sBrightnessOff) != 0)
		return B_UNSUPPORTED;

	// An accelerant that cannot report a brightness is not asked to set one.
	float current;
	if (!fAccGetBrightness || fAccGetBrightness(&current) != B_OK)
		return B_UNSUPPORTED;

	// The lowest brightness still gives light (#3939). A driver may switch the
	// light off at 0, and then nobody can find the way back up.
	static const float kLowestBrightness = 0.01f;
	if (brightness < kLowestBrightness)
		brightness = kLowestBrightness;
	if (current == brightness)
		return B_OK;

	bigtime_t start = system_time();
	status_t status = fAccSetBrightness(brightness);
	bigtime_t elapsed = system_time() - start;
	if ((status != B_OK && status != B_BAD_VALUE)
		|| elapsed > kBrightnessSlow) {
		atomic_set(&sBrightnessOff, 1);
		syslog(LOG_WARNING, "app_server: brightness off for this session "
			"(%s, %" B_PRIdBIGTIME " ms)\n", strerror(status),
			elapsed / 1000);
	}
	return status;
// SPDX-SnippetEnd
}


status_t
AccelerantHWInterface::GetBrightness(float* brightness)
{
	AutoReadLocker _(this);

	if (!fAccGetBrightness)
		return B_UNSUPPORTED;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (atomic_get(&sBrightnessOff) != 0)
		return B_UNSUPPORTED;
// SPDX-SnippetEnd

	return fAccGetBrightness(brightness);
}


status_t
AccelerantHWInterface::GetAccelerantPath(BString& string)
{
	image_info info;
	status_t status = get_image_info(fAccelerantImage, &info);
	if (status == B_OK)
		string = info.name;
	return status;
}


status_t
AccelerantHWInterface::GetDriverPath(BString& string)
{
	// TODO: this currently assumes that the accelerant's clone info
	//	is always the path name of its driver (that's the case for
	//	all of our drivers)
	char path[B_PATH_NAME_LENGTH];
	get_accelerant_clone_info getCloneInfo;
	getCloneInfo = (get_accelerant_clone_info)fAccelerantHook(
		B_GET_ACCELERANT_CLONE_INFO, NULL);

	if (getCloneInfo == NULL)
		return B_NOT_SUPPORTED;

	getCloneInfo((void*)path);
	string.SetTo(path);
	return B_OK;
}


// #pragma mark - overlays


overlay_token
AccelerantHWInterface::AcquireOverlayChannel()
{
	if (fAccAllocateOverlay == NULL
		|| fAccReleaseOverlay == NULL)
		return NULL;

	// The current display mode only matters at the time we're planning on
	// showing the overlay channel on screen - that's why we can't use
	// the B_OVERLAY_COUNT hook.
	// TODO: remove fAccOverlayCount if we're not going to need it at all.

	return fAccAllocateOverlay();
}


void
AccelerantHWInterface::ReleaseOverlayChannel(overlay_token token)
{
	if (token == NULL)
		return;

	fAccReleaseOverlay(token);
}


status_t
AccelerantHWInterface::GetOverlayRestrictions(const Overlay* overlay,
	overlay_restrictions* restrictions)
{
	if (overlay == NULL || restrictions == NULL)
		return B_BAD_VALUE;
	if (fAccGetOverlayConstraints == NULL)
		return B_NOT_SUPPORTED;

	overlay_constraints constraints;
	status_t status = fAccGetOverlayConstraints(&fDisplayMode,
		overlay->OverlayBuffer(), &constraints);
	if (status < B_OK)
		return status;

	memset(restrictions, 0, sizeof(overlay_restrictions));
	memcpy(&restrictions->source, &constraints.view, sizeof(overlay_limits));
	memcpy(&restrictions->destination, &constraints.window,
		sizeof(overlay_limits));
	restrictions->min_width_scale = constraints.h_scale.min;
	restrictions->max_width_scale = constraints.h_scale.max;
	restrictions->min_height_scale = constraints.v_scale.min;
	restrictions->max_height_scale = constraints.v_scale.max;

	return B_OK;
}


bool
AccelerantHWInterface::CheckOverlayRestrictions(int32 width, int32 height,
	color_space colorSpace)
{
	if (fAccOverlaySupportedSpaces == NULL
		|| fAccGetOverlayConstraints == NULL
		|| fAccAllocateOverlayBuffer == NULL
		|| fAccReleaseOverlayBuffer == NULL)
		return false;

	// Note: we can't really check the size of the overlay upfront - we
	// must assume fAccAllocateOverlayBuffer() will fail in that case.
	if (width < 0 || width > 65535 || height < 0 || height > 65535)
		return false;

	// check color space

	const uint32* spaces = fAccOverlaySupportedSpaces(&fDisplayMode);
	if (spaces == NULL)
		return false;

	for (int32 i = 0; spaces[i] != 0; i++) {
		if (spaces[i] == (uint32)colorSpace)
			return true;
	}

	return false;
}


const overlay_buffer*
AccelerantHWInterface::AllocateOverlayBuffer(int32 width, int32 height,
	color_space space)
{
	if (fAccAllocateOverlayBuffer == NULL)
		return NULL;

	return fAccAllocateOverlayBuffer(space, width, height);
}


void
AccelerantHWInterface::FreeOverlayBuffer(const overlay_buffer* buffer)
{
	if (buffer == NULL || fAccReleaseOverlayBuffer == NULL)
		return;

	fAccReleaseOverlayBuffer(buffer);
}


void
AccelerantHWInterface::ConfigureOverlay(Overlay* overlay)
{
	// TODO: this only needs to be done on mode changes!
	overlay->SetColorSpace(fDisplayMode.space);

	fAccConfigureOverlay(overlay->OverlayToken(), overlay->OverlayBuffer(),
		overlay->OverlayWindow(), overlay->OverlayView());
}


void
AccelerantHWInterface::HideOverlay(Overlay* overlay)
{
	fAccConfigureOverlay(overlay->OverlayToken(), overlay->OverlayBuffer(),
		NULL, NULL);
}


// #pragma mark - cursor


void
AccelerantHWInterface::SetCursor(ServerCursor* cursor)
{
	// cursor should never be NULL, but let us be safe!!
	if (cursor == NULL || LockExclusiveAccess() == false)
		return;

	bool cursorSet = false;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4: with more than one screen the hardware cursor needs an
	// accelerant that knows where each screen sits (#5609,
	// R5_DISPLAY_CURSOR_PLACES); otherwise the cursor is drawn in software
	// on every screen.
	bool r5HardwareAllowed = R5CountOutputs() == 0 || fR5CursorPlaced;
	// #5609: during a drag a bitmap hardware cursor shows the cursor with
	// the drag picture (fCursorAndDragBitmap, made by _AdoptDragBitmap()); a
	// cursor that is not the current one yet gets it after
	// HWInterface::SetCursor. An accelerant with only the BeOS shape
	// (intel_extreme) is not touched.
	ServerCursorReference r5Shown;
	if (fAccSetCursorBitmap != NULL && fFloatingOverlaysLock.Lock()) {
		if (fDragBitmap.IsSet() && fCursor.Get() == cursor
			&& fCursorAndDragBitmap.IsSet())
			r5Shown = fCursorAndDragBitmap;
		fFloatingOverlaysLock.Unlock();
	}
	if (r5Shown.IsSet()) {
		// The paths below would show the cursor without the picture. The
		// combined image has the drag bitmap's colour space, but its alpha
		// is always set (premultiplied, the cleared part 0): it is
		// B_RGBA32 even when the drag bitmap is B_RGB32.
		ServerCursor* image = r5Shown.Get();
		if (r5HardwareAllowed) {
			cursorSet = fAccSetCursorBitmap((uint16)image->Width(),
				(uint16)image->Height(), (uint16)image->GetHotSpot().x,
				(uint16)image->GetHotSpot().y, B_RGBA32,
				(uint16)image->BytesPerRow(), image->Bits()) == B_OK;
		}
		r5HardwareAllowed = false;
	}
// SPDX-SnippetEnd
	if (r5HardwareAllowed && fAccSetCursorBitmap != NULL) {
		// Bitmap cursor
		// TODO are x and y switched for this, too?
		uint16 xHotSpot = (uint16)cursor->GetHotSpot().x;
		uint16 yHotSpot = (uint16)cursor->GetHotSpot().y;

		uint16 width = (uint16)cursor->Width();
		uint16 height = (uint16)cursor->Height();

		// Time to talk to the accelerant!
		cursorSet = fAccSetCursorBitmap(width, height, xHotSpot,
			yHotSpot, cursor->ColorSpace(), (uint16)cursor->BytesPerRow(),
			cursor->Bits()) == B_OK;
	}

	if (r5HardwareAllowed && !cursorSet && cursor->CursorData() != NULL
		&& fAccSetCursorShape != NULL) {
		// BeOS BCursor, 16x16 monochrome
		uint8 size = cursor->CursorData()[0];
		// CursorData()[1] is color depth (always monochrome)
		// x and y are switched
		uint8 xHotSpot = cursor->CursorData()[3];
		uint8 yHotSpot = cursor->CursorData()[2];

		// Create pointers to the cursor and/xor bit arrays
		// for the BeOS BCursor there are two 32 byte, 16x16 bit arrays
		// in the first:  1 is black,  0 is white
		// in the second: 1 is opaque, 0 is transparent
		// 1st	2nd
		//  0	 0	 transparent
		//  0	 1	 white
		//  1	 0	 transparent
		//  1	 1	 black
		// for the HW cursor the first is ANDed and the second is XORed
		// AND	XOR
		//  0	 0	 white
		//  0	 1	 black
		//  1	 0	 transparent
		//  1	 1	 reverse
		// so, the first 32 bytes are the XOR mask
		const uint8* xorMask = cursor->CursorData() + 4;
		// the second 32 bytes *NOTed* are the AND mask
		// TODO maybe this should be NOTed when copied to the ServerCursor
		uint8 andMask[32];
		const uint8* transMask = cursor->CursorData() + 36;
		for (int32 i = 0; i < 32; i++)
			andMask[i] = ~transMask[i];

		// Time to talk to the accelerant!
		cursorSet = fAccSetCursorShape(size, size, xHotSpot,
			yHotSpot, andMask, xorMask) == B_OK;
	}

	if (cursorSet && !fHardwareCursorEnabled) {
		// we switched from SW to HW, so we need to erase the SW cursor
		if (fCursorVisible && fFloatingOverlaysLock.Lock()) {
			IntRect r = _CursorFrame();
			fCursorVisible = false;
				// so the Invalidate doesn't draw it again
			_RestoreCursorArea();
			Invalidate(r);
			fCursorVisible = true;
			fFloatingOverlaysLock.Unlock();
		}
		// and we need to update our position
		if (fAccMoveCursor != NULL)
			fAccMoveCursor((uint16)fCursorLocation.x,
				(uint16)fCursorLocation.y);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #5609: a drag picture too large for the hardware ends the hardware
	// cursor; the software cursor draws cursor and picture again.
	if (!cursorSet && fHardwareCursorEnabled && fFloatingOverlaysLock.Lock()) {
		fHardwareCursorEnabled = false;
		Invalidate(_CursorFrame());
		fFloatingOverlaysLock.Unlock();
	}
// SPDX-SnippetEnd
	if (fAccShowCursor != NULL)
		fAccShowCursor(cursorSet);

	UnlockExclusiveAccess();

	fHardwareCursorEnabled = cursorSet;

	HWInterface::SetCursor(cursor);
		// HWInterface claims ownership of cursor.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #5609: a new cursor during a drag: now with the drag picture
	if (cursorSet && !r5Shown.IsSet() && fAccSetCursorBitmap != NULL) {
		bool dragging = false;
		if (fFloatingOverlaysLock.Lock()) {
			// the same test as above, so the second call takes r5Shown
			dragging = fDragBitmap.IsSet() && fCursor.Get() == cursor
				&& fCursorAndDragBitmap.IsSet();
			fFloatingOverlaysLock.Unlock();
		}
		if (dragging)
			SetCursor(cursor);
	}
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
AccelerantHWInterface::SetDragBitmap(const ServerBitmap* bitmap,
	const BPoint& offsetFromCursor)
{
	HWInterface::SetDragBitmap(bitmap, offsetFromCursor);
	// #5609: the hardware cursor shows the drag picture too (or no longer)
	if (fAccSetCursorBitmap == NULL)
		return;
	ServerCursorReference cursor = Cursor();
	if (cursor.IsSet())
		SetCursor(cursor.Get());
}


/*!	#5609: tells the accelerant where the main screen and every further
	screen sit, so its hardware cursor shows on each. False when a screen
	has no accelerant output or the accelerant has no such hook; then the
	cursor is drawn in software as before. The caller holds the write lock.
*/
bool
AccelerantHWInterface::_R5PlaceCursor(const r5_output* outputs, int32 count)
{
	r5_display_cursor_places_hook hook
		= (r5_display_cursor_places_hook)fR5CursorPlaces;
	if (hook == NULL)
		return false;
	r5_display_cursor_place places[kR5MaxOutputs];
	uint32 placed = 0;
	for (int32 i = 0; i < count && i < kR5MaxOutputs; i++) {
		int32 head = outputs[i].iface != NULL
			? outputs[i].iface->R5HeadIndex() : -1;
		if (head < 0)
			return false;
		places[placed].index = (uint32)head;
		places[placed].left = outputs[i].left;
		places[placed].top = outputs[i].top;
		placed++;
	}
	// One screen draws at (0, 0) whatever its place was (_CopyToFront()).
	if (count == 0)
		return hook(0, 0, NULL, 0) == B_OK;
	return hook(fR5MainLeft, fR5MainTop, places, placed) == B_OK;
}
// SPDX-SnippetEnd


void
AccelerantHWInterface::SetCursorVisible(bool visible)
{
	HWInterface::SetCursorVisible(visible);

	if (fHardwareCursorEnabled && LockExclusiveAccess()) {
		if (fAccShowCursor != NULL)
				fAccShowCursor(visible);
		else
			fHardwareCursorEnabled = false;

		UnlockExclusiveAccess();
	}
}


void
AccelerantHWInterface::MoveCursorTo(float x, float y)
{
	HWInterface::MoveCursorTo(x, y);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M13 step 0: the input latency of the compositor's report
	Compositor::NoteInput();
// SPDX-SnippetEnd

	if (fHardwareCursorEnabled && LockExclusiveAccess()) {
		if (fAccMoveCursor != NULL)
				fAccMoveCursor((uint16)x, (uint16)y);
		else {
			fHardwareCursorEnabled = false;
			if (fAccShowCursor != NULL)
				fAccShowCursor(false);
		}

		UnlockExclusiveAccess();
	}
}


// #pragma mark - buffer access


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
AccelerantHWInterface::_DrainCompose() const
{
	// 6 Dec 2026 (audit 1.9, A1-4): the hook and the cookie as one pair,
	// and the call counted, so the compositor can wait for it before it
	// goes (WaitForComposeDrain())
	fComposeDrainLock.Lock();
	void (*hook)(void*) = fComposeDrain;
	void* cookie = fComposeDrainCookie;
	if (hook != NULL)
		atomic_add(&fComposeDrainCalls, 1);
	fComposeDrainLock.Unlock();
	if (hook == NULL)
		return;
	hook(cookie);
	atomic_add(&fComposeDrainCalls, -1);
}


void
AccelerantHWInterface::SetComposeDrain(void (*hook)(void*), void* cookie)
{
	fComposeDrainLock.Lock();
	fComposeDrain = hook;
	fComposeDrainCookie = cookie;
	fComposeDrainLock.Unlock();
}


/*!	6 Dec 2026 (audit 1.9, A1-4): after SetComposeDrain(NULL, NULL), and
	without the compositor's compose slot (a drain that runs waits for it):
	returns once no screen read is inside the old hook any more.
*/
void
AccelerantHWInterface::WaitForComposeDrain()
{
	while (atomic_get(&fComposeDrainCalls) > 0)
		snooze(1000);
}
// SPDX-SnippetEnd


RenderingBuffer*
AccelerantHWInterface::FrontBuffer() const
{
	_DrainCompose();
	return fFrontBuffer.Get();
}


RenderingBuffer*
AccelerantHWInterface::BackBuffer() const
{
	_DrainCompose();
	return fBackBuffer.Get();
}


bool
AccelerantHWInterface::IsDoubleBuffered() const
{
	return fBackBuffer.IsSet();
}


void
AccelerantHWInterface::_CopyBackToFront(/*const*/ BRegion& region)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 step 3b, decision 4: the compositor's Vulkan copy put this frame
	// on the front already; HWInterface::Invalidate draws the cursor.
	// Step 4: more than one screen; HWInterface splits the copy per screen.
	if (R5CountOutputs() > 0) {
		// GPU performance round 1, A3: the compositor's Vulkan copy put
		// this frame on every screen (gpu_multi_scanout); the cursor is
		// drawn by HWInterface::CopyBackToFront() after this.
		if (GPUCopy::FrontCurrent()) {
			_R5TellHDR(region);
			return;
		}
		_DrainCompose();
		HWInterface::_CopyBackToFront(region);
		return;
	}
	if (GPUCopy::FrontCurrent()) {
		_R5TellHDR(region);
		return;
	}
	_DrainCompose();
	clipping_rect bounds;
	if (GPUCopy::Copy(region, fBackBuffer.Get(), fFrontBuffer.Get(),
			&bounds)) {
		_R5TellHDR(bounds.left, bounds.top, bounds.right, bounds.bottom);
		if (bounds.left <= bounds.right && bounds.top <= bounds.bottom)
			_DrawCursor(IntRect(bounds.left, bounds.top, bounds.right,
				bounds.bottom));
		return;
	}
	if (GPUCopy::TookOff() && fFrontBuffer.Get() != NULL
		&& fFrontBuffer->Width() > 0 && fFrontBuffer->Height() > 0) {
		BRegion whole;
		whole.Set(BRect(0, 0, fFrontBuffer->Width() - 1,
			fFrontBuffer->Height() - 1));
		HWInterface::_CopyBackToFront(whole);
		return;
	}
	bigtime_t started = system_time();
	HWInterface::_CopyBackToFront(region);
	GPUCopy::NoteCpu(system_time() - started);
// SPDX-SnippetEnd
}


// #pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
AccelerantHWInterface::R5SetOutputs(const r5_output* outputs, int32 count,
	int32 desktopWidth, int32 desktopHeight)
{
	// The same order as SetMode: the compositor's slot, then this interface.
	BLocker* guard = __atomic_load_n(&fModeGuard, __ATOMIC_ACQUIRE);
	if (guard != NULL)
		guard->Lock();
	status_t status;
	{
		AutoWriteLocker _(this);
		if (count == 0 && R5CountOutputs() == 0) {
			if (guard != NULL)
				guard->Unlock();
			return B_OK;
		}
		status = HWInterface::R5SetOutputs(outputs, count, desktopWidth,
			desktopHeight);
		// #5609: the hardware cursor stays when the accelerant knows where
		// every screen sits; otherwise the cursor is drawn in software.
		fR5CursorPlaced = status == B_OK && _R5PlaceCursor(outputs, count);
		if (status == B_OK && fHardwareCursorEnabled && count > 0
			&& !fR5CursorPlaced) {
			if (fAccShowCursor != NULL)
				fAccShowCursor(false);
			fHardwareCursorEnabled = false;
		}
		uint32 width = fFrontBuffer.IsSet() ? fFrontBuffer->Width() : 0;
		uint32 height = fFrontBuffer.IsSet() ? fFrontBuffer->Height() : 0;
		if (count > 0) {
			width = max_c(width, (uint32)desktopWidth);
			height = max_c(height, (uint32)desktopHeight);
		}
		if (status == B_OK && fFrontBuffer.IsSet() && (!fBackBuffer.IsSet()
				|| fBackBuffer->Width() != width
				|| fBackBuffer->Height() != height)) {
			_DrainCompose();
			fBackBuffer.Unset();
			// A3: gpu_multi_scanout gives the desktop a GPU buffer too.
			RenderingBuffer* gpuBack = count > 0
				? (GPUCopy::MultiScanoutWanted()
					? GPUCopy::BackBuffer(width, height, width * 4) : NULL)
				: GPUCopy::BackBuffer(width, height,
					fFrontBuffer->BytesPerRow());
			if (gpuBack != NULL)
				fBackBuffer.SetTo(gpuBack);
			else
				fBackBuffer.SetTo(new(nothrow) MallocBuffer(width, height));
			if (!fBackBuffer.IsSet() || fBackBuffer->InitCheck() != B_OK) {
				// Without a buffer for the desktop, go back to one screen.
				fBackBuffer.Unset();
				HWInterface::R5SetOutputs(NULL, 0, 0, 0);
				// #5609: and the hardware cursor to the main screen alone
				fR5CursorPlaced = _R5PlaceCursor(NULL, 0);
				fBackBuffer.SetTo(new(nothrow) MallocBuffer(
					fFrontBuffer->Width(), fFrontBuffer->Height()));
				status = B_NO_MEMORY;
			}
			if (fBackBuffer.IsSet() && fBackBuffer->InitCheck() == B_OK)
				memset(fBackBuffer->Bits(), 255, fBackBuffer->BitsLength());
		}
		syslog(LOG_INFO, "app_server: multi_screen: %" B_PRId32 " more"
			" screen(s), desktop %" B_PRId32 "x%" B_PRId32 ", back buffer %"
			B_PRIu32 "x%" B_PRIu32 ": %s\n", count, desktopWidth, desktopHeight,
			fBackBuffer.IsSet() ? fBackBuffer->Width() : 0,
			fBackBuffer.IsSet() ? fBackBuffer->Height() : 0, strerror(status));
		_NotifyFrameBufferChanged();
	}
	if (guard != NULL)
		guard->Unlock();
	// #5609: back to the hardware cursor once every screen is placed
	if (fR5CursorPlaced && !fHardwareCursorEnabled
		&& fAccSetCursorBitmap != NULL) {
		ServerCursorReference cursor = Cursor();
		if (cursor.IsSet())
			SetCursor(cursor.Get());
	}
	return status;
}


bool
AccelerantHWInterface::SoftwareCursorFrame(clipping_rect* frame)
{
	if (!fFloatingOverlaysLock.Lock())
		return false;
	IntRect cursor = _CursorFrame();
	fFloatingOverlaysLock.Unlock();
	if (!cursor.IsValid())
		return false;
	frame->left = cursor.left;
	frame->top = cursor.top;
	frame->right = cursor.right;
	frame->bottom = cursor.bottom;
	return true;
}


/*!	The screen as the boot loader left it (the boot splash), before the
	first mode switch. Only a 32-bit screen; anything else has no picture.
*/
void
AccelerantHWInterface::_CopyBootPicture()
{
	display_mode current;
	frame_buffer_config config;
	if (fAccGetDisplayMode == NULL || fAccGetFrameBufferConfig == NULL
		|| fAccGetDisplayMode(&current) != B_OK
		|| fAccGetFrameBufferConfig(&config) != B_OK
		|| config.frame_buffer == NULL
		|| (current.space != B_RGB32 && current.space != B_RGBA32))
		return;
	int32 width = current.virtual_width;
	int32 height = current.virtual_height;
	if (width <= 0 || height <= 0
		|| config.bytes_per_row < (uint32)width * 4)
		return;
	uint32* bits = (uint32*)malloc((size_t)width * height * 4);
	if (bits == NULL)
		return;
	for (int32 y = 0; y < height; y++) {
		memcpy(bits + (size_t)y * width,
			(uint8*)config.frame_buffer + (size_t)y * config.bytes_per_row,
			(size_t)width * 4);
	}
	free(fBootPicture);
	fBootPicture = bits;
	fBootWidth = width;
	fBootHeight = height;
}


/*!	After the first mode switch: the boot picture on the new screen, on
	white and centred as the boot loader centres it.
*/
void
AccelerantHWInterface::_ShowBootPicture()
{
	if (fBootPicture == NULL || !fFrontBuffer.IsSet()
		|| fFrontBuffer->Bits() == NULL
		|| (fFrontBuffer->ColorSpace() != B_RGB32
			&& fFrontBuffer->ColorSpace() != B_RGBA32))
		return;
	int32 width = (int32)fFrontBuffer->Width();
	int32 height = (int32)fFrontBuffer->Height();
	uint32 bytesPerRow = fFrontBuffer->BytesPerRow();
	uint8* bits = (uint8*)fFrontBuffer->Bits();
	int32 offsetX = (width - fBootWidth) / 2;
	int32 offsetY = (height - fBootHeight) / 2;
	for (int32 y = 0; y < height; y++) {
		uint32* row = (uint32*)(bits + (size_t)y * bytesPerRow);
		int32 sourceY = y - offsetY;
		for (int32 x = 0; x < width; x++) {
			int32 sourceX = x - offsetX;
			if (sourceY >= 0 && sourceY < fBootHeight && sourceX >= 0
				&& sourceX < fBootWidth) {
				row[x] = fBootPicture[(size_t)sourceY * fBootWidth + sourceX];
			} else
				row[x] = 0xffffffff;
		}
	}
}


bool
AccelerantHWInterface::TakeBootPicture(uint32** _bits, int32* _width,
	int32* _height)
{
	AutoWriteLocker _(this);
	if (fBootPicture == NULL)
		return false;
	*_bits = fBootPicture;
	*_width = fBootWidth;
	*_height = fBootHeight;
	fBootPicture = NULL;
	return true;
}
// SPDX-SnippetEnd


void
AccelerantHWInterface::_DrawCursor(IntRect area) const
{
	if (!fHardwareCursorEnabled)
		HWInterface::_DrawCursor(area);
}


void
AccelerantHWInterface::_RegionToRectParams(/*const*/ BRegion* region,
	uint32* count) const
{
	*count = region->CountRects();
	// TODO: locking!!
	if (fRectParamsCount < *count) {
		fRectParamsCount = (*count / kDefaultParamsCount + 1)
			* kDefaultParamsCount;
		// NOTE: realloc() could be used instead...
		fill_rect_params* params
			= new (nothrow) fill_rect_params[fRectParamsCount];
		if (params) {
			delete[] fRectParams;
			fRectParams = params;
		} else {
			*count = fRectParamsCount;
		}
	}

	for (uint32 i = 0; i < *count; i++) {
		clipping_rect r = region->RectAtInt(i);
		fRectParams[i].left = (uint16)r.left;
		fRectParams[i].top = (uint16)r.top;
		fRectParams[i].right = (uint16)r.right;
		fRectParams[i].bottom = (uint16)r.bottom;
	}
}


uint32
AccelerantHWInterface::_NativeColor(const rgb_color& color) const
{
	// NOTE: This functions looks somehow suspicious to me.
	// It assumes that all graphics cards have the same native endianness, no?
	switch (fDisplayMode.space) {
		case B_CMAP8:
		case B_GRAY8:
			return RGBColor(color).GetColor8();

		case B_RGB15_BIG:
		case B_RGBA15_BIG:
		case B_RGB15_LITTLE:
		case B_RGBA15_LITTLE:
			return RGBColor(color).GetColor15();

		case B_RGB16_BIG:
		case B_RGB16_LITTLE:
			return RGBColor(color).GetColor16();

		case B_RGB32_BIG:
		case B_RGBA32_BIG:
		case B_RGB32_LITTLE:
		case B_RGBA32_LITTLE: {
			return (uint32)((color.alpha << 24) | (color.red << 16)
				| (color.green << 8) | color.blue);
		}
	}
	return 0;
}


void
AccelerantHWInterface::_SetSystemPalette()
{
	set_indexed_colors setIndexedColors = (set_indexed_colors)fAccelerantHook(
		B_SET_INDEXED_COLORS, NULL);
	if (setIndexedColors == NULL)
		return;

	const rgb_color* palette = SystemPalette();
	uint8 colors[3 * 256];
		// the color table is an array with 3 bytes per color
	uint32 j = 0;

	for (int32 i = 0; i < 256; i++) {
		colors[j++] = palette[i].red;
		colors[j++] = palette[i].green;
		colors[j++] = palette[i].blue;
	}

	setIndexedColors(256, 0, colors, 0);
}


void
AccelerantHWInterface::_SetGrayscalePalette()
{
	set_indexed_colors setIndexedColors = (set_indexed_colors)fAccelerantHook(
		B_SET_INDEXED_COLORS, NULL);
	if (setIndexedColors == NULL)
		return;

	uint8 colors[3 * 256];
		// the color table is an array with 3 bytes per color
	uint32 j = 0;

	if (fFrontBuffer->Width() > fFrontBuffer->BytesPerRow()) {
		// VGA 16 color grayscale planar mode
		for (int32 i = 0; i < 256; i++) {
			colors[j++] = (i & 0xf) * 17;
			colors[j++] = (i & 0xf) * 17;
			colors[j++] = (i & 0xf) * 17;
		}

		setIndexedColors(256, 0, colors, 0);
	} else {
		for (int32 i = 0; i < 256; i++) {
			colors[j++] = i;
			colors[j++] = i;
			colors[j++] = i;
		}

		setIndexedColors(256, 0, colors, 0);
	}
}
