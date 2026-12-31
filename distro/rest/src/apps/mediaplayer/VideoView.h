/*
 * Copyright 2006-2010 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#ifndef VIDEO_VIEW_H
#define VIDEO_VIEW_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The kit's one has the same name, this folder comes first only for "".
#include <Locker.h>
#include <VideoView.h>
// SPDX-SnippetEnd
#include <View.h>

#include "ListenerAdapter.h"
#include "VideoTarget.h"


enum {
	M_HIDE_FULL_SCREEN_CONTROLS = 'hfsc'
};


class SubtitleBitmap;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class VideoView : public BGraphicsKit::BVideoView, public VideoTarget {
public:
								VideoView(BRect frame, const char* name,
									uint32 resizeMask);
	virtual						~VideoView();

	// BView interface
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Pulse();
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage = NULL);

	// VideoTarget interface
	virtual	void				SetBitmap(const BBitmap* bitmap);
	virtual	int32				WantsPictures() const;
	virtual	void				SetPicture(
									const BGraphicsKit::BVideoPicture& picture);

	// BVideoView
	virtual	void				AttachedToWindow();
	virtual	void				ErrorCallback(status_t error);
protected:
	virtual	status_t			DeviceConnected();

public:

	// VideoView
			void				GetOverlayScaleLimits(float* minScale,
									float* maxScale) const;

			void				OverlayScreenshotPrepare();
			void				OverlayScreenshotCleanup();

			bool				UseOverlays() const;
			bool				IsOverlayActive();
			void				DisableOverlay();

			void				SetPlaying(bool playing);
			void				SetFullscreen(bool fullScreen);
			void				SetFullscreenControlsVisible(bool visible);
			void				SetVideoFrame(const BRect& frame);

			void				SetSubTitle(const char* text);
			void				SetSubTitleMaxBottom(float bottom);

			void				SetHDR(bool hdr);

private:
			void				_DrawBitmap(const BBitmap* bitmap);
			void				_DrawSubtitle();
			void				_AdoptGlobalSettings();
			void				_SetOverlayMode(bool overlayMode);
			void				_LayoutSubtitle();
			void				_ShowOverlayOnCard();

			BRect				_HDRLabelFrame() const;
			void				_MakeHDRLabel();
			void				_UpdateHDRLabel();

private:
			BRect				fVideoFrame;
			bool				fOverlayMode;
			overlay_restrictions fOverlayRestrictions;
			rgb_color			fOverlayKeyColor;
			bool				fIsPlaying;
			bool				fIsFullscreen;
			bool				fFullscreenControlsVisible;
			bool				fFirstPulseAfterFullscreen;
			uint8				fSendHideCounter;
			bigtime_t			fLastMouseMove;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BPoint				fLastPlace;
				// of the mouse, on the screen
// SPDX-SnippetEnd

			SubtitleBitmap*		fSubtitleBitmap;
			BRect				fSubtitleFrame;
			float				fSubtitleMaxButtom;
			bool				fHasSubtitle;
			bool				fSubtitleChanged;

			bool				fIsHDR;
			bigtime_t			fHDRLabelEnd;
			bool				fShowsHDRLabel;
			BBitmap*			fHDRLabel;
									// "HDR" at the top right of the film

			// Settings values:
			ListenerAdapter		fGlobalSettingsListener;
			bool				fUseOverlays;
			bool				fUseBilinearScaling;
			uint32				fSubtitlePlacement;

			// The graphics card shows the video, see VideoView.cpp.
			bool				fUseCard;
			bool				fUseSoftware;
	mutable	int32				fOnCard;
									// it does so now, with this device: 1 for
									// the first one, or 0; atomic
			int32				fDeviceCount;
			BLocker				fSubtitleLock;
									// The controller sets the text, the window
									// the size. For the label too.
};
// SPDX-SnippetEnd

#endif // VIDEO_VIEW_H
