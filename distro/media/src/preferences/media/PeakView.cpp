/*
 * Copyright (C) 2001-2010 Stephan Aßmus. All rights reserved.
 * Distributed under the terms of the MIT license.
 *
 * Copyright (C) 1998-1999 Be Incorporated. All rights reseved.
 * Distributed under the terms of the Be Sample Code license.
 */


#include "PeakView.h"

#include <new>
#include <stdio.h>
#include <string.h>

#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Locale.h>
#include <MenuItem.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <PopUpMenu.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Region.h>
// SPDX-SnippetEnd
#include <Window.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <InterfaceDefs.h>

#include <algorithm>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaPlayer-PeakView"


using std::nothrow;


enum {
	MSG_PULSE		= 'puls',
	MSG_LOCK_PEAKS	= 'lpks'
};


PeakView::PeakView(const char* name, bool useGlobalPulse, bool displayLabels)
	:
	BView(name, (useGlobalPulse ? B_PULSE_NEEDED : 0)
		| B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fUseGlobalPulse(useGlobalPulse),
	fDisplayLabels(displayLabels),
	fPeakLocked(false),

	fRefreshDelay(20000),
	fPulse(NULL),

	fChannelInfos(NULL),
	fChannelCount(0),
	fGotData(true),

	fBackBitmap(NULL),
	fPeakNotificationWhat(0)
{
	GetFontHeight(&fFontHeight);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fVertical = false;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
// SPDX-SnippetEnd
	SetViewColor(B_TRANSPARENT_COLOR);

	SetChannelCount(2);
}


PeakView::~PeakView()
{
	delete fPulse;
	delete fBackBitmap;
	delete[] fChannelInfos;
}


void
PeakView::MessageReceived(BMessage* message)
{
	if (message->what == fPeakNotificationWhat) {
		float max;
		for (int32 i = 0; message->FindFloat("max", i, &max) == B_OK; i++)
			SetMax(max, i);
		fGotData = true;
		return;
	}

	switch (message->what) {
		case MSG_PULSE:
			Pulse();
			break;

		case MSG_LOCK_PEAKS:
			fPeakLocked = !fPeakLocked;
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
PeakView::AttachedToWindow()
{
	if (!fUseGlobalPulse) {
		delete fPulse;
		BMessage message(MSG_PULSE);
		fPulse = new BMessageRunner(BMessenger(this), &message,
			fRefreshDelay);
	}
}


void
PeakView::DetachedFromWindow()
{
	delete fPulse;
	fPulse = NULL;
}


void
PeakView::MouseDown(BPoint where)
{
	int32 buttons;
	if (Window()->CurrentMessage()->FindInt32("buttons", &buttons) < B_OK)
		buttons = B_PRIMARY_MOUSE_BUTTON;

	if (buttons & B_PRIMARY_MOUSE_BUTTON) {
		// Reset the overshot flag and set the observed max to the current
		// value.
		for (uint32 i = 0; i < fChannelCount; i++) {
			fChannelInfos[i].last_overshot_time = -5000000;
			fChannelInfos[i].last_max = fChannelInfos[i].current_max;
		}
	} else if (buttons & B_TERTIARY_MOUSE_BUTTON) {
		// Toggle locking of the observed max value.
		fPeakLocked = !fPeakLocked;
	} else {
		// Display context menu
		BPopUpMenu* menu = new BPopUpMenu("peak context menu");
		BMenuItem* item = new BMenuItem(B_TRANSLATE("Lock Peaks"),
			new BMessage(MSG_LOCK_PEAKS));
		item->SetMarked(fPeakLocked);
		menu->AddItem(item);
		menu->SetTargetForItems(this);

		menu->SetAsyncAutoDestruct(true);
		menu->SetFont(be_plain_font);

		where = ConvertToScreen(where);
		bool keepOpen = false; // ?
		if (keepOpen) {
			BRect mouseRect(where, where);
			mouseRect.InsetBy(-3.0, -3.0);
			where += BPoint(3.0, 3.0);
			menu->Go(where, true, false, mouseRect, true);
		} else {
			where += BPoint(3.0, 3.0);
			menu->Go(where, true, false, true);
		}
	}
}


void
PeakView::Draw(BRect updateRect)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The view has no color of its own, so the part with the labels keeps what
	// was on the screen before.
	BRegion around(Bounds());
	around.Exclude(_BackBitmapFrame());
	FillRegion(&around, B_SOLID_LOW);

// SPDX-SnippetEnd
	BRect r(_BackBitmapFrame());
	float width = r.Width();
	r.InsetBy(-2.0, -2.0);

	be_control_look->DrawTextControlBorder(this, r, updateRect, LowColor());

	// peak bitmap
	if (fBackBitmap)
		_DrawBitmap();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fVertical) {
		if (fDisplayLabels)
			_DrawVerticalLabels();
		return;
	}
// SPDX-SnippetEnd

	// dB labels
	if (fDisplayLabels) {
		font_height fh;
		GetFontHeight(&fh);
		float y = Bounds().bottom;
		y -= fh.descent;
		DrawString("0", BPoint(4.0 + width - StringWidth("0"), y));
		DrawString("-6", BPoint(0.477 * width, y));
		DrawString("-12", BPoint(0.227 * width, y));
	}
}


void
PeakView::FrameResized(float width, float height)
{
	BRect bitmapFrame = _BackBitmapFrame();
	_ResizeBackBitmap(bitmapFrame.IntegerWidth() + 1, fChannelCount);
	_UpdateBackBitmap();
}


void
PeakView::Pulse()
{
	if (!fGotData)
		return;

	if (fBackBitmap == NULL)
		return;

	if (!fPeakLocked) {
		for (uint32 i = 0; i < fChannelCount; i++) {
			fChannelInfos[i].last_max *= 0.96f;
			if (fChannelInfos[i].current_max > fChannelInfos[i].last_max)
				fChannelInfos[i].last_max = fChannelInfos[i].current_max;
		}
	}
	_UpdateBackBitmap();

	for (uint32 i = 0; i < fChannelCount; i++)
		fChannelInfos[i].current_max = 0.0f;
	fGotData = false;

	_DrawBitmap();
	Flush();
}


BSize
PeakView::MinSize()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fVertical) {
		return BSize(2 * 8 - 1 + 4 + (fDisplayLabels
			? _VerticalLabelWidth() : 0), 20 + 4);
	}
// SPDX-SnippetEnd
	float minWidth = 20 + 4;
	float minHeight = 2 * 8 - 1 + 4;
	if (fDisplayLabels) {
		font_height fh;
		GetFontHeight(&fh);
		minWidth = max_c(60.0, minWidth);
		minHeight += ceilf(fh.ascent + fh.descent);
	}
	return BSize(minWidth, minHeight);
}


bool
PeakView::IsValid() const
{
	return fBackBitmap != NULL && fBackBitmap->IsValid()
		&& fChannelInfos != NULL;
}


void
PeakView::SetPeakRefreshDelay(bigtime_t delay)
{
	if (fRefreshDelay == delay)
		return;

	fRefreshDelay = delay;

	if (fPulse != NULL)
		fPulse->SetInterval(fRefreshDelay);
}


void
PeakView::SetPeakNotificationWhat(uint32 what)
{
	fPeakNotificationWhat = what;
}


void
PeakView::SetChannelCount(uint32 channelCount)
{
	if (channelCount == fChannelCount)
		return;

	delete[] fChannelInfos;
	fChannelInfos = new(std::nothrow) ChannelInfo[channelCount];
	if (fChannelInfos != NULL) {
		fChannelCount = channelCount;
		for (uint32 i = 0; i < fChannelCount; i++) {
			fChannelInfos[i].current_max = 0.0f;
			fChannelInfos[i].last_max = 0.0f;
			fChannelInfos[i].last_overshot_time = -5000000;
		}
		_ResizeBackBitmap(_BackBitmapFrame().IntegerWidth() + 1,
			fChannelCount);
	} else
		fChannelCount = 0;
}


void
PeakView::SetMax(float max, uint32 channel)
{
	if (channel >= fChannelCount)
		return;

	if (fChannelInfos[channel].current_max < max)
		fChannelInfos[channel].current_max = max;

	if (fChannelInfos[channel].current_max > 1.0)
		fChannelInfos[channel].last_overshot_time = system_time();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A level given here is new data as well: without it Pulse() draws
	// nothing after its first run (Media's Mixer and the Sound page).
	fGotData = true;
// SPDX-SnippetEnd
}


// #pragma mark -


BRect
PeakView::_BackBitmapFrame() const
{
	BRect frame = Bounds();
	frame.InsetBy(2, 2);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fVertical) {
		if (fDisplayLabels)
			frame.right -= _VerticalLabelWidth();
		return frame;
	}
// SPDX-SnippetEnd
	if (fDisplayLabels)
		frame.bottom -= ceilf(fFontHeight.ascent + fFontHeight.descent);
	return frame;
}


void
PeakView::_ResizeBackBitmap(int32 width, int32 channels)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fVertical) {
		_ResizeVerticalBitmap(channels);
		return;
	}
// SPDX-SnippetEnd
	if (fBackBitmap != NULL) {
		if (fBackBitmap->Bounds().IntegerWidth() + 1 == width
			&& fBackBitmap->Bounds().IntegerHeight() + 1 == channels) {
			return;
		}
	}
	if (channels <= 0)
		channels = 2;

	delete fBackBitmap;
	BRect bounds(0, 0, width - 1, channels - 1);
	fBackBitmap = new(std::nothrow) BBitmap(bounds, 0, B_RGB32);
	if (fBackBitmap == NULL || !fBackBitmap->IsValid()) {
		delete fBackBitmap;
		fBackBitmap = NULL;
		return;
	}
	memset(fBackBitmap->Bits(), 0, fBackBitmap->BitsLength());
	fGotData = true;
}


void
PeakView::_UpdateBackBitmap()
{
	if (!fBackBitmap)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fVertical) {
		_UpdateVerticalBitmap();
		return;
	}
// SPDX-SnippetEnd
	uint8* span = (uint8*)fBackBitmap->Bits();
	uint32 width = fBackBitmap->Bounds().IntegerWidth() + 1;
	for (uint32 i = 0; i < fChannelCount; i++) {
		_RenderSpan(span, width, fChannelInfos[i].current_max,
			fChannelInfos[i].last_max,
			system_time() - fChannelInfos[i].last_overshot_time < 2000000);
		span += fBackBitmap->BytesPerRow();
	}
}


void
PeakView:: _RenderSpan(uint8* span, uint32 width, float current, float peak,
	bool overshot)
{
	uint8 emptyR = 15;
	uint8 emptyG = 36;
	uint8 emptyB = 16;

	uint8 fillR = 41;
	uint8 fillG = 120;
	uint8 fillB = 45;

	uint8 currentR = 45;
	uint8 currentG = 255;
	uint8 currentB = 45;

	uint8 lastR = 255;
	uint8 lastG = 229;
	uint8 lastB = 87;

	uint8 overR = 255;
	uint8 overG = 89;
	uint8 overB = 7;

	uint8 kFadeFactor = 100;

	uint32 evenWidth = width - width % 2;
	uint32 split = (uint32)(current * (evenWidth - 1) + 0.5);
	split += split & 1;
	uint32 last = (uint32)(peak * (evenWidth - 1) + 0.5);
	last += last & 1;
	uint32 over = overshot ? evenWidth : evenWidth + 1;
	over += over & 1;

	for (uint32 x = 0; x < width; x += 2) {
		uint8 fadedB = (uint8)(((int)span[0] * kFadeFactor) >> 8);
		uint8 fadedG = (uint8)(((int)span[1] * kFadeFactor) >> 8);
		uint8 fadedR = (uint8)(((int)span[2] * kFadeFactor) >> 8);
		if (x < split) {
			span[0] = max_c(fillB, fadedB);
			span[1] = max_c(fillG, fadedG);
			span[2] = max_c(fillR, fadedR);
		} else if (x == split) {
			span[0] = currentB;
			span[1] = currentG;
			span[2] = currentR;
		} else if (x > split) {
			span[0] = max_c(emptyB, fadedB);
			span[1] = max_c(emptyG, fadedG);
			span[2] = max_c(emptyR, fadedR);
		}
		if (x == last) {
			span[0] = lastB;
			span[1] = lastG;
			span[2] = lastR;
		}
		if (x == over) {
			span[0] = overB;
			span[1] = overG;
			span[2] = overR;
		}
		span += 8;
	}
}


void
PeakView::_DrawBitmap()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fVertical) {
		_DrawVerticalBitmap();
		return;
	}
// SPDX-SnippetEnd
	SetHighColor(0, 0, 0);
	BRect bitmapFrame = _BackBitmapFrame();
	BRect bitmapRect = fBackBitmap->Bounds();
	bitmapRect.bottom = bitmapRect.top;
	float channelHeight = (bitmapFrame.Height() + 1) / fChannelCount;
	for (uint32 i = 0; i < fChannelCount; i++) {
		BRect viewRect(bitmapFrame);
		viewRect.bottom = viewRect.top;
		viewRect.top += floorf(i * channelHeight + 0.5);
		if (i < fChannelCount - 1) {
			viewRect.bottom += floorf((i + 1) * channelHeight + 0.5) - 2;
			StrokeLine(BPoint(viewRect.left, viewRect.bottom + 1),
				BPoint(viewRect.right, viewRect.bottom + 1));
		} else
			viewRect.bottom += floorf((i + 1) * channelHeight + 0.5) - 1;
		DrawBitmapAsync(fBackBitmap, bitmapRect, viewRect);
		bitmapRect.OffsetBy(0, 1);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
PeakView::SetVertical(bool vertical)
{
	if (vertical == fVertical)
		return;
	fVertical = vertical;
	delete fBackBitmap;
	fBackBitmap = NULL;
	_ResizeBackBitmap(_BackBitmapFrame().IntegerWidth() + 1, fChannelCount);
	InvalidateLayout();
	Invalidate();
}


void
PeakView::_ResizeVerticalBitmap(int32 channels)
{
	// One column per channel, the length is the height; row 0 is the top.
	int32 length = _BackBitmapFrame().IntegerHeight() + 1;
	if (channels <= 0)
		channels = 2;
	if (length <= 0)
		length = 1;
	if (fBackBitmap != NULL
		&& fBackBitmap->Bounds().IntegerWidth() + 1 == channels
		&& fBackBitmap->Bounds().IntegerHeight() + 1 == length) {
		return;
	}

	delete fBackBitmap;
	fBackBitmap = new(std::nothrow) BBitmap(
		BRect(0, 0, channels - 1, length - 1), 0, B_RGB32);
	if (fBackBitmap == NULL || !fBackBitmap->IsValid()) {
		delete fBackBitmap;
		fBackBitmap = NULL;
		return;
	}
	memset(fBackBitmap->Bits(), 0, fBackBitmap->BitsLength());
	fGotData = true;
}


void
PeakView::_UpdateVerticalBitmap()
{
	// The column is copied into one span, drawn by _RenderVerticalSpan()
	// (the low end first), and copied back bottom up.
	uint32 length = fBackBitmap->Bounds().IntegerHeight() + 1;
	uint32 columns = fBackBitmap->Bounds().IntegerWidth() + 1;
	uint8* span = new(std::nothrow) uint8[length * 4];
	if (span == NULL)
		return;
	uint8* bits = (uint8*)fBackBitmap->Bits();
	int32 bytesPerRow = fBackBitmap->BytesPerRow();
	for (uint32 i = 0; i < fChannelCount && i < columns; i++) {
		for (uint32 x = 0; x < length; x++)
			memcpy(span + x * 4, bits + (length - 1 - x) * bytesPerRow + i * 4, 4);
		_RenderVerticalSpan(span, length, fChannelInfos[i].current_max,
			fChannelInfos[i].last_max,
			system_time() - fChannelInfos[i].last_overshot_time < 2000000);
		for (uint32 x = 0; x < length; x++)
			memcpy(bits + (length - 1 - x) * bytesPerRow + i * 4, span + x * 4, 4);
	}
	delete[] span;
}


void
PeakView::_DrawVerticalBitmap()
{
	if (fChannelCount == 0)
		return;
	SetHighColor(0, 0, 0);
	BRect bitmapFrame = _BackBitmapFrame();
	float channelWidth = (bitmapFrame.Width() + 1) / fChannelCount;
	for (uint32 i = 0; i < fChannelCount; i++) {
		BRect bitmapRect(i, 0, i, fBackBitmap->Bounds().bottom);
		BRect viewRect(bitmapFrame);
		viewRect.left += floorf(i * channelWidth + 0.5);
		viewRect.right = bitmapFrame.left
			+ floorf((i + 1) * channelWidth + 0.5) - 1;
		if (i < fChannelCount - 1) {
			viewRect.right -= 1;
			StrokeLine(BPoint(viewRect.right + 1, viewRect.top),
				BPoint(viewRect.right + 1, viewRect.bottom));
		}
		DrawBitmapAsync(fBackBitmap, bitmapRect, viewRect);
	}
}


// The levels are linear, as in the horizontal meter: -6 dB is half way up.
static const float kYellowFrom = 0.5f;
	// -6 dB
static const float kRedFrom = 0.89f;
	// -1 dB


static rgb_color
level_color(float level, bool lit)
{
	rgb_color color;
	if (level >= kRedFrom)
		color = make_color(232, 64, 44);
	else if (level >= kYellowFrom)
		color = make_color(236, 196, 40);
	else
		color = make_color(64, 190, 72);
	if (lit)
		return color;
	// An unlit segment shows its colour faintly, as on a mixing desk.
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	return mix_color(color, panel, 200);
}


void
PeakView::_RenderVerticalSpan(uint8* span, uint32 length, float current,
	float peak, bool overshot)
{
	// span[0] is the bottom. Green to -6 dB, yellow to -1 dB, red above;
	// the peak stays as a lit line, and the top glows red after an overshoot.
	if (length < 2)
		return;
	uint32 split = (uint32)(std::min(current, 1.0f) * (length - 1) + 0.5f);
	uint32 last = (uint32)(std::min(peak, 1.0f) * (length - 1) + 0.5f);
	for (uint32 x = 0; x < length; x++) {
		float level = (float)x / (length - 1);
		bool lit = (current > 0.0f && x <= split)
			|| (peak > 0.0f && x + 1 >= last && x <= last + 1)
			|| (overshot && x + 3 >= length);
		rgb_color color = level_color(level, lit);
		span[0] = color.blue;
		span[1] = color.green;
		span[2] = color.red;
		span[3] = 255;
		span += 4;
	}
}


float
PeakView::_VerticalLabelWidth() const
{
	BFont font(be_plain_font);
	font.SetSize(ceilf(be_plain_font->Size() * 0.8f));
	return ceilf(font.StringWidth("-12")) + 4;
}


void
PeakView::_DrawVerticalLabels()
{
	// A small dB scale right of the bars: 0, -6 and -12 dB.
	BRect bars(_BackBitmapFrame());
	BFont font(be_plain_font);
	font.SetSize(ceilf(be_plain_font->Size() * 0.8f));
	SetFont(&font);
	font_height height;
	font.GetHeight(&height);
	SetHighColor(mix_color(ui_color(B_PANEL_TEXT_COLOR),
		ui_color(B_PANEL_BACKGROUND_COLOR), 96));
	SetLowColor(ui_color(B_PANEL_BACKGROUND_COLOR));
	const struct {
		float level;
		const char* label;
	} marks[] = { { 1.0f, "0" }, { 0.5f, "-6" }, { 0.25f, "-12" } };
	float right = Bounds().right;
	for (uint32 i = 0; i < B_COUNT_OF(marks); i++) {
		float y = bars.bottom - marks[i].level * bars.Height();
		float baseline = y + (height.ascent - height.descent) / 2;
		baseline = std::max(baseline, Bounds().top + height.ascent);
		baseline = std::min(baseline, Bounds().bottom - height.descent);
		DrawString(marks[i].label,
			BPoint(right - StringWidth(marks[i].label), baseline));
	}
}
// SPDX-SnippetEnd
