/*
 * Copyright 2001-2010, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Pfeiffer
 */


#include "JobListView.h"

#include <stdio.h>

#include <Catalog.h>
#include <ControlLook.h>
#include <Locale.h>
#include <MimeType.h>
#include <Roster.h>
#include <StringFormat.h>
#include <Window.h>

#include "pr_server.h"
#include "Globals.h"
#include "Jobs.h"
#include "Messages.h"
#include "SpoolFolder.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Alert.h>
#include <Directory.h>
#include <Entry.h>
#include <Messenger.h>
#include <Node.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5PrintServer.h>
#include <StringForSize.h>

#include <algorithm>
#include <pwd.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "JobListView"


// #pragma mark -- JobListView


JobListView::JobListView(BRect frame)
	:
	Inherited(frame, "jobs_list", B_SINGLE_SELECTION_LIST, B_FOLLOW_ALL,
		B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	,
	fRowButtons(false)
// SPDX-SnippetEnd
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
JobListView::JobListView(const char* name)
	:
	Inherited(name, B_SINGLE_SELECTION_LIST,
		B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE),
	fRowButtons(false)
{
}


// SPDX-SnippetEnd
JobListView::~JobListView()
{
	while (!IsEmpty())
		delete RemoveItem((int32)0);
}


void
JobListView::AttachedToWindow()
{
	Inherited::AttachedToWindow();

	SetSelectionMessage(new BMessage(kMsgJobSelected));
	SetTarget(Window());
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
JobListView::SetSpoolFolder(Folder* folder)// SPDX-SnippetEnd

{
	// clear list
	while (!IsEmpty())
		delete RemoveItem((int32)0);

	if (folder == NULL)
		return;

	// Find directory containing printer definition nodes
	for (int32 i = 0; i < folder->CountJobs(); i++)
		AddJob(folder->JobAt(i));
}


JobItem*
JobListView::FindJob(Job* job) const
{
	const int32 n = CountItems();
	for (int32 i = 0; i < n; i++) {
		JobItem* item = dynamic_cast<JobItem*>(ItemAt(i));
		if (item && item->GetJob() == job)
			return item;
	}
	return NULL;
}


JobItem*
JobListView::SelectedItem() const
{
	return dynamic_cast<JobItem*>(ItemAt(CurrentSelection()));
}


void
JobListView::AddJob(Job* job)
{
	AddItem(new JobItem(job));
	Invalidate();
}


void
JobListView::RemoveJob(Job* job)
{
	JobItem* item = FindJob(job);
	if (item) {
		RemoveItem(item);
		delete item;
		Invalidate();
	}
}


void
JobListView::UpdateJob(Job* job)
{
	JobItem* item = FindJob(job);
	if (item) {
		item->Update();
		InvalidateItem(IndexOf(item));
	}
}


void
JobListView::RestartJob()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	RestartJob(SelectedItem());
// SPDX-SnippetEnd
}


void
JobListView::CancelJob()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	CancelJob(SelectedItem());
}


/*!	A request about one job to print_server's admin port, which checks that
	the job is the sender's own or that the sender is an administrator.
*/
static status_t
send_job_request(uint32 what, JobItem* item)
{
	const entry_ref& ref = item->GetJob()->EntryRef();
	BEntry entry(&ref);
	BEntry folder;
	char printer[B_FILE_NAME_LENGTH];
	if (entry.GetParent(&folder) != B_OK || folder.GetName(printer) != B_OK)
		return B_ENTRY_NOT_FOUND;
	BMessage request(what);
	request.AddString("printer", printer);
	request.AddString("job", ref.name);
	BMessage reply;
	status_t status = r5_admin_send(BMessenger(PSRV_SIGNATURE_TYPE),
		&request, &reply);
	if (status == B_OK)
		status = reply.GetInt32("status", B_ERROR);
	return status;
}


status_t
JobListView::CancelJob(JobItem* item)
{
	// Haiku set the status and removed the file itself; a person who may
	// not write the printer folder asks print_server.
	if (item == NULL || !item->CanCancel())
		return B_NOT_ALLOWED;
	return send_job_request(R5_PSRV_CANCEL_JOB, item);
}


status_t
JobListView::RestartJob(JobItem* item)
{
	// Haiku set the status to waiting itself; print_server does it now.
	if (item == NULL || item->GetJob()->Status() != kFailed)
		return B_NOT_ALLOWED;
	return send_job_request(R5_PSRV_RESTART_JOB, item);
}


void
JobListView::SetRowButtons(bool show)
{
	if (fRowButtons == show)
		return;
	fRowButtons = show;
	Invalidate();
}


void
JobListView::MouseDown(BPoint where)
{
	if (fRowButtons) {
		int32 index = IndexOf(where);
		JobItem* item = dynamic_cast<JobItem*>(ItemAt(index));
		if (item != NULL && item->CanCancel()
			&& item->CancelFrame(ItemFrame(index)).Contains(where)) {
			// A failed job's button tries it again.
			BMessage message(item->GetJob()->Status() == kFailed
				? kMsgRestartJob : kMsgCancelJob);
			message.AddInt32("index", index);
			Invoke(&message);
			return;
		}
	}
	Inherited::MouseDown(where);
}
// SPDX-SnippetEnd


// #pragma mark -- JobItem


JobItem::JobItem(Job* job)
	:
	BListItem(0, false),
	fJob(job),
	fIcon(NULL)
{
	fJob->Acquire();
	Update();
}


JobItem::~JobItem()
{
	fJob->Release();
	delete fIcon;
}


void
JobItem::Update()
{
	BNode node(&fJob->EntryRef());
	if (node.InitCheck() != B_OK)
		return;

	node.ReadAttrString(PSRV_SPOOL_ATTR_DESCRIPTION, &fName);

	BString mimeType;
	node.ReadAttrString(PSRV_SPOOL_ATTR_MIMETYPE, &mimeType);

	entry_ref ref;
	if (fIcon == NULL && be_roster->FindApp(mimeType.String(), &ref) == B_OK) {
		BRect rect(BPoint(0, 0), be_control_look->ComposeIconSize(B_LARGE_ICON));
		fIcon = new BBitmap(rect, B_RGBA32);
		BMimeType type(mimeType.String());
		if (type.GetIcon(fIcon, (icon_size)(rect.IntegerHeight() + 1)) != B_OK) {
			delete fIcon;
			fIcon = NULL;
		}
	}

	fPages = "";
	int32 pages;
	static BStringFormat format(B_TRANSLATE("{0, plural, "
		"=-1{??? pages}"
		"=1{# page}"
		"other{# pages}}"));

	if (node.ReadAttr(PSRV_SPOOL_ATTR_PAGECOUNT,
		B_INT32_TYPE, 0, &pages, sizeof(pages)) == sizeof(pages)) {
		format.Format(fPages, pages);
	} else {
		// unknown page count, probably the printer is paginating without
		// software help.
		format.Format(fPages, -1);
	}

	fSize = "";
	off_t size;
	if (node.GetSize(&size) == B_OK) {
		char buffer[80];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Haiku's size text (reuse audit A9): a large job in MB, not
		// "30720.00 KB".
		fSize = string_for_size((double)size, buffer, sizeof(buffer));
// SPDX-SnippetEnd
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The account the job belongs to: the r5:owner attribute that
	// print_server sets when it takes the job, else the file's owner.
	int32 owner = -1;
	if (node.ReadAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0, &owner,
			sizeof(owner)) != sizeof(owner)) {
		uid_t fileOwner;
		owner = node.GetOwner(&fileOwner) == B_OK ? (int32)fileOwner : -1;
	}
	struct passwd* account = owner >= 0 ? getpwuid((uid_t)owner) : NULL;
	fAccount = account != NULL ? account->pw_name : "";

// SPDX-SnippetEnd
	fStatus = "";
	switch (fJob->Status()) {
		case kWaiting:
			fStatus = B_TRANSLATE("Waiting");
			break;

		case kProcessing:
			fStatus = B_TRANSLATE("Processing");
			break;

		case kFailed:
			fStatus = B_TRANSLATE("Failed");
			break;

		case kCompleted:
			fStatus = B_TRANSLATE("Completed");
			break;

		default:
			fStatus = B_TRANSLATE("Unknown status");
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fAccount.Length() > 0)
		fStatus << " · " << fAccount;
// SPDX-SnippetEnd
}


void
JobItem::Update(BView *owner, const BFont *font)
{
	BListItem::Update(owner, font);

	font_height height;
	font->GetHeight(&height);

	SetHeight((height.ascent + height.descent + height.leading) * 2.0 + 8.0);
}


void
JobItem::DrawItem(BView *owner, BRect, bool complete)
{
	BListView* list = dynamic_cast<BListView*>(owner);
	if (list) {
		BFont font;
		owner->GetFont(&font);

		font_height height;
		font.GetHeight(&height);
		float fntheight = height.ascent + height.descent + height.leading;

		BRect bounds = list->ItemFrame(list->IndexOf(this));

		rgb_color color = owner->ViewColor();
		rgb_color oldLowColor = owner->LowColor();
		rgb_color oldHighColor = owner->HighColor();

		if (IsSelected())
			color = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);

		owner->SetHighColor(color);
		owner->SetLowColor(color);

		owner->FillRect(bounds);

		owner->SetLowColor(oldLowColor);
		owner->SetHighColor(oldHighColor);

		BPoint iconPt(bounds.LeftTop() + BPoint(2.0, 2.0));
		float iconHeight = B_MINI_ICON;
#ifdef HAIKU_TARGET_PLATFORM_HAIKU
		if (fIcon)
			iconHeight = fIcon->Bounds().Height();
#endif
		BPoint leftTop(bounds.LeftTop() + BPoint(12.0 + iconHeight, 2.0));
		BPoint namePt(leftTop + BPoint(0.0, fntheight));
		BPoint statusPt(leftTop + BPoint(0.0, fntheight * 2.0));

		float x = owner->StringWidth(fPages.String()) + 32.0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// The Cancel button at the right, the pages and size before it.
		JobListView* jobs = dynamic_cast<JobListView*>(list);
		BRect cancel;
		if (jobs != NULL && jobs->HasRowButtons()) {
			cancel = CancelFrame(bounds);
			x += bounds.right - cancel.left;
		}
// SPDX-SnippetEnd
		BPoint pagePt(bounds.RightTop() + BPoint(-x, fntheight));
		BPoint sizePt(bounds.RightTop() + BPoint(-x, fntheight * 2.0));

		drawing_mode mode = owner->DrawingMode();
#ifdef HAIKU_TARGET_PLATFORM_HAIKU
	owner->SetDrawingMode(B_OP_ALPHA);
#else
	owner->SetDrawingMode(B_OP_OVER);
#endif

		if (fIcon)
			owner->DrawBitmap(fIcon, iconPt);

		// left of item
		BString name = fName;
		owner->TruncateString(&name, B_TRUNCATE_MIDDLE, pagePt.x - namePt.x);
		owner->DrawString(name.String(), name.Length(), namePt);
		BString status = fStatus;
		owner->TruncateString(&status, B_TRUNCATE_MIDDLE, sizePt.x - statusPt.x);
		owner->DrawString(status.String(), status.Length(), statusPt);

		// right of item
		owner->DrawString(fPages.String(), fPages.Length(), pagePt);
		owner->DrawString(fSize.String(), fSize.Length(), sizePt);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (cancel.IsValid()) {
			// A button as BButton draws it, with the control look.
			uint32 flags = CanCancel() ? 0 : BControlLook::B_DISABLED;
			rgb_color base = ui_color(B_CONTROL_BACKGROUND_COLOR);
			BRect frame(cancel);
			be_control_look->DrawButtonFrame(owner, frame, frame, base,
				owner->LowColor(), flags);
			be_control_look->DrawButtonBackground(owner, frame, frame, base,
				flags);
			owner->SetDrawingMode(B_OP_OVER);
			be_control_look->DrawLabel(owner, fJob->Status() == kFailed
				? B_TRANSLATE("Restart") : B_TRANSLATE("Cancel"), frame,
				frame, base, flags,
				BAlignment(B_ALIGN_CENTER, B_ALIGN_MIDDLE));
		}
// SPDX-SnippetEnd

		owner->SetDrawingMode(mode);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
BRect
JobItem::CancelFrame(BRect bounds) const
{
	BFont font(be_plain_font);
	font_height height;
	font.GetHeight(&height);
	float unit = be_control_look->DefaultLabelSpacing();
	// As wide as the wider of its two labels, so the rows line up.
	float width = ceilf(std::max(font.StringWidth(B_TRANSLATE("Cancel")),
		font.StringWidth(B_TRANSLATE("Restart"))) + 4 * unit);
	float buttonHeight = ceilf(height.ascent + height.descent) + 2 * unit;
	float top = floorf((bounds.top + bounds.bottom - buttonHeight) / 2);
	return BRect(bounds.right - 2 * unit - width, top, bounds.right - 2 * unit,
		top + buttonHeight);
}


bool
JobItem::CanCancel() const
{
	return fJob != NULL && fJob->Status() != kProcessing;
}
// SPDX-SnippetEnd
