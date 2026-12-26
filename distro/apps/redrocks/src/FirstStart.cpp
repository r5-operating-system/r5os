/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window that asks for the folder with the game files.
 */


#include "FirstStart.h"

#include <Application.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <Path.h>
#include <Window.h>

#include <ActionCard.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FirstStart"


static const uint32 kMsgChoose = 'rrch';
static const uint32 kMsgPicked = 'rrpk';

static const size_t kMostNames = 4;
	// in the note; more are counted


FirstStart::FirstStart()
	:
	BFirstStartWindow(B_TRANSLATE_SYSTEM_NAME("Red Rocks"),
		B_TRANSLATE_SYSTEM_NAME("Red Rocks"),
		B_TRANSLATE("Plays the first Commander Keen episode with your own "
			"files."), B_TRANSLATE("Cancel")),
	fPanel(NULL),
	fDone(false)
{
	AddCard("folder", B_TRANSLATE("Choose the folder with your game files"),
		B_TRANSLATE("It has KEEN1.EXE and the files that end in .CK1. You "
			"can also drop the folder here."),
		"application/x-vnd.Be-directory", new BMessage(kMsgChoose));
}


FirstStart::~FirstStart()
{
	delete fPanel;
}


bool
FirstStart::QuitRequested()
{
	if (!fDone)
		be_app->PostMessage(kMsgFolderCancelled);
	return true;
}


void
FirstStart::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChoose:
			_ChooseFolder();
			break;

		case kMsgPicked:
		case B_SIMPLE_DATA:
		case B_REFS_RECEIVED:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) == B_OK)
				_Take(ref);
			break;
		}

		default:
			BFirstStartWindow::MessageReceived(message);
			break;
	}
}


void
FirstStart::_ChooseFolder()
{
	if (fPanel == NULL) {
		BMessenger target(this);
		BMessage picked(kMsgPicked);
		fPanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
			B_DIRECTORY_NODE, false, &picked);
		if (fPanel->Window()->Lock()) {
			fPanel->Window()->SetTitle(
				B_TRANSLATE("Choose the folder with your game files"));
			fPanel->Window()->Unlock();
		}
	}
	fPanel->Show();
}


void
FirstStart::_Take(const entry_ref& ref)
{
	// The folder, or one of the files in it.
	BEntry entry(&ref, true);
	if (entry.InitCheck() != B_OK || !entry.Exists())
		return;
	if (!entry.IsDirectory() && entry.GetParent(&entry) != B_OK)
		return;
	BPath path;
	if (entry.GetPath(&path) != B_OK)
		return;
	BMessage chosen(kMsgFolderChosen);
	chosen.AddString("folder", path.Path());
	be_app->PostMessage(&chosen);
}


void
FirstStart::ShowProblem(const char* folder, FilesStatus status,
	const std::vector<std::string>& names)
{
	BString text;
	switch (status) {
		case kFilesMissing:
			text = B_TRANSLATE("These files are not in the folder %folder%: "
				"%files%");
			break;
		case kFilesDamaged:
			text = B_TRANSLATE("These files in the folder %folder% cannot be read. "
				"They may be damaged: %files%");
			break;
		case kFilesOtherVersion:
			text = B_TRANSLATE("The files in the folder %folder% are of another "
				"version of the game. Red Rocks plays version 1.34 of the "
				"first episode.");
			break;
		case kFilesGood:
			break;
	}
	BString files;
	for (size_t i = 0; i < names.size() && i < kMostNames; i++)
		files << (i > 0 ? ", " : "") << names[i].c_str();
	if (names.size() > kMostNames) {
		BString more(B_TRANSLATE_COMMENT("%files% and %count% more",
			"After the names of some files"));
		more.ReplaceFirst("%files%", files);
		BString count;
		count << (int32)(names.size() - kMostNames);
		more.ReplaceFirst("%count%", count);
		files = more;
	}
	text.ReplaceFirst("%files%", files);
	text.ReplaceFirst("%folder%", BPath(folder).Leaf());
	SetNote(text);
}


void
FirstStart::Finish()
{
	fDone = true;
	Quit();
}
