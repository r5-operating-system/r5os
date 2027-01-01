/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CheckView.h"

#include <algorithm>
#include <math.h>

#include <Catalog.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <Locale.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <NumberFormat.h>
#include <SeparatorView.h>
#include <String.h>
#include <StringView.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Icon-O-Matic-Check"


static const uint32 kMsgCheck = 'chck';
static const bigtime_t kCheckDelay = 100000;
	// changes this close together are measured once

static const char* const kNoValue = "\xE2\x80\x93";
	// an en dash

static const rgb_color kGoodColor = { 31, 140, 80, 255 };
static const rgb_color kWarningColor = { 200, 110, 0, 255 };


// A check mark, a warning triangle, or nothing.
class CheckMarkView : public BView {
public:
	CheckMarkView()
		:
		BView("mark", B_WILL_DRAW | B_SUPPORTS_LAYOUT),
		fMark(ICON_CHECK_NONE)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		font_height height;
		be_plain_font->GetHeight(&height);
		float side = ceilf(height.ascent + height.descent) - 1;
		SetExplicitSize(BSize(side, side));
	}

	icon_check_mark Mark() const
	{
		return fMark;
	}

	void SetMark(icon_check_mark mark)
	{
		fMark = mark;
		Invalidate();
	}

	virtual void Draw(BRect updateRect)
	{
		if (fMark == ICON_CHECK_NONE)
			return;

		// drawn on a field of 12 by 12
		float unit = (Bounds().Width() + 1) / 12;
		if (fMark == ICON_CHECK_GOOD) {
			SetHighColor(kGoodColor);
			SetPenSize(std::max(1.5f, unit * 1.5f));
			SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
			BPoint low(4.5 * unit, 9 * unit);
			StrokeLine(BPoint(1.5 * unit, 6 * unit), low);
			StrokeLine(low, BPoint(10 * unit, 2.5 * unit));
			return;
		}

		SetHighColor(kWarningColor);
		FillTriangle(BPoint(5.5 * unit, 0.5 * unit),
			BPoint(11 * unit, 10.5 * unit), BPoint(0, 10.5 * unit));
		SetHighColor(255, 255, 255);
		SetPenSize(std::max(1.0f, unit * 1.2f));
		StrokeLine(BPoint(5.5 * unit, 4 * unit),
			BPoint(5.5 * unit, 6.5 * unit));
		StrokeLine(BPoint(5.5 * unit, 8.75 * unit),
			BPoint(5.5 * unit, 8.75 * unit));
	}

private:
	icon_check_mark	fMark;
};


// #pragma mark -


CheckView::CheckView(const char* name)
	:
	BView(name, B_SUPPORTS_LAYOUT),
	fIcon(NULL),
	fCheckPending(false)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	const char* labels[ROW_COUNT] = {
		B_TRANSLATE("Outline"),
		B_TRANSLATE("Shadow direction"),
		B_TRANSLATE("Shadow strength"),
		B_TRANSLATE("Pure colors"),
		B_TRANSLATE("Floor axes"),
		B_TRANSLATE("Size")
	};

	// Wide enough for every value, so the panel keeps its width.
	BString percent;
	BNumberFormat().FormatPercent(percent, 1.0);
	BString size(B_TRANSLATE("%size% of 64"));
	size.ReplaceFirst("%size%", "64");
	const char* widest[] = { percent.String(), size.String(),
		B_TRANSLATE_COMMENT("right", "The shadow falls to the right"),
		B_TRANSLATE_COMMENT("left", "The shadow falls to the left"),
		B_TRANSLATE_COMMENT("under", "The shadow stays under the object"),
		B_TRANSLATE("none") };
	float valueWidth = 0;
	for (size_t i = 0; i < B_COUNT_OF(widest); i++) {
		valueWidth = std::max(valueWidth,
			ceilf(be_bold_font->StringWidth(widest[i])));
	}

	BStringView* title = new BStringView("title", B_TRANSLATE("Check"));
	title->SetFont(be_bold_font);

	BGridView* rows = new BGridView(B_USE_HALF_ITEM_SPACING,
		B_USE_HALF_ITEM_SPACING);
	for (int32 i = 0; i < ROW_COUNT; i++) {
		fMarks[i] = new CheckMarkView();
		fValues[i] = new BStringView("value", kNoValue);
		fValues[i]->SetHighUIColor(B_PANEL_TEXT_COLOR, B_LIGHTEN_1_TINT);
		fValues[i]->SetAlignment(B_ALIGN_RIGHT);
		fValues[i]->SetExplicitMinSize(BSize(valueWidth, B_SIZE_UNSET));
		fValues[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		rows->GridLayout()->AddView(fMarks[i], 0, i);
		rows->GridLayout()->AddView(new BStringView("label", labels[i]), 1,
			i);
		rows->GridLayout()->AddView(fValues[i], 2, i);
	}

	BLayoutBuilder::Group<>(this, B_HORIZONTAL, 0)
		.Add(new BSeparatorView(B_VERTICAL))
		.AddGroup(B_VERTICAL, 0)
			.AddGroup(B_HORIZONTAL)
				.SetInsets(B_USE_SMALL_INSETS, B_USE_HALF_ITEM_INSETS)
				.Add(title)
				.AddGlue()
			.End()
			.Add(new BSeparatorView(B_HORIZONTAL))
			.AddGroup(B_VERTICAL)
				.SetInsets(B_USE_SMALL_INSETS)
				.Add(rows)
			.End()
			.AddGlue()
		.End();

	SetExplicitMaxSize(BSize(MinSize().width, B_SIZE_UNLIMITED));
}


CheckView::~CheckView()
{
	SetIcon(NULL);
}


void
CheckView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_CheckSoon();
}


void
CheckView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgCheck:
			fCheckPending = false;
			_Check();
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
CheckView::Show()
{
	BView::Show();
	_CheckSoon();
}


// #pragma mark -


void
CheckView::AreaInvalidated(const BRect& area)
{
	_CheckSoon();
}


// #pragma mark -


void
CheckView::SetIcon(Icon* icon)
{
	if (fIcon == icon)
		return;

	if (fIcon != NULL)
		fIcon->RemoveListener(this);

	fIcon = icon;

	if (fIcon != NULL)
		fIcon->AddListener(this);
}


// #pragma mark -


void
CheckView::_CheckSoon()
{
	// Show() measures again, so a hidden panel costs nothing.
	if (fCheckPending || Window() == NULL || IsHidden(this))
		return;

	BMessage message(kMsgCheck);
	fCheckPending = BMessageRunner::StartSending(BMessenger(this), &message,
		kCheckDelay, 1) == B_OK;
}


void
CheckView::_Check()
{
	if (fIcon == NULL || IsHidden(this))
		return;

	icon_check_info info;
	if (icon_check(fIcon, &info) != B_OK)
		return;

	_SetPercent(ROW_OUTLINE, info.outline_mark, info.outline);

	const char* shadow = B_TRANSLATE("none");
	if (info.shadow == ICON_SHADOW_RIGHT) {
		shadow = B_TRANSLATE_COMMENT("right",
			"The shadow falls to the right");
	} else if (info.shadow == ICON_SHADOW_LEFT)
		shadow = B_TRANSLATE_COMMENT("left", "The shadow falls to the left");
	else if (info.shadow == ICON_SHADOW_UNDER) {
		shadow = B_TRANSLATE_COMMENT("under",
			"The shadow stays under the object");
	}
	_SetRow(ROW_SHADOW, info.shadow_mark, shadow);
	_SetPercent(ROW_STRENGTH, info.strength_mark, info.strength);

	if (info.pure_mark == ICON_CHECK_GOOD && info.pure == 0)
		_SetRow(ROW_PURE, info.pure_mark, B_TRANSLATE("none"));
	else
		_SetPercent(ROW_PURE, info.pure_mark, info.pure);

	_SetPercent(ROW_AXES, info.axes_mark, info.axes);

	BString size;
	size << info.size;
	BString text(B_TRANSLATE("%size% of 64"));
	text.ReplaceFirst("%size%", size);
	_SetRow(ROW_SIZE, info.size_mark, text);
}


void
CheckView::_SetRow(int32 row, icon_check_mark mark, const char* value)
{
	BStringView* view = fValues[row];
	if (fMarks[row]->Mark() != mark) {
		fMarks[row]->SetMark(mark);
		if (mark == ICON_CHECK_WARNING) {
			view->SetFont(be_bold_font);
			view->SetHighColor(kWarningColor);
		} else {
			view->SetFont(be_plain_font);
			view->SetHighUIColor(B_PANEL_TEXT_COLOR, B_LIGHTEN_1_TINT);
		}
	}
	view->SetText(mark == ICON_CHECK_NONE ? kNoValue : value);
}


void
CheckView::_SetPercent(int32 row, icon_check_mark mark, float share)
{
	// The outline is rounded down and the pure colors up, so 89.6 % does not
	// read as the 90 % it missed, nor a few pixels as 0 %.
	float percent = share * 100;
	if (row == ROW_OUTLINE)
		percent = floorf(percent + 0.01);
	else if (row == ROW_PURE)
		percent = ceilf(percent - 0.01);
	else
		percent = roundf(percent);
	BString text;
	BNumberFormat().FormatPercent(text, percent / 100);
	_SetRow(row, mark, text);
}
