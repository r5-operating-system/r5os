/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ReportWindow.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ChromeView.h>
#include <Clipboard.h>
#include <Directory.h>
#include <Entry.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <StringView.h>

#include <OverlayScrollView.h>
#include <R5Storage.h>
#include <RichTextView.h>

#include "PrivateNames.h"
#include "ProblemReports.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Report window"


using BAppearanceKit::BChromeView;
using BAppearanceKit::BOverlayScrollView;
using BAppearanceKit::BRichTextView;


static const uint32 kMsgNames = 'name';
static const uint32 kMsgReport = 'repo';
static const uint32 kMsgCopy = 'copy';
static const uint32 kMsgSaveAs = 'svas';


ReportWindow::ReportWindow(const Report& report, BRect parent)
	:
	BWindow(BRect(0, 0, 739, 559), "", B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fReport(report),
	fPanel(NULL)
{
	BString title(B_TRANSLATE("Report: %app%"));
	title.ReplaceFirst("%app%", report.Name());
	SetTitle(title);

	const status_t status = ReportStore::ReadText(report, fText);
	if (status != B_OK) {
		fText = B_TRANSLATE("This report can't be read.");
		fText << "\n" << strerror(status);
	}

	fView = new BRichTextView("text");
	fView->SetWordWrap(false);
	fView->SetStylable(true);
	fView->MakeEditable(false);
	const float unit = be_plain_font->Size() / 12;
	fView->SetInsets(12 * unit, 10 * unit, 12 * unit, 10 * unit);
	// without this the longest line of the report is the least width
	fView->SetExplicitMinSize(BSize(300 * unit, 120 * unit));

	fWithoutNames = new BCheckBox("names",
		B_TRANSLATE("Leave out names of people, folders and networks"),
		new BMessage(kMsgNames));
	fWithoutNames->SetValue(B_CONTROL_ON);
	BStringView* note = new BStringView("note", B_TRANSLATE("The yellow parts "
		"were replaced. Nothing is sent: you decide who gets the report."));
	note->SetHighUIColor(B_PANEL_TEXT_COLOR, 0.7f);

	BButton* reportButton = new BButton("report",
		B_TRANSLATE("Report a problem" B_UTF8_ELLIPSIS),
		new BMessage(kMsgReport));
	BButton* copy = new BButton("copy", B_TRANSLATE("Copy"),
		new BMessage(kMsgCopy));
	BButton* save = new BButton("save",
		B_TRANSLATE("Save as" B_UTF8_ELLIPSIS), new BMessage(kMsgSaveAs));

	BChromeView* bar = new BChromeView("bar", B_HORIZONTAL,
		B_USE_SMALL_SPACING, BAppearanceKit::B_CHROME_EDGE_TOP);
	BLayoutBuilder::Group<>(bar)
		.SetInsets(B_USE_ITEM_SPACING)
		.Add(reportButton)
		.AddGlue()
		.Add(copy)
		.Add(save);

	BOverlayScrollView* scroller = new BOverlayScrollView("scroller", fView, 0,
		true, true);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_ITEM_SPACING)
			.Add(scroller)
			.AddGroup(B_VERTICAL, 0)
				// the glue: a check box alone is as wide as its text at most,
				// and so would the window be
				.AddGroup(B_HORIZONTAL, 0)
					.Add(fWithoutNames)
					.AddGlue()
				.End()
				.AddGroup(B_HORIZONTAL, 0)
					.AddStrut(24 * unit)
					.Add(note)
					.AddGlue()
				.End()
			.End()
		.End()
		.Add(bar);

	SetDefaultButton(save);
	_ShowText();
	fView->MakeFocus(true);
	ResizeTo(739 * unit, 559 * unit);
	if (parent.IsValid())
		CenterIn(parent);
	else
		CenterOnScreen();
	MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
}


ReportWindow::~ReportWindow()
{
	delete fPanel;
}


void
ReportWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgNames:
		case B_COLORS_UPDATED:
			if (message->what == B_COLORS_UPDATED)
				BWindow::MessageReceived(message);
			_ShowText();
			break;

		case kMsgReport:
			report_a_problem(fReport, fShown);
			break;

		case kMsgCopy:
			if (be_clipboard->Lock()) {
				be_clipboard->Clear();
				BMessage* clip = be_clipboard->Data();
				clip->AddData("text/plain", B_MIME_TYPE, fShown.String(),
					fShown.Length());
				be_clipboard->Commit();
				be_clipboard->Unlock();
			}
			break;

		case kMsgSaveAs:
		{
			if (fPanel == NULL) {
				BMessenger target(this);
				fPanel = new BFilePanel(B_SAVE_PANEL, &target);
			}
			BString name(fReport.path);
			name.Remove(0, name.FindLast('/') + 1);
			name.RemoveLast(REPORT_SUFFIX);
			name << ".txt";
			fPanel->SetSaveText(name.String());
			fPanel->Show();
			break;
		}

		case B_SAVE_REQUESTED:
			_Save(*message);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
ReportWindow::_ShowText()
{
	std::vector<PrivateNames::Range> ranges;
	if (fWithoutNames->Value() == B_CONTROL_ON) {
		PrivateNames names;
		names.AddThisComputer();
		names.Replace(fText, fShown, &ranges);
	} else
		fShown = fText;

	BFont font(be_fixed_font);
	font.SetSize(be_plain_font->Size());
	const rgb_color color = ui_color(B_DOCUMENT_TEXT_COLOR);
	fView->MakeEditable(true);
	fView->SetFontAndColor(&font, B_FONT_ALL, &color);
	fView->SetText(fShown.String());
	fView->SetFontAndColor(0, fView->TextLength(), &font, B_FONT_ALL, &color);
	const rgb_color mark = mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_WINDOW_TAB_COLOR), 140);
	for (size_t i = 0; i < ranges.size(); i++) {
		fView->Select(ranges[i].first, ranges[i].first + ranges[i].second);
		fView->SetTextHighlight(mark);
	}
	fView->Select(0, 0);
	fView->MakeEditable(false);
	fView->ScrollToOffset(0);
}


void
ReportWindow::_Save(const BMessage& message)
{
	entry_ref directory;
	BString name;
	if (message.FindRef("directory", &directory) != B_OK
		|| message.FindString("name", &name) != B_OK) {
		return;
	}
	BPath path(&directory);
	status_t status = path.Append(name.String());
	if (status == B_OK) {
		status = r5_save_file(path.Path(), fShown.String(), fShown.Length());
	}
	if (status != B_OK)
		show_error(B_TRANSLATE("The report can't be saved."), status);
}
