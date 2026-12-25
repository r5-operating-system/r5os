/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CardDrawing.h"

#include "R5ModernStyle.h"
#include "R5UI.h"

#include <Bitmap.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Region.h>
#include <View.h>

#include <algorithm>
#include <math.h>
#include <string.h>


namespace BAppearanceKit {


rgb_color
r5ui_card_face()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (!panel.IsLight())
		return mix_color(panel, make_color(255, 255, 255), 14);
	return ui_color(B_DOCUMENT_BACKGROUND_COLOR);
}


rgb_color
r5ui_card_backdrop(const BView* card)
{
	rgb_color backdrop = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (card != NULL && card->Parent() != NULL) {
		rgb_color parentColor = card->Parent()->ViewColor();
		if (parentColor.alpha > 0)
			backdrop = parentColor;
	}
	return backdrop;
}


int32
r5ui_wrap_text(const char* text, const BFont& font, float width,
	BString* lines, int32 maxLines)
{
	if (text == NULL || text[0] == '\0' || lines == NULL || maxLines <= 0)
		return 0;
	int32 count = 0;
	const char* p = text;
	while (*p != '\0' && count < maxLines) {
		// Spaces at the start of a line are dropped. A run of line breaks
		// becomes one empty line, the gap between two paragraphs.
		while (*p == ' ' || *p == '\n' || *p == '\r') {
			if (*p == '\n' && (count == 0 || lines[count - 1].Length() > 0)) {
				lines[count++] = "";
				if (count >= maxLines)
					return count;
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
			BString next(line);
			if (next.Length() > 0)
				next << ' ';
			next.Append(p, wordEnd - p);
			if (line.Length() > 0 && font.StringWidth(next.String()) > width)
				break;
			line = next;
			p = wordEnd;
			while (*p == ' ')
				p++;
		}
		if (count == maxLines - 1 && *p != '\0') {
			BString rest(p);
			rest.ReplaceAll('\n', ' ');
			rest.ReplaceAll('\r', ' ');
			rest.Trim();
			if (rest.Length() > 0)
				line << ' ' << rest;
			p += strlen(p);
		}
		if (font.StringWidth(line.String()) > width)
			font.TruncateString(&line, B_TRUNCATE_END, width);
		lines[count++] = line;
	}
	return count;
}


void
r5ui_draw_tag(BView* view, BRect frame, const char* label, const BFont& font,
	float padLeft, rgb_color fill, rgb_color textColor, bool round)
{
	if (view == NULL || !frame.IsValid())
		return;
	BFont oldFont;
	view->GetFont(&oldFont);
	drawing_mode oldMode = view->DrawingMode();
	rgb_color oldLow = view->LowColor();

	float radius = round ? frame.Height() / 2 : 0.0f;
	r5ui_fill_round_rect(view, frame, radius, fill);

	if (label != NULL && label[0] != '\0') {
		font_height height;
		font.GetHeight(&height);
		view->SetDrawingMode(B_OP_OVER);
		view->SetLowColor(fill);
		view->SetFont(&font);
		view->SetHighColor(textColor);
		view->DrawString(label, BPoint(frame.left + padLeft,
			frame.top + ceilf(height.ascent) + floorf((frame.Height() + 1
				- ceilf(height.ascent + height.descent)) / 2)));
	}

	view->SetFont(&oldFont);
	view->SetDrawingMode(oldMode);
	view->SetLowColor(oldLow);
}


void
r5ui_fill_round_rect(BView* view, BRect frame, float radius, rgb_color color)
{
	if (view == NULL)
		return;
	view->SetHighColor(color);
	r5_fill_round_rect(view, frame, radius, radius);
}


void
r5ui_fill_framed(BView* view, BRect frame, float radius, rgb_color line,
	rgb_color face, float width)
{
	if (view == NULL)
		return;
	width = std::max(width, 1.0f);
	r5ui_fill_round_rect(view, frame, radius, line);
	BRect inner = frame.InsetByCopy(width, width);
	if (inner.IsValid())
		r5ui_fill_round_rect(view, inner, std::max(radius - width, 0.0f), face);
}


// The ring lies this far inside the card: clear of the 2 pixel line of a
// chosen card, and outside the picture of BChoiceCard::SetPicture(), 6 in.
static float
card_focus_inset()
{
	return roundf(be_plain_font->Size() * 4 / 12);
}


BRect
r5ui_draw_card_focus(BView* view, BRect frame, float radius, rgb_color face)
{
	float inset = card_focus_inset();
	rgb_color ring = ui_color(B_KEYBOARD_NAVIGATION_COLOR);
	// The dark blue of the default colors does not show on a dark card.
	if (face.IsDark() && ring.IsDark())
		ring = mix_color(ring, make_color(255, 255, 255), 128);
	r5ui_fill_framed(view, frame.InsetByCopy(inset, inset),
		std::max(radius - inset, 0.0f), ring, face);
	return frame.InsetByCopy(inset + 2, inset + 2);
}


float
r5ui_card_focus_radius(float radius)
{
	return std::max(radius - card_focus_inset() - 2, 0.0f);
}


void
r5ui_fill_ellipse(BView* view, BRect frame, rgb_color color)
{
	if (view == NULL)
		return;
	view->SetHighColor(color);
	r5_fill_ellipse(view, frame);
}


void
r5ui_fill_ellipse(BView* view, BPoint center, float radiusX, float radiusY,
	rgb_color color)
{
	if (view == NULL)
		return;
	view->SetHighColor(color);
	r5_fill_ellipse(view, center, radiusX, radiusY);
}


void
r5ui_stroke_dashed_round(BView* view, BRect frame, float radius)
{
	float c = std::max(radius, 1.0f);
	BRegion dashes;
	dashes.Include(BRect(frame.left, frame.top, frame.left + c,
		frame.top + c));
	dashes.Include(BRect(frame.right - c, frame.top, frame.right,
		frame.top + c));
	dashes.Include(BRect(frame.left, frame.bottom - c, frame.left + c,
		frame.bottom));
	dashes.Include(BRect(frame.right - c, frame.bottom - c, frame.right,
		frame.bottom));
	for (float x = frame.left + c + 1; x < frame.right - c; x += 7) {
		float end = std::min(x + 3, frame.right - c);
		dashes.Include(BRect(x, frame.top, end, frame.top));
		dashes.Include(BRect(x, frame.bottom, end, frame.bottom));
	}
	for (float y = frame.top + c + 1; y < frame.bottom - c; y += 7) {
		float end = std::min(y + 3, frame.bottom - c);
		dashes.Include(BRect(frame.left, y, frame.left, end));
		dashes.Include(BRect(frame.right, y, frame.right, end));
	}
	view->PushState();
	view->ConstrainClippingRegion(&dashes);
	view->StrokeRoundRect(frame, radius, radius);
	view->PopState();
}


float
r5ui_strip_unit()
{
	return be_plain_font->Size() / 13.0f;
}


rgb_color
r5ui_strip_border()
{
	// In dark mode a darker line disappears against the cards: lighter.
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (panel.IsDark())
		return tint_color(panel, B_LIGHTEN_1_TINT);
	return tint_color(panel, B_DARKEN_2_TINT);
}


rgb_color
r5ui_strip_quiet_text()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 140);
}


BFont
r5ui_strip_small_font()
{
	BFont font(be_plain_font);
	font.SetSize(be_plain_font->Size() * 0.88f);
	return font;
}


float
r5ui_strip_corner()
{
	// 8 under R5 Modern, like BChoiceCard and BCard (docs/design/MAIL.md,
	// decision 24), else a quarter of the font size.
	if (r5ui_modern_controls())
		return roundf(be_plain_font->Size() * 8 / 12);
	return be_plain_font->Size() * 0.25f;
}


rgb_color
r5ui_draw_strip_card_face(BView* view, BRect frame, bool selected,
	bool focused)
{
	float radius = r5ui_strip_corner();
	rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	if (selected)
		base = mix_color(base, accent, 26);
	// The line is a filled ring, so its arcs match the sides.
	if (selected) {
		r5ui_fill_framed(view, frame, radius, accent, base, 2);
		if (focused)
			r5ui_draw_card_focus(view, frame, radius, base);
	} else
		r5ui_fill_framed(view, frame, radius, r5ui_strip_border(), base);
	return base;
}


void
r5ui_draw_strip_card_content(BView* view, BRect frame, rgb_color base,
	const BBitmap* picture, BSize pictureSize, const char* title,
	const char* subtitle)
{
	float u = r5ui_strip_unit();
	float pad = roundf(6 * u);
	BRect box;
	box.left = frame.left + pad;
	box.right = box.left + pictureSize.width;
	box.top = roundf((frame.top + frame.bottom - pictureSize.height) / 2);
	box.bottom = box.top + pictureSize.height;
	if (picture != NULL) {
		// Kept in shape, not made larger, centred in the picture area.
		BRect source = picture->Bounds();
		float srcW = source.Width() + 1.0f;
		float srcH = source.Height() + 1.0f;
		float boxW = box.Width() + 1.0f;
		float boxH = box.Height() + 1.0f;
		float scale = std::min(boxW / std::max(1.0f, srcW),
			boxH / std::max(1.0f, srcH));
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		if (scale >= 1.0f) {
			BPoint origin(floorf(box.left + (boxW - srcW) * 0.5f),
				floorf(box.top + (boxH - srcH) * 0.5f));
			view->DrawBitmap(picture, origin);
		} else {
			float width = floorf(srcW * scale);
			float height = floorf(srcH * scale);
			BRect dest(0, 0, std::max(0.0f, width - 1.0f),
				std::max(0.0f, height - 1.0f));
			dest.OffsetTo(floorf(box.left + (boxW - width) * 0.5f),
				floorf(box.top + (boxH - height) * 0.5f));
			view->DrawBitmap(picture, source, dest, B_FILTER_BITMAP_BILINEAR);
		}
		view->SetDrawingMode(B_OP_COPY);
	}

	float textLeft = box.right + roundf(10 * u);
	float textWidth = frame.right - pad - textLeft;
	font_height bold;
	be_bold_font->GetHeight(&bold);
	BFont small = r5ui_strip_small_font();
	font_height smallHeight;
	small.GetHeight(&smallHeight);
	float textHeight = ceilf(bold.ascent + bold.descent) + roundf(3 * u)
		+ ceilf(smallHeight.ascent + smallHeight.descent);
	float y = roundf((frame.top + frame.bottom - textHeight) / 2)
		+ ceilf(bold.ascent);
	view->SetLowColor(base);
	view->SetFont(be_bold_font);
	view->SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	BString titleText(title != NULL ? title : "");
	be_bold_font->TruncateString(&titleText, B_TRUNCATE_END, textWidth);
	view->DrawString(titleText.String(), BPoint(textLeft, y));
	y += ceilf(bold.descent) + roundf(3 * u) + ceilf(smallHeight.ascent);
	view->SetFont(&small);
	view->SetHighColor(r5ui_strip_quiet_text());
	BString subtitleText(subtitle != NULL ? subtitle : "");
	small.TruncateString(&subtitleText, B_TRUNCATE_END, textWidth);
	view->DrawString(subtitleText.String(), BPoint(textLeft, y));
	view->SetLowColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
	view->SetFont(be_plain_font);
}


}	// namespace BAppearanceKit
