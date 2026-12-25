/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: asks for the folder with the person's own game files.
 */


#include "FolderWindow.h"

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <Roster.h>

#include <ActionCard.h>
#include <Note.h>
#include <PageHeader.h>
#include <R5Icons.h>
#include <WindowEffects.h>

#include <math.h>
#include <algorithm>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderWindow"


using namespace TinRocket;
using BAppearanceKit::BActionCard;
using BAppearanceKit::BNote;
using BAppearanceKit::BPageHeader;


namespace {


enum {
	kMsgChoose		= 'tfch',
	kMsgChosen		= 'tfcs',
	kMsgCancel		= 'tfcn'
};

const size_t kNamesShown = 8;


// A size for a font size of 13, in the font in use.
float
scaled(float size)
{
	return roundf(be_plain_font->Size() / 13 * size);
}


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
				"the game. Tin Rocket knows only one version.");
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
	BWindow(BRect(0, 0, 520, 260), B_TRANSLATE_SYSTEM_NAME("Tin Rocket"),
		B_TITLED_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fPanel(NULL),
	fFinished(false)
{
	BAppearanceKit::set_window_glass(this, true);

	BPageHeader* header = new BPageHeader("header");
	header->SetTitle(B_TRANSLATE_SYSTEM_NAME("Tin Rocket"));
	header->SetSubtitle(B_TRANSLATE("Plays the first Commander Keen episode "
		"with your own files."));
	app_info info;
	if (be_app->GetAppInfo(&info) == B_OK) {
		BPath path(&info.ref);
		BBitmap* icon = r5_file_icon_bitmap(path.Path(), scaled(48));
		if (icon != NULL)
			header->SetIcon(icon);
		delete icon;
	}

	BActionCard* card = new BActionCard("choose", new BMessage(kMsgChoose));
	card->SetTitle(B_TRANSLATE("Choose the folder with your game files"));
	card->SetSummary(B_TRANSLATE("Or drop the folder on this window. The "
		"files stay where they are."));
	card->SetExplicitMinSize(BSize(scaled(440), B_SIZE_UNSET));
	BBitmap* icon = r5_mime_icon_bitmap("application/x-vnd.Be-directory",
		scaled(44));
	if (icon != NULL)
		card->SetIcon(icon);
	delete icon;

	fNote = new BNote("");
	fNote->Hide();
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(kMsgCancel));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(header)
		.Add(card)
		.Add(fNote)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.End();
	AddShortcut('O', B_COMMAND_KEY, new BMessage(kMsgChoose));
	card->MakeFocus(true);

	_FitHeight();
	CenterOnScreen();
}


FolderWindow::~FolderWindow()
{
	delete fPanel;
}


void
FolderWindow::ShowReport(const char* folder, const FilesReport& report)
{
	fNote->SetText(describe(folder, report));
	if (fNote->IsHidden(fNote))
		fNote->Show();
	_FitHeight();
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
FolderWindow::_FitHeight()
{
	// The window follows its layout, so that Cancel stays inside while the
	// note shows.
	BLayout* layout = GetLayout();
	const float width = std::max(Bounds().Width(), layout->MinSize().width);
	float height = layout->PreferredSize().height;
	if (layout->HasHeightForWidth()) {
		float minimum;
		float maximum;
		layout->GetHeightForWidth(width, &minimum, &maximum, &height);
	}
	ResizeTo(width, ceilf(std::max(height, layout->MinSize().height)));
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
		case kMsgCancel:
			PostMessage(B_QUIT_REQUESTED);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}
