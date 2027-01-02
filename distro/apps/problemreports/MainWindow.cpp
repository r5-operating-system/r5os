/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "MainWindow.h"

#include <Application.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ChromeView.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Mime.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <StringFormat.h>
#include <StringForSize.h>
#include <StringView.h>

#include <AccentButton.h>
#include <OverlayScrollView.h>
#include <R5IconView.h>
#include <R5Icons.h>
#include <R5Pebble.h>
#include <R5Storage.h>
#include <R5UI.h>
#include <SummaryListView.h>

#include <math.h>

#include "ProblemReports.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Main window"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BChromeView;
using BAppearanceKit::BIconView;
using BAppearanceKit::BOverlayScrollView;
using BAppearanceKit::BSummaryListItem;
using BAppearanceKit::BSummaryListView;


static const uint32 kMsgSelected = 'sele';
static const uint32 kMsgShow = 'show';
static const uint32 kMsgSaveAs = 'svas';
static const uint32 kMsgReport = 'repo';
static const uint32 kMsgDelete = 'dele';
static const uint32 kMsgSettings = 'sett';
static const uint32 kMsgReload = 'relo';

enum { kDetailWhat, kDetailWhere, kDetailSystem, kDetailReport };


MainWindow::MainWindow()
	:
	BWindow(BRect(0, 0, 899, 519), B_TRANSLATE_SYSTEM_NAME("Problem Reports"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fPanel(NULL)
{
	const float unit = be_plain_font->Size() / 12;

	fList = new BSummaryListView("reports");
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	fList->SetInvocationMessage(new BMessage(kMsgShow));
	BOverlayScrollView* scroller = new BOverlayScrollView("reports scroller",
		fList, 0, false, true, B_NO_BORDER);
	scroller->SetExplicitMinSize(BSize(300 * unit, 200 * unit));
	scroller->SetExplicitPreferredSize(BSize(440 * unit, B_SIZE_UNSET));

	fName = new BStringView("name", "");
	BFont font(be_bold_font);
	font.SetSize(ceilf(be_plain_font->Size() * 17 / 12));
	fName->SetFont(&font);
	fSummary = new BStringView("summary", "");
	fSummary->SetHighUIColor(B_PANEL_TEXT_COLOR, 0.7f);
	fIcon = new BIconView("icon");

	const char* labels[] = { B_TRANSLATE("What happened"), B_TRANSLATE("Where"),
		B_TRANSLATE("R5 version"), B_TRANSLATE("Report") };
	BGridView* details = new BGridView(B_USE_ITEM_SPACING,
		B_USE_SMALL_SPACING);
	for (int32 i = 0; i < 4; i++) {
		BStringView* label = new BStringView(NULL, labels[i]);
		label->SetHighUIColor(B_PANEL_TEXT_COLOR, 0.7f);
		fDetails[i] = new BStringView(NULL, "");
		fDetails[i]->SetTruncation(B_TRUNCATE_END);
		fDetails[i]->SetExplicitMinSize(BSize(100 * unit, B_SIZE_UNSET));
		fDetails[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
			B_SIZE_UNSET));
		details->GridLayout()->AddView(label, 0, i);
		details->GridLayout()->AddView(fDetails[i], 1, i);
	}
	details->GridLayout()->SetColumnWeight(0, 0);

	BButton* show = new BAccentButton("show", B_TRANSLATE("Show report"),
		new BMessage(kMsgShow));
	BButton* save = new BButton("save", B_TRANSLATE("Save as" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSaveAs));
	BButton* report = new BButton("report",
		B_TRANSLATE("Report a problem" B_UTF8_ELLIPSIS),
		new BMessage(kMsgReport));
	BButton* remove = new BButton("delete", B_TRANSLATE("Delete"),
		new BMessage(kMsgDelete));

	BView* page = new BView("page", 0);
	BLayoutBuilder::Group<>(page, B_HORIZONTAL, 0)
		.Add(scroller, 44)
		.AddGroup(B_VERTICAL, B_USE_DEFAULT_SPACING, 46)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGroup(B_HORIZONTAL)
				.AddGroup(B_VERTICAL, 0)
					.Add(fName)
					.Add(fSummary)
				.End()
				.AddGlue()
				.Add(fIcon)
			.End()
			.Add(details)
			.AddGlue()
			.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
				.Add(show)
				.Add(save)
				.Add(report)
				.AddGlue()
				.Add(remove)
			.End()
		.End();

	BStringView* none = new BStringView("none", B_TRANSLATE("No reports"));
	none->SetFont(be_bold_font);
	BStringView* when = new BStringView("when",
		B_TRANSLATE("When an app stops working, its report appears here."));
	when->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, 0.7f);
	none->SetHighUIColor(B_DOCUMENT_TEXT_COLOR);
	BBitmap* bug = r5_file_icon_bitmap(REPORT_APP_PATH,
		floorf(64 * unit + 0.5f));
	BIconView* picture = new BIconView("picture", bug);
	delete bug;
	BView* empty = new BView("empty", B_WILL_DRAW);
	BLayoutBuilder::Group<>(empty, B_VERTICAL, B_USE_SMALL_SPACING)
		.AddGlue()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(picture)
			.AddGlue()
		.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(none)
			.AddGlue()
		.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(when)
			.AddGlue()
		.End()
		.AddGlue();
	empty->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	none->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	none->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	when->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	when->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(page);
	fCards->AddView(empty);

	fSave = new BCheckBox("save reports",
		B_TRANSLATE("Save a report when an app stops working"),
		new BMessage(kMsgSettings));
	fSave->SetValue(fStore.Settings().save);
	BPopUpMenu* menu = new BPopUpMenu("days");
	static const int32 kDays[] = { 7, 30, 90, 0 };
	BStringFormat format(B_TRANSLATE("{0, plural, one{# day} other{# days}}"));
	for (size_t i = 0; i < B_COUNT_OF(kDays); i++) {
		BString label;
		if (kDays[i] == 0)
			label = B_TRANSLATE("Always");
		else
			format.Format(label, kDays[i]);
		BMessage* message = new BMessage(kMsgSettings);
		message->AddInt32("days", kDays[i]);
		BMenuItem* item = new BMenuItem(label, message);
		menu->AddItem(item);
		if (kDays[i] == fStore.Settings().days)
			item->SetMarked(true);
	}
	fDays = new BMenuField("keep", B_TRANSLATE("Keep reports for"), menu);

	BChromeView* bar = new BChromeView("bar", B_HORIZONTAL,
		B_USE_DEFAULT_SPACING, BAppearanceKit::B_CHROME_EDGE_TOP);
	BLayoutBuilder::Group<>(bar)
		.SetInsets(B_USE_ITEM_SPACING)
		.Add(fSave)
		.AddGlue()
		.Add(fDays);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(cards)
		.Add(bar);

	AddShortcut('R', B_COMMAND_KEY, new BMessage(kMsgReload));

	const BRect frame = fStore.WindowFrame();
	if (frame.IsValid()) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	} else {
		ResizeTo(899 * unit, 519 * unit);
		CenterOnScreen();
	}
	MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);

	_Reload();
	fList->MakeFocus(true);
}


MainWindow::~MainWindow()
{
	stop_watching(this);
	delete fPanel;
}


void
MainWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelected:
			_ShowSelected();
			break;

		case kMsgShow:
			if (const ReportGroup* group = _Selected()) {
				BMessage open(kMsgOpenReport);
				open.AddString("report", group->Newest().path);
				open.AddRect("parent", Frame());
				be_app->PostMessage(&open);
			}
			break;

		case kMsgReport:
			if (const ReportGroup* group = _Selected()) {
				BString text;
				const status_t status
					= ReportStore::ReadText(group->Newest(), text);
				if (status == B_OK)
					report_a_problem(group->Newest(), text_without_names(text));
				else {
					show_error(B_TRANSLATE("The report can't be read."),
						status);
				}
			}
			break;

		case kMsgSaveAs:
			if (const ReportGroup* group = _Selected()) {
				fSaving = group->Newest();
				if (fPanel == NULL) {
					BMessenger target(this);
					fPanel = new BFilePanel(B_SAVE_PANEL, &target);
				}
				BString name(fSaving.path);
				name.Remove(0, name.FindLast('/') + 1);
				name.RemoveLast(REPORT_SUFFIX);
				name << ".txt";
				fPanel->SetSaveText(name.String());
				fPanel->Show();
			}
			break;

		case B_SAVE_REQUESTED:
			_SaveAs(*message);
			break;

		case kMsgDelete:
			if (const ReportGroup* group = _Selected()) {
				const status_t status = fStore.Remove(*group);
				if (status != B_OK) {
					show_error(B_TRANSLATE("The report can't be deleted."),
						status);
				}
				_Reload();
			}
			break;

		case kMsgSettings:
			_SettingsChanged();
			break;

		case kMsgReload:
		case B_NODE_MONITOR:
			_Reload();
			break;

		case B_COLORS_UPDATED:
			BWindow::MessageReceived(message);
			_Reload();
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
MainWindow::QuitRequested()
{
	fStore.SetWindowFrame(Frame());
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


// A new report shows while the window is open. debug_server makes its folder
// with the first report in it, so the folder above is watched until then.
void
MainWindow::_WatchFolders()
{
	BString folder;
	node_ref node;
	if (person_report_folder(folder) == B_OK
		&& BNode(folder.String()).GetNodeRef(&node) == B_OK) {
		watch_node(&node, B_WATCH_DIRECTORY, this);
	}
	BPath system;
	if (find_directory(B_SYSTEM_VAR_DIRECTORY, &system) != B_OK)
		return;
	const BString parent(system.Path());
	system.Append("problem-reports");
	if (BNode(system.Path()).GetNodeRef(&node) == B_OK
		|| BNode(parent.String()).GetNodeRef(&node) == B_OK) {
		watch_node(&node, B_WATCH_DIRECTORY, this);
	}
}


void
MainWindow::_Reload()
{
	_WatchFolders();
	BString selected;
	const int32 index = fList->CurrentSelection();
	if (const ReportGroup* group = _Selected())
		selected = group->Newest().header.program;

	while (BListItem* item = fList->RemoveItem((int32)0))
		delete item;
	fStore.Load();

	const std::vector<ReportGroup>& groups = fStore.Groups();
	int32 select = -1;
	for (size_t i = 0; i < groups.size(); i++) {
		const Report& report = groups[i].Newest();
		BString when;
		r5_recent_date_string(report.header.when, true, &when);
		BBitmap* icon = _IconFor(report, fList->IconSize());
		BSummaryListItem* item = new BSummaryListItem(report.Name(),
			report.WhatHappened(), when, icon);
		delete icon;
		if (groups[i].reports.size() > 1)
			item->SetCount(groups[i].reports.size());
		fList->AddItem(item);
		if (report.header.program == selected)
			select = i;
	}
	fCards->SetVisibleItem((int32)(groups.empty() ? 1 : 0));
	if (select < 0 && !groups.empty())
		select = std::max((int32)0, std::min(index, (int32)groups.size() - 1));
	if (select >= 0)
		fList->Select(select);
	_ShowSelected();
}


const ReportGroup*
MainWindow::_Selected() const
{
	const int32 index = fList->CurrentSelection();
	const std::vector<ReportGroup>& groups = fStore.Groups();
	if (index < 0 || (size_t)index >= groups.size())
		return NULL;
	return groups.data() + index;
}


void
MainWindow::_SetDetail(int32 row, const char* text)
{
	fDetails[row]->SetText(text);
	fDetails[row]->SetToolTip(text);
}


void
MainWindow::_ShowSelected()
{
	const ReportGroup* group = _Selected();
	static const char* const kButtons[] = { "show", "save", "report",
		"delete" };
	for (size_t i = 0; i < B_COUNT_OF(kButtons); i++) {
		if (BButton* button = dynamic_cast<BButton*>(FindView(kButtons[i])))
			button->SetEnabled(group != NULL);
	}
	if (group == NULL) {
		fName->SetText("");
		fSummary->SetText("");
		fIcon->SetIcon(NULL);
		for (int32 i = 0; i < 4; i++)
			_SetDetail(i, "");
		return;
	}

	const Report& report = group->Newest();
	fName->SetText(report.Name());

	BString summary;
	if (!report.header.version.IsEmpty())
		summary << report.header.version << "  " B_UTF8_BULLET "  ";
	const int32 count = group->reports.size();
	BString since;
	r5_recent_date_string(group->reports[count - 1].header.when, false,
		&since);
	BString stopped;
	BStringFormat format(B_TRANSLATE("{0, plural, one{stopped once} "
		"other{stopped # times}}"));
	format.Format(stopped, count);
	summary << stopped;
	if (count > 1) {
		BString first(B_TRANSLATE("first: %date%"));
		first.ReplaceFirst("%date%", since);
		summary << "  " B_UTF8_BULLET "  " << first;
	}
	fSummary->SetText(summary);

	BBitmap* icon = _IconFor(report,
		floorf(4 * be_plain_font->Size() + 0.5f));
	fIcon->SetIcon(icon);
	delete icon;

	_SetDetail(kDetailWhat, report.WhatHappened());
	_SetDetail(kDetailWhere, report.header.where.IsEmpty()
		? B_TRANSLATE("Not known") : report.header.where.String());
	_SetDetail(kDetailSystem, report.SystemVersion());

	BString when;
	r5_recent_date_string(report.header.when, true, &when);
	char size[64];
	BPrivate::string_for_size(report.size, size, sizeof(size));
	BString saved(B_TRANSLATE_COMMENT("%date%, %size%",
		"The day and time a report was saved, and how large it is"));
	saved.ReplaceFirst("%date%", when);
	saved.ReplaceFirst("%size%", size);
	_SetDetail(kDetailReport, saved);
}


BBitmap*
MainWindow::_IconFor(const Report& report, float side) const
{
	if (report.IsKernel())
		return r5_pebble_bitmap(side);
	BBitmap* icon = r5_file_icon_bitmap(report.header.program, side);
	if (icon == NULL)
		icon = r5_mime_icon_bitmap(B_APP_MIME_TYPE, side);
	return icon;
}


void
MainWindow::_SaveAs(const BMessage& message)
{
	entry_ref directory;
	BString name;
	if (message.FindRef("directory", &directory) != B_OK
		|| message.FindString("name", &name) != B_OK) {
		return;
	}
	BPath path(&directory);
	BString text;
	status_t status = path.Append(name.String());
	if (status == B_OK)
		status = ReportStore::ReadText(fSaving, text);
	if (status == B_OK) {
		text = text_without_names(text);
		status = r5_save_file(path.Path(), text.String(), text.Length());
	}
	if (status != B_OK)
		show_error(B_TRANSLATE("The report can't be saved."), status);
}


void
MainWindow::_SettingsChanged()
{
	report_settings settings = fStore.Settings();
	settings.save = fSave->Value() == B_CONTROL_ON;
	if (BMenuItem* item = fDays->Menu()->FindMarked())
		settings.days = item->Message()->GetInt32("days", settings.days);
	const status_t status = fStore.SetSettings(settings);
	if (status != B_OK) {
		show_error(B_TRANSLATE("This setting can't be saved."), status);
		return;
	}
	_Reload();
}
