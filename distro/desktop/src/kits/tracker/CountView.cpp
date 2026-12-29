/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered trademarks
of Be Incorporated in the United States and other countries. Other brand product
names are registered trademarks or trademarks of their respective holders.
All rights reserved.
*/

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


// defines the status line at the bottom of a Tracker window


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Icons.h>
// SPDX-SnippetEnd

#include "CountView.h"

#include <Application.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Locale.h>
#include <StringFormat.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Autolock.h>
#include <Locker.h>

// The count line's formats are shared by every window, and each window
// draws on its own thread. BStringFormat has no lock of its own.
static BLocker sCountFormatLock("count view formats");
// SPDX-SnippetEnd

#include "AutoLock.h"
#include "Bitmaps.h"
#include "ContainerWindow.h"
#include "DirMenu.h"
#include "PoseView.h"
#include "Utilities.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Bitmap.h>

#include "ArchiveFolders.h"
#include "FolderSizes.h"
#include "Model.h"
#include "Pose.h"
#include "StringForSize.h"
#include "TrackerLook.h"
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CountView"


const bigtime_t kBarberPoleDelay = 500000;
static const float kMinFontSize = 8.0f;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const float kStatusRight = 16.0f;
	// the end of the line, clear of a round corner and of the resize knob
	// of Haiku's decorator
// SPDX-SnippetEnd


//	#pragma mark - BCountView


BCountView::BCountView(BPoseView* view)
	:
	BView("CountVw", B_PULSE_NEEDED | B_WILL_DRAW),
	fLastCount(-1),
	fLastCountSelected(-1),
	fPoseView(view),
	fShowingBarberPole(false),
	fBarberPoleMap(NULL),
	fLastBarberPoleOffset(5),
	fStartSpinningAfter(0),
	fTypeAheadString(""),
	fFilterString("")
{
	GetTrackerResources()->GetBitmapResource(B_MESSAGE_TYPE, R_BarberPoleBitmap, &fBarberPoleMap);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fGlass = false;
	_FollowPlainFont();
// SPDX-SnippetEnd

	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(ViewUIColor());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fArchiveMark = NULL;
	fArchiveMarkDevice = -1;
	fArchiveMarkSide = 0;
	fArchiveMarkScale = 1;
// SPDX-SnippetEnd
}


BCountView::~BCountView()
{
	delete fBarberPoleMap;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete fArchiveMark;
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	A line of small text over the whole width, as high as the headings.
void
BCountView::_FollowPlainFont()
{
	SetFont(be_plain_font);
	SetFontSize(std::max(kMinFontSize, tracker_px(kTrackerSmallText)));

	font_height height;
	GetFontHeight(&height);
	const float rowHeight = std::max(tracker_px(kTrackerStatusHeight) - 1,
		ceilf(height.ascent + height.descent) + 2);
	// The window may be narrower than the text (Haiku #16726).
	SetExplicitMinSize(BSize(32, rowHeight));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, rowHeight));
}


void
BCountView::SetGlass(bool glass)
{
	if (fGlass == glass)
		return;
	fGlass = glass;
	Invalidate();
}


void
BCountView::MessageReceived(BMessage* message)
{
	if (message->what == B_FONTS_UPDATED) {
		_FollowPlainFont();
		Invalidate();
	}
	BView::MessageReceived(message);
}
// SPDX-SnippetEnd


void
BCountView::TrySpinningBarberPole()
{
	if (!fShowingBarberPole)
		return;

	if (fStartSpinningAfter && system_time() < fStartSpinningAfter)
		return;

	// When the barber pole just starts spinning we need to invalidate
	// the whole rectangle of text and barber pole.
	// After this the text needs no updating since only the pole changes.
	if (fStartSpinningAfter) {
		fStartSpinningAfter = 0;
		Invalidate();
	} else
		Invalidate(BarberPoleInnerRect());
}


void
BCountView::Pulse()
{
	TrySpinningBarberPole();
}


void
BCountView::EndBarberPole()
{
	if (!fShowingBarberPole)
		return;

	fShowingBarberPole = false;
	Invalidate();
}


void
BCountView::StartBarberPole()
{
	AutoLock<BWindow> lock(Window());
	if (fShowingBarberPole)
		return;

	fShowingBarberPole = true;
	fStartSpinningAfter = system_time() + kBarberPoleDelay;
		// wait a bit before showing the barber pole
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BRect
BCountView::BarberPoleInnerRect() const
{
	BRect result = Bounds();
	result.right -= tracker_px(kStatusRight) + 1;
	result.left = result.right - 7;
	result.top = floorf((result.top + 1 + result.bottom - 7) / 2);
	result.bottom = result.top + 7;
	return result;
}
// SPDX-SnippetEnd


BRect
BCountView::BarberPoleOuterRect() const
{
	BRect result(BarberPoleInnerRect());
	result.InsetBy(-1, -1);
	return result;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The room for text, on the left line of the window's headings and icons.
BRect
BCountView::TextRect() const
{
	BRect result = Bounds();
	result.top++;
		// the line above it
	result.left += tracker_left_line();
	result.right -= tracker_px(kStatusRight);
	if (fShowingBarberPole)
		result.right = BarberPoleOuterRect().left - tracker_px(8);
	return result;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The size of the selection, folders included (TRACKER-2027.md, 2): "…"
// while a folder in it is still counted.
static BString
selection_size(BPoseView* poseView)
{
	PoseList* selection = poseView->SelectionList();
	if (selection == NULL)
		return BString();

	off_t total = 0;
	bool counting = false;
	int32 count = selection->CountItems();
	for (int32 i = 0; i < count; i++) {
		Model* model = selection->ItemAt(i)->TargetModel();
		if (model == NULL || model->IsVolume())
			continue;
		if (model->IsDirectory()) {
			off_t size = 0;
			folder_size_state state = FolderSizes::Get(model, &size);
			if (state == kFolderSizeKnown)
				total += size;
			else if (state == kFolderSizeCounting)
				counting = true;
		} else if (model->IsFile())
			total += model->StatBuf()->st_size;
	}

	if (counting)
		return BString(B_UTF8_ELLIPSIS);
	char buffer[128];
	return BString(string_for_size((double)total, buffer, sizeof(buffer)));
}


// The mark of a window that shows an archive as a folder (TRACKER-2027.md,
// 3a): the mini icon of the archive's type (zip, tar.gz, 7z, ...), kept by
// the view for the archive and the size it was made for. Not shared between
// windows: each draws on its own thread, and the archives differ.
static BBitmap*
archive_mark(BBitmap*& mark, dev_t& markDevice, float& markSide,
	float& markScale, dev_t device, float side)
{
	float scale = r5_sharp_scale();
	if (mark == NULL || markSide != side || markScale != scale
		|| markDevice != device) {
		delete mark;
		mark = ArchiveMark(device, side);
		markSide = side;
		markScale = scale;
		markDevice = device;
	}
	return mark;
}


// SPDX-SnippetEnd


void
BCountView::CheckCount()
{
	bool invalidate = false;

	if (fLastCount != fPoseView->CountItems()) {
		fLastCount = fPoseView->CountItems();
		invalidate = true;
	}

	if (fLastCountSelected != fPoseView->CountSelected()) {
		fLastCountSelected = fPoseView->CountSelected();
		invalidate = true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Another selection of the same count, or a folder size that is
	// counted, changes the size alone.
	BString size;
	if (fLastCountSelected > 0)
		size = selection_size(fPoseView);
	if (size != fLastSelectionSize) {
		fLastSelectionSize = size;
		invalidate = true;
	}
// SPDX-SnippetEnd

	if (invalidate)
		Invalidate();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The number of items here, for the start of the line.
BString
BCountView::_CountText()
{
	BString text;
	if (IsFiltering()) {
		fNumberFormat.Format(text, fLastCount);
		text << " " << Filter();
	} else if (fLastCount == 0)
		text = B_TRANSLATE("no items");
	else {
		static BStringFormat itemFormat(B_TRANSLATE_COMMENT(
			"{0, plural, one{# item} other{# items}}",
			"Number of selected items: \"1 item\" or \"2 items\""));
		BAutolock formatLock(sCountFormatLock);
		itemFormat.Format(text, fLastCount);
	}
	return text;
}


//!	The selection and its size, for the end of the line.
BString
BCountView::_SelectionText()
{
	BString text;
	if (fLastCountSelected <= 0)
		return text;

	static BStringFormat selectedFormat(B_TRANSLATE_COMMENT(
		"{0, plural, one{# selected} other{# selected}}",
		"Number of selected items in the status line: \"3 selected\""));
	{
		BAutolock formatLock(sCountFormatLock);
		selectedFormat.Format(text, fLastCountSelected);
	}
	const BString size = selection_size(fPoseView);
	if (!size.IsEmpty())
		text << " · " << size;
	return text;
}


void
BCountView::Draw(BRect updateRect)
{
	const BRect bounds(Bounds());
	const bool typing = IsTypingAhead();

	// app_server has filled the view with the panel color, on glass at
	// alpha 0; only what is composited keeps the glass.
	if (typing) {
		SetHighColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
		FillRect(bounds);
	}

	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	SetHighColor(tracker_line_color());
	StrokeLine(bounds.LeftTop(), bounds.RightTop());

	BRect textRect(TextRect());
	font_height height;
	GetFontHeight(&height);
	const float baseline = floorf((textRect.top + textRect.bottom + 1
		+ height.ascent - height.descent) / 2);
	const rgb_color textColor = typing
		? ui_color(B_DOCUMENT_TEXT_COLOR) : tracker_panel_text_color(fGlass);

	BString left(typing ? BString(TypeAhead()) : _CountText());

	// An archive shown as a folder: its mark, then "read-only" before the
	// count.
	Model* target = fPoseView->TargetModel();
	if (!typing && !IsFiltering() && target != NULL
		&& IsArchiveVolume(target->NodeRef()->device)) {
		const float side
			= be_control_look->ComposeIconSize(B_MINI_ICON).Height() + 1;
		BBitmap* mark = archive_mark(fArchiveMark, fArchiveMarkDevice,
			fArchiveMarkSide, fArchiveMarkScale, target->NodeRef()->device,
			side);
		if (mark != NULL) {
			BRect markRect(0, 0, side - 1, side - 1);
			markRect.OffsetTo(textRect.left,
				floorf((textRect.top + textRect.bottom + 1 - side) / 2));
			DrawBitmap(mark, mark->Bounds(), markRect);
			textRect.left += side + be_control_look->DefaultLabelSpacing();
		}
		BString readOnly(B_TRANSLATE_COMMENT("read-only",
			"Count line of a zip shown as a folder: \"read-only · 4 items\""));
		readOnly << " · " << left;
		left = readOnly;
	}

	// The count comes first when there is little room, a long filter does
	// not push the selection away.
	const bool popsUp = !typing && ShouldHaveDirectoryPopUpMenu();
	const float arrowWidth
		= popsUp ? be_control_look->DefaultItemSpacing() + tracker_px(4) : 0;
	const float room = std::max(0.0f, textRect.Width() - arrowWidth);
	const float gap = tracker_px(16);
	BString right(typing ? BString() : _SelectionText());
	const float rightWidth
		= right.IsEmpty() ? 0 : ceilf(StringWidth(right.String())) + gap;
	float leftRoom = room;
	if (IsFiltering())
		leftRoom = std::max(room - rightWidth, floorf(room / 2));

	uint32 truncate = B_TRUNCATE_END;
	if (typing)
		truncate = B_TRUNCATE_BEGINNING;
	else if (IsFiltering())
		truncate = B_TRUNCATE_MIDDLE;
	TruncateString(&left, truncate, leftRoom);
	const float leftWidth = ceilf(StringWidth(left.String()));

	SetHighColor(textColor);
	DrawString(left.String(), BPoint(textRect.left, baseline));

	// draw pop up indicator
	if (popsUp) {
		BRect arrowRect(bounds);
		arrowRect.top++;
		arrowRect.left = textRect.left + leftWidth + tracker_px(4);
		arrowRect.right
			= arrowRect.left + be_control_look->DefaultItemSpacing();
		const rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
		const float tint
			= base.IsLight() ? B_DARKEN_4_TINT : 2.f - B_DARKEN_4_TINT;
		be_control_look->DrawArrowShape(this, arrowRect, updateRect, base,
			BControlLook::B_DOWN_ARROW, 0, tint);
	}

	if (!right.IsEmpty()) {
		const float rightRoom = room - leftWidth - gap;
		if (rightRoom >= tracker_px(32)) {
			TruncateString(&right, B_TRUNCATE_END, rightRoom);
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
			SetHighColor(textColor);
			DrawString(right.String(), BPoint(textRect.right
				- ceilf(StringWidth(right.String())), baseline));
		}
	}
	SetDrawingMode(B_OP_COPY);

	if (fShowingBarberPole && !fStartSpinningAfter)
		_DrawBarberPole();
}


void
BCountView::_DrawBarberPole()
{
	BRect barberPoleRect(BarberPoleOuterRect());
	const rgb_color light = tint_color(ViewColor(), B_LIGHTEN_MAX_TINT);
	const rgb_color shadow = tint_color(ViewColor(), B_DARKEN_2_TINT);

	BeginLineArray(4);
	AddLine(barberPoleRect.LeftTop(), barberPoleRect.RightTop(), shadow);
	AddLine(barberPoleRect.LeftTop(), barberPoleRect.LeftBottom(), shadow);
	AddLine(barberPoleRect.LeftBottom(), barberPoleRect.RightBottom(), light);
	AddLine(barberPoleRect.RightBottom(), barberPoleRect.RightTop(), light);
	EndLineArray();

	barberPoleRect.InsetBy(1, 1);

	BRect destRect(fBarberPoleMap
		? fBarberPoleMap->Bounds() : BRect(0, 0, 0, 0));
	destRect.OffsetTo(barberPoleRect.LeftTop()
		- BPoint(0, fLastBarberPoleOffset));
	fLastBarberPoleOffset -= 1;
	if (fLastBarberPoleOffset < 0)
		fLastBarberPoleOffset = 5;

	BRegion region;
	region.Set(BarberPoleInnerRect());
	ConstrainClippingRegion(&region);

	if (fBarberPoleMap)
		DrawBitmap(fBarberPoleMap, destRect);
}
// SPDX-SnippetEnd


void
BCountView::MouseDown(BPoint)
{
	BContainerWindow* window = dynamic_cast<BContainerWindow*>(Window());
	ThrowOnAssert(window != NULL);

	window->Activate();
	window->UpdateIfNeeded();

	if (fPoseView->TargetModel() == NULL || !ShouldHaveDirectoryPopUpMenu())
		return;

	BDirMenu menu(NULL, be_app, B_REFS_RECEIVED);
	BEntry entry;
	if (entry.SetTo(window->TargetModel()->EntryRef()) == B_OK)
		menu.Populate(&entry, Window(), false, false, true, false, true);
	else
		menu.Populate(NULL, Window(), false, false, true, false, true);

	BPoint point = Bounds().LeftBottom();
	point.y += 3;
	ConvertToScreen(&point);
	BRect clickToOpenRect(Bounds());
	ConvertToScreen(&clickToOpenRect);
	menu.Go(point, true, true, clickToOpenRect);
}


void
BCountView::AttachedToWindow()
{
	CheckCount();
}


bool
BCountView::ShouldHaveDirectoryPopUpMenu()
{
	return !(fPoseView->TargetModel()->IsRoot() || fPoseView->IsFilePanel()
		|| fPoseView->IsOpenWithView());
}


void
BCountView::SetTypeAhead(const char* string)
{
	fTypeAheadString = string;
	Invalidate();
}


const char*
BCountView::TypeAhead() const
{
	return fTypeAheadString.String();
}


bool
BCountView::IsTypingAhead() const
{
	return fTypeAheadString.Length() != 0;
}


void
BCountView::AddFilterCharacter(const char* character)
{
	fFilterString.AppendChars(character, 1);
	Invalidate();
}


void
BCountView::RemoveFilterCharacter()
{
	fFilterString.TruncateChars(fFilterString.CountChars() - 1);
	Invalidate();
}


void
BCountView::CancelFilter()
{
	fFilterString.Truncate(0);
	Invalidate();
}


const char*
BCountView::Filter() const
{
	return fFilterString.String();
}


bool
BCountView::IsFiltering() const
{
	return fFilterString.Length() > 0;
}
