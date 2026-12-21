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


#include "AccentButton.h"

#include "CardDrawing.h"
#include "R5ModernStyle.h"

#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>


namespace BAppearanceKit {


static const char* kAccentButtonClassName = "BAppearanceKit::BAccentButton";


// One mockup pixel. The design is drawn for a 12 point system font.
static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static rgb_color
accent_label_color(rgb_color fill)
{
	// White on a dark fill, black on a light one.
	int32 luma = (fill.red * 299 + fill.green * 587 + fill.blue * 114) / 1000;
	return luma > 170 ? make_color(20, 20, 20) : make_color(255, 255, 255);
}


BAccentButton::BAccentButton(const char* name, const char* label,
	BMessage* message)
	:
	BButton(name, label, message, B_WILL_DRAW | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE | B_TRANSPARENT_BACKGROUND),
	fHover(false)
{
	// Only here: _Init() runs again on a font change and must keep
	// SetDestructive().
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	_Init();
}


BAccentButton::BAccentButton(BMessage* archive)
	:
	BButton(archive),
	fHover(false)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	_Init();
	if (archive != NULL && archive->GetBool("r5:destructive", false))
		_reserved[0] = 1;
}


BAccentButton::~BAccentButton()
{
}


BArchivable*
BAccentButton::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kAccentButtonClassName))
		return NULL;
	return new(std::nothrow) BAccentButton(archive);
}


status_t
BAccentButton::Archive(BMessage* archive, bool deep) const
{
	status_t status = BButton::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kAccentButtonClassName) != B_OK)
		status = archive->AddString("class", kAccentButtonClassName);
	if (status == B_OK && IsDestructive())
		status = archive->AddBool("r5:destructive", true);
	return status;
}


void
BAccentButton::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = _FaceFrame();
	float u = unit();
	// Round in R5 Modern, 7 at 12 points as R5 Modern's own buttons
	// (theme_corner_radius(B_THEME_CORNER_CONTROL)); square in the R5 and
	// Classic looks, as the other buttons and the cards there.
	float radius = r5ui_modern_controls() ? roundf(7.0f * u) : 0.0f;

	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	if (IsDestructive()) {
		// The installer mockup's ".btn.red": #d92d2d, B_FAILURE_COLOR's red.
		accent = ui_color(B_FAILURE_COLOR);
	}
	rgb_color fill = accent;
	if (!IsEnabled())
		fill = mix_color(accent, panel, 110);
	else if (Value() == B_CONTROL_ON)
		fill = tint_color(accent, 1.16f);
	else if (fHover)
		fill = tint_color(accent, 1.07f);
	rgb_color border = tint_color(fill, 1.12f);

	// The corners show the parent: the view has a transparent background.
	// The border as a filled ring: a 1 px stroke spread the arcs over two
	// pixel rows, so the corners were paler than the sides.
	r5ui_fill_framed(this, bounds, radius, border, fill);

	if (IsEnabled() && Value() != B_CONTROL_ON) {
		// The soft light along the top edge.
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(255, 255, 255, 64);
		float inset = std::max(radius, 1.0f);
		StrokeLine(BPoint(bounds.left + inset, bounds.top + 1),
			BPoint(bounds.right - inset, bounds.top + 1));
		SetDrawingMode(B_OP_COPY);
	}

	if (IsFocus() && Window() != NULL && Window()->IsActive()) {
		// White at 150 over the face, filled so the arcs match the sides.
		BRect ring = bounds.InsetByCopy(2.0f * u, 2.0f * u);
		float ringRadius = std::max(radius - 1, 0.0f);
		r5ui_fill_framed(this, ring, ringRadius,
			mix_color(fill, make_color(255, 255, 255), 150), fill);
	}

	const char* label = Label();
	if (label == NULL || label[0] == '\0')
		return;

	BFont font;
	GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	float width = font.StringWidth(label);
	BPoint where(floorf(bounds.left + (bounds.Width() - width) / 2 + 0.5f),
		floorf(bounds.top + (bounds.Height() - height.ascent
			- height.descent) / 2 + height.ascent + 0.5f));

	rgb_color text = accent_label_color(accent);
	if (!IsEnabled())
		text = mix_color(text, fill, 140);
	SetHighColor(text);
	SetLowColor(fill);
	SetDrawingMode(B_OP_OVER);
	DrawString(label, where);
	SetDrawingMode(B_OP_COPY);
}


void
BAccentButton::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	bool hover = transit == B_ENTERED_VIEW || transit == B_INSIDE_VIEW;
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
	BButton::MouseMoved(where, transit, dragMessage);
}


void
BAccentButton::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	else if (message->what == B_FONTS_UPDATED) {
		_Init();
		InvalidateLayout();
		Invalidate();
	}
	BButton::MessageReceived(message);
}


void
BAccentButton::GetPreferredSize(float* width, float* height)
{
	// As high as a plain BButton with the same label font, so an accent
	// button and the buttons beside it line up (owner, 7 Dec 2026; it was
	// 38 pixels at a 12 point font, taller than the others).
	float buttonWidth = 0;
	float buttonHeight = 0;
	BButton::GetPreferredSize(&buttonWidth, &buttonHeight);
	float u = unit();
	BFont font;
	GetFont(&font);
	const char* label = Label();
	float labelWidth = label != NULL ? font.StringWidth(label) : 0;
	if (width != NULL)
		*width = std::max(ceilf(labelWidth + 40.0f * u), buttonWidth);
	if (height != NULL)
		*height = buttonHeight;
}


BSize
BAccentButton::MinSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(width, height));
}


BSize
BAccentButton::MaxSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), BSize(width, height));
}


BSize
BAccentButton::PreferredSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(width, height));
}


void
BAccentButton::_Init()
{
	SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
	SetViewColor(B_TRANSPARENT_COLOR);
	// The label is bold, one step larger than body text (14 on 12).
	BFont font(be_bold_font);
	font.SetSize(floorf(be_plain_font->Size() * 14.0f / 12.0f + 0.5f));
	SetFont(&font);
}


// Where a plain BButton of this size draws its border: inside the control
// look's button frame, less the one pixel edge outside that border. The
// face fills this, so an accent button looks as high as a plain one that
// has the same frame.
BRect
BAccentButton::_FaceFrame() const
{
	BRect frame = Bounds();
	if (be_control_look == NULL)
		return frame;
	float left = 0;
	float top = 0;
	float right = 0;
	float bottom = 0;
	be_control_look->GetFrameInsets(BControlLook::B_BUTTON_FRAME, 0, left,
		top, right, bottom);
	frame.left += std::max(left - 1, 0.0f);
	frame.top += std::max(top - 1, 0.0f);
	frame.right -= std::max(right - 1, 0.0f);
	frame.bottom -= std::max(bottom - 1, 0.0f);
	return frame;
}


void
BAccentButton::SetDestructive(bool destructive)
{
	uint32 value = destructive ? 1 : 0;
	if (_reserved[0] == value)
		return;
	_reserved[0] = value;
	Invalidate();
}


bool
BAccentButton::IsDestructive() const
{
	return _reserved[0] != 0;
}


void
BAccentButton::_ReservedAccentButton1()
{
}


void
BAccentButton::_ReservedAccentButton2()
{
}


void
BAccentButton::_ReservedAccentButton3()
{
}


void
BAccentButton::_ReservedAccentButton4()
{
}


}	// namespace BAppearanceKit
