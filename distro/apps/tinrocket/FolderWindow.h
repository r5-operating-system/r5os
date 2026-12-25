/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: asks for the folder with the person's own game files, the
 * first time and whenever another one is wanted. It looks like the first
 * window of vkQuake2 (docs/design/TIN-ROCKET.md).
 */
#ifndef FOLDER_WINDOW_H
#define FOLDER_WINDOW_H


#include <Window.h>

#include "GameFiles.h"


class BFilePanel;

namespace BAppearanceKit {
	class BNote;
}


// To be_app. kMsgFolderRead: "folder" (string) and "data" (pointer), a
// TinRocket::GameData that is the receiver's from then on.
enum {
	kMsgFolderRead		= 'tfrd',
	kMsgFolderClosed	= 'tfcl'
};


class FolderWindow : public BWindow {
public:
								FolderWindow();
	virtual						~FolderWindow();

			// Says what is wrong with `folder`.
			void				ShowReport(const char* folder,
									const TinRocket::FilesReport& report);

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_ChooseFolder();
			void				_TryFolder(const BMessage* message);
			void				_FitHeight();

			BAppearanceKit::BNote* fNote;
			BFilePanel*			fPanel;
			bool				fFinished;
};


#endif	// FOLDER_WINDOW_H
