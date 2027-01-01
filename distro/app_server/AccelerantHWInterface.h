/*
 * Copyright 2005-2016, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus <superstippi@gmx.de>
 *		Axel Dörfler, axeld@pinc-software.de
 *		Michael Lotz <mmlr@mlotz.ch>
 */
#ifndef ACCELERANT_HW_INTERFACE_H
#define ACCELERANT_HW_INTERFACE_H


#include "HWInterface.h"

#include <AutoDeleter.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Locker.h>
// SPDX-SnippetEnd
#include <image.h>
#include <video_overlay.h>


class AccelerantBuffer;
class BLocker;
class RenderingBuffer;


class AccelerantHWInterface : public HWInterface {
public:
								AccelerantHWInterface();
	virtual						~AccelerantHWInterface();

	virtual	status_t			Initialize();
	virtual	status_t			Shutdown();

	virtual	status_t			SetMode(const display_mode& mode);
	virtual	void				GetMode(display_mode* mode);

	virtual status_t			GetDeviceInfo(accelerant_device_info* info);

	virtual status_t			GetModeList(display_mode** _modeList,
									uint32* _count);
	virtual status_t			GetPixelClockLimits(display_mode* mode,
									uint32* _low, uint32* _high);
	virtual status_t			GetTimingConstraints(display_timing_constraints*
									constraints);
	virtual status_t			ProposeMode(display_mode* candidate,
									const display_mode* low,
									const display_mode* high);
	virtual	status_t			GetPreferredMode(display_mode* mode);
	virtual status_t			GetMonitorInfo(monitor_info* info);

	virtual sem_id				RetraceSemaphore();
	virtual status_t			WaitForRetrace(
									bigtime_t timeout = B_INFINITE_TIMEOUT);

	virtual status_t			SetDPMSMode(uint32 state);
	virtual uint32				DPMSMode();
	virtual uint32				DPMSCapabilities();

	virtual status_t			SetBrightness(float);
	virtual status_t			GetBrightness(float*);

	virtual status_t			GetAccelerantPath(BString& path);
	virtual status_t			GetDriverPath(BString& path);

	// overlay support
	virtual overlay_token		AcquireOverlayChannel();
	virtual void				ReleaseOverlayChannel(overlay_token token);

	virtual status_t			GetOverlayRestrictions(const Overlay* overlay,
									overlay_restrictions* restrictions);
	virtual bool				CheckOverlayRestrictions(int32 width,
									int32 height, color_space colorSpace);
	virtual const overlay_buffer* AllocateOverlayBuffer(int32 width,
									int32 height, color_space space);
	virtual void				FreeOverlayBuffer(const overlay_buffer* buffer);

	virtual void				ConfigureOverlay(Overlay* overlay);
	virtual void				HideOverlay(Overlay* overlay);

	// cursor handling
	virtual	void				SetCursor(ServerCursor* cursor);
	virtual	void				SetCursorVisible(bool visible);
	virtual	void				MoveCursorTo(float x, float y);

	// frame buffer access
	virtual	RenderingBuffer*	FrontBuffer() const;
	virtual	RenderingBuffer*	BackBuffer() const;
	virtual	bool				IsDoubleBuffered() const;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 step 3b: the software cursor's rectangle on the screen; false
	// with a hardware cursor or no cursor. The compositor leaves it out of
	// its Vulkan copy to the front, as CopyBackToFront does.
			bool				SoftwareCursorFrame(clipping_rect* frame);
	// Step 4 (docs/DISPLAY-CORE.md): the back buffer covers the whole
	// desktop when there is more than one screen.
	virtual	status_t			R5SetOutputs(const r5_output* outputs,
									int32 count, int32 desktopWidth,
									int32 desktopHeight);
	// Round 10: the accelerant's hook, for the further screens it drives.
	virtual	void*				R5AccelerantHook(uint32 feature) const
									{ return fAccelerantHook != NULL
										? fAccelerantHook(feature, NULL)
										: NULL; }
	virtual	int32				R5BuiltIn() const;
	virtual	status_t			R5GetHDR(r5_display_hdr_info* info) const;
	virtual	void				R5MonitorKey(char* key, size_t size) const;
	virtual	status_t			R5StartHDR(float white, port_id desktop);
	// #5609: during a drag the hardware pointer shows the drag picture
	// with the cursor, as the software cursor does.
	virtual	void				SetDragBitmap(const ServerBitmap* bitmap,
									const BPoint& offsetFromCursor);
	// M11 review: the compositor's compose slot. SetMode takes it
	// first, so a frame never uses a back buffer the new mode freed.
	// Order: fWindowLock (write) -> the slot -> this interface.
			void				SetModeGuard(BLocker* guard)
									{ __atomic_store_n(&fModeGuard, guard,
										__ATOMIC_RELEASE); }
	// 6 Dec 2026 (audit 1.9, A1-4): the hook and its cookie are set
	// and read together under fComposeDrainLock, and a call counts in
	// fComposeDrainCalls while it runs. The compositor clears the hook,
	// lets go of its compose slot, then WaitForComposeDrain(): after that
	// no screen read is still inside its _DrainForRead().
			void				SetComposeDrain(void (*hook)(void*),
										void* cookie);
			void				WaitForComposeDrain();
	// Start splash (owner, 17 Nov 2026): the screen as the boot loader
	// left it, copied before the first mode switch (VESA in QEMU clears
	// it). The caller frees the pixels; false when there is none.
			bool				TakeBootPicture(uint32** _bits,
										int32* _width, int32* _height);
// SPDX-SnippetEnd

protected:
	virtual	void				_CopyBackToFront(/*const*/ BRegion& region);

	virtual	void				_DrawCursor(IntRect area) const;

private:
			int					_OpenGraphicsDevice(int deviceNumber);
			bool				_RecursiveScan(const char* directory, int deviceNumber,
									int& count, char* _path);
			status_t			_OpenAccelerant(int device);
			status_t			_SetupDefaultHooks();
			void				_UpdateHooksAfterModeChange();
			status_t			_UpdateModeList();
			status_t			_UpdateFrameBufferConfig();
			void				_RegionToRectParams(/*const*/ BRegion* region,
									uint32* count) const;
			uint32				_NativeColor(const rgb_color& color) const;
			status_t			_FindBestMode(const display_mode& compareMode,
									float compareAspectRatio,
									display_mode& modeFound,
									int32 *_diff = NULL) const;
			status_t			_SetFallbackMode(display_mode& mode) const;
			void				_SetSystemPalette();
			void				_SetGrayscalePalette();

private:
			int					fCardFD;
			image_id			fAccelerantImage;
			GetAccelerantHook	fAccelerantHook;
			engine_token*		fEngineToken;
			sync_token			fSyncToken;

			// required hooks - guaranteed to be valid
			accelerant_mode_count	fAccGetModeCount;
			get_mode_list			fAccGetModeList;
			get_frame_buffer_config	fAccGetFrameBufferConfig;
			set_display_mode		fAccSetDisplayMode;
			get_display_mode		fAccGetDisplayMode;
			get_pixel_clock_limits	fAccGetPixelClockLimits;

			// optional accelerant hooks
			get_timing_constraints	fAccGetTimingConstraints;
			propose_display_mode	fAccProposeDisplayMode;
			get_preferred_display_mode fAccGetPreferredDisplayMode;
			get_monitor_info		fAccGetMonitorInfo;
			get_edid_info			fAccGetEDIDInfo;
			set_cursor_shape		fAccSetCursorShape;
			set_cursor_bitmap		fAccSetCursorBitmap;
			move_cursor				fAccMoveCursor;
			show_cursor				fAccShowCursor;

			// dpms hooks
			dpms_capabilities	fAccDPMSCapabilities;
			dpms_mode			fAccDPMSMode;
			set_dpms_mode		fAccSetDPMSMode;

			// brightness hooks
			set_brightness		fAccSetBrightness;
			get_brightness		fAccGetBrightness;

			// overlay hooks
			overlay_count				fAccOverlayCount;
			overlay_supported_spaces	fAccOverlaySupportedSpaces;
			overlay_supported_features	fAccOverlaySupportedFeatures;
			allocate_overlay_buffer		fAccAllocateOverlayBuffer;
			release_overlay_buffer		fAccReleaseOverlayBuffer;
			get_overlay_constraints		fAccGetOverlayConstraints;
			allocate_overlay			fAccAllocateOverlay;
			release_overlay				fAccReleaseOverlay;
			configure_overlay			fAccConfigureOverlay;

			frame_buffer_config	fFrameBufferConfig;
			int					fModeCount;
			display_mode*		fModeList;

			ObjectDeleter<RenderingBuffer>
								fBackBuffer;
			ObjectDeleter<AccelerantBuffer>
								fFrontBuffer;

			display_mode		fDisplayMode;
			bool				fInitialModeSwitch;

			sem_id				fRetraceSemaphore;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BLocker*			fModeGuard;
			void				(*fComposeDrain)(void*);
			void*				fComposeDrainCookie;
	mutable	BLocker				fComposeDrainLock;
	mutable	int32				fComposeDrainCalls;
			void				_DrainCompose() const;
			void				_CopyBootPicture();
			void				_ShowBootPicture();
			uint32*				fBootPicture;
			int32				fBootWidth;
			int32				fBootHeight;
	// #5609: the hardware pointer on more than one screen. The accelerant's
	// R5_DISPLAY_CURSOR_PLACES hook (r5_display_outputs.h) and whether it
	// knows where every screen sits now.
			void*				fR5CursorPlaces = NULL;
			bool				fR5CursorPlaced = false;
			bool				_R5PlaceCursor(const r5_output* outputs,
									int32 count);
// SPDX-SnippetEnd

	mutable	fill_rect_params*	fRectParams;
	mutable	uint32				fRectParamsCount;
	mutable	blit_params*		fBlitParams;
	mutable	uint32				fBlitParamsCount;
};

#endif // ACCELERANT_HW_INTERFACE_H
