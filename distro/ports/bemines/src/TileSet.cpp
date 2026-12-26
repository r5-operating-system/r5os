/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The pictures of the field.
 */


#include "TileSet.h"

#include <Application.h>
#include <Catalog.h>
#include <Font.h>
#include <Path.h>
#include <Roster.h>
#include <Shape.h>
#include <TranslationUtils.h>
#include <View.h>

#include <GlassTiles.h>
#include <R5Icons.h>
#include <R5UI.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <new>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TileSet"


namespace {


const char* const kR5Key = "R5";

// "BeMines" is the set BeMines calls Default.
const TileSet::Name kSets[] = {
	{ kR5Key, B_TRANSLATE_MARK("R5") },
	{ "Default", B_TRANSLATE_MARK("BeMines") },
	{ "Be", B_TRANSLATE_MARK("Be") },
	{ "Classic", B_TRANSLATE_MARK("Classic") },
	{ "Gray", B_TRANSLATE_MARK("Gray") }
};
const int32 kSetCount = sizeof(kSets) / sizeof(kSets[0]);

const char* const kTileFiles[kPictureCount] = { "unmarked", "down",
	"tilebase", "mine1", "mine2", "mine3", "mine4", "mine5", "mine6",
	"mine7", "mine8", "flag", "question", "mine", "hit", "notmine" };
const char* const kFaceFiles[kFaceCount] = { "smileybase", "smiley-worry",
	"smiley-win", "smiley-lose" };

const float kGrid = 24;
	// R5's tiles and faces are drawn on a grid of 24 by 24

const rgb_color kMineRed = { 214, 59, 64, 255 };
const rgb_color kFaceInk = { 42, 33, 0, 255 };


rgb_color
number_color(int32 digit, bool dark)
{
	// 1 blue, 2 green, 3 orange, 4 purple, 5 red, 6 teal, 7 and 8 gray,
	// each readable on an open tile in its mode.
	static const rgb_color kLight[] = { { 23, 105, 210, 255 },
		{ 34, 120, 50, 255 }, { 200, 74, 30, 255 }, { 107, 63, 181, 255 },
		{ 176, 36, 58, 255 }, { 12, 116, 126, 255 }, { 35, 50, 74, 255 },
		{ 92, 100, 114, 255 } };
	static const rgb_color kDark[] = { { 125, 183, 255, 255 },
		{ 121, 214, 138, 255 }, { 255, 157, 115, 255 },
		{ 195, 162, 255, 255 }, { 255, 143, 163, 255 },
		{ 111, 219, 227, 255 }, { 234, 240, 247, 255 },
		{ 176, 184, 197, 255 } };
	digit = std::max((int32)1, std::min(digit, (int32)8));
	return dark ? kDark[digit - 1] : kLight[digit - 1];
}


// A transparent picture to draw in; Take() gives its pixels.
class Canvas {
public:
	Canvas(int32 side)
		:
		fSide(side),
		fView(NULL),
		fBitmap(BRect(0, 0, side - 1, side - 1), B_BITMAP_ACCEPTS_VIEWS,
			B_RGBA32)
	{
		if (fBitmap.InitCheck() != B_OK)
			return;
		memset(fBitmap.Bits(), 0, fBitmap.BitsLength());
		fView = new BView(fBitmap.Bounds(), "canvas", B_FOLLOW_NONE,
			B_SUBPIXEL_PRECISE);
		fBitmap.AddChild(fView);
		if (!fBitmap.Lock()) {
			fView = NULL;
			return;
		}
		fView->SetDrawingMode(B_OP_ALPHA);
		fView->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		fView->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	}

	BView* View() const { return fView; }
	float Unit() const { return fSide / kGrid; }

	void Take(std::vector<uint32>& pixels)
	{
		pixels.assign(fSide * fSide, 0);
		if (fView == NULL)
			return;
		fView->Sync();
		fBitmap.Unlock();
		const uint8* bits = (const uint8*)fBitmap.Bits();
		for (int32 y = 0; y < fSide; y++) {
			memcpy(&pixels[y * fSide], bits + y * fBitmap.BytesPerRow(),
				fSide * 4);
		}
		fView = NULL;
	}

private:
	Canvas(const Canvas&) = delete;
	Canvas& operator=(const Canvas&) = delete;

	int32		fSide;
	BView*		fView;
	BBitmap		fBitmap;
};


void
fill_circle(BView* view, float x, float y, float radius, float unit)
{
	view->FillEllipse(BPoint(x * unit - 0.5f, y * unit - 0.5f),
		radius * unit, radius * unit);
}


void
line(BView* view, float x1, float y1, float x2, float y2, float unit)
{
	view->StrokeLine(BPoint(x1 * unit - 0.5f, y1 * unit - 0.5f),
		BPoint(x2 * unit - 0.5f, y2 * unit - 0.5f));
}


void
draw_plate(Canvas& canvas, bool open, bool pressed, bool hit, float corner,
	bool dark)
{
	BView* view = canvas.View();
	const float side = canvas.Unit() * kGrid;
	const float gap = std::max(1.0f, roundf(side / 28));
	corner = std::min(corner * 0.7f, side / 5);
		// a tile is smaller than a button
	BRect face(gap, gap, side - 1 - gap, side - 1 - gap);
	if (hit) {
		view->SetHighColor(kMineRed);
	} else if (open) {
		view->SetHighColor(make_color(255, 255, 255, dark ? 18 : 140));
	} else {
		rgb_color shadow = GlassTiles::kDarkSlate;
		shadow.alpha = dark ? 110 : 70;
		view->SetHighColor(shadow);
		view->FillRoundRect(face.OffsetByCopy(0, gap), corner, corner);
		rgb_color fill = dark ? make_color(67, 112, 167)
			: make_color(126, 183, 250);
		if (pressed) {
			fill = dark ? make_color(52, 89, 136)
				: make_color(92, 154, 230);
		}
		view->SetHighColor(fill);
	}
	view->FillRoundRect(face, corner, corner);
	if (open || pressed || hit)
		return;
	// The light edge of a glass tile, along the top.
	view->SetHighColor(255, 255, 255, dark ? 60 : 150);
	view->SetPenSize(gap);
	view->StrokeLine(BPoint(face.left + corner, face.top + gap / 2 - 0.5f),
		BPoint(face.right - corner, face.top + gap / 2 - 0.5f));
}


void
draw_flag(BView* view, float unit, bool dark)
{
	view->SetHighColor(dark ? make_color(240, 245, 250)
		: GlassTiles::kDarkSlate);
	view->SetPenSize(std::max(1.0f, 1.8f * unit));
	line(view, 8, 5, 8, 19, unit);
	BPoint cloth[5] = { BPoint(9, 5), BPoint(18, 5), BPoint(15.4f, 8.5f),
		BPoint(18, 12), BPoint(9, 12) };
	for (int32 i = 0; i < 5; i++) {
		cloth[i].x = cloth[i].x * unit - 0.5f;
		cloth[i].y = cloth[i].y * unit - 0.5f;
	}
	view->SetHighColor(GlassTiles::kTabYellow);
	view->FillPolygon(cloth, 5);
	view->SetHighColor(150, 105, 0);
	view->SetPenSize(std::max(0.8f, 0.7f * unit));
	view->StrokePolygon(cloth, 5);
}


void
draw_mine(BView* view, float unit, bool light)
{
	view->SetHighColor(light ? make_color(214, 222, 234)
		: GlassTiles::kDarkSlate);
	view->SetPenSize(std::max(1.0f, 1.8f * unit));
	line(view, 12, 5, 12, 19, unit);
	line(view, 5, 12, 19, 12, unit);
	line(view, 7.2f, 7.2f, 16.8f, 16.8f, unit);
	line(view, 16.8f, 7.2f, 7.2f, 16.8f, unit);
	fill_circle(view, 12, 12, 5, unit);
	view->SetHighColor(light ? make_color(90, 100, 118)
		: make_color(255, 255, 255, 220));
	fill_circle(view, 10.3f, 10.3f, 1.3f, unit);
}


void
draw_text(BView* view, const char* text, rgb_color color, float unit)
{
	BFont font = GlassTiles::number_font(15 * unit);
	view->SetFont(&font);
	view->SetHighColor(color);
	// The middle of the digit itself, not of the line it stands on.
	BRect box;
	escapement_delta delta = { 0, 0 };
	font.GetBoundingBoxesForStrings(&text, 1, B_SCREEN_METRIC, &delta, &box);
	const float middle = kGrid * unit / 2 - 0.5f;
	view->DrawString(text, BPoint(
		roundf(middle - (box.left + box.right) / 2),
		roundf(middle - (box.top + box.bottom) / 2)));
}


void
draw_tile(Canvas& canvas, TilePicture which, float corner, bool dark)
{
	BView* view = canvas.View();
	if (view == NULL)
		return;
	const float unit = canvas.Unit();
	const bool closed = which == kPictureClosed || which == kPicturePressed
		|| which == kPictureFlag || which == kPictureQuestion;
	draw_plate(canvas, !closed, which == kPicturePressed,
		which == kPictureHit, corner, dark);

	if (which >= kPictureOne && which <= kPictureEight) {
		const int32 digit = which - kPictureOne + 1;
		const char text[2] = { (char)('0' + digit), '\0' };
		draw_text(view, text, number_color(digit, dark), unit);
		return;
	}
	switch (which) {
		case kPictureFlag:
			draw_flag(view, unit, dark);
			break;
		case kPictureQuestion:
			draw_text(view, "?", dark ? make_color(240, 245, 250)
				: GlassTiles::kDarkSlate, unit);
			break;
		case kPictureMine:
			draw_mine(view, unit, dark);
			break;
		case kPictureHit:
			draw_mine(view, unit, false);
			break;
		case kPictureWrongFlag:
			draw_mine(view, unit, dark);
			view->SetHighColor(kMineRed);
			view->SetPenSize(std::max(1.5f, 2.6f * unit));
			line(view, 5, 5, 19, 19, unit);
			line(view, 19, 5, 5, 19, unit);
			break;
		default:
			break;
	}
}


void
draw_face(Canvas& canvas, Face face)
{
	BView* view = canvas.View();
	if (view == NULL)
		return;
	const float unit = canvas.Unit();
	view->SetHighColor(150, 105, 0);
	fill_circle(view, 12, 12, 11, unit);
	view->SetHighColor(GlassTiles::kTabYellow);
	fill_circle(view, 12, 12, 10.1f, unit);

	view->SetHighColor(kFaceInk);
	view->SetPenSize(std::max(1.0f, 1.6f * unit));
	const BPoint mouth(12 * unit - 0.5f, 13 * unit - 0.5f);
	switch (face) {
		case kFaceWorried:
			fill_circle(view, 8.4f, 9.5f, 1.8f, unit);
			fill_circle(view, 15.6f, 9.5f, 1.8f, unit);
			fill_circle(view, 12, 16.2f, 2.3f, unit);
			break;
		case kFaceWon:
			// sunglasses
			line(view, 3.4f, 8.4f, 20.6f, 8.4f, unit);
			fill_circle(view, 8.2f, 10, 2.9f, unit);
			fill_circle(view, 15.8f, 10, 2.9f, unit);
			view->StrokeArc(mouth, 5 * unit, 4.6f * unit, 195, 150);
			break;
		case kFaceLost:
			line(view, 6.8f, 7.8f, 10, 11, unit);
			line(view, 10, 7.8f, 6.8f, 11, unit);
			line(view, 14, 7.8f, 17.2f, 11, unit);
			line(view, 17.2f, 7.8f, 14, 11, unit);
			view->StrokeArc(BPoint(mouth.x, 19 * unit), 4.4f * unit,
				3.4f * unit, 25, 130);
			break;
		default:
			fill_circle(view, 8.4f, 9.6f, 1.6f, unit);
			fill_circle(view, 15.6f, 9.6f, 1.6f, unit);
			view->StrokeArc(mouth, 5 * unit, 4.6f * unit, 195, 150);
			break;
	}
}


}	// namespace


// One picture of a set, as straight B_RGBA32.
struct TileSet::Source {
	struct Picture {
		int32				width;
		int32				height;
		std::vector<uint32>	pixels;

		Picture()
			:
			width(0),
			height(0)
		{
		}

		status_t Load(const BPath& folder, const char* name)
		{
			BString file(name);
			file << ".png";
			BPath path(folder.Path(), file.String());
			BBitmap* read = BTranslationUtils::GetBitmap(path.Path());
			if (read == NULL)
				return B_ENTRY_NOT_FOUND;
			const BRect bounds = read->Bounds();
			BBitmap bitmap(bounds, 0, B_RGBA32);
			status_t status = bitmap.InitCheck();
			if (status == B_OK)
				status = bitmap.ImportBits(read);
			const bool opaque = read->ColorSpace() != B_RGBA32;
			delete read;
			if (status != B_OK)
				return status;
			width = bounds.IntegerWidth() + 1;
			height = bounds.IntegerHeight() + 1;
			pixels.resize(width * height);
			for (int32 y = 0; y < height; y++) {
				memcpy(&pixels[y * width], (const uint8*)bitmap.Bits()
					+ y * bitmap.BytesPerRow(), width * 4);
			}
			if (opaque) {
				for (size_t i = 0; i < pixels.size(); i++)
					pixels[i] |= 0xff000000;
			}
			return B_OK;
		}

		// Any size: each new pixel is the mean of the part of the picture
		// it covers, so enlarged pixels stay sharp and none is lost.
		void Resize(int32 newWidth, int32 newHeight,
			std::vector<uint32>& result) const
		{
			result.assign(newWidth * newHeight, 0);
			for (int32 y = 0; y < newHeight; y++) {
				const float top = (float)y * height / newHeight;
				const float bottom = (float)(y + 1) * height / newHeight;
				for (int32 x = 0; x < newWidth; x++) {
					const float left = (float)x * width / newWidth;
					const float right = (float)(x + 1) * width / newWidth;
					result[y * newWidth + x] = _Mean(left, top, right,
						bottom);
				}
			}
		}

	private:
		uint32 _Mean(float left, float top, float right, float bottom) const
		{
			float sum[4] = { 0, 0, 0, 0 };
			float area = 0;
			const int32 lastY = std::min(height, (int32)ceilf(bottom));
			const int32 lastX = std::min(width, (int32)ceilf(right));
			for (int32 sy = (int32)top; sy < lastY; sy++) {
				const float high = std::min(bottom, sy + 1.0f)
					- std::max(top, (float)sy);
				for (int32 sx = (int32)left; sx < lastX; sx++) {
					const float part = high * (std::min(right, sx + 1.0f)
						- std::max(left, (float)sx));
					if (part <= 0)
						continue;
					const uint32 pixel = pixels[sy * width + sx];
					const float alpha = (pixel >> 24) * part;
					sum[0] += (pixel & 0xff) * alpha;
					sum[1] += ((pixel >> 8) & 0xff) * alpha;
					sum[2] += ((pixel >> 16) & 0xff) * alpha;
					sum[3] += alpha;
					area += part;
				}
			}
			if (area <= 0 || sum[3] <= 0)
				return 0;
			uint32 pixel = (uint32)(sum[3] / area + 0.5f) << 24;
			for (int32 i = 0; i < 3; i++)
				pixel |= (uint32)(sum[i] / sum[3] + 0.5f) << (i * 8);
			return pixel;
		}
	};

	Picture					tiles[kPictureCount];
	Picture					faces[kFaceCount];
};


TileSet::TileSet()
	:
	fKey(kR5Key),
	fSources(NULL),
	fSide(0),
	fCorner(0),
	fDark(false)
{
}


TileSet::~TileSet()
{
	delete fSources;
}


int32
TileSet::CountSets()
{
	return kSetCount;
}


TileSet::Name
TileSet::SetAt(int32 index)
{
	return kSets[std::max((int32)0, std::min(index, kSetCount - 1))];
}


status_t
TileSet::Use(const char* key)
{
	int32 index = 0;
	while (index < kSetCount && strcmp(kSets[index].key, key) != 0)
		index++;
	if (index == kSetCount)
		return B_NAME_NOT_FOUND;

	Source* sources = NULL;
	if (strcmp(key, kR5Key) != 0) {
		app_info info;
		status_t status = be_app->GetAppInfo(&info);
		if (status != B_OK)
			return status;
		BPath folder(&info.ref);
		folder.GetParent(&folder);
		folder.Append("themes");
		folder.Append(key);
		sources = new Source();
		for (int32 i = 0; status == B_OK && i < kPictureCount; i++)
			status = sources->tiles[i].Load(folder, kTileFiles[i]);
		for (int32 i = 0; status == B_OK && i < kFaceCount; i++)
			status = sources->faces[i].Load(folder, kFaceFiles[i]);
		if (status != B_OK) {
			delete sources;
			return status;
		}
	}
	delete fSources;
	fSources = sources;
	fKey = key;
	fSide = 0;
		// Prepare() makes the tiles again
	return B_OK;
}


void
TileSet::Prepare(int32 side, float corner, bool dark)
{
	side = std::max((int32)1, side);
	if (side == fSide && corner == fCorner && dark == fDark)
		return;
	fSide = side;
	fCorner = corner;
	fDark = dark;
	for (int32 i = 0; i < kPictureCount; i++) {
		if (_IsDrawn()) {
			Canvas canvas(side);
			draw_tile(canvas, (TilePicture)i, corner, dark);
			canvas.Take(fTiles[i]);
		} else
			fSources->tiles[i].Resize(side, side, fTiles[i]);
	}
}


const uint32*
TileSet::Tile(TilePicture which) const
{
	if (which < 0 || which >= kPictureCount || fTiles[which].empty())
		return NULL;
	return fTiles[which].data();
}


BBitmap*
TileSet::MakeFace(Face face, float side) const
{
	// The bitmap in units, with its sharp picture for a scaled screen
	// (r5_bitmap_set_sharp()).
	const float scale = r5_sharp_scale();
	BBitmap* result = NULL;
	for (int32 pass = 0; pass < (scale > 1 ? 2 : 1); pass++) {
		const int32 pixels = std::max((int32)1, (int32)floorf(
			roundf(side) * (pass == 0 ? 1 : scale)));
		std::vector<uint32> bits;
		if (_IsDrawn()) {
			Canvas canvas(pixels);
			draw_face(canvas, face);
			canvas.Take(bits);
		} else
			fSources->faces[face].Resize(pixels, pixels, bits);

		BBitmap* bitmap = new(std::nothrow) BBitmap(
			BRect(0, 0, pixels - 1, pixels - 1), 0, B_RGBA32);
		if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
			delete bitmap;
			return result;
		}
		for (int32 y = 0; y < pixels; y++) {
			memcpy((uint8*)bitmap->Bits() + y * bitmap->BytesPerRow(),
				&bits[y * pixels], pixels * 4);
		}
		if (pass == 0)
			result = bitmap;
		else
			r5_bitmap_set_sharp(result, bitmap);
	}
	return result;
}
