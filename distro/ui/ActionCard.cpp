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
#include "R5UI.h"

#include <Bitmap.h>
#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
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

	Data()
		:
		picture(NULL),
		faintTags(false)
	{
	}

	~Data()
	{
		delete picture;
	}
};


// SetPicture() (21 Dec 2026): the picture is inset as BChoiceCard's, the
// icon under it is 32, the text 8 beside it.
static const float kPictureInset = 6.0f;
static const float kPictureIcon = 32.0f;


static float
picture_height(const BBitmap* picture, float width)
{
	BRect bounds = picture->Bounds();
	float inner = std::max(1.0f, width - 2 * roundf(unit() * kPictureInset));
	return ceilf(inner * (bounds.Height() + 1) / (bounds.Width() + 1));
}


//! The top of the text under the picture.
static float
picture_text_top(const BBitmap* picture, float width)
{
	float u = unit();
	return roundf(u * kPictureInset) + picture_height(picture, width) + roundf(u * 8.0f);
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
	float radius = r5ui_modern_controls()
		? roundf(be_plain_font->Size() * 8 / 12) : 0.0f;
	rgb_color border = tint_color(panel, B_DARKEN_2_TINT);
	if ((flags & BControlLook::B_HOVER) != 0)
		border = accent;
	if ((flags & BControlLook::B_FOCUSED) != 0)
		border = ui_color(B_KEYBOARD_NAVIGATION_COLOR);
	// The border and the ring are filled, so their arcs match the sides.
	if ((flags & (BControlLook::B_HOVER | BControlLook::B_ACTIVATED)) != 0) {
		r5ui_fill_round_rect(this, Bounds(), radius, border);
		r5ui_fill_framed(this, Bounds().InsetByCopy(1, 1),
			std::max(radius - 1, 0.0f), mix_color(base, accent, 70), base);
	} else
		r5ui_fill_framed(this, Bounds(), radius, border, base);

	// Padding is u*10 by u*14. The icon is roundf(u*44), then a gap of u*12.
	float u = unit();
	float padX = u * 14.0f;
	float padY = u * 10.0f;
	float iconSide = roundf(u * 44.0f);
	float textLeft = padX + iconSide + u * 12.0f;
	float titleSize = 15.0f;
	const BBitmap* picture = fData != NULL ? fData->picture : NULL;
	if (picture != NULL) {
		// SetPicture(): the picture across the top, then the icon, the
		// title, one line and the tags beside it.
		float inset = roundf(u * kPictureInset);
		BRect bounds = Bounds();
		BRect dest(bounds.left + inset, bounds.top + inset, bounds.right - inset,
			bounds.top + inset + picture_height(picture, bounds.Width() + 1) - 1);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(picture, picture->Bounds(), dest, B_FILTER_BITMAP_BILINEAR);
		SetDrawingMode(B_OP_OVER);
		padX = u * 10.0f;
		padY = picture_text_top(picture, bounds.Width() + 1);
		iconSide = roundf(u * kPictureIcon);
		textLeft = padX + (fIcon != NULL ? iconSide + u * 8.0f : 0);
		titleSize = 13.5f;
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
	SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	float y = padY + titleHeight.ascent;
	// The text stays inside the card: what does not fit is cut with an
	// ellipsis.
	float textWidth = Bounds().right - padX - textLeft + 1;
	if (textWidth < 0)
		textWidth = 0;
	BString titleLine(fTitle);
	titleFont.TruncateString(&titleLine, B_TRUNCATE_END, textWidth);
	DrawString(titleLine.String(), BPoint(textLeft, y));

	BFont body(be_plain_font);
	body.SetSize(u * 12.0f);
	SetFont(&body);
	font_height bodyHeight;
	body.GetHeight(&bodyHeight);
	SetHighColor(mix_color(base, ui_color(B_DOCUMENT_TEXT_COLOR), 175));
	y = padY + titleHeight.ascent + titleHeight.descent + u * 3.0f
		+ bodyHeight.ascent;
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
	for (int32 i = 0; i < fTagFrames.CountItems(); i++) {
		BRect* frame = (BRect*)fTagFrames.ItemAt(i);
		BString* label = (BString*)fTags.ItemAt(i);
		if (!faint) {
			r5ui_draw_tag(this, *frame, label->String(), tagFont, u * 8.0f,
				tagFill, tagText, true);
			continue;
		}
		float dot = roundf(u * 6.0f);
		float middle = floorf((frame->top + frame->bottom) / 2);
		r5ui_fill_ellipse(this, BRect(frame->left, middle - floorf(dot / 2),
			frame->left + dot - 1, middle - floorf(dot / 2) + dot - 1), fTagColor);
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
	float least = fData != NULL && fData->picture != NULL ? MinSize().width : 280;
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
	if (fData != NULL && fData->picture != NULL)
		size = BSize(roundf(u * 180.0f), roundf(u * 120.0f));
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
	Invalidate();
	return fTags.CountItems() - 1;
}


void
BActionCard::RemoveAllTags()
{
	for (int32 i = 0; i < fTags.CountItems(); i++)
		delete (BString*)fTags.ItemAt(i);
	fTags.MakeEmpty();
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
	const BBitmap* picture = fData != NULL ? fData->picture : NULL;
	if (picture != NULL) {
		// SetPicture(): one line of summary beside a 32 icon (Draw())
		padX = u * 10.0f;
		padY = picture_text_top(picture, width);
		textLeft = padX + (fIcon != NULL ? roundf(u * kPictureIcon) + u * 8.0f : 0);
		titleSize = 13.5f;
		lineCount = 1;
	}
	float room = width - textLeft - padX;
	if (room < padX)
		room = padX;
	BFont body(be_plain_font);
	body.SetSize(u * 12.0f);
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
	float y = padY + titleHeight.ascent + titleHeight.descent + u * 3.0f;
	if (fLineOne.Length() > 0)
		y += bodyHeight.ascent + bodyHeight.descent;
	if (fLineTwo.Length() > 0)
		y += bodyHeight.ascent + bodyHeight.descent + bodyHeight.leading;
	y += u * 2.0f;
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
		if (faint) {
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
	const BBitmap* picture = fData != NULL ? fData->picture : NULL;
	float top = picture != NULL ? picture_text_top(picture, width) : padY;
	BFont titleFont(be_bold_font);
	titleFont.SetSize(u * (picture != NULL ? 13.5f : 15.0f));
	font_height titleHeight;
	titleFont.GetHeight(&titleHeight);
	BFont body(be_plain_font);
	body.SetSize(u * 12.0f);
	font_height bodyHeight;
	body.GetHeight(&bodyHeight);
	float text = titleHeight.ascent + titleHeight.descent + u * 3.0f;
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
	float icon = picture != NULL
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
