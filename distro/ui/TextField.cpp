/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "TextField.h"

#include <Button.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <TextView.h>
#include <Window.h>

#include <math.h>
#include <string.h>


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
		| B_FULL_UPDATE_ON_RESIZE),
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


void
BTextField::FrameResized(float width, float height)
{
	BControl::FrameResized(width, height);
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
	float radius = 4.0f * u;
	float ring = ring_width();
	BRect field = bounds.InsetByCopy(ring, ring);
	rgb_color parent = Parent() != NULL ? Parent()->ViewColor()
		: ui_color(B_PANEL_BACKGROUND_COLOR);
	if (parent == B_TRANSPARENT_COLOR)
		parent = ui_color(B_PANEL_BACKGROUND_COLOR);
	SetHighColor(parent);
	FillRect(bounds);

	rgb_color bg = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	rgb_color border = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		B_DARKEN_3_TINT);
	bool focus = fTextView->IsFocus() && Window() != NULL
		&& Window()->IsActive();

	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	if (focus && IsEnabled()) {
		border = accent;
		rgb_color halo = accent;
		halo.alpha = 56;
		SetHighColor(halo);
		SetPenSize(ring);
		BRect haloRect = bounds.InsetByCopy(ring / 2, ring / 2);
		StrokeRoundRect(haloRect, radius + ring / 2, radius + ring / 2);
		SetPenSize(1.0f);
	}
	rgb_color fill = IsEnabled() ? bg
		: mix_color(bg, ui_color(B_PANEL_BACKGROUND_COLOR), 128);
	fill.alpha = 255;
	SetDrawingMode(B_OP_COPY);
	SetHighColor(fill);
	FillRoundRect(field, radius, radius);
	SetDrawingMode(B_OP_ALPHA);
	SetHighColor(0, 0, 0, 20);
	StrokeLine(BPoint(field.left + radius, field.top + 1),
		BPoint(field.right - radius, field.top + 1));
	SetHighColor(border);
	StrokeRoundRect(field, radius, radius);
	SetDrawingMode(B_OP_COPY);

	if (fRightHint.Length() > 0) {
		BFont small(be_plain_font);
		small.SetSize(floorf(be_plain_font->Size() * 11.0f / 12.0f));
		BString hint(fRightHint);
		small.TruncateString(&hint, B_TRUNCATE_MIDDLE, bounds.Width() / 2);
		font_height height;
		small.GetHeight(&height);
		SetFont(&small);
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
	return BSize(140.0f * u, floorf((fCompact ? 30.0f : 38.0f) * u)
		+ 2 * ring_width() - 1);
}


BSize
BTextField::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


BSize
BTextField::PreferredSize()
{
	return BSize(240.0f * unit(), MinSize().height);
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
