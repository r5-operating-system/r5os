/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The controls over a film in full screen: a window of its own above the
 * player window, so the film goes on behind the glass. Dark in every theme,
 * with a graphics card and without one.
 *
 * It has a thread of its own. The player window only posts to it, except
 * when it quits it: the bar locks the playlist and the controller, and the
 * player window may hold those.
 */
#ifndef FULL_SCREEN_BAR_H
#define FULL_SCREEN_BAR_H


#include <Messenger.h>
#include <Window.h>


class Controller;
class ControllerObserver;
class ControllerView;
class Playlist;


class FullScreenBar : public BWindow {
public:
								FullScreenBar(BWindow* player,
									Controller* controller,
									Playlist* playlist, bool muted);
	virtual						~FullScreenBar();

	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

	// These post.
			void				ShowOver(BRect screen, float scale);
			void				Leave();
			void				SetEnabledButtons(uint32 buttons);
			void				SetPeakViewShown(bool shown);
			void				SetAudioChannelCount(int32 count);

			// For Controller::SetPeakListener()
			BHandler*			PeakListener() const;

	// Where it is on a screen
	static	BRect				FrameOver(BRect screen, float scale);

private:
			void				_SetLook();

			BMessenger			fPlayer;
			Controller*			fController;
			ControllerObserver*	fObserver;
			ControllerView*		fControls;
};


#endif	// FULL_SCREEN_BAR_H
