/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window that asks for the folder with the game files.
 */
#ifndef REDROCKS_FIRST_START_H
#define REDROCKS_FIRST_START_H


#include <FirstStartWindow.h>
#include <Messenger.h>
#include <String.h>

#include <string>
#include <vector>

#include "GameData.h"


class BFilePanel;


// To the application, with "folder" (string): it tries to read the files
// and sends the window kMsgFilesRead back when they are not good.
static const uint32 kMsgFolderChosen = 'rrfc';
// To the application: the window closed without a folder.
static const uint32 kMsgFolderCancelled = 'rrfx';


class FirstStart : public BAppearanceKit::BFirstStartWindow {
public:
								FirstStart();
	virtual						~FirstStart();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

			// Says what is wrong with the files. With the window locked.
			void				ShowProblem(const char* folder,
									FilesStatus status,
									const std::vector<std::string>& names);
			// The files are good: closes without a message.
			void				Finish();

private:
			void				_ChooseFolder();
			void				_Take(const entry_ref& ref);

			BFilePanel*			fPanel;
			bool				fDone;
};


#endif	// REDROCKS_FIRST_START_H
