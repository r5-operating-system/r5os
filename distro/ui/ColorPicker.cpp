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
 * Written for R5 (issue #4747); no code of another colour picker was used.
 */


#include "ColorPicker.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <String.h>
#include <TextControl.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: Color picker"


namespace BAppearanceKit {


static const char* kClassName = "BAppearanceKit::BColorPicker";
static const uint32 kMsgHex = 'r5cH';

enum {
	kTrackNone,
	kTrackField,
	kTrackHue
};


struct BColorPicker::Data {
	float			hue;		// 0 to 360
	float			saturation;	// 0 to 1
	float			brightness;	// 0 to 1
	rgb_color		color;
	BBitmap*		field;
	BBitmap*		hueBar;
	float			fieldHue;
	BTextControl*	hex;
	int32			tracking;

	Data()
		:
		hue(210),
		saturation(0.65f),
		brightness(0.6f),
		field(NULL),
		hueBar(NULL),
		fieldHue(-1),
		hex(NULL),
		tracking(kTrackNone)
	{
		color = make_color(51, 102, 152);
	}

	~Data()
	{
		delete field;
		delete hueBar;
	}
};


static float
px(float pixels)
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * std::max(size, 9.0f) / 12.0f);
}


static rgb_color
hsv_to_rgb(float hue, float saturation, float brightness)
{
	float h = fmodf(hue, 360.0f) / 60.0f;
	if (h < 0)
		h += 6.0f;
	float c = brightness * saturation;
	float x = c * (1.0f - fabsf(fmodf(h, 2.0f) - 1.0f));
	float m = brightness - c;
	float r = 0, g = 0, b = 0;
	switch ((int)h) {
		case 0: r = c; g = x; break;
		case 1: r = x; g = c; break;
		case 2: g = c; b = x; break;
		case 3: g = x; b = c; break;
		case 4: r = x; b = c; break;
		default: r = c; b = x; break;
	}
	return make_color((uint8)roundf((r + m) * 255), (uint8)roundf((g + m) * 255),
		(uint8)roundf((b + m) * 255));
}


static uint32
pixel(rgb_color color)
{
	// B_RGB32 in memory: blue, green, red, alpha.
	return (uint32)color.blue | ((uint32)color.green << 8)
		| ((uint32)color.red << 16) | 0xff000000;
}


BColorPicker::BColorPicker(const char* name, BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_TOUCH_DRAGS | B_FRAME_EVENTS
		| B_NAVIGABLE_JUMP),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData == NULL)
		return;
	fData->hex = new BTextControl("hex", B_TRANSLATE("Hex:"), "",
		new BMessage(kMsgHex));
	fData->hex->TextView()->SetMaxBytes(7);
	AddChild(fData->hex);
	_ToHSV(fData->color);
	BControl::SetValue((fData->color.red << 24) | (fData->color.green << 16)
		| (fData->color.blue << 8) | 255);
}


BColorPicker::BColorPicker(BMessage* archive)
	:
	BControl(archive),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData == NULL)
		return;
	fData->hex = dynamic_cast<BTextControl*>(FindView("hex"));
	if (fData->hex == NULL) {
		fData->hex = new BTextControl("hex", B_TRANSLATE("Hex:"), "",
			new BMessage(kMsgHex));
		AddChild(fData->hex);
	}
	fData->hex->TextView()->SetMaxBytes(7);
	SetValue(Value());
}


BColorPicker::~BColorPicker()
{
	delete fData;
}


BArchivable*
BColorPicker::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kClassName))
		return NULL;
	return new BColorPicker(archive);
}


status_t
BColorPicker::Archive(BMessage* archive, bool deep) const
{
	status_t status = BControl::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kClassName) != B_OK)
		status = archive->AddString("class", kClassName);
	return status;
}


void
BColorPicker::SetValue(rgb_color color)
{
	SetValue((int32)(((uint32)color.red << 24) | ((uint32)color.green << 16)
		| ((uint32)color.blue << 8) | 255));
}


void
BColorPicker::SetValue(int32 value)
{
	BControl::SetValue(value);
	if (fData == NULL)
		return;
	rgb_color color = ValueAsColor();
	fData->color = color;
	_ToHSV(color);
	_ShowHex();
	Invalidate();
}


rgb_color
BColorPicker::ValueAsColor() const
{
	uint32 value = (uint32)Value();
	return make_color((value >> 24) & 0xff, (value >> 16) & 0xff,
		(value >> 8) & 0xff);
}


void
BColorPicker::_ToHSV(rgb_color color)
{
	float r = color.red / 255.0f;
	float g = color.green / 255.0f;
	float b = color.blue / 255.0f;
	float high = std::max(r, std::max(g, b));
	float low = std::min(r, std::min(g, b));
	float delta = high - low;
	fData->brightness = high;
	fData->saturation = high > 0 ? delta / high : 0;
	if (delta > 0) {
		float hue;
		if (high == r)
			hue = 60.0f * fmodf((g - b) / delta, 6.0f);
		else if (high == g)
			hue = 60.0f * ((b - r) / delta + 2.0f);
		else
			hue = 60.0f * ((r - g) / delta + 4.0f);
		if (hue < 0)
			hue += 360.0f;
		fData->hue = hue;
	}
		// a gray keeps the hue it had, so the field does not jump to red
}


void
BColorPicker::_FromHSV(bool invoke)
{
	fData->color = hsv_to_rgb(fData->hue, fData->saturation,
		fData->brightness);
	BControl::SetValue((int32)(((uint32)fData->color.red << 24)
		| ((uint32)fData->color.green << 16)
		| ((uint32)fData->color.blue << 8) | 255));
	_ShowHex();
	Invalidate();
	if (invoke)
		Invoke();
}


void
BColorPicker::_ShowHex()
{
	if (fData == NULL || fData->hex == NULL)
		return;
	char text[8];
	snprintf(text, sizeof(text), "#%02X%02X%02X", fData->color.red,
		fData->color.green, fData->color.blue);
	fData->hex->SetText(text);
}


BRect
BColorPicker::_Field() const
{
	return BRect(0, 0, px(200) - 1, px(150) - 1);
}


BRect
BColorPicker::_HueBar() const
{
	BRect field = _Field();
	return BRect(field.right + px(10), field.top,
		field.right + px(10) + px(16) - 1, field.bottom);
}


BRect
BColorPicker::_Preview() const
{
	BRect bar = _HueBar();
	return BRect(bar.right + px(12), bar.top, bar.right + px(12) + px(110) - 1,
		bar.top + px(40) - 1);
}


BSize
BColorPicker::PreferredSize()
{
	BRect preview = _Preview();
	return BSize(preview.right + 1, _Field().Height() + 1);
}


BSize
BColorPicker::MinSize()
{
	return PreferredSize();
}


BSize
BColorPicker::MaxSize()
{
	return PreferredSize();
}


void
BColorPicker::_Layout()
{
	if (fData == NULL || fData->hex == NULL)
		return;
	BRect preview = _Preview();
	float width, height;
	fData->hex->GetPreferredSize(&width, &height);
	fData->hex->MoveTo(preview.left, preview.bottom + px(8));
	fData->hex->ResizeTo(preview.Width(), height);
	fData->hex->SetDivider(fData->hex->StringWidth(fData->hex->Label())
		+ px(6));
}


void
BColorPicker::AttachedToWindow()
{
	BControl::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	if (fData != NULL && fData->hex != NULL)
		fData->hex->SetTarget(this);
	_Layout();
	_ShowHex();
}


void
BColorPicker::FrameResized(float width, float height)
{
	BControl::FrameResized(width, height);
	_Layout();
}


void
BColorPicker::_MakeField()
{
	BRect field = _Field();
	if (fData->field != NULL && fData->fieldHue == fData->hue
		&& fData->field->Bounds() == field.OffsetToCopy(0, 0))
		return;
	delete fData->field;
	fData->field = new(std::nothrow) BBitmap(field.OffsetToCopy(0, 0),
		B_RGB32);
	if (fData->field == NULL || fData->field->InitCheck() != B_OK) {
		delete fData->field;
		fData->field = NULL;
		return;
	}
	int32 width = fData->field->Bounds().IntegerWidth() + 1;
	int32 height = fData->field->Bounds().IntegerHeight() + 1;
	uint8* bits = (uint8*)fData->field->Bits();
	int32 bpr = fData->field->BytesPerRow();
	for (int32 y = 0; y < height; y++) {
		uint32* row = (uint32*)(bits + y * bpr);
		float brightness = 1.0f - (float)y / std::max(1, height - 1);
		for (int32 x = 0; x < width; x++) {
			float saturation = (float)x / std::max(1, width - 1);
			row[x] = pixel(hsv_to_rgb(fData->hue, saturation, brightness));
		}
	}
	fData->fieldHue = fData->hue;
}


void
BColorPicker::_MakeHueBar()
{
	BRect bar = _HueBar();
	if (fData->hueBar != NULL
		&& fData->hueBar->Bounds() == bar.OffsetToCopy(0, 0))
		return;
	delete fData->hueBar;
	fData->hueBar = new(std::nothrow) BBitmap(bar.OffsetToCopy(0, 0), B_RGB32);
	if (fData->hueBar == NULL || fData->hueBar->InitCheck() != B_OK) {
		delete fData->hueBar;
		fData->hueBar = NULL;
		return;
	}
	int32 width = fData->hueBar->Bounds().IntegerWidth() + 1;
	int32 height = fData->hueBar->Bounds().IntegerHeight() + 1;
	uint8* bits = (uint8*)fData->hueBar->Bits();
	int32 bpr = fData->hueBar->BytesPerRow();
	for (int32 y = 0; y < height; y++) {
		uint32* row = (uint32*)(bits + y * bpr);
		uint32 value = pixel(hsv_to_rgb(360.0f * y / std::max(1, height - 1),
			1.0f, 1.0f));
		for (int32 x = 0; x < width; x++)
			row[x] = value;
	}
}


void
BColorPicker::Draw(BRect updateRect)
{
	(void)updateRect;
	if (fData == NULL)
		return;
	_MakeField();
	_MakeHueBar();
	rgb_color frame = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		B_DARKEN_2_TINT);

	BRect field = _Field();
	if (fData->field != NULL)
		DrawBitmap(fData->field, field.LeftTop());
	SetHighColor(frame);
	StrokeRect(field);

	BRect bar = _HueBar();
	if (fData->hueBar != NULL)
		DrawBitmap(fData->hueBar, bar.LeftTop());
	SetHighColor(frame);
	StrokeRect(bar);

	// The marks: a ring in the field, a band across the bar. White with a
	// dark edge, so they show on every colour.
	BPoint mark(field.left + fData->saturation * field.Width(),
		field.top + (1.0f - fData->brightness) * field.Height());
	float ring = px(6);
	SetHighColor(make_color(0, 0, 0));
	StrokeEllipse(mark, ring + 1, ring + 1);
	SetHighColor(make_color(255, 255, 255));
	SetPenSize(2);
	StrokeEllipse(mark, ring, ring);
	SetPenSize(1);

	float y = bar.top + fData->hue / 360.0f * bar.Height();
	BRect band(bar.left - px(2), y - px(2), bar.right + px(2), y + px(2));
	SetHighColor(make_color(255, 255, 255));
	FillRect(band);
	SetHighColor(make_color(0, 0, 0));
	StrokeRect(band);

	BRect preview = _Preview();
	SetHighColor(IsEnabled() ? fData->color
		: tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_1_TINT));
	FillRect(preview);
	SetHighColor(frame);
	StrokeRect(preview);

	if (IsFocus() && Window() != NULL && Window()->IsActive()) {
		SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
		StrokeRect(field.InsetByCopy(-1, -1));
	}
}


void
BColorPicker::_Track(BPoint where)
{
	if (fData->tracking == kTrackField) {
		BRect field = _Field();
		fData->saturation = std::max(0.0f, std::min(1.0f,
			(where.x - field.left) / std::max(1.0f, field.Width())));
		fData->brightness = 1.0f - std::max(0.0f, std::min(1.0f,
			(where.y - field.top) / std::max(1.0f, field.Height())));
	} else if (fData->tracking == kTrackHue) {
		BRect bar = _HueBar();
		fData->hue = 360.0f * std::max(0.0f, std::min(1.0f,
			(where.y - bar.top) / std::max(1.0f, bar.Height())));
		if (fData->hue >= 360.0f)
			fData->hue = 359.9f;
	} else
		return;
	_FromHSV(true);
}


void
BColorPicker::MouseDown(BPoint where)
{
	if (fData == NULL || !IsEnabled())
		return;
	MakeFocus(true);
	if (_Field().InsetByCopy(-px(4), -px(4)).Contains(where))
		fData->tracking = kTrackField;
	else if (_HueBar().InsetByCopy(-px(4), -px(4)).Contains(where))
		fData->tracking = kTrackHue;
	else
		return;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS
		| B_NO_POINTER_HISTORY);
	_Track(where);
}


void
BColorPicker::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	(void)transit;
	(void)dragMessage;
	if (fData == NULL || fData->tracking == kTrackNone)
		return;
	_Track(where);
}


void
BColorPicker::MouseUp(BPoint where)
{
	(void)where;
	if (fData != NULL)
		fData->tracking = kTrackNone;
}


void
BColorPicker::MessageReceived(BMessage* message)
{
	if (message->what != kMsgHex || fData == NULL || fData->hex == NULL) {
		BControl::MessageReceived(message);
		return;
	}
	const char* text = fData->hex->Text();
	if (text[0] == '#')
		text++;
	char* end = NULL;
	unsigned long value = strtoul(text, &end, 16);
	if (strlen(text) != 6 || end == NULL || *end != '\0') {
		_ShowHex();
			// not a colour: show the one that is chosen
		return;
	}
	rgb_color color = make_color((value >> 16) & 0xff, (value >> 8) & 0xff,
		value & 0xff);
	SetValue(color);
	Invoke();
}


void
BColorPicker::SetEnabled(bool enabled)
{
	BControl::SetEnabled(enabled);
	if (fData != NULL && fData->hex != NULL)
		fData->hex->SetEnabled(enabled);
	Invalidate();
}


void BColorPicker::_ReservedColorPicker1() {}
void BColorPicker::_ReservedColorPicker2() {}
void BColorPicker::_ReservedColorPicker3() {}
void BColorPicker::_ReservedColorPicker4() {}


}	// namespace BAppearanceKit
