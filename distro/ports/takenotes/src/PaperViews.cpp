/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The buttons and labels that lie on the coloured paper of a note.
 */


#include "PaperViews.h"

#include <Bitmap.h>
#include <LayoutUtils.h>
#include <Shape.h>
#include <Window.h>

#include <R5Icons.h>
#include <R5UI.h>
#include <Themes.h>

#include <math.h>

#include <algorithm>

#include "TakeNotes.h"


using namespace BAppearanceKit;


static const rgb_color kWarning = { 198, 40, 40, 255 };
static const rgb_color kWhite = { 255, 255, 255, 255 };


static BFont
label_font()
{
	BFont font(be_plain_font);
	font.SetSize(roundf(font.Size() * 0.95f));
	font.SetFace(B_BOLD_FACE);
	return font;
}


// On a field of 24 by 24, as the glyphs of libr5icons, which has no bold,
// bell or tag.
static void
add_glyph(paper_glyph glyph, BShape& shape, float scale)
{
	const auto at = [scale](float x, float y) {
		return BPoint(x * scale, y * scale);
	};
	const auto round = [&shape, scale, at](float radius, bool backwards,
			float x, float y) {
		shape.ArcTo(radius * scale, radius * scale, 0, false, backwards,
			at(x, y));
	};
	switch (glyph) {
		case kGlyphBold:
			shape.MoveTo(at(7, 12));
			shape.LineTo(at(7, 5));
			shape.LineTo(at(13, 5));
			round(3.5f, false, 13, 12);
			shape.LineTo(at(7, 12));
			shape.LineTo(at(14, 12));
			round(3.5f, false, 14, 19);
			shape.LineTo(at(7, 19));
			shape.Close();
			break;
		case kGlyphBell:
			shape.MoveTo(at(6, 17));
			shape.LineTo(at(6, 11));
			round(6, false, 18, 11);
			shape.LineTo(at(18, 17));
			shape.LineTo(at(19.5f, 18.5f));
			shape.LineTo(at(4.5f, 18.5f));
			shape.Close();
			shape.MoveTo(at(10, 21.5f));
			shape.LineTo(at(14, 21.5f));
			break;
		case kGlyphTag:
			shape.MoveTo(at(4, 4));
			shape.LineTo(at(12, 4));
			shape.LineTo(at(20, 12));
			shape.LineTo(at(12, 20));
			shape.LineTo(at(4, 12));
			shape.Close();
			shape.MoveTo(at(8, 8.5f));
			shape.LineTo(at(9, 8.5f));
			break;
		default:
			break;
	}
}


void
draw_paper_glyph(BView* view, paper_glyph glyph, BRect frame, rgb_color ink)
{
	if (glyph == kGlyphPlus || glyph == kGlyphMore) {
		r5_glyph_draw(view, glyph == kGlyphPlus ? R5_GLYPH_PLUS
			: R5_GLYPH_MORE, frame, ink);
		return;
	}
	// Through a bitmap, as r5_glyph_draw(): straight in the view, the CPU
	// mode gives the lines coloured edges.
	const BRect bounds(0, 0, ceilf(frame.Width()), ceilf(frame.Height()));
	BBitmap bitmap(bounds, B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	BView* canvas = new BView(bounds, "glyph", B_FOLLOW_NONE, B_WILL_DRAW);
	bitmap.AddChild(canvas);
	if (bitmap.InitCheck() != B_OK || !bitmap.Lock())
		return;
	canvas->SetHighColor(B_TRANSPARENT_32_BIT);
	canvas->SetDrawingMode(B_OP_COPY);
	canvas->FillRect(bounds);
	const float scale = bounds.Width() / 24;
	BShape shape;
	add_glyph(glyph, shape, scale);
	canvas->SetDrawingMode(B_OP_ALPHA);
	canvas->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	canvas->SetHighColor(ink);
	canvas->SetPenSize(2 * scale);
	canvas->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	canvas->MovePenTo(B_ORIGIN);
	canvas->StrokeShape(&shape);
	canvas->Sync();
	bitmap.Unlock();

	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	view->DrawBitmap(&bitmap, BPoint(floorf(frame.left), floorf(frame.top)));
	view->PopState();
}


// #pragma mark - PaperButton


PaperButton::PaperButton(const char* name, paper_glyph glyph,
	BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_NAVIGABLE),
	fGlyph(glyph),
	fDot(kWhite),
	fPaper(kWhite),
	fHover(false),
	fPressed(false)
{
}


PaperButton::PaperButton(const char* name, rgb_color dot, BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_NAVIGABLE),
	fGlyph(kGlyphNone),
	fDot(dot),
	fPaper(kWhite),
	fHover(false),
	fPressed(false)
{
}


void
PaperButton::SetPaper(rgb_color paper)
{
	fPaper = paper;
	SetViewColor(shade(paper, 0.07f));
	SetLowColor(ViewColor());
	Invalidate();
}


void
PaperButton::Draw(BRect updateRect)
{
	const BRect bounds = Bounds();
	const rgb_color ink = ink_for(fPaper);
	const bool on = Value() == B_CONTROL_ON;
	const float radius = theme_corner_radius(B_THEME_CORNER_CONTROL);
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	const bool isDot = fGlyph == kGlyphNone;
	if (fPressed || (on && !isDot) || fHover) {
		rgb_color face = ink;
		face.alpha = fPressed || (on && !isDot) ? 56 : 24;
		SetHighColor(face);
		FillRoundRect(bounds, radius, radius);
	}
	if (IsFocus() && Window() != NULL && Window()->IsActive()) {
		SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
		StrokeRoundRect(bounds, radius, radius);
	}
	const float side = isDot ? px(16) : px(18);
	BRect content(0, 0, side, side);
	content.OffsetTo(floorf((bounds.Width() + 1 - side) / 2),
		floorf((bounds.Height() + 1 - side) / 2));
	if (isDot) {
		if (on) {
			SetHighColor(ink);
			FillEllipse(content.InsetByCopy(-px(3), -px(3)));
			SetHighColor(ViewColor());
			FillEllipse(content.InsetByCopy(-px(1.5f), -px(1.5f)));
		}
		rgb_color edge = ink;
		edge.alpha = 110;
		SetHighColor(fDot);
		FillEllipse(content);
		SetHighColor(edge);
		StrokeEllipse(content);
	} else
		draw_paper_glyph(this, fGlyph, content, ink);
	PopState();
}


void
PaperButton::MouseDown(BPoint where)
{
	if (!IsEnabled())
		return;
	fPressed = true;
	SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY);
	Invalidate();
}


void
PaperButton::MouseMoved(BPoint where, uint32 transit, const BMessage*)
{
	const bool hover = transit == B_ENTERED_VIEW
		|| transit == B_INSIDE_VIEW;
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
}


void
PaperButton::MouseUp(BPoint where)
{
	if (!fPressed)
		return;
	fPressed = false;
	Invalidate();
	if (Bounds().Contains(where))
		Invoke();
}


void
PaperButton::WindowActivated(bool active)
{
	BControl::WindowActivated(active);
	if (IsFocus())
		Invalidate();
}


BSize
PaperButton::PreferredSize()
{
	return BSize(px(28) - 1, px(28) - 1);
}


BSize
PaperButton::MinSize()
{
	return PreferredSize();
}


BSize
PaperButton::MaxSize()
{
	return PreferredSize();
}


// #pragma mark - LabelsView


LabelsView::LabelsView()
	:
	BView("labels", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fPaper(kWhite)
{
}


void
LabelsView::SetLabels(const std::vector<PaperLabel>& labels)
{
	fLabels = labels;
	InvalidateLayout();
	Invalidate();
}


void
LabelsView::SetPaper(rgb_color paper)
{
	fPaper = paper;
	SetViewColor(paper);
	SetLowColor(paper);
	Invalidate();
}


float
LabelsView::_Place(float width, std::vector<BRect>& frames) const
{
	const BFont font = label_font();
	const float height = ceilf(font.Size() * 1.7f);
	const float inset = px(12);
	const float gap = px(6);
	const float widest = std::max(px(40), width - 2 * inset);
	float x = inset;
	float y = 0;
	frames.clear();
	for (size_t i = 0; i < fLabels.size(); i++) {
		const float wanted = std::min(widest,
			ceilf(font.StringWidth(fLabels[i].text)) + px(34));
		if (x > inset && x + wanted > inset + widest) {
			x = inset;
			y += height + gap;
		}
		frames.push_back(BRect(x, y, x + wanted - 1, y + height - 1));
		x += wanted + gap;
	}
	return fLabels.empty() ? 0 : y + height + px(8);
}


void
LabelsView::Draw(BRect updateRect)
{
	std::vector<BRect> frames;
	_Place(Bounds().Width() + 1, frames);
	const rgb_color ink = ink_for(fPaper);
	const BFont font = label_font();
	font_height metrics;
	font.GetHeight(&metrics);
	SetFont(&font);
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	for (size_t i = 0; i < frames.size(); i++) {
		const BRect& frame = frames[i];
		const PaperLabel& label = fLabels[i];
		rgb_color face = label.warning ? kWarning : ink;
		face.alpha = label.warning ? 255 : 28;
		const rgb_color color = label.warning ? kWhite : ink;
		// round in every theme, as all labels in R5
		const float radius = floorf((frame.Height() + 1) / 2);
		SetHighColor(face);
		FillRoundRect(frame, radius, radius);
		const float side = px(13);
		BRect icon(0, 0, side, side);
		icon.OffsetTo(frame.left + px(9),
			floorf(frame.top + (frame.Height() + 1 - side) / 2));
		draw_paper_glyph(this, label.glyph, icon, color);
		BString text(label.text);
		font.TruncateString(&text, B_TRUNCATE_END, frame.Width() - px(33));
		SetHighColor(color);
		DrawString(text, BPoint(icon.right + px(3),
			floorf(frame.top + (frame.Height() + 1 + metrics.ascent
				- metrics.descent) / 2)));
	}
}


void
LabelsView::MouseDown(BPoint where)
{
	std::vector<BRect> frames;
	_Place(Bounds().Width() + 1, frames);
	for (size_t i = 0; i < frames.size(); i++) {
		if (frames[i].Contains(where) && fLabels[i].what != 0)
			Window()->PostMessage(fLabels[i].what);
	}
}


void
LabelsView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	Invalidate();
}


BSize
LabelsView::MinSize()
{
	std::vector<BRect> frames;
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(px(64),
		_Place(Bounds().Width() + 1, frames)));
}


BSize
LabelsView::PreferredSize()
{
	return MinSize();
}


BSize
LabelsView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


bool
LabelsView::HasHeightForWidth()
{
	return true;
}


void
LabelsView::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	std::vector<BRect> frames;
	const float height = _Place(width + 1, frames);
	if (min != NULL)
		*min = height;
	if (max != NULL)
		*max = height;
	if (preferred != NULL)
		*preferred = height;
}
