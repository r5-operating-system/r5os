/*
 * Copyright 2006-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Haiku's ApplicationTypesWindow.cpp as the Apps tab of the File types page
// of Settings (owner, 18 Dec 2026, #5677). The window became a view: its
// constructor, the watching of the MIME database and Edit… are R5's; the
// list, Remove, the information and the buttons work as in FileTypes.
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "AppTypesView.h"
#include "ApplicationTypeWindow.h"
#include "FileTypeListView.h"
#include "FileTypes.h"
#include "StringView.h"

#include <Entry.h>
#include <File.h>
#include <GridLayout.h>

#include <algorithm>
#include <math.h>
// SPDX-SnippetEnd

#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <Locale.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Mime.h>
#include <NodeInfo.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OverlayScrollView.h>
// SPDX-SnippetEnd
#include <Path.h>
#include <PopUpMenu.h>
#include <Query.h>
#include <Roster.h>
#include <Screen.h>
#include <ScrollView.h>
#include <StatusBar.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextView.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <stdio.h>
#include <strings.h>

#include <tracker_private.h>


// TODO: think about adopting Tracker's info window style here (pressable path)


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Application Types Window"


class ProgressWindow : public BWindow {
	public:
		ProgressWindow(const char* message, int32 max,
			volatile bool* signalQuit);
		virtual ~ProgressWindow();

		virtual void MessageReceived(BMessage* message);

	private:
		BStatusBar*		fStatusBar;
		BButton*		fAbortButton;
		volatile bool*	fQuitListener;
};

const uint32 kMsgTypeSelected = 'typs';
const uint32 kMsgTypeInvoked = 'typi';
const uint32 kMsgRemoveUninstalled = 'runs';
const uint32 kMsgEdit = 'edit';


const char*
variety_to_text(uint32 variety)
{
	switch (variety) {
		case B_DEVELOPMENT_VERSION:
			return B_TRANSLATE("Development");
		case B_ALPHA_VERSION:
			return B_TRANSLATE("Alpha");
		case B_BETA_VERSION:
			return B_TRANSLATE("Beta");
		case B_GAMMA_VERSION:
			return B_TRANSLATE("Gamma");
		case B_GOLDEN_MASTER_VERSION:
			return B_TRANSLATE("Golden master");
		case B_FINAL_VERSION:
			return B_TRANSLATE("Final");
	}

	return "-";
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: Haiku's constructor, with the operator at the start of the line.
ProgressWindow::ProgressWindow(const char* message,
	int32 max, volatile bool* signalQuit)
	:
	BWindow(BRect(0, 0, 300, 200), B_TRANSLATE("Progress"), B_MODAL_WINDOW_LOOK,
		B_MODAL_SUBSET_WINDOW_FEEL, B_ASYNCHRONOUS_CONTROLS | B_NOT_CLOSABLE
			| B_NOT_V_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS),
	fQuitListener(signalQuit)
{
	char count[100];
	snprintf(count, sizeof(count), "/%" B_PRId32, max);

	fStatusBar = new BStatusBar("status", message, count);
	fStatusBar->SetMaxValue(max);
	fAbortButton = new BButton("abort", B_TRANSLATE("Abort"),
		new BMessage(B_CANCEL));

	float padding = be_control_look->DefaultItemSpacing();
	BLayoutBuilder::Group<>(this, B_VERTICAL, padding)
		.SetInsets(padding, padding, padding, padding)
		.Add(fStatusBar)
		.Add(fAbortButton);

	// center on screen
	BScreen screen(this);
	MoveTo(screen.Frame().left + (screen.Frame().Width()
			- Bounds().Width()) / 2.0f,
		screen.Frame().top + (screen.Frame().Height()
			- Bounds().Height()) / 2.0f);
}
// SPDX-SnippetEnd


ProgressWindow::~ProgressWindow()
{
}


void
ProgressWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_UPDATE_STATUS_BAR:
			char count[100];
			snprintf(count, sizeof(count), "%" B_PRId32,
				(int32)fStatusBar->CurrentValue() + 1);

			fStatusBar->Update(1, NULL, count);
			break;

		case B_CANCEL:
			fAbortButton->SetEnabled(false);
			if (fQuitListener != NULL)
				*fQuitListener = true;
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
AppTypesView::AppTypesView()
	:
	BGroupView("apps", B_HORIZONTAL, B_USE_DEFAULT_SPACING)
{
	BAlignment labelAlignment = be_control_look->DefaultLabelAlignment();
	float u = be_plain_font->Size() / 12.0f;

	// Application list

	fTypeListView = new FileTypeListView("listview", "application", true,
		true);
	fTypeListView->SetSelectionMessage(new BMessage(kMsgTypeSelected));
	fTypeListView->SetInvocationMessage(new BMessage(kMsgTypeInvoked));

	BScrollView* scrollView
		= new BAppearanceKit::BOverlayScrollView("scrollview", fTypeListView);
	// The list fills its column.
	scrollView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		B_SIZE_UNLIMITED));

	fRemoveButton = new BButton("remove", B_TRANSLATE("Remove missing apps"),
		new BMessage(kMsgRemoveUninstalled));

	// Information, as one grid (no boxes, so it fits the page)

	fNameView = new StringView(B_TRANSLATE("Name:"), NULL);
	fNameView->TextView()->SetExplicitAlignment(labelAlignment);
	fNameView->LabelView()->SetExplicitAlignment(labelAlignment);
	fSignatureView = new StringView(B_TRANSLATE("Signature:"), NULL);
	fSignatureView->TextView()->SetExplicitAlignment(labelAlignment);
	fSignatureView->LabelView()->SetExplicitAlignment(labelAlignment);
	fPathView = new StringView(B_TRANSLATE("Folder:"), NULL);
	fPathView->TextView()->SetExplicitAlignment(labelAlignment);
	fPathView->LabelView()->SetExplicitAlignment(labelAlignment);
	fVersionView = new StringView(B_TRANSLATE("Version:"), NULL);
	fVersionView->TextView()->SetExplicitAlignment(labelAlignment);
	fVersionView->LabelView()->SetExplicitAlignment(labelAlignment);
	fDescriptionLabel = new StringView(B_TRANSLATE("Description:"), NULL);
	fDescriptionLabel->LabelView()->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));
	fDescriptionView = new BTextView("description");
	fDescriptionView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fDescriptionView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fDescriptionView->MakeEditable(false);
	fDescriptionView->MakeSelectable(false);
	// Its first line on the label's line (run 10 showed it a line lower).
	fDescriptionView->SetInsets(0, 0, 0, 0);
	fDescriptionView->SetExplicitAlignment(
		BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
	fDescriptionView->SetExplicitMinSize(BSize(B_SIZE_UNSET,
		roundf(u * 50.0f)));
	fDescriptionView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		roundf(u * 80.0f)));

	// Buttons; Open and Show in Tracker get their messages in _SetType()

	fEditButton = new BButton("edit", B_TRANSLATE("Edit" B_UTF8_ELLIPSIS),
		new BMessage(kMsgEdit));
	fLaunchButton = new BButton("launch", B_TRANSLATE("Open"), NULL);
	fTrackerButton = new BButton("tracker", B_TRANSLATE("Show in Tracker"),
		NULL);

	// A value may grow (a BStringView's maximum is its text): otherwise the
	// grid gives the space it cannot use to the label column and the list.
	StringView* values[] = { fNameView, fSignatureView, fPathView,
		fVersionView };
	for (size_t i = 0; i < B_COUNT_OF(values); i++) {
		values[i]->TextView()->SetExplicitMaxSize(
			BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	}

	// The list and "Remove missing apps" share the list column's left edge.
	BGroupView* listColumn = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(listColumn)
		.Add(scrollView, 1.0f)
		.AddGroup(B_HORIZONTAL)
			.Add(fRemoveButton)
			.AddGlue()
			.End();

	BGroupView* infoColumn = new BGroupView(B_VERTICAL,
		B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(infoColumn)
			.AddGrid(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
				.GetLayout(&fInfoGrid)
				.Add(fNameView->LabelView(), 0, 0)
				.Add(fNameView->TextView(), 1, 0)
				.Add(fSignatureView->LabelView(), 0, 1)
				.Add(fSignatureView->TextView(), 1, 1)
				.Add(fPathView->LabelView(), 0, 2)
				.Add(fPathView->TextView(), 1, 2)
				.Add(fVersionView->LabelView(), 0, 3)
				.Add(fVersionView->TextView(), 1, 3)
				.Add(fDescriptionLabel->LabelView(), 0, 4)
				.Add(fDescriptionView, 1, 4)
				.SetColumnWeight(1, 1.0f)
				.End()
			.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
				.AddGlue()
				.Add(fEditButton)
				.Add(fLaunchButton)
				.Add(fTrackerButton)
				.End()
			.AddGlue();
	file_types_add_columns(this, listColumn, infoColumn);

	_SetType(NULL);
}


AppTypesView::~AppTypesView()
{
}


float
AppTypesView::LabelWidth() const
{
	StringView* labels[] = { fNameView, fSignatureView, fPathView,
		fVersionView, fDescriptionLabel };
	float width = 0;
	for (size_t i = 0; i < B_COUNT_OF(labels); i++) {
		width = std::max(width,
			ceilf(be_plain_font->StringWidth(labels[i]->Label())));
	}
	return width;
}


void
AppTypesView::SetLabelWidth(float width)
{
	// As on the File types tab: the label column is as wide as the widest
	// label of both tabs and takes no extra space.
	fInfoGrid->SetColumnWeight(0, 0.0f);
	fInfoGrid->SetMinColumnWidth(0, width);
}


void
file_types_add_columns(BGroupView* tab, BView* left, BView* right)
{
	// Each column has one minimum (in font units, so neither depends on
	// what it holds) and no maximum; the space above the two minimums is
	// split 4:6. Both tabs call this, so their columns are the same.
	float u = be_plain_font->Size() / 12.0f;
	left->SetExplicitMinSize(BSize(roundf(u * 200.0f), B_SIZE_UNSET));
	left->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
	right->SetExplicitMinSize(BSize(roundf(u * 400.0f), B_SIZE_UNSET));
	right->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
	tab->GroupLayout()->AddView(left, 4.0f);
	tab->GroupLayout()->AddView(right, 6.0f);
}


void
AppTypesView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fTypeListView->SetTarget(this);
	fRemoveButton->SetTarget(this);
	fEditButton->SetTarget(this);
	BMimeType::StartWatching(BMessenger(this));
}


void
AppTypesView::DetachedFromWindow()
{
	BMimeType::StopWatching(BMessenger(this));
	BGroupView::DetachedFromWindow();
}


//! Edit…: FileTypes' Application type window, opened by Settings itself.
void
AppTypesView::_OpenApplicationType(const entry_ref& ref)
{
	BEntry entry(&ref, true);
	BFile file(&entry, B_READ_ONLY);
	if (file.InitCheck() != B_OK || !is_application(file)) {
		error_alert(B_TRANSLATE("Couldn't open this app's file types."),
			file.InitCheck() != B_OK ? file.InitCheck() : B_BAD_TYPE);
		return;
	}
	BMessage settings;
	BWindow* window = new ApplicationTypeWindow(settings, entry);
	place_sub_window(window, Window());
	window->Show();
}
// SPDX-SnippetEnd


void
AppTypesView::_RemoveUninstalled()
{
	// Note: this runs in the looper's thread, which isn't that nice

	int32 removed = 0;
	volatile bool quit = false;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BWindow* progressWindow = new ProgressWindow(
		B_TRANSLATE("Removing missing apps"),
		fTypeListView->FullListCountItems(), &quit);
	// Not closable, so Abort is the only way out; the messenger still
	// checks that the window is there before it is locked at the end.
	BMessenger progressMessenger(progressWindow);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	progressWindow->AddToSubset(Window());
// SPDX-SnippetEnd
	progressWindow->Show();

	for (int32 i = fTypeListView->FullListCountItems(); i-- > 0 && !quit;) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		FileTypeItem* item = dynamic_cast<FileTypeItem*>
			(fTypeListView->FullListItemAt(i));
// SPDX-SnippetEnd
		progressWindow->PostMessage(B_UPDATE_STATUS_BAR);

		if (item == NULL)
			continue;

		// search for application on all volumes

		bool found = false;

		BVolumeRoster volumeRoster;
		BVolume volume;
		while (volumeRoster.GetNextVolume(&volume) == B_OK) {
			if (!volume.KnowsQuery())
				continue;

			BQuery query;
			query.PushAttr("BEOS:APP_SIG");
			query.PushString(item->Type());
			query.PushOp(B_EQ);

			query.SetVolume(&volume);
			query.Fetch();

			entry_ref ref;
			if (query.GetNextRef(&ref) == B_OK) {
				found = true;
				break;
			}
		}

		if (!found) {
			BMimeType mimeType(item->Type());
			mimeType.Delete();

			removed++;

			// We're blocking the message loop that received the MIME changes,
			// so we dequeue all waiting messages from time to time
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (removed % 10 == 0)
				Window()->UpdateIfNeeded();
// SPDX-SnippetEnd
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The window writes Abort into "quit" on this stack, so it is gone
	// before this function returns: Quit() from this thread waits for it.
	if (progressMessenger.LockTarget())
		progressWindow->Quit();
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	static BStringFormat format(B_TRANSLATE("{0, plural, "
		"=0{No missing apps found.} "
		"one{Removed # missing app.} "
		"other{Removed # missing apps.}}"));
// SPDX-SnippetEnd
	BString message;
	format.Format(message, removed);

	error_alert(message, B_OK, B_INFO_ALERT);
}


void
AppTypesView::_SetType(BMimeType* type, int32 forceUpdate)
{
	if (type == NULL) {
		fCurrentType.Unset();

		// Information group
		fNameView->SetText(NULL);
		fNameView->SetEnabled(false);
		fSignatureView->SetText(NULL);
		fSignatureView->SetEnabled(false);
		fPathView->SetText(NULL);
		fPathView->SetEnabled(false);

		// Version group
		fVersionView->SetText(NULL);
		fVersionView->SetEnabled(false);
		fDescriptionView->SetText(NULL);
		fDescriptionLabel->SetEnabled(true);

		// Buttons
		fEditButton->SetEnabled(false);
		fLaunchButton->SetMessage(NULL);
		fLaunchButton->SetEnabled(false);
		fTrackerButton->SetMessage(NULL);
		fTrackerButton->SetEnabled(false);

		return;
	}

	if (fCurrentType == *type) {
		if (!forceUpdate)
			return;
	} else
		forceUpdate = B_EVERYTHING_CHANGED;

	if (&fCurrentType != type)
		fCurrentType.SetTo(type->Type());

	fSignatureView->SetText(type->Type());
	fSignatureView->SetEnabled(true);

	if ((forceUpdate & B_SHORT_DESCRIPTION_CHANGED) != 0) {
		char description[B_MIME_TYPE_LENGTH];

		if (type->GetShortDescription(description) != B_OK) {
			fNameView->SetText("");
			fNameView->SetEnabled(false);
		} else {
			fNameView->SetText(description);
			fNameView->SetEnabled(true);
		}
	}

	if ((forceUpdate & B_APP_HINT_CHANGED) != 0) {
		bool appInfoFound = false;
		entry_ref ref;

		if (be_roster->FindApp(fCurrentType.Type(), &ref) == B_OK) {
			// Set launch message
			BMessenger tracker(kTrackerSignature);
			BMessage* message = new BMessage(B_REFS_RECEIVED);
			message->AddRef("refs", &ref);

			fLaunchButton->SetMessage(message);
			fLaunchButton->SetTarget(tracker);
			fLaunchButton->SetEnabled(true);

			// update version information

			BFile file(&ref, B_READ_ONLY);
			if (file.InitCheck() == B_OK) {
				fEditButton->SetEnabled(true);

				BAppFileInfo appInfo(&file);
				version_info versionInfo;
				if (appInfo.InitCheck() == B_OK
					&& appInfo.GetVersionInfo(&versionInfo, B_APP_VERSION_KIND)
						== B_OK) {
					char version[256];
					snprintf(version, sizeof(version),
						"%" B_PRIu32 ".%" B_PRIu32 ".%" B_PRIu32 ", %s/%" B_PRIu32,
						versionInfo.major, versionInfo.middle,
						versionInfo.minor,
						variety_to_text(versionInfo.variety),
						versionInfo.internal);

					fVersionView->SetText(version);
					fVersionView->SetEnabled(true);
					fDescriptionView->SetText(versionInfo.long_info);
					fDescriptionLabel->SetEnabled(true);

					appInfoFound = true;
				}
			} else {
				fEditButton->SetEnabled(false);
			}
		} else {
			fEditButton->SetEnabled(false);
			fLaunchButton->SetMessage(NULL);
			fLaunchButton->SetEnabled(false);
		}

		if (!appInfoFound) {
			fVersionView->SetText(NULL);
			fVersionView->SetEnabled(false);
			fDescriptionView->SetText(NULL);
			fDescriptionLabel->SetEnabled(false);
		}

		BPath path(&ref);
		if (path.InitCheck() == B_OK) {
			// Set path
			path.GetParent(&path);
			fPathView->SetText(path.Path());
			fPathView->SetEnabled(true);

			// Set "Show In Tracker" message
			BEntry entry(path.Path());
			entry_ref directoryRef;
			if (entry.GetRef(&directoryRef) == B_OK) {
				BMessenger tracker(kTrackerSignature);
				BMessage* message = new BMessage(B_REFS_RECEIVED);
				message->AddRef("refs", &directoryRef);

				fTrackerButton->SetMessage(message);
				fTrackerButton->SetTarget(tracker);
				fTrackerButton->SetEnabled(true);
			} else {
				fTrackerButton->SetMessage(NULL);
				fTrackerButton->SetEnabled(false);
			}
		} else {
			fPathView->SetText(NULL);
			fPathView->SetEnabled(false);
			fTrackerButton->SetMessage(NULL);
			fTrackerButton->SetEnabled(false);
		}
	}
}


void
AppTypesView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTypeSelected:
		{
			int32 index;
			if (message->FindInt32("index", &index) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				FileTypeItem* item = dynamic_cast<FileTypeItem*>(
					fTypeListView->ItemAt(index));
// SPDX-SnippetEnd
				if (item != NULL) {
					BMimeType type(item->Type());
					_SetType(&type);
				} else
					_SetType(NULL);
			}
			break;
		}

		case kMsgTypeInvoked:
		{
			int32 index;
			if (message->FindInt32("index", &index) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				FileTypeItem* item = dynamic_cast<FileTypeItem*>(
					fTypeListView->ItemAt(index));
				if (item != NULL) {
					// As _SetType() finds it for Edit…, also when the type
					// has no application hint.
					entry_ref ref;
					if (be_roster->FindApp(item->Type(), &ref) == B_OK)
						_OpenApplicationType(ref);
				}
// SPDX-SnippetEnd
			}
			break;
		}

		case kMsgEdit:
			fTypeListView->Invoke();
			break;

		case kMsgRemoveUninstalled:
			_RemoveUninstalled();
			break;

		case B_META_MIME_CHANGED:
		{
			const char* type;
			int32 which;
			if (message->FindString("be:type", &type) != B_OK
				|| message->FindInt32("be:which", &which) != B_OK) {
				break;
			}

			if (fCurrentType.Type() == NULL)
				break;

			if (!strcasecmp(fCurrentType.Type(), type)) {
				if (which != B_MIME_TYPE_DELETED)
					_SetType(&fCurrentType, which);
				else
					_SetType(NULL);
			}
			break;
		}

		default:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BGroupView::MessageReceived(message);
// SPDX-SnippetEnd
	}
}
