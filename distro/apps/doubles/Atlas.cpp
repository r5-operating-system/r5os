/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the pictures the board draws from a bitmap.
 */


#include "Atlas.h"

#include <Bitmap.h>
#include <R5Pebble.h>
#include <View.h>

#include <math.h>
#include <stdio.h>
#include <string.h>


// One pixel of empty space around every picture, so the linear filter of
// the GPU does not pick up its neighbour.


Atlas::Atlas()
	:
	fBitmap(NULL),
	fView(NULL),
	fScale(1),
	fShelfX(0),
	fShelfY(0),
	fShelfHeight(0),
	fGeneration(1)
{
	fBitmap = new(std::nothrow) BBitmap(BRect(0, 0, kSize - 1, kSize - 1),
		B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (fBitmap == NULL || fBitmap->InitCheck() != B_OK) {
		delete fBitmap;
		fBitmap = NULL;
		return;
	}
	fView = new BView(fBitmap->Bounds(), "atlas", B_FOLLOW_NONE,
		B_SUBPIXEL_PRECISE);
	fBitmap->AddChild(fView);
	Reset();
}


Atlas::~Atlas()
{
	delete fBitmap;
		// deletes fView with it
}


status_t
Atlas::InitCheck() const
{
	return fBitmap != NULL ? B_OK : B_NO_MEMORY;
}


void
Atlas::SetScale(float scale)
{
	if (scale <= 0 || scale == fScale)
		return;
	fScale = scale;
	Reset();
}


BSize
Atlas::SizeOf(BRect source) const
{
	return BSize((source.Width() + 1) / fScale,
		(source.Height() + 1) / fScale);
}


void
Atlas::Reset()
{
	fEntries.clear();
	fShelfX = 0;
	fShelfY = 0;
	fShelfHeight = 0;
	if (fBitmap != NULL)
		memset(fBitmap->Bits(), 0, fBitmap->BitsLength());
	fGeneration++;
}


bool
Atlas::_Place(int32 width, int32 height, BRect& frame)
{
	width += 2 * kPadding;
	height += 2 * kPadding;
	if (width > kSize || height > kSize)
		return false;
	if (fShelfX + width > kSize) {
		fShelfY += fShelfHeight;
		fShelfX = 0;
		fShelfHeight = 0;
	}
	if (fShelfY + height > kSize)
		return false;
	frame.Set(fShelfX + kPadding, fShelfY + kPadding,
		fShelfX + width - kPadding - 1, fShelfY + height - kPadding - 1);
	fShelfX += width;
	if (height > fShelfHeight)
		fShelfHeight = height;
	return true;
}


BRect
Atlas::Text(const char* text, const BFont& unitFont, rgb_color color)
{
	if (fBitmap == NULL || text == NULL)
		return BRect();
	BFont font(unitFont);
	if (fScale != 1)
		font.SetSize(unitFont.Size() * fScale);

	BString key;
	key.SetToFormat("T|%08" B_PRIx32 "|%04x|%.1f|%02x%02x%02x|%s",
		font.FamilyAndStyle(), (unsigned)font.Face(), font.Size(), color.red,
		color.green, color.blue, text);
	std::map<BString, BRect>::iterator found = fEntries.find(key);
	if (found != fEntries.end())
		return found->second;

	font_height height;
	font.GetHeight(&height);
	int32 width = (int32)ceilf(font.StringWidth(text)) + 2;
	int32 lineHeight = (int32)ceilf(height.ascent + height.descent) + 2;
	BRect frame;
	if (!_Place(width, lineHeight, frame))
		return BRect();

	if (fBitmap->Lock()) {
		fView->SetFont(&font);
		color.alpha = 255;
		fView->SetHighColor(color);
		// Composite keeps the coverage in the alpha channel, as libr5icons
		// paints its glyphs, so the edges stay smooth on any background.
		fView->SetDrawingMode(B_OP_ALPHA);
		fView->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_COMPOSITE);
		fView->DrawString(text, BPoint(frame.left + 1,
			frame.top + 1 + ceilf(height.ascent)));
		fView->Sync();
		fBitmap->Unlock();
	}
	fEntries[key] = frame;
	fGeneration++;
	return frame;
}


BRect
Atlas::Pebble(float side)
{
	if (fBitmap == NULL)
		return BRect();
	int32 pixels = (int32)floorf(side * fScale + 0.5f);
	BString key;
	key.SetToFormat("P|%d", (int)pixels);
	BRect frame = Find(key.String());
	if (frame.IsValid())
		return frame;

	// At the size it is shown, 1:1 (docs/ICONS.md, "The pebble").
	BBitmap* pebble = r5_pebble_bitmap(pixels);
	if (pebble == NULL)
		return BRect();
	frame = AddPicture(key.String(), pebble);
	delete pebble;
	return frame;
}


BRect
Atlas::Find(const char* key) const
{
	std::map<BString, BRect>::const_iterator found = fEntries.find(key);
	if (found == fEntries.end())
		return BRect();
	return found->second;
}


BRect
Atlas::AddPicture(const char* key, const BBitmap* picture)
{
	if (fBitmap == NULL || picture == NULL)
		return BRect();
	BRect frame = Find(key);
	if (frame.IsValid())
		return frame;
	int32 width = picture->Bounds().IntegerWidth() + 1;
	int32 height = picture->Bounds().IntegerHeight() + 1;
	if (!_Place(width, height, frame))
		return BRect();
	// Another colour space keeps its place, empty, as the pebble did.
	if (picture->ColorSpace() == B_RGBA32
		|| picture->ColorSpace() == B_RGB32) {
		const uint8* source = (const uint8*)picture->Bits();
		uint8* target = (uint8*)fBitmap->Bits();
		int32 sourceRow = picture->BytesPerRow();
		int32 targetRow = fBitmap->BytesPerRow();
		for (int32 y = 0; y < height; y++) {
			memcpy(target + ((int32)frame.top + y) * targetRow
					+ (int32)frame.left * 4,
				source + y * sourceRow, width * 4);
		}
	}
	fEntries[key] = frame;
	fGeneration++;
	return frame;
}
