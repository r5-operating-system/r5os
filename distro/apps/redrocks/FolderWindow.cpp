/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: asks for the folder with the person's own game files.
 */


#include "FolderWindow.h"

#include <Application.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <Path.h>

#include <ActionCard.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderWindow"


using namespace RedRocks;
using BAppearanceKit::BActionCard;


namespace {


enum {
	kMsgChoose		= 'tfch',
	kMsgChosen		= 'tfcs'
};

const size_t kNamesShown = 8;


BString
list_names(const std::vector<std::string>& names)
{
	BString list;
	for (size_t i = 0; i < names.size() && i < kNamesShown; i++) {
		if (i > 0)
			list << ", ";
		list << names[i].c_str();
	}
	if (names.size() > kNamesShown)
		list << B_UTF8_ELLIPSIS;
	return list;
}


BString
describe(const char* folder, const FilesReport& report)
{
	BString text;
	switch (report.result) {
		case kFilesNoFolder:
			text = B_TRANSLATE("The folder \"%folder%\" cannot be opened. It "
				"may be gone, or on a disk that is not there.");
			break;
		case kFilesMissing:
			text = B_TRANSLATE("Files missing in \"%folder%\":\n%files%");
			break;
		case kFilesDamaged:
			text = B_TRANSLATE("%files% in \"%folder%\" is damaged, or is not "
				"a file of this game.");
			break;
		case kFilesOtherVersion:
			text = B_TRANSLATE("%files% in \"%folder%\" is another version of "
				"the game. Red Rocks knows only one version.");
			break;
		default:
			break;
	}
	BPath path(folder);
	text.ReplaceAll("%files%", list_names(report.names));
	text.ReplaceAll("%folder%", path.InitCheck() == B_OK ? path.Leaf()
		: folder);
	return text;
}


}	// namespace


FolderWindow::FolderWindow()
	:
	BFirstStartWindow(B_TRANSLATE_SYSTEM_NAME("Red Rocks"),
		B_TRANSLATE_SYSTEM_NAME("Red Rocks"),
		B_TRANSLATE("Plays the first Commander Keen episode with your own "
			"files."), B_TRANSLATE("Cancel")),
	fPanel(NULL),
	fFinished(false)
{
	BActionCard* card = AddCard("choose",
		B_TRANSLATE("Choose the folder with your game files"),
		B_TRANSLATE("It has KEEN1.EXE and the files that end in .CK1. You can "
			"also drop it on this window."), "application/x-vnd.Be-directory",
		new BMessage(kMsgChoose));
	AddShortcut('O', B_COMMAND_KEY, new BMessage(kMsgChoose));
	card->MakeFocus(true);
}


FolderWindow::~FolderWindow()
{
	delete fPanel;
}


void
FolderWindow::ShowReport(const char* folder, const FilesReport& report)
{
	SetNote(describe(folder, report));
}


bool
FolderWindow::QuitRequested()
{
	if (!fFinished)
		be_app->PostMessage(kMsgFolderClosed);
	return true;
}


void
FolderWindow::_ChooseFolder()
{
	if (fPanel == NULL) {
		BMessenger target(this);
		BMessage chosen(kMsgChosen);
		fPanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
			B_DIRECTORY_NODE, false, &chosen);
		fPanel->Window()->SetTitle(B_TRANSLATE("Choose the folder with your "
			"game files"));
	}
	fPanel->Show();
}


void
FolderWindow::_TryFolder(const BMessage* message)
{
	entry_ref ref;
	if (message->FindRef("refs", &ref) != B_OK)
		return;
	// One of the files stands for its folder.
	BEntry entry(&ref, true);
	if (entry.InitCheck() == B_OK && !entry.IsDirectory())
		entry.GetParent(&entry);
	BPath path;
	if (entry.GetPath(&path) != B_OK)
		return;

	GameData* data = new GameData();
	FilesReport report = load_game_files(path.Path(), *data);
	if (report.result != kFilesRead) {
		delete data;
		ShowReport(path.Path(), report);
		return;
	}
	BMessage read(kMsgFolderRead);
	read.AddString("folder", path.Path());
	read.AddPointer("data", data);
	if (be_app->PostMessage(&read) != B_OK) {
		delete data;
		return;
	}
	fFinished = true;
	PostMessage(B_QUIT_REQUESTED);
}


void
FolderWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChoose:
			_ChooseFolder();
			break;
		case kMsgChosen:
		case B_SIMPLE_DATA:
		case B_REFS_RECEIVED:
			_TryFolder(message);
			break;
		default:
			BFirstStartWindow::MessageReceived(message);
			break;
	}
}
