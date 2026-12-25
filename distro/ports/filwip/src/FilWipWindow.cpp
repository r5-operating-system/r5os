/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * FilWip's window.
 */


#include "FilWipWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <Screen.h>
#include <StatusBar.h>
#include <StringFormat.h>
#include <StringForSize.h>
#include <StringView.h>

#include <AccentButton.h>
#include <ChromeView.h>
#include <OverlayScrollView.h>
#include <TextField.h>
#include <WindowEffects.h>

#include <math.h>
#include <string.h>

#include <algorithm>

#include "CleanList.h"
#include "CleanLooper.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FilWipWindow"


using namespace BAppearanceKit;


namespace {


enum {
	kMsgCountAgain = 'fwca',
	kMsgSelectAll = 'fwsa',
	kMsgSelectNone = 'fwsn',
	kMsgPreset = 'fwps',
		// "name": string, none for FilWip's own choice
	kMsgAskPreset = 'fwap',
	kMsgSavePreset = 'fwsp',
		// "name": string
	kMsgDeletePreset = 'fwdp',
		// "name": string
	kMsgButton = 'fwbt',
	kMsgNameChanged = 'fwnc',
	kMsgNameDone = 'fwnd'
};

const bigtime_t kCountAgainAfter = 5000000;
	// when the window comes to the front


float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


BString
size_text(int64 bytes)
{
	char size[64];
	return string_for_size((double)bytes, size, sizeof(size));
}


status_t
settings_path(BPath& path, bool create)
{
	// The folder FilWip always had, a file of our own in it.
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path, create);
	if (status == B_OK)
		status = path.Append("FilWip");
	if (status == B_OK && create)
		status = create_directory(path.Path(), 0700);
	if (status == B_OK)
		status = path.Append("selection");
	return status;
}


// Asks a name and sends it to the window as kMsgSavePreset.
class NameWindow : public BWindow {
public:
	NameWindow(BWindow* parent)
		:
		BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Save as preset"),
			B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fTarget(parent)
	{
		AddToSubset(parent);
		fName = new BTextField("name", new BMessage(kMsgNameDone));
		fName->SetModificationMessage(new BMessage(kMsgNameChanged));
		fName->SetPlaceholder(B_TRANSLATE("Name"));
		fName->SetExplicitMinSize(BSize(px(260), B_SIZE_UNSET));
		fSave = new BAccentButton("save", B_TRANSLATE("Save"),
			new BMessage(kMsgNameDone));
		fSave->SetEnabled(false);
		BLayoutBuilder::Group<>(this, B_VERTICAL, px(14))
			.SetInsets(px(16))
			.Add(new BStringView("text",
				B_TRANSLATE("Keeps what is checked now under a name.")))
			.Add(fName)
			.AddGroup(B_HORIZONTAL, px(8))
				.AddGlue()
				.Add(new BButton("cancel", B_TRANSLATE("Cancel"),
					new BMessage(B_QUIT_REQUESTED)))
				.Add(fSave)
				.End();
		SetDefaultButton(fSave);
		CenterIn(parent->Frame());
		fName->MakeFocus(true);
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgNameChanged:
				fSave->SetEnabled(_Name().Length() > 0);
				break;
			case kMsgNameDone:
			{
				const BString name(_Name());
				if (name.Length() == 0)
					break;
				BMessage save(kMsgSavePreset);
				save.AddString("name", name);
				fTarget.SendMessage(&save);
				Quit();
				break;
			}
			default:
				BWindow::MessageReceived(message);
		}
	}

private:
	BString _Name() const
	{
		BString name(fName->Text());
		return name.Trim();
	}

	BMessenger		fTarget;
	BTextField*		fName;
	BAccentButton*	fSave;
};


}	// namespace


FilWipWindow::FilWipWindow()
	:
	BWindow(BRect(0, 0, 479, 559), B_TRANSLATE_SYSTEM_NAME("FilWip"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
	fState(kReady),
	fCounted(0),
	fAskWhenCounted(false)
{
	set_window_glass(this, true);
	fEraser = new CleanLooper(BMessenger(this));
	fEraser->Run();

	_BuildMenus();
	_BuildList();
	BOverlayScrollView* scroll = new BOverlayScrollView("list", fList);

	fPresetMenu = new BPopUpMenu("presets", false, false);
	fPresetField = new BMenuField("preset", B_TRANSLATE("Presets:"),
		fPresetMenu);
	fStatusText = new BStringView("status", "");
	fStatusText->SetAlignment(B_ALIGN_RIGHT);
	fStatusText->SetTruncation(B_TRUNCATE_END);
	fStatusText->SetExplicitMinSize(BSize(px(120), B_SIZE_UNSET));
	fStatusText->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fProgress = new BStatusBar("progress");
	fProgress->SetBarHeight(px(8));
	fButton = new BAccentButton("clean up", B_TRANSLATE("Clean up"),
		new BMessage(kMsgButton));
	// As wide as the longest text it gets, so nothing moves.
	const float width = fButton->PreferredSize().width;
	fButton->SetLabel(B_TRANSLATE("Stop"));
	fButton->SetExplicitSize(BSize(std::max(width,
		fButton->PreferredSize().width), B_SIZE_UNSET));
	fButton->SetLabel(B_TRANSLATE("Clean up"));

	BView* status = new BView("status cards", 0);
	status->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fStatusCards = new BCardLayout();
	status->SetLayout(fStatusCards);
	fStatusCards->AddView(fStatusText);
	fStatusCards->AddView(fProgress);
	fStatusCards->SetVisibleItem((int32)0);

	fFoot = new BChromeView("foot", B_HORIZONTAL, px(10));
	BLayoutBuilder::Group<>(fFoot->GroupLayout())
		.Add(fPresetField, 0)
		.Add(status, 1)
		.Add(fButton, 0);
	fContent = new BChromeView("content", B_VERTICAL, px(10));
	BLayoutBuilder::Group<>(fContent->GroupLayout())
		.SetInsets(px(12))
		.Add(scroll, 1)
		.Add(fFoot, 0);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fMenuBar)
		.Add(fContent);

	AddShortcut('R', B_COMMAND_KEY, new BMessage(kMsgCountAgain));

	_LoadSettings();
	_UpdateBlocked();
	be_roster->StartWatching(BMessenger(this),
		B_REQUEST_LAUNCHED | B_REQUEST_QUIT);
	fList->MakeFocus(true);
	_StartCount();
}


FilWipWindow::~FilWipWindow()
{
	be_roster->StopWatching(BMessenger(this));
}


void
FilWipWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// The list keeps its own opaque ground.
		set_chrome_glass(fMenuBar, true);
		set_view_glass(fContent, true);
		set_chrome_glass(fFoot, true);
		Unlock();
	}
}


bool
FilWipWindow::QuitRequested()
{
	if (fEraser != NULL) {
		// Waits for the file it is at.
		fEraser->Stop();
		BMessage report;
		if (fEraser->Lock()) {
			if (fState == kErasing)
				report = fEraser->Report();
			fEraser->Quit();
		}
		fEraser = NULL;
		_SaveSettings();
		_ShowReport(report, true);
		be_app->PostMessage(B_QUIT_REQUESTED);
	}
	return true;
}


void
FilWipWindow::WindowActivated(bool active)
{
	BWindow::WindowActivated(active);
	if (active && fState == kReady
		&& system_time() - fCounted > kCountAgainAfter) {
		_StartCount();
	}
}


void
FilWipWindow::MenusBeginning()
{
	BWindow::MenusBeginning();
	_BuildPresetMenu(fPresetMenu);

	// Delete preset: only the person's own.
	BMenuItem* item = fSelectionMenu->ItemAt(fSelectionMenu->CountItems() - 1);
	BMenu* remove = item->Submenu();
	remove->RemoveItems(0, remove->CountItems(), true);
	BMessage preset;
	for (int32 i = 0; fPresets.FindMessage("preset", i, &preset) == B_OK;
			i++) {
		const char* name = preset.GetString("name", "");
		BMessage* message = new BMessage(kMsgDeletePreset);
		message->AddString("name", name);
		remove->AddItem(new BMenuItem(name, message));
	}
	remove->SetTargetForItems(this);
	item->SetEnabled(remove->CountItems() > 0);
}


void
FilWipWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_ABOUT_REQUESTED:
			be_app->PostMessage(B_ABOUT_REQUESTED);
			break;
		case kMsgCountAgain:
			_StartCount();
			break;
		case kMsgSelectAll:
			_SetAll(true);
			break;
		case kMsgSelectNone:
			_SetAll(false);
			break;
		case kMsgPreset:
			_UsePreset(message->GetString("name", NULL));
			break;
		case kMsgAskPreset:
			(new NameWindow(this))->Show();
			break;
		case kMsgSavePreset:
			_SavePreset(message->GetString("name", ""));
			break;
		case kMsgDeletePreset:
			_DeletePreset(message->GetString("name", ""));
			break;
		case kMsgRowToggled:
			_SetPresetLabel(B_TRANSLATE("Your choice"));
			fLastResult = "";
			_UpdateFoot();
			break;

		case kMsgButton:
			if (fState == kErasing)
				fEraser->Stop();
			else if (fState == kReady) {
				// The question names what is there now.
				fAskWhenCounted = true;
				_StartCount();
			}
			break;

		case kMsgCounted:
		{
			CleanRow* row = fList->RowFor(message->GetInt32("item", -1));
			if (row != NULL) {
				row->SetCount(message->GetInt64("files", 0),
					message->GetInt64("folders", 0),
					message->GetInt64("bytes", 0),
					message->GetInt64("failed", 0));
				BString disks;
				const char* disk;
				for (int32 i = 0; message->FindString("disk", i, &disk)
						== B_OK; i++) {
					disks << (i > 0 ? ", " : "") << disk;
				}
				row->SetDisks(disks);
				fList->InvalidateItem(fList->IndexOf(row));
			}
			break;
		}
		case kMsgCountDone:
			fState = kReady;
			fCounted = system_time();
			_UpdateFoot();
			if (fAskWhenCounted) {
				fAskWhenCounted = false;
				_AskErase();
			}
			break;
		case kMsgProgress:
			fProgress->SetTo((float)message->GetInt64("files", 0));
			break;
		case kMsgErased:
			_Erased(message);
			break;

		case B_SOME_APP_LAUNCHED:
		case B_SOME_APP_QUIT:
			_UpdateBlocked();
			_UpdateFoot();
			break;
		case B_WINDOW_EFFECTS_CHANGED:
			PostMessage(message, fMenuBar);
			PostMessage(message, fContent);
			PostMessage(message, fFoot);
			break;
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - building


void
FilWipWindow::_BuildMenus()
{
	fMenuBar = new BChromeMenuBar("menu bar");
	BMenu* menu = new BMenu(B_TRANSLATE_SYSTEM_NAME("FilWip"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Count again"),
		new BMessage(kMsgCountAgain), 'R'));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("About FilWip…"),
		new BMessage(B_ABOUT_REQUESTED)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Quit"),
		new BMessage(B_QUIT_REQUESTED), 'Q'));
	fMenuBar->AddItem(menu);

	fSelectionMenu = new BMenu(B_TRANSLATE("Selection"));
	fSelectionMenu->AddItem(new BMenuItem(B_TRANSLATE("Select all"),
		new BMessage(kMsgSelectAll), 'A'));
	fSelectionMenu->AddItem(new BMenuItem(B_TRANSLATE("Select none"),
		new BMessage(kMsgSelectNone), 'A', B_SHIFT_KEY));
	fSelectionMenu->AddSeparatorItem();
	fSelectionMenu->AddItem(new BMenuItem(B_TRANSLATE("Save as preset…"),
		new BMessage(kMsgAskPreset), 'S'));
	fSelectionMenu->AddItem(new BMenu(B_TRANSLATE("Delete preset")));
	fMenuBar->AddItem(fSelectionMenu);
}


void
FilWipWindow::_BuildList()
{
	fList = new CleanList();
	BString group;
	for (int32 item = 0; item < kItemCount; item++) {
		if (!item_exists(item))
			continue;
		const BString own = item_group(item);
		if (own != group)
			fList->AddItem(new GroupRow(own));
		group = own;
		fList->AddItem(new CleanRow(item));
	}
}


void
FilWipWindow::_BuildPresetMenu(BMenu* menu)
{
	menu->RemoveItems(0, menu->CountItems(), true);
	menu->AddItem(new BMenuItem(B_TRANSLATE_COMMENT("Default",
		"The name of a preset"), new BMessage(kMsgPreset)));
	BMessage preset;
	for (int32 i = 0; fPresets.FindMessage("preset", i, &preset) == B_OK;
			i++) {
		if (i == 0)
			menu->AddSeparatorItem();
		const char* name = preset.GetString("name", "");
		BMessage* message = new BMessage(kMsgPreset);
		message->AddString("name", name);
		menu->AddItem(new BMenuItem(name, message));
	}
	menu->SetTargetForItems(this);
}


// #pragma mark - settings


// All rows in view. A group layout takes the smallest height of what is in it,
// not the preferred one (SimpleLayouter::AddConstraints()).
void
FilWipWindow::_ResizeToList()
{
	ResizeToPreferred();
	ResizeBy(0, std::max(0.f, fList->PreferredSize().height
		- fList->MinSize().height));
	CenterOnScreen();
}


void
FilWipWindow::_LoadSettings()
{
	BPath path;
	BFile file;
	BMessage settings;
	const bool known = settings_path(path, false) == B_OK
		&& file.SetTo(path.Path(), B_READ_ONLY) == B_OK
		&& settings.Unflatten(&file) == B_OK;

	_BuildPresetMenu(fPresetMenu);
	if (!known) {
		_UsePreset(NULL);
		_ResizeToList();
	} else {
		BMessage preset;
		for (int32 i = 0; settings.FindMessage("preset", i, &preset) == B_OK;
				i++) {
			if (preset.GetString("name", "")[0] != '\0')
				fPresets.AddMessage("preset", &preset);
		}
		const char* key;
		for (int32 i = 0; settings.FindString("item", i, &key) == B_OK; i++) {
			CleanRow* row = fList->RowFor(item_for_key(key));
			if (row != NULL)
				row->SetChecked(true);
		}
		_SetPresetLabel(B_TRANSLATE("Your choice"));
		BRect frame;
		if (settings.FindRect("window frame", &frame) == B_OK
			&& frame.IsValid()) {
			MoveTo(frame.LeftTop());
			ResizeTo(frame.Width(), frame.Height());
			MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
		} else {
			_ResizeToList();
		}
	}

	// On a small screen the list scrolls.
	const float room = BScreen(this).Frame().Height() - px(80);
	if (Bounds().Height() > room) {
		ResizeTo(Bounds().Width(), room);
		MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	}
}


void
FilWipWindow::_SaveSettings()
{
	BMessage settings(fPresets);
	settings.AddRect("window frame", Frame());
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row != NULL && row->IsChecked())
			settings.AddString("item", item_key(row->Item()));
	}

	// Beside the old file first, so a full disk leaves that as it was.
	BPath path;
	if (settings_path(path, true) != B_OK)
		return;
	BString fresh(path.Path());
	fresh << ".new";
	BFile file(fresh, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = settings.Flatten(&file);
	if (status == B_OK)
		status = file.Sync();
	file.Unset();
	BEntry entry(fresh);
	if (status == B_OK)
		status = entry.Rename(path.Path(), true);
	if (status != B_OK)
		entry.Remove();
}


// #pragma mark - what is checked


void
FilWipWindow::_UsePreset(const char* name)
{
	BMessage preset;
	if (name != NULL && _FindPreset(name, preset) < 0)
		return;
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row == NULL)
			continue;
		bool checked = name == NULL && item_is_default(row->Item());
		const char* key;
		for (int32 j = 0; preset.FindString("item", j, &key) == B_OK; j++)
			checked = checked || strcmp(key, item_key(row->Item())) == 0;
		row->SetChecked(checked);
	}
	_SetPresetLabel(name != NULL ? name : B_TRANSLATE_COMMENT("Default",
		"The name of a preset"));
	fLastResult = "";
	fList->Invalidate();
	_UpdateFoot();
}


void
FilWipWindow::_SetAll(bool checked)
{
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row != NULL)
			row->SetChecked(checked);
	}
	fList->Invalidate();
	PostMessage(kMsgRowToggled);
}


void
FilWipWindow::_SetPresetLabel(const char* name)
{
	fPresetField->MenuItem()->SetLabel(name);
}


int32
FilWipWindow::_FindPreset(const char* name, BMessage& preset) const
{
	for (int32 i = 0; fPresets.FindMessage("preset", i, &preset) == B_OK;
			i++) {
		if (strcmp(preset.GetString("name", ""), name) == 0)
			return i;
	}
	preset.MakeEmpty();
	return -1;
}


void
FilWipWindow::_SavePreset(const char* name)
{
	BMessage preset;
	const int32 index = _FindPreset(name, preset);
	preset.MakeEmpty();
	preset.AddString("name", name);
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row != NULL && row->IsChecked())
			preset.AddString("item", item_key(row->Item()));
	}
	// The same name again changes that preset.
	if (index >= 0)
		fPresets.ReplaceMessage("preset", index, &preset);
	else
		fPresets.AddMessage("preset", &preset);
	_SetPresetLabel(name);
	_SaveSettings();
}


void
FilWipWindow::_DeletePreset(const char* name)
{
	BMessage preset;
	const int32 index = _FindPreset(name, preset);
	if (index < 0)
		return;
	fPresets.RemoveData("preset", index);
	if (strcmp(fPresetField->MenuItem()->Label(), name) == 0)
		_SetPresetLabel(B_TRANSLATE("Your choice"));
	_SaveSettings();
}


// #pragma mark - counting and erasing


void
FilWipWindow::_StartCount()
{
	if (fState != kReady)
		return;
	fState = kCounting;
	_UpdateBlocked();
	_UpdateFoot();
	fEraser->Start(kMsgCount);
}


void
FilWipWindow::_UpdateBlocked()
{
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row != NULL)
			row->SetBlockedBy(item_blocked_by(row->Item()));
	}
	fList->Invalidate();
}


void
FilWipWindow::_UpdateFoot()
{
	int32 chosen = 0;
	int64 files = 0;
	int64 bytes = 0;
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row != NULL && row->WillErase()) {
			chosen++;
			files += row->Files();
			bytes += row->Bytes();
		}
	}

	BString text;
	if (fState == kCounting)
		text = B_TRANSLATE("Counting…");
	else if (fLastResult.Length() > 0)
		text = fLastResult;
	else if (chosen == 0)
		text = B_TRANSLATE("Nothing to erase");
	else if (files == 0)
		text = B_TRANSLATE("Empty folders selected");
	else {
		text = B_TRANSLATE("%size% selected");
		text.ReplaceFirst("%size%", size_text(bytes));
	}
	fStatusText->SetText(text);
	fStatusText->SetToolTip(text);
	fStatusCards->SetVisibleItem((int32)(fState == kErasing ? 1 : 0));
	fButton->SetLabel(fState == kErasing ? B_TRANSLATE("Stop")
		: B_TRANSLATE("Clean up"));
	fButton->SetEnabled(fState == kErasing
		|| (fState == kReady && chosen > 0));
	// Nobody changes the choice while it is carried out.
	fPresetField->SetEnabled(fState != kErasing);
	fSelectionMenu->SetEnabled(fState != kErasing);
	fList->SetFrozen(fState == kErasing);
}


void
FilWipWindow::_AskErase()
{
	_UpdateBlocked();
	BMessage erase(kMsgErase);
	BString names;
	int64 files = 0;
	int64 folders = 0;
	int64 bytes = 0;
	for (int32 i = 0; i < fList->CountItems(); i++) {
		CleanRow* row = fList->RowAt(i);
		if (row == NULL || !row->WillErase())
			continue;
		erase.AddInt32("item", row->Item());
		files += row->Files();
		folders += row->Folders();
		bytes += row->Bytes();
		BString name(item_name(row->Item()));
		if (row->Disks().Length() > 0) {
			name = B_TRANSLATE("%item% on %disks%");
			name.ReplaceFirst("%item%", item_name(row->Item()));
			name.ReplaceFirst("%disks%", row->Disks());
		}
		names << "\n" << item_group(row->Item()) << ": " << name;
	}
	if (files + folders == 0) {
		_UpdateFoot();
		return;
	}

	BString text;
	if (files > 0) {
		BStringFormat format(B_TRANSLATE("{0, plural, "
			"one{Erase # file, %size%?} other{Erase # files, %size%?}}"));
		format.Format(text, files);
		text.ReplaceFirst("%size%", size_text(bytes));
	} else {
		BStringFormat format(B_TRANSLATE("{0, plural, "
			"one{Erase # empty folder?} other{Erase # empty folders?}}"));
		format.Format(text, folders);
	}
	const int32 title = text.Length();
	text << "\n" << names << "\n\n"
		<< B_TRANSLATE("You cannot get them back.");
	BAlert* alert = new BAlert(B_TRANSLATE("Clean up"), text,
		B_TRANSLATE("Cancel"), B_TRANSLATE("Erase"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->TextView()->SetStylable(true);
	BFont bold(be_bold_font);
	alert->TextView()->SetFontAndColor(0, title, &bold);
	alert->SetShortcut(0, B_ESCAPE);
	// Enter keeps the files.
	alert->SetDefaultButton(alert->ButtonAt(0));
	if (alert->Go() != 1)
		return;

	fState = kErasing;
	fLastResult = "";
	fProgress->Reset();
	fProgress->SetMaxValue((float)std::max(files, (int64)1));
	_UpdateFoot();
	fEraser->Start(erase);
}


void
FilWipWindow::_Erased(const BMessage* message)
{
	fState = kReady;
	_StartCount();
	const int64 folders = message->GetInt64("folders", 0);
	if (message->GetInt64("files", 0) == 0 && folders > 0) {
		BStringFormat format(B_TRANSLATE("{0, plural, one{# folder erased} "
			"other{# folders erased}}"));
		fLastResult = "";
		format.Format(fLastResult, folders);
	} else {
		fLastResult = B_TRANSLATE("%size% erased");
		fLastResult.ReplaceFirst("%size%",
			size_text(message->GetInt64("bytes", 0)));
	}
	_ShowReport(*message, false);
}


void
FilWipWindow::_ShowReport(const BMessage& report, bool wait)
{
	const int64 failed = report.GetInt64("failed", 0);
	const BString open(report.GetString("open", ""));
	BString text;
	if (failed > 0) {
		BStringFormat format(B_TRANSLATE("{0, plural, "
			"one{# file or folder could not be erased:} "
			"other{# files and folders could not be erased. The first "
			"one:}}"));
		format.Format(text, failed);
		text << "\n\n" << report.GetString("path", "") << "\n"
			<< strerror(report.GetInt32("error", 0));
	}
	if (open.Length() > 0) {
		if (text.Length() > 0)
			text << "\n\n";
		text << B_TRANSLATE("%program% was opened meanwhile, so its files "
			"are still there.");
		text.ReplaceFirst("%program%", open);
	}
	if (text.Length() > 0) {
		BAlert* alert = new BAlert(B_TRANSLATE("Clean up"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
			B_WARNING_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		if (wait)
			alert->Go();
		else
			alert->Go(NULL);
	}
}
