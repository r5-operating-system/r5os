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


#include "ToolButton.h"

#include <Bitmap.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <String.h>
#include <Window.h>

#include <R5Icons.h>

#include <algorithm>
#include <math.h>
#include <new>


namespace BAppearanceKit {


static const char* kClassName = "BAppearanceKit::BToolButton";


struct BToolButton::Data {
	int32		glyph;
	bool		toggle;
	bool		hasBar;
	rgb_color	bar;
	bool		hover;
	bool		tracking;
	bool		pressed;
	BBitmap*	icon;
	BBitmap*	fadedIcon;

	Data(int32 initialGlyph)
		:
		glyph(initialGlyph),
		toggle(false),
		hasBar(false),
		bar(make_color(0, 0, 0, 255)),
		hover(false),
		tracking(false),
		pressed(false),
		icon(NULL),
		fadedIcon(NULL)
	{
	}

	~Data()
	{
		delete icon;
		delete fadedIcon;
	}
};


static float
px(float pixels)
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * std::max(size, 9.0f) / 12.0f);
}


static rgb_color
with_alpha(rgb_color color, uint8 alpha)
{
	color.alpha = alpha;
	return color;
}


static rgb_color
blend(const rgb_color& from, const rgb_color& to, float amount)
{
	rgb_color color;
	color.red = (uint8)roundf(from.red + (to.red - from.red) * amount);
	color.green = (uint8)roundf(from.green + (to.green - from.green) * amount);
	color.blue = (uint8)roundf(from.blue + (to.blue - from.blue) * amount);
	color.alpha = 255;
	return color;
}


BToolButton::BToolButton(const char* name, int32 glyph, BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW),
	fData(new(std::nothrow) Data(glyph))
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BToolButton::BToolButton(const char* name, const char* label,
	BMessage* message)
	:
	BControl(name, label, message, B_WILL_DRAW),
	fData(new(std::nothrow) Data(0))
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BToolButton::BToolButton(BMessage* archive)
	:
	BControl(archive),
	fData(new(std::nothrow) Data(archive != NULL
		? archive->GetInt32("r5:glyph", 0) : 0))
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData == NULL)
		return;
	if (archive != NULL) {
		fData->toggle = archive->GetBool("r5:toggle", false);
		fData->hasBar = archive->FindColor("r5:bar", &fData->bar) == B_OK;
	}
}


BToolButton::~BToolButton()
{
	delete fData;
}


BArchivable*
BToolButton::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kClassName))
		return NULL;
	return new BToolButton(archive);
}


status_t
BToolButton::Archive(BMessage* archive, bool deep) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	status_t status = BControl::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kClassName) != B_OK)
		status = archive->AddString("class", kClassName);
	if (status == B_OK)
		status = archive->AddInt32("r5:glyph", fData->glyph);
	if (status == B_OK)
		status = archive->AddBool("r5:toggle", fData->toggle);
	if (status == B_OK && fData->hasBar)
		status = archive->AddColor("r5:bar", fData->bar);
	return status;
}


void
BToolButton::SetGlyph(int32 glyph)
{
	if (fData == NULL || fData->glyph == glyph)
		return;
	// A glyph and a label have other sizes.
	bool relayout = (fData->glyph == 0) != (glyph == 0);
	fData->glyph = glyph;
	if (relayout)
		InvalidateLayout();
	Invalidate();
}


int32
BToolButton::Glyph() const
{
	return fData != NULL ? fData->glyph : 0;
}


void
BToolButton::SetToggle(bool toggle)
{
	if (fData != NULL)
		fData->toggle = toggle;
}


bool
BToolButton::IsToggle() const
{
	return fData != NULL && fData->toggle;
}


void
BToolButton::SetColorBar(rgb_color color)
{
	if (fData == NULL)
		return;
	if (fData->hasBar && fData->bar == color)
		return;
	fData->hasBar = true;
	fData->bar = color;
	Invalidate();
}


void
BToolButton::RemoveColorBar()
{
	if (fData == NULL || !fData->hasBar)
		return;
	fData->hasBar = false;
	Invalidate();
}


void
BToolButton::SetIcon(const BBitmap* icon)
{
	if (fData == NULL)
		return;
	delete fData->icon;
	delete fData->fadedIcon;
	fData->icon = NULL;
	fData->fadedIcon = NULL;
	if (icon != NULL && icon->IsValid()) {
		fData->icon = new(std::nothrow) BBitmap(icon->Bounds(), B_RGBA32);
		fData->fadedIcon = new(std::nothrow) BBitmap(icon->Bounds(),
			B_RGBA32);
		if (fData->icon != NULL && fData->icon->ImportBits(icon) != B_OK) {
			delete fData->icon;
			fData->icon = NULL;
		}
		if (fData->icon == NULL || fData->fadedIcon == NULL
			|| fData->fadedIcon->ImportBits(fData->icon) != B_OK) {
			delete fData->fadedIcon;
			fData->fadedIcon = NULL;
		} else {
			// The disabled picture: the same at about a third of its alpha,
			// as the label.
			uint8* bits = (uint8*)fData->fadedIcon->Bits();
			int32 length = fData->fadedIcon->BitsLength();
			for (int32 index = 3; index < length; index += 4)
				bits[index] = (uint8)(bits[index] * 90 / 255);
		}
	}
	InvalidateLayout();
	Invalidate();
}


void
BToolButton::AttachedToWindow()
{
	BControl::AttachedToWindow();
	// Erased at alpha 0 on glass; everything visible is drawn with alpha.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	SetFlags(Flags() & ~B_NAVIGABLE);
}


void
BToolButton::Draw(BRect updateRect)
{
	(void)updateRect;
	if (fData == NULL)
		return;
	BRect bounds = Bounds();
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	bool dark = panel.IsDark();

	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	bool on = Value() == B_CONTROL_ON || fData->pressed;
	float radius = px(7);
	if (IsEnabled() && on) {
		// on as a toggle, or pressed: a tint of the accent
		SetHighColor(with_alpha(accent, dark ? 90 : 56));
		FillRoundRect(bounds, radius, radius);
	} else if (IsEnabled() && fData->hover) {
		SetHighColor(with_alpha(text, dark ? 30 : 20));
		FillRoundRect(bounds, radius, radius);
	}

	rgb_color ink = text;
	if (IsEnabled() && on)
		ink = dark ? blend(accent, make_color(255, 255, 255, 255), 0.55f)
			: blend(accent, text, 0.35f);
	if (!IsEnabled())
		ink = with_alpha(text, 90);

	float side = px(16);
	float barHeight = fData->hasBar ? px(3) : 0;
	float gap = fData->hasBar ? px(1) : 0;
	float top = floorf(bounds.top + (bounds.Height() - side - gap
		- barHeight) / 2);
	BRect content(floorf(bounds.left + (bounds.Width() - side) / 2), top,
		0, top + side);
	content.right = content.left + side;

	if (fData->icon != NULL) {
		// Icon and label side by side: 5 in, the icon, 5, the label.
		BRect iconBounds = fData->icon->Bounds();
		BPoint iconAt(bounds.left + px(5), floorf(bounds.top
			+ (bounds.Height() - iconBounds.Height()) / 2));
		DrawBitmap(IsEnabled() || fData->fadedIcon == NULL
			? fData->icon : fData->fadedIcon, iconAt);
		if (Label() != NULL) {
			font_height height;
			GetFontHeight(&height);
			float baseline = floorf(bounds.top + (bounds.Height() + 1
				+ height.ascent - height.descent) / 2);
			SetHighColor(ink);
			DrawString(Label(), BPoint(iconAt.x + iconBounds.Width() + 1
				+ px(5), baseline));
		}
	} else if (fData->glyph != 0) {
		r5_glyph_draw(this, (r5_glyph)fData->glyph, content, ink);
		// r5_glyph_draw keeps the state; the mode is ours again
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	} else if (Label() != NULL) {
		font_height height;
		GetFontHeight(&height);
		float width = StringWidth(Label());
		float baseline = floorf(content.top + (side + height.ascent
			- height.descent) / 2);
		SetHighColor(ink);
		DrawString(Label(), BPoint(floorf(bounds.left
			+ (bounds.Width() - width) / 2), baseline));
	}

	if (fData->hasBar) {
		BRect bar(content.left, content.bottom + gap, content.right,
			content.bottom + gap + barHeight - 1);
		if (fData->bar.alpha == 0) {
			SetHighColor(with_alpha(text, IsEnabled() ? 110 : 50));
			StrokeRoundRect(bar, 2, 2);
		} else {
			rgb_color color = fData->bar;
			if (!IsEnabled())
				color.alpha = 90;
			SetHighColor(color);
			FillRoundRect(bar, 2, 2);
		}
	}
}


void
BToolButton::MouseDown(BPoint where)
{
	(void)where;
	if (!IsEnabled() || fData == NULL)
		return;
	// Only the primary button presses it, as a BButton.
	int32 buttons = 0;
	if (Window() != NULL && Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	if (buttons != 0 && (buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
		return;
	fData->tracking = true;
	fData->pressed = true;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
	Invalidate();
}


void
BToolButton::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	(void)dragMessage;
	if (fData == NULL)
		return;
	bool inside = Bounds().Contains(where)
		&& transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW;
	bool pressed = fData->tracking && inside;
	if (inside != fData->hover || pressed != fData->pressed) {
		fData->hover = inside;
		fData->pressed = pressed;
		Invalidate();
	}
}


void
BToolButton::MouseUp(BPoint where)
{
	if (fData == NULL || !fData->tracking)
		return;
	fData->tracking = false;
	fData->pressed = false;
	bool inside = Bounds().Contains(where);
	fData->hover = inside;
	if (inside && IsEnabled()) {
		if (fData->toggle)
			SetValue(Value() == B_CONTROL_ON ? B_CONTROL_OFF : B_CONTROL_ON);
		Invoke();
	}
	Invalidate();
}


void
BToolButton::SetValue(int32 value)
{
	if (value != Value()) {
		BControl::SetValueNoUpdate(value);
		Invalidate();
	}
}


void
BToolButton::SetEnabled(bool enabled)
{
	if (fData != NULL && !enabled) {
		fData->hover = false;
		fData->pressed = false;
		fData->tracking = false;
	}
	BControl::SetEnabled(enabled);
}


BSize
BToolButton::MinSize()
{
	float side = px(28);
	float width = side;
	if (fData != NULL && fData->icon != NULL) {
		// 5, the icon, 5, the label, 7 (Haiku Mail's toolbar).
		BRect icon = fData->icon->Bounds();
		width = px(5) + icon.Width() + 1;
		if (Label() != NULL)
			width += px(5) + ceilf(StringWidth(Label())) + px(7);
		else
			width += px(5);
		side = std::max(side, icon.Height() + 1 + px(6));
	} else if (fData != NULL && fData->glyph == 0 && Label() != NULL)
		width = std::max(side, ceilf(StringWidth(Label())) + px(12));
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(width, side));
}


BSize
BToolButton::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), MinSize());
}


BSize
BToolButton::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), MinSize());
}


void BToolButton::_ReservedToolButton1() {}
void BToolButton::_ReservedToolButton2() {}
void BToolButton::_ReservedToolButton3() {}
void BToolButton::_ReservedToolButton4() {}


}	// namespace BAppearanceKit
