/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "AomiSettings.h"

#include "AomiDownloads.h"
#include "AomiMessages.h"
#include "AomiWindow.h"

#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <GridLayoutBuilder.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <LayoutItem.h>
#include <Locker.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextControl.h>

#include <R5Icons.h>
#include <WindowEffects.h>

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Aomi settings"


namespace {


const uint32 kMsgChanged = 'sChg';
const uint32 kMsgEngine = 'sEng';
const uint32 kMsgUseCurrent = 'sCur';
const uint32 kMsgChoose = 'sCho';
const uint32 kMsgChosen = 'sCsn';
const uint32 kMsgClearHistory = 'sClH';
const uint32 kMsgClearSiteData = 'sClS';
const uint32 kMsgShowDownloads = 'sDls';
const uint32 kMsgBringUp = 'sBup';
const uint32 kMsgScriptsFolder = 'sScF';
const uint32 kMsgForgetHandlers = 'sFgH';

const int32 kZooms[] = { 50, 67, 80, 90, 100, 110, 125, 150, 175, 200 };
const int32 kZoomCount = 10;

BLocker sWindowLock("aomi settings window");
AomiSettingsWindow* sWindow = NULL;


struct PageInfo {
	const char*	id;
	const char*	label;
	const char*	subtitle;
};


// The labels are translated where they are shown (B_TRANSLATE_MARK).
const PageInfo kPages[] = {
	{ "general", B_TRANSLATE_MARK("General"),
		B_TRANSLATE_MARK("What Aomi opens with, and what the toolbar shows") },
	{ "search", B_TRANSLATE_MARK("Search"),
		B_TRANSLATE_MARK("Where the address field looks up what you type") },
	{ "appearance", B_TRANSLATE_MARK("Appearance"),
		B_TRANSLATE_MARK("Light or dark pages, and how large they are") },
	{ "downloads", B_TRANSLATE_MARK("Downloads"),
		B_TRANSLATE_MARK("Where the files you save from web pages go") },
	{ "privacy", B_TRANSLATE_MARK("Privacy"),
		B_TRANSLATE_MARK("History, private windows and what sites store") },
	{ "content", B_TRANSLATE_MARK("Content"),
		B_TRANSLATE_MARK("Ads and trackers, your own scripts, and links") },
};
const int32 kPageCount = 6;


// A label of a form row: right-aligned in the label column, on the row's
// vertical centre (docs/STYLE.md).
BLayoutItem*
right(BLayoutItem* item)
{
	item->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT,
		B_ALIGN_VERTICAL_CENTER));
	return item;
}


BStringView*
note(const char* text)
{
	BStringView* view = new BStringView("note", text);
	view->SetHighColor(mix_color(ui_color(B_PANEL_TEXT_COLOR),
		ui_color(B_PANEL_BACKGROUND_COLOR), 160));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


// A box with a bold title in ordinary text, as on R5's Settings pages.
BBox*
box(const char* title, BView* content)
{
	BBox* frame = new BBox(title);
	BStringView* heading = new BStringView("title", title);
	heading->SetFont(be_bold_font);
	frame->SetLabel(heading);
	frame->AddChild(content);
	return frame;
}


BView*
page(BView* first, BView* second = NULL, BView* third = NULL)
{
	BGroupView* view = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(view)
		.Add(first);
	if (second != NULL)
		view->GroupLayout()->AddView(second);
	if (third != NULL)
		view->GroupLayout()->AddView(third);
	view->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	return view;
}


BPopUpMenu*
radio_menu(const char* name)
{
	BPopUpMenu* menu = new BPopUpMenu(name);
	menu->SetRadioMode(true);
	menu->SetLabelFromMarked(true);
	return menu;
}


void
mark(BMenuField* field, int32 index)
{
	BMenuItem* item = field->Menu()->ItemAt(index);
	if (item != NULL)
		item->SetMarked(true);
}


int32
marked(BMenuField* field)
{
	BMenuItem* item = field->Menu()->FindMarked();
	return item != NULL ? field->Menu()->IndexOf(item) : -1;
}


BString
site_data_flag()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return BString();
	path.Append("WebPositive/AomiClearSiteData");
	return BString(path.Path());
}


void
remove_all(const char* path)
{
	DIR* dir = opendir(path);
	if (dir == NULL) {
		unlink(path);
		return;
	}
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		BString child(path);
		child << "/" << entry->d_name;
		struct stat st;
		if (lstat(child.String(), &st) == 0 && S_ISDIR(st.st_mode))
			remove_all(child.String());
		else
			unlink(child.String());
	}
	closedir(dir);
	rmdir(path);
}


}	// namespace


bool
aomi_site_data_clear_pending()
{
	BString flag = site_data_flag();
	struct stat st;
	return flag.Length() > 0 && stat(flag.String(), &st) == 0;
}


void
aomi_site_data_clear_request()
{
	BString flag = site_data_flag();
	if (flag.Length() == 0)
		return;
	BFile file(flag.String(), B_CREATE_FILE | B_WRITE_ONLY);
}


void
aomi_site_data_clear_if_pending(const char* profileDir)
{
	if (!aomi_site_data_clear_pending() || profileDir == NULL
		|| strstr(profileDir, "/Aomi/Servo") == NULL)
		return;
	remove_all(profileDir);
	unlink(site_data_flag().String());
}


AomiSettingsWindow::AomiSettingsWindow()
	:
	BSettingsWindow(B_TRANSLATE("Aomi settings"), "Aomi"),
	fFilling(false),
	fFolderPanel(NULL),
	fBlock(NULL),
	fScripts(NULL),
	fForgetHandlers(NULL),
	fHandlersNote(NULL)
{
	// No glass: a form is many controls, and each one paints the panel
	// colour, which showed as a box behind every label over the blur. R5's
	// Settings window is opaque too.
	fOpened = fPrefs = aomi_prefs();
	BView* pages[] = { _GeneralPage(), _SearchPage(), _AppearancePage(),
		_DownloadsPage(), _PrivacyPage(), _ContentPage() };
	for (int32 i = 0; i < kPageCount; i++) {
		AddPage(kPages[i].id, B_TRANSLATE_NOCOLLECT(kPages[i].label),
			B_TRANSLATE_NOCOLLECT(kPages[i].subtitle), pages[i]);
	}

	_Fill();
	SelectPage("general");
}


AomiSettingsWindow::~AomiSettingsWindow()
{
	delete fFolderPanel;
	BAutolock _(sWindowLock);
	if (sWindow == this)
		sWindow = NULL;
}


bool
AomiSettingsWindow::QuitRequested()
{
	BAutolock _(sWindowLock);
	if (sWindow == this)
		sWindow = NULL;
	return true;
}


/*static*/ void
AomiSettingsWindow::ShowWindow(const char* page)
{
	// The open window is never locked here: it takes sWindowLock while it
	// holds its own lock (QuitRequested(), the destructor), and the caller
	// is a browser window. It gets a message instead.
	BMessage show(kMsgBringUp);
	if (page != NULL)
		show.AddString("page", page);
	BAutolock _(sWindowLock);
	if (sWindow != NULL) {
		status_t status = BMessenger(sWindow).SendMessage(&show,
			(BHandler*)NULL, 1000000);
		// Only a window that is gone gets a successor.
		if (status != B_BAD_PORT_ID && status != B_BAD_HANDLER)
			return;
	}
	sWindow = new AomiSettingsWindow();
	if (page != NULL)
		sWindow->SelectPage(page);
	sWindow->Show();
}


BView*
AomiSettingsWindow::_GeneralPage()
{
	BPopUpMenu* starts = radio_menu("start");
	starts->AddItem(new BMenuItem(B_TRANSLATE("The new tab page"),
		new BMessage(kMsgChanged)));
	starts->AddItem(new BMenuItem(B_TRANSLATE("The home page"),
		new BMessage(kMsgChanged)));
	starts->AddItem(new BMenuItem(B_TRANSLATE("The pages from last time"),
		new BMessage(kMsgChanged)));
	fStart = new BMenuField("start", B_TRANSLATE("Open:"), starts);
	fHome = new BTextControl("home", B_TRANSLATE("Home page:"), "",
		new BMessage(kMsgChanged));
	fHome->SetModificationMessage(new BMessage(kMsgChanged));
	BButton* current = new BButton("current", B_TRANSLATE("Use current page"),
		new BMessage(kMsgUseCurrent));

	BGroupView* start = new BGroupView(B_VERTICAL);
	BLayoutBuilder::Group<>(start)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(right(fStart->CreateLabelLayoutItem()), 0, 0)
			.Add(fStart->CreateMenuBarLayoutItem(), 1, 0)
			.Add(right(fHome->CreateLabelLayoutItem()), 0, 1)
			.Add(fHome->CreateTextViewLayoutItem(), 1, 1)
			.Add(current, 2, 1)
			.SetColumnWeight(1, 1)
			.End();

	fShowHome = new BCheckBox("home button",
		B_TRANSLATE("Show the home button"), new BMessage(kMsgChanged));
	fShowBar = new BCheckBox("bookmarks bar",
		B_TRANSLATE("Show the bookmarks bar"), new BMessage(kMsgChanged));
	fShowMenuBar = new BCheckBox("menu bar",
		B_TRANSLATE("Show the menu bar"), new BMessage(kMsgChanged));
	BGroupView* toolbar = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(toolbar)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fShowHome)
		.Add(fShowBar)
		.Add(fShowMenuBar)
		.Add(note(B_TRANSLATE("The bookmarks bar shows the folder \"Bookmark "
			"bar\" in your bookmarks.")));

	return page(box(B_TRANSLATE("When Aomi starts"), start),
		box(B_TRANSLATE("Toolbar"), toolbar));
}


BView*
AomiSettingsWindow::_SearchPage()
{
	BPopUpMenu* engines = radio_menu("engine");
	for (int32 i = 0; kAomiSearchEngines[i].name != NULL; i++) {
		engines->AddItem(new BMenuItem(kAomiSearchEngines[i].name,
			new BMessage(kMsgEngine)));
	}
	engines->AddSeparatorItem();
	engines->AddItem(new BMenuItem(B_TRANSLATE("Other"),
		new BMessage(kMsgEngine)));
	fEngine = new BMenuField("engine", B_TRANSLATE("Search with:"),
		engines);
	fSearch = new BTextControl("search", B_TRANSLATE("Search address:"), "",
		new BMessage(kMsgChanged));
	fSearch->SetModificationMessage(new BMessage(kMsgChanged));

	BGroupView* search = new BGroupView(B_VERTICAL);
	BLayoutBuilder::Group<>(search)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(right(fEngine->CreateLabelLayoutItem()), 0, 0)
			.Add(fEngine->CreateMenuBarLayoutItem(), 1, 0)
			.Add(right(fSearch->CreateLabelLayoutItem()), 0, 1)
			.Add(fSearch->CreateTextViewLayoutItem(), 1, 1)
			.Add(note(B_TRANSLATE("%s stands for the words you type.")), 1, 2)
			.SetColumnWeight(1, 1)
			.End()
		.Add(note(B_TRANSLATE("Text that looks like an address opens that "
			"site; anything else is searched.")));
	return page(box(B_TRANSLATE("Search"), search));
}


BView*
AomiSettingsWindow::_AppearancePage()
{
	BPopUpMenu* colors = radio_menu("colors");
	colors->AddItem(new BMenuItem(B_TRANSLATE("Like R5 (light or dark)"),
		new BMessage(kMsgChanged)));
	colors->AddItem(new BMenuItem(B_TRANSLATE("Always light"),
		new BMessage(kMsgChanged)));
	colors->AddItem(new BMenuItem(B_TRANSLATE("Always dark"),
		new BMessage(kMsgChanged)));
	fColors = new BMenuField("colors", B_TRANSLATE("Page colours:"),
		colors);
	BPopUpMenu* zooms = radio_menu("zoom");
	for (int32 i = 0; i < kZoomCount; i++) {
		BString text;
		text.SetToFormat("%d %%", (int)kZooms[i]);
		zooms->AddItem(new BMenuItem(text.String(), new BMessage(kMsgChanged)));
	}
	fZoom = new BMenuField("zoom", B_TRANSLATE("Page zoom:"),
		zooms);

	BGroupView* pages = new BGroupView(B_VERTICAL);
	BLayoutBuilder::Group<>(pages)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(right(fColors->CreateLabelLayoutItem()), 0, 0)
			.Add(fColors->CreateMenuBarLayoutItem(), 1, 0)
			.Add(right(fZoom->CreateLabelLayoutItem()), 0, 1)
			.Add(fZoom->CreateMenuBarLayoutItem(), 1, 1)
			.SetColumnWeight(1, 1)
			.End()
		.Add(note(B_TRANSLATE("Sites that offer a dark look use it in dark "
			"mode. Pages also grow with the font size in Appearance.")));
	return page(box(B_TRANSLATE("Pages"), pages));
}


BView*
AomiSettingsWindow::_DownloadsPage()
{
	fFolder = new BTextControl("folder", B_TRANSLATE("Save files to:"), "",
		new BMessage(kMsgChanged));
	fFolder->SetModificationMessage(new BMessage(kMsgChanged));
	BButton* choose = new BButton("choose", B_TRANSLATE("Choose…"),
		new BMessage(kMsgChoose));
	fAsk = new BCheckBox("ask", B_TRANSLATE("Ask where to save each file"),
		new BMessage(kMsgChanged));
	BButton* show = new BButton("show", B_TRANSLATE("Show downloads"),
		new BMessage(kMsgShowDownloads));

	BGroupView* downloads = new BGroupView(B_VERTICAL);
	BLayoutBuilder::Group<>(downloads)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(right(fFolder->CreateLabelLayoutItem()), 0, 0)
			.Add(fFolder->CreateTextViewLayoutItem(), 1, 0)
			.Add(choose, 2, 0)
			.Add(fAsk, 1, 1, 2)
			.SetColumnWeight(1, 1)
			.End()
		.AddGroup(B_HORIZONTAL)
			.Add(show)
			.AddGlue()
			.End();
	return page(box(B_TRANSLATE("Downloads"), downloads));
}


BView*
AomiSettingsWindow::_PrivacyPage()
{
	BGroupView* privat = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(privat)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(new BStringView("private1", B_TRANSLATE("A private window "
			"forgets its history, cookies and site data when you close it.")))
		.Add(note(B_TRANSLATE("Downloads and new bookmarks stay. Open one "
			"with Shift-Command-N.")));

	fClearHistory = new BButton("clear history",
		B_TRANSLATE("Clear history"), new BMessage(kMsgClearHistory));
	fHistoryNote = note(B_TRANSLATE("The list of pages you visited. "
		"Bookmarks stay."));
	BGroupView* history = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(history)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fClearHistory)
			.AddGlue()
			.End()
		.Add(fHistoryNote);

	fClearSiteData = new BButton("clear site data",
		B_TRANSLATE("Clear cookies and site data"),
		new BMessage(kMsgClearSiteData));
	fSiteDataNote = note("");
	BGroupView* site = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(site)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fClearSiteData)
			.AddGlue()
			.End()
		.Add(fSiteDataNote);

	return page(box(B_TRANSLATE("Private windows"), privat),
		box(B_TRANSLATE("History"), history),
		box(B_TRANSLATE("Cookies and site data"), site));
}


BView*
AomiSettingsWindow::_ContentPage()
{
	fBlock = new BCheckBox("block", B_TRANSLATE("Block ads and trackers"),
		new BMessage(kMsgChanged));
	BGroupView* block = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(block)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fBlock)
		.Add(note(B_TRANSLATE("Aomi uses the EasyList and EasyPrivacy lists "
			"and downloads them again every few days.")));

	fScripts = new BCheckBox("scripts",
		B_TRANSLATE("Run my own scripts and styles"),
		new BMessage(kMsgChanged));
	BButton* folder = new BButton("scripts folder",
		B_TRANSLATE("Open folder"), new BMessage(kMsgScriptsFolder));
	BGroupView* scripts = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(scripts)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fScripts)
			.AddGlue()
			.Add(folder)
			.End()
		.Add(note(B_TRANSLATE("Scripts (.js) and styles (.css) in this "
			"folder run on the pages their @match lines name.")));

	fForgetHandlers = new BButton("forget handlers",
		B_TRANSLATE("Forget these sites"), new BMessage(kMsgForgetHandlers));
	fHandlersNote = note("");
	BGroupView* links = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(links)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fForgetHandlers)
			.AddGlue()
			.End()
		.Add(fHandlersNote);
	_UpdateHandlers();

	return page(box(B_TRANSLATE("Blocking"), block),
		box(B_TRANSLATE("Your own scripts"), scripts),
		box(B_TRANSLATE("Sites that open links"), links));
}


void
AomiSettingsWindow::_UpdateHandlers()
{
	int32 count = aomi_handler_count();
	fForgetHandlers->SetEnabled(count > 0);
	BString text;
	if (count == 0) {
		text = B_TRANSLATE("No site opens links in Aomi.");
	} else if (count == 1) {
		text = B_TRANSLATE("One site opens links of a kind in Aomi.");
	} else {
		text.SetToFormat(B_TRANSLATE("%d sites open links of a kind in "
			"Aomi."), (int)count);
	}
	fHandlersNote->SetText(text.String());
}


void
AomiSettingsWindow::Revert()
{
	fPrefs = fOpened;
	_Fill();
	_Save();
}


void
AomiSettingsWindow::Defaults()
{
	aomi_prefs_defaults(&fPrefs);
	_Fill();
	_Save();
}


BBitmap*
AomiSettingsWindow::PageIcon(const char* id, float side)
{
	BBitmap* icon = NULL;
	if (strcmp(id, "search") == 0)
		icon = r5_mime_icon_bitmap("application/x-vnd.Be-query", side);
	else if (strcmp(id, "appearance") == 0)
		icon = r5_mime_icon_bitmap("application/x-vnd.Haiku-Appearance", side);
	else if (strcmp(id, "downloads") == 0)
		icon = r5_mime_icon_bitmap("application/x-vnd.Be-directory", side);
	else if (strcmp(id, "privacy") == 0)
		icon = r5_icon_bitmap(R5_ICON_LOCKED, side);
	else if (strcmp(id, "content") == 0)
		icon = r5_mime_icon_bitmap("text/x-source-code", side);
	if (icon == NULL)
		icon = BSettingsWindow::PageIcon(id, side);
	return icon;
}


void
AomiSettingsWindow::_Fill()
{
	fFilling = true;
	mark(fStart, fPrefs.start);
	fHome->SetText(fPrefs.home.String());
	fShowHome->SetValue(fPrefs.showHome);
	fShowBar->SetValue(fPrefs.showBookmarks);
	fShowMenuBar->SetValue(fPrefs.showMenuBar);
	int32 engine = aomi_search_engine_index(fPrefs.search.String());
	int32 count = fEngine->Menu()->CountItems();
	mark(fEngine, engine >= 0 ? engine : count - 1);
	fSearch->SetText(fPrefs.search.String());
	fSearch->SetEnabled(engine < 0);
	mark(fColors, fPrefs.pageColors);
	int32 zoom = 4;
	for (int32 i = 0; i < kZoomCount; i++) {
		if (kZooms[i] == fPrefs.zoom)
			zoom = i;
	}
	mark(fZoom, zoom);
	fFolder->SetText(fPrefs.downloadPath.String());
	fAsk->SetValue(fPrefs.askDownload);
	fBlock->SetValue(fPrefs.blockContent);
	fScripts->SetValue(fPrefs.userScripts);
	fFilling = false;
	_UpdateButtons();
}


void
AomiSettingsWindow::_Save()
{
	if (fFilling)
		return;
	fPrefs.start = marked(fStart) >= 0 ? marked(fStart) : 0;
	fPrefs.home = fHome->Text();
	fPrefs.showHome = fShowHome->Value() != 0;
	fPrefs.showBookmarks = fShowBar->Value() != 0;
	fPrefs.showMenuBar = fShowMenuBar->Value() != 0;
	fPrefs.search = fSearch->Text();
	fPrefs.pageColors = marked(fColors) >= 0 ? marked(fColors) : 0;
	int32 zoom = marked(fZoom);
	fPrefs.zoom = zoom >= 0 && zoom < kZoomCount ? kZooms[zoom] : 100;
	fPrefs.downloadPath = fFolder->Text();
	fPrefs.askDownload = fAsk->Value() != 0;
	AomiPrefs before = aomi_prefs();
	fPrefs.blockContent = fBlock->Value() != 0;
	fPrefs.userScripts = fScripts->Value() != 0;
	aomi_prefs_save(fPrefs);
	// For the whole program at once, not per window.
	if (before.blockContent != fPrefs.blockContent)
		aomi_content_blocker_apply(fPrefs.blockContent);
	if (before.userScripts != fPrefs.userScripts)
		aomi_user_scripts_apply(fPrefs.userScripts);
	for (int32 i = 0; i < be_app->CountWindows(); i++) {
		BWindow* window = be_app->WindowAt(i);
		if (dynamic_cast<AomiWindow*>(window) != NULL)
			window->PostMessage(MSG_SETTINGS_CHANGED);
	}
	_UpdateButtons();
}


void
AomiSettingsWindow::_UpdateButtons()
{
	AomiPrefs defaults;
	aomi_prefs_defaults(&defaults);
	auto same = [](const AomiPrefs& a, const AomiPrefs& b) {
		return a.start == b.start && a.home == b.home && a.search == b.search
			&& a.showHome == b.showHome && a.showBookmarks == b.showBookmarks
			&& a.downloadPath == b.downloadPath
			&& a.askDownload == b.askDownload
			&& a.showMenuBar == b.showMenuBar
			&& a.pageColors == b.pageColors && a.zoom == b.zoom
			&& a.zoomText == b.zoomText
			&& a.blockContent == b.blockContent
			&& a.userScripts == b.userScripts;
	};
	SetRevertEnabled(!same(fPrefs, fOpened));
	SetDefaultsEnabled(!same(fPrefs, defaults));
	bool pending = aomi_site_data_clear_pending();
	fClearSiteData->SetEnabled(!pending);
	fSiteDataNote->SetText(pending
		? B_TRANSLATE("They are cleared when Aomi starts again.")
		: B_TRANSLATE("Sign-ins and site preferences are lost. Aomi clears "
			"them when it starts again."));
}


void
AomiSettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgBringUp:
			_UpdateHandlers();
			SelectPage(message->GetString("page", NULL));
			if (IsHidden())
				Show();
			Activate(true);
			break;
		case MSG_SETTINGS_CHANGED:
		{
			// A browser window turned its menu bar or bookmarks bar on or
			// off, and saved that. Take it over, so the next save here does
			// not write the old value back.
			AomiPrefs saved = aomi_prefs();
			fPrefs.showMenuBar = saved.showMenuBar;
			fPrefs.showBookmarks = saved.showBookmarks;
			fFilling = true;
			fShowMenuBar->SetValue(fPrefs.showMenuBar);
			fShowBar->SetValue(fPrefs.showBookmarks);
			fFilling = false;
			_UpdateButtons();
			break;
		}
		case kMsgChanged:
			_Save();
			break;
		case kMsgEngine:
		{
			// The engines, a separator, then Other.
			int32 engines = 0;
			while (kAomiSearchEngines[engines].name != NULL)
				engines++;
			int32 index = marked(fEngine);
			bool other = index < 0 || index >= engines;
			if (!other) {
				fFilling = true;
				fSearch->SetText(kAomiSearchEngines[index].address);
				fFilling = false;
			}
			fSearch->SetEnabled(other);
			if (other)
				fSearch->MakeFocus(true);
			_Save();
			break;
		}
		case kMsgUseCurrent:
		{
			// Each browser window is asked for its address with a message:
			// locking it from here, while this window is locked, deadlocks
			// when that window waits for this one.
			for (int32 i = 0; i < be_app->CountWindows(); i++) {
				AomiWindow* window
					= dynamic_cast<AomiWindow*>(be_app->WindowAt(i));
				if (window == NULL)
					continue;
				BMessage ask(MSG_GET_ADDRESS);
				BMessage reply;
				if (BMessenger(window).SendMessage(&ask, &reply, 1000000,
						1000000) != B_OK)
					continue;
				BString address(reply.GetString("url", ""));
				if (address.StartsWith("http://")
					|| address.StartsWith("https://")) {
					fHome->SetText(address.String());
					_Save();
					break;
				}
			}
			break;
		}
		case kMsgChoose:
			if (fFolderPanel == NULL) {
				fFolderPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this),
					NULL, B_DIRECTORY_NODE, false, new BMessage(kMsgChosen));
				fFolderPanel->Window()->SetTitle(
					B_TRANSLATE("Save downloads to"));
			}
			{
				entry_ref dir;
				if (get_ref_for_path(fFolder->Text(), &dir) == B_OK)
					fFolderPanel->SetPanelDirectory(&dir);
			}
			fFolderPanel->Show();
			break;
		case kMsgChosen:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) == B_OK) {
				BPath path(&ref);
				fFolder->SetText(path.Path());
				_Save();
			}
			break;
		}
		case kMsgShowDownloads:
			AomiDownloadsWindow::ShowWindow(fPrefs.downloadPath.String());
			break;
		case kMsgClearHistory:
			if (aomi_history_clear() == B_OK) {
				fHistoryNote->SetText(B_TRANSLATE("History cleared."));
				fClearHistory->SetEnabled(false);
			}
			break;
		case kMsgClearSiteData:
			aomi_site_data_clear_request();
			_UpdateButtons();
			break;
		case kMsgScriptsFolder:
		{
			BString folder;
			entry_ref ref;
			if (aomi_user_scripts_folder(&folder) == B_OK
				&& get_ref_for_path(folder.String(), &ref) == B_OK)
				be_roster->Launch(&ref);
			// A script added there runs on pages loaded afterwards.
			if (fPrefs.userScripts)
				aomi_user_scripts_apply(true);
			break;
		}
		case kMsgForgetHandlers:
			aomi_handlers_clear();
			_UpdateHandlers();
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}
