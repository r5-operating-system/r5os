/*
 * Copyright 2011, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Philippe Houdoin
 */


#include "TestPageView.h"

#include <math.h>

#include <Catalog.h>
#include <Font.h>
#include <GradientLinear.h>
#include <GridLayoutBuilder.h>
#include <GroupLayoutBuilder.h>
#include <LayoutUtils.h>
#include <TextView.h>
#include <String.h>
#include <StringView.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Pebble.h>
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifndef R5_TEST_PAGE_NO_PRINTER_ITEM
// SPDX-SnippetEnd
#include "PrinterListView.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#endif
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TestPageView"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark PebbleView


// The R5 pebble, where Haiku's page had its leaf. It takes the height the
// leaf had: a third of the width, about.
static const float kPebbleShare = 121.0f / 372.0f;

// The view is measured in points, 72 to an inch.
static const float kPointsPerInch = 72.0f;
static const int32 kMaxResolution = 600;


class PebbleView : public BView {
public:
								PebbleView(int32 resolution);
	virtual	void				Draw(BRect updateRect);

private:
			int32				fResolution;
};


PebbleView::PebbleView(int32 resolution)
	:
	BView("pebbleview", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fResolution(min_c(resolution, kMaxResolution))
{
	SetViewColor(255, 255, 255);
}


/*!	Draws the pebble in the dots of the printer: the bitmap has as many pixels
	as the pebble gets dots on the paper, so it is sharp there and not scaled.
	It is put on white first, because not every printer driver knows a
	see-through edge.
*/
void
PebbleView::Draw(BRect updateRect)
{
	float side = floorf(min_c(Bounds().Width() * kPebbleShare,
		Bounds().Height()));
	if (side < 1.0f)
		return;

	BBitmap* pebble = r5_pebble_bitmap(side * fResolution / kPointsPerInch);
	if (pebble == NULL)
		return;

	uint8* row = (uint8*)pebble->Bits();
	int32 width = pebble->Bounds().IntegerWidth() + 1;
	int32 height = pebble->Bounds().IntegerHeight() + 1;
	for (int32 y = 0; y < height; y++) {
		uint8* pixel = row;
		for (int32 x = 0; x < width; x++) {
			uint8 alpha = pixel[3];
			for (int32 i = 0; i < 3; i++)
				pixel[i] = (pixel[i] * alpha + 255 * (255 - alpha)) / 255;
			pixel[3] = 255;
			pixel += 4;
		}
		row += pebble->BytesPerRow();
	}

	BRect frame(0, 0, side - 1, side - 1);
	frame.OffsetTo(floorf((Bounds().Width() - side) / 2), 0);
	SetDrawingMode(B_OP_COPY);
	DrawBitmap(pebble, pebble->Bounds(), frame);
	delete pebble;
}


// SPDX-SnippetEnd
// #pragma mark -


class RadialLinesView : public BView {
public:
								RadialLinesView();

	virtual	void				Draw(BRect updateRect);

	virtual bool				HasHeightForWidth() { return true; }
	virtual void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);
};


RadialLinesView::RadialLinesView()
	: BView("radiallinesview", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
	SetViewColor(255, 255, 255);
}


void
RadialLinesView::GetHeightForWidth(float width,
	float* min, float* max, float* preferred)
{
	// Enforce a width/height ratio of 1

	if (min)
		*min = width;

	if (max)
		*max = width;

	if (preferred)
		*preferred = width;
}


void
RadialLinesView::Draw(BRect updateRect)
{
	const rgb_color black = { 0, 0, 0, 255 };
	const int angleStep = 4;

	BRect rect(Bounds());
	float size = rect.Width();
	if (size > rect.Height())
		size = rect.Height();
	size *= 0.45; // leave 10% of margin

	BPoint center(rect.Width() / 2, rect.Height() / 2);

	BeginLineArray(360 / angleStep);
	for (int i = 0; i < 360; i += angleStep) {
		double angle = i * M_PI / 180;
		BPoint pt(size * cos(angle), size * sin(angle));
		AddLine(center, center + pt, black);
	}
	EndLineArray();
}


// #pragma mark -


static const struct {
	const char* name;
	rgb_color	color;
} kColorGradients[] = {
	{ B_TRANSLATE_MARK("Red"), 		{255, 0, 0, 255} },
	{ B_TRANSLATE_MARK("Green"), 	{0, 255, 0, 255} },
	{ B_TRANSLATE_MARK("Blue"), 	{0, 0, 255, 255} },
	{ B_TRANSLATE_MARK("Yellow"), 	{255, 255, 0, 255} },
	{ B_TRANSLATE_MARK("Magenta"), 	{255, 0, 255, 255} },
	{ B_TRANSLATE_MARK("Cyan"), 	{0, 255, 255, 255} },
	{ B_TRANSLATE_MARK("Black"), 	{0, 0, 0, 255} }
};
static const int kNumColorGradients = sizeof(kColorGradients)
	/ sizeof(kColorGradients[0]);


class ColorGradientView : public BView {
public:
								ColorGradientView(rgb_color color);
	virtual	void				Draw(BRect updateRect);

private:
			rgb_color			fColor;
};


ColorGradientView::ColorGradientView(rgb_color color)
	:
	BView("colorgradientview", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fColor(color)
{
}


void
ColorGradientView::Draw(BRect updateRect)
{
	BRect rect(Bounds());

	BGradientLinear gradient(rect.LeftTop(), rect.RightBottom());
	rgb_color white = make_color(255, 255, 255);
	gradient.AddColor(white, 0.0);
	gradient.AddColor(fColor, 255.0);

	FillRect(rect, gradient);
	StrokeRect(rect);
}


// #pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifndef R5_TEST_PAGE_NO_PRINTER_ITEM
// SPDX-SnippetEnd
TestPageView::TestPageView(BRect frame, PrinterItem* printer)
	: BView(frame, "testpage", B_FOLLOW_ALL,
		B_DRAW_ON_CHILDREN | B_FULL_UPDATE_ON_RESIZE),
	fPrinter(printer)
{
	SetViewColor(255, 255, 255);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fName = fPrinter->Name();
	fDriver = fPrinter->Driver();
	fTransport = fPrinter->Transport();
	fTransportAddress = fPrinter->TransportAddress();
	fResolution = 300;
// SPDX-SnippetEnd
}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#endif


TestPageView::TestPageView(BRect frame, const char* name, const char* driver,
	const char* transport, const char* transportAddress, int32 resolution)
	: BView(frame, "testpage", B_FOLLOW_ALL,
		B_DRAW_ON_CHILDREN | B_FULL_UPDATE_ON_RESIZE),
	fPrinter(NULL),
	fName(name),
	fDriver(driver),
	fTransport(transport),
	fTransportAddress(transportAddress),
	fResolution(resolution)
{
	SetViewColor(255, 255, 255);
}
// SPDX-SnippetEnd


void
TestPageView::AttachedToWindow()
{
	BTextView* statusView = new BTextView("statusView",
		be_plain_font, NULL, B_WILL_DRAW);

	statusView->SetInsets(10, 10, 10, 10);
	statusView->MakeEditable(false);
	statusView->MakeSelectable(false);

	const char* title = B_TRANSLATE("Test page");
	BString text;
	text << title << "\n\n";
	text << B_TRANSLATE(
		"Printer: %printer_name%\n"
		"Driver:  %driver%\n");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	text.ReplaceFirst("%printer_name%", fName);
	text.ReplaceFirst("%driver%", fDriver);
	if (fTransport.Length() > 0) {
// SPDX-SnippetEnd

		text << B_TRANSLATE("Transport: %transport% %transport_address%");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		text.ReplaceFirst("%transport%", fTransport);
		text.ReplaceFirst("%transport_address%", fTransportAddress);
// SPDX-SnippetEnd

	}

	statusView->SetText(text.String());
	BFont font;
	statusView->SetStylable(true);
	statusView->GetFont(&font);
	font.SetFace(B_BOLD_FACE);
	font.SetSize(font.Size() * 1.7);
	statusView->SetFontAndColor(0, strlen(title), &font);

	BGridLayoutBuilder gradients(2.0);
	gradients.View()->SetViewColor(B_TRANSPARENT_COLOR);

	for (int i = 0; i < kNumColorGradients; ++i) {
		BStringView* label = new BStringView(kColorGradients[i].name,
			B_TRANSLATE_NOCOLLECT(kColorGradients[i].name));
		// label->SetAlignment(B_ALIGN_RIGHT);
		gradients.Add(label, 0, i);
		gradients.Add(new ColorGradientView(kColorGradients[i].color), 1, i);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	SetLayout(new BGroupLayout(B_HORIZONTAL));
	AddChild(BGroupLayoutBuilder(B_VERTICAL, 0)
		.Add(BGroupLayoutBuilder(B_HORIZONTAL, 0)
			.Add(statusView)
			.Add(new PebbleView(fResolution))
		)
		.Add(BGroupLayoutBuilder(B_HORIZONTAL, 0)
			.Add(gradients, 0.60)
			.Add(new RadialLinesView(), 0.40)
		)
		.AddGlue()
		.End()
	);
// SPDX-SnippetEnd

	// set layout background color to transparent instead
	// of default UI panel color
	ChildAt(0)->SetViewColor(B_TRANSPARENT_COLOR);
}


void
TestPageView::DrawAfterChildren(BRect updateRect)
{
	// Draw corners marks

	float width = Bounds().Width();
	float height = Bounds().Height();
	float minDimension = MIN(width, height);

	float size = minDimension * 0.05;

	SetPenSize(3.0);

	BPoint pt = Bounds().LeftTop();
	StrokeLine(pt, BPoint(pt.x + size, pt.y));
	StrokeLine(pt, BPoint(pt.x, pt.y + size));

	pt = Bounds().RightTop();
	StrokeLine(pt, BPoint(pt.x - size, pt.y));
	StrokeLine(pt, BPoint(pt.x, pt.y + size));

	pt = Bounds().RightBottom();
	StrokeLine(pt, BPoint(pt.x - size, pt.y));
	StrokeLine(pt, BPoint(pt.x, pt.y - size));

	pt = Bounds().LeftBottom();
	StrokeLine(pt, BPoint(pt.x + size, pt.y));
	StrokeLine(pt, BPoint(pt.x, pt.y - size));
}
