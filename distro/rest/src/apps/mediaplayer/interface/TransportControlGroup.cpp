/*
 * Copyright 2006-2010 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT License.
 */


// NOTE: Based on my code in the BeOS interface for the VLC media player
// that I did during the VLC 0.4.3 - 0.4.6 times. Code not written by me
// removed. -Stephan Aßmus


#include "TransportControlGroup.h"

#include <stdio.h>
#include <string.h>

#include <SpaceLayoutItem.h>
#include <String.h>
#include <ToolTipManager.h>
#include <Window.h>

#include "DurationView.h"
#include "PeakView.h"
#include "PlaybackState.h"
#include "PositionToolTip.h"
#include "SeekSlider.h"
#include "VolumeSlider.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Catalog.h>

#include "TransportButton.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaPlayer-Controls"
// SPDX-SnippetEnd

enum {
	MSG_SEEK				= 'seek',
	MSG_SEEK_HOVER			= 'hovr',
	MSG_PLAY				= 'play',
	MSG_STOP				= 'stop',
	MSG_REWIND				= 'rwnd',
	MSG_FORWARD				= 'frwd',
	MSG_SKIP_BACKWARDS		= 'skpb',
	MSG_SKIP_FORWARD		= 'skpf',
	MSG_SET_VOLUME			= 'stvl',
	MSG_SET_MUTE			= 'stmt',
	MSG_DURATION_TOOLTIP	= 'msdt',
};

// the range of the volume sliders (in dB)
#define kVolumeDbMax	6.0
#define kVolumeDbMin	-60.0
// a power function for non linear sliders
#define kVolumeDbExpPositive 1.4	// for dB values > 0
#define kVolumeDbExpNegative 1.9	// for dB values < 0

#define kVolumeFactor	100
#define kPositionFactor	3000

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Sizes at font size 12 (docs/design/mediaplayer-mockup).
static const float kTop = 8;
static const float kSide = 12;
static const float kGap = 6;
static const float kSeekRow = 20;
	// half the grip of BThinSlider: its line starts that far in
static const float kGrip = 7;
static const float kVolume = 84;
static const float kVolumeSmall = 44;
static const float kPeakSide = 8;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The place in the file above, and the buttons with the volume beside them
	below. Every button has one size. What does not fit goes away: see
	FrameResized().
*/
TransportControlGroup::TransportControlGroup(BRect frame, bool useSkipButtons,
		bool usePeakView, bool useWindButtons)
	:
	BGroupView(B_VERTICAL, 0),
	fSeekSlider(NULL),
	fDurationView(NULL),
	fPositionToolTip(NULL),
	fPeakView(NULL),
	fVolumeSlider(NULL),
	fElapsedView(NULL),
	fSkipBack(NULL),
	fSkipForward(NULL),
	fRewind(NULL),
	fForward(NULL),
	fPlayPause(NULL),
	fStop(NULL),
	fMute(NULL),
	fPlayOn(NULL),
	fFullScreen(NULL),
	fShowPeakView(false),
	fShowFullScreen(false),
	fIsFullScreen(false),
	fSymbolScale(1.0f),
	fLastEnabledButtons(0)
{
	(void)frame;
	SetFlags(Flags() | B_FRAME_EVENTS);

	// The place in the file

	fElapsedView = new DurationView("elapsed view",
		DurationView::kTimeElapsed);

	fSeekSlider = new SeekSlider("seek slider", new BMessage(MSG_SEEK),
		new BMessage(MSG_SEEK_HOVER), 0, kPositionFactor);

	fPositionToolTip = new PositionToolTip();
	fPositionToolTip->SetAlignment(BAlignment(B_ALIGN_CENTER, B_ALIGN_TOP));
	fPositionToolTip->SetMouseRelativeLocation(BPoint(0, 0));
	fSeekSlider->SetToolTip(fPositionToolTip);

	fDurationView = new DurationView("duration view",
		DurationView::kTimeToFinish);

	// Buttons

	if (useSkipButtons) {
		fSkipBack = new TransportButton("previous", R5_GLYPH_PREVIOUS,
			B_TRANSLATE("Previous"), new BMessage(MSG_SKIP_BACKWARDS));
		fSkipForward = new TransportButton("next", R5_GLYPH_NEXT,
			B_TRANSLATE("Next"), new BMessage(MSG_SKIP_FORWARD));
	}
	if (useWindButtons) {
		fRewind = new TransportButton("rewind", R5_GLYPH_BACK,
			B_TRANSLATE("Rewind"), new BMessage(MSG_REWIND));
		fForward = new TransportButton("forward", R5_GLYPH_FORWARD,
			B_TRANSLATE("Forward"), new BMessage(MSG_FORWARD));
	}
	fPlayPause = new TransportButton("play", R5_GLYPH_PLAY,
		B_TRANSLATE("Play"), new BMessage(MSG_PLAY));
	fStop = new TransportButton("stop", R5_GLYPH_SQUARE, B_TRANSLATE("Stop"),
		new BMessage(MSG_STOP));
	fFullScreen = new TransportButton("full screen", R5_GLYPH_FULL_SCREEN,
		B_TRANSLATE("Full screen"), new BMessage(M_FULL_SCREEN));
	fMute = new TransportButton("mute", R5_GLYPH_VOLUME, B_TRANSLATE("Mute"),
		new BMessage(MSG_SET_MUTE), false);
	fPlayOn = new TransportButton("play on", R5_GLYPH_AIRPLAY,
		B_TRANSLATE("Play on"), new BMessage(M_PLAY_ON));

	// Volume Slider
	fVolumeSlider = new VolumeSlider("volume slider",
		_DbToGain(_ExponentialToLinear(kVolumeDbMin)) * kVolumeFactor,
		_DbToGain(_ExponentialToLinear(kVolumeDbMax)) * kVolumeFactor,
		kVolumeFactor, new BMessage(MSG_SET_VOLUME));
	fVolumeSlider->SetValue(_DbToGain(_ExponentialToLinear(0.0))
		* kVolumeFactor);

	if (usePeakView)
		fPeakView = new PeakView("peak view", false);

	// Layout the controls

	BGroupView* seekGroup = new BGroupView(B_HORIZONTAL, 0);
	fSeekLayout = seekGroup->GroupLayout();
	fSeekLayout->AddView(fElapsedView, 0);
	fSeekLayout->AddView(fSeekSlider);
	fSeekLayout->AddView(fDurationView, 0);
	GroupLayout()->AddView(seekGroup, 0);

	BGroupView* controlGroup = new BGroupView(B_HORIZONTAL, 0);
	fControlLayout = controlGroup->GroupLayout();
	if (fSkipBack != NULL)
		fControlLayout->AddView(fSkipBack, 0);
	if (fRewind != NULL)
		fControlLayout->AddView(fRewind, 0);
	fControlLayout->AddView(fPlayPause, 0);
	if (fForward != NULL)
		fControlLayout->AddView(fForward, 0);
	if (fSkipForward != NULL)
		fControlLayout->AddView(fSkipForward, 0);
	fStopItem = fControlLayout->AddView(fStop, 0);
	fFullScreenItem = fControlLayout->AddView(fFullScreen, 0);
	fFullScreenItem->SetVisible(false);
	fControlLayout->AddItem(BSpaceLayoutItem::CreateGlue());

	BGroupView* volumeGroup = new BGroupView(B_HORIZONTAL, 0);
	fVolumeLayout = volumeGroup->GroupLayout();
	fVolumeLayout->AddView(fMute, 0);
	fVolumeLayout->AddView(fVolumeSlider, 0);
	fControlLayout->AddView(volumeGroup, 0);
	if (fPeakView != NULL) {
		BGroupView* peakGroup = new BGroupView(B_HORIZONTAL, 0);
		fPeakLayout = peakGroup->GroupLayout();
		fPeakLayout->AddView(fPeakView, 0);
		fPeakItem = fControlLayout->AddView(peakGroup, 0);
		fPeakItem->SetVisible(false);
	} else {
		fPeakLayout = NULL;
		fPeakItem = NULL;
	}
	fControlLayout->AddView(fPlayOn, 0);
	GroupLayout()->AddView(controlGroup, 0);

	_UpdateMeasures();
}
// SPDX-SnippetEnd


TransportControlGroup::~TransportControlGroup()
{
	if (!fSeekSlider->IsEnabled())
		fPositionToolTip->ReleaseReference();
}


void
TransportControlGroup::AttachedToWindow()
{
	SetEnabled(EnabledButtons());

	// we are now a valid BHandler
	fSeekSlider->SetTarget(this);
	fVolumeSlider->SetTarget(this);
	if (fSkipBack)
		fSkipBack->SetTarget(this);
	if (fSkipForward)
		fSkipForward->SetTarget(this);
	if (fRewind)
		fRewind->SetTarget(this);
	if (fForward)
		fForward->SetTarget(this);
	fPlayPause->SetTarget(this);
	fStop->SetTarget(this);
	fMute->SetTarget(this);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fPlayOn->SetTarget(this);
	fFullScreen->SetTarget(this);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The smallest width, with everything that may go away gone. */
void
TransportControlGroup::GetPreferredSize(float* _width, float* _height)
{
	if (_width != NULL)
		*_width = _WidthWith(false, true, false) - 1;
	if (_height != NULL) {
		*_height = player_pixels(kTop, fSymbolScale)
			+ player_pixels(kSeekRow, fSymbolScale)
			+ player_pixels(kGap, fSymbolScale)
			+ player_pixels(TransportButton::kHeight, fSymbolScale)
			+ player_pixels(kSide, fSymbolScale) - 1;
	}
}


/*!	In a narrow window the peak meter goes first, then the volume gets
	shorter, then Stop goes. The place in the file and Play always stay.
*/
void
TransportControlGroup::FrameResized(float width, float height)
{
	BGroupView::FrameResized(width, height);
	_FitWidth(width + 1);
}
// SPDX-SnippetEnd


void
TransportControlGroup::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_PLAY:
			_TogglePlaying();
			break;
		case MSG_STOP:
			_Stop();
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case M_PLAY_ON:
			PlayOn();
			break;
		case M_FULL_SCREEN:
			ToggleFullScreen();
			break;
		// SPDX-SnippetEnd

		case MSG_REWIND:
			_Rewind();
			break;
		case MSG_FORWARD:
			_Forward();
			break;

		case MSG_SKIP_BACKWARDS:
			_SkipBackward();
			break;
		case MSG_SKIP_FORWARD:
			_SkipForward();
			break;

		case MSG_SET_VOLUME:
			_UpdateVolume();
			break;
		case MSG_SET_MUTE:
			_ToggleMute();
			break;

		case MSG_SEEK:
			_UpdatePosition();
			break;

		case MSG_DURATION_TOOLTIP:
		{
			BPoint tipPoint;
			fSeekSlider->GetMouse(&tipPoint, NULL, false);
			tipPoint.y = 0;
			fSeekSlider->ConvertToScreen(&tipPoint);
			BToolTipManager::Manager()->ShowTip(fPositionToolTip, tipPoint, this);
			break;
		}

		case MSG_SEEK_HOVER:
		{
			int32 value;
			if (message->FindInt32("value", &value) == B_OK) {
				bigtime_t position = TimePositionFor(value / (float)kPositionFactor);
				fPositionToolTip->Update(position, fDurationView->TimeDuration());
				Looper()->PostMessage(MSG_DURATION_TOOLTIP, this);
			}
			break;
		}

		default:
			BView::MessageReceived(message);
			break;
	}
}


// #pragma mark - default implementation for the virtuals


uint32
TransportControlGroup::EnabledButtons()
{
	return fLastEnabledButtons;
}


void TransportControlGroup::TogglePlaying() {}
void TransportControlGroup::Stop() {}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void TransportControlGroup::PlayOn() {}
void TransportControlGroup::ToggleFullScreen() {}
// SPDX-SnippetEnd
void TransportControlGroup::Rewind() {}
void TransportControlGroup::Forward() {}
void TransportControlGroup::SkipBackward() {}
void TransportControlGroup::SkipForward() {}
void TransportControlGroup::VolumeChanged(float value) {}
void TransportControlGroup::ToggleMute() {}
void TransportControlGroup::PositionChanged(float value) {}
bigtime_t TransportControlGroup::TimePositionFor(float value) { return 0; }

// #pragma mark -


float
TransportControlGroup::_LinearToExponential(float dbIn)
{
	float db = dbIn;
	if (db >= 0) {
		db = db * (pow(fabs(kVolumeDbMax), (1.0 / kVolumeDbExpPositive))
			/ fabs(kVolumeDbMax));
		db = pow(db, kVolumeDbExpPositive);
	} else {
		db = -db;
		db = db * (pow(fabs(kVolumeDbMin), (1.0 / kVolumeDbExpNegative))
			/ fabs(kVolumeDbMin));
		db = pow(db, kVolumeDbExpNegative);
		db = -db;
	}
	return db;
}


float
TransportControlGroup::_ExponentialToLinear(float dbIn)
{
	float db = dbIn;
	if (db >= 0) {
		db = pow(db, (1.0 / kVolumeDbExpPositive));
		db = db * (fabs(kVolumeDbMax) / pow(fabs(kVolumeDbMax),
			(1.0 / kVolumeDbExpPositive)));
	} else {
		db = -db;
		db = pow(db, (1.0 / kVolumeDbExpNegative));
		db = db * (fabs(kVolumeDbMin) / pow(fabs(kVolumeDbMin),
			(1.0 / kVolumeDbExpNegative)));
		db = -db;
	}
	return db;
}


float
TransportControlGroup::_DbToGain(float db)
{
	return pow(10.0, db / 20.0);
}


float
TransportControlGroup::_GainToDb(float gain)
{
	return 20.0 * log10(gain);
}


// #pragma mark -


void
TransportControlGroup::SetEnabled(uint32 buttons)
{
	if (!LockLooper())
		return;

	fLastEnabledButtons = buttons;

	fSeekSlider->SetEnabled(buttons & SEEK_ENABLED);
	fSeekSlider->SetToolTip((buttons & SEEK_ENABLED) != 0
		? fPositionToolTip : NULL);

	fVolumeSlider->SetEnabled(buttons & VOLUME_ENABLED);
	fMute->SetEnabled(buttons & VOLUME_ENABLED);

	if (fSkipBack)
		fSkipBack->SetEnabled(buttons & SKIP_BACK_ENABLED);
	if (fSkipForward)
		fSkipForward->SetEnabled(buttons & SKIP_FORWARD_ENABLED);
	if (fRewind)
		fRewind->SetEnabled(buttons & SEEK_BACK_ENABLED);
	if (fForward)
		fForward->SetEnabled(buttons & SEEK_FORWARD_ENABLED);

	fPlayPause->SetEnabled(buttons & PLAYBACK_ENABLED);
	fStop->SetEnabled(buttons & PLAYBACK_ENABLED);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fPlayOn->SetEnabled((buttons & PLAY_ON_ENABLED) != 0);
	fFullScreen->SetEnabled((buttons & FULL_SCREEN_ENABLED) != 0);
	// SPDX-SnippetEnd

	UnlockLooper();
}


// #pragma mark -


void
TransportControlGroup::SetPlaybackState(uint32 state)
{
	if (!LockLooper())
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bool playing = state == PLAYBACK_STATE_PLAYING;
	fPlayPause->SetGlyph(playing ? R5_GLYPH_PAUSE : R5_GLYPH_PLAY);
	fPlayPause->SetToolTip(playing ? B_TRANSLATE("Pause")
		: B_TRANSLATE("Play"));
	// SPDX-SnippetEnd

	UnlockLooper();
}


void
TransportControlGroup::SetSkippable(bool backward, bool forward)
{
	if (!LockLooper())
		return;

	if (fSkipBack)
		fSkipBack->SetEnabled(backward);
	if (fSkipForward)
		fSkipForward->SetEnabled(forward);

	UnlockLooper();
}


// #pragma mark -


void
TransportControlGroup::SetAudioEnabled(bool enabled)
{
	if (!LockLooper())
		return;

	fMute->SetEnabled(enabled);
	fVolumeSlider->SetEnabled(enabled);

	UnlockLooper();
}


void
TransportControlGroup::SetMuted(bool mute)
{
	if (!LockLooper())
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ShowMuted(mute);
	// SPDX-SnippetEnd

	UnlockLooper();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
TransportControlGroup::SetPlaysElsewhere(bool elsewhere)
{
	if (!LockLooper())
		return;

	fPlayOn->SetOn(elsewhere);

	UnlockLooper();
}
// SPDX-SnippetEnd


void
TransportControlGroup::SetVolume(float value)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Not under the hand: this may be an older value than the knob has. The
	// slider sends its place once more when it is let go.
	if (fVolumeSlider->IsTracking())
		return;
	// SPDX-SnippetEnd

	float db = _GainToDb(value);
	float exponential = _LinearToExponential(db);
	float gain = _DbToGain(exponential);
	int32 pos = (int32)(floorf(gain * kVolumeFactor + 0.5));

	fVolumeSlider->SetValue(pos);
}


void
TransportControlGroup::SetAudioChannelCount(int32 count)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fPeakView != NULL)
		fPeakView->SetChannelCount(count);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
TransportControlGroup::SetPosition(bigtime_t position, bigtime_t duration)
{
	fDurationView->Update(position, duration);
	fElapsedView->Update(position, duration);

	if (fSeekSlider->IsTracking())
		return;
	// The line and the times come from the same number, so they agree.
	fSeekSlider->SetPosition(duration > 0 ? (float)position / duration : 0);
}
// SPDX-SnippetEnd


float
TransportControlGroup::Position() const
{
	return fSeekSlider->Position();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Larger controls, for full screen. */
void
TransportControlGroup::SetSymbolScale(float scale)
{
	if (scale == fSymbolScale)
		return;

	fSymbolScale = scale;
	_UpdateMeasures();
}


/*!	For the bar over a film, which is dark in every theme. Call it when the
	view is in its window.
*/
void
TransportControlGroup::SetDark()
{
	TransportButton* buttons[] = { fSkipBack, fRewind, fPlayPause, fForward,
		fSkipForward, fStop, fFullScreen, fMute, fPlayOn };
	for (size_t i = 0; i < B_COUNT_OF(buttons); i++) {
		if (buttons[i] != NULL)
			buttons[i]->SetDark(true);
	}
}


/*!	The peak meter beside the volume; what does not fit stays away. */
void
TransportControlGroup::SetPeakViewShown(bool shown)
{
	if (fPeakView == NULL || fShowPeakView == shown)
		return;
	fShowPeakView = shown;
	_FitWidth(Bounds().Width() + 1);
}


/*!	With a film there is a button for full screen after Stop. In full screen
	it is the one that leaves it, the last on the right.
*/
void
TransportControlGroup::SetFullScreenButton(bool shown, bool isFullScreen)
{
	if (isFullScreen != fIsFullScreen) {
		fIsFullScreen = isFullScreen;
		fFullScreen->SetGlyph(isFullScreen ? R5_GLYPH_LEAVE_FULL_SCREEN
			: R5_GLYPH_FULL_SCREEN);
		fFullScreen->SetToolTip(isFullScreen
			? B_TRANSLATE("Leave full screen") : B_TRANSLATE("Full screen"));
		fControlLayout->RemoveItem(fFullScreenItem);
		int32 index = fControlLayout->CountItems();
		if (!isFullScreen)
			index = fControlLayout->IndexOfItem(fStopItem) + 1;
		fControlLayout->AddItem(index, fFullScreenItem, 0);
	}
	if (fShowFullScreen != shown) {
		fShowFullScreen = shown;
		fFullScreenItem->SetVisible(shown);
	}
	_FitWidth(Bounds().Width() + 1);
}


bool
TransportControlGroup::IsMuted() const
{
	return fVolumeSlider->IsMuted();
}
// SPDX-SnippetEnd


// #pragma mark -


void
TransportControlGroup::_TogglePlaying()
{
	TogglePlaying();
}


void
TransportControlGroup::_Stop()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SetPlaybackState(PLAYBACK_STATE_STOPPED);
	// SPDX-SnippetEnd
	Stop();
}


void
TransportControlGroup::_Rewind()
{
	Rewind();
}


void
TransportControlGroup::_Forward()
{
	Forward();
}


void
TransportControlGroup::_SkipBackward()
{
	SkipBackward();
}


void
TransportControlGroup::_SkipForward()
{
	SkipForward();
}


void
TransportControlGroup::_UpdateVolume()
{
	float pos = fVolumeSlider->Value() / (float)kVolumeFactor;
	float db = _ExponentialToLinear(_GainToDb(pos));
	float gain = _DbToGain(db);
	VolumeChanged(gain);
}


void
TransportControlGroup::_ToggleMute()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ShowMuted(!fVolumeSlider->IsMuted());
	// SPDX-SnippetEnd
	ToggleMute();
}


void
TransportControlGroup::_UpdatePosition()
{
	PositionChanged(fSeekSlider->Value() / (float)kPositionFactor);

	BMessage msg(MSG_DURATION_TOOLTIP);
	Window()->PostMessage(&msg, this);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - layout


void
TransportControlGroup::_ShowMuted(bool muted)
{
	fVolumeSlider->SetMuted(muted);
	fMute->SetGlyph(muted ? R5_GLYPH_VOLUME_OFF : R5_GLYPH_VOLUME);
	fMute->SetToolTip(muted ? B_TRANSLATE("Unmute") : B_TRANSLATE("Mute"));
}


void
TransportControlGroup::_UpdateMeasures()
{
	const float scale = fSymbolScale;
	const float side = player_pixels(kSide, scale);
	const float gap = player_pixels(kGap, scale);

	TransportButton* buttons[] = { fSkipBack, fRewind, fPlayPause, fForward,
		fSkipForward, fStop, fFullScreen, fMute, fPlayOn };
	for (size_t i = 0; i < B_COUNT_OF(buttons); i++) {
		if (buttons[i] != NULL)
			buttons[i]->SetScale(scale);
	}
	fSeekSlider->SetScale(scale);
	fVolumeSlider->SetScale(scale);
	fElapsedView->SetSymbolScale(scale);
	fDurationView->SetSymbolScale(scale);

	GroupLayout()->SetInsets(side, player_pixels(kTop, scale), side, side);
	GroupLayout()->SetSpacing(gap);
	const float row = player_pixels(kSeekRow, scale) - 1;
	fSeekLayout->SetExplicitMinSize(BSize(B_SIZE_UNSET, row));
	fSeekLayout->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, row));
	// 10 from the time to the line itself
	fSeekLayout->SetSpacing(player_pixels(10 - kGrip, scale));
	fControlLayout->SetSpacing(gap);
	fVolumeLayout->SetInsets(0, 0, player_pixels(1, scale), 0);
	if (fPeakView != NULL) {
		fPeakView->SetScale(scale);
		fPeakLayout->SetInsets(0, 0,
			player_pixels(kPeakSide, scale), 0);
	}
	_FitWidth(Bounds().Width() + 1);
}


/*!	The width of the row of buttons with these parts, and the sides. */
float
TransportControlGroup::_WidthWith(bool stop, bool smallVolume, bool peak)
{
	const float scale = fSymbolScale;
	int32 buttons = 2 + (stop ? 1 : 0) + (fShowFullScreen ? 1 : 0);
		// Play and Play on
	if (fSkipBack != NULL)
		buttons += 2;
	if (fRewind != NULL)
		buttons += 2;
	const float gap = player_pixels(kGap, scale);
	float width = 2 * player_pixels(kSide, scale)
		+ buttons * (player_pixels(TransportButton::kWidth, scale) + gap)
		+ player_pixels(TransportButton::kFlatWidth, scale)
		+ player_pixels(2 * kGrip + (smallVolume ? kVolumeSmall : kVolume),
			scale)
		+ player_pixels(1, scale);
	if (peak) {
		width += fPeakView->PreferredSize().width + 1
			+ player_pixels(kPeakSide, scale) + gap;
	}
	return width;
}


void
TransportControlGroup::_FitWidth(float width)
{
	const bool peak = fShowPeakView && width >= _WidthWith(true, false, true);
	const bool smallVolume = width < _WidthWith(true, false, false);
	const bool stop = width >= _WidthWith(true, true, false);

	if (fPeakItem != NULL && fPeakItem->IsVisible() != peak)
		fPeakItem->SetVisible(peak);
	if (fStopItem->IsVisible() != stop)
		fStopItem->SetVisible(stop);
	const BSize size(player_pixels(
		2 * kGrip + (smallVolume ? kVolumeSmall : kVolume), fSymbolScale) - 1,
		B_SIZE_UNSET);
	if (fVolumeSlider->ExplicitMinSize().width != size.width) {
		fVolumeSlider->SetExplicitMinSize(size);
		fVolumeSlider->SetExplicitMaxSize(size);
	}
}
// SPDX-SnippetEnd
