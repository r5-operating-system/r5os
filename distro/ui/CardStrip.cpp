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



#include "CardStrip.h"

#include "R5UI.h"

#include <Bitmap.h>
#include <Button.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Region.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>


namespace BAppearanceKit {


static const char* kCardStripClassName = "BAppearanceKit::BCardStrip";
static const uint32 kMsgEmptyAction = 'csEA';


struct BCardStrip::Data {
	BString		emptyTitle;
	BString		emptySubtitle;
	BButton*	button;
	BMessage*	emptyMessage;
	BString		endTitle;
	BMessage*	endMessage;
	bool		endEnabled;

	Data()
		:
		button(NULL),
		emptyMessage(NULL),
		endMessage(NULL),
		endEnabled(true)
	{
	}

	~Data()
	{
		delete emptyMessage;
		delete endMessage;
	}
};


static rgb_color
quiet_text()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 140);
}


static rgb_color
card_border()
{
	return tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT);
}


static BFont
small_font()
{
	BFont font(be_plain_font);
	font.SetSize(be_plain_font->Size() * 0.88f);
	return font;
}


BCardStrip::BCardStrip(const char* name, BMessage* selectionMessage)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE | B_FRAME_EVENTS
		| B_NAVIGABLE),
	BInvoker(selectionMessage, NULL),
	fSelected(-1),
	fScroll(0),
	fData(NULL)
{
	_Init();
}


BCardStrip::BCardStrip(BMessage* archive)
	:
	BView(archive),
	fSelected(-1),
	fScroll(0),
	fData(NULL)
{
	_Init();
	if (archive == NULL)
		return;
	BMessage message;
	if (archive->FindMessage("_msg", &message) == B_OK)
		SetMessage(new BMessage(message));
	BMessage itemArchive;
	for (int32 i = 0; archive->FindMessage("r5:item", i, &itemArchive) == B_OK;
			i++) {
		BArchivable* object = BCardStripItem::Instantiate(&itemArchive);
		BCardStripItem* item = dynamic_cast<BCardStripItem*>(object);
		if (item == NULL || !AddItem(item))
			delete object;
	}
	const char* title = NULL;
	const char* subtitle = NULL;
	archive->FindString("r5:empty_title", &title);
	archive->FindString("r5:empty_subtitle", &subtitle);
	SetEmptyText(title, subtitle);
	const char* label;
	if (archive->FindString("r5:empty_label", &label) == B_OK
		&& archive->FindMessage("r5:empty_msg", &message) == B_OK)
		SetEmptyAction(label, new BMessage(message));
	if (archive->FindString("r5:end_title", &label) == B_OK
		&& archive->FindMessage("r5:end_msg", &message) == B_OK) {
		SetEndAction(label, new BMessage(message));
		bool enabled;
		if (archive->FindBool("r5:end_enabled", &enabled) == B_OK)
			SetEndActionEnabled(enabled);
	}

	int32 selected;
	if (archive->FindInt32("r5:selected", &selected) == B_OK)
		Select(selected);
}


BCardStrip::~BCardStrip()
{
	MakeEmpty();
	delete fData;
}


BArchivable*
BCardStrip::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kCardStripClassName))
		return NULL;
	return new(std::nothrow) BCardStrip(archive);
}


status_t
BCardStrip::Archive(BMessage* archive, bool deep) const
{
	// The button of the empty card is built again from r5:empty_label.
	BButton* button = fData != NULL ? fData->button : NULL;
	if (button != NULL)
		const_cast<BCardStrip*>(this)->RemoveChild(button);
	status_t status = BView::Archive(archive, deep);
	if (button != NULL)
		const_cast<BCardStrip*>(this)->AddChild(button);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kCardStripClassName) != B_OK)
		status = archive->AddString("class", kCardStripClassName);
	if (status == B_OK && Message() != NULL)
		status = archive->AddMessage("_msg", Message());
	for (int32 i = 0; status == B_OK && deep && i < CountItems(); i++) {
		BMessage item;
		status = ItemAt(i)->Archive(&item, true);
		if (status == B_OK)
			status = archive->AddMessage("r5:item", &item);
	}
	if (status == B_OK)
		status = archive->AddInt32("r5:selected", fSelected);
	if (status == B_OK && fData != NULL) {
		status = archive->AddString("r5:empty_title", fData->emptyTitle);
		if (status == B_OK) {
			status = archive->AddString("r5:empty_subtitle",
				fData->emptySubtitle);
		}
		if (status == B_OK && fData->button != NULL
			&& fData->emptyMessage != NULL) {
			status = archive->AddString("r5:empty_label",
				fData->button->Label());
			if (status == B_OK) {
				status = archive->AddMessage("r5:empty_msg",
					fData->emptyMessage);
			}
		}
		if (status == B_OK && fData->endMessage != NULL) {
			status = archive->AddString("r5:end_title", fData->endTitle);
			if (status == B_OK)
				status = archive->AddMessage("r5:end_msg", fData->endMessage);
			if (status == B_OK)
				status = archive->AddBool("r5:end_enabled", fData->endEnabled);
		}
	}
	return status;
}


bool
BCardStrip::AddItem(BCardStripItem* item)
{
	return AddItem(item, CountItems());
}


bool
BCardStrip::AddItem(BCardStripItem* item, int32 index)
{
	if (item == NULL || item->fOwner != NULL || !fItems.AddItem(item, index))
		return false;
	item->fOwner = this;
	if (fSelected >= index)
		fSelected++;
	_LayoutButton();
	InvalidateLayout();
	Invalidate();
	return true;
}


BCardStripItem*
BCardStrip::RemoveItem(int32 index)
{
	BCardStripItem* item = (BCardStripItem*)fItems.RemoveItem(index);
	if (item == NULL)
		return NULL;
	item->fOwner = NULL;
	if (fSelected == index)
		fSelected = -1;
	else if (fSelected > index)
		fSelected--;
	_ScrollTo(fScroll);
	_LayoutButton();
	InvalidateLayout();
	Invalidate();
	return item;
}


void
BCardStrip::MakeEmpty()
{
	for (int32 i = 0; i < fItems.CountItems(); i++) {
		BCardStripItem* item = (BCardStripItem*)fItems.ItemAt(i);
		item->fOwner = NULL;
		delete item;
	}
	fItems.MakeEmpty();
	fSelected = -1;
	fScroll = 0;
	_LayoutButton();
	InvalidateLayout();
	Invalidate();
}


int32
BCardStrip::CountItems() const
{
	return fItems.CountItems();
}


BCardStripItem*
BCardStrip::ItemAt(int32 index) const
{
	return (BCardStripItem*)fItems.ItemAt(index);
}


int32
BCardStrip::IndexOf(const BCardStripItem* item) const
{
	return fItems.IndexOf((void*)item);
}


void
BCardStrip::InvalidateItem(int32 index)
{
	if (index < 0 || index >= CountItems())
		return;
	Invalidate(_CardFrame(index).InsetByCopy(-2, -2));
}


void
BCardStrip::Select(int32 index)
{
	if (index < -1 || index >= CountItems())
		index = -1;
	if (index == fSelected)
		return;
	fSelected = index;
	ScrollToSelection();
	Invalidate();
}


int32
BCardStrip::CurrentSelection() const
{
	return fSelected;
}


void
BCardStrip::ScrollToSelection()
{
	if (fSelected < 0)
		return;
	float left = fSelected * (_CardWidth() + _Gap());
	float visible = Bounds().Width() - 2 * _Padding();
	float offset = fScroll;
	if (left < offset)
		offset = left;
	else if (left + _CardWidth() > offset + visible)
		offset = left + _CardWidth() - visible;
	_ScrollTo(offset);
}


BSize
BCardStrip::PictureSize() const
{
	float u = _Unit();
	return BSize(roundf(56 * u), roundf(38 * u));
}


void
BCardStrip::SetEmptyText(const char* title, const char* subtitle)
{
	if (fData == NULL)
		return;
	fData->emptyTitle = title;
	fData->emptySubtitle = subtitle;
	if (CountItems() == 0)
		Invalidate();
}


void
BCardStrip::SetEmptyAction(const char* label, BMessage* message)
{
	if (fData == NULL) {
		delete message;
		return;
	}
	delete fData->emptyMessage;
	fData->emptyMessage = NULL;
	if (fData->button != NULL) {
		fData->button->RemoveSelf();
		delete fData->button;
		fData->button = NULL;
	}
	if (label == NULL) {
		delete message;
		InvalidateLayout();
		Invalidate();
		return;
	}
	fData->emptyMessage = message;
	fData->button = new(std::nothrow) BButton(BRect(0, 0, 10, 10),
		"empty action", label, new BMessage(kMsgEmptyAction),
		B_FOLLOW_NONE);
	if (fData->button != NULL) {
		fData->button->ResizeToPreferred();
		AddChild(fData->button);
		if (Window() != NULL)
			fData->button->SetTarget(this);
	}
	_LayoutButton();
	InvalidateLayout();
	Invalidate();
}


void
BCardStrip::SetEndAction(const char* title, BMessage* message)
{
	if (fData == NULL) {
		delete message;
		return;
	}
	delete fData->endMessage;
	fData->endMessage = NULL;
	fData->endTitle = "";
	if (title != NULL && message != NULL) {
		fData->endTitle = title;
		fData->endMessage = message;
	} else
		delete message;
	_ScrollTo(fScroll);
	_LayoutButton();
	InvalidateLayout();
	Invalidate();
}


void
BCardStrip::SetEndActionEnabled(bool enabled)
{
	if (fData == NULL || fData->endEnabled == enabled)
		return;
	fData->endEnabled = enabled;
	if (_HasEndCard())
		Invalidate(_CardFrame(CountItems()).InsetByCopy(-2, -2));
}


bool
BCardStrip::IsEndActionEnabled() const
{
	return fData != NULL && fData->endEnabled;
}


void
BCardStrip::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	if (!Messenger().IsValid())
		SetTarget(Window());
	if (fData != NULL && fData->button != NULL)
		fData->button->SetTarget(this);
	_LayoutButton();
}


void
BCardStrip::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	SetHighColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
	FillRect(bounds);
	SetHighColor(card_border());
	StrokeRect(bounds);

	if (CountItems() == 0 && !_HasEndCard()) {
		_DrawEmpty(_Inner());
		return;
	}

	PushState();
	ClipToRect(bounds.InsetByCopy(1, 1));
	for (int32 i = 0; i < CountItems(); i++) {
		BRect frame = _CardFrame(i);
		if (frame.right < bounds.left || frame.left > bounds.right)
			continue;
		_DrawCard(ItemAt(i), frame, i == fSelected);
	}
	if (_HasEndCard()) {
		BRect frame = _CardFrame(CountItems());
		if (frame.right >= bounds.left && frame.left <= bounds.right)
			_DrawEndCard(frame);
	}

	// An end that hides cards: an arrow that scrolls there.
	float u = _Unit();
	float zone = roundf(16 * u);
	BRect inner = bounds.InsetByCopy(1, 1);
	for (int32 side = 0; side < 2; side++) {
		bool show = side == 0 ? fScroll > 0.5f : fScroll < _MaxScroll() - 0.5f;
		if (!show)
			continue;
		BRect end = inner;
		if (side == 0)
			end.right = end.left + zone;
		else
			end.left = end.right - zone;
		SetHighColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
		FillRect(end);
		SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
		SetPenSize(std::max(1.0f, 1.5f * u));
		float cx = (end.left + end.right) / 2;
		float cy = (end.top + end.bottom) / 2;
		float arm = 4 * u;
		float dir = side == 0 ? 1 : -1;
		StrokeLine(BPoint(cx + dir * arm / 2, cy - arm),
			BPoint(cx - dir * arm / 2, cy));
		StrokeLine(BPoint(cx - dir * arm / 2, cy),
			BPoint(cx + dir * arm / 2, cy + arm));
		SetPenSize(1);
	}
	PopState();
}


void
BCardStrip::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_ScrollTo(fScroll);
	ScrollToSelection();
	_LayoutButton();
	Invalidate();
}


void
BCardStrip::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1 && CountItems() > 0) {
		int32 index = fSelected;
		switch (bytes[0]) {
			case B_LEFT_ARROW:
				index = std::max((int32)0, fSelected - 1);
				break;
			case B_RIGHT_ARROW:
				index = std::min(CountItems() - 1, fSelected + 1);
				break;
			case B_HOME:
				index = 0;
				break;
			case B_END:
				index = CountItems() - 1;
				break;
			default:
				BView::KeyDown(bytes, numBytes);
				return;
		}
		_SelectByUser(index);
		return;
	}
	BView::KeyDown(bytes, numBytes);
}


void
BCardStrip::MakeFocus(bool focus)
{
	if (focus == IsFocus())
		return;
	BView::MakeFocus(focus);
	Invalidate();
}


void
BCardStrip::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgEmptyAction:
			if (fData != NULL && fData->emptyMessage != NULL) {
				BMessage copy(*fData->emptyMessage);
				Invoke(&copy);
			}
			break;

		case B_MOUSE_WHEEL_CHANGED:
		{
			float dx = 0;
			float dy = 0;
			message->FindFloat("be:wheel_delta_x", &dx);
			message->FindFloat("be:wheel_delta_y", &dy);
			float delta = dx != 0 ? dx : dy;
			if (delta != 0 && _MaxScroll() > 0)
				_ScrollTo(fScroll + delta * (_CardWidth() + _Gap()) / 2);
			else
				BView::MessageReceived(message);
			break;
		}

		case B_COLORS_UPDATED:
			Invalidate();
			BView::MessageReceived(message);
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
BCardStrip::MouseDown(BPoint where)
{
	if (CountItems() == 0 && !_HasEndCard()) {
		BView::MouseDown(where);
		return;
	}

	if (CountItems() > 0)
		MakeFocus(true);
	float zone = roundf(16 * _Unit());
	BRect bounds = Bounds();
	if (fScroll > 0.5f && where.x < bounds.left + 1 + zone) {
		_ScrollTo(fScroll - (_CardWidth() + _Gap()));
		return;
	}
	if (fScroll < _MaxScroll() - 0.5f && where.x > bounds.right - 1 - zone) {
		_ScrollTo(fScroll + _CardWidth() + _Gap());
		return;
	}
	for (int32 i = 0; i < CountItems(); i++) {
		if (_CardFrame(i).Contains(where)) {
			_SelectByUser(i);
			return;
		}
	}
	if (_HasEndCard() && fData->endEnabled
		&& _CardFrame(CountItems()).Contains(where)) {
		BMessage copy(*fData->endMessage);
		Invoke(&copy);
	}
}


BSize
BCardStrip::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(_CardWidth() + 2 * _Padding(),
			_CardHeight() + 2 * _Padding()));
}


BSize
BCardStrip::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, _CardHeight() + 2 * _Padding()));
}


BSize
BCardStrip::PreferredSize()
{
	float width = std::max(_CardWidth(), _ContentWidth()) + 2 * _Padding();
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(width, _CardHeight() + 2 * _Padding()));
}


void
BCardStrip::_Init()
{
	fData = new(std::nothrow) Data;
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
}


float
BCardStrip::_Unit() const
{
	return be_plain_font->Size() / 13.0f;
}


float
BCardStrip::_Padding() const
{
	return roundf(8 * _Unit());
}


float
BCardStrip::_CardWidth() const
{
	return roundf(182 * _Unit());
}


float
BCardStrip::_Gap() const
{
	return roundf(8 * _Unit());
}


float
BCardStrip::_CardHeight() const
{
	float u = _Unit();
	font_height bold;
	be_bold_font->GetHeight(&bold);
	font_height small;
	small_font().GetHeight(&small);
	float text = ceilf(bold.ascent + bold.descent) + roundf(3 * u)
		+ ceilf(small.ascent + small.descent);
	float height = std::max(PictureSize().height, text) + 2 * roundf(5 * u);

	// Cards with a mark, a status dot or level bars: the picture and the
	// title (and the mark) on top, then the subtitle, then the bars, with
	// room between them.
	bool mark, status, levels;
	_Extras(&mark, &status, &levels);
	if (mark || status || levels) {
		float top = ceilf(bold.ascent + bold.descent);
		if (mark)
			top += roundf(2 * u) + ceilf(small.ascent + small.descent);
		height = roundf(10 * u) + std::max(PictureSize().height, top)
			+ roundf(12 * u) + ceilf(small.ascent + small.descent)
			+ roundf(10 * u);
		if (levels)
			height += roundf(6 * u) + roundf(5 * u);
	}
	// The empty card holds its button.
	if (fData != NULL && fData->button != NULL) {
		float buttonWidth;
		float buttonHeight;
		fData->button->GetPreferredSize(&buttonWidth, &buttonHeight);
		height = std::max(height, buttonHeight + 2 * roundf(6 * u));
	}
	return height;
}


float
BCardStrip::_ContentWidth() const
{
	int32 count = _CountCards();
	if (count == 0)
		return 0;
	return count * _CardWidth() + (count - 1) * _Gap();
}


float
BCardStrip::_MaxScroll() const
{
	return std::max(0.0f,
		_ContentWidth() - (Bounds().Width() - 2 * _Padding()));
}


BRect
BCardStrip::_CardFrame(int32 index) const
{
	BRect bounds = Bounds();
	float left = roundf(bounds.left + _Padding()
		+ index * (_CardWidth() + _Gap()) - fScroll);
	float top = bounds.top + _Padding();
	return BRect(left, top, left + _CardWidth() - 1,
		top + _CardHeight() - 1);
}


BRect
BCardStrip::_Inner() const
{
	return Bounds().InsetByCopy(_Padding(), _Padding());
}


void
BCardStrip::_ScrollTo(float offset)
{
	offset = std::max(0.0f, std::min(offset, _MaxScroll()));
	if (offset == fScroll)
		return;
	fScroll = offset;
	Invalidate();
}


void
BCardStrip::_SelectByUser(int32 index)
{
	if (index < 0 || index >= CountItems())
		return;
	bool changed = index != fSelected;
	fSelected = index;
	ScrollToSelection();
	Invalidate();
	if (changed && Message() != NULL) {
		BMessage message(*Message());
		message.AddInt32("index", index);
		Invoke(&message);
	}
}


void
BCardStrip::_LayoutButton()
{
	if (fData == NULL || fData->button == NULL)
		return;
	BButton* button = fData->button;
	bool show = CountItems() == 0 && !_HasEndCard();
	if (show && button->IsHidden(this))
		button->Show();
	else if (!show && !button->IsHidden(this))
		button->Hide();
	button->ResizeToPreferred();
	BRect inner = _Inner();
	BRect frame = button->Frame();
	button->MoveTo(roundf(inner.right - roundf(14 * _Unit()) - frame.Width()),
		roundf((inner.top + inner.bottom - frame.Height()) / 2));
}


void
BCardStrip::_DrawCard(BCardStripItem* item, BRect frame, bool selected)
{
	float u = _Unit();
	float radius = be_plain_font->Size() * 0.25f;
	rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	if (selected)
		base = mix_color(base, accent, 26);
	SetHighColor(base);
	FillRoundRect(frame, radius, radius);
	if (selected) {
		SetHighColor(IsFocus() ? ui_color(B_KEYBOARD_NAVIGATION_COLOR)
			: accent);
		SetPenSize(2);
		StrokeRoundRect(frame.InsetByCopy(0.5f, 0.5f), radius, radius);
		SetPenSize(1);
	} else {
		SetHighColor(card_border());
		StrokeRoundRect(frame, radius, radius);
	}

	bool mark, status, levels;
	_Extras(&mark, &status, &levels);
	if (mark || status || levels) {
		_DrawExtendedCard(item, frame, base);
		return;
	}

	float pad = roundf(6 * u);
	BSize pictureSize = PictureSize();
	BRect picture;
	picture.left = frame.left + pad;
	picture.right = picture.left + pictureSize.width;
	picture.top = roundf((frame.top + frame.bottom - pictureSize.height) / 2);
	picture.bottom = picture.top + pictureSize.height;
	const BBitmap* bitmap = item->Picture();
	if (bitmap != NULL) {
		// Kept in shape, not made larger, centred in the picture area.
		BRect source = bitmap->Bounds();
		float srcW = source.Width() + 1.0f;
		float srcH = source.Height() + 1.0f;
		float boxW = picture.Width() + 1.0f;
		float boxH = picture.Height() + 1.0f;
		float scale = std::min(boxW / std::max(1.0f, srcW),
			boxH / std::max(1.0f, srcH));
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		if (scale >= 1.0f) {
			BPoint origin(floorf(picture.left + (boxW - srcW) * 0.5f),
				floorf(picture.top + (boxH - srcH) * 0.5f));
			DrawBitmap(bitmap, origin);
		} else {
			float width = floorf(srcW * scale);
			float height = floorf(srcH * scale);
			BRect dest(0, 0, std::max(0.0f, width - 1.0f),
				std::max(0.0f, height - 1.0f));
			dest.OffsetTo(floorf(picture.left + (boxW - width) * 0.5f),
				floorf(picture.top + (boxH - height) * 0.5f));
			DrawBitmap(bitmap, source, dest, B_FILTER_BITMAP_BILINEAR);
		}
		SetDrawingMode(B_OP_COPY);
	}

	float textLeft = picture.right + roundf(10 * u);
	float textWidth = frame.right - pad - textLeft;
	font_height bold;
	be_bold_font->GetHeight(&bold);
	BFont small = small_font();
	font_height smallHeight;
	small.GetHeight(&smallHeight);
	float textHeight = ceilf(bold.ascent + bold.descent) + roundf(3 * u)
		+ ceilf(smallHeight.ascent + smallHeight.descent);
	float y = roundf((frame.top + frame.bottom - textHeight) / 2)
		+ ceilf(bold.ascent);
	SetLowColor(base);
	SetFont(be_bold_font);
	SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	BString title(item->Title());
	be_bold_font->TruncateString(&title, B_TRUNCATE_END, textWidth);
	DrawString(title.String(), BPoint(textLeft, y));
	y += ceilf(bold.descent) + roundf(3 * u) + ceilf(smallHeight.ascent);
	SetFont(&small);
	SetHighColor(quiet_text());
	BString subtitle(item->Subtitle());
	small.TruncateString(&subtitle, B_TRUNCATE_END, textWidth);
	DrawString(subtitle.String(), BPoint(textLeft, y));
	SetLowColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
	SetFont(be_plain_font);
}


void
BCardStrip::_DrawEmpty(BRect frame)
{
	float u = _Unit();
	// A dashed outline: the place where a card comes.
	SetHighColor(card_border());
	float dash = roundf(6 * u);
	float space = roundf(4 * u);
	for (float x = frame.left; x < frame.right; x += dash + space) {
		float end = std::min(frame.right, x + dash);
		StrokeLine(BPoint(x, frame.top), BPoint(end, frame.top));
		StrokeLine(BPoint(x, frame.bottom), BPoint(end, frame.bottom));
	}
	for (float y = frame.top; y < frame.bottom; y += dash + space) {
		float end = std::min(frame.bottom, y + dash);
		StrokeLine(BPoint(frame.left, y), BPoint(frame.left, end));
		StrokeLine(BPoint(frame.right, y), BPoint(frame.right, end));
	}
	if (fData == NULL)
		return;

	float left = frame.left + roundf(16 * u);
	float right = frame.right - roundf(16 * u);
	if (fData->button != NULL && !fData->button->IsHidden(this))
		right = fData->button->Frame().left - roundf(12 * u);
	float width = std::max(0.0f, right - left);
	font_height bold;
	be_bold_font->GetHeight(&bold);
	BFont small = small_font();
	font_height smallHeight;
	small.GetHeight(&smallHeight);
	bool two = fData->emptySubtitle.Length() > 0;
	float textHeight = ceilf(bold.ascent + bold.descent);
	if (two) {
		textHeight += roundf(3 * u)
			+ ceilf(smallHeight.ascent + smallHeight.descent);
	}
	float y = roundf((frame.top + frame.bottom - textHeight) / 2)
		+ ceilf(bold.ascent);
	SetFont(be_bold_font);
	SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	BString title(fData->emptyTitle);
	be_bold_font->TruncateString(&title, B_TRUNCATE_END, width);
	DrawString(title.String(), BPoint(left, y));
	if (two) {
		y += ceilf(bold.descent) + roundf(3 * u) + ceilf(smallHeight.ascent);
		SetFont(&small);
		SetHighColor(quiet_text());
		BString subtitle(fData->emptySubtitle);
		small.TruncateString(&subtitle, B_TRUNCATE_END, width);
		DrawString(subtitle.String(), BPoint(left, y));
	}
	SetFont(be_plain_font);
}


bool
BCardStrip::_HasEndCard() const
{
	return fData != NULL && fData->endMessage != NULL;
}


int32
BCardStrip::_CountCards() const
{
	return CountItems() + (_HasEndCard() ? 1 : 0);
}


//! Whether any card has a mark, a status dot or level bars.
void
BCardStrip::_Extras(bool* mark, bool* status, bool* levels) const
{
	*mark = *status = *levels = false;
	for (int32 i = 0; i < CountItems(); i++) {
		BCardStripItem* item = ItemAt(i);
		if (!item->_HasExtras())
			continue;
		*mark |= item->Mark()[0] != '\0';
		*status |= item->GetStatusColor(NULL);
		*levels |= item->CountLevels() > 0;
	}
}


/*!	A card with extras: the picture at the top left with the title and the
	mark beside it, the subtitle with its dot under them, the level bars at
	the bottom.
*/
void
BCardStrip::_DrawExtendedCard(BCardStripItem* item, BRect frame,
	rgb_color base)
{
	float u = _Unit();
	float pad = roundf(10 * u);
	font_height bold;
	be_bold_font->GetHeight(&bold);
	BFont small = small_font();
	font_height smallHeight;
	small.GetHeight(&smallHeight);
	bool hasMark, hasStatus, hasLevels;
	_Extras(&hasMark, &hasStatus, &hasLevels);

	BSize pictureSize = PictureSize();
	BRect picture(frame.left + pad, frame.top + pad,
		frame.left + pad + pictureSize.width,
		frame.top + pad + pictureSize.height);
	const BBitmap* bitmap = item->Picture();
	if (bitmap != NULL) {
		BRect source = bitmap->Bounds();
		if (source.Width() <= picture.Width()
			&& source.Height() <= picture.Height()) {
			r5_draw_bitmap_1to1(this, bitmap, picture);
		} else {
			float scale = std::min(
				(picture.Width() + 1) / (source.Width() + 1),
				(picture.Height() + 1) / (source.Height() + 1));
			float width = floorf((source.Width() + 1) * scale);
			float height = floorf((source.Height() + 1) * scale);
			BRect dest(0, 0, width - 1, height - 1);
			dest.OffsetTo(floorf(picture.left
					+ (picture.Width() + 1 - width) / 2),
				floorf(picture.top + (picture.Height() + 1 - height) / 2));
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmap(bitmap, source, dest, B_FILTER_BITMAP_BILINEAR);
			SetDrawingMode(B_OP_COPY);
		}
	}

	// The title and the mark, centred on the picture. Every card keeps
	// the room of the mark when one card has it, so all are even.
	float textLeft = picture.right + roundf(10 * u);
	float textWidth = frame.right - pad - textLeft;
	float top = ceilf(bold.ascent + bold.descent);
	if (hasMark)
		top += roundf(2 * u) + ceilf(smallHeight.ascent + smallHeight.descent);
	float blockTop = roundf(picture.top + (pictureSize.height - top) / 2);
	float y = blockTop + ceilf(bold.ascent);
	SetLowColor(base);
	SetFont(be_bold_font);
	SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	BString title(item->Title());
	be_bold_font->TruncateString(&title, B_TRUNCATE_END, textWidth);
	DrawString(title.String(), BPoint(textLeft, y));
	if (item->Mark()[0] != '\0') {
		y += ceilf(bold.descent) + roundf(2 * u) + ceilf(smallHeight.ascent);
		BFont markFont(be_bold_font);
		markFont.SetSize(small.Size());
		r5_draw_star_mark(this, &markFont, BPoint(textLeft, y), item->Mark());
	}

	// The subtitle under the picture, with its dot.
	float statusTop = std::max(picture.bottom + 1, blockTop + top)
		+ roundf(12 * u);
	y = statusTop + ceilf(smallHeight.ascent);
	float left = frame.left + pad;
	rgb_color dot;
	if (item->GetStatusColor(&dot)) {
		float side = roundf(7 * u);
		float middle = y - roundf(smallHeight.ascent * 0.35f);
		SetHighColor(dot);
		FillEllipse(BRect(left, middle - side / 2, left + side - 1,
			middle + side / 2 - 1));
		left += side + roundf(6 * u);
	}
	SetFont(&small);
	SetHighColor(quiet_text());
	BString subtitle(item->Subtitle());
	small.TruncateString(&subtitle, B_TRUNCATE_END, frame.right - pad - left);
	DrawString(subtitle.String(), BPoint(left, y));

	// The level bars along the bottom.
	int32 count = item->CountLevels();
	if (count > 0) {
		float barHeight = roundf(5 * u);
		float gap = roundf(3 * u);
		BRect area(frame.left + pad, frame.bottom - pad - barHeight + 1,
			frame.right - pad, frame.bottom - pad);
		float width = floorf((area.Width() + 1 - gap * (count - 1)) / count);
		rgb_color track = tint_color(base, B_DARKEN_1_TINT);
		float radius = barHeight / 2;
		for (int32 i = 0; i < count; i++) {
			BRect bar(area.left + i * (width + gap), area.top,
				area.left + i * (width + gap) + width - 1, area.bottom);
			SetHighColor(track);
			FillRoundRect(bar, radius, radius);
			float level = item->LevelAt(i);
			if (level > 0) {
				BRect filled(bar);
				filled.right = bar.left + std::max(barHeight,
					roundf((bar.Width() + 1) * level)) - 1;
				SetHighColor(item->LevelColorAt(i));
				FillRoundRect(filled, radius, radius);
			}
		}
	}
	SetLowColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
	SetFont(be_plain_font);
}


/*!	The end card: the dash of the Theme page's "Save as theme…" card (4 on,
	3 off on the straight sides, the corners solid), a plus in a ring where
	the picture goes and the title beside it.
*/
void
BCardStrip::_DrawEndCard(BRect frame)
{
	float u = _Unit();
	rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	bool enabled = fData->endEnabled;
	rgb_color line = ui_color(B_CONTROL_BORDER_COLOR);
	if (base.IsDark())
		line = mix_color(base, make_color(255, 255, 255), 56);
	rgb_color ink = enabled ? quiet_text() : mix_color(base, quiet_text(), 110);

	float r = std::max(be_plain_font->Size() * 0.25f, roundf(4 * u));
	PushState();
	BRegion dashes;
	dashes.Include(BRect(frame.left, frame.top, frame.left + r, frame.top + r));
	dashes.Include(BRect(frame.right - r, frame.top, frame.right,
		frame.top + r));
	dashes.Include(BRect(frame.left, frame.bottom - r, frame.left + r,
		frame.bottom));
	dashes.Include(BRect(frame.right - r, frame.bottom - r, frame.right,
		frame.bottom));
	for (float x = frame.left + r + 1; x < frame.right - r; x += 7) {
		float end = std::min(x + 3, frame.right - r);
		dashes.Include(BRect(x, frame.top, end, frame.top));
		dashes.Include(BRect(x, frame.bottom, end, frame.bottom));
	}
	for (float y = frame.top + r + 1; y < frame.bottom - r; y += 7) {
		float end = std::min(y + 3, frame.bottom - r);
		dashes.Include(BRect(frame.left, y, frame.left, end));
		dashes.Include(BRect(frame.right, y, frame.right, end));
	}
	ConstrainClippingRegion(&dashes);
	SetHighColor(line);
	StrokeRoundRect(frame, r, r);
	PopState();

	// The plus in a ring, in the place of the picture.
	float pad = roundf(10 * u);
	float side = roundf(26 * u);
	BRect ring(frame.left + pad + roundf((PictureSize().width - side) / 2),
		roundf((frame.top + frame.bottom - side) / 2), 0, 0);
	ring.right = ring.left + side - 1;
	ring.bottom = ring.top + side - 1;
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetPenSize(std::max(1.0f, roundf(2 * u)));
	SetHighColor(ink);
	SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	BRect circle(ring.InsetByCopy(roundf(u), roundf(u)));
	StrokeEllipse(BRect(circle.left, circle.top, circle.right + 1,
		circle.bottom + 1));
	BPoint center((ring.left + ring.right + 1) / 2,
		(ring.top + ring.bottom + 1) / 2);
	float arm = roundf(10 * u) / 2;
	StrokeLine(BPoint(center.x - arm, center.y),
		BPoint(center.x + arm, center.y));
	StrokeLine(BPoint(center.x, center.y - arm),
		BPoint(center.x, center.y + arm));
	PopState();

	float textLeft = frame.left + pad + PictureSize().width + roundf(10 * u);
	font_height bold;
	be_bold_font->GetHeight(&bold);
	SetFont(be_bold_font);
	SetLowColor(base);
	SetHighColor(enabled ? text : mix_color(base, text, 110));
	BString title(fData->endTitle);
	be_bold_font->TruncateString(&title, B_TRUNCATE_END,
		frame.right - pad - textLeft);
	DrawString(title.String(), BPoint(textLeft,
		roundf((frame.top + frame.bottom - bold.ascent - bold.descent) / 2
			+ bold.ascent)));
	SetFont(be_plain_font);
}


void BCardStrip::_ReservedCardStrip1() {}
void BCardStrip::_ReservedCardStrip2() {}
void BCardStrip::_ReservedCardStrip3() {}
void BCardStrip::_ReservedCardStrip4() {}


}	// namespace BAppearanceKit
