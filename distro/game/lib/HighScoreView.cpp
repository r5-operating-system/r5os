/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BHighScoreView (docs/LIBR5.md, "Game Kit"). The layout and the
 * colours are those of docs/design/doubles-mockup/highscores.html and
 * demo.html (owner, 15 Dec 2026).
 */


#include "HighScoreView.h"

#include <Catalog.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <MessageRunner.h>
#include <String.h>
#include <UnicodeChar.h>
#include <Window.h>

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

#include "GameTime.h"
#include "HighScoreList.h"
#include "PixelFont.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5game: BHighScoreView"


namespace BGameKit {


static const uint32 kMsgBlink = 'hsbl';
static const bigtime_t kBlinkInterval = 400000;


struct BHighScoreView::Data {
	BHighScoreList*		list;
	BString				title;
	BString				detailLabel;
	high_score_detail	detail;
	high_score_detail	scoreFormat;
	BString				scoreLabel;
	BMessenger			target;

	int32				entryIndex;
	BString				entryName;
	BString				entryDefault;
	bool				cursorOn;
	BMessageRunner*		blinkRunner;
};


static BString
upper_ascii(const char* text)
{
	BString result(text != NULL ? text : "");
	char* bytes = result.LockBuffer(0);
	for (int32 i = 0; bytes != NULL && bytes[i] != '\0'; i++) {
		if ((uint8)bytes[i] < 0x80)
			bytes[i] = (char)toupper((uint8)bytes[i]);
	}
	result.UnlockBuffer();
	return result;
}


static BString
format_detail(high_score_detail detail, int64 value)
{
	BString text;
	if (detail == B_HIGH_SCORE_DETAIL_NUMBER)
		text << value;
	else if (detail == B_HIGH_SCORE_DETAIL_TIME) {
		// The same text as the game's clock (<GameTime.h>).
		char time[32];
		format_game_time(value, time, sizeof(time));
		text = time;
	}
	return text;
}


BHighScoreView::BHighScoreView(const char* name)
	:
	BView(name, B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fData(new(std::nothrow) Data)
{
	memset(_reserved, 0, sizeof(_reserved));
	if (fData != NULL) {
		fData->list = NULL;
		fData->detail = B_HIGH_SCORE_DETAIL_NUMBER;
		fData->detailLabel = "";
		fData->scoreFormat = B_HIGH_SCORE_DETAIL_NUMBER;
		fData->entryIndex = -1;
		fData->cursorOn = true;
		fData->blinkRunner = NULL;
	}
	// The panel colour, so app_server erases the view before each draw:
	// at alpha 0 once the program makes it glass (set_view_glass()), so
	// the glass shows through. B_TRANSPARENT_COLOR would mean "do not
	// erase", and a blinking row or a new list would draw over the old one.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


BHighScoreView::~BHighScoreView()
{
	if (fData != NULL)
		delete fData->blinkRunner;
	delete fData;
}


void
BHighScoreView::SetList(BHighScoreList* list)
{
	if (fData == NULL)
		return;
	fData->list = list;
	fData->entryIndex = -1;
	_UpdateBlink();
	Invalidate();
}


BHighScoreList*
BHighScoreView::List() const
{
	return fData != NULL ? fData->list : NULL;
}


void
BHighScoreView::SetTitle(const char* title)
{
	if (fData == NULL)
		return;
	fData->title = title;
	Invalidate();
}


void
BHighScoreView::SetDetail(high_score_detail detail, const char* label)
{
	if (fData == NULL)
		return;
	fData->detail = detail;
	fData->detailLabel = label;
	Invalidate();
}


void
BHighScoreView::SetTarget(BMessenger target)
{
	if (fData != NULL)
		fData->target = target;
}


void
BHighScoreView::SetScoreFormat(high_score_detail format, const char* label)
{
	if (fData == NULL)
		return;
	fData->scoreFormat = format == B_HIGH_SCORE_DETAIL_TIME
		? B_HIGH_SCORE_DETAIL_TIME : B_HIGH_SCORE_DETAIL_NUMBER;
	fData->scoreLabel = label != NULL ? label : "";
	Invalidate();
}


status_t
BHighScoreView::StartNameEntry(int32 index, const char* name)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (fData->list == NULL || index < 0
		|| index >= fData->list->CountEntries())
		return B_BAD_VALUE;
	char clean[B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
	BHighScoreList::CleanName(name, clean, sizeof(clean));
	fData->entryIndex = index;
	fData->entryName = clean;
	fData->entryDefault = clean;
	fData->cursorOn = true;
	_UpdateBlink();
	if (Window() != NULL)
		MakeFocus(true);
	Invalidate();
	return B_OK;
}


bool
BHighScoreView::IsEnteringName() const
{
	return fData != NULL && fData->entryIndex >= 0;
}


void
BHighScoreView::CancelNameEntry()
{
	if (IsEnteringName())
		_FinishEntry(false);
}


void
BHighScoreView::FinishNameEntry()
{
	if (IsEnteringName())
		_FinishEntry(true);
}


void
BHighScoreView::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	_UpdateBlink();
}


void
BHighScoreView::DetachedFromWindow()
{
	if (fData != NULL) {
		delete fData->blinkRunner;
		fData->blinkRunner = NULL;
	}
	BView::DetachedFromWindow();
}


void
BHighScoreView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	Invalidate();
}


void
BHighScoreView::Draw(BRect updateRect)
{
	if (fData == NULL)
		return;

	BRect bounds = Bounds();
	float width = floorf(bounds.Width() + 1);
	float height = floorf(bounds.Height() + 1);

	bool dark = ui_color(B_PANEL_BACKGROUND_COLOR).IsDark();
	rgb_color titleColor = dark ? make_color(0xff, 0xb8, 0x00)
		: make_color(0x0f, 0x17, 0x2a);
	rgb_color ink = dark ? make_color(0xe2, 0xe8, 0xf0)
		: make_color(0x1e, 0x29, 0x3b);
	rgb_color blue = dark ? make_color(0x38, 0x98, 0xff)
		: make_color(0x00, 0x84, 0xff);
	rgb_color gold = dark ? make_color(0xff, 0xb8, 0x00)
		: make_color(0xd9, 0x8e, 0x00);
	rgb_color shadow = dark ? make_color(0, 0, 0, 115)
		: make_color(255, 255, 255, 230);

	// Whole pixels, so every square is sharp.
	float unit = std::max(2.0f, floorf(width / 150));
	float big = unit + 1;
	float small = std::max(1.0f, unit - 1);

	BPixelFont font(big);
	font.SetShadow(shadow, 1);

	float y = roundf(height * 0.06f);
	BString title = upper_ascii(fData->title.String());
	// "4x4" keeps its small x.
	title.ReplaceAll("4X4", "4x4");
	title.ReplaceAll("5X5", "5x5");
	// A long title is drawn smaller, not cut off.
	while (big > 1 && font.StringWidth(title.String()) > width - 2 * big) {
		big -= 1;
		font.SetPixelSize(big);
	}
	font.DrawString(this, title.String(),
		BPoint(roundf((width - font.StringWidth(title.String())) / 2), y),
		titleColor);
	y += 7 * big + roundf(height * 0.05f);

	float left = roundf(width * 0.05f);
	float right = width - left;

	font.SetPixelSize(small);
	font.SetShadow(make_color(0, 0, 0, 0));
	BString head = upper_ascii(B_TRANSLATE_COMMENT("No. Name",
		"Column heads of the high score list, in capitals A to Z only"));
	font.DrawString(this, head.String(), BPoint(left, y), blue);
	BString scoreHead = upper_ascii(B_TRANSLATE_COMMENT("Score",
		"Column head of the high score list, in capitals A to Z only"));
	if (!fData->scoreLabel.IsEmpty())
		scoreHead = upper_ascii(fData->scoreLabel.String());
	if (fData->detail != B_HIGH_SCORE_DETAIL_NONE) {
		scoreHead << "  " << upper_ascii(fData->detailLabel.String());
	}
	font.DrawString(this, scoreHead.String(),
		BPoint(right - font.StringWidth(scoreHead.String()), y), blue);
	y += 7 * small + roundf(height * 0.03f);

	float rowHeight = roundf(height * 0.72f / B_HIGH_SCORE_COUNT);
	font.SetPixelSize(unit);
	font.SetShadow(shadow, 1);
	int32 count = fData->list != NULL ? fData->list->CountEntries() : 0;
	for (int32 i = 0; i < count; i++) {
		high_score_entry entry;
		if (fData->list->GetEntry(i, &entry) != B_OK)
			continue;
		bool mine = i == fData->entryIndex;
		rgb_color color = mine ? gold : ink;
		if (mine) {
			PushState();
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
			SetHighColor(make_color(255, 184, 0, 46));
			FillRect(BRect(left - 6, y - 4, right + 6, y + 7 * unit + 4));
			PopState();
		}

		char place[8];
		snprintf(place, sizeof(place), "%2d.", (int)(i + 1));
		font.DrawString(this, place, BPoint(left, y), color);

		BString name;
		if (mine) {
			name = upper_ascii(fData->entryName.String());
			name << (fData->cursorOn ? "_" : " ");
		} else
			name = upper_ascii(entry.name);
		font.DrawString(this, name.String(),
			BPoint(left + 4 * BPixelFont::B_PIXEL_GLYPH_ADVANCE * unit, y),
			color);

		float scoreRight = right;
		if (fData->detail != B_HIGH_SCORE_DETAIL_NONE) {
			BString detail = format_detail(fData->detail, entry.detail);
			font.DrawString(this, detail.String(),
				BPoint(right - font.StringWidth(detail.String()), y),
				mine ? gold : blue);
			scoreRight -= 5 * BPixelFont::B_PIXEL_GLYPH_ADVANCE * unit;
		}
		BString score = format_detail(fData->scoreFormat, entry.score);
		font.DrawString(this, score.String(),
			BPoint(scoreRight - font.StringWidth(score.String()), y), color);
		y += rowHeight;
	}

	BString foot = upper_ascii(IsEnteringName()
		? B_TRANSLATE_COMMENT("Type your name  Enter = OK",
			"Under the high score list, in capitals A to Z only")
		: B_TRANSLATE_COMMENT("Enter = new game   Esc = close",
			"Under the high score list, in capitals A to Z only"));
	font.SetPixelSize(small);
	font.SetShadow(make_color(0, 0, 0, 0));
	font.DrawString(this, foot.String(),
		BPoint(roundf((width - font.StringWidth(foot.String())) / 2),
			height - 7 * small - roundf(height * 0.04f)), blue);
}


void
BHighScoreView::KeyDown(const char* bytes, int32 numBytes)
{
	if (fData == NULL || numBytes < 1) {
		BView::KeyDown(bytes, numBytes);
		return;
	}

	if (!IsEnteringName()) {
		switch (bytes[0]) {
			case B_ESCAPE:
				_Send(B_HIGH_SCORE_CLOSE_REQUESTED, -1, NULL);
				return;
			case B_ENTER:
				_Send(B_HIGH_SCORE_NEW_GAME_REQUESTED, -1, NULL);
				return;
			default:
				BView::KeyDown(bytes, numBytes);
				return;
		}
	}

	switch (bytes[0]) {
		case B_ENTER:
			_FinishEntry(true);
			return;
		case B_ESCAPE:
			_FinishEntry(false);
			return;
		case B_BACKSPACE:
			if (fData->entryName.CountChars() > 0) {
				fData->entryName.TruncateChars(
					fData->entryName.CountChars() - 1);
			}
			break;
		default:
		{
			// One character, in UTF-8: a name is kept as it was typed.
			const char* next = bytes;
			uint32 character = BUnicodeChar::FromUTF8(&next);
			if (next - bytes != numBytes
				|| !BHighScoreList::IsNameCharacter(character)) {
				// Tab and the arrows do nothing while a name is typed.
				return;
			}
			if (fData->entryName.CountChars() < B_HIGH_SCORE_NAME_LENGTH)
				fData->entryName.Append(bytes, numBytes);
			break;
		}
	}
	fData->cursorOn = true;
	Invalidate();
}


void
BHighScoreView::MouseDown(BPoint where)
{
	if (IsEnteringName()) {
		MakeFocus(true);
		return;
	}
	_Send(B_HIGH_SCORE_CLOSE_REQUESTED, -1, NULL);
}


void
BHighScoreView::MessageReceived(BMessage* message)
{
	if (message->what == kMsgBlink && fData != NULL) {
		fData->cursorOn = !fData->cursorOn;
		Invalidate();
		return;
	}
	if (message->what == B_COLORS_UPDATED) {
		Invalidate();
		// BView handles it too.
	}
	BView::MessageReceived(message);
}


BSize
BHighScoreView::MinSize()
{
	// The rows at the smallest pixel size: 150 units across.
	return BSize(299, 299);
}


BSize
BHighScoreView::PreferredSize()
{
	return BSize(449, 449);
}


void
BHighScoreView::_FinishEntry(bool keepTyped)
{
	int32 index = fData->entryIndex;
	BString name = keepTyped ? fData->entryName : fData->entryDefault;
	name.Trim();
	if (name.IsEmpty())
		name = fData->entryDefault;
	fData->entryIndex = -1;
	_UpdateBlink();
	if (fData->list != NULL) {
		fData->list->SetName(index, name.String());
		fData->list->Save();
	}
	Invalidate();
	_Send(B_HIGH_SCORE_NAME_ENTERED, index, name.String());
	if (!keepTyped)
		_Send(B_HIGH_SCORE_CLOSE_REQUESTED, -1, NULL);
}


void
BHighScoreView::_Send(uint32 what, int32 index, const char* name)
{
	BMessage message(what);
	if (index >= 0)
		message.AddInt32("index", index);
	if (name != NULL)
		message.AddString("name", name);
	if (fData->target.IsValid())
		fData->target.SendMessage(&message);
	else if (Window() != NULL)
		Window()->PostMessage(&message);
}


void
BHighScoreView::_UpdateBlink()
{
	if (fData == NULL)
		return;
	bool wanted = IsEnteringName() && Window() != NULL;
	if (!wanted) {
		delete fData->blinkRunner;
		fData->blinkRunner = NULL;
		return;
	}
	if (fData->blinkRunner == NULL) {
		BMessage blink(kMsgBlink);
		fData->blinkRunner = new(std::nothrow) BMessageRunner(
			BMessenger(this), &blink, kBlinkInterval);
	}
}


void BHighScoreView::_ReservedHighScoreView1() {}
void BHighScoreView::_ReservedHighScoreView2() {}
void BHighScoreView::_ReservedHighScoreView3() {}
void BHighScoreView::_ReservedHighScoreView4() {}


}	// namespace BGameKit
