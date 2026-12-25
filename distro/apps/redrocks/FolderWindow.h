/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: asks for the folder with the person's own game files, the
 * first time and whenever another one is wanted. The window is libr5ui's
 * first start window, as in vkQuake2 (docs/design/RED-ROCKS.md).
 */
#ifndef FOLDER_WINDOW_H
#define FOLDER_WINDOW_H


#include <FirstStartWindow.h>

#include "GameFiles.h"


class BFilePanel;


// To be_app. kMsgFolderRead: "folder" (string) and "data" (pointer), a
// RedRocks::GameData that is the receiver's from then on.
enum {
	kMsgFolderRead		= 'tfrd',
	kMsgFolderClosed	= 'tfcl'
};


class FolderWindow : public BAppearanceKit::BFirstStartWindow {
public:
								FolderWindow();
	virtual						~FolderWindow();

			// Says what is wrong with `folder`.
			void				ShowReport(const char* folder,
									const RedRocks::FilesReport& report);

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_ChooseFolder();
			void				_TryFolder(const BMessage* message);

			BFilePanel*			fPanel;
			bool				fFinished;
};


#endif	// FOLDER_WINDOW_H
