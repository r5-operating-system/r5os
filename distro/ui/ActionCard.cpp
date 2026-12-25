/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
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


#include "ActionCard.h"

#include "CardDrawing.h"
#include "R5ModernStyle.h"
#include "Themes.h"
#include "R5UI.h"

#include <Bitmap.h>
#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Picture.h>
#include <Region.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <vector>
#include <stdio.h>


namespace BAppearanceKit {


static float
unit()
{
	return be_plain_font->Size() / 13.0f;
}


struct BActionCard::Data {
	BBitmap*	picture;
	bool		faintTags;
	bool		pictureArea;
	BString		titleNote;
	std::vector<rgb_color>
				tagDots;
		// one per tag; alpha 0 draws the tag as the card says

	Data()
		:
		picture(NULL),
		faintTags(false),
		pictureArea(false)
	{
	}

	~Data()
	{
		delete picture;
	}
};


// SetPicture() (21 Dec 2026; the store's mockup, round 3): the picture
// fills the top of the card inside the border, 128 high, with a line under
// it; the icon under it is 32, the text 10 beside it, 9 under the line.
static const float kPictureHeight = 128.0f;
static const float kPictureIcon = 32.0f;


//! The picture's place: inside the border, across the top.
static BRect
picture_frame(BRect bounds)
{
	return BRect(bounds.left + 1, bounds.top + 1, bounds.right - 1,
		bounds.top + roundf(unit() * kPictureHeight));
}


//! The top of the text under the picture.
static float
picture_text_top()
{
	float u = unit();
	return 1 + roundf(u * kPictureHeight) + 1 + roundf(u * 9.0f);
}


/*!	The part of \a picture that fills \a frame keeping its shape: as wide
	or as high as it fits, cut at the sides or the bottom, from the top.
*/
static BRect
cover_source(const BBitmap* picture, BRect frame)
{
	BRect bounds = picture->Bounds();
	float width = bounds.Width() + 1;
	float height = bounds.Height() + 1;
	float scale = std::max((frame.Width() + 1) / width,
		(frame.Height() + 1) / height);
	float sourceWidth = std::min(width, (frame.Width() + 1) / scale);
	float sourceHeight = std::min(height, (frame.Height() + 1) / scale);
	float left = bounds.left + floorf((width - sourceWidth) / 2);
	return BRect(left, bounds.top, left + sourceWidth - 1,
		bounds.top + sourceHeight - 1);
}


static const char* kActionClassName = "BAppearanceKit::BActionCard";


BActionCard::BActionCard(const char* name, BMessage* message)
	:
	BCard(name, B_CARD_DOCUMENT),
	BInvoker(message, NULL),
	fIcon(NULL),
	fTagMessage(NULL),
	fTagColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR)),
	fHover(false),
	fPressed(false),
	fHighlighted(false),
	fPressedTag(-1),
	fData(NULL)
{
	_Init();
}


BActionCard::BActionCard(BMessage* archive)
	:
	BCard(archive),
	BInvoker(),
	fIcon(NULL),
	fTagMessage(NULL),
	fTagColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR)),
	fHover(false),
	fPressed(false),
	fHighlighted(false),
	fPressedTag(-1),
	fData(NULL)
{
	_Init();
	if (archive != NULL) {
		const char* text = NULL;
		if (archive->FindString("r5:title", &text) == B_OK)
			fTitle = text;
		if (archive->FindString("r5:summary", &text) == B_OK)
			fSummary = text;
		BMessage icon;
		if (archive->FindMessage("r5:icon", &icon) == B_OK)
			fIcon = dynamic_cast<BBitmap*>(BBitmap::Instantiate(&icon));
		BMessage invoke;
		if (archive->FindMessage("r5:invoke", &invoke) == B_OK)
			SetMessage(new BMessage(invoke));
		BMessage tag;
		if (archive->FindMessage("r5:tag", &tag) == B_OK)
			fTagMessage = new BMessage(tag);
		rgb_color color;
		if (archive->FindColor("r5:tagcolor", &color) == B_OK)
			fTagColor = color;
		const char* label = NULL;
		for (int32 i = 0; archive->FindString("r5:tags", i, &label) == B_OK; i++)
			fTags.AddItem(new BString(label));
		if (fData != NULL) {
			BMessage picture;
			if (archive->FindMessage("r5:picture", &picture) == B_OK)
				fData->picture = dynamic_cast<BBitmap*>(BBitmap::Instantiate(&picture));
			fData->faintTags = archive->GetBool("r5:faint", false);
		}
	}
}


BActionCard::~BActionCard()
{
	RemoveAllTags();
	delete fIcon;
	delete fTagMessage;
	delete fData;
}


BArchivable*
BActionCard::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kActionClassName))
		return NULL;
	return new BActionCard(archive);
}


status_t
BActionCard::Archive(BMessage* archive, bool deep) const
{
	status_t status = BCard::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kActionClassName) != B_OK)
		status = archive->AddString("class", kActionClassName);
	if (status == B_OK)
		status = archive->AddString("r5:title", fTitle);
	if (status == B_OK)
		status = archive->AddString("r5:summary", fSummary);
	if (status == B_OK)
		status = archive->AddColor("r5:tagcolor", fTagColor);
	if (status == B_OK && Message() != NULL)
		status = archive->AddMessage("r5:invoke", Message());
	if (status == B_OK && fTagMessage != NULL)
		status = archive->AddMessage("r5:tag", fTagMessage);
	for (int32 i = 0; status == B_OK && i < fTags.CountItems(); i++) {
		BString* label = (BString*)fTags.ItemAt(i);
		status = archive->AddString("r5:tags", label->String());
	}
	if (status == B_OK && fIcon != NULL) {
		BMessage icon;
		if (fIcon->Archive(&icon) == B_OK)
			status = archive->AddMessage("r5:icon", &icon);
	}
	if (status == B_OK && fData != NULL && fData->picture != NULL) {
		BMessage picture;
		if (fData->picture->Archive(&picture) == B_OK)
			status = archive->AddMessage("r5:picture", &picture);
	}
	if (status == B_OK && fData != NULL && fData->faintTags)
		status = archive->AddBool("r5:faint", true);
	return status;
}


void
BActionCard::Draw(BRect updateRect)
{
	(void)updateRect;
	_Layout(Bounds().Width());
	uint32 flags = 0;
	if (fHover || fHighlighted)
		flags |= BControlLook::B_HOVER;
	if (fPressed)
		flags |= BControlLook::B_ACTIVATED;
	if (IsFocus())
		flags |= BControlLook::B_FOCUSED;
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color base = r5ui_card_face();
	// The mockup's hover is #f5f9ff with a #0084ff border and a soft blue
	// ring: the selection blue of the list, B_STATUS_BAR_COLOR.
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	if ((flags & BControlLook::B_ACTIVATED) != 0)
		base = mix_color(base, accent, 26);
	else if ((flags & BControlLook::B_HOVER) != 0)
		base = mix_color(base, accent, 10);
	SetLowColor(base);
	// The corners show the parent (BCard's B_TRANSPARENT_BACKGROUND).
	float radius = theme_corner_radius(B_THEME_CORNER_CARD);
	rgb_color border = tint_color(panel, B_DARKEN_2_TINT);
	if ((flags & BControlLook::B_HOVER) != 0)
		border = accent;
	if (fHighlighted && !fPressed) {
		// the chosen card (the store's category): the accent's tint
		base = mix_color(r5ui_card_face(), accent, 23);
		SetLowColor(base);
	}
	// The border and the ring are filled, so their arcs match the sides.
	if ((flags & (BControlLook::B_HOVER | BControlLook::B_ACTIVATED)) != 0) {
		r5ui_fill_round_rect(this, Bounds(), radius, border);
		r5ui_fill_framed(this, Bounds().InsetByCopy(1, 1),
			std::max(radius - 1, 0.0f), mix_color(base, accent, 70), base);
	} else
		r5ui_fill_framed(this, Bounds(), radius, border, base);
	// The keyboard focus: the ring inside the card, as BChoiceCard (#5810).
	bool focused = (flags & BControlLook::B_FOCUSED) != 0;
	BRect focusInside;
	if (focused)
		focusInside = r5ui_draw_card_focus(this, Bounds(), radius, base);

	// Padding is u*10 by u*14. The icon is roundf(u*44), then a gap of u*12.
	float u = unit();
	float padX = u * 14.0f;
	float padY = u * 10.0f;
	float iconSide = roundf(u * 44.0f);
	float textLeft = padX + iconSide + u * 12.0f;
	float titleSize = 15.0f;
	float bodySize = 12.0f;
	const BBitmap* picture = fData != NULL ? fData->picture : NULL;
	bool pictureArea = picture != NULL || (fData != NULL && fData->pictureArea);
	if (pictureArea) {
		// SetPicture(): the picture across the top, then the icon, the
		// title, one line and the tags beside it.
		BRect bounds = Bounds();
		BRect frame = picture_frame(bounds);
		// With the focus the picture keeps its place and size, and is cut
		// off inside the ring.
		BRect shown = focused ? frame & focusInside : frame;
		float shownRadius = focused ? r5ui_card_focus_radius(radius)
			: radius - 1;
		PushState();
		if (shownRadius > 0) {
			// R5 Modern: the top corners follow the card's
			BPicture clip;
			BeginPicture(&clip);
			SetHighColor(0, 0, 0, 255);
			FillRoundRect(BRect(shown.left, shown.top, shown.right,
				shown.bottom + radius), shownRadius, shownRadius);
			EndPicture();
			ClipToPicture(&clip);
		} else if (focused) {
			BRegion visible(shown);
			ConstrainClippingRegion(&visible);
		}
		// a quiet face while the picture loads
		SetHighColor(mix_color(base, ui_color(B_STATUS_BAR_COLOR), 45));
		FillRect(frame);
		if (picture != NULL) {
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmap(picture, cover_source(picture, frame), frame,
				B_FILTER_BITMAP_BILINEAR);
		}
		PopState();
		SetHighColor(tint_color(panel, B_DARKEN_2_TINT));
		StrokeLine(BPoint(shown.left, frame.bottom + 1),
			BPoint(shown.right, frame.bottom + 1));
		SetDrawingMode(B_OP_OVER);
		padX = u * 10.0f;
		padY = picture_text_top();
		iconSide = roundf(u * kPictureIcon);
		textLeft = padX + (fIcon != NULL ? iconSide + u * 10.0f : 0);
		titleSize = 13.0f;
		bodySize = 11.5f;
	}
	if (fIcon != NULL) {
		BRect dest(padX, padY, padX + iconSide - 1.0f, padY + iconSide - 1.0f);
		r5_draw_bitmap_1to1(this, fIcon, dest);
	}
	BFont titleFont(be_bold_font);
	titleFont.SetSize(u * titleSize);
	SetFont(&titleFont);
	font_height titleHeight;
	titleFont.GetHeight(&titleHeight);
	SetHighColor(fHighlighted ? accent : ui_color(B_DOCUMENT_TEXT_COLOR));
	float y = padY + titleHeight.ascent;
	// The text stays inside the card: what does not fit is cut with an
	// ellipsis.
	float textWidth = Bounds().right - padX - textLeft + 1;
	if (textWidth < 0)
		textWidth = 0;
	float titleRoom = textWidth;
	if (fData != NULL && fData->titleNote.Length() > 0) {
		// SetTitleNote(): small and gray at the right end of the line
		BFont note(be_plain_font);
		note.SetSize(u * 11.5f);
		float noteWidth = ceilf(note.StringWidth(fData->titleNote.String()));
		titleRoom = std::max(0.0f, textWidth - noteWidth - u * 8.0f);
		rgb_color titleColor = HighColor();
		SetFont(&note);
		SetHighColor(mix_color(base, ui_color(B_DOCUMENT_TEXT_COLOR), 150));
		DrawString(fData->titleNote.String(),
			BPoint(Bounds().right - padX - noteWidth + 1, y));
		SetFont(&titleFont);
		SetHighColor(titleColor);
	}
	BString titleLine(fTitle);
	titleFont.TruncateString(&titleLine, B_TRUNCATE_END, titleRoom);
	DrawString(titleLine.String(), BPoint(textLeft, y));

	BFont body(be_plain_font);
	body.SetSize(u * bodySize);
	SetFont(&body);
	font_height bodyHeight;
	body.GetHeight(&bodyHeight);
	SetHighColor(mix_color(base, ui_color(B_DOCUMENT_TEXT_COLOR), 175));
	y = padY + titleHeight.ascent + titleHeight.descent
		+ u * (pictureArea ? 1.0f : 3.0f) + bodyHeight.ascent;
	if (fLineOne.Length() > 0) {
		BString line(fLineOne);
		body.TruncateString(&line, B_TRUNCATE_END, textWidth);
		DrawString(line.String(), BPoint(textLeft, y));
	}
	if (fLineTwo.Length() > 0) {
		y += bodyHeight.ascent + bodyHeight.descent + bodyHeight.leading;
		BString line(fLineTwo);
		body.TruncateString(&line, B_TRUNCATE_END, textWidth);
		DrawString(line.String(), BPoint(textLeft, y));
	}

	BFont tagFont(be_plain_font);
	tagFont.SetSize(u * 11.0f);
	tagFont.SetFace(B_BOLD_FACE);
	rgb_color tagFill = mix_color(base, fTagColor, panel.IsLight() ? 30 : 65);
	rgb_color tagText = panel.IsLight()
		? tint_color(fTagColor, B_DARKEN_3_TINT)
		: mix_color(fTagColor, make_color(255, 255, 255), 135);
	bool faint = fData != NULL && fData->faintTags;
	if (faint) {
		// a dot in the tag colour, then gray text: no fill
		tagFont.SetFace(B_REGULAR_FACE);
		SetFont(&tagFont);
	}
	font_height tagHeight;
	tagFont.GetHeight(&tagHeight);
	BFont faintFont(tagFont);
	faintFont.SetFace(B_REGULAR_FACE);
	// round pills when the theme rounds its controls
	bool modern = theme_corner_radius(B_THEME_CORNER_CONTROL) > 0;
	for (int32 i = 0; i < fTagFrames.CountItems(); i++) {
		BRect* frame = (BRect*)fTagFrames.ItemAt(i);
		BString* label = (BString*)fTags.ItemAt(i);
		rgb_color dotColor = fTagColor;
		bool faintTag = faint;
		if (fData != NULL && i < (int32)fData->tagDots.size()
			&& fData->tagDots[i].alpha != 0) {
			dotColor = fData->tagDots[i];
			faintTag = true;
		}
		if (!faintTag) {
			// round under R5 Modern, square under R5 and Classic (Haiku)
			r5ui_draw_tag(this, *frame, label->String(), tagFont, u * 8.0f,
				tagFill, tagText, modern);
			continue;
		}
		// a dot in the tag colour, then gray text: no fill; the dot is
		// square where the controls are
		SetFont(&faintFont);
		float dot = roundf(u * 6.0f);
		float middle = floorf((frame->top + frame->bottom) / 2);
		BRect dotFrame(frame->left, middle - floorf(dot / 2),
			frame->left + dot - 1, middle - floorf(dot / 2) + dot - 1);
		if (modern)
			r5ui_fill_ellipse(this, dotFrame, dotColor);
		else
			r5ui_fill_round_rect(this, dotFrame, 0, dotColor);
		SetHighColor(mix_color(base, ui_color(B_DOCUMENT_TEXT_COLOR), 150));
		DrawString(label->String(), BPoint(frame->left + dot + roundf(u * 5.0f),
			floorf(middle + (tagHeight.ascent - tagHeight.descent) / 2)));
	}
	SetFont(be_plain_font);
}


void
BActionCard::MouseDown(BPoint where)
{
	if (!Bounds().Contains(where))
		return;
	MakeFocus(true);
	fPressed = true;
	fPressedTag = _TagAt(where);
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
	Invalidate();
}


void
BActionCard::MouseUp(BPoint where)
{
	bool pressed = fPressed;
	int32 tag = fPressedTag;
	fPressed = false;
	fPressedTag = -1;
	Invalidate();
	if (!pressed || !Bounds().Contains(where))
		return;
	int32 at = _TagAt(where);
	if (tag >= 0 && at == tag && fTagMessage != NULL && Window() != NULL) {
		BMessage message(*fTagMessage);
		message.AddInt32("be:tag", tag);
		BString* label = (BString*)fTags.ItemAt(tag);
		if (label != NULL)
			message.AddString("be:label", label->String());
		BMessenger target = Messenger();
		if (!target.IsValid())
			target = BMessenger(Window());
		target.SendMessage(&message);
		return;
	}
	if (at < 0)
		Invoke();
}


void
BActionCard::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	(void)dragMessage;
	bool inside = transit == B_ENTERED_VIEW || transit == B_INSIDE_VIEW
		|| Bounds().Contains(where);
	if (fHover != inside) {
		fHover = inside;
		Invalidate();
	}
}


void
BActionCard::KeyDown(const char* bytes, int32 numBytes)
{
	if (bytes != NULL && (bytes[0] == B_ENTER || bytes[0] == B_SPACE)) {
		Invoke();
		return;
	}
	BView::KeyDown(bytes, numBytes);
}


void
BActionCard::MakeFocus(bool focus)
{
	BCard::MakeFocus(focus);
	Invalidate();
}


void
BActionCard::AttachedToWindow()
{
	BCard::AttachedToWindow();
	if (!Messenger().IsValid())
		SetTarget(Window());
}


void
BActionCard::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED || message->what == B_FONTS_UPDATED)
		Invalidate();
	BCard::MessageReceived(message);
}


void
BActionCard::GetPreferredSize(float* width, float* height)
{
	float wide = _Width();
	float least = fData != NULL && (fData->picture != NULL || fData->pictureArea)
		? MinSize().width : 280;
	if (wide < least)
		wide = least;
	if (width != NULL)
		*width = wide;
	if (height != NULL)
		*height = _HeightFor(wide);
}


BSize
BActionCard::MinSize()
{
	// SetExplicitMinSize() is honoured (21 Dec 2026), as by Haiku's views:
	// the store's cards are narrower so four fit side by side.
	float u = unit();
	BSize size(280, u * 44.0f + u * 10.0f * 2);
	if (fData != NULL && (fData->picture != NULL || fData->pictureArea))
		size = BSize(roundf(u * 180.0f), picture_text_top() + roundf(u * 42.0f));
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), size);
}


BSize
BActionCard::MaxSize()
{
	// The content height is the minimum. The grid stretches the card
	// so the three rows can share the free height.
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


bool
BActionCard::HasHeightForWidth()
{
	return true;
}


void
BActionCard::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	float height = _HeightFor(width);
	if (min != NULL)
		*min = height;
	if (max != NULL)
		*max = B_SIZE_UNLIMITED;
	if (preferred != NULL)
		*preferred = height;
}


void
BActionCard::SetIcon(const BBitmap* icon)
{
	delete fIcon;
	fIcon = _Copy(icon);
	Invalidate();
}


void
BActionCard::SetTitle(const char* title)
{
	fTitle = title;
	Invalidate();
}


void
BActionCard::SetSummary(const char* summary)
{
	fSummary = summary;
	Invalidate();
}


int32
BActionCard::AddTag(const char* label)
{
	fTags.AddItem(new BString(label));
	if (fData != NULL)
		fData->tagDots.push_back(make_color(0, 0, 0, 0));
	Invalidate();
	return fTags.CountItems() - 1;
}


int32
BActionCard::AddTag(const char* label, rgb_color dot)
{
	if (dot.alpha == 0)
		dot.alpha = 255;
	fTags.AddItem(new BString(label));
	if (fData != NULL) {
		fData->tagDots.resize(fTags.CountItems() - 1, make_color(0, 0, 0, 0));
		fData->tagDots.push_back(dot);
	}
	InvalidateLayout();
	Invalidate();
	return fTags.CountItems() - 1;
}


void
BActionCard::SetPictureArea(bool area)
{
	if (fData == NULL || fData->pictureArea == area)
		return;
	fData->pictureArea = area;
	InvalidateLayout();
	Invalidate();
}


void
BActionCard::SetTitleNote(const char* note)
{
	if (fData == NULL)
		return;
	fData->titleNote = note;
	Invalidate();
}


void
BActionCard::RemoveAllTags()
{
	for (int32 i = 0; i < fTags.CountItems(); i++)
		delete (BString*)fTags.ItemAt(i);
	fTags.MakeEmpty();
	if (fData != NULL)
		fData->tagDots.clear();
	for (int32 i = 0; i < fTagFrames.CountItems(); i++)
		delete (BRect*)fTagFrames.ItemAt(i);
	fTagFrames.MakeEmpty();
	Invalidate();
}


int32
BActionCard::CountTags() const
{
	return fTags.CountItems();
}


void
BActionCard::SetTagColor(rgb_color tint)
{
	fTagColor = tint;
	Invalidate();
}


void
BActionCard::SetTagMessage(BMessage* message)
{
	delete fTagMessage;
	fTagMessage = message;
}


void
BActionCard::SetHighlighted(bool on)
{
	fHighlighted = on;
	Invalidate();
}


void
BActionCard::SetPicture(const BBitmap* picture)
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
BActionCard::Picture() const
{
	return fData != NULL ? fData->picture : NULL;
}


void
BActionCard::SetFaintTags(bool faint)
{
	if (fData == NULL || fData->faintTags == faint)
		return;
	fData->faintTags = faint;
	InvalidateLayout();
	Invalidate();
}


bool
BActionCard::FaintTags() const
{
	return fData != NULL && fData->faintTags;
}


void
BActionCard::_Init()
{
	SetLayout(NULL);
	SetFlags(Flags() | B_WILL_DRAW | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE);
	SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH,
		B_ALIGN_USE_FULL_HEIGHT));
	fData = new(std::nothrow) Data;
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


void
BActionCard::_Layout(float width)
{
	for (int32 i = 0; i < fTagFrames.CountItems(); i++)
		delete (BRect*)fTagFrames.ItemAt(i);
	fTagFrames.MakeEmpty();
	float u = unit();
	float padX = u * 14.0f;
	float padY = u * 10.0f;
	float textLeft = padX + u * 44.0f + u * 12.0f;
	float titleSize = 15.0f;
	int32 lineCount = 2;
	float bodySize = 12.0f;
	float titleGap = 3.0f;
	bool pictureArea = fData != NULL
		&& (fData->picture != NULL || fData->pictureArea);
	if (pictureArea) {
		// SetPicture(): one line of summary beside a 32 icon (Draw())
		padX = u * 10.0f;
		padY = picture_text_top();
		textLeft = padX + (fIcon != NULL ? roundf(u * kPictureIcon) + u * 10.0f : 0);
		titleSize = 13.0f;
		bodySize = 11.5f;
		titleGap = 1.0f;
		lineCount = 1;
	}
	float room = width - textLeft - padX;
	if (room < padX)
		room = padX;
	BFont body(be_plain_font);
	body.SetSize(u * bodySize);
	BString lines[2];
	r5ui_wrap_text(fSummary.String(), body, room, lines, lineCount);
	fLineOne = lines[0];
	fLineTwo = lineCount > 1 ? lines[1] : BString();
	BFont titleFont(be_bold_font);
	titleFont.SetSize(u * titleSize);
	font_height titleHeight;
	titleFont.GetHeight(&titleHeight);
	font_height bodyHeight;
	body.GetHeight(&bodyHeight);
	float y = padY + titleHeight.ascent + titleHeight.descent + u * titleGap;
	if (fLineOne.Length() > 0)
		y += bodyHeight.ascent + bodyHeight.descent;
	if (fLineTwo.Length() > 0)
		y += bodyHeight.ascent + bodyHeight.descent + bodyHeight.leading;
	y += u * (pictureArea ? 4.0f : 2.0f);
	BFont tagFont(be_plain_font);
	tagFont.SetSize(u * 11.0f);
	font_height tagHeight;
	tagFont.GetHeight(&tagHeight);
	float tagH = tagHeight.ascent + tagHeight.descent + u * 4.0f;
	float x = textLeft;
	bool faint = fData != NULL && fData->faintTags;
	for (int32 i = 0; i < fTags.CountItems(); i++) {
		BString* label = (BString*)fTags.ItemAt(i);
		float tagW = tagFont.StringWidth(label->String()) + u * 16.0f;
		bool faintTag = faint || (fData != NULL
			&& i < (int32)fData->tagDots.size() && fData->tagDots[i].alpha != 0);
		if (faintTag) {
			// the dot, 5, the text (Draw())
			tagW = roundf(u * 6.0f) + roundf(u * 5.0f)
				+ ceilf(tagFont.StringWidth(label->String()));
		}
		if (x > textLeft && x + tagW > width - padX) {
			x = textLeft;
			y += tagH + u * 4.0f;
		}
		fTagFrames.AddItem(new BRect(x, y, x + tagW, y + tagH));
		x += tagW + u * 4.0f;
	}
}


int32
BActionCard::_TagAt(BPoint where) const
{
	for (int32 i = 0; i < fTagFrames.CountItems(); i++) {
		BRect* frame = (BRect*)fTagFrames.ItemAt(i);
		if (frame->Contains(where))
			return i;
	}
	return -1;
}


BBitmap*
BActionCard::_Copy(const BBitmap* icon) const
{
	if (icon == NULL)
		return NULL;
	BBitmap* copy = new(std::nothrow) BBitmap(icon->Bounds(),
		0, icon->ColorSpace());
	if (copy == NULL || !copy->IsValid()) {
		delete copy;
		return NULL;
	}
	memcpy(copy->Bits(), icon->Bits(), icon->BitsLength());
	return copy;
}


float
BActionCard::_HeightFor(float width)
{
	if (width < 1)
		width = 280;
	_Layout(width);
	float u = unit();
	float padY = u * 10.0f;
	bool pictureArea = fData != NULL
		&& (fData->picture != NULL || fData->pictureArea);
	float top = pictureArea ? picture_text_top() : padY;
	BFont titleFont(be_bold_font);
	titleFont.SetSize(u * (pictureArea ? 13.0f : 15.0f));
	font_height titleHeight;
	titleFont.GetHeight(&titleHeight);
	BFont body(be_plain_font);
	body.SetSize(u * (pictureArea ? 11.5f : 12.0f));
	font_height bodyHeight;
	body.GetHeight(&bodyHeight);
	float text = titleHeight.ascent + titleHeight.descent
		+ u * (pictureArea ? 1.0f : 3.0f);
	if (fLineOne.Length() > 0)
		text += bodyHeight.ascent + bodyHeight.descent;
	if (fLineTwo.Length() > 0)
		text += bodyHeight.ascent + bodyHeight.descent + bodyHeight.leading;
	float bottom = 0;
	if (fTagFrames.CountItems() > 0) {
		BRect* last = (BRect*)fTagFrames.ItemAt(
			fTagFrames.CountItems() - 1);
		bottom = last->bottom + padY;
	} else
		bottom = top + text + padY;
	if (pictureArea)
		padY = roundf(u * 10.0f);
	float icon = pictureArea
		? top + roundf(u * kPictureIcon) + padY : u * 44.0f + padY * 2;
	return bottom > icon ? bottom : icon;
}


float
BActionCard::_Width() const
{
	return Bounds().Width();
}


void
BActionCard::_ReservedActionCard1()
{
}


void
BActionCard::_ReservedActionCard2()
{
}


void
BActionCard::_ReservedActionCard3()
{
}


void
BActionCard::_ReservedActionCard4()
{
}


}	// namespace BAppearanceKit
