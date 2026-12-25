/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "ChoiceCard.h"

#include "CardDrawing.h"
#include "R5ModernStyle.h"
#include "R5UI.h"

#include <Bitmap.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <StringList.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>


namespace BAppearanceKit {


static const char* kChoiceCardClassName = "BAppearanceKit::BChoiceCard";
static const int32 kMaxSummaryLines = 4;
// Wide enough for any summary on one line: MinSize() asks the height there.
static const float kWidestText = 100000.0f;
// The title of a card with the icon above it (SetIconAbove()), at 12 points.
static const float kIconAboveTitle = 16.0f;


// One mockup pixel. The installer mockup is drawn for a 12 point font
// (docs/design/installer-mockup/installer.html).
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


struct BChoiceCard::Data {
	BString		summary;
	BString		tag;
	bool		marker;
	bool		hover;
	bool		pressed;
	float		system;
	float		used;
	BString		lines[kMaxSummaryLines];
	int32		lineCount;
	float		wrapWidth;
	bool		iconAbove;
	BBitmap*	picture;
	BMessage*	corner;
	bool		cornerPressed;
	bool		dashed;
	BSize		beside;

	Data()
		:
		marker(false),
		hover(false),
		pressed(false),
		system(-1),
		used(-1),
		lineCount(0),
		wrapWidth(-1),
		iconAbove(false),
		picture(NULL),
		corner(NULL),
		cornerPressed(false),
		dashed(false),
		beside(0, 0)
	{
	}

	~Data()
	{
		delete picture;
		delete corner;
	}
};


// SetPicture() (9 Dec 2026, the Theme page): the picture sits this far
// from the card's edges, the text this far under it; the title is bold
// 12.5 and the summary 11.5 at 12 points, one line each.
static const float kPictureInset = 6.0f;
static const float kPictureGap = 7.0f;
static const float kPictureBottom = 8.0f;
static const float kPictureTitle = 12.5f;
static const float kPictureSummary = 11.5f;
// The badge of SetCornerAction(): 18 across, 4 from the top and the right.
static const float kCornerSide = 18.0f;
static const float kCornerInset = 4.0f;


static void
picture_fonts(BFont& title, BFont& summary)
{
	title = *be_bold_font;
	title.SetSize(kPictureTitle * unit());
	summary = *be_plain_font;
	summary.SetSize(kPictureSummary * unit());
}


static float
picture_height(const BBitmap* picture, float width)
{
	BRect bounds = picture->Bounds();
	float inner = std::max(1.0f, width - 2 * px(kPictureInset));
	return ceilf(inner * (bounds.Height() + 1) / (bounds.Width() + 1));
}


//! The delete badge: a red disc with a white cross.
static void
draw_corner_badge(BView* view, BRect badge, bool pressed, bool enabled,
	rgb_color backdrop)
{
	// the theme's colour for a failure, so the themes and Classic follow it
	rgb_color red = ui_color(B_FAILURE_COLOR);
	rgb_color white = make_color(255, 255, 255, 255);
	if (pressed)
		red = tint_color(red, B_DARKEN_1_TINT);
	if (!enabled) {
		red = mix_color(red, backdrop, 128);
		white = mix_color(white, backdrop, 128);
	}
	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetHighColor(red);
	view->FillEllipse(badge);
	view->SetHighColor(white);
	view->SetPenSize(std::max(1.5f, 1.8f * unit()));
	view->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	BPoint center((badge.left + badge.right + 1) / 2,
		(badge.top + badge.bottom + 1) / 2);
	float arm = 3.5f * unit();
	view->StrokeLine(BPoint(center.x - arm, center.y - arm),
		BPoint(center.x + arm, center.y + arm));
	view->StrokeLine(BPoint(center.x + arm, center.y - arm),
		BPoint(center.x - arm, center.y + arm));
	view->PopState();
}


// The two sizes of the mockup: a card with the radio marker (".opt": title
// 14, summary 12.5, padding 14 by 16) and one without (".dcard": title 13.5,
// summary 12, padding 12 by 14).
struct metrics {
	float	padY;
	float	padX;
	float	gap;
	float	titleSize;
	float	summarySize;
};


static metrics
metrics_for(bool marker)
{
	metrics m;
	if (marker) {
		m.padY = px(14);
		m.padX = px(16);
		m.gap = px(14);
		m.titleSize = 14.0f * unit();
		m.summarySize = 12.5f * unit();
	} else {
		m.padY = px(12);
		m.padX = px(14);
		m.gap = px(12);
		m.titleSize = 13.5f * unit();
		m.summarySize = 12.0f * unit();
	}
	return m;
}


BChoiceCard::BChoiceCard(const char* name, const char* title,
	const char* summary, BMessage* message)
	:
	BControl(name, title, message, B_WILL_DRAW | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE | B_FRAME_EVENTS
		| B_TRANSPARENT_BACKGROUND),
	fData(NULL)
{
	_Init();
	if (fData != NULL && summary != NULL)
		fData->summary = summary;
}


BChoiceCard::BChoiceCard(BMessage* archive)
	:
	BControl(archive),
	fData(NULL)
{
	_Init();
	if (fData == NULL || archive == NULL)
		return;
	const char* text = NULL;
	if (archive->FindString("r5:summary", &text) == B_OK)
		fData->summary = text;
	if (archive->FindString("r5:tag", &text) == B_OK)
		fData->tag = text;
	fData->marker = archive->GetBool("r5:marker", false);
	fData->iconAbove = archive->GetBool("r5:iconAbove", false);
	fData->dashed = archive->GetBool("r5:dashed", false);
	BSize beside;
	if (archive->FindSize("r5:beside", &beside) == B_OK)
		fData->beside = beside;
	fData->system = archive->GetFloat("r5:system", -1);
	fData->used = archive->GetFloat("r5:used", -1);
	// BControl does not archive its icon; the card keeps the plain one.
	BMessage iconArchive;
	if (archive->FindMessage("r5:icon", &iconArchive) == B_OK) {
		BBitmap* icon = dynamic_cast<BBitmap*>(
			BBitmap::Instantiate(&iconArchive));
		if (icon != NULL) {
			SetIcon(icon);
			delete icon;
		}
	}
	BMessage pictureArchive;
	if (archive->FindMessage("r5:picture", &pictureArchive) == B_OK) {
		fData->picture = dynamic_cast<BBitmap*>(
			BBitmap::Instantiate(&pictureArchive));
	}
	BMessage corner;
	if (archive->FindMessage("r5:corner", &corner) == B_OK)
		fData->corner = new(std::nothrow) BMessage(corner);
}


BChoiceCard::~BChoiceCard()
{
	delete fData;
}


void
BChoiceCard::_Init()
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	fData = new(std::nothrow) Data;
}


BArchivable*
BChoiceCard::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kChoiceCardClassName))
		return NULL;
	return new(std::nothrow) BChoiceCard(archive);
}


status_t
BChoiceCard::Archive(BMessage* archive, bool deep) const
{
	status_t status = BControl::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kChoiceCardClassName) != B_OK)
		status = archive->AddString("class", kChoiceCardClassName);
	if (status == B_OK && fData != NULL) {
		if (fData->summary.Length() > 0)
			status = archive->AddString("r5:summary", fData->summary);
		if (status == B_OK && fData->tag.Length() > 0)
			status = archive->AddString("r5:tag", fData->tag);
		if (status == B_OK)
			status = archive->AddBool("r5:marker", fData->marker);
		if (status == B_OK && fData->iconAbove)
			status = archive->AddBool("r5:iconAbove", true);
		if (status == B_OK && fData->dashed)
			status = archive->AddBool("r5:dashed", true);
		if (status == B_OK && fData->beside.width > 0)
			status = archive->AddSize("r5:beside", fData->beside);
		if (status == B_OK && fData->used >= 0) {
			status = archive->AddFloat("r5:system", fData->system);
			if (status == B_OK)
				status = archive->AddFloat("r5:used", fData->used);
		}
		const BBitmap* icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
		if (status == B_OK && deep && icon != NULL) {
			BMessage iconArchive;
			if (icon->Archive(&iconArchive) == B_OK)
				status = archive->AddMessage("r5:icon", &iconArchive);
		}
		if (status == B_OK && deep && fData->picture != NULL) {
			BMessage pictureArchive;
			if (fData->picture->Archive(&pictureArchive) == B_OK)
				status = archive->AddMessage("r5:picture", &pictureArchive);
		}
		if (status == B_OK && fData->corner != NULL)
			status = archive->AddMessage("r5:corner", fData->corner);
	}
	return status;
}


void
BChoiceCard::SetSummary(const char* summary)
{
	if (fData == NULL)
		return;
	fData->summary = summary != NULL ? summary : "";
	fData->wrapWidth = -1;
	InvalidateLayout();
	Invalidate();
}


const char*
BChoiceCard::Summary() const
{
	return fData != NULL ? fData->summary.String() : "";
}


status_t
BChoiceCard::SetIcon(const BBitmap* icon, uint32 flags)
{
	// As BButton: BControl keeps the icon and makes the gray one for a
	// card that is turned off.
	status_t status = BControl::SetIcon(icon,
		flags | B_CREATE_DISABLED_ICON_BITMAPS);
	if (fData != NULL)
		fData->wrapWidth = -1;
	InvalidateLayout();
	Invalidate();
	return status;
}


void
BChoiceCard::SetShowsMarker(bool marker)
{
	if (fData == NULL || fData->marker == marker)
		return;
	fData->marker = marker;
	fData->wrapWidth = -1;
	InvalidateLayout();
	Invalidate();
}


bool
BChoiceCard::ShowsMarker() const
{
	return fData != NULL && fData->marker;
}


void
BChoiceCard::SetIconAbove(bool above)
{
	if (fData == NULL || fData->iconAbove == above)
		return;
	fData->iconAbove = above;
	InvalidateLayout();
	Invalidate();
}


bool
BChoiceCard::IconAbove() const
{
	return fData != NULL && fData->iconAbove;
}


void
BChoiceCard::SetPicture(const BBitmap* picture)
{
	if (fData == NULL)
		return;
	delete fData->picture;
	fData->picture = NULL;
	if (picture != NULL && picture->IsValid()) {
		fData->picture = new(std::nothrow) BBitmap(*picture, (uint32)0);
		if (fData->picture != NULL && !fData->picture->IsValid()) {
			delete fData->picture;
			fData->picture = NULL;
		}
	}
	InvalidateLayout();
	Invalidate();
}


const BBitmap*
BChoiceCard::Picture() const
{
	return fData != NULL ? fData->picture : NULL;
}


void
BChoiceCard::SetCornerAction(BMessage* message)
{
	if (fData == NULL) {
		delete message;
		return;
	}
	if (message == fData->corner)
		return;
	delete fData->corner;
	fData->corner = message;
	fData->cornerPressed = false;
	Invalidate();
}


void
BChoiceCard::SetDashedBorder(bool dashed)
{
	if (fData == NULL || fData->dashed == dashed)
		return;
	fData->dashed = dashed;
	Invalidate();
}


bool
BChoiceCard::DashedBorder() const
{
	return fData != NULL && fData->dashed;
}


BMessage*
BChoiceCard::CornerAction() const
{
	return fData != NULL ? fData->corner : NULL;
}


BRect
BChoiceCard::CornerFrame() const
{
	if (fData == NULL || fData->corner == NULL)
		return BRect();
	BRect bounds = Bounds();
	float side = px(kCornerSide);
	float inset = px(kCornerInset);
	return BRect(bounds.right - inset - side + 1, bounds.top + inset,
		bounds.right - inset, bounds.top + inset + side - 1);
}


void
BChoiceCard::SetTag(const char* tag)
{
	if (fData == NULL)
		return;
	fData->tag = tag != NULL ? tag : "";
	Invalidate();
}


const char*
BChoiceCard::Tag() const
{
	return fData != NULL ? fData->tag.String() : "";
}


void
BChoiceCard::SetUsage(float systemFraction, float usedFraction)
{
	if (fData == NULL)
		return;
	if (systemFraction < 0)
		systemFraction = 0;
	if (usedFraction < 0)
		usedFraction = 0;
	if (systemFraction > 1)
		systemFraction = 1;
	if (systemFraction + usedFraction > 1)
		usedFraction = 1 - systemFraction;
	bool hadBar = fData->used >= 0;
	fData->system = systemFraction;
	fData->used = usedFraction;
	if (!hadBar)
		InvalidateLayout();
	Invalidate();
}


void
BChoiceCard::ClearUsage()
{
	if (fData == NULL || fData->used < 0)
		return;
	fData->system = -1;
	fData->used = -1;
	InvalidateLayout();
	Invalidate();
}


void
BChoiceCard::SetValue(int32 value)
{
	if (value != B_CONTROL_OFF)
		value = B_CONTROL_ON;
	if (value == Value())
		return;
	BControl::SetValue(value);
	Invalidate();
	if (value == B_CONTROL_OFF || Parent() == NULL)
		return;

	// One chosen per group, as BRadioButton: the cards of one parent.
	BView* sibling = Parent()->ChildAt(0);
	while (sibling != NULL) {
		BChoiceCard* card = dynamic_cast<BChoiceCard*>(sibling);
		if (card != NULL && card != this && card->Value() != B_CONTROL_OFF)
			card->SetValue(B_CONTROL_OFF);
		sibling = sibling->NextSibling();
	}
}


void
BChoiceCard::SetLabel(const char* label)
{
	BControl::SetLabel(label);
	InvalidateLayout();
	Invalidate();
}


void
BChoiceCard::SetEnabled(bool enabled)
{
	if (enabled == IsEnabled())
		return;
	BControl::SetEnabled(enabled);
	if (!enabled && fData != NULL) {
		fData->hover = false;
		fData->pressed = false;
	}
	Invalidate();
}


void
BChoiceCard::_Choose()
{
	if (!IsEnabled())
		return;
	bool changed = Value() == B_CONTROL_OFF;
	SetValue(B_CONTROL_ON);
	if (changed)
		Invoke();
}


// SetIconAbove() with a summary (8 Dec 2026, the recovery app's r2): the
// title's lines (a "\n" in the label breaks it) and the summary wrapped to
// the card, both centred under the icon.
static void
icon_above_title_lines(const char* label, BStringList& lines)
{
	lines.MakeEmpty();
	BString text(label != NULL ? label : "");
	text.Split("\n", false, lines);
	if (lines.IsEmpty())
		lines.Add("");
	while (lines.CountStrings() > 2)
		lines.Remove(lines.CountStrings() - 1);
}


float
BChoiceCard::_HeightFor(float width)
{
	if (fData == NULL)
		return px(40);
	if (fData->beside.width > 0 && fData->beside.height > 0) {
		// SetPictureBeside(): as high as BCardStrip's card, its picture or
		// its two lines of text, 5 strip units above and below.
		float u = r5ui_strip_unit();
		font_height bold;
		be_bold_font->GetHeight(&bold);
		font_height small;
		r5ui_strip_small_font().GetHeight(&small);
		float text = ceilf(bold.ascent + bold.descent) + roundf(3 * u)
			+ ceilf(small.ascent + small.descent);
		return std::max(fData->beside.height, text) + 2 * roundf(5 * u);
	}
	if (fData->picture != NULL) {
		// SetPicture(): the picture, then one line of title and one of
		// summary.
		BFont title;
		BFont summary;
		picture_fonts(title, summary);
		font_height titleHeight;
		title.GetHeight(&titleHeight);
		font_height summaryHeight;
		summary.GetHeight(&summaryHeight);
		float height = px(kPictureInset) + picture_height(fData->picture, width)
			+ px(kPictureGap) + ceilf(titleHeight.ascent + titleHeight.descent);
		if (!fData->summary.IsEmpty())
			height += ceilf(summaryHeight.ascent + summaryHeight.descent);
		return ceilf(height + px(kPictureBottom));
	}
	metrics m = metrics_for(fData->marker);
	if (fData->iconAbove) {
		// The marker's row, the icon, 20 pixels, the title; with a summary
		// 6 pixels and its lines.
		const BBitmap* icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
		float iconHeight = icon != NULL ? icon->Bounds().Height() + 1 : 0;
		BFont title(be_bold_font);
		title.SetSize(kIconAboveTitle * unit());
		font_height titleHeight;
		title.GetHeight(&titleHeight);
		BStringList titleLines;
		icon_above_title_lines(Label(), titleLines);
		float height = 2 * m.padY + px(18) + iconHeight + px(20)
			+ ceilf(titleHeight.ascent + titleHeight.descent)
				* titleLines.CountStrings();
		float textWidth = std::max(20.0f, width - 2 * m.padX);
		BFont summary(be_plain_font);
		summary.SetSize(m.summarySize);
		if (fData->wrapWidth != textWidth) {
			// Without a summary the card is as before (the welcome screen).
			fData->lineCount = fData->summary.IsEmpty() ? 0
				: r5ui_wrap_text(fData->summary.String(), summary, textWidth,
					fData->lines, kMaxSummaryLines);
			fData->wrapWidth = textWidth;
		}
		if (fData->lineCount > 0) {
			height += px(6) + ceilf(m.summarySize * 1.4f)
				* fData->lineCount;
		}
		return ceilf(height);
	}
	float textLeft = m.padX;
	if (fData->marker)
		textLeft += px(16) + m.gap;
	else if (IconBitmap(B_INACTIVE_ICON_BITMAP) != NULL)
		textLeft += px(40) + m.gap;
	float textWidth = width - textLeft - m.padX;

	BFont summary(be_plain_font);
	summary.SetSize(m.summarySize);
	if (fData->wrapWidth != textWidth) {
		fData->lineCount = r5ui_wrap_text(fData->summary.String(), summary,
			std::max(textWidth, 20.0f), fData->lines, kMaxSummaryLines);
		fData->wrapWidth = textWidth;
	}

	BFont title(be_bold_font);
	title.SetSize(m.titleSize);
	font_height titleHeight;
	title.GetHeight(&titleHeight);
	font_height summaryHeight;
	summary.GetHeight(&summaryHeight);
	// line-height 1.45 for the summary, as the mockup's ".opt p" and ".s".
	float line = ceilf(m.summarySize * (fData->marker ? 1.45f : 1.4f));
	float height = ceilf(titleHeight.ascent + titleHeight.descent);
	if (fData->lineCount > 0)
		height += px(fData->marker ? 3 : 2) + line * fData->lineCount;
	if (fData->used >= 0)
		height += px(6) + px(8);
	height += 2 * m.padY;
	if (!fData->marker && IconBitmap(B_INACTIVE_ICON_BITMAP) != NULL)
		height = std::max(height, px(40) + 2 * m.padY);
	return ceilf(height);
}


void
BChoiceCard::Draw(BRect updateRect)
{
	if (fData == NULL)
		return;
	BRect bounds = Bounds();
	if (fData->beside.width > 0 && fData->beside.height > 0) {
		// SetPictureBeside(): the card of BCardStrip, by its routine.
		bool chosen = Value() == B_CONTROL_ON;
		bool focused = IsFocus()
			|| (Parent() != NULL && Parent()->IsFocus());
		rgb_color base = r5ui_draw_strip_card_face(this, bounds, chosen,
			focused);
		r5ui_draw_strip_card_content(this, bounds, base, fData->picture,
			fData->beside, Label(), fData->summary.String());
		return;
	}
	_HeightFor(bounds.Width() + 1);
	metrics m = metrics_for(fData->marker);
	float u = unit();

	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color backdrop = r5ui_card_backdrop(this);
	rgb_color base = r5ui_card_face();
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color second = mix_color(base, text, 165);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	rgb_color border = tint_color(panel, B_DARKEN_2_TINT);
	bool enabled = IsEnabled();
	bool chosen = Value() == B_CONTROL_ON;
	bool focused = IsFocus() && Window() != NULL && Window()->IsActive();

	if (!enabled) {
		// The mockup's opacity .5 on the gray card.
		base = mix_color(base, backdrop, 128);
		text = mix_color(text, backdrop, 128);
		second = mix_color(second, backdrop, 128);
		border = mix_color(border, backdrop, 128);
	} else if (fData->pressed)
		base = mix_color(base, accent, 20);
	else if (fData->hover && !chosen)
		base = mix_color(base, accent, 8);

	float radius = r5ui_modern_controls() ? px(8) : 0.0f;
	SetDrawingMode(B_OP_COPY);
	// The corners outside the round card show the parent, glass too
	// (B_TRANSPARENT_BACKGROUND); no fill of the parent's colour.
	// The line is a filled ring, so its arcs match the sides.
	if (enabled && chosen) {
		// The mockup's selection: a 1 px border and a 1 px ring.
		r5ui_fill_framed(this, bounds, radius, accent, base, 2);
	} else if (fData->dashed) {
		r5ui_fill_round_rect(this, bounds, radius, base);
		SetHighColor(border);
		r5ui_stroke_dashed_round(this, bounds, radius);
	} else
		r5ui_fill_framed(this, bounds, radius, border, base);
	// The keyboard focus has a ring of its own inside the card, so a card
	// that only has the focus does not look chosen (#5810).
	if (enabled && focused)
		r5ui_draw_card_focus(this, bounds, radius, base);

	if (fData->picture != NULL) {
		// SetPicture(): the picture across the top, scaled to the card's
		// width; the title and the summary left under it, one line each.
		float inset = px(kPictureInset);
		float pictureHeight = picture_height(fData->picture,
			bounds.Width() + 1);
		BRect dest(bounds.left + inset, bounds.top + inset,
			bounds.right - inset, bounds.top + inset + pictureHeight - 1);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(fData->picture, fData->picture->Bounds(), dest,
			B_FILTER_BITMAP_BILINEAR);
		if (!enabled) {
			// at half strength, as the rest of a card that is turned off
			rgb_color veil = base;
			veil.alpha = 128;
			SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
			SetHighColor(veil);
			FillRect(dest);
		}

		BFont title;
		BFont summary;
		picture_fonts(title, summary);
		font_height titleHeight;
		title.GetHeight(&titleHeight);
		font_height summaryHeight;
		summary.GetHeight(&summaryHeight);
		float textWidth = std::max(0.0f, dest.Width() + 1);
		SetDrawingMode(B_OP_OVER);
		SetLowColor(base);
		float y = dest.bottom + 1 + px(kPictureGap) + ceilf(titleHeight.ascent);
		BString label(Label() != NULL ? Label() : "");
		title.TruncateString(&label, B_TRUNCATE_END, textWidth);
		SetFont(&title);
		SetHighColor(text);
		DrawString(label.String(), BPoint(dest.left, y));
		if (!fData->summary.IsEmpty()) {
			BString line(fData->summary);
			line.ReplaceAll('\n', ' ');
			summary.TruncateString(&line, B_TRUNCATE_END, textWidth);
			y += ceilf(titleHeight.descent) + ceilf(summaryHeight.ascent);
			SetFont(&summary);
			SetHighColor(second);
			DrawString(line.String(), BPoint(dest.left, y));
		}
		SetDrawingMode(B_OP_COPY);
		SetFont(be_plain_font);
		if (fData->corner != NULL) {
			draw_corner_badge(this, CornerFrame(), fData->cornerPressed,
				enabled, backdrop);
		}
		return;
	}

	if (fData->iconAbove) {
		// SetIconAbove(): the marker in its corner, then the icon and the
		// title as one block in the middle of the card.
		if (fData->marker) {
			BRect radio(m.padX, m.padY + px(2), m.padX + px(16) - 1,
				m.padY + px(2) + px(16) - 1);
			uint32 flags = 0;
			if (chosen)
				flags |= BControlLook::B_ACTIVATED;
			if (!enabled)
				flags |= BControlLook::B_DISABLED;
			be_control_look->DrawRadioButton(this, radio, updateRect, base,
				flags);
		}
		const BBitmap* icon = IconBitmap(B_INACTIVE_ICON_BITMAP
			| (enabled ? 0 : B_DISABLED_ICON_BITMAP));
		if (icon == NULL)
			icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
		float iconWidth = icon != NULL ? icon->Bounds().Width() + 1 : 0;
		float iconHeight = icon != NULL ? icon->Bounds().Height() + 1 : 0;
		BFont title(be_bold_font);
		title.SetSize(kIconAboveTitle * u);
		font_height titleHeight;
		title.GetHeight(&titleHeight);
		BStringList titleLines;
		icon_above_title_lines(Label(), titleLines);
		float titleLine = ceilf(titleHeight.ascent + titleHeight.descent);
		BFont summary(be_plain_font);
		summary.SetSize(m.summarySize);
		font_height summaryHeight;
		summary.GetHeight(&summaryHeight);
		float summaryLine = ceilf(m.summarySize * 1.4f);
		float gap = icon != NULL ? px(20) : 0;
		float block = iconHeight + gap
			+ titleLine * titleLines.CountStrings();
		if (fData->lineCount > 0)
			block += px(6) + summaryLine * fData->lineCount;
		float top = floorf((bounds.Height() + 1 - block) / 2);
		if (icon != NULL) {
			float left = floorf((bounds.Width() + 1 - iconWidth) / 2);
			BRect dest(left, top, left + iconWidth - 1, top + iconHeight - 1);
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			r5_draw_bitmap_1to1(this, icon, dest);
		}
		SetDrawingMode(B_OP_OVER);
		SetLowColor(base);
		SetHighColor(text);
		SetFont(&title);
		float y = top + iconHeight + gap;
		for (int32 i = 0; i < titleLines.CountStrings(); i++) {
			BString label(titleLines.StringAt(i));
			title.TruncateString(&label, B_TRUNCATE_END,
				std::max(0.0f, bounds.Width() + 1 - 2 * m.padX));
			DrawString(label.String(), BPoint(
				floorf((bounds.Width() + 1
					- title.StringWidth(label.String())) / 2),
				y + ceilf(titleHeight.ascent)));
			y += titleLine;
		}
		if (fData->lineCount > 0) {
			y += px(6);
			SetFont(&summary);
			SetHighColor(second);
			for (int32 i = 0; i < fData->lineCount; i++) {
				const char* lineText = fData->lines[i].String();
				float baseline = y + floorf((summaryLine
					- (summaryHeight.ascent + summaryHeight.descent)) / 2)
					+ ceilf(summaryHeight.ascent);
				DrawString(lineText, BPoint(floorf((bounds.Width() + 1
					- summary.StringWidth(lineText)) / 2), baseline));
				y += summaryLine;
			}
		}
		SetDrawingMode(B_OP_COPY);
		SetFont(be_plain_font);
		if (fData->corner != NULL) {
			draw_corner_badge(this, CornerFrame(), fData->cornerPressed,
				enabled, backdrop);
		}
		return;
	}

	float x = m.padX;
	if (fData->marker) {
		BRect radio(x, m.padY + px(2), x + px(16) - 1,
			m.padY + px(2) + px(16) - 1);
		uint32 flags = 0;
		if (chosen)
			flags |= BControlLook::B_ACTIVATED;
		if (!enabled)
			flags |= BControlLook::B_DISABLED;
		be_control_look->DrawRadioButton(this, radio, updateRect, base,
			flags);
		x += px(16) + m.gap;
	} else if (IconBitmap(B_INACTIVE_ICON_BITMAP) != NULL) {
		const BBitmap* icon = IconBitmap(B_INACTIVE_ICON_BITMAP
			| (enabled ? 0 : B_DISABLED_ICON_BITMAP));
		if (icon == NULL)
			icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
		float iconTop = floorf((bounds.Height() - px(40)) / 2);
		BRect dest(x, iconTop, x + px(40) - 1, iconTop + px(40) - 1);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		r5_draw_bitmap_1to1(this, icon, dest);
		SetDrawingMode(B_OP_COPY);
		x += px(40) + m.gap;
	}

	BFont title(be_bold_font);
	title.SetSize(m.titleSize);
	font_height titleHeight;
	title.GetHeight(&titleHeight);
	BFont summary(be_plain_font);
	summary.SetSize(m.summarySize);
	font_height summaryHeight;
	summary.GetHeight(&summaryHeight);
	float line = ceilf(m.summarySize * (fData->marker ? 1.45f : 1.4f));

	float contentHeight = ceilf(titleHeight.ascent + titleHeight.descent);
	if (fData->lineCount > 0)
		contentHeight += px(fData->marker ? 3 : 2) + line * fData->lineCount;
	if (fData->used >= 0)
		contentHeight += px(6) + px(8);
	float top = m.padY;
	if (!fData->marker)
		top = floorf((bounds.Height() - contentHeight) / 2);

	SetLowColor(base);
	SetDrawingMode(B_OP_OVER);
	SetFont(&title);
	SetHighColor(text);
	float y = top + ceilf(titleHeight.ascent);
	// The title and the tag stay inside the card: what does not fit is
	// cut with an ellipsis, the title first, then the tag.
	float textWidth = std::max(0.0f, bounds.right - m.padX - x + 1);
	BString label(Label() != NULL ? Label() : "");
	BFont tagFont(be_bold_font);
	tagFont.SetSize(11.0f * u);
	BString tagText(fData->tag);
	float tagSpace = 0;
	if (tagText.Length() > 0) {
		float tagMax = std::max(0.0f, textWidth - px(8) - px(16));
		tagFont.TruncateString(&tagText, B_TRUNCATE_END, tagMax);
		tagSpace = px(8) + tagFont.StringWidth(tagText.String()) + px(16);
	}
	title.TruncateString(&label, B_TRUNCATE_END,
		std::max(0.0f, textWidth - tagSpace));
	DrawString(label.String(), BPoint(x, y));

	if (tagText.Length() > 0) {
		// The mockup's ".soon": 8 px after the title, 1 by 8 px padding,
		// bold 11, #e3e9f1 behind #475569.
		font_height tagHeight;
		tagFont.GetHeight(&tagHeight);
		float left = x + title.StringWidth(label.String()) + px(8);
		float tagWidth = tagFont.StringWidth(tagText.String()) + px(16);
		float tagTall = ceilf(tagHeight.ascent + tagHeight.descent) + px(2);
		BRect tag(left, y - ceilf(titleHeight.ascent) + floorf(
				(ceilf(titleHeight.ascent + titleHeight.descent) - tagTall) / 2),
			left + tagWidth - 1, 0);
		tag.bottom = tag.top + tagTall - 1;
		rgb_color tagFill = mix_color(base, tint_color(panel,
			B_DARKEN_1_TINT), 200);
		r5ui_draw_tag(this, tag, tagText.String(), tagFont, px(8),
			tagFill, second, r5ui_modern_controls());
	}

	y += ceilf(titleHeight.descent);
	SetFont(&summary);
	SetHighColor(second);
	if (fData->lineCount > 0)
		y += px(fData->marker ? 3 : 2);
	for (int32 i = 0; i < fData->lineCount; i++) {
		float baseline = y + floorf((line - (summaryHeight.ascent
			+ summaryHeight.descent)) / 2) + ceilf(summaryHeight.ascent);
		DrawString(fData->lines[i].String(), BPoint(x, baseline));
		y += line;
	}

	if (fData->used >= 0) {
		// The mockup's ".dbar": 8 px high, 6 px under the text; gray for
		// the system part, blue for the rest.
		y += px(6);
		BRect bar(x, y, bounds.right - m.padX, y + px(8) - 1);
		rgb_color track = mix_color(base, tint_color(panel, B_DARKEN_1_TINT),
			200);
		rgb_color systemColor = mix_color(text, base, 150);
		rgb_color usedColor = mix_color(accent, base, 122);
		if (!enabled) {
			track = mix_color(track, backdrop, 128);
			systemColor = mix_color(systemColor, backdrop, 128);
			usedColor = mix_color(usedColor, backdrop, 128);
		}
		SetDrawingMode(B_OP_COPY);
		SetHighColor(track);
		FillRect(bar);
		// Rounded parts never reach past bar.right.
		float width = bar.Width() + 1;
		float systemWidth = std::min(width,
			std::max(0.0f, roundf(width * fData->system)));
		float usedWidth = std::min(width - systemWidth,
			std::max(0.0f, roundf(width * fData->used)));
		if (systemWidth > 0) {
			SetHighColor(systemColor);
			FillRect(BRect(bar.left, bar.top, bar.left + systemWidth - 1,
				bar.bottom));
		}
		if (usedWidth > 0) {
			SetHighColor(usedColor);
			FillRect(BRect(bar.left + systemWidth, bar.top,
				bar.left + systemWidth + usedWidth - 1, bar.bottom));
		}
	}

	SetDrawingMode(B_OP_COPY);
	SetFont(be_plain_font);
	if (fData->corner != NULL) {
		draw_corner_badge(this, CornerFrame(), fData->cornerPressed, enabled,
			backdrop);
	}
}


void
BChoiceCard::MouseDown(BPoint where)
{
	if (!IsEnabled() || fData == NULL || !Bounds().Contains(where))
		return;
	if (!IsFocus())
		MakeFocus(true);
	if (fData->corner != NULL && CornerFrame().Contains(where)) {
		// the badge: its own action, not the choice
		fData->cornerPressed = true;
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
		Invalidate(CornerFrame());
		return;
	}
	fData->pressed = true;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
	Invalidate();
}


void
BChoiceCard::MouseUp(BPoint where)
{
	if (fData != NULL && fData->cornerPressed) {
		fData->cornerPressed = false;
		Invalidate();
		if (fData->corner != NULL && IsEnabled()
			&& CornerFrame().Contains(where))
			Invoke(fData->corner);
		return;
	}
	if (fData == NULL || !fData->pressed)
		return;
	fData->pressed = false;
	Invalidate();
	if (Bounds().Contains(where))
		_Choose();
}


void
BChoiceCard::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (fData == NULL)
		return;
	bool hover = IsEnabled() && (transit == B_ENTERED_VIEW
		|| transit == B_INSIDE_VIEW);
	if (hover != fData->hover) {
		fData->hover = hover;
		Invalidate();
	}
	BControl::MouseMoved(where, transit, dragMessage);
}


void
BChoiceCard::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1 && (bytes[0] == B_SPACE || bytes[0] == B_ENTER)) {
		_Choose();
		return;
	}
	if (numBytes == 1 && bytes[0] == B_DELETE && fData != NULL
		&& fData->corner != NULL && IsEnabled()) {
		Invoke(fData->corner);
		return;
	}
	BControl::KeyDown(bytes, numBytes);
}


void
BChoiceCard::MakeFocus(bool focus)
{
	BControl::MakeFocus(focus);
	Invalidate();
}


void
BChoiceCard::AttachedToWindow()
{
	BControl::AttachedToWindow();
	SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
	SetViewColor(B_TRANSPARENT_COLOR);
}


void
BChoiceCard::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_COLORS_UPDATED:
			Invalidate();
			break;
		case B_FONTS_UPDATED:
			// The text is wrapped again at the new size.
			if (fData != NULL)
				fData->wrapWidth = -1;
			InvalidateLayout();
			Invalidate();
			break;
	}
	BControl::MessageReceived(message);
}


void
BChoiceCard::FrameResized(float width, float height)
{
	BControl::FrameResized(width, height);
	Invalidate();
}


void
BChoiceCard::GetPreferredSize(float* width, float* height)
{
	// A picture card is one of a grid (the Theme page has five in a row).
	float w = fData != NULL && fData->picture != NULL ? px(146) : px(320);
	// A card beside its picture is as wide as BCardStrip's card.
	if (fData != NULL && fData->beside.width > 0)
		w = roundf(182 * r5ui_strip_unit());
	if (width != NULL)
		*width = w;
	if (height != NULL)
		*height = _HeightFor(w);
}


BSize
BChoiceCard::MinSize()
{
	// The height is the least the card can have at any width: its text on
	// as few lines as it takes. The layout raises it to the height for
	// the real width (GetHeightForWidth()). Haiku's SimpleLayouter keeps
	// the larger of the two as the row's height, so each row was as high
	// as the card at 200 pixels, and BLayoutItem::AlignInFrame() centred
	// the card, at the height for its real width, in that taller row: a
	// gray gap between the cards (Installer, 7 Dec 2026).
	if (fData != NULL && fData->picture != NULL) {
		// The picture grows with the width: the least height is the one
		// at the least width.
		return BLayoutUtils::ComposeSize(ExplicitMinSize(),
			BSize(px(90), _HeightFor(px(90))));
	}
	float height = _HeightFor(kWidestText);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(px(200), height));
}


BSize
BChoiceCard::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
}


BSize
BChoiceCard::PreferredSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(width, height));
}


bool
BChoiceCard::HasHeightForWidth()
{
	return true;
}


void
BChoiceCard::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	float height = _HeightFor(width + 1);
	// The explicit heights win here too, as in MinSize() and MaxSize()
	// (BLayoutUtils::ComposeSize()): Haiku's layouter takes the height for
	// the width over MinSize(), so a row of cards with one explicit height
	// (the welcome screen, the recovery app) came out as high as each
	// card's text, uneven and lower than asked (8 Dec 2026).
	float minHeight = height;
	float maxHeight = height;
	BSize explicitMin = ExplicitMinSize();
	BSize explicitMax = ExplicitMaxSize();
	if (explicitMin.height != B_SIZE_UNSET)
		minHeight = explicitMin.height;
	if (explicitMax.height != B_SIZE_UNSET)
		maxHeight = std::max(minHeight, explicitMax.height);
	else
		maxHeight = std::max(minHeight, height);
	float preferredHeight = std::min(std::max(height, minHeight), maxHeight);
	if (min != NULL)
		*min = minHeight;
	if (max != NULL)
		*max = maxHeight;
	if (preferred != NULL)
		*preferred = preferredHeight;
}


void
BChoiceCard::SetPictureBeside(BSize pictureSize)
{
	if (fData == NULL)
		return;
	fData->beside = pictureSize;
	InvalidateLayout();
	Invalidate();
}


BSize
BChoiceCard::PictureBeside() const
{
	return fData != NULL ? fData->beside : BSize(0, 0);
}


void BChoiceCard::_ReservedChoiceCard1() {}
void BChoiceCard::_ReservedChoiceCard2() {}
void BChoiceCard::_ReservedChoiceCard3() {}
void BChoiceCard::_ReservedChoiceCard4() {}


}	// namespace BAppearanceKit
