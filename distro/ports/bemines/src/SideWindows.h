/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small windows of BeMines: a field of your own size, the
 * achievements and the help.
 */
#ifndef SIDE_WINDOWS_H
#define SIDE_WINDOWS_H


#include <Messenger.h>
#include <Window.h>

#include "Achievements.h"


class BSpinner;


enum {
	kMsgCustomLevel = 'bmcl',
		// "width", "height", "mines": int32
	kMsgResetAchievements = 'bmra'
};


class CustomWindow : public BWindow {
public:
								CustomWindow(BWindow* game, int32 width,
									int32 height, int32 mines,
									int32 maxWidth, int32 maxHeight);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_UpdateMines();

			BMessenger			fGame;
			BSpinner*			fWidth;
			BSpinner*			fHeight;
			BSpinner*			fMines;
};


class AchievementsWindow : public BWindow {
public:
								AchievementsWindow(BWindow* game,
									const Achievements& achievements);

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fGame;
};


class HelpWindow : public BWindow {
public:
								HelpWindow(BWindow* game);
};


#endif	// SIDE_WINDOWS_H
