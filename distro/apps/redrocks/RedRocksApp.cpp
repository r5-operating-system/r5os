/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the application, and About Red Rocks.
 */


#include "RedRocksApp.h"

#include <AboutPanel.h>
#include <Catalog.h>

#include "FolderWindow.h"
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
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
RedRocksApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
		B_TRANSLATE_SYSTEM_NAME("Red Rocks"), kSignature);
	about->SetDescription(B_TRANSLATE("Plays the first Commander Keen episode "
		"with your own files."));
	about->AddInfo(B_TRANSLATE("Your own files"), B_TRANSLATE(
		"You need your own copy of the game.\n"
		"Its files are read where they are\n"
		"and are not changed."));
	about->AddInfo(B_TRANSLATE("Commander Keen"), B_TRANSLATE(
		"Commander Keen belongs to its\n"
		"owners, who have nothing to do\n"
		"with Red Rocks."));
	about->AddInfo(B_TRANSLATE("Copyright"),
		"2026 R5 Operating System\nContributors");
	about->AddInfo(B_TRANSLATE("License"), "MIT");
	about->Show();
}


int
main()
{
	RedRocksApp app;
	app.Run();
	return 0;
}
