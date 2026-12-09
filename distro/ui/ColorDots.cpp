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
 *
 * The drawing is the accent control of the Theme page (ThemeModule.cpp,
 * 23 Nov 2026), moved here when the Wallpaper page became its second user.
 */


#include "ColorDots.h"

#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <vector>


namespace BAppearanceKit {


static const char* kClassName = "BAppearanceKit::BColorDots";


struct BColorDots::Data {
	std::vector<rgb_color>	colors;
};


static float
px(float pixels)
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * std::max(size, 9.0f) / 12.0f);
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


BColorDots::BColorDots(const char* name, BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_NAVIGABLE),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	BControl::SetValue(-1);
}


BColorDots::BColorDots(BMessage* archive)
	:
	BControl(archive),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (archive == NULL || fData == NULL)
		return;
	const void* data = NULL;
	ssize_t size = 0;
	for (int32 index = 0; archive->FindData("r5:color", B_RGB_COLOR_TYPE,
			index, &data, &size) == B_OK; index++) {
		if (size == (ssize_t)sizeof(rgb_color))
			fData->colors.push_back(*(const rgb_color*)data);
	}
}


BColorDots::~BColorDots()
{
	delete fData;
}


BArchivable*
BColorDots::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kClassName))
		return NULL;
	return new BColorDots(archive);
}


status_t
BColorDots::Archive(BMessage* archive, bool deep) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	status_t status = BControl::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kClassName) != B_OK)
		status = archive->AddString("class", kClassName);
	for (uint32 index = 0; status == B_OK && index < fData->colors.size();
			index++) {
		status = archive->AddData("r5:color", B_RGB_COLOR_TYPE,
			&fData->colors[index], sizeof(rgb_color));
	}
	return status;
}


void
BColorDots::SetColors(const rgb_color* colors, int32 count)
{
	if (fData == NULL)
		return;
	fData->colors.clear();
	for (int32 index = 0; colors != NULL && index < count; index++)
		fData->colors.push_back(colors[index]);
	if (Value() >= CountColors())
		BControl::SetValue(-1);
	InvalidateLayout();
	Invalidate();
}


int32
BColorDots::CountColors() const
{
	return fData != NULL ? (int32)fData->colors.size() : 0;
}


rgb_color
BColorDots::ColorAt(int32 index) const
{
	if (index < 0 || index >= CountColors())
		return make_color(0, 0, 0);
	return fData->colors[index];
}


int32
BColorDots::SelectColor(rgb_color color)
{
	int32 found = -1;
	for (int32 index = 0; index < CountColors(); index++) {
		rgb_color dot = fData->colors[index];
		if (dot.red == color.red && dot.green == color.green
			&& dot.blue == color.blue) {
			found = index;
			break;
		}
	}
	BControl::SetValue(found);
	return found;
}


void
BColorDots::SetValue(int32 value)
{
	if (value < -1 || value >= CountColors())
		value = -1;
	BControl::SetValue(value);
}


void
BColorDots::AttachedToWindow()
{
	BControl::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


BRect
BColorDots::_Dot(int32 index) const
{
	float side = px(20);
	float x = px(4) + index * (side + px(8));
	return BRect(x, px(4), x + side - 1, px(4) + side - 1);
}


BSize
BColorDots::PreferredSize()
{
	if (CountColors() == 0)
		return BSize(px(28), px(28));
	BRect last = _Dot(CountColors() - 1);
	return BSize(last.right + px(4), last.bottom + px(4));
}


BSize
BColorDots::MinSize()
{
	return PreferredSize();
}


BSize
BColorDots::MaxSize()
{
	// An explicit maximum (a row that fills its column) wins.
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), PreferredSize());
}


void
BColorDots::Draw(BRect updateRect)
{
	(void)updateRect;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	for (int32 i = 0; i < CountColors(); i++) {
		BRect dot = _Dot(i);
		rgb_color color = fData->colors[i];
		color.alpha = 255;
		if (!IsEnabled())
			color = blend(panel, color, 0.4f);
		// The focus ring is a filled circle 1 px outside the selection
		// ring, drawn first: a 1 px StrokeEllipse() left its arcs pale.
		bool focusRing = IsFocus() && Window() != NULL
			&& Window()->IsActive()
			&& (Value() == i || (Value() < 0 && i == 0));
		if (focusRing) {
			BRect ring(dot);
			ring.InsetBy(-px(4) - 1, -px(4) - 1);
			SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
			FillEllipse(BRect(ring.left, ring.top, ring.right + 1,
				ring.bottom + 1));
			if (Value() != i) {
				ring.InsetBy(1, 1);
				SetHighColor(panel);
				FillEllipse(BRect(ring.left, ring.top, ring.right + 1,
					ring.bottom + 1));
			}
		}
		if (Value() == i) {
			// box-shadow: 0 0 0 2px card, 0 0 0 4px colour
			BRect ring(dot);
			ring.InsetBy(-px(4), -px(4));
			SetHighColor(color);
			FillEllipse(BRect(ring.left, ring.top, ring.right + 1,
				ring.bottom + 1));
			ring.InsetBy(px(2), px(2));
			SetHighColor(panel);
			FillEllipse(BRect(ring.left, ring.top, ring.right + 1,
				ring.bottom + 1));
		}
		BRect face(dot.left, dot.top, dot.right + 1, dot.bottom + 1);
		// A very light dot (white) needs an edge to be seen on a light
		// panel; the others are drawn as the Theme page always drew them.
		// The edge is filled under the dot, so it is as even as the sides.
		if (color.red + color.green + color.blue > 3 * 220) {
			SetHighColor(tint_color(panel, B_DARKEN_2_TINT));
			FillEllipse(face);
			face.InsetBy(1, 1);
		}
		SetHighColor(color);
		FillEllipse(face);
	}
	SetDrawingMode(B_OP_COPY);
}


void
BColorDots::_Choose(int32 index)
{
	if (index < 0 || index >= CountColors() || index == Value())
		return;
	SetValue(index);
	Invoke();
}


void
BColorDots::MouseDown(BPoint where)
{
	if (!IsEnabled())
		return;
	for (int32 i = 0; i < CountColors(); i++) {
		BRect hit(_Dot(i));
		hit.InsetBy(-px(3), -px(3));
		if (hit.Contains(where)) {
			_Choose(i);
			return;
		}
	}
}


void
BColorDots::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1 && bytes[0] == B_LEFT_ARROW) {
		_Choose(Value() <= 0 ? 0 : Value() - 1);
		return;
	}
	if (numBytes == 1 && bytes[0] == B_RIGHT_ARROW) {
		_Choose(Value() + 1);
		return;
	}
	BControl::KeyDown(bytes, numBytes);
}


void
BColorDots::MakeFocus(bool focus)
{
	BControl::MakeFocus(focus);
	Invalidate();
}


void BColorDots::_ReservedColorDots1() {}
void BColorDots::_ReservedColorDots2() {}
void BColorDots::_ReservedColorDots3() {}
void BColorDots::_ReservedColorDots4() {}


}	// namespace BAppearanceKit
