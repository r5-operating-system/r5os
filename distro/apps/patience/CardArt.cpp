/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the faces and the back of the cards.
 */


#include "CardArt.h"

#include <Application.h>
#include <Bitmap.h>
#include <DataIO.h>
#include <GradientLinear.h>
#include <R5Pebble.h>
#include <Resources.h>
#include <Shape.h>
#include <TranslationUtils.h>
#include <View.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <vector>


namespace {

// The resource scripts/generate-patience-cards.py's cards.png becomes
// (the Jamfile adds it with AddFileDataResource).
const type_code kFacesType = B_RAW_TYPE;
const int32 kFacesID = 1;

const int32 kColumns = 13;
const int32 kRows = 4;
const float kCornerShare = 0.075f;
	// as in the generator: the corner radius as a share of the width


// An area average from one B_RGBA32 picture into another, with the alpha
// premultiplied while it is summed, so no colour bleeds out of a
// transparent corner. Every target pixel is the mean of the source area
// it covers, so a line of the deck stays a clean line at any smaller size.
void
scale_area(const uint8* source, int32 sourceWidth, int32 sourceHeight,
	int32 sourceRow, uint8* target, int32 targetWidth, int32 targetHeight,
	int32 targetRow)
{
	float stepX = (float)sourceWidth / targetWidth;
	float stepY = (float)sourceHeight / targetHeight;
	std::vector<float> line(targetWidth * 4);
	std::vector<float> sum(targetWidth * 4);

	for (int32 y = 0; y < targetHeight; y++) {
		std::fill(sum.begin(), sum.end(), 0.0f);
		float top = y * stepY;
		float bottom = std::min((float)sourceHeight, top + stepY);
		for (int32 sy = (int32)top; sy < sourceHeight && sy < bottom; sy++) {
			float weightY = std::min(bottom, (float)sy + 1)
				- std::max(top, (float)sy);
			if (weightY <= 0)
				continue;
			const uint8* row = source + sy * sourceRow;
			for (int32 x = 0; x < targetWidth; x++) {
				float left = x * stepX;
				float right = std::min((float)sourceWidth, left + stepX);
				float b = 0, g = 0, r = 0, a = 0;
				for (int32 sx = (int32)left; sx < sourceWidth && sx < right;
						sx++) {
					float weight = std::min(right, (float)sx + 1)
						- std::max(left, (float)sx);
					const uint8* pixel = row + sx * 4;
					float alpha = pixel[3] * weight;
					b += pixel[0] * alpha;
					g += pixel[1] * alpha;
					r += pixel[2] * alpha;
					a += alpha;
				}
				line[x * 4] = b;
				line[x * 4 + 1] = g;
				line[x * 4 + 2] = r;
				line[x * 4 + 3] = a;
			}
			for (int32 i = 0; i < targetWidth * 4; i++)
				sum[i] += line[i] * weightY;
		}
		uint8* out = target + y * targetRow;
		float area = stepX * stepY;
		for (int32 x = 0; x < targetWidth; x++) {
			float a = sum[x * 4 + 3];
			if (a <= 0) {
				memset(out + x * 4, 0, 4);
				continue;
			}
			for (int32 c = 0; c < 3; c++) {
				out[x * 4 + c] = (uint8)std::min(255.0f,
					sum[x * 4 + c] / a + 0.5f);
			}
			out[x * 4 + 3] = (uint8)std::min(255.0f, a / area + 0.5f);
		}
	}
}


// The rounded corners as alpha, with a soft edge one pixel wide.
void
round_corners(BBitmap* bitmap, float radius)
{
	uint8* bits = (uint8*)bitmap->Bits();
	int32 row = bitmap->BytesPerRow();
	int32 width = bitmap->Bounds().IntegerWidth() + 1;
	int32 height = bitmap->Bounds().IntegerHeight() + 1;
	int32 reach = (int32)ceilf(radius);
	for (int32 y = 0; y < height; y++) {
		for (int32 x = 0; x < width; x++) {
			float cx;
			float cy;
			if (x < reach)
				cx = radius;
			else if (x >= width - reach)
				cx = width - radius;
			else
				continue;
			if (y < reach)
				cy = radius;
			else if (y >= height - reach)
				cy = height - radius;
			else
				continue;
			float dx = x + 0.5f - cx;
			float dy = y + 0.5f - cy;
			if ((x < reach) != (dx < 0) || (y < reach) != (dy < 0))
				continue;
			float distance = sqrtf(dx * dx + dy * dy);
			float coverage = std::min(1.0f,
				std::max(0.0f, radius - distance + 0.5f));
			uint8* pixel = bits + y * row + x * 4;
			pixel[3] = (uint8)(pixel[3] * coverage + 0.5f);
		}
	}
}


// One row of the back's waves: the path of the sketch, a hump up and a
// hump down every `period`, across the card.
void
add_wave(BShape& shape, float y, float width, float period)
{
	float half = period / 2;
	float lift = period * 0.15f;
	shape.MoveTo(BPoint(-period, y));
	for (float x = -period; x < width + period; x += period) {
		BPoint up[3] = { BPoint(x + half * 0.25f, y - lift),
			BPoint(x + half * 0.75f, y - lift), BPoint(x + half, y) };
		shape.BezierTo(up);
		BPoint down[3] = { BPoint(x + half * 1.25f, y + lift),
			BPoint(x + half * 1.75f, y + lift), BPoint(x + period, y) };
		shape.BezierTo(down);
	}
}


}	// namespace


CardArt::CardArt()
	:
	fSource(NULL),
	fFaces(NULL),
	fBack(NULL),
	fWidth(0),
	fHeight(0)
{
}


CardArt::~CardArt()
{
	delete fSource;
	delete fFaces;
	delete fBack;
}


status_t
CardArt::Load()
{
	if (fSource != NULL)
		return B_OK;
	BResources* resources = be_app != NULL ? be_app->AppResources() : NULL;
	if (resources == NULL)
		return B_NO_INIT;
	size_t size = 0;
	const void* data = resources->LoadResource(kFacesType, kFacesID, &size);
	if (data == NULL || size == 0)
		return B_ENTRY_NOT_FOUND;
	BMemoryIO input(data, size);
	BBitmap* bitmap = BTranslationUtils::GetBitmap(&input);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		fprintf(stderr, "Patience: the card faces could not be read\n");
		return B_ERROR;
	}
	if (bitmap->ColorSpace() != B_RGBA32) {
		// The translator gives B_RGBA32 for a PNG with alpha; anything
		// else is drawn into one.
		BBitmap* converted = new(std::nothrow) BBitmap(bitmap->Bounds(),
			B_BITMAP_NO_SERVER_LINK, B_RGBA32);
		if (converted == NULL || converted->InitCheck() != B_OK
			|| converted->ImportBits(bitmap) != B_OK) {
			delete converted;
			delete bitmap;
			return B_ERROR;
		}
		delete bitmap;
		bitmap = converted;
	}
	fSource = bitmap;
	float width = fWidth;
	fWidth = 0;
	if (width > 0)
		SetWidth(width);
	return B_OK;
}


bool
CardArt::HasFaces() const
{
	return fFaces != NULL;
}


float
CardArt::Radius() const
{
	return roundf(fWidth * kCornerShare * 2) / 2;
}


void
CardArt::SetWidth(float width)
{
	width = floorf(std::max(16.0f, width));
	if (width == fWidth)
		return;
	fWidth = width;
	fHeight = roundf(width * 1.5f);
	_MakeFaces();
	_MakeBack();
}


BRect
CardArt::FaceFrame(int32 card) const
{
	int32 column = card % kColumns;
	int32 row = card / kColumns;
	return BRect(column * fWidth, row * fHeight,
		(column + 1) * fWidth - 1, (row + 1) * fHeight - 1);
}


void
CardArt::_MakeFaces()
{
	delete fFaces;
	fFaces = NULL;
	if (fSource == NULL)
		return;
	int32 width = (int32)fWidth * kColumns;
	int32 height = (int32)fHeight * kRows;
	BBitmap* faces = new(std::nothrow) BBitmap(
		BRect(0, 0, width - 1, height - 1), 0, B_RGBA32);
	if (faces == NULL || faces->InitCheck() != B_OK) {
		delete faces;
		return;
	}
	BRect source = fSource->Bounds();
	scale_area((const uint8*)fSource->Bits(), source.IntegerWidth() + 1,
		source.IntegerHeight() + 1, fSource->BytesPerRow(),
		(uint8*)faces->Bits(), width, height, faces->BytesPerRow());
	fFaces = faces;
}


void
CardArt::_MakeBack()
{
	delete fBack;
	fBack = NULL;
	BRect bounds(0, 0, fWidth - 1, fHeight - 1);
	BBitmap* back = new(std::nothrow) BBitmap(bounds,
		B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (back == NULL || back->InitCheck() != B_OK) {
		delete back;
		return;
	}
	BView* view = new BView(bounds, "back", B_FOLLOW_NONE, 0);
	back->AddChild(view);
	if (!back->Lock()) {
		delete back;
		return;
	}

	float w = fWidth;
	float h = fHeight;
	// R5 blue glass: sky blue at the top left, deeper at the bottom right.
	BGradientLinear blue(BPoint(0, 0), BPoint(w, h));
	blue.AddColor(make_color(0x38, 0x98, 0xff), 0);
	blue.AddColor(make_color(0x00, 0x84, 0xff), 110);
	blue.AddColor(make_color(0x00, 0x66, 0xd0), 255);
	view->FillRect(bounds, blue);

	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	// Thin white wave lines over the whole back.
	float period = std::max(8.0f, roundf(w * 0.4f));
	BShape waves;
	for (float y = period * 0.2f; y < h + period; y += period * 0.4f)
		add_wave(waves, y, w, period);
	view->SetHighColor(255, 255, 255, 56);
	view->SetPenSize(std::max(1.0f, w / 90));
	view->StrokeShape(&waves);

	// The light of the glass: brighter at the top left, a little darker
	// at the bottom right.
	BGradientLinear light(BPoint(0, 0), BPoint(w * 0.55f, h * 0.7f));
	light.AddColor(make_color(255, 255, 255, 56), 0);
	light.AddColor(make_color(255, 255, 255, 0), 115);
	light.AddColor(make_color(0, 40, 120, 0), 160);
	light.AddColor(make_color(0, 40, 120, 64), 255);
	view->FillRect(bounds, light);

	// The white inner edge.
	float inset = roundf(w * 0.06f);
	float radius = Radius();
	BRect inner = bounds.InsetByCopy(inset, inset);
	view->SetPenSize(std::max(1.5f, w / 70));
	view->SetHighColor(255, 255, 255, 150);
	view->StrokeRoundRect(inner, std::max(2.0f, radius - inset / 2),
		std::max(2.0f, radius - inset / 2));

	// The R5 wave pebble in the middle, at the size it is shown, on a
	// white disc so its blue reads against the blue glass.
	float side = roundf(w * 0.42f);
	BPoint center(floorf(w / 2), floorf(h / 2));
	float disc = roundf(side * 0.68f);
	view->SetHighColor(255, 255, 255, 235);
	view->FillEllipse(center, disc, disc);
	view->SetPenSize(std::max(1.0f, w / 100));
	view->SetHighColor(0, 60, 150, 70);
	view->StrokeEllipse(center, disc, disc);
	BBitmap* pebble = r5_pebble_bitmap(side);
	if (pebble != NULL) {
		BRect frame = pebble->Bounds();
		view->DrawBitmap(pebble, BPoint(
			floorf(center.x - (frame.Width() + 1) / 2),
			floorf(center.y - (frame.Height() + 1) / 2)));
		delete pebble;
	}
	view->Sync();
	back->RemoveChild(view);
	delete view;
	back->Unlock();

	round_corners(back, radius);
	fBack = back;
}
