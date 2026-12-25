/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the application.
 */
#ifndef TIN_ROCKET_APP_H
#define TIN_ROCKET_APP_H


#include <Application.h>


class FolderWindow;
class TinRocketWindow;

namespace TinRocket {
	struct FilesReport;
	struct GameData;
}


class TinRocketApp : public BApplication {
public:
								TinRocketApp();

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_StartGame(TinRocket::GameData* data);
			void				_AskFolder(const char* folder,
									const TinRocket::FilesReport* report);

			FolderWindow*		fFolderWindow;
			TinRocketWindow*	fGameWindow;
};


#endif	// TIN_ROCKET_APP_H
