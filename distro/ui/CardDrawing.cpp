/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CardDrawing.h"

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


namespace {


class FillMode {
public:
	FillMode(BView* view, rgb_color color)
		:
		fView(view),
		fMode(view->DrawingMode())
	{
		view->GetBlendingMode(&fSource, &fFunction);
		view->SetHighColor(color);
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	}

	~FillMode()
	{
		fView->SetDrawingMode(fMode);
		fView->SetBlendingMode(fSource, fFunction);
	}

private:
	BView*			fView;
	drawing_mode	fMode;
	source_alpha	fSource;
	alpha_function	fFunction;
};


}	// namespace


void
r5ui_fill_round_rect(BView* view, BRect frame, float radius, rgb_color color)
{
	if (view == NULL || !frame.IsValid())
		return;
	FillMode mode(view, color);
	if (radius <= 0)
		view->FillRect(frame);
	else
		view->FillRoundRect(frame, radius, radius);
}


void
r5ui_fill_ellipse(BView* view, BRect frame, rgb_color color)
{
	if (view == NULL || !frame.IsValid())
		return;
	FillMode mode(view, color);
	view->FillEllipse(frame);
}


void
r5ui_fill_ellipse(BView* view, BPoint center, float radiusX, float radiusY,
	rgb_color color)
{
	if (view == NULL)
		return;
	FillMode mode(view, color);
	view->FillEllipse(center, radiusX, radiusY);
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


}	// namespace BAppearanceKit
