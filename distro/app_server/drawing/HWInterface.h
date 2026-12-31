/*
 * Copyright 2005-2012, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus <superstippi@gmx.de>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#ifndef HW_INTERFACE_H
#define HW_INTERFACE_H


#include <AutoDeleter.h>
#include <Accelerant.h>
#include <GraphicsCard.h>
#include <List.h>
#include <Locker.h>
#include <OS.h>
#include <Region.h>

#include <video_overlay.h>

#include <new>

#include "IntRect.h"
#include "MultiLocker.h"
#include "ServerCursor.h"


class BString;
class DrawingEngine;
class EventStream;
class Overlay;
class RenderingBuffer;
class ServerBitmap;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
struct r5_display_hdr_info;
	// <r5_display_outputs.h>
// SPDX-SnippetEnd


class HWInterfaceListener {
public:
								HWInterfaceListener();
	virtual						~HWInterfaceListener();

	virtual	void				FrameBufferChanged() {};
		// Informs a downstream DrawingEngine of a changed framebuffer.

	virtual	void				ScreenChanged(HWInterface* interface) {};
		// Informs an upstream client of a changed screen configuration.
};


class HWInterface : protected MultiLocker {
public:
								HWInterface();
	virtual						~HWInterface();

	// locking
			bool				LockParallelAccess() { return ReadLock(); }
#if DEBUG
			bool				IsParallelAccessLocked() const
									{ return IsReadLocked(); }
#endif
			void				UnlockParallelAccess() { ReadUnlock(); }

			bool				LockExclusiveAccess() { return WriteLock(); }
			bool				IsExclusiveAccessLocked()
									{ return IsWriteLocked(); }
			void				UnlockExclusiveAccess() { WriteUnlock(); }

	// You need to WriteLock
	virtual	status_t			Initialize();
	virtual	status_t			Shutdown() = 0;

	// allocating a DrawingEngine attached to this HWInterface
	virtual	DrawingEngine*		CreateDrawingEngine();

	// creating an event stream specific for this HWInterface
	// returns NULL when there is no specific event stream necessary
	virtual	EventStream*		CreateEventStream();

	// screen mode stuff
	virtual	status_t			SetMode(const display_mode& mode) = 0;
	virtual	void				GetMode(display_mode* mode) = 0;

	virtual status_t			GetDeviceInfo(accelerant_device_info* info) = 0;
	virtual status_t			GetModeList(display_mode** _modeList,
									uint32* _count) = 0;
	virtual status_t			GetPixelClockLimits(display_mode* mode,
									uint32* _low, uint32* _high) = 0;
	virtual status_t			GetTimingConstraints(display_timing_constraints*
									constraints) = 0;
	virtual status_t			ProposeMode(display_mode* candidate,
									const display_mode* low,
									const display_mode* high) = 0;
	virtual	status_t			GetPreferredMode(display_mode* mode);
	virtual status_t			GetMonitorInfo(monitor_info* info);

	virtual sem_id				RetraceSemaphore() = 0;
	virtual status_t			WaitForRetrace(
									bigtime_t timeout = B_INFINITE_TIMEOUT) = 0;

	virtual status_t			SetDPMSMode(uint32 state) = 0;
	virtual uint32				DPMSMode() = 0;
	virtual uint32				DPMSCapabilities() = 0;

	virtual status_t			SetBrightness(float) = 0;
	virtual status_t			GetBrightness(float*) = 0;

	virtual status_t			GetAccelerantPath(BString& path);
	virtual status_t			GetDriverPath(BString& path);

	// cursor handling (these do their own Read/Write locking)
			ServerCursorReference Cursor() const;
			ServerCursorReference CursorAndDragBitmap() const;
	virtual	void				SetCursor(ServerCursor* cursor);
	virtual	void				SetCursorVisible(bool visible);
			bool				IsCursorVisible();
	virtual	void				ObscureCursor();
	virtual	void				MoveCursorTo(float x, float y);
			BPoint				CursorPosition();

	virtual	void				SetDragBitmap(const ServerBitmap* bitmap,
									const BPoint& offsetFromCursor);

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

	// frame buffer access (you need to ReadLock!)
			RenderingBuffer*	DrawingBuffer() const;
	virtual	RenderingBuffer*	FrontBuffer() const = 0;
	virtual	RenderingBuffer*	BackBuffer() const = 0;
	virtual	bool				IsDoubleBuffered() const = 0;

	// Invalidate is used for scheduling an area for updating
	virtual	status_t			InvalidateRegion(const BRegion& region);
	virtual	status_t			Invalidate(const BRect& frame);
	// while CopyBackToFront() actually performs the operation
	virtual	status_t			CopyBackToFront(const BRect& frame);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen (docs/DISPLAY-CORE.md, step 4). The drawing buffer
	// of the main screen's interface covers the whole desktop; every write
	// to a front buffer (_CopyToFront) is split between the main front buffer
	// at (0, 0) and the outputs' front buffers at their place on the desktop.
	// The caller holds the exclusive lock. With no outputs nothing changes.
	struct r5_output {
		RenderingBuffer*	front;
		int32				left;
		int32				top;
		// 6 Dec 2026 (audit 3.5): the screen's interface (its mode)
		HWInterface*		iface;
	};
	enum { kR5MaxOutputs = 4 };
	virtual	status_t			R5SetOutputs(const r5_output* outputs,
									int32 count, int32 desktopWidth,
									int32 desktopHeight);
	// Where this interface's own screen is on the desktop (a screen may
	// sit left of or above it; owner, 30 Nov 2026). (0, 0) by default.
			void				R5SetMainOrigin(int32 left, int32 top)
									{ fR5MainLeft = left; fR5MainTop = top; }
			int32				R5CountOutputs() const
									{ return fR5OutputCount; }
	// 6 Dec 2026 (audit 3.5): a further screen's interface; read locked
			HWInterface*		R5OutputInterface(int32 index) const
									{ return index >= 0
										&& index < fR5OutputCount
										? fR5Outputs[index].iface : NULL; }
	// GPU performance round 1, A3: where a further screen and this
	// interface's own screen are on the desktop; read locked
			bool				R5OutputOrigin(int32 index, int32* left,
									int32* top) const
									{
										if (index < 0 || index >= fR5OutputCount)
											return false;
										*left = fR5Outputs[index].left;
										*top = fR5Outputs[index].top;
										return true;
									}
			void				R5MainOrigin(int32* left, int32* top) const
									{
										*left = fR5MainLeft;
										*top = fR5MainTop;
									}
	// Round 10: a further screen whose monitor is unplugged is not part of
	// the desktop (VirtualScreen leaves it out); the main screen always is.
	virtual	bool				R5IsConnected() const { return true; }
	// Round 10: the key a monitor is remembered by (vendor, product,
	// serial from the EDID; air/OS DisplayLayout::MakeKey()), "" if none.
	virtual	void				R5MonitorKey(char* key, size_t size) const
									{ if (size > 0) key[0] = '\0'; }
	// Round 10: the accelerant hook of the main screen's interface, for the
	// further screens it drives (r5_display_outputs.h); NULL elsewhere.
	virtual	void*				R5AccelerantHook(uint32 feature) const
									{ return NULL; }
	// #5609: the accelerant output this further screen drives (its index
	// for the R5 output hooks), -1 for a screen without one.
	virtual	int32				R5HeadIndex() const { return -1; }
	// Whether this screen is part of the computer: 1, 0, or -1 when the
	// graphics driver does not say what it is connected to. For the finger
	// on a built-in touch screen (docs/design/TOUCH.md, 2).
	virtual	int32				R5BuiltIn() const { return -1; }
	// What the screen says about HDR. An error: it says nothing, or the
	// graphics driver cannot read it.
	virtual	status_t			R5GetHDR(r5_display_hdr_info* info) const
									{ return B_NOT_SUPPORTED; }
	// The screen in HDR (HDRScreen.h), with ordinary white at that many
	// cd/m2. All windows locked. The desktop's port hears when it ends.
	virtual	status_t			R5StartHDR(float white, port_id desktop)
									{ return B_NOT_SUPPORTED; }
// SPDX-SnippetEnd

protected:
	virtual	void				_CopyBackToFront(/*const*/ BRegion& region);

public:
	// TODO: Just a quick and primitive way to get single buffered mode working.
	// Later, the implementation should be smarter, right now, it will
	// draw the cursor for almost every drawing operation.
	// It seems to me BeOS hides the cursor (in laymans words) before
	// BView::Draw() is called (if the cursor is within that views clipping region),
	// then, after all drawing commands that triggered have been carried out,
	// it shows the cursor again. This approach would have the advantage of
	// the code not cluttering/slowing down DrawingEngine.
	// For now, we hide the cursor for any drawing operation that has
	// a bounding box containing the cursor (in DrawingEngine) so
	// the cursor hiding is completely transparent from code using DrawingEngine.
	// ---
	// NOTE: Investigate locking for these! The client code should already hold a
	// ReadLock, but maybe these functions should acquire a WriteLock!
			bool				HideFloatingOverlays(const BRect& area);
			bool				HideFloatingOverlays();
			void				ShowFloatingOverlays();

	// Listener support
			bool				AddListener(HWInterfaceListener* listener);
			void				RemoveListener(HWInterfaceListener* listener);

protected:
	// implement this in derived classes
	virtual	void				_DrawCursor(IntRect area) const;

	// does the actual transfer and handles color space conversion
			void				_CopyToFront(uint8* src, uint32 srcBPR, int32 x,
									int32 y, int32 right, int32 bottom) const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_R5CopyToBuffer(RenderingBuffer* frontBuffer,
									uint8* src, uint32 srcBPR, int32 x,
									int32 y, int32 right, int32 bottom) const;
			void				_R5CopyClipped(RenderingBuffer* frontBuffer,
									int32 originX, int32 originY, uint8* src,
									uint32 srcBPR, int32 x, int32 y,
									int32 right, int32 bottom) const;
			// This part of the desktop changed on the screens: the ones in HDR
			// convert it.
			void				_R5TellHDR(int32 x, int32 y, int32 right,
									int32 bottom) const;
			void				_R5TellHDR(const BRegion& region) const;
// SPDX-SnippetEnd

			IntRect				_CursorFrame() const;
			void				_RestoreCursorArea() const;
			void				_AdoptDragBitmap();

			void				_NotifyFrameBufferChanged();
			void				_NotifyScreenChanged();

	static	bool				_IsValidMode(const display_mode& mode);

			// If we draw the cursor somewhere in the drawing buffer,
			// we need to backup its contents before drawing, so that
			// we can restore that area when the cursor needs to be
			// drawn somewhere else.
			struct buffer_clip {
				buffer_clip(int32 width, int32 height)
				{
					bpr = width * 4;
					if (bpr > 0 && height > 0)
						buffer = new(std::nothrow) uint8[bpr * height];
					else
						buffer = NULL;
					left = 0;
					top = 0;
					right = -1;
					bottom = -1;
					cursor_hidden = true;
				}

				~buffer_clip()
				{
					delete[] buffer;
				}

				uint8*			buffer;
				int32			left;
				int32			top;
				int32			right;
				int32			bottom;
				int32			bpr;
				bool			cursor_hidden;
			};

			ObjectDeleter<buffer_clip>
								fCursorAreaBackup;
	mutable	BLocker				fFloatingOverlaysLock;

			ServerCursorReference
								fCursor;
			BReference<ServerBitmap>
								fDragBitmap;
			BPoint				fDragBitmapOffset;
			ServerCursorReference
								fCursorAndDragBitmap;
			bool				fCursorVisible;
			bool				fCursorObscured;
			bool				fHardwareCursorEnabled;
			BPoint				fCursorLocation;

			BRect				fTrackingRect;

			int					fVGADevice;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			r5_output			fR5Outputs[kR5MaxOutputs];
			int32				fR5OutputCount;
			int32				fR5DesktopWidth;
			int32				fR5DesktopHeight;
			int32				fR5MainLeft;
			int32				fR5MainTop;
// SPDX-SnippetEnd

private:
			BList				fListeners;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			BLocker				fListenerLock;
				// ServerWindows add and remove listeners from their own
				// threads
// SPDX-SnippetEnd
};

#endif // HW_INTERFACE_H
