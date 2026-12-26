/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "TextField.h"

#include "FieldFrame.h"

#include <Bitmap.h>
#include <Button.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <TextView.h>
#include <Window.h>

#include <math.h>
#include <string.h>

#include <algorithm>


namespace BAppearanceKit {


static float
unit()
{
	// One mockup pixel. The mockup is drawn for a 12 point system font.
	return be_plain_font->Size() / 12.0f;
}


static BFont
field_font()
{
	BFont font(be_plain_font);
	font.SetSize(floorf(be_plain_font->Size() * 14.0f / 12.0f + 0.5f));
	return font;
}


static float
ring_width()
{
	return floorf(2.0f * unit() + 0.5f);
}


static rgb_color
hint_color()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 140);
}


class BTextField::FieldTextView : public BTextView {
public:
	FieldTextView(BTextField* field)
		:
		BTextView(BRect(0, 0, 100, 20), "text", BRect(0, 0, 100, 20),
			B_FOLLOW_NONE, B_WILL_DRAW | B_NAVIGABLE),
		fField(field)
	{
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
		BFont font = field_font();
		SetFontAndColor(&font, B_FONT_ALL, &text);
		SetWordWrap(false);
		MakeResizable(false);
		SetMaxBytes(200);
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && bytes[0] == B_ENTER) {
			fField->EditingDone();
			if (Window() != NULL && Window()->DefaultButton() != NULL
				&& Window()->DefaultButton()->IsEnabled()) {
				Window()->DefaultButton()->Invoke();
			}
			return;
		}
		if (numBytes == 1 && bytes[0] == B_TAB) {
			BView::KeyDown(bytes, numBytes);
			return;
		}
		BTextView::KeyDown(bytes, numBytes);
	}

	virtual void MakeFocus(bool focus = true)
	{
		bool had = IsFocus();
		BTextView::MakeFocus(focus);
		if (had && !focus)
			fField->EditingDone();
		if (focus && !had)
			SelectAll();
		fField->Invalidate();
	}

	virtual void Draw(BRect updateRect)
	{
		BTextView::Draw(updateRect);
		if (TextLength() > 0)
			return;
		const char* placeholder = fField->Placeholder();
		if (placeholder == NULL || placeholder[0] == '\0')
			return;
		BFont font = field_font();
		font_height height;
		font.GetHeight(&height);
		PushState();
		SetFont(&font);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(hint_color());
		DrawString(placeholder, BPoint(TextRect().left + 1,
			TextRect().top + height.ascent));
		PopState();
	}

protected:
	virtual void InsertText(const char* text, int32 length, int32 offset,
		const text_run_array* runs)
	{
		BString clean;
		clean.SetTo(text, length);
		clean.ReplaceAll('\n', ' ');
		clean.ReplaceAll('\r', ' ');
		BTextView::InsertText(clean.String(), clean.Length(), offset, runs);
		fField->TextChanged();
		Invalidate();
	}

	virtual void DeleteText(int32 from, int32 to)
	{
		BTextView::DeleteText(from, to);
		fField->TextChanged();
		Invalidate();
	}

private:
	BTextField*		fField;
};


BTextField::BTextField(const char* name, BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_FRAME_EVENTS
		| B_FULL_UPDATE_ON_RESIZE | B_TRANSPARENT_BACKGROUND),
	fTextView(NULL),
	fModification(NULL),
	fCompact(false)
{
	SetViewColor(B_TRANSPARENT_COLOR);
	fTextView = new FieldTextView(this);
	AddChild(fTextView);
}


BTextField::~BTextField()
{
	delete fModification;
}


const char*
BTextField::Text() const
{
	return fTextView->Text();
}


void
BTextField::SetText(const char* text)
{
	fLastSent = text != NULL ? text : "";
	fTextView->SetText(text != NULL ? text : "");
	Invalidate();
}


BTextView*
BTextField::TextView() const
{
	return fTextView;
}


void
BTextField::SetPlaceholder(const char* text)
{
	fPlaceholder = text;
	fTextView->Invalidate();
}


const char*
BTextField::Placeholder() const
{
	return fPlaceholder.String();
}


void
BTextField::SetRightHint(const char* text)
{
	if (fRightHint == text)
		return;
	fRightHint = text;
	_LayoutText();
	Invalidate();
}


const char*
BTextField::RightHint() const
{
	return fRightHint.String();
}


void
BTextField::SetModificationMessage(BMessage* message)
{
	delete fModification;
	fModification = message;
}


void
BTextField::SetCompact(bool compact)
{
	if (fCompact == compact)
		return;
	fCompact = compact;
	InvalidateLayout();
}


bool
BTextField::IsCompact() const
{
	return fCompact;
}


/*!	Where the rect the control look draws the frame in sits inside the
	bounds. Named after BControlLook::GetFrameInsets(); here it is the
	frame's place inside the bounds, not the content's inside the frame.
	Added 12 Dec 2026 (#5321).
*/
void
BTextField::GetFrameInsets(float* _left, float* _top, float* _right,
	float* _bottom) const
{
	float inset = field_frame_inset();
	if (_left != NULL)
		*_left = inset;
	if (_top != NULL)
		*_top = inset;
	if (_right != NULL)
		*_right = inset;
	if (_bottom != NULL)
		*_bottom = inset;
}


void
BTextField::TextChanged()
{
	if (fModification != NULL && Window() != NULL)
		Invoke(fModification);
}


void
BTextField::EditingDone()
{
	if (fLastSent == Text())
		return;
	fLastSent = Text();
	if (Message() != NULL)
		Invoke();
}


void
BTextField::AttachedToWindow()
{
	BControl::AttachedToWindow();
	_LayoutText();
}


status_t
BTextField::SetIcon(const BBitmap* icon, uint32 flags)
{
	status_t status = BControl::SetIcon(icon, flags);
	_LayoutText();
	Invalidate();
	return status;
}


void
BTextField::FrameResized(float width, float height)
{
	BControl::FrameResized(width, height);
	_LayoutText();
}


/*!	FrameResized() can wait behind other messages. Until then the text view
	would keep its old width and cover the hint at the right.
*/
void
BTextField::DoLayout()
{
	BControl::DoLayout();
	_LayoutText();
}


void
BTextField::_LayoutText()
{
	BRect bounds = Bounds();
	if (bounds.Width() <= 0 || bounds.Height() <= 0)
		return;
	float u = unit();
	float left = ring_width() + 10.0f * u;
	float right = ring_width() + 10.0f * u;
	// SetIcon(): the picture, then 8 to the text (the store's .field gap)
	const BBitmap* icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
	if (icon != NULL)
		left += icon->Bounds().Width() + 1 + 8.0f * u;
	if (fRightHint.Length() > 0) {
		BFont small(be_plain_font);
		small.SetSize(floorf(be_plain_font->Size() * 11.0f / 12.0f));
		float hint = small.StringWidth(fRightHint.String()) + 8.0f * u;
		if (hint > bounds.Width() / 2)
			hint = bounds.Width() / 2;
		right += hint;
	}
	BFont font = field_font();
	font_height height;
	font.GetHeight(&height);
	float textHeight = ceilf(height.ascent + height.descent + height.leading);
	float top = floorf((bounds.Height() - textHeight) / 2);
	float width = bounds.Width() - left - right;
	if (width < 10)
		width = 10;
	fTextView->MoveTo(left, top);
	fTextView->ResizeTo(width, textHeight);
	fTextView->SetTextRect(BRect(0, 0, width, textHeight));
}


void
BTextField::Draw(BRect updateRect)
{
	(void)updateRect;
	// The frame of BPasswordControl, without the eye.
	BRect bounds = Bounds();
	float u = unit();
	float ring = ring_width();
	BRect field = bounds.InsetByCopy(ring, ring);
	// Around the frame the parent shows, glass too, as in
	// BPasswordControl (B_TRANSPARENT_BACKGROUND).

	bool focus = fTextView->IsFocus() && Window() != NULL
		&& Window()->IsActive();
	uint32 flags = 0;
	if (!IsEnabled())
		flags |= BControlLook::B_DISABLED;
	if (focus)
		flags |= BControlLook::B_FOCUSED;
	draw_field_frame(this, bounds, flags);

	// SetIcon(): 1:1 at the left, centred in height (the gray copy when
	// disabled, if BControl made one)
	const BBitmap* icon = IconBitmap(IsEnabled() ? B_INACTIVE_ICON_BITMAP
		: B_DISABLED_ICON_BITMAP);
	if (icon == NULL)
		icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
	if (icon != NULL) {
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		float iconTop = floorf(bounds.top + (bounds.Height() - icon->Bounds().Height()) / 2);
		DrawBitmap(icon, BPoint(floorf(field.left + 10.0f * u), iconTop));
		PopState();
	}

	if (fRightHint.Length() > 0) {
		BFont small(be_plain_font);
		small.SetSize(floorf(be_plain_font->Size() * 11.0f / 12.0f));
		BString hint(fRightHint);
		small.TruncateString(&hint, B_TRUNCATE_MIDDLE, bounds.Width() / 2);
		font_height height;
		small.GetHeight(&height);
		SetFont(&small);
		rgb_color bg = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color fill = IsEnabled() ? bg
			: mix_color(bg, ui_color(B_PANEL_BACKGROUND_COLOR), 128);
		fill.alpha = 255;
		SetLowColor(fill);
		SetHighColor(hint_color());
		float x = field.right - 10.0f * u - small.StringWidth(hint.String());
		float y = floorf(bounds.top + (bounds.Height() + height.ascent
			- height.descent) / 2);
		DrawString(hint.String(), BPoint(x, y));
	}
}


void
BTextField::MouseDown(BPoint where)
{
	(void)where;
	if (IsEnabled())
		fTextView->MakeFocus(true);
}


void
BTextField::MakeFocus(bool focus)
{
	fTextView->MakeFocus(focus);
}


void
BTextField::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED) {
		_ApplyColors();
		return;
	}
	BControl::MessageReceived(message);
}


void
BTextField::_ApplyColors()
{
	bool enabled = IsEnabled();
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	if (!enabled)
		text = mix_color(text, ui_color(B_DOCUMENT_BACKGROUND_COLOR), 128);
	rgb_color bg = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	if (!enabled)
		bg = mix_color(bg, ui_color(B_PANEL_BACKGROUND_COLOR), 128);
	fTextView->SetViewColor(bg);
	fTextView->SetLowColor(bg);
	BFont font = field_font();
	fTextView->SetFontAndColor(&font, B_FONT_ALL, &text);
	fTextView->Invalidate();
	Invalidate();
}


void
BTextField::SetEnabled(bool enabled)
{
	if (enabled == IsEnabled())
		return;
	BControl::SetEnabled(enabled);
	fTextView->MakeEditable(enabled);
	fTextView->MakeSelectable(enabled);
	_ApplyColors();
}


void
BTextField::WindowActivated(bool active)
{
	BControl::WindowActivated(active);
	Invalidate();
}


BSize
BTextField::MinSize()
{
	float u = unit();
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(140.0f * u,
		floorf((fCompact ? 30.0f : 38.0f) * u) + 2 * ring_width() - 1));
}


BSize
BTextField::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, MinSize().height));
}


BSize
BTextField::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(std::max(240.0f * unit(), MinSize().width), MinSize().height));
}


void
BTextField::_ReservedTextField1()
{
}


void
BTextField::_ReservedTextField2()
{
}


void
BTextField::_ReservedTextField3()
{
}


void
BTextField::_ReservedTextField4()
{
}


}	// namespace BAppearanceKit
