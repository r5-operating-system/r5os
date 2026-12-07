/*
 * Copyright 2003-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jonas Sundström, jonas@kirilla.com
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 *
 * Since 7 Dec 2026 (#5005) the window shows a Format menu with every format
 * the Archive Kit can write, and a Compress button: the files wait until
 * the person has picked the format.
 */


#include "ZipOMaticWindow.h"

#include <stdio.h>
#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <Locale.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <R5Archive.h>
// SPDX-SnippetEnd
#include <Path.h>
#include <Roster.h>
#include <Screen.h>
#include <SeparatorView.h>
#include <String.h>
#include <StringFormat.h>

#include "ZipOMatic.h"
#include "ZipOMaticActivity.h"
#include "ZipOMaticMisc.h"
#include "ZipperThread.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "file:ZipOMaticWindow.cpp"


ZippoWindow::ZippoWindow(BList windowList, bool keepOpen)
	:
	BWindow(BRect(0, 0, 0, 0), "Zip-O-Matic", B_TITLED_WINDOW,
		B_NOT_RESIZABLE	| B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE),
	fWindowList(windowList),
	fThread(NULL),
	fKeepOpen(keepOpen),
	fZippingWasStopped(false),
	fFileCount(0),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fFormatField(NULL),
	fCompressButton(NULL),
	fPendingRefs(NULL),
// SPDX-SnippetEnd
	fWindowInvoker(new BInvoker(new BMessage(ZIPPO_QUIT_OR_CONTINUE), NULL,
		this))
{
	fActivityView = new Activity("activity");
	fActivityView->SetExplicitMinSize(BSize(171, 17));

	fArchiveNameView = new BStringView("archive_text", "");
	fArchiveNameView->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_UNSET));

	fZipOutputView = new BStringView("output_text",
		B_TRANSLATE("Drop files here."));
	fZipOutputView->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_UNSET));

	fStopButton = new BButton("stop", B_TRANSLATE("Stop"),
		new BMessage(B_QUIT_REQUESTED));
	fStopButton->SetEnabled(false);
	fStopButton->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT,
		B_ALIGN_VERTICAL_UNSET));

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Every format the Archive Kit can write, Zip marked first.
	BPopUpMenu* formats = new BPopUpMenu("formats");
	BArchiveKit::BArchiveRoster* roster
		= BArchiveKit::BArchiveRoster::Default();
	int32 count = roster != NULL ? roster->CountFormats() : 0;
	for (int32 i = 0; i < count; i++) {
		BArchiveKit::archive_format_info info;
		if (roster->GetFormatInfo(i, &info) != B_OK
			|| (info.abilities & BArchiveKit::B_ARCHIVE_CAN_WRITE) == 0)
			continue;
		BMessage* chosen = new BMessage(ZIPPO_FORMAT_CHOSEN);
		chosen->AddString("format", info.name);
		BMenuItem* item = new BMenuItem(info.label, chosen);
		formats->AddItem(item);
		if (strcmp(info.name, "zip") == 0)
			item->SetMarked(true);
	}
	if (formats->FindMarked() == NULL && formats->ItemAt(0) != NULL)
		formats->ItemAt(0)->SetMarked(true);
	fFormatField = new BMenuField("format", B_TRANSLATE("Format:"), formats);

	fCompressButton = new BButton("compress", B_TRANSLATE("Compress"),
		new BMessage(ZIPPO_COMPRESS));
	fCompressButton->SetEnabled(false);

// SPDX-SnippetEnd
	BSeparatorView* separator = new BSeparatorView(B_HORIZONTAL);

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_VERTICAL, 10)
			.Add(fActivityView)
			.Add(fArchiveNameView)
			.Add(fZipOutputView)
			.Add(separator)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			.AddGroup(B_HORIZONTAL)
				.Add(fFormatField)
				.AddGlue()
				.Add(fStopButton)
				.Add(fCompressButton)
				.End()
// SPDX-SnippetEnd
			.SetInsets(14, 14, 14, 14)
			.End()
		.End();

	_FindBestPlacement();
}


ZippoWindow::~ZippoWindow()
{
	delete fWindowInvoker;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete fPendingRefs;
// SPDX-SnippetEnd
}


void
ZippoWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_REFS_RECEIVED:
		case B_SIMPLE_DATA:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// A window takes one set of files; more go to a new window.
			if (IsZipping() || fPendingRefs != NULL) {
				message->what = B_REFS_RECEIVED;
				be_app_messenger.SendMessage(message);
			} else {
				_SetPending(message);
			}
			break;

		case ZIPPO_COMPRESS:
			if (!IsZipping() && fPendingRefs != NULL)
				_StartZipping();
			break;

		case ZIPPO_FORMAT_CHOSEN:
		{
			// The menu marks its own item; this also takes the message
			// from a script ("hey ... 'frmt' of Window 0 with format=7z").
			const char* format;
			if (IsZipping()
				|| message->FindString("format", &format) != B_OK)
				break;
			BMenu* menu = fFormatField->Menu();
			for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
				const char* name;
				if (item->Message() != NULL
					&& item->Message()->FindString("format", &name) == B_OK
					&& strcmp(name, format) == 0) {
					item->SetMarked(true);
					break;
				}
			}
			break;
		}

		case ZIPPO_ENTRY_ADDED:
		{
			static BStringFormat format(B_TRANSLATE("{0, plural, "
				"one{# file added.} other{# files added.}}"));
			fFileCount++;
			BString output;
			format.Format(output, fFileCount);
			fZipOutputView->SetText(output.String());
			break;
		}
// SPDX-SnippetEnd

		case ZIPPO_THREAD_EXIT:
			fThread = NULL;
			fActivityView->Stop();
			fStopButton->SetEnabled(false);
			fArchiveNameView->SetText(" ");
			if (fZippingWasStopped)
				fZipOutputView->SetText(B_TRANSLATE("Stopped"));
			else
				fZipOutputView->SetText(B_TRANSLATE("Archive created OK"));

			_CloseWindowOrKeepOpen();
			break;

		case ZIPPO_THREAD_EXIT_ERROR:
			// TODO: figure out why this case does not happen when it should
			fThread = NULL;
			fActivityView->Stop();
			fStopButton->SetEnabled(false);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		{
			// The reason, as the thread knows it, on the line above.
			BString error;
			message->FindString("error", &error);
			fArchiveNameView->SetText(error.String());
			fZipOutputView->SetText(B_TRANSLATE("Error creating archive"));
			break;
		}
// SPDX-SnippetEnd

		case ZIPPO_TASK_DESCRIPTION:
		{
			BString filename;
			if (message->FindString("archive_filename", &filename) == B_OK) {
				fArchiveName = filename;
				BString temp(B_TRANSLATE("Creating archive: %s"));
				temp.ReplaceFirst("%s", filename.String());
				fArchiveNameView->SetText(temp.String());
			}
			break;
		}

		case ZIPPO_LINE_OF_STDOUT:
		{
			BString string;
			if (message->FindString("zip_output", &string) == B_OK) {
				if (string.FindFirst("Adding: ") == 0) {

					// This is a workaround for the current window resizing
					// behavior as the window resizes for each line of output.
					// Instead of showing the true output of /bin/zip
					// we display a file count and whether the archive is
					// being created (added to) or if we're updating an
					// already existing archive.

					static BStringFormat format(B_TRANSLATE("{0, plural, "
						"one{# file added.} other{# files added.}}"));
					BString output;
					format.Format(output, fFileCount);

					fFileCount++;

					fZipOutputView->SetText(output.String());
				} else {
					fZipOutputView->SetText(string.String());
				}
			}
			break;
		}

		case ZIPPO_QUIT_OR_CONTINUE:
		{
			int32 which_button = -1;
			if (message->FindInt32("which", &which_button) == B_OK) {
				if (which_button == 0) {
					StopZipping();
				} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (fThread != NULL)
						fThread->ResumeZipping();
// SPDX-SnippetEnd

					fActivityView->Start();
				}
			}
			break;
		}

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
ZippoWindow::QuitRequested()
{
	if (!IsZipping()) {
		BMessage message(ZIPPO_WINDOW_QUIT);
		message.AddRect("frame", Frame());
		be_app_messenger.SendMessage(&message);
		return true;
	} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fThread->PauseZipping();
// SPDX-SnippetEnd
		fActivityView->Pause();

		BString message;
		message << B_TRANSLATE("Are you sure you want to stop creating this "
			"archive?");
		message << "\n\n";
		message << B_TRANSLATE("Filename: %s");
		message << "\n";
		message.ReplaceFirst("%s", fArchiveName.String());

		BAlert* alert = new BAlert(NULL, message.String(), B_TRANSLATE("Stop"),
			B_TRANSLATE("Continue"), NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->Go(fWindowInvoker);

		return false;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The files wait for the format and the Compress button.
void
ZippoWindow::_SetPending(BMessage* message)
{
	type_code type;
	int32 count = 0;
	if (message->GetInfo("refs", &type, &count) != B_OK || count < 1)
		return;

	fPendingRefs = new BMessage(*message);
	fPendingRefs->what = B_REFS_RECEIVED;

	static BStringFormat format(B_TRANSLATE("{0, plural, "
		"one{# item to compress.} other{# items to compress.}}"));
	BString output;
	format.Format(output, count);
	fZipOutputView->SetText(output.String());

	if (_ChosenFormat() != NULL) {
		fCompressButton->SetEnabled(true);
		fCompressButton->MakeDefault(true);
	} else {
		fZipOutputView->SetText(
			B_TRANSLATE("No archive format can be written."));
	}
	Activate();
}


// The format name of the marked menu item, NULL when there is none.
const char*
ZippoWindow::_ChosenFormat()
{
	BMenuItem* item = fFormatField->Menu()->FindMarked();
	const char* format;
	if (item == NULL || item->Message() == NULL
		|| item->Message()->FindString("format", &format) != B_OK)
		return NULL;
	return format;
}


void
ZippoWindow::_StartZipping()
{
	const char* format = _ChosenFormat();
	if (format == NULL)
		return;

	fFormatField->SetEnabled(false);
	fCompressButton->SetEnabled(false);
	fStopButton->SetEnabled(true);
	fActivityView->Start();
	fFileCount = 0;

	fThread = new ZipperThread(fPendingRefs, this, format);
	delete fPendingRefs;
	fPendingRefs = NULL;
	fThread->Start();
// SPDX-SnippetEnd

	fZippingWasStopped = false;
}


void
ZippoWindow::StopZipping()
{
	fZippingWasStopped = true;

	fStopButton->SetEnabled(false);
	fActivityView->Stop();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The thread stops after the entry it is writing, and its writer
	// removes the unfinished archive.
	fThread->Quit();
	fThread->ResumeZipping();
// SPDX-SnippetEnd

	status_t status = B_OK;
	fThread->WaitForThread(&status);
	fThread = NULL;

	fArchiveNameView->SetText(" ");
	fZipOutputView->SetText(B_TRANSLATE("Stopped"));

	_CloseWindowOrKeepOpen();
}


bool
ZippoWindow::IsZipping()
{
	if (fThread == NULL)
		return false;
	else
		return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
ZippoWindow::IsWaiting()
{
	return fPendingRefs != NULL;
}
// SPDX-SnippetEnd


void
ZippoWindow::_CloseWindowOrKeepOpen()
{
	if (!fKeepOpen)
		PostMessage(B_QUIT_REQUESTED);
}


void
ZippoWindow::_FindBestPlacement()
{
	CenterOnScreen();

	BScreen screen;
	BRect centeredRect = Frame();
	BRect tryRect = centeredRect;
	BList tryRectList;

	if (!screen.Frame().Contains(centeredRect))
		return;

	// build a list of possible locations
	tryRectList.AddItem(new BRect(centeredRect));

	// up and left
	direction primaryDirection = up;
	while (true) {
		_OffsetRect(&tryRect, primaryDirection);

		if (!screen.Frame().Contains(tryRect))
			_OffscreenBounceBack(&tryRect, &primaryDirection, left);

		if (!screen.Frame().Contains(tryRect))
			break;

		tryRectList.AddItem(new BRect(tryRect));
	}

	// down and right
	primaryDirection = down;
	tryRect = centeredRect;
	while (true) {
		_OffsetRect(&tryRect, primaryDirection);

		if (!screen.Frame().Contains(tryRect))
			_OffscreenBounceBack(&tryRect, &primaryDirection, right);

		if (!screen.Frame().Contains(tryRect))
			break;

		tryRectList.AddItem(new BRect(tryRect));
	}

	// remove rects that overlap an existing window
	for (int32 i = 0;; i++) {
		BWindow* win = static_cast<BWindow*>(fWindowList.ItemAt(i));
		if (win == NULL)
			break;

		ZippoWindow* window = dynamic_cast<ZippoWindow*>(win);
		if (window == NULL)
			continue;

		if (window == this)
			continue;

		if (window->Lock()) {
			BRect frame = window->Frame();
			for (int32 m = 0;; m++) {
				BRect* rect = static_cast<BRect*>(tryRectList.ItemAt(m));
				if (rect == NULL)
					break;

				if (frame.Intersects(*rect)) {
					tryRectList.RemoveItem(m);
					delete rect;
					m--;
				}
			}
			window->Unlock();
		}
	}

	// find nearest rect
	bool gotRect = false;
	BRect nearestRect(0, 0, 0, 0);

	while (true) {
		BRect* rect = static_cast<BRect*>(tryRectList.RemoveItem((int32)0));
		if (rect == NULL)
			break;

		nearestRect = _NearestRect(centeredRect, nearestRect, *rect);
		gotRect = true;
		delete rect;
	}

	if (gotRect)
		MoveTo(nearestRect.LeftTop());
}


void
ZippoWindow::_OffsetRect(BRect* rect, direction whereTo)
{
	float width = rect->Width();
	float height = rect->Height();

	switch (whereTo) {
		case up:
			rect->OffsetBy(0, -(height * 1.5));
			break;

		case down:
			rect->OffsetBy(0, height * 1.5);
			break;

		case left:
			rect->OffsetBy(-(width * 1.5), 0);
			break;

		case right:
			rect->OffsetBy(width * 1.5, 0);
			break;
	}
}


void
ZippoWindow::_OffscreenBounceBack(BRect* rect, direction* primaryDirection,
	direction secondaryDirection)
{
	if (*primaryDirection == up) {
		*primaryDirection = down;
	} else {
		*primaryDirection = up;
	}

	_OffsetRect(rect, *primaryDirection);
	_OffsetRect(rect, secondaryDirection);
}


BRect
ZippoWindow::_NearestRect(BRect goalRect, BRect a, BRect b)
{
	double aSum = fabs(goalRect.left - a.left) + fabs(goalRect.top - a.top);
	double bSum = fabs(goalRect.left - b.left) + fabs(goalRect.top - b.top);

	if (aSum < bSum)
		return a;
	else
		return b;
}

