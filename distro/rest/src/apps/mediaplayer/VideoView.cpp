/*
 * Copyright 2006-2010 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT license.
 */


#include "VideoView.h"

#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <math.h>
#include <string.h>
#include <syslog.h>

#include <new>
// SPDX-SnippetEnd

#include <Application.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Autolock.h>
// SPDX-SnippetEnd
#include <Bitmap.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <FindDirectory.h>
#include <Path.h>
// SPDX-SnippetEnd
#include <Region.h>
#include <Screen.h>
#include <WindowScreen.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <driver_settings.h>
// SPDX-SnippetEnd

#include "Settings.h"
#include "SubtitleBitmap.h"


enum {
	MSG_INVALIDATE = 'ivdt'
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
using BGraphicsKit::BVideoPicture;


// How long the HDR label shows after a film started.
static const bigtime_t kHDRLabelTime = 4000000;

// In full screen the controls go this long after the last move of the mouse,
// and after the longer time also when the mouse lies on them.
static const bigtime_t kHide = 3000000;
static const bigtime_t kHideAlways = 6000000;


/*!	Whether the graphics card may show the video (docs/FFMPEG.md, "Show video
	on the graphics card"). It is off until it worked on a real card. The file
	is the one with the settings of the decoder.
*/
static void
get_card_settings(bool& useCard, bool& useSoftware)
{
	useCard = false;
	useSoftware = false;

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append("Media/video_decoding") != B_OK) {
		return;
	}
	void* handle = load_driver_settings(path.Path());
	if (handle == NULL)
		return;
	useCard = get_driver_boolean_parameter(handle, "show", false, true);
	useSoftware = get_driver_boolean_parameter(handle, "test_show_software",
		false, true);
	unload_driver_settings(handle);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
VideoView::VideoView(BRect frame, const char* name, uint32 resizeMask)
	:
	BVideoView(frame, name, resizeMask, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE
		| B_PULSE_NEEDED),
	fVideoFrame(Bounds()),
	fOverlayMode(false),
	fIsPlaying(false),
	fIsFullscreen(false),
	fFullscreenControlsVisible(false),
	fFirstPulseAfterFullscreen(false),
	fHideStep(0),
	fLastWake(0),
	fLastMouseMove(system_time()),

	fSubtitleBitmap(new SubtitleBitmap),
	fSubtitleFrame(),
	fSubtitleMaxButtom(Bounds().bottom),
	fHasSubtitle(false),
	fSubtitleChanged(false),

	fIsHDR(false),
	fHDRLabelEnd(0),
	fShowsHDRLabel(false),
	fHDRLabel(NULL),

	fGlobalSettingsListener(this)
{
	SetViewColor(B_TRANSPARENT_COLOR);
	SetHighColor(0, 0, 0);
	get_card_settings(fUseCard, fUseSoftware);
	fOnCard = 0;
	fDeviceCount = 0;
	BVideoView::SetVideoFrame(fVideoFrame);

	// create some hopefully sensible default overlay restrictions
	// they will be adjusted when overlays are actually used
	fOverlayRestrictions.min_width_scale = 0.25;
	fOverlayRestrictions.max_width_scale = 8.0;
	fOverlayRestrictions.min_height_scale = 0.25;
	fOverlayRestrictions.max_height_scale = 8.0;

	Settings::Default()->AddListener(&fGlobalSettingsListener);
	_AdoptGlobalSettings();

//SetSubTitle("<b><i>This</i></b> is a <font color=\"#00ff00\">test</font>!"
//	"\nWith a <i>short</i> line and a <b>long</b> line.");
}
// SPDX-SnippetEnd


VideoView::~VideoView()
{
	Settings::Default()->RemoveListener(&fGlobalSettingsListener);
	delete fSubtitleBitmap;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	delete fHDRLabel;
	// SPDX-SnippetEnd
}


void
VideoView::Draw(BRect updateRect)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (WantsPictures() != 0)
		return;

	// SPDX-SnippetEnd
	BRegion outSideVideoRegion(updateRect);

	if (LockBitmap()) {
		if (const BBitmap* bitmap = GetBitmap()) {
			outSideVideoRegion.Exclude(fVideoFrame);
			if (!fOverlayMode)
				_DrawBitmap(bitmap);
			else
				FillRect(fVideoFrame & updateRect, B_SOLID_LOW);
		}
		UnlockBitmap();
	}

	if (outSideVideoRegion.CountRects() > 0)
		FillRegion(&outSideVideoRegion);

	if (fHasSubtitle)
		_DrawSubtitle();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fShowsHDRLabel) {
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmapAsync(fHDRLabel, _HDRLabelFrame().LeftTop());
	}
	// SPDX-SnippetEnd
}


void
VideoView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_OBJECT_CHANGED:
			// received from fGlobalSettingsListener
			// TODO: find out which object, if we ever watch more than
			// the global settings instance...
			_AdoptGlobalSettings();
			break;
		case MSG_INVALIDATE:
		{
			BRect dirty;
			if (message->FindRect("dirty", &dirty) == B_OK)
				Invalidate(dirty);
			break;
		}
		default:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			BVideoView::MessageReceived(message);
			// SPDX-SnippetEnd
	}
}


/*!
	Disables the screen saver, and hides the full screen controls.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
VideoView::Pulse()
{
	_UpdateHDRLabel();

	if (!fIsFullscreen || !fIsPlaying)
		return;

	// The bar with the controls is a window of its own, so this view does not
	// hear of the mouse there.
	BPoint where;
	uint32 buttons;
	if (get_mouse(&where, &buttons) != B_OK)
		return;
	_MouseAt(where);

	const bigtime_t now = system_time();
	if (buttons != 0) {
		_RestartHiding();
		return;
	}

	// Hide the full screen controls (and the mouse pointer) after a while
	if (fFullscreenControlsVisible || fFirstPulseAfterFullscreen) {
		const bigtime_t still = now - fLastMouseMove;
		const uint8 step = still >= kHideAlways ? 2 : still >= kHide ? 1 : 0;
		if (step > fHideStep) {
			fHideStep = step;
			BMessage message(M_HIDE_FULL_SCREEN_CONTROLS);
			if (step == 2)
				message.AddBool("force", true);
			Window()->PostMessage(&message, Window());
			fFirstPulseAfterFullscreen = false;
		}
	}

	// Take care of disabling the screen saver
	if (now - max_c(fLastMouseMove, fLastWake) > 1500000) {
		fLastWake = now;
		set_mouse_position((int32)where.x, (int32)where.y);
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
VideoView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	_MouseAt(ConvertToScreen(where));
}


/*!	Pulse() puts the mouse on a whole number, and that comes back here as a
	move. Less than one pixel is nobody's hand.
*/
void
VideoView::_MouseAt(BPoint place)
{
	if (fabsf(place.x - fLastPlace.x) < 1 && fabsf(place.y - fLastPlace.y) < 1)
		return;
	fLastPlace = place;
	_RestartHiding();
}


void
VideoView::_RestartHiding()
{
	fLastMouseMove = system_time();
	fHideStep = 0;
}
// SPDX-SnippetEnd


// #pragma mark -


void
VideoView::SetBitmap(const BBitmap* bitmap)
{
	VideoTarget::SetBitmap(bitmap);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (WantsPictures() != 0) {
		// Cover art, or a decoder that has no pictures. Without a bitmap the
		// view is black, and the decoder gets its memory back.
		BVideoPicture picture;
		if (bitmap == NULL || picture.SetTo(bitmap) == B_OK)
			BVideoView::SetPicture(picture);
		return;
	}
	// SPDX-SnippetEnd
	// Attention: Don't lock the window, if the bitmap is NULL. Otherwise
	// we're going to deadlock when the window tells the node manager to
	// stop the nodes (Window -> NodeManager -> VideoConsumer -> VideoView
	// -> Window).
	if (!bitmap || LockLooperWithTimeout(10000) != B_OK)
		return;

	if (LockBitmap()) {
		if (fOverlayMode
			|| (bitmap->Flags() & B_BITMAP_WILL_OVERLAY) != 0) {
			if (!fOverlayMode) {
				// init overlay
				rgb_color key;
				status_t ret = SetViewOverlay(bitmap, bitmap->Bounds(),
					fVideoFrame, &key, B_FOLLOW_ALL,
					B_OVERLAY_FILTER_HORIZONTAL | B_OVERLAY_FILTER_VERTICAL);
				if (ret == B_OK) {
					fOverlayKeyColor = key;
					SetLowColor(key);
					snooze(20000);
					FillRect(fVideoFrame, B_SOLID_LOW);
					Sync();
					// use overlay from here on
					_SetOverlayMode(true);

					// update restrictions
					overlay_restrictions restrictions;
					if (bitmap->GetOverlayRestrictions(&restrictions) == B_OK)
						fOverlayRestrictions = restrictions;
				} else {
					// try again next time
					// synchronous draw
					FillRect(fVideoFrame);
					Sync();
				}
			} else {
				// transfer overlay channel
				rgb_color key;
				SetViewOverlay(bitmap, bitmap->Bounds(), fVideoFrame,
					&key, B_FOLLOW_ALL, B_OVERLAY_FILTER_HORIZONTAL
						| B_OVERLAY_FILTER_VERTICAL
						| B_OVERLAY_TRANSFER_CHANNEL);
			}
		} else if (fOverlayMode
			&& (bitmap->Flags() & B_BITMAP_WILL_OVERLAY) == 0) {
			_SetOverlayMode(false);
			ClearViewOverlay();
			SetViewColor(B_TRANSPARENT_COLOR);
		}
		if (!fOverlayMode) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (fSubtitleChanged) {
				BAutolock _(fSubtitleLock);
				_LayoutSubtitle();
				Invalidate(fVideoFrame | fSubtitleFrame);
			} else if (fShowsHDRLabel || (fHasSubtitle
					&& fVideoFrame.Intersects(fSubtitleFrame))) {
				Invalidate(fVideoFrame);
			} else
				_DrawBitmap(bitmap);
			// SPDX-SnippetEnd
		}

		UnlockBitmap();
	}
	UnlockLooper();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
int32
VideoView::WantsPictures() const
{
	return atomic_get(&fOnCard);
}


/*!	Does not lock the window, for the reason in SetBitmap(). */
void
VideoView::SetPicture(const BVideoPicture& picture)
{
	BAutolock _(fBitmapLock);
	if (WantsPictures() == 0)
		return;
	// The bitmap of before is not drawn again.
	VideoTarget::SetBitmap(NULL);
	BVideoView::SetPicture(picture);
}


void
VideoView::AttachedToWindow()
{
	// Without this call the kit starts nothing, and this is a simple view.
	if (fUseCard)
		BVideoView::AttachedToWindow();
	else
		BView::AttachedToWindow();
}


/*!	The drawing thread has a device. From now on the producer asks the decoder
	for pictures. After a lost device the new one gets the frame again.
*/
status_t
VideoView::DeviceConnected()
{
	// play-test looks for these two lines.
	if (Device()->IsSoftware() && !fUseSoftware) {
		syslog(LOG_INFO, "video: no graphics card renders in windows now, so "
			"each picture is copied\n");
		return B_NOT_SUPPORTED;
	}
	status_t status = BVideoView::DeviceConnected();
	if (status == B_OK) {
		syslog(LOG_INFO, "video: %s renders the film in the window\n",
			Device()->Name());
		atomic_set(&fOnCard, ++fDeviceCount);
	}
	return status;
}


/*!	There is no card, or it does not work: back to bitmaps. The producer sends
	this frame again.
*/
void
VideoView::ErrorCallback(status_t error)
{
	BVideoView::ErrorCallback(error);
	{
		BAutolock _(fBitmapLock);
		atomic_set(&fOnCard, 0);
		BVideoView::SetPicture(BVideoPicture());
	}
	ClearViewBitmap();
	Invalidate();
}
// SPDX-SnippetEnd


void
VideoView::GetOverlayScaleLimits(float* minScale, float* maxScale) const
{
	*minScale = max_c(fOverlayRestrictions.min_width_scale,
		fOverlayRestrictions.min_height_scale);
	*maxScale = max_c(fOverlayRestrictions.max_width_scale,
		fOverlayRestrictions.max_height_scale);
}


void
VideoView::OverlayScreenshotPrepare()
{
	// TODO: Do nothing if the current bitmap is in RGB color space
	// and no overlay. Otherwise, convert current bitmap to RGB color
	// space an draw it in place of the normal display.
}


void
VideoView::OverlayScreenshotCleanup()
{
	// TODO: Do nothing if the current bitmap is in RGB color space
	// and no overlay. Otherwise clean view area with overlay color.
}


bool
VideoView::UseOverlays() const
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// An overlay needs the pixels in a bitmap.
	return fUseOverlays && !fUseCard;
	// SPDX-SnippetEnd
}


bool
VideoView::IsOverlayActive()
{
	bool active = false;
	if (LockBitmap()) {
		active = fOverlayMode;
		UnlockBitmap();
	}
	return active;
}


void
VideoView::DisableOverlay()
{
	if (!fOverlayMode)
		return;

	FillRect(Bounds());
	Sync();

	ClearViewOverlay();
	snooze(20000);
	Sync();
	_SetOverlayMode(false);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
VideoView::SetPlaying(bool playing)
{
	// While it was paused the controls stayed, however long that was.
	if (playing && !fIsPlaying)
		_RestartHiding();
	fIsPlaying = playing;
}
// SPDX-SnippetEnd


void
VideoView::SetFullscreen(bool fullScreen)
{
	fIsFullscreen = fullScreen;
	fFirstPulseAfterFullscreen = true;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_RestartHiding();
	_UpdateHDRLabel();
	// SPDX-SnippetEnd
}


void
VideoView::SetFullscreenControlsVisible(bool visible)
{
	fFullscreenControlsVisible = visible;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_RestartHiding();
	_UpdateHDRLabel();
	// SPDX-SnippetEnd
}


void
VideoView::SetVideoFrame(const BRect& frame)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BAutolock _(fSubtitleLock);
	// SPDX-SnippetEnd
	if (fVideoFrame == frame)
		return;

	BRegion invalid(fVideoFrame | frame);
	invalid.Exclude(frame);
	Invalidate(&invalid);

	fVideoFrame = frame;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BVideoView::SetVideoFrame(frame);
	// SPDX-SnippetEnd

	fSubtitleBitmap->SetVideoBounds(fVideoFrame.OffsetToCopy(B_ORIGIN));
	_LayoutSubtitle();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ShowOverlayOnCard();
	// SPDX-SnippetEnd
}


void
VideoView::SetSubTitle(const char* text)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BAutolock _(fSubtitleLock);
	// SPDX-SnippetEnd
	BRect oldSubtitleFrame = fSubtitleFrame;

	if (text == NULL || text[0] == '\0') {
		fHasSubtitle = false;
		fSubtitleChanged = true;
	} else {
		fHasSubtitle = true;
		// If the subtitle frame still needs to be invalidated during
		// normal playback, make sure we don't unset the fSubtitleChanged
		// flag. It will be reset after drawing the subtitle once.
		fSubtitleChanged = fSubtitleBitmap->SetText(text) || fSubtitleChanged;
		if (fSubtitleChanged)
			_LayoutSubtitle();
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ShowOverlayOnCard();
	// SPDX-SnippetEnd

	if (!fIsPlaying && Window() != NULL) {
		// If we are playing, the new subtitle will be displayed,
		// or the old one removed from screen, as soon as the next
		// frame is shown. Otherwise we need to invalidate manually.
		// But we are not in the window thread and we shall not lock
		// it or we may dead-locks.
		BMessage message(MSG_INVALIDATE);
		message.AddRect("dirty", oldSubtitleFrame | fSubtitleFrame);
		Window()->PostMessage(&message);
	}
}


void
VideoView::SetSubTitleMaxBottom(float bottom)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BAutolock _(fSubtitleLock);
	// SPDX-SnippetEnd
	if (bottom == fSubtitleMaxButtom)
		return;

	fSubtitleMaxButtom = bottom;

	BRect oldSubtitleFrame = fSubtitleFrame;
	_LayoutSubtitle();
	Invalidate(fSubtitleFrame | oldSubtitleFrame);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ShowOverlayOnCard();
	// SPDX-SnippetEnd
}


// #pragma mark -


void
VideoView::_DrawBitmap(const BBitmap* bitmap)
{
	SetDrawingMode(B_OP_COPY);
	uint32 options = B_WAIT_FOR_RETRACE;
	if (fUseBilinearScaling)
		options |= B_FILTER_BITMAP_BILINEAR;

	DrawBitmapAsync(bitmap, bitmap->Bounds(), fVideoFrame, options);
}


void
VideoView::_DrawSubtitle()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BAutolock _(fSubtitleLock);
	// SPDX-SnippetEnd
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	DrawBitmapAsync(fSubtitleBitmap->Bitmap(), fSubtitleFrame.LeftTop());

	// Unless the subtitle frame intersects the video frame, we don't have
	// to draw the subtitle again.
	fSubtitleChanged = false;
}


void
VideoView::_AdoptGlobalSettings()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BAutolock _(fSubtitleLock);
	// SPDX-SnippetEnd
	mpSettings settings;
	Settings::Default()->Get(settings);

	fUseOverlays = settings.useOverlays;
	fUseBilinearScaling = settings.scaleBilinear;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SetSmooth(fUseBilinearScaling);
	// SPDX-SnippetEnd

	switch (settings.subtitleSize) {
		case mpSettings::SUBTITLE_SIZE_SMALL:
			fSubtitleBitmap->SetCharsPerLine(45.0);
			break;
		case mpSettings::SUBTITLE_SIZE_MEDIUM:
			fSubtitleBitmap->SetCharsPerLine(36.0);
			break;
		case mpSettings::SUBTITLE_SIZE_LARGE:
			fSubtitleBitmap->SetCharsPerLine(32.0);
			break;
	}

	fSubtitlePlacement = settings.subtitlePlacement;

	_LayoutSubtitle();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ShowOverlayOnCard();
	// SPDX-SnippetEnd
	Invalidate();
}


void
VideoView::_SetOverlayMode(bool overlayMode)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BAutolock _(fSubtitleLock);
	// SPDX-SnippetEnd
	fOverlayMode = overlayMode;
	fSubtitleBitmap->SetOverlayMode(overlayMode);
}


void
VideoView::_LayoutSubtitle()
{
	if (!fHasSubtitle)
		return;

	const BBitmap* subtitleBitmap = fSubtitleBitmap->Bitmap();
	if (subtitleBitmap == NULL)
		return;

	fSubtitleFrame = subtitleBitmap->Bounds();

	BPoint offset;
	offset.x = (fVideoFrame.left + fVideoFrame.right
		- fSubtitleFrame.Width()) / 2;
	switch (fSubtitlePlacement) {
		default:
		case mpSettings::SUBTITLE_PLACEMENT_BOTTOM_OF_VIDEO:
			offset.y = min_c(fSubtitleMaxButtom, fVideoFrame.bottom)
				- fSubtitleFrame.Height();
			break;
		case mpSettings::SUBTITLE_PLACEMENT_BOTTOM_OF_SCREEN:
		{
			// Center between video and screen bottom, if there is still
			// enough room.
			float centeredOffset = (fVideoFrame.bottom + fSubtitleMaxButtom
				- fSubtitleFrame.Height()) / 2;
			float maxOffset = fSubtitleMaxButtom - fSubtitleFrame.Height();
			offset.y = min_c(centeredOffset, maxOffset);
			break;
		}
	}

	fSubtitleFrame.OffsetTo(offset);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The film is an HDR film. The label shows for some seconds, and in full screen
	again with the controls. Called with the window locked, as all of the label.
*/
void
VideoView::SetHDR(bool hdr)
{
	fIsHDR = hdr;
	fHDRLabelEnd = system_time() + kHDRLabelTime;
	_UpdateHDRLabel();
}


/*!	The card shows the subtitle and the HDR label over the video, from its own
	copy. It takes one bitmap. Needs fSubtitleLock.
*/
void
VideoView::_ShowOverlayOnCard()
{
	if (!fUseCard)
		return;

	const BBitmap* subtitle = fHasSubtitle ? fSubtitleBitmap->Bitmap() : NULL;
	if (!fShowsHDRLabel) {
		SetOverlay(subtitle, fSubtitleFrame.LeftTop());
		return;
	}
	const BRect labelFrame = _HDRLabelFrame();
	if (subtitle == NULL) {
		SetOverlay(fHDRLabel, labelFrame.LeftTop());
		return;
	}

	const BPoint subtitleAt(roundf(fSubtitleFrame.left),
		roundf(fSubtitleFrame.top));
	const BRect frame
		= subtitle->Bounds().OffsetToCopy(subtitleAt) | labelFrame;
	BBitmap both(frame.OffsetToCopy(B_ORIGIN), 0, B_RGBA32);
	if (both.InitCheck() != B_OK) {
		SetOverlay(subtitle, fSubtitleFrame.LeftTop());
		return;
	}
	memset(both.Bits(), 0, both.BitsLength());
	both.ImportBits(subtitle, B_ORIGIN, subtitleAt - frame.LeftTop(),
		subtitle->Bounds().Size());
	both.ImportBits(fHDRLabel, B_ORIGIN, labelFrame.LeftTop() - frame.LeftTop(),
		fHDRLabel->Bounds().Size());
	SetOverlay(&both, frame.LeftTop());
}


/*!	At the top right of the part of the film that is in view. */
BRect
VideoView::_HDRLabelFrame() const
{
	const BRect visible = fVideoFrame & Bounds();
	const BRect bounds = fHDRLabel->Bounds();
	const float margin = ceilf(bounds.Height() * 0.6f);
	return bounds.OffsetToCopy(floorf(visible.right - margin - bounds.Width()),
		floorf(visible.top + margin));
}


/*!	White letters on see-through black, round in every theme as each label is
	(docs/LIBR5.md).
*/
void
VideoView::_MakeHDRLabel()
{
	const char* text = "HDR";
	BFont font(be_bold_font);
	font.SetSize(be_plain_font->Size() * 0.95f);
	font_height height;
	font.GetHeight(&height);
	const float textHeight = height.ascent + height.descent;
	const float labelHeight = ceilf(textHeight * 1.3f);
	const BRect bounds(0, 0,
		ceilf(font.StringWidth(text) + labelHeight * 0.9f) - 1,
		labelHeight - 1);

	BBitmap* label = new(std::nothrow) BBitmap(bounds, B_BITMAP_ACCEPTS_VIEWS,
		B_RGBA32);
	if (label == NULL || label->InitCheck() != B_OK || !label->Lock()) {
		delete label;
		return;
	}
	memset(label->Bits(), 0, label->BitsLength());
	BView* view = new BView(bounds, NULL, B_FOLLOW_NONE, B_WILL_DRAW);
	label->AddChild(view);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	view->SetHighColor(0, 0, 0, 140);
	view->FillRoundRect(bounds, labelHeight / 2, labelHeight / 2);
	view->SetHighColor(255, 255, 255);
	view->SetFont(&font);
	view->DrawString(text,
		BPoint((bounds.Width() + 1 - font.StringWidth(text)) / 2,
			roundf((labelHeight - textHeight) / 2 + height.ascent)));
	view->Sync();
	label->Unlock();
	fHDRLabel = label;
}


void
VideoView::_UpdateHDRLabel()
{
	BAutolock _(fSubtitleLock);
	bool show = fIsHDR && (system_time() < fHDRLabelEnd
		|| (fIsFullscreen && fFullscreenControlsVisible));
	if (show && fHDRLabel == NULL)
		_MakeHDRLabel();
	if (fHDRLabel == NULL || show == fShowsHDRLabel)
		return;

	fShowsHDRLabel = show;
	_ShowOverlayOnCard();
	Invalidate(_HDRLabelFrame());
}
// SPDX-SnippetEnd
