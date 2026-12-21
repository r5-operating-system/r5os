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
 * The drawing is the Mode and Arrows control of the Theme page
 * (ThemeModule.cpp, 23 Nov 2026), moved here when Writan became its second
 * user (docs/design/WRITAN.md, round 1 decisions).
 */


#include "SegmentedControl.h"

#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <String.h>
#include <Window.h>

#include <R5Icons.h>

#include "CardDrawing.h"
#include "R5ModernStyle.h"
#include "Themes.h"

#include <algorithm>
#include <math.h>
#include <new>
#include <vector>


namespace BAppearanceKit {


static const char* kClassName = "BAppearanceKit::BSegmentedControl";

static const rgb_color kWhite = { 255, 255, 255, 255 };
static const rgb_color kInk = { 15, 23, 42, 255 };


struct Segment {
	BString		label;
	int32		glyph;
	bool		enabled;
};


struct BSegmentedControl::Data {
	std::vector<Segment>	segments;
	segmented_control_size	size;
	BFont					chosenFont;
	bool					hasChosenFont;
	bool					equal;
	bool					accent;
};


static float
px(float pixels)
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * std::max(size, 9.0f) / 12.0f);
}


/*!	A corner of \a pixels at 12 points under R5 Modern, and square under R5
	and Classic (Haiku), as theme_corner_radius() (docs/LIBR5.md, "Following
	the controls").
*/
static float
corner(float pixels)
{
	// in step with the theme's control corner (7 at 12 points under R5
	// Modern), so a look with other corners changes these too
	float control = theme_corner_radius(B_THEME_CORNER_CONTROL);
	return control > 0 ? roundf(pixels * control / 7.0f) : 0.0f;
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


static bool
dark()
{
	return ui_color(B_PANEL_BACKGROUND_COLOR).IsDark();
}


//! The thin line (#d5dae2 light, #3a404c dark).
static rgb_color
line_color()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	return dark() ? blend(panel, kWhite, 0.13f) : blend(panel, kInk, 0.11f);
}


//! The second text colour (#5b6472 light, #a3abb8 dark).
static rgb_color
text2_color()
{
	return blend(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), dark() ? 0.68f : 0.64f);
}


//! The well (#eef1f5 on white, #1b1f26 on dark).
static rgb_color
well_color()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color black = { 0, 0, 0, 255 };
	return dark() ? blend(panel, black, 0.15f) : blend(panel, kInk, 0.035f);
}


//! The chosen segment (#ffffff light, #353b47 dark).
static rgb_color
segment_on_color()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	return dark() ? blend(panel, kWhite, 0.12f) : kWhite;
}


//! The face height and side padding of one segment, at font size 12.
static void
metrics(segmented_control_size size, float* height, float* padding)
{
	if (size == B_SEGMENTED_CONTROL_LARGE) {
		*height = 26;
		*padding = 12;
	} else {
		*height = 22;
		*padding = 10;
	}
}


//! The box of the accent style: the control fill (#f7f8fa light, #2a2f39
//! dark) and its line (#b4bcc8 light, #454c59 dark).
static rgb_color
box_color()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	return dark() ? blend(panel, kWhite, 0.06f) : blend(panel, kWhite, 0.6f);
}


static rgb_color
box_line_color()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	return dark() ? blend(panel, kWhite, 0.17f) : blend(panel, kInk, 0.2f);
}


BSegmentedControl::BSegmentedControl(const char* name, BMessage* message,
	segmented_control_size size)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_NAVIGABLE),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData != NULL) {
		fData->size = size;
		fData->hasChosenFont = false;
		fData->equal = false;
		fData->accent = false;
	}
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


BSegmentedControl::BSegmentedControl(BMessage* archive)
	:
	BControl(archive),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData == NULL)
		return;
	fData->hasChosenFont = false;
	int32 size = B_SEGMENTED_CONTROL_NORMAL;
	if (archive != NULL)
		archive->FindInt32("r5:size", &size);
	fData->size = (segmented_control_size)size;
	fData->equal = archive != NULL && archive->GetBool("r5:equal", false);
	fData->accent = archive != NULL && archive->GetBool("r5:accent", false);
	const char* label = NULL;
	for (int32 index = 0; archive != NULL
			&& archive->FindString("r5:label", index, &label) == B_OK;
			index++) {
		Segment segment;
		segment.label = label;
		segment.glyph = archive->GetInt32("r5:glyph", index, 0);
		segment.enabled = archive->GetBool("r5:enabled", index, true);
		fData->segments.push_back(segment);
	}
}


BSegmentedControl::~BSegmentedControl()
{
	delete fData;
}


BArchivable*
BSegmentedControl::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kClassName))
		return NULL;
	return new BSegmentedControl(archive);
}


status_t
BSegmentedControl::Archive(BMessage* archive, bool deep) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	status_t status = BControl::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kClassName) != B_OK)
		status = archive->AddString("class", kClassName);
	if (status == B_OK)
		status = archive->AddInt32("r5:size", fData->size);
	if (status == B_OK)
		status = archive->AddBool("r5:equal", fData->equal);
	if (status == B_OK)
		status = archive->AddBool("r5:accent", fData->accent);
	for (size_t index = 0; status == B_OK
			&& index < fData->segments.size(); index++) {
		const Segment& segment = fData->segments[index];
		status = archive->AddString("r5:label", segment.label);
		if (status == B_OK)
			status = archive->AddInt32("r5:glyph", segment.glyph);
		if (status == B_OK)
			status = archive->AddBool("r5:enabled", segment.enabled);
	}
	return status;
}


void
BSegmentedControl::AddSegment(const char* label, int32 glyph)
{
	if (fData == NULL)
		return;
	Segment segment;
	segment.label = label != NULL ? label : "";
	segment.glyph = glyph;
	segment.enabled = true;
	fData->segments.push_back(segment);
	InvalidateLayout();
	Invalidate();
}


int32
BSegmentedControl::CountSegments() const
{
	return fData != NULL ? (int32)fData->segments.size() : 0;
}


void
BSegmentedControl::SetSegmentLabel(int32 index, const char* label)
{
	if (index < 0 || index >= CountSegments())
		return;
	fData->segments[index].label = label != NULL ? label : "";
	InvalidateLayout();
	Invalidate();
}


void
BSegmentedControl::SetSegmentEnabled(int32 index, bool enabled)
{
	if (index < 0 || index >= CountSegments()
		|| fData->segments[index].enabled == enabled)
		return;
	fData->segments[index].enabled = enabled;
	Invalidate();
}


bool
BSegmentedControl::IsSegmentEnabled(int32 index) const
{
	if (index < 0 || index >= CountSegments())
		return false;
	return fData->segments[index].enabled;
}


void
BSegmentedControl::SetChosenFont(const BFont* font)
{
	if (fData == NULL)
		return;
	fData->hasChosenFont = font != NULL;
	if (font != NULL)
		fData->chosenFont = *font;
	InvalidateLayout();
	Invalidate();
}


void
BSegmentedControl::SetEqualWidths(bool equal)
{
	if (fData == NULL || fData->equal == equal)
		return;
	fData->equal = equal;
	InvalidateLayout();
	Invalidate();
}


void
BSegmentedControl::SetAccentChosen(bool accent)
{
	if (fData == NULL || fData->accent == accent)
		return;
	fData->accent = accent;
	InvalidateLayout();
	Invalidate();
}


bool
BSegmentedControl::IsAccentChosen() const
{
	return fData != NULL && fData->accent;
}


void
BSegmentedControl::AttachedToWindow()
{
	BControl::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


static BFont
chosen_font(const BView* view, bool has, const BFont& font)
{
	if (has)
		return font;
	BFont bold;
	view->GetFont(&bold);
	bold.SetFace(B_BOLD_FACE);
	return bold;
}


float
BSegmentedControl::_SegmentWidth(int32 index) const
{
	float height;
	float padding;
	metrics(fData->size, &height, &padding);
	BFont bold = chosen_font(this, fData->hasChosenFont, fData->chosenFont);
	if (fData->equal) {
		float widest = 0;
		int32 count = CountSegments();
		for (int32 i = 0; i < count; i++) {
			const Segment& segment = fData->segments[i];
			float width = px(padding) * 2
				+ ceilf(bold.StringWidth(segment.label.String()));
			if (segment.glyph != 0)
				width += px(14) + (segment.label.IsEmpty() ? 0 : px(6));
			widest = std::max(widest, width);
		}
		float inset = fData->accent ? 1 : px(3);
		float inner = Bounds().Width() + 1 - inset * 2;
		if (count > 0 && inner > widest * count)
			return floorf(inner / count);
		return widest;
	}
	const Segment& segment = fData->segments[index];
	float width = px(padding) * 2
		+ ceilf(bold.StringWidth(segment.label.String()));
	if (segment.glyph != 0)
		width += px(14) + (segment.label.IsEmpty() ? 0 : px(6));
	return width;
}


BRect
BSegmentedControl::_SegmentFrame(int32 index) const
{
	float height;
	float padding;
	metrics(fData->size, &height, &padding);
	float inset = fData->accent ? 1 : px(3);
	if (fData->accent)
		height = 28 - 2;
	float x = inset;
	for (int32 i = 0; i < index; i++)
		x += _SegmentWidth(i);
	float right = x + _SegmentWidth(index) - 1;
	if (fData->equal && index == CountSegments() - 1)
		right = std::max(right, Bounds().right - inset);
	return BRect(x, inset, right, inset + px(height) - 1);
}


BSize
BSegmentedControl::PreferredSize()
{
	if (fData == NULL)
		return BSize(0, 0);
	float height;
	float padding;
	metrics(fData->size, &height, &padding);
	float inset = fData->accent ? 1 : px(3);
	if (fData->accent)
		height = 28 - 2;
	float width = inset * 2;
	int32 count = CountSegments();
	if (fData->equal) {
		// The widest, without the share of a wider frame.
		bool saved = fData->equal;
		float widest = 0;
		fData->equal = false;
		for (int32 i = 0; i < count; i++)
			widest = std::max(widest, _SegmentWidth(i));
		fData->equal = saved;
		width += widest * count;
	} else {
		for (int32 i = 0; i < count; i++)
			width += _SegmentWidth(i);
	}
	return BSize(width - 1, px(height) + inset * 2 - 1);
}


BSize
BSegmentedControl::MinSize()
{
	return PreferredSize();
}


BSize
BSegmentedControl::MaxSize()
{
	BSize size = PreferredSize();
	if (fData != NULL && fData->equal)
		size.width = B_SIZE_UNLIMITED;
	return size;
}


void
BSegmentedControl::Draw(BRect updateRect)
{
	if (fData == NULL)
		return;
	float faceHeight;
	float padding;
	metrics(fData->size, &faceHeight, &padding);
	BRect bounds = Bounds();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	// The outline is a filled ring under the face, as the control look
	// draws a field: a 1 px stroke left the arcs paler than the sides.
	if (fData->accent)
		r5ui_fill_framed(this, bounds, corner(7), box_line_color(), box_color());
	else
		r5ui_fill_framed(this, bounds, corner(9), line_color(), well_color());

	BFont plain;
	GetFont(&plain);
	BFont bold = chosen_font(this, fData->hasChosenFont, fData->chosenFont);
	font_height height;
	bold.GetHeight(&height);

	for (int32 i = 0; i < CountSegments(); i++) {
		const Segment& segment = fData->segments[i];
		BRect frame = _SegmentFrame(i);
		bool on = Value() == i;
		rgb_color text = on ? ui_color(B_PANEL_TEXT_COLOR) : text2_color();
		if (fData->accent) {
			text = on ? kWhite : ui_color(B_PANEL_TEXT_COLOR);
			if (!IsEnabled() || !segment.enabled)
				text = blend(box_color(), ui_color(B_PANEL_TEXT_COLOR), 0.4f);
			if (on) {
				// the accent, round only where the box is round
				SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
				float radius = std::max(0.0f, corner(7) - 1);
				FillRoundRect(frame, radius, radius);
				float middle = floorf((frame.left + frame.right) / 2);
				if (i > 0)
					FillRect(BRect(frame.left, frame.top, middle,
						frame.bottom));
				if (i < CountSegments() - 1)
					FillRect(BRect(middle, frame.top, frame.right,
						frame.bottom));
			}
			if (i > 0) {
				SetHighColor(box_line_color());
				StrokeLine(BPoint(frame.left, frame.top),
					BPoint(frame.left, frame.bottom));
			}
		} else if (!IsEnabled() || !segment.enabled)
			text = blend(well_color(), text, 0.45f);
		if (on && !fData->accent) {
			// the chosen one: a lighter face with a soft shadow under it
			rgb_color shadow = { 0, 0, 0, (uint8)(dark() ? 60 : 30) };
			SetHighColor(shadow);
			FillRoundRect(BRect(frame.left, frame.top + 1, frame.right + 1,
				frame.bottom + 2), corner(7), corner(7));
			if (IsFocus() && Window() != NULL && Window()->IsActive()) {
				r5ui_fill_framed(this, frame, corner(7),
					ui_color(B_CONTROL_HIGHLIGHT_COLOR), segment_on_color());
			} else {
				SetHighColor(segment_on_color());
				FillRoundRect(frame, corner(7), corner(7));
			}
		}

		const BFont& font = on ? bold : plain;
		float labelWidth = ceilf(font.StringWidth(segment.label.String()));
		float side = px(14);
		float content = labelWidth;
		if (segment.glyph != 0)
			content += side + (segment.label.IsEmpty() ? 0 : px(6));
		// Left at the padding, or centred when the segment is wider.
		float x = std::max(frame.left + px(padding),
			floorf((frame.left + frame.right + 1 - content) / 2));
		float baseline = floorf((frame.top + frame.bottom + 1
			+ ceilf(height.ascent) - ceilf(height.descent)) / 2);
		if (segment.glyph != 0) {
			float top = floorf((frame.top + frame.bottom + 1 - side) / 2);
			r5_glyph_draw(this, (r5_glyph)segment.glyph,
				BRect(x, top, x + side, top + side), text);
			x += side + px(6);
		}
		if (!segment.label.IsEmpty()) {
			PushState();
			SetFont(&font);
			SetHighColor(text);
			SetDrawingMode(B_OP_OVER);
			DrawString(segment.label.String(), BPoint(x, baseline));
			PopState();
		}
	}
}


void
BSegmentedControl::_Choose(int32 index)
{
	if (index < 0 || index >= CountSegments()
		|| !fData->segments[index].enabled || index == Value())
		return;
	SetValue(index);
	Invoke();
}


void
BSegmentedControl::MouseDown(BPoint where)
{
	if (!IsEnabled() || fData == NULL)
		return;
	for (int32 i = 0; i < CountSegments(); i++) {
		if (_SegmentFrame(i).Contains(where)) {
			_Choose(i);
			return;
		}
	}
}


void
BSegmentedControl::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1 && bytes[0] == B_LEFT_ARROW) {
		int32 index = Value() - 1;
		while (index >= 0 && !IsSegmentEnabled(index))
			index--;
		_Choose(index);
		return;
	}
	if (numBytes == 1 && bytes[0] == B_RIGHT_ARROW) {
		int32 index = Value() + 1;
		while (index < CountSegments() && !IsSegmentEnabled(index))
			index++;
		_Choose(index);
		return;
	}
	BControl::KeyDown(bytes, numBytes);
}


void
BSegmentedControl::MakeFocus(bool focus)
{
	BControl::MakeFocus(focus);
	Invalidate();
}


void
BSegmentedControl::SetValue(int32 value)
{
	BControl::SetValue(value);
	Invalidate();
}


void BSegmentedControl::_ReservedSegmentedControl1() {}
void BSegmentedControl::_ReservedSegmentedControl2() {}
void BSegmentedControl::_ReservedSegmentedControl3() {}
void BSegmentedControl::_ReservedSegmentedControl4() {}


}	// namespace BAppearanceKit
