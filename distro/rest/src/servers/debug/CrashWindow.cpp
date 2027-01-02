/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CrashWindow.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <Mime.h>
#include <Resources.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TextView.h>

#include <AccentButton.h>
#include <R5IconView.h>
#include <R5Icons.h>

#include <math.h>

#include "LinkView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Crash window"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BIconView;


// debug_server runs as root, so it only reads the icon of a program that
// root installed. Another program gets the general icon.
static BBitmap*
icon_with_bug(const BString& path, float side)
{
	BBitmap* icon = NULL;
	static const char* const kFolders[] = { "/boot/system/apps/",
		"/boot/system/bin/", "/boot/system/demos/",
		"/boot/system/preferences/", "/boot/system/servers/" };
	for (size_t i = 0; i < B_COUNT_OF(kFolders); i++) {
		if (path.StartsWith(kFolders[i]) && path.FindFirst("/../") < 0)
			icon = r5_file_icon_bitmap(path, side);
	}
	if (icon == NULL)
		icon = r5_mime_icon_bitmap(B_APP_MIME_TYPE, side);
	if (icon == NULL)
		return NULL;

	BResources resources;
	resources.SetToImage(B_TRANSLATION_CONTEXT);
	size_t size;
	const uint8* bug = (const uint8*)resources.LoadResource(B_VECTOR_ICON_TYPE,
		2, &size);
	if (bug != NULL) {
		r5_icon_apply_overlay_at(icon, bug, size, 0.5f,
			R5_ICON_CORNER_BOTTOM_RIGHT);
	}
	return icon;
}


static LinkView*
make_link(const char* label, uint32 what)
{
	LinkView* link = new LinkView(NULL, label, new BMessage(what));
	link->SetExplicitMinSize(BSize(ceilf(link->StringWidth(label)) + 1,
		B_SIZE_UNSET));
	link->SetExplicitMaxSize(link->ExplicitMinSize());
	return link;
}


CrashWindow::CrashWindow(const crash_info& info)
	:
	BWindow(BRect(0, 0, 100, 50), info.name, B_TITLED_WINDOW_LOOK,
		B_FLOATING_ALL_WINDOW_FEEL, B_CLOSE_ON_ESCAPE | B_NOT_RESIZABLE
			| B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_ASYNCHRONOUS_CONTROLS
			| B_AUTO_UPDATE_SIZE_LIMITS, B_ALL_WORKSPACES),
	fAction(kActionSaveReportTeam),
	fAnswer(NULL),
	fAnswered(-1)
{
	const float unit = be_plain_font->Size() / 12;

	BBitmap* icon = icon_with_bug(info.path, floorf(48 * unit + 0.5f));
	BIconView* iconView = new BIconView("icon", icon);
	delete icon;

	BString title(B_TRANSLATE("%app% stopped working"));
	title.ReplaceFirst("%app%", info.name);
	BStringView* heading = new BStringView("heading", title);
	BFont font(be_bold_font);
	font.SetSize(ceilf(be_plain_font->Size() * 7 / 6));
	heading->SetFont(&font);
	heading->SetTruncation(B_TRUNCATE_MIDDLE);
	heading->SetExplicitMinSize(BSize(330 * unit, B_SIZE_UNSET));

	BTextView* text = new BTextView("text", be_plain_font, NULL, B_WILL_DRAW);
	text->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color color = ui_color(B_PANEL_TEXT_COLOR);
	text->SetFontAndColor(be_plain_font, B_FONT_ALL, &color);
	text->SetInsets(0, 0, 0, 0);
	text->MakeEditable(false);
	text->MakeSelectable(false);
	text->SetText(info.saves
		? B_TRANSLATE("Your other apps keep running. R5 saves a report, so "
			"you can see what went wrong.")
		: B_TRANSLATE("Your other apps keep running."));
	text->SetExplicitMinSize(BSize(330 * unit, B_SIZE_UNSET));
	text->SetExplicitMaxSize(BSize(330 * unit, B_SIZE_UNSET));

	BButton* close = NULL;
	BButton* again = NULL;
	if (info.canOpenAgain) {
		close = new BButton("close", B_TRANSLATE("Close"),
			new BMessage(kActionSaveReportTeam));
		again = new BAccentButton("again", B_TRANSLATE("Open again"),
			new BMessage(kActionOpenAgain));
	} else {
		close = new BAccentButton("close", B_TRANSLATE("Close"),
			new BMessage(kActionSaveReportTeam));
	}
	BButton* report = new BButton("report", B_TRANSLATE("Show report"),
		new BMessage(kActionShowReport));

	BGroupView* buttons = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(buttons)
		.SetInsets(14 * unit, 12 * unit)
		.Add(report)
		.AddGlue()
		.Add(close);
	if (again != NULL)
		buttons->GroupLayout()->AddView(again);

	LinkView* debug = make_link(B_TRANSLATE("Debug"), kActionDebugTeam);
	LinkView* core = make_link(B_TRANSLATE("Write core file"),
		kActionWriteCoreFile);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL, 20 * unit)
			.SetInsets(20 * unit, 22 * unit, 20 * unit, 18 * unit)
			.AddGroup(B_VERTICAL, 0)
				.Add(iconView)
				.AddGlue()
			.End()
			.AddGroup(B_VERTICAL, 4 * unit)
				.Add(heading)
				.Add(text)
				.AddStrut(10 * unit)
				.AddGroup(B_HORIZONTAL, 5 * unit)
					.Add(debug)
					.Add(new BStringView(NULL, "\xC2\xB7"))
					.Add(core)
					.AddGlue()
				.End()
			.End()
		.End()
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(buttons);

	debug->SetTarget(this);
	core->SetTarget(this);
	if (!info.canReport)
		report->Hide();
	SetDefaultButton(again != NULL ? again : close);

	ResizeToPreferred();
	CenterOnScreen();
}


void
CrashWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kActionDebugTeam:
		case kActionWriteCoreFile:
		case kActionSaveReportTeam:
		case kActionShowReport:
		case kActionOpenAgain:
			fAction = message->what;
			PostMessage(B_QUIT_REQUESTED);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
CrashWindow::QuitRequested()
{
	*fAnswer = fAction;
	release_sem(fAnswered);
	return true;
}


int32
CrashWindow::Go()
{
	int32 answer = kActionSaveReportTeam;
	const sem_id answered = create_sem(0, "crash window");
	if (answered < 0) {
		Lock();
		Quit();
		return answer;
	}
	fAnswer = &answer;
	fAnswered = answered;
	Show();
	while (acquire_sem(answered) == B_INTERRUPTED) {
	}
	delete_sem(answered);
	return answer;
}
