/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Note.h"

#include "R5ModernStyle.h"

#include <Autolock.h>
#include <Bitmap.h>
#include <ControlLook.h>
#include <Font.h>
#include <IconUtils.h>
#include <InterfaceDefs.h>
#include <Locker.h>
#include <Message.h>

#include <math.h>
#include <new>


namespace BAppearanceKit {


static const int32 kMaxLines = 64;


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static float
px(float value)
{
	return floorf(value * unit() + 0.5f);
}


static rgb_color
note_fill(bool signIn)
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_WINDOW_TAB_COLOR), signIn ? 60 : 70);
}


static int32
wrap_lines(const BString& text, const BFont& font, float maxWidth,
	BString* lines, int32 maxLines)
{
	if (maxWidth < 40)
		maxWidth = 40;
	int32 count = 0;
	const char* p = text.String();
	while (*p != '\0' && count < maxLines) {
		while (*p == ' ' || *p == '\n' || *p == '\r') {
			if (*p == '\n') {
				p++;
				if (count == 0 || lines[count - 1].Length() > 0) {
					lines[count++] = "";
					if (count >= maxLines)
						return count;
				}
				continue;
			}
			p++;
		}
		if (*p == '\0')
			break;
		BString line;
		while (*p != '\0' && *p != '\n' && *p != '\r') {
			const char* wordEnd = p;
			while (*wordEnd != '\0' && *wordEnd != ' ' && *wordEnd != '\n'
				&& *wordEnd != '\r') {
				wordEnd++;
			}
			BString candidate(line);
			if (candidate.Length() > 0)
				candidate << ' ';
			candidate.Append(p, wordEnd - p);
			if (line.Length() > 0
				&& font.StringWidth(candidate.String()) > maxWidth) {
				break;
			}
			line = candidate;
			p = wordEnd;
			while (*p == ' ')
				p++;
		}
		lines[count++] = line;
	}
	return count > 0 ? count : 1;
}


// Haiku's dialog-error at "side" pixels, decoded once per size and kept
// while the team runs, instead of on every paint (installer review, 7 Dec
// 2026). A few sizes at most: one per font size in use. NULL when the
// icon cannot be made; the bitmaps are never deleted, so a pointer stays
// good in every window thread.
static const BBitmap*
note_error_icon(float side)
{
	static BLocker sLock("BNote error icon");
	static const int32 kSizes = 8;
	static BBitmap* sIcons[kSizes];
	BAutolock _(sLock);
	for (int32 i = 0; i < kSizes; i++) {
		if (sIcons[i] != NULL && sIcons[i]->Bounds().Width() + 1 == side)
			return sIcons[i];
	}
	for (int32 i = 0; i < kSizes; i++) {
		if (sIcons[i] != NULL)
			continue;
		BBitmap* icon = new(std::nothrow) BBitmap(
			BRect(0, 0, side - 1, side - 1), 0, B_RGBA32);
		if (icon == NULL || icon->InitCheck() != B_OK
			|| BIconUtils::GetSystemIcon("dialog-error", icon) != B_OK) {
			delete icon;
			return NULL;
		}
		sIcons[i] = icon;
		return icon;
	}
	return NULL;
}


BNote::BNote(const char* text)
	:
	BView("note", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE
		| B_TRANSPARENT_BACKGROUND),
	fText(text != NULL ? text : ""),
	fSignIn(false)
{
	SetFont(be_plain_font);
	SetFlags(Flags() | B_SUPPORTS_LAYOUT);
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	SetViewColor(B_TRANSPARENT_COLOR);
}


BNote::~BNote()
{
}


void
BNote::SetText(const char* text)
{
	fText = text != NULL ? text : "";
	InvalidateLayout();
	Invalidate();
}


const char*
BNote::Text() const
{
	return fText.String();
}


void
BNote::SetSignInMetrics()
{
	fSignIn = true;
	// font_px(be_plain_font, 12) from Sign in: half-point sizes.
	BFont font(be_plain_font);
	font.SetSize(floorf(be_plain_font->Size() * 2 + 0.5f) / 2);
	SetFont(&font);
	InvalidateLayout();
	Invalidate();
}


void
BNote::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	bool error = Kind() == B_NOTE_ERROR;
	rgb_color fill = note_fill(fSignIn);
	rgb_color edge = mix_color(fill, ui_color(B_WINDOW_TAB_COLOR), 160);
	rgb_color textColor = ui_color(B_DOCUMENT_TEXT_COLOR);
	if (error) {
		// The installer mockup's ".note5.red": #fde8e8 behind #5a0f0f, a
		// #f3b4b4 edge; B_FAILURE_COLOR's red mixed into the document.
		rgb_color red = ui_color(B_FAILURE_COLOR);
		rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		fill = mix_color(document, red, 28);
		edge = mix_color(document, red, 85);
		textColor = mix_color(red, make_color(0, 0, 0), 150);
		if (!document.IsLight()) {
			fill = mix_color(document, red, 60);
			textColor = mix_color(red, make_color(255, 255, 255), 170);
		}
	}
	float radius = fSignIn ? floorf(6.0f * unit()) : px(6);
	if (error && !r5ui_modern_controls()) {
		// Square where the controls are square (installer, "R5 (square)").
		radius = 0;
	}
	// The corners outside the round box show the parent, glass too: the
	// view has a transparent background (docs/APPEARANCE-KIT.md).
	SetHighColor(fill);
	FillRoundRect(bounds, radius, radius);
	SetHighColor(edge);
	StrokeRoundRect(bounds, radius, radius);

	BFont font;
	GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	float lineH = ceilf(height.ascent + height.descent + height.leading);
	if (fSignIn)
		lineH += 2;
	float padX = fSignIn ? 12.0f * unit() : px(12);
	float padY = fSignIn ? 10.0f * unit() : px(10);
	float textLeft = padX;
	if (error) {
		// The icon is 20 by 20 with a gap of 10 (".note5" in the mockup).
		float side = px(20);
		const BBitmap* icon = note_error_icon(side);
		if (icon != NULL) {
			float top = padY + floorf((lineH - side) / 2);
			if (top < padY)
				top = padY;
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmap(icon, BPoint(padX, top));
			SetDrawingMode(B_OP_COPY);
		}
		textLeft = padX + side + px(10);
	}
	BString lines[kMaxLines];
	int32 count = wrap_lines(fText, font, bounds.Width() - textLeft - padX,
		lines, kMaxLines);
	SetHighColor(textColor);
	SetLowColor(fill);
	SetDrawingMode(B_OP_OVER);
	float y = fSignIn ? padY + height.ascent : padY + ceilf(height.ascent);
	for (int32 i = 0; i < count; i++) {
		if (lines[i].Length() > 0)
			DrawString(lines[i].String(), BPoint(textLeft, y));
		y += lineH;
	}
	SetDrawingMode(B_OP_COPY);
}


void
BNote::SetKind(note_kind kind)
{
	if (_reserved[0] == (uint32)kind)
		return;
	_reserved[0] = (uint32)kind;
	InvalidateLayout();
	Invalidate();
}


note_kind
BNote::Kind() const
{
	return _reserved[0] == B_NOTE_ERROR ? B_NOTE_ERROR : B_NOTE_DEFAULT;
}


void
BNote::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED) {
		Invalidate();
		return;
	}
	BView::MessageReceived(message);
}


float
BNote::_HeightFor(float width) const
{
	BFont font(be_plain_font);
	if (fSignIn)
		font.SetSize(floorf(be_plain_font->Size() * 2 + 0.5f) / 2);
	font_height height;
	font.GetHeight(&height);
	float lineH = ceilf(height.ascent + height.descent + height.leading);
	if (fSignIn)
		lineH += 2;
	float textWidth = fSignIn ? width - 24.0f * unit() : width - px(24);
	float pad = fSignIn ? 20.0f * unit() : px(10) + px(10);
	if (Kind() == B_NOTE_ERROR)
		textWidth -= px(20) + px(10);
	BString lines[kMaxLines];
	int32 count = wrap_lines(fText, font, textWidth, lines, kMaxLines);
	float result = ceilf(pad + count * lineH);
	if (Kind() == B_NOTE_ERROR && result < pad + px(20))
		result = pad + px(20);
	return result;
}


BSize
BNote::MinSize()
{
	if (fSignIn)
		return PreferredSize();
	return BSize(px(160), _HeightFor(px(160)));
}


BSize
BNote::MaxSize()
{
	if (fSignIn)
		return BSize(B_SIZE_UNLIMITED, PreferredSize().height);
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


BSize
BNote::PreferredSize()
{
	float width = fSignIn ? 376.0f * unit() : px(376);
	return BSize(width, _HeightFor(width));
}


bool
BNote::HasHeightForWidth()
{
	return !fSignIn;
}


void
BNote::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	float height = _HeightFor(width);
	if (min != NULL)
		*min = height;
	if (max != NULL)
		*max = height;
	if (preferred != NULL)
		*preferred = height;
}


void
BNote::_ReservedNote1()
{
}


void
BNote::_ReservedNote2()
{
}


void
BNote::_ReservedNote3()
{
}


void
BNote::_ReservedNote4()
{
}


}	// namespace BAppearanceKit
