/*
 * Copyright 2006-2010 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef TRANSPORT_CONTROL_GROUP_H
#define TRANSPORT_CONTROL_GROUP_H


// NOTE: Based on my code in the BeOS interface for the VLC media player
// that I did during the VLC 0.4.3 - 0.4.6 times. Code not written by me
// removed. -Stephan Aßmus


#include <GroupView.h>


class DurationView;
class PeakView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class TransportButton;
// SPDX-SnippetEnd
class PositionToolTip;
class SeekSlider;
class VolumeSlider;

enum {
	SKIP_BACK_ENABLED		= 1 << 0,
	SEEK_BACK_ENABLED		= 1 << 1,
	PLAYBACK_ENABLED		= 1 << 2,
	SEEK_FORWARD_ENABLED	= 1 << 3,
	SKIP_FORWARD_ENABLED	= 1 << 4,
	VOLUME_ENABLED			= 1 << 5,
	SEEK_ENABLED			= 1 << 6,
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// two more of the flags above
enum {
	PLAY_ON_ENABLED			= 1 << 7,
	FULL_SCREEN_ENABLED		= 1 << 8
};

enum {
	// The window opens "Play on" (docs/design/CHROMECAST.md).
	M_PLAY_ON				= 'plon',
	// and shows the film in full screen, or leaves it.
	M_FULL_SCREEN			= 'tfsc'
};
// SPDX-SnippetEnd


class TransportControlGroup : public BGroupView {
public:
								TransportControlGroup(BRect frame,
									bool useSkipButtons, bool usePeakView,
									bool useWindButtons);
	virtual						~TransportControlGroup();

	// BView interface
	virtual	void				AttachedToWindow();
	virtual	void				GetPreferredSize(float* width, float* height);
	virtual	void				MessageReceived(BMessage* message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void				FrameResized(float width, float height);
// SPDX-SnippetEnd

	// TransportControlGroup
	virtual	uint32				EnabledButtons();
	virtual	void				TogglePlaying();
	virtual	void				Stop();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void				PlayOn();
	virtual	void				ToggleFullScreen();
// SPDX-SnippetEnd
	virtual	void				Rewind();
	virtual	void				Forward();
	virtual	void				SkipBackward();
	virtual	void				SkipForward();
	virtual	void				VolumeChanged(float value);
	virtual	void				ToggleMute();
	virtual	void				PositionChanged(float value);
	virtual	bigtime_t			TimePositionFor(float value);

			void				SetEnabled(uint32 whichButtons);

			void				SetPlaybackState(uint32 state);
			void				SetSkippable(bool backward, bool forward);

			void				SetAudioEnabled(bool enable);
			void				SetMuted(bool mute);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				SetPlaysElsewhere(bool elsewhere);
// SPDX-SnippetEnd

			void				SetVolume(float value);
			void				SetAudioChannelCount(int32 count);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				SetPosition(bigtime_t position,
									bigtime_t duration);
// SPDX-SnippetEnd
			float				Position() const;

			PeakView*			GetPeakView() const
									{ return fPeakView; }

			void				SetSymbolScale(float scale);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				SetDark();
			void				SetPeakViewShown(bool shown);
			void				SetFullScreenButton(bool shown,
									bool isFullScreen);
			bool				IsMuted() const;
// SPDX-SnippetEnd

private:
			void				_TogglePlaying();
			void				_Stop();
			void				_Rewind();
			void				_Forward();
			void				_SkipBackward();
			void				_SkipForward();
			void				_UpdateVolume();
			void				_ToggleMute();
			void				_UpdatePosition();

			float				_LinearToExponential(float db);
			float				_ExponentialToLinear(float db);
			float				_DbToGain(float db);
			float				_GainToDb(float gain);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_ShowMuted(bool muted);
			void				_UpdateMeasures();
			float				_WidthWith(bool stop, bool smallVolume,
									bool peak);
			void				_FitWidth(float width);
// SPDX-SnippetEnd

private:
			SeekSlider*			fSeekSlider;
			DurationView*		fDurationView;
			PositionToolTip*	fPositionToolTip;
			PeakView*			fPeakView;
			VolumeSlider*		fVolumeSlider;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			DurationView*		fElapsedView;

			TransportButton*	fSkipBack;
			TransportButton*	fSkipForward;
			TransportButton*	fRewind;
			TransportButton*	fForward;
			TransportButton*	fPlayPause;
			TransportButton*	fStop;
			TransportButton*	fMute;
			TransportButton*	fPlayOn;
			TransportButton*	fFullScreen;

			BGroupLayout*		fSeekLayout;
			BGroupLayout*		fControlLayout;
			BGroupLayout*		fVolumeLayout;
			BGroupLayout*		fPeakLayout;
			BLayoutItem*		fStopItem;
			BLayoutItem*		fFullScreenItem;
			BLayoutItem*		fPeakItem;

			bool				fShowPeakView;
			bool				fShowFullScreen;
			bool				fIsFullScreen;
// SPDX-SnippetEnd

			float				fSymbolScale;
			uint32				fLastEnabledButtons;
};

#endif	// TRANSPORT_CONTROL_GROUP_H
