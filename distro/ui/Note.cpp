/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Note.h"

#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>

#include <math.h>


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


BNote::BNote(const char* text)
	:
	BView("note", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fText(text != NULL ? text : ""),
	fSignIn(false)
{
	SetFont(be_plain_font);
	SetFlags(Flags() | B_SUPPORTS_LAYOUT);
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
	rgb_color fill = note_fill(fSignIn);
	float radius = fSignIn ? floorf(6.0f * unit()) : px(6);
	if (Parent() != NULL) {
		SetHighColor(Parent()->ViewColor());
		FillRect(bounds);
	}
	SetHighColor(fill);
	FillRoundRect(bounds, radius, radius);
	SetHighColor(mix_color(fill, ui_color(B_WINDOW_TAB_COLOR), 160));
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
	BString lines[kMaxLines];
	int32 count = wrap_lines(fText, font, bounds.Width() - padX * 2, lines,
		kMaxLines);
	SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	SetLowColor(fill);
	SetDrawingMode(B_OP_OVER);
	float y = fSignIn ? padY + height.ascent : padY + ceilf(height.ascent);
	for (int32 i = 0; i < count; i++) {
		if (lines[i].Length() > 0)
			DrawString(lines[i].String(), BPoint(padX, y));
		y += lineH;
	}
	SetDrawingMode(B_OP_COPY);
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
	BString lines[kMaxLines];
	int32 count = wrap_lines(fText, font, textWidth, lines, kMaxLines);
	return ceilf(pad + count * lineH);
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
