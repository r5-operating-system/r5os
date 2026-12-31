/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "FullScreenBar.h"

#include <Themes.h>
#include <View.h>
#include <WindowEffects.h>

#include "AudioProducer.h"
#include "Controller.h"
#include "ControllerObserver.h"
#include "ControllerView.h"
#include "PeakView.h"
#include "TransportButton.h"


using namespace BAppearanceKit;


static const rgb_color kPanel = { 44, 50, 62, 255 };
static const rgb_color kEdge = { 66, 71, 82, 255 };
// from the sides and the bottom of the screen, at font size 12
static const float kMargin = 24;
static const bigtime_t kFadeIn = 150000;
static const bigtime_t kFadeOut = 300000;


enum {
	MSG_SHOW_OVER	= 'fbsh',
	MSG_LEAVE		= 'fbhi',
	MSG_ENABLED		= 'fben',
	MSG_SHOW_PEAK	= 'fbpk',
	MSG_CHANNELS	= 'fbch'
};


/*!	The panel and its line; the compositor carries the line round the corners
	where they are round.
*/
class FullScreenBarView : public BView {
public:
	FullScreenBarView(BRect frame)
		:
		BView(frame, "bar", B_FOLLOW_ALL,
			B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
	{
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		SetHighColor(kEdge);
		StrokeRect(Bounds());
	}
};


/*!	The view and every view in it dark, and glass where the desktop has it. */
static void
make_dark(BView* view)
{
	view->SetViewColor(kPanel);
	view->SetLowColor(kPanel);
	set_view_glass(view, true);
	view->Invalidate();
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		make_dark(child);
}


static float
bar_height(float scale)
{
	return player_pixels(8, scale) + player_pixels(20, scale)
		+ player_pixels(6, scale)
		+ player_pixels(TransportButton::kHeight, scale)
		+ player_pixels(12, scale) + 2;
}


FullScreenBar::FullScreenBar(BWindow* player, Controller* controller,
	Playlist* playlist, bool muted)
	:
	BWindow(BRect(0, 0, 600, bar_height(1) - 1), "MediaPlayer controls",
		B_NO_BORDER_WINDOW_LOOK, B_FLOATING_SUBSET_WINDOW_FEEL,
		B_AVOID_FOCUS | B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_ASYNCHRONOUS_CONTROLS),
	fPlayer(player),
	fController(controller),
	fObserver(new ControllerObserver(this, OBSERVE_PLAYBACK_STATE_CHANGES
		| OBSERVE_POSITION_CHANGES | OBSERVE_VOLUME_CHANGES))
{
	AddToSubset(player);

	BView* root = new FullScreenBarView(Bounds());
	AddChild(root);
	fControls = new ControllerView(BRect(), controller, playlist, fPlayer);
	root->AddChild(fControls);
	fControls->MoveTo(1, 1);
	fControls->ResizeTo(Bounds().Width() - 2, Bounds().Height() - 2);
	fControls->SetResizingMode(B_FOLLOW_ALL);
	fControls->SetFullScreenButton(true, true);
	fControls->SetDark();
	fControls->GetPeakView()->SetPeakNotificationWhat(MSG_PEAK_NOTIFICATION);

	// First the listener, so that no change gets lost in between.
	controller->AddListener(fObserver);
	fControls->SetMuted(muted);
	fControls->SetVolume(controller->Volume());
	fControls->SetPlaybackState(controller->PlaybackState());
	const bigtime_t duration = controller->TimeDuration();
	const bigtime_t position = controller->TimePosition();
	fControls->SetPosition(duration > 0 ? (float)position / duration : 0,
		position, duration);

	_SetLook();
	set_window_transition(this, B_SLIDE_NONE, 0, kFadeIn, kFadeOut);

	// The thread runs from here on, without a window on the screen.
	Hide();
	Show();
}


FullScreenBar::~FullScreenBar()
{
	fController->RemoveListener(fObserver);
	delete fObserver;
}


/*!	Files that are dropped here, and the wheel, are for the player. */
void
FullScreenBar::DispatchMessage(BMessage* message, BHandler* handler)
{
	if (message->what == B_MOUSE_WHEEL_CHANGED || message->WasDropped()) {
		fPlayer.SendMessage(message);
		return;
	}
	BWindow::DispatchMessage(message, handler);
}


void
FullScreenBar::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_SHOW_OVER:
		{
			BRect screen;
			if (message->FindRect("screen", &screen) != B_OK)
				break;
			const float scale = message->GetFloat("scale", 1);
			fControls->SetSymbolScale(scale);
			const BRect frame = FrameOver(screen, scale);
			MoveTo(frame.LeftTop());
			ResizeTo(frame.Width(), frame.Height());
			while (IsHidden())
				Show();
			break;
		}
		case MSG_LEAVE:
			if (!IsHidden())
				Hide();
			break;
		case MSG_ENABLED:
			fControls->SetEnabled(message->GetUInt32("buttons", 0));
			break;
		case MSG_SHOW_PEAK:
			fControls->SetPeakViewShown(message->GetBool("shown", false));
			break;
		case MSG_CHANNELS:
			fControls->SetAudioChannelCount(message->GetInt32("count", 2));
			break;

		case MSG_CONTROLLER_PLAYBACK_STATE_CHANGED:
			fControls->SetPlaybackState(message->GetInt32("state", 0));
			break;
		case MSG_CONTROLLER_POSITION_CHANGED:
			fControls->SetPosition(message->GetFloat("position", 0),
				fController->TimePosition(), fController->TimeDuration());
			break;
		case MSG_CONTROLLER_VOLUME_CHANGED:
			fControls->SetVolume(message->GetFloat("volume", 1));
			break;
		case MSG_CONTROLLER_MUTED_CHANGED:
			fControls->SetMuted(message->GetBool("muted", false));
			break;

		case B_WINDOW_EFFECTS_CHANGED:
		case B_COLORS_UPDATED:
			BWindow::MessageReceived(message);
			_SetLook();
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


/*!	It stays as long as its player window, which deletes it. */
bool
FullScreenBar::QuitRequested()
{
	return false;
}


void
FullScreenBar::ShowOver(BRect screen, float scale)
{
	BMessage message(MSG_SHOW_OVER);
	message.AddRect("screen", screen);
	message.AddFloat("scale", scale);
	PostMessage(&message);
}


void
FullScreenBar::Leave()
{
	PostMessage(MSG_LEAVE);
}


void
FullScreenBar::SetEnabledButtons(uint32 buttons)
{
	BMessage message(MSG_ENABLED);
	message.AddUInt32("buttons", buttons);
	PostMessage(&message);
}


void
FullScreenBar::SetPeakViewShown(bool shown)
{
	BMessage message(MSG_SHOW_PEAK);
	message.AddBool("shown", shown);
	PostMessage(&message);
}


void
FullScreenBar::SetAudioChannelCount(int32 count)
{
	BMessage message(MSG_CHANNELS);
	message.AddInt32("count", count);
	PostMessage(&message);
}


BHandler*
FullScreenBar::PeakListener() const
{
	return fControls->GetPeakView();
}


BRect
FullScreenBar::FrameOver(BRect screen, float scale)
{
	const float margin = player_pixels(kMargin);
	screen.InsetBy(margin, margin);
	screen.top = screen.bottom - bar_height(scale) + 1;
	return screen;
}


void
FullScreenBar::_SetLook()
{
	const float radius = theme_corner_radius(B_THEME_CORNER_CARD);
	set_window_glass(this, true);
	set_window_corner_radius(this, radius);
	set_window_edge_line(this, kEdge, radius > 0 ? 1 : 0);
	set_window_shadow(this, B_WINDOW_SHADOW_FULL);
	make_dark(ChildAt(0));
}
