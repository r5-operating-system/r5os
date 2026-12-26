/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: reads the game files and opens the window of the game, or the
 * one that asks for the files.
 */


#include <Application.h>
#include <Catalog.h>

#include <memory>
#include <new>

#include <AboutPanel.h>

#include "FirstStart.h"
#include "RedRocksWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RedRocksApp"


static const char* const kSignature = "application/x-vnd.R5-RedRocks";


class RedRocksApp : public BApplication {
public:
	RedRocksApp()
		:
		BApplication(kSignature)
	{
	}

	virtual void ReadyToRun()
	{
		fSettings.Load();
		if (fSettings.folder.IsEmpty() || !_Open(fSettings.folder))
			_AskForFiles();
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgFolderChosen:
				_Open(message->GetString("folder", ""));
				break;
			case kMsgFolderCancelled:
				fFirstStart = BMessenger();
				// Back to the game when it had its files.
				if (!fHadGame || !_Open(fSettings.folder))
					PostMessage(B_QUIT_REQUESTED);
				break;
			case kMsgOtherFiles:
				// The window saved its game before it closed.
				fSettings.Load();
				fHadGame = true;
				_AskForFiles();
				break;
			default:
				BApplication::MessageReceived(message);
				break;
		}
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
			B_TRANSLATE_SYSTEM_NAME("Red Rocks"), kSignature);
		about->SetDescription(B_TRANSLATE("Plays the first Commander Keen "
			"episode with your own files. Red Rocks itself has no pictures, "
			"levels, sounds or texts of the game."));
		about->AddInfo(B_TRANSLATE("Program"),
			"R5 Operating System Contributors");
		about->AddInfo(B_TRANSLATE("License"), "MIT");
		about->Show();
	}

private:
	// Reads the files in the folder. True when the game is open.
	bool _Open(const char* folder)
	{
		std::unique_ptr<GameData> data(new GameData);
		std::vector<std::string> names;
		FolderSource source(folder);
		const FilesStatus status = load_game_data(source, *data, names);
		if (status != kFilesGood) {
			fProblem = status;
			fNames = names;
			if (FirstStart* window = _LockFirstStart()) {
				window->ShowProblem(folder, status, names);
				window->Unlock();
			}
			return false;
		}
		fProblem = kFilesGood;
		if (fSettings.folder != folder) {
			fSettings.folder = folder;
			fSettings.Save();
		}
		// The new window first: without one the application could end.
		(new RedRocksWindow(std::move(data), fSettings))->Show();
		if (FirstStart* window = _LockFirstStart())
			window->Finish();
		fFirstStart = BMessenger();
		return true;
	}

	void _AskForFiles()
	{
		if (fFirstStart.IsValid())
			return;
		FirstStart* window = new FirstStart();
		fFirstStart = BMessenger(window);
		if (fProblem != kFilesGood) {
			// The folder of the last time is gone, or not as it was.
			window->ShowProblem(fSettings.folder, fProblem, fNames);
			fProblem = kFilesGood;
		}
		window->Show();
	}

	// NULL when the person closed it already.
	FirstStart* _LockFirstStart()
	{
		if (!fFirstStart.LockTarget())
			return NULL;
		BLooper* window;
		fFirstStart.Target(&window);
		return static_cast<FirstStart*>(window);
	}

	Settings					fSettings;
	BMessenger					fFirstStart;
	bool						fHadGame = false;
	FilesStatus					fProblem = kFilesGood;
	std::vector<std::string>	fNames;
};


int
main()
{
	RedRocksApp app;
	app.Run();
	return 0;
}
