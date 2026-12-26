/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The application of a game, and its About.
 */
#ifndef GAME_APP_H
#define GAME_APP_H


#include <Application.h>
#include <String.h>


class GameWindow;

namespace BAppearanceKit {
	class BAboutPanel;
}


class GameApp : public BApplication {
public:
								// `name` is the name on the screen.
								GameApp(const char* signature,
									const char* name);

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();

protected:
	virtual	GameWindow*			MakeWindow() = 0;
			// What the game is, and who made what it comes from.
	virtual	void				FillAbout(
									BAppearanceKit::BAboutPanel* about) = 0;

private:
			BString				fSignature;
			BString				fName;
};


#endif	// GAME_APP_H
