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

#include "R5ModernStyle.h"
#include "R5UI.h"
#include "Themes.h"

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
	bool		wasPressed;
	bool		pressed;
	int32		count;
	bool		filledWhenOn;

	Data(int32 initialGlyph)
		:
		glyph(initialGlyph),
		toggle(false),
		hasBar(false),
		bar(make_color(0, 0, 0, 255)),
		hover(false),
		tracking(false),
		wasPressed(false),
		pressed(false),
		count(0),
		filledWhenOn(false)
	{
	}
};


static float
px(float pixels)
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * std::max(size, 9.0f) / 12.0f);
}


// The count's pill: the small font, 3 above and below, 5 at the sides.
static BSize
count_pill_size(const BView* view, int32 count)
{
	BFont font;
	view->GetFont(&font);
	font.SetSize(roundf(font.Size() * 0.85f));
	font.SetFace(B_BOLD_FACE);
	font_height height;
	font.GetHeight(&height);
	BString text;
	text << count;
	float textHeight = ceilf(height.ascent + height.descent);
	return BSize(std::max(ceilf(font.StringWidth(text.String())) + px(10),
		textHeight + px(4)), textHeight + px(4));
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
		fData->count = archive->GetInt32("r5:count", 0);
		fData->filledWhenOn = archive->GetBool("r5:filled", false);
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
	if (status == B_OK && fData->count != 0)
		status = archive->AddInt32("r5:count", fData->count);
	if (status == B_OK && fData->filledWhenOn)
		status = archive->AddBool("r5:filled", true);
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
	// the theme's control corner: 7 at 12 points under R5 Modern, square
	// under R5 and Classic (Haiku) ("Following the controls")
	float radius = theme_corner_radius(B_THEME_CORNER_CONTROL);
	bool modern = radius > 0;
	bool filled = IsEnabled() && on && fData->filledWhenOn;
	if (filled) {
		// a chosen tab of a bottom bar: the accent itself
		SetHighColor(with_alpha(accent, 255));
		FillRoundRect(bounds, radius, radius);
	} else if (IsEnabled() && on) {
		// on as a toggle, or pressed: a tint of the accent
		SetHighColor(with_alpha(accent, dark ? 90 : 56));
		FillRoundRect(bounds, radius, radius);
	} else if (IsEnabled() && fData->hover) {
		SetHighColor(with_alpha(text, dark ? 30 : 20));
		FillRoundRect(bounds, radius, radius);
	}

	rgb_color ink = text;
	if (filled)
		ink = r5_label_color_on(with_alpha(accent, 255));
	else if (IsEnabled() && on)
		ink = dark ? blend(accent, make_color(255, 255, 255, 255), 0.55f)
			: blend(accent, text, 0.35f);
	if (!IsEnabled()) {
		// An opaque gray, not the text colour at alpha 90: app_server adds
		// up the coverage where a glyph's or a stroke's parts overlap, and
		// a translucent colour showed dark specks in the letters on glass.
		ink = blend(panel, text, 90 / 255.0f);
	}

	// The glyph or label is centred in what the count's pill leaves.
	BRect area = bounds;
	if (fData->count > 0)
		area.right -= count_pill_size(this, fData->count).width + px(5);

	float side = px(16);
	float barHeight = fData->hasBar ? px(3) : 0;
	float gap = fData->hasBar ? px(1) : 0;
	float top = floorf(bounds.top + (bounds.Height() - side - gap
		- barHeight) / 2);
	BRect content(floorf(area.left + (area.Width() - side) / 2), top,
		0, top + side);
	content.right = content.left + side;

	const BBitmap* icon = IconBitmap(B_INACTIVE_ICON_BITMAP);
	if (icon != NULL) {
		// BControl::SetIcon()'s picture and the label side by side: 5 in,
		// the picture, 5, the label. Disabled: Haiku's gray picture, when
		// the caller asked for one (B_CREATE_DISABLED_ICON_BITMAPS).
		const BBitmap* disabled = IconBitmap(
			B_INACTIVE_ICON_BITMAP | B_DISABLED_ICON_BITMAP);
		if (!IsEnabled() && disabled != NULL)
			icon = disabled;
		BRect iconBounds = icon->Bounds();
		BPoint iconAt(bounds.left + px(5), floorf(bounds.top
			+ (bounds.Height() - iconBounds.Height()) / 2));
		DrawBitmap(icon, iconAt);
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
		DrawString(Label(), BPoint(floorf(area.left
			+ (area.Width() - width) / 2), baseline));
	}

	if (fData->count > 0) {
		// The pill at the right end, inside the button (MinSize() made room).
		BSize pill = count_pill_size(this, fData->count);
		BRect pillFrame(bounds.right - px(5) - pill.width + 1,
			floorf(bounds.top + (bounds.Height() - pill.height) / 2), 0, 0);
		pillFrame.right = pillFrame.left + pill.width - 1;
		pillFrame.bottom = pillFrame.top + pill.height - 1;
		// red with white figures, on a chosen button too (the store's
		// mockup); a pill in every theme
		rgb_color countColor = ui_color(B_FAILURE_COLOR);
		SetHighColor(countColor);
		float pillRadius = floorf(pill.height / 2);
		FillRoundRect(pillFrame, pillRadius, pillRadius);
		BFont font;
		GetFont(&font);
		BFont small(font);
		small.SetSize(roundf(font.Size() * 0.85f));
		small.SetFace(B_BOLD_FACE);
		SetFont(&small, B_FONT_SIZE | B_FONT_FACE);
		font_height height;
		small.GetHeight(&height);
		BString text;
		text << fData->count;
		SetHighColor(r5_label_color_on(countColor));
		DrawString(text.String(), BPoint(floorf(pillFrame.left
				+ (pill.width - small.StringWidth(text.String())) / 2),
			floorf(pillFrame.top + (pill.height + height.ascent
				- height.descent) / 2)));
		SetFont(&font, B_FONT_SIZE | B_FONT_FACE);
	}

	if (fData->hasBar) {
		BRect bar(content.left, content.bottom + gap, content.right,
			content.bottom + gap + barHeight - 1);
		if (fData->bar.alpha == 0) {
			// opaque, as the ink: the corners of the stroke overlap
			SetHighColor(blend(panel, text, (IsEnabled() ? 110 : 50)
				/ 255.0f));
			StrokeRoundRect(bar, modern ? 2 : 0, modern ? 2 : 0);
		} else {
			rgb_color color = fData->bar;
			if (!IsEnabled())
				color.alpha = 90;
			SetHighColor(color);
			FillRoundRect(bar, modern ? 2 : 0, modern ? 2 : 0);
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
	HideToolTip();
	fData->tracking = true;
	fData->pressed = true;
	fData->wasPressed = true;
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
	if (!inside)
		fData->wasPressed = false;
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


bool
BToolButton::GetToolTipAt(BPoint point, BToolTip** _tip)
{
	if (fData != NULL && fData->wasPressed) {
		*_tip = NULL;
		return false;
	}
	return BControl::GetToolTipAt(point, _tip);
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
	const BBitmap* iconBitmap = IconBitmap(B_INACTIVE_ICON_BITMAP);
	if (fData != NULL && iconBitmap != NULL) {
		// 5, the icon, 5, the label, 7 (Haiku Mail's toolbar).
		BRect icon = iconBitmap->Bounds();
		width = px(5) + icon.Width() + 1;
		if (Label() != NULL)
			width += px(5) + ceilf(StringWidth(Label())) + px(7);
		else
			width += px(5);
		side = std::max(side, icon.Height() + 1 + px(6));
	} else if (fData != NULL && fData->glyph == 0 && Label() != NULL)
		width = std::max(side, ceilf(StringWidth(Label())) + px(12));
	if (fData != NULL && fData->count > 0) {
		BSize pill = count_pill_size(this, fData->count);
		width += pill.width + px(5);
		side = std::max(side, pill.height + px(6));
	}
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


void
BToolButton::SetCount(int32 count)
{
	if (fData == NULL || fData->count == count)
		return;
	fData->count = count;
	InvalidateLayout();
	Invalidate();
}


int32
BToolButton::Count() const
{
	return fData != NULL ? fData->count : 0;
}


void
BToolButton::SetFilledWhenOn(bool filled)
{
	if (fData == NULL || fData->filledWhenOn == filled)
		return;
	fData->filledWhenOn = filled;
	Invalidate();
}


bool
BToolButton::IsFilledWhenOn() const
{
	return fData != NULL && fData->filledWhenOn;
}


void BToolButton::_ReservedToolButton1() {}
void BToolButton::_ReservedToolButton2() {}
void BToolButton::_ReservedToolButton3() {}
void BToolButton::_ReservedToolButton4() {}


}	// namespace BAppearanceKit
