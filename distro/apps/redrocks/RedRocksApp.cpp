/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the application, and About Red Rocks.
 */


#include "RedRocksApp.h"

#include <AboutWindow.h>
#include <Catalog.h>

#include <R5UI.h>

#include "FolderWindow.h"
#include "GameAbout.h"
#include "SavedGames.h"
#include "RedRocksWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RedRocksApp"


using namespace RedRocks;


static const char* const kSignature = "application/x-vnd.R5-RedRocks";


RedRocksApp::RedRocksApp()
	:
	BApplication(kSignature),
	fFolderWindow(NULL),
	fGameWindow(NULL)
{
}


void
RedRocksApp::ReadyToRun()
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
RedRocksApp::_StartGame(GameData* data)
{
	if (fGameWindow != NULL && fGameWindow->Lock()) {
		// Saved first: the new window reads the same settings.
		fGameWindow->Finish();
		fGameWindow->Quit();
	}
	fGameWindow = new RedRocksWindow(data);
	fGameWindow->Show();
}


void
RedRocksApp::_AskFolder(const char* folder, const FilesReport* report)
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
RedRocksApp::MessageReceived(BMessage* message)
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
RedRocksApp::AboutRequested()
{
	BAboutWindow* about = make_game_about_window(
		B_TRANSLATE_SYSTEM_NAME("Red Rocks"), kSignature,
		B_TRANSLATE("About R5"));
	about->AddDescription(B_TRANSLATE("Plays the first Commander Keen episode "
		"with your own files.\n\n"
		"Red Rocks has no files of the game: you need your own copy. It "
		"reads them where they are and changes nothing in them.\n\n"
		"Commander Keen belongs to its owners, who have nothing to do with "
		"Red Rocks. Part of R5 Operating System."));
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Red Rocks is free software under the "
		"MIT license."));
	about->Show();
}


int
main()
{
	RedRocksApp app;
	app.Run();
	return 0;
}
