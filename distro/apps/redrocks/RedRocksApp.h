/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the application.
 */
#ifndef RED_ROCKS_APP_H
#define RED_ROCKS_APP_H


#include <Application.h>


class FolderWindow;
class RedRocksWindow;

namespace RedRocks {
	struct FilesReport;
	struct GameData;
}


class RedRocksApp : public BApplication {
public:
								RedRocksApp();

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_StartGame(RedRocks::GameData* data);
			void				_AskFolder(const char* folder,
									const RedRocks::FilesReport* report);

			FolderWindow*		fFolderWindow;
			RedRocksWindow*	fGameWindow;
};


#endif	// RED_ROCKS_APP_H
