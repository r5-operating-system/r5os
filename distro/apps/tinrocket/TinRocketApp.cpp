/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the application, and About Tin Rocket.
 */


#include "TinRocketApp.h"

#include <AboutWindow.h>
#include <Catalog.h>

#include <R5UI.h>

#include "FolderWindow.h"
#include "GameAbout.h"
#include "SavedGames.h"
#include "TinRocketWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TinRocketApp"


using namespace TinRocket;


static const char* const kSignature = "application/x-vnd.R5-TinRocket";


TinRocketApp::TinRocketApp()
	:
	BApplication(kSignature),
	fFolderWindow(NULL),
	fGameWindow(NULL)
{
}


void
TinRocketApp::ReadyToRun()
{
	BString folder = load_game_folder();
	if (folder.IsEmpty()) {
		_AskFolder(NULL, NULL);
		return;
	}
	GameData* data = new GameData();
	FilesReport report = load_game_files(folder.String(), *data);
	if (report.result == kFilesRead) {
		_StartGame(data);
		return;
	}
	delete data;
	_AskFolder(folder.String(), &report);
}


void
TinRocketApp::_StartGame(GameData* data)
{
	if (fGameWindow != NULL && fGameWindow->Lock()) {
		// Saved first: the new window reads the same settings.
		fGameWindow->Finish();
		fGameWindow->Quit();
	}
	fGameWindow = new TinRocketWindow(data);
	fGameWindow->Show();
}


void
TinRocketApp::_AskFolder(const char* folder, const FilesReport* report)
{
	if (fFolderWindow != NULL) {
		fFolderWindow->Activate();
		return;
	}
	fFolderWindow = new FolderWindow();
	if (report != NULL)
		fFolderWindow->ShowReport(folder, *report);
	fFolderWindow->Show();
}


void
TinRocketApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFolderRead:
		{
			fFolderWindow = NULL;
			void* data;
			if (message->FindPointer("data", &data) != B_OK)
				break;
			save_game_folder(message->GetString("folder", ""));
			_StartGame((GameData*)data);
			break;
		}
		case kMsgFolderClosed:
			fFolderWindow = NULL;
			if (fGameWindow == NULL)
				PostMessage(B_QUIT_REQUESTED);
			break;
		case kMsgOtherFolder:
			_AskFolder(NULL, NULL);
			break;
		case kMsgGameAboutR5:
			r5_settings_open_page("about");
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
TinRocketApp::AboutRequested()
{
	BAboutWindow* about = make_game_about_window(
		B_TRANSLATE_SYSTEM_NAME("Tin Rocket"), kSignature,
		B_TRANSLATE("About R5"));
	about->AddDescription(B_TRANSLATE("Plays the first Commander Keen episode "
		"with your own files.\n\n"
		"Tin Rocket has no files of the game: you need your own copy. It "
		"reads them where they are and changes nothing in them.\n\n"
		"Commander Keen belongs to its owners, who have nothing to do with "
		"Tin Rocket. Part of R5 Operating System."));
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Tin Rocket is free software under the "
		"MIT license."));
	about->Show();
}


int
main()
{
	TinRocketApp app;
	app.Run();
	return 0;
}
