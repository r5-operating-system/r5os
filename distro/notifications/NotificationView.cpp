/*
 * Copyright 2010-2017, Haiku, Inc. All Rights Reserved.
 * Copyright 2008-2009, Pier Luigi Fiorini. All Rights Reserved.
 * Copyright 2004-2008, Michael Davidson. All Rights Reserved.
 * Copyright 2004-2007, Mikael Eiman. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Davidson, slaad@bong.com.au
 *		Mikael Eiman, mikael@eiman.tv
 *		Pier Luigi Fiorini, pierluigi.fiorini@gmail.com
 *		Stephan Aßmus <superstippi@gmx.de>
 *		Adrien Destugues <pulkomandy@pulkomandy.ath.cx>
 *		Brian Hill, supernova@tycho.email
 */


#include "NotificationView.h"


#include <Bitmap.h>
#include <ControlLook.h>
#include <GroupLayout.h>
#include <LayoutUtils.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Notification.h>
#include <NumberFormat.h>
#include <Path.h>
#include <PropertyInfo.h>
#include <Roster.h>
#include <StatusBar.h>

#include <Notifications.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Catalog.h>
#include <algorithm>
#include <math.h>
#include <unistd.h>
#include <string.h>
#include <R5Icons.h>

#include "NotificationStyle.h"
// SPDX-SnippetEnd

#include "AppGroupView.h"
#include "NotificationWindow.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "NotificationView"

// The R5 look's animations (generated/NOTIFICATIONS-R5-LOOK-BRIEF.md)
static const bigtime_t kFadeIn = 180000;
static const bigtime_t kFadeOut = 150000;
static const bigtime_t kCloseUp = 150000;
static const bigtime_t kAnimationStep = 16000;


static float
ease_out(float t)
{
	if (t >= 1.0f)
		return 1.0f;
	if (t <= 0.0f)
		return 0.0f;
	float rest = 1.0f - t;
	return 1.0f - rest * rest * rest;
}
// SPDX-SnippetEnd


const int kIconStripeWidth			= 32;

property_info message_prop_list[] = {
	{ "type", {B_GET_PROPERTY, B_SET_PROPERTY, 0},
		{B_DIRECT_SPECIFIER, 0}, "get the notification type"},
	{ "app", {B_GET_PROPERTY, B_SET_PROPERTY, 0},
		{B_DIRECT_SPECIFIER, 0}, "get notification's app"},
	{ "title", {B_GET_PROPERTY, B_SET_PROPERTY, 0},
		{B_DIRECT_SPECIFIER, 0}, "get notification's title"},
	{ "content", {B_GET_PROPERTY, B_SET_PROPERTY, 0},
		{B_DIRECT_SPECIFIER, 0}, "get notification's contents"},
	{ "icon", {B_GET_PROPERTY, 0},
		{B_DIRECT_SPECIFIER, 0}, "get icon as an archived bitmap"},
	{ "progress", {B_GET_PROPERTY, B_SET_PROPERTY, 0},
		{B_DIRECT_SPECIFIER, 0}, "get the progress (between 0.0 and 1.0)"},

	{ 0 }
};


NotificationView::NotificationView(BNotification* notification, bigtime_t timeout,
	bool disableTimeout)
	:
	BView("NotificationView", B_WILL_DRAW),
	fNotification(notification),
	fTimeout(timeout),
	fIconSize(kDefaultIconSize),
	fDisableTimeout(disableTimeout),
	fGroupView(NULL),
	fRunner(NULL),
	fBitmap(NULL),
	fCloseClicked(false),
	fPreviewModeOn(false)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	,
	fProgressBar(NULL),
	fTitleBaseline(0),
	fRowHeight(0),
	fLastWidth(-1),
	fArrived(real_time_clock()),
	fPhase(kPhaseStill),
	fPhaseStart(0),
	fCloseFrom(0),
	fGroupAlpha(1.0f),
	fAnimRunner(NULL)
// SPDX-SnippetEnd
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The icon the program set, else the application's own
	_SetIcon(fNotification->Icon());
// SPDX-SnippetEnd

	BGroupLayout* layout = new BGroupLayout(B_VERTICAL);
	SetLayout(layout);

	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowColor(ui_color(B_PANEL_BACKGROUND_COLOR));

	switch (fNotification->Type()) {
		case B_IMPORTANT_NOTIFICATION:
			fStripeColor = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
			break;
		case B_ERROR_NOTIFICATION:
			fStripeColor = ui_color(B_FAILURE_COLOR);
			break;
		case B_PROGRESS_NOTIFICATION:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Haiku's bar in Classic; the R5 look draws its own
			_SetProgressBar();
// SPDX-SnippetEnd
		// fall through.
		case B_INFORMATION_NOTIFICATION:
			fStripeColor = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
				B_DARKEN_1_TINT);
			break;
	}
}


NotificationView::~NotificationView()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	delete fAnimRunner;
// SPDX-SnippetEnd
	delete fRunner;
	delete fBitmap;
	delete fNotification;

	LineInfoList::iterator lIt;
	for (lIt = fLines.begin(); lIt != fLines.end(); lIt++)
		delete (*lIt);
}


void
NotificationView::AttachedToWindow()
{
	SetText();

	fGroupView = dynamic_cast<AppGroupView*>(Parent());

	if (!fDisableTimeout) {
		BMessage msg(kRemoveView);
		msg.AddPointer("view", this);
		fRunner = new BMessageRunner(BMessenger(Parent()), &msg, fTimeout, 1);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	style_notification_view(this);
// SPDX-SnippetEnd
}


void
NotificationView::MessageReceived(BMessage* msg)
{
	switch (msg->what) {
		case B_GET_PROPERTY:
		{
			BMessage specifier;
			const char* property;
			BMessage reply(B_REPLY);
			bool msgOkay = true;

			if (msg->FindMessage("specifiers", 0, &specifier) != B_OK)
				msgOkay = false;
			if (specifier.FindString("property", &property) != B_OK)
				msgOkay = false;

			if (msgOkay) {
				if (strcmp(property, "type") == 0)
					reply.AddInt32("result", fNotification->Type());

				if (strcmp(property, "group") == 0)
					reply.AddString("result", fNotification->Group());

				if (strcmp(property, "title") == 0)
					reply.AddString("result", fNotification->Title());

				if (strcmp(property, "content") == 0)
					reply.AddString("result", fNotification->Content());

				if (strcmp(property, "progress") == 0)
					reply.AddFloat("result", fNotification->Progress());

				if ((strcmp(property, "icon") == 0) && fBitmap) {
					BMessage archive;
					if (fBitmap->Archive(&archive) == B_OK)
						reply.AddMessage("result", &archive);
				}

				reply.AddInt32("error", B_OK);
			} else {
				reply.what = B_MESSAGE_NOT_UNDERSTOOD;
				reply.AddInt32("error", B_ERROR);
			}

			msg->SendReply(&reply);
			break;
		}
		case B_SET_PROPERTY:
		{
			BMessage specifier;
			const char* property;
			BMessage reply(B_REPLY);
			bool msgOkay = true;

			if (msg->FindMessage("specifiers", 0, &specifier) != B_OK)
				msgOkay = false;
			if (specifier.FindString("property", &property) != B_OK)
				msgOkay = false;

			if (msgOkay) {
				const char* value = NULL;

				if (strcmp(property, "group") == 0)
					if (msg->FindString("data", &value) == B_OK)
						fNotification->SetGroup(value);

				if (strcmp(property, "title") == 0)
					if (msg->FindString("data", &value) == B_OK)
						fNotification->SetTitle(value);

				if (strcmp(property, "content") == 0)
					if (msg->FindString("data", &value) == B_OK)
						fNotification->SetContent(value);

				if (strcmp(property, "icon") == 0) {
					BMessage archive;
					if (msg->FindMessage("data", &archive) == B_OK) {
						delete fBitmap;
						fBitmap = new BBitmap(&archive);
					}
				}

				SetText();
				Invalidate();

				reply.AddInt32("error", B_OK);
			} else {
				reply.what = B_MESSAGE_NOT_UNDERSTOOD;
				reply.AddInt32("error", B_ERROR);
			}

			msg->SendReply(&reply);
			break;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kNotificationAnimate:
			_Animate();
			break;
// SPDX-SnippetEnd
		default:
			BView::MessageReceived(msg);
	}
}


void
NotificationView::Draw(BRect updateRect)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (notification_look().IsR5()) {
		_DrawR5(updateRect);
		return;
	}
// SPDX-SnippetEnd
	BRect progRect;

	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	BRect stripeRect = Bounds();
	stripeRect.right = kIconStripeWidth;
	SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_1_TINT));
	FillRect(stripeRect);

	SetHighColor(fStripeColor);
	stripeRect.right = 2;
	FillRect(stripeRect);

	SetHighColor(ui_color(B_PANEL_TEXT_COLOR));

	// Draw icon
	if (fBitmap != NULL) {
		float ix = 18;
		float iy = (Bounds().Height() - fIconSize) / 4.0;
			// Icon is vertically centered in view

		if (fNotification->Type() == B_PROGRESS_NOTIFICATION) {
			// Move icon up by half progress bar height if it's present
			iy -= (progRect.Height() + fGroupView->CloseButtonSize());
		}

		// stretch icon to composed size
		BRect iconRect = fBitmap->Bounds().OffsetByCopy(BPoint(ix, iy));
		DrawBitmapAsync(fBitmap, fBitmap->Bounds(), iconRect);
	}

	// Draw content
	LineInfoList::iterator lIt;
	for (lIt = fLines.begin(); lIt != fLines.end(); lIt++) {
		LineInfo *l = (*lIt);

		SetFont(&l->font);
		// Truncate the string. We have already line-wrapped the text but if
		// there is a very long 'word' we can only truncate it.
		BString text(l->text);
		TruncateString(&text, B_TRUNCATE_END, Bounds().Width() - l->location.x);
		DrawString(text.String(), text.Length(), l->location);
	}

	if (fGroupView != NULL && fGroupView->ChildrenCount() > 1)
		fGroupView->DrawCloseButton(updateRect);

	SetHighColor(tint_color(ViewColor(), B_DARKEN_1_TINT));
	BPoint left(Bounds().left, Bounds().top);
	BPoint right(Bounds().right, Bounds().top);
	StrokeLine(left, right);

	Sync();
}


void
NotificationView::MouseDown(BPoint point)
{
	// Preview Mode ignores any mouse clicks
	if (fPreviewModeOn)
		return;

	int32 buttons;
	Window()->CurrentMessage()->FindInt32("buttons", &buttons);

	switch (buttons) {
		case B_PRIMARY_MOUSE_BUTTON:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (IsRemoving())
				break;
// SPDX-SnippetEnd
			BRect closeRect = Bounds().InsetByCopy(2, 2);
			float buttonSize = fGroupView->CloseButtonSize();
			closeRect.left = closeRect.right - buttonSize;
			closeRect.bottom = closeRect.top + buttonSize;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (notification_look().IsR5())
				closeRect = _CloseRectR5().InsetByCopy(-4, -4);
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The copy for the Sign in screen runs as uid 0: a click there
			// would start the program a notification names as root (root
			// services audit R14). It only closes the notification.
			if (!closeRect.Contains(point) && geteuid() != 0) {
// SPDX-SnippetEnd
				entry_ref launchRef;
				BString launchString;
				BMessage argMsg(B_ARGV_RECEIVED);
				BMessage refMsg(B_REFS_RECEIVED);
				entry_ref appRef;
				bool useArgv = false;
				BList messages;
				entry_ref ref;

				if (fNotification->OnClickApp() != NULL
					&& be_roster->FindApp(fNotification->OnClickApp(), &appRef)
				   		== B_OK) {
					useArgv = true;
				}

				if (fNotification->OnClickFile() != NULL
					&& be_roster->FindApp(
							(entry_ref*)fNotification->OnClickFile(), &appRef)
				   		== B_OK) {
					useArgv = true;
				}

				for (int32 i = 0; i < fNotification->CountOnClickRefs(); i++)
					refMsg.AddRef("refs", fNotification->OnClickRefAt(i));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// Only when the notification names files: an empty
				// B_REFS_RECEIVED made MediaPlayer say "None of the files you
				// wanted to play appear to be media files" before it played
				// the clicked file (Haiku ticket 18178, R5 #3009).
				if (refMsg.HasRef("refs"))
					messages.AddItem((void*)&refMsg);
// SPDX-SnippetEnd

				if (useArgv) {
					int32 argc = fNotification->CountOnClickArgs() + 1;
					BString arg;

					BPath p(&appRef);
					argMsg.AddString("argv", p.Path());

					argMsg.AddInt32("argc", argc);

					for (int32 i = 0; i < argc - 1; i++) {
						argMsg.AddString("argv",
							fNotification->OnClickArgAt(i));
					}

					messages.AddItem((void*)&argMsg);
				}

				if (fNotification->OnClickApp() != NULL)
					be_roster->Launch(fNotification->OnClickApp(), &messages);
				else
					be_roster->Launch(fNotification->OnClickFile(), &messages);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			} else if (closeRect.Contains(point)) {
// SPDX-SnippetEnd
				fCloseClicked = true;
			}

			// Remove the info view after a click
			BMessage remove_msg(kRemoveView);
			remove_msg.AddPointer("view", this);

			BMessenger msgr(Parent());
			msgr.SendMessage(&remove_msg);
			break;
		}
	}
}


BHandler*
NotificationView::ResolveSpecifier(BMessage* msg, int32 index, BMessage* spec,
	int32 form, const char* prop)
{
	BPropertyInfo prop_info(message_prop_list);
	if (prop_info.FindMatch(msg, index, spec, form, prop) >= 0) {
		msg->PopSpecifier();
		return this;
	}

	return BView::ResolveSpecifier(msg, index, spec, form, prop);
}


status_t
NotificationView::GetSupportedSuites(BMessage* msg)
{
	msg->AddString("suites", "suite/x-vnd.Haiku-notification_server");
	BPropertyInfo prop_info(message_prop_list);
	msg->AddFlat("messages", &prop_info);
	return BView::GetSupportedSuites(msg);
}


void
NotificationView::SetText(float newMaxWidth)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The window's width (the settings), not the group's bounds: a group
	// that was just added to a hidden window has no width yet
	if (newMaxWidth < 0) {
		NotificationWindow* window
			= dynamic_cast<NotificationWindow*>(Window());
		if (window != NULL && window->Width() > 0)
			newMaxWidth = floorf(window->Width());
	}
// SPDX-SnippetEnd
	if (newMaxWidth < 0 && Parent())
		newMaxWidth = Parent()->Bounds().IntegerWidth();
	if (newMaxWidth <= 0)
		newMaxWidth = kDefaultWidth;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fLastWidth = newMaxWidth;
	if (notification_look().IsR5()) {
		_SetTextR5(newMaxWidth);
		return;
	}
	static_cast<BGroupLayout*>(GetLayout())->SetInsets(0, 0, 0, 0);
// SPDX-SnippetEnd

	// Delete old lines
	LineInfoList::iterator lIt;
	for (lIt = fLines.begin(); lIt != fLines.end(); lIt++)
		delete (*lIt);
	fLines.clear();

	float iconRight = kIconStripeWidth + fIconSize;
	float buttonSize = fGroupView->CloseButtonSize();

	font_height fh;
	be_bold_font->GetHeight(&fh);
	float fontHeight = ceilf(fh.leading) + ceilf(fh.descent) + ceilf(fh.ascent);
	float y = fontHeight + buttonSize;

	// Title
	LineInfo* titleLine = new LineInfo;
	titleLine->text = fNotification->Title();
	titleLine->font = *be_bold_font;
	titleLine->location = BPoint(iconRight + buttonSize, y);

	if (titleLine->text.Length() > 0) {
		fLines.push_front(titleLine);
		y += fontHeight;
	}

	// Rest of text is rendered with be_plain_font.
	be_plain_font->GetHeight(&fh);
	fontHeight = ceilf(fh.leading) + ceilf(fh.descent) + ceilf(fh.ascent);

	// Split text into chunks between certain characters and compose the lines.
	const char kSeparatorCharacters[] = " \n-\\";
	BString textBuffer = fNotification->Content();
	textBuffer.ReplaceAll("\t", "    ");
	const char* chunkStart = textBuffer.String();
	float maxWidth = newMaxWidth - buttonSize - iconRight;
	LineInfo* line = NULL;
	ssize_t length = textBuffer.Length();
	while (chunkStart - textBuffer.String() < length) {
		size_t chunkLength = strcspn(chunkStart, kSeparatorCharacters) + 1;

		// Start a new line if we didn't start one before
		BString tempText;
		if (line != NULL)
			tempText.SetTo(line->text);
		tempText.Append(chunkStart, chunkLength);

		if (line == NULL || chunkStart[0] == '\n'
			|| StringWidth(tempText) > maxWidth) {
			line = new LineInfo;
			line->font = *be_plain_font;
			line->location = BPoint(iconRight + buttonSize, y);

			fLines.push_front(line);
			y += fontHeight;

			// Skip the eventual new-line character at the beginning of this chunk
			if (chunkStart[0] == '\n') {
				chunkStart++;
				chunkLength--;
			}

			// Skip more new-line characters and move the line further down
			while (chunkStart[0] == '\n') {
				chunkStart++;
				chunkLength--;
				line->location.y += fontHeight;
				y += fontHeight;
			}

			// Strip space at beginning of a new line
			while (chunkStart[0] == ' ') {
				chunkLength--;
				chunkStart++;
			}
		}

		if (chunkStart[0] == '\0')
			break;

		// Append the chunk to the current line, which was either a new
		// line or the one from the previous iteration
		line->text.Append(chunkStart, chunkLength);

		chunkStart += chunkLength;
	}

	fHeight = y + buttonSize;

	// Make sure icon fits
	if (fBitmap != NULL)
		fHeight = std::max(fHeight, fIconSize + buttonSize);

	// Make sure the progress bar is below the text, and the window is big enough.
	static_cast<BGroupLayout*>(GetLayout())->SetInsets(kIconStripeWidth + 8, fHeight, 8, 8);

	_CalculateSize();
}


void
NotificationView::SetPreviewModeOn(bool enabled)
{
	fPreviewModeOn = enabled;
}


const char*
NotificationView::MessageID() const
{
	return fNotification->MessageID();
}


int
NotificationView::ProgressPercent()
{
	if (fNotification->Type() == B_PROGRESS_NOTIFICATION)
		return (int)(fNotification->Progress() * 100.0);
	return -1;
}


void
NotificationView::_CalculateSize()
{
	float height = fHeight;

	if (fNotification->Type() == B_PROGRESS_NOTIFICATION) {
		font_height fh;
		be_plain_font->GetHeight(&fh);
		float fontHeight = fh.ascent + fh.descent + fh.leading;
		height += fGroupView->CloseButtonSize() + fontHeight * 2;
	}

	SetExplicitMinSize(BSize(0, height));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
const char*
NotificationView::SourceSignature() const
{
	return fNotification != NULL ? fNotification->SourceSignature() : NULL;
}


BNotification*
NotificationView::DetachNotification()
{
	BNotification* notification = fNotification;
	fNotification = NULL;
	return notification;
}


void
NotificationView::Update(BNotification* notification, bigtime_t timeout)
{
	if (notification == NULL)
		return;
	int32 oldType = fNotification != NULL ? fNotification->Type() : -1;
	delete fNotification;
	fNotification = notification;
	fTimeout = timeout;
	_SetIcon(fNotification->Icon());

	if (oldType != fNotification->Type()) {
		switch (fNotification->Type()) {
			case B_IMPORTANT_NOTIFICATION:
				fStripeColor = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
				break;
			case B_ERROR_NOTIFICATION:
				fStripeColor = ui_color(B_FAILURE_COLOR);
				break;
			default:
				fStripeColor = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
					B_DARKEN_1_TINT);
				break;
		}
	}
	_SetProgressBar();

	// an update stops a fade out, and is never animated itself
	if (fPhase != kPhaseStill) {
		fPhase = kPhaseStill;
		delete fAnimRunner;
		fAnimRunner = NULL;
	}
	fArrived = real_time_clock();

	SetText();
	Invalidate();

	if (!fDisableTimeout && Parent() != NULL) {
		delete fRunner;
		BMessage msg(kRemoveView);
		msg.AddPointer("view", this);
		fRunner = new BMessageRunner(BMessenger(Parent()), &msg, fTimeout, 1);
	}
}


void
NotificationView::ApplyStyle()
{
	_SetProgressBar();
	style_notification_view(this);
	SetText();
	Invalidate();
}


void
NotificationView::StartFadeIn()
{
	if (!notification_look().IsR5() || !notification_look().animate)
		return;
	fPhase = kPhaseFadeIn;
	fPhaseStart = system_time();
	_StartRunner();
	Invalidate();
}


bool
NotificationView::StartRemove()
{
	if (!notification_look().IsR5() || !notification_look().animate
		|| Window() == NULL || Window()->IsHidden() || IsHidden(this))
		return false;
	if (IsRemoving())
		return true;
	delete fRunner;
	fRunner = NULL;
	fPhase = kPhaseFadeOut;
	fPhaseStart = system_time();
	_StartRunner();
	Invalidate();
	return true;
}


void
NotificationView::SetGroupAlpha(float alpha)
{
	if (fGroupAlpha == alpha)
		return;
	fGroupAlpha = alpha;
	Invalidate();
}


void
NotificationView::TimeChanged()
{
	if (notification_look().IsR5()
		&& fNotification->Type() != B_PROGRESS_NOTIFICATION) {
		Invalidate();
	}
}


void
NotificationView::_SetIcon(const BBitmap* icon)
{
	delete fBitmap;
	fBitmap = NULL;
	if (icon != NULL)
		fBitmap = new BBitmap(icon);
	else if (fNotification->SourceSignature() != NULL) {
		// no icon in the message: the application's, as BNotification
		// takes it from a running program
		fBitmap = r5_mime_icon_bitmap(fNotification->SourceSignature(),
			kDefaultIconSize);
		if (fBitmap == NULL) {
			entry_ref ref;
			if (be_roster->FindApp(fNotification->SourceSignature(), &ref)
					== B_OK) {
				BPath path(&ref);
				if (path.InitCheck() == B_OK) {
					fBitmap = r5_file_icon_bitmap(path.Path(),
						kDefaultIconSize);
				}
			}
		}
	}
	fIconSize = fBitmap != NULL ? fBitmap->Bounds().IntegerWidth()
		: kDefaultIconSize;
}


void
NotificationView::_SetProgressBar()
{
	bool want = fNotification->Type() == B_PROGRESS_NOTIFICATION
		&& !notification_look().IsR5();
	if (!want) {
		if (fProgressBar != NULL) {
			fProgressBar->RemoveSelf();
			delete fProgressBar;
			fProgressBar = NULL;
		}
		return;
	}
	if (fProgressBar == NULL) {
		// Haiku's bar, as it made it
		fProgressBar = new BStatusBar("progress");
		fProgressBar->SetBarHeight(12.0f);
		fProgressBar->SetMaxValue(1.0f);
		GetLayout()->AddView(fProgressBar);
	}
	fProgressBar->Reset();
	fProgressBar->SetMaxValue(1.0f);
	fProgressBar->Update(fNotification->Progress());
	fProgressBar->SetTrailingText(_PercentText().String());
}


BString
NotificationView::_PercentText() const
{
	BNumberFormat numberFormat;
	BString label;
	double progressPercent = fNotification->Progress();
	if (numberFormat.FormatPercent(label, progressPercent) != B_OK)
		label.SetToFormat("%d%%", (int)(progressPercent * 100));
	return label;
}


BString
NotificationView::_TimeText() const
{
	bigtime_t minutes = (real_time_clock() - fArrived) / 60;
	BString text;
	if (minutes < 1)
		text = B_TRANSLATE("now");
	else if (minutes < 60) {
		text = B_TRANSLATE("%minutes% min");
		BString number;
		number << (int32)minutes;
		text.ReplaceFirst("%minutes%", number.String());
	} else {
		text = B_TRANSLATE("%hours% h");
		BString number;
		number << (int32)(minutes / 60);
		text.ReplaceFirst("%hours%", number.String());
	}
	return text;
}


BRect
NotificationView::_CloseRectR5() const
{
	if (fGroupView == NULL || fGroupView->ChildrenCount() < 2)
		return BRect();
	const NotificationLook& look = notification_look();
	float side = look.Size(9);
	font_height fh;
	look.titleFont.GetHeight(&fh);
	float right = Bounds().right - look.Size(12);
	float middle = fTitleBaseline - ceilf(fh.ascent) / 2.0f;
	return BRect(right - side + 1, floorf(middle - side / 2),
		right, floorf(middle - side / 2) + side - 1);
}


void
NotificationView::_SetTextR5(float width)
{
	const NotificationLook& look = notification_look();
	static_cast<BGroupLayout*>(GetLayout())->SetInsets(0, 0, 0, 0);

	LineInfoList::iterator lIt;
	for (lIt = fLines.begin(); lIt != fLines.end(); lIt++)
		delete (*lIt);
	fLines.clear();

	float padLeft = look.Size(12);
	float padTop = look.Size(8);
	float padRight = look.Size(12);
	float padBottom = look.Size(10);
	float gap = look.Size(11);
	float tile = std::max(look.Size(34),
		fBitmap != NULL ? (float)fIconSize + 3 : 0.0f);
	fTileRect.Set(padLeft, padTop, padLeft + tile - 1, padTop + tile - 1);
	float textLeft = fTileRect.right + 1 + gap;
	float textWidth = std::max(look.Size(40), width - padRight - textLeft);

	font_height title;
	look.titleFont.GetHeight(&title);
	font_height content;
	look.contentFont.GetHeight(&content);
	float titleLine = ceilf(title.ascent) + ceilf(title.descent)
		+ ceilf(title.leading);
	float contentLine = ceilf(content.ascent) + ceilf(content.descent)
		+ ceilf(content.leading);

	// the title line: always, for the time or the percentage
	float y = padTop + ceilf(title.ascent);
	fTitleBaseline = y;
	LineInfo* titleLineInfo = new LineInfo;
	titleLineInfo->text = fNotification->Title();
	titleLineInfo->font = look.titleFont;
	titleLineInfo->location = BPoint(textLeft, y);
	fLines.push_front(titleLineInfo);
	float bottom = padTop + titleLine;
	y += ceilf(title.descent) + ceilf(title.leading) + ceilf(content.ascent);

	// the content, wrapped as Haiku wraps it
	const char kSeparatorCharacters[] = " \n-\\";
	BString textBuffer = fNotification->Content();
	textBuffer.ReplaceAll("\t", "    ");
	const char* chunkStart = textBuffer.String();
	LineInfo* line = NULL;
	ssize_t length = textBuffer.Length();
	while (chunkStart - textBuffer.String() < length) {
		size_t chunkLength = strcspn(chunkStart, kSeparatorCharacters) + 1;
		BString tempText;
		if (line != NULL)
			tempText.SetTo(line->text);
		tempText.Append(chunkStart, chunkLength);

		if (line == NULL || chunkStart[0] == '\n'
			|| look.contentFont.StringWidth(tempText) > textWidth) {
			if (line != NULL)
				y += contentLine;
			line = new LineInfo;
			line->font = look.contentFont;
			line->location = BPoint(textLeft, y);
			fLines.push_back(line);
			bottom = y + ceilf(content.descent);

			if (chunkStart[0] == '\n') {
				chunkStart++;
				chunkLength--;
			}
			while (chunkStart[0] == '\n') {
				chunkStart++;
				chunkLength--;
				line->location.y += contentLine;
				y += contentLine;
				bottom = y + ceilf(content.descent);
			}
			while (chunkStart[0] == ' ') {
				chunkLength--;
				chunkStart++;
			}
		}
		if (chunkStart[0] == '\0')
			break;
		line->text.Append(chunkStart, chunkLength);
		chunkStart += chunkLength;
	}

	fBarRect = BRect();
	if (fNotification->Type() == B_PROGRESS_NOTIFICATION) {
		float top = bottom + look.Size(8);
		fBarRect.Set(textLeft, top, textLeft + textWidth - 1,
			top + look.Size(4) - 1);
		bottom = fBarRect.bottom + 1;
	}

	fRowHeight = ceilf(std::max(fTileRect.bottom + 1, bottom) + padBottom);
	float height = fRowHeight;
	if (fPhase == kPhaseClose) {
		float t = (float)(system_time() - fPhaseStart) / kCloseUp;
		height = floorf(fCloseFrom * (1.0f - ease_out(t)));
	}
	SetExplicitMinSize(BSize(0, height));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
}


float
NotificationView::_Alpha() const
{
	float alpha = 1.0f;
	float t = (float)(system_time() - fPhaseStart);
	switch (fPhase) {
		case kPhaseFadeIn:
			alpha = ease_out(t / kFadeIn);
			break;
		case kPhaseFadeOut:
			alpha = 1.0f - std::min(1.0f, t / kFadeOut);
			break;
		case kPhaseClose:
			alpha = 0.0f;
			break;
		default:
			break;
	}
	return alpha * fGroupAlpha;
}


void
NotificationView::_DrawR5(BRect updateRect)
{
	const NotificationLook& look = notification_look();
	float alpha = _Alpha();
	if (alpha <= 0.0f)
		return;
	PushState();
	begin_r5_drawing(this);
	BRect bounds = Bounds();

	// the separator to the row above, inset 12
	if (Parent() != NULL && Parent()->ChildAt(0) != this) {
		SetHighColor(faded(look.separator, alpha));
		StrokeLine(BPoint(look.Size(12), 0),
			BPoint(bounds.right - look.Size(12), 0));
	}

	// the type line: 3 wide at the left, 10 from the top, 12 from the
	// bottom
	int32 type = fNotification->Type();
	if (type == B_IMPORTANT_NOTIFICATION || type == B_ERROR_NOTIFICATION) {
		SetHighColor(faded(type == B_ERROR_NOTIFICATION ? look.error
			: look.important, alpha));
		FillRect(BRect(0, look.Size(10), look.Size(3) - 1,
			std::max((float)look.Size(10), fRowHeight - 1 - look.Size(12))));
	}

	// the real icon, unchanged, straight on the card: no tile behind it
	// (the owner, 29 Nov 2026: a tile of its own did not look finished,
	// also as a see-through layer; the type line marks an error)
	if (fBitmap != NULL) {
		BRect icon = fBitmap->Bounds();
		icon.OffsetTo(
			floorf(fTileRect.left + (fTileRect.Width() - icon.Width()) / 2),
			floorf(fTileRect.top + (fTileRect.Height() - icon.Height()) / 2));
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		if (alpha < 1.0f) {
			BBitmap* faint = faded_bitmap(fBitmap, alpha);
			if (faint != NULL)
				DrawBitmap(faint, faint->Bounds(), icon);
			delete faint;
		} else
			DrawBitmap(fBitmap, fBitmap->Bounds(), icon);
	}

	// the right end of the title line: the close button (more than one
	// notification in the group), the time or the percentage
	float right = bounds.right - look.Size(12);
	BRect close = _CloseRectR5();
	if (close.IsValid()) {
		draw_close_cross(this, close, look.header, alpha);
		right = close.left - look.Size(8);
	}
	BString side = type == B_PROGRESS_NOTIFICATION ? _PercentText()
		: _TimeText();
	BFont font = type == B_PROGRESS_NOTIFICATION ? look.titleFont
		: look.contentFont;
	SetFont(&font);
	float sideWidth = ceilf(StringWidth(side.String()));
	SetHighColor(faded(type == B_PROGRESS_NOTIFICATION ? look.title
		: look.content, alpha));
	DrawString(side.String(), BPoint(right - sideWidth, fTitleBaseline));
	right -= sideWidth + look.Size(8);

	// the title and the content
	LineInfoList::iterator lIt;
	for (lIt = fLines.begin(); lIt != fLines.end(); lIt++) {
		LineInfo* l = (*lIt);
		SetFont(&l->font);
		bool isTitle = lIt == fLines.begin();
		SetHighColor(faded(isTitle ? look.title : look.content, alpha));
		BString text(l->text);
		float limit = isTitle ? right - l->location.x
			: bounds.right - look.Size(12) - l->location.x;
		TruncateString(&text, B_TRUNCATE_END, limit);
		DrawString(text.String(), text.Length(), l->location);
	}

	// the progress bar: track and fill, the theme's corners
	if (fBarRect.IsValid()) {
		float radius = std::min(look.tileRadius,
			floorf((fBarRect.Height() + 1) / 2));
		SetHighColor(faded(look.track, alpha));
		if (radius > 0)
			FillRoundRect(fBarRect, radius, radius);
		else
			FillRect(fBarRect);
		float progress = std::max(0.0f, std::min(1.0f,
			fNotification->Progress()));
		if (progress > 0) {
			BRect fill = fBarRect;
			fill.right = fill.left + std::max(radius * 2,
				floorf((fBarRect.Width() + 1) * progress)) - 1;
			fill.right = std::min(fill.right, fBarRect.right);
			SetHighColor(faded(look.fill, alpha));
			if (radius > 0)
				FillRoundRect(fill, radius, radius);
			else
				FillRect(fill);
		}
	}
	PopState();
}


void
NotificationView::_StartRunner()
{
	if (fAnimRunner != NULL)
		return;
	BMessage step(kNotificationAnimate);
	fAnimRunner = new BMessageRunner(BMessenger(this), &step, kAnimationStep);
}


void
NotificationView::_Animate()
{
	bigtime_t now = system_time();
	bigtime_t took = now - fPhaseStart;
	switch (fPhase) {
		case kPhaseFadeIn:
			if (took >= kFadeIn)
				fPhase = kPhaseStill;
			Invalidate();
			break;
		case kPhaseFadeOut:
			Invalidate();
			if (took >= kFadeOut) {
				fPhase = kPhaseClose;
				fPhaseStart = now;
				fCloseFrom = Bounds().Height() + 1;
			}
			break;
		case kPhaseClose:
		{
			if (took >= kCloseUp) {
				delete fAnimRunner;
				fAnimRunner = NULL;
				// the group removes it now
				BMessage remove(kRemoveView);
				remove.AddPointer("view", this);
				remove.AddBool("r5:done", true);
				BMessenger(Parent()).SendMessage(&remove);
				return;
			}
			float height = floorf(fCloseFrom
				* (1.0f - ease_out((float)took / kCloseUp)));
			SetExplicitMinSize(BSize(0, height));
			SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
			InvalidateLayout();
			if (Parent() != NULL)
				Parent()->InvalidateLayout();
			NotificationWindow* window
				= dynamic_cast<NotificationWindow*>(Window());
			if (window != NULL)
				window->Relayout();
			break;
		}
		default:
			break;
	}
	if (fPhase == kPhaseStill) {
		delete fAnimRunner;
		fAnimRunner = NULL;
	}
}
// SPDX-SnippetEnd
