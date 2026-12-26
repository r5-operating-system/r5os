/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of HexVexed.
 */


#include "HexField.h"

#include <Bitmap.h>
#include <GradientLinear.h>
#include <String.h>
#include <View.h>

#include <math.h>

#include <algorithm>

#include <Atlas.h>
#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


static const float kHalfHeight = 0.8660254f;
	// of a tile, of its radius
static const float kColumnStep = 1.62f;
static const float kRowStep = 1.06f;
	// of a tile's height
static const rgb_color kFits = { 74, 222, 128, 255 };
static const bigtime_t kGlideTime = 180000;

// One for each number; the numbers are in white on them.
static const rgb_color kNumberColors[HexGame::kMaxBase] = {
	{ 0x33, 0x41, 0x55, 255 }, { 0xD9, 0x3D, 0x42, 255 },
	{ 0xE8, 0x72, 0x25, 255 }, { 0xB9, 0x8A, 0x00, 255 },
	{ 0x3C, 0x93, 0x4C, 255 }, { 0x17, 0x8F, 0x88, 255 },
	{ 0x00, 0x78, 0xE8, 255 }, { 0x5B, 0x5B, 0xD6, 255 },
	{ 0x93, 0x50, 0xCC, 255 }, { 0xC8, 0x3D, 0x8D, 255 },
	{ 0x7A, 0x5A, 0x43, 255 }, { 0x5D, 0x6B, 0x7E, 255 },
	{ 0x8C, 0x2F, 0x39, 255 }, { 0x26, 0x5D, 0x3A, 255 },
	{ 0x1F, 0x4E, 0x8C, 255 }, { 0x5A, 0x2E, 0x82, 255 }
};


HexField::HexField()
	:
	GameField("HexVexed", 600, 330),
	fCursor(0),
	fHeld(-1),
	fDragging(false),
	fGliding(-1),
	fGlideStart(0),
	fRadius(0),
	fSecond(0)
{
}


HexField::~HexField()
{
	StopAndJoin();
}


void
HexField::Start(int side, int base, uint32 seed)
{
	Change change(this);
	fGame.Start(side, base, seed);
	fCursor = fGame.CountTiles();
	fHeld = -1;
	fDragging = false;
	fGliding = -1;
	LayoutField();
}


bool
HexField::Restore(int side, int base, const int8_t* numbers,
	size_t numberCount, const int8_t* places, size_t placeCount)
{
	Change change(this);
	if (!fGame.Restore(side, base, numbers, numberCount, places, placeCount))
		return false;
	fCursor = fGame.CountTiles();
	LayoutField();
	return true;
}


bool
HexField::StepMoves(MoveStep step)
{
	Change change(this);
	const std::vector<int8_t> before = fGame.Places();
	fHeld = -1;
	fDragging = false;
	const bool moved = step == kOneBack ? fGame.Undo()
		: step == kOneForward ? fGame.Redo() : fGame.Restart();
	if (!moved || step == kToStart)
		return moved;
	// The one tile that moved glides to its place.
	for (size_t i = 0; i < before.size(); i++) {
		const int tile = fGame.TileAt(i);
		if (tile < 0 || before[i] == tile)
			continue;
		fGliding = i;
		fGlideFrom = _Middle(std::find(before.begin(), before.end(), tile)
			- before.begin());
		fGlideStart = system_time();
	}
	return true;
}


// #pragma mark - drawing


void
HexField::LayoutField()
{
	const int side = fGame.Side();
	SetBoard(Room());
	const float edge = 12 * Unit();
	const float between = 0.7f;
	const float grid = (side - 1) * kColumnStep + 2;
	const float height = kHalfHeight * 2
		* (1 + (side - 1) * kRowStep + kRowStep / 2);
	fRadius = floorf(std::min(
		(Room().Width() - 2 * edge) / (2 * grid + between),
		(Room().Height() - 2 * edge) / height));
	fRadius = std::max(1.0f, fRadius);
	fSecond = (grid + between) * fRadius;
	fOrigin.x = (Room().Width() - fSecond - grid * fRadius) / 2 + fRadius;
	fOrigin.y = (Room().Height() - height * fRadius) / 2
		+ kHalfHeight * fRadius;
}


BPoint
HexField::_Middle(int place) const
{
	const int side = fGame.Side();
	const int count = fGame.CountTiles();
	const int column = place % count % side;
	const int row = place % count / side;
	return BPoint(roundf(fOrigin.x + column * kColumnStep * fRadius
			+ (place >= count ? fSecond : 0)),
		roundf(fOrigin.y + (row + (column % 2 != 0 ? 0.5f : 0)) * kRowStep
			* 2 * kHalfHeight * fRadius));
}


BRect
HexField::_TilePicture(Atlas& atlas, int tile) const
{
	// All pictures together must fit in the atlas, beside the numbers: on a
	// very large field they are a little softer. The numbers stay sharp.
	const int32 most = (int32)sqrtf(0.7f * Atlas::kSize * Atlas::kSize
		/ (fGame.CountTiles() + 1)) - 4;
	const int32 size = std::min(most,
		(int32)ceilf(2 * fRadius * atlas.Scale()) + 2);
	BString key("tile ");
	key << size;
	for (int i = 0; tile >= 0 && i < HexGame::kSides; i++)
		key << " " << (int)fGame.TileOf(tile).numbers[i];
	const BRect found = atlas.Find(key);
	if (found.IsValid())
		return found;

	BBitmap picture(BRect(0, 0, size - 1, size - 1), B_BITMAP_ACCEPTS_VIEWS
		| B_BITMAP_CLEAR_TO_WHITE, B_RGBA32);
	if (picture.InitCheck() != B_OK)
		return BRect();
	memset(picture.Bits(), 0, picture.BitsLength());
	BView* view = new BView(picture.Bounds(), "tile", B_FOLLOW_NONE,
		B_SUBPIXEL_PRECISE);
	picture.AddChild(view);
	if (!picture.Lock())
		return BRect();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	const float radius = size / 2.0f - 1.5f;
	const BPoint middle((size - 1) / 2.0f, (size - 1) / 2.0f);
	BPoint corners[HexGame::kSides];
	for (int i = 0; i < HexGame::kSides; i++) {
		// Side i is between corner i and the next one.
		const float angle = i * M_PI / 3;
		corners[i] = middle + BPoint(cosf(angle) * radius,
			sinf(angle) * radius);
	}
	if (tile >= 0) {
		for (int i = 0; i < HexGame::kSides; i++) {
			view->SetHighColor(kNumberColors[
				fGame.TileOf(tile).numbers[i]]);
			view->FillTriangle(middle, corners[i], corners[(i + 1) % 6]);
		}
		view->SetPenSize(std::max(1.0f, radius * 0.03f));
		view->SetHighColor(255, 255, 255, 90);
		for (int i = 0; i < HexGame::kSides; i++)
			view->StrokeLine(middle, corners[i]);
		// The light of glass over the upper half
		BGradientLinear light(middle.x, middle.y - radius * kHalfHeight,
			middle.x, middle.y + radius * kHalfHeight);
		const rgb_color top = { 255, 255, 255, 88 };
		const rgb_color half = { 255, 255, 255, 12 };
		const rgb_color bottom = { 0, 0, 0, 34 };
		light.AddColor(top, 0);
		light.AddColor(half, 128);
		light.AddColor(bottom, 255);
		view->FillPolygon(corners, HexGame::kSides, light);
		view->SetHighColor(255, 255, 255, 140);
	} else {
		view->SetHighColor(255, 255, 255, 22);
		view->FillPolygon(corners, HexGame::kSides);
		view->SetHighColor(255, 255, 255, 70);
	}
	view->SetPenSize(std::max(1.0f, radius * 0.035f));
	view->StrokePolygon(corners, HexGame::kSides);
	view->Sync();
	picture.Unlock();
	return atlas.AddPicture(key, &picture);
}


bool
HexField::_AddTile(Atlas& atlas, std::vector<Quad>& quads, int tile,
	BPoint center, float scale, float alpha) const
{
	const BRect source = _TilePicture(atlas, tile);
	if (!source.IsValid())
		return false;
	const float side = 2 * fRadius + 2 / atlas.Scale();
	quads.push_back(image_quad(atlas, source, center.x, center.y,
		scale * side / atlas.SizeOf(source).width, alpha));
	if (tile < 0)
		return true;
	static const char kDigits[] = "0123456789ABCDEF";
	BFont font(be_bold_font);
	font.SetSize(std::max(6.0f, fRadius * 0.4f));
	for (int i = 0; i < HexGame::kSides; i++) {
		const char digit[2] = { kDigits[fGame.TileOf(tile).numbers[i]], '\0' };
		const float angle = (i + 0.5f) * M_PI / 3;
		const float out = fRadius * 0.57f * scale;
		if (!add_text(atlas, quads, digit, font, kWhite, center
				+ BPoint(cosf(angle) * out, sinf(angle) * out), alpha))
			return false;
	}
	return true;
}


void
HexField::_AddOutline(std::vector<Quad>& quads, int place, rgb_color color,
	float alpha) const
{
	const BPoint center = _Middle(place);
	const float width = std::max(2.0f, fRadius * 0.07f);
	for (int i = 0; i < HexGame::kSides; i++) {
		const float from = i * M_PI / 3;
		const float to = (i + 1) * M_PI / 3;
		const BPoint a = center + BPoint(cosf(from) * fRadius,
			sinf(from) * fRadius);
		const BPoint b = center + BPoint(cosf(to) * fRadius,
			sinf(to) * fRadius);
		add_line_glow(quads, a, b, width, 2.5f * width, color, 0.5f * alpha);
		add_line(quads, a, b, width, color, alpha);
	}
}


bool
HexField::DrawField(bigtime_t now, float alpha, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& state)
{
	add_field(quads, Board(), IsDark(), alpha, BoardCorner());
	const int places = 2 * fGame.CountTiles();
	const float glide = fGliding < 0 ? 1
		: ease_out(progress(now, fGlideStart, kGlideTime));
	if (glide < 1)
		state = kSceneMoving;
	else
		fGliding = -1;

	for (int i = 0; i < places; i++) {
		const int tile = i == fHeld || i == fGliding ? -1 : fGame.TileAt(i);
		if (!_AddTile(atlas, quads, tile, _Middle(i), 1, alpha))
			return false;
	}

	// Where the held tile would go: green when it fits there, red when not.
	const int target = fHeld < 0 ? -1
		: fDragging ? _PlaceAt(fPointer + fGrip) : fCursor;
	if (target >= 0 && target != fHeld) {
		_AddOutline(quads, target, fGame.CanMove(fHeld, target) ? kFits
			: kWrongRed, alpha);
	}
	if (fGliding >= 0) {
		const BPoint to = _Middle(fGliding);
		const BPoint at(fGlideFrom.x + (to.x - fGlideFrom.x) * glide,
			fGlideFrom.y + (to.y - fGlideFrom.y) * glide);
		if (!_AddTile(atlas, quads, fGame.TileAt(fGliding), at, 1, alpha))
			return false;
	}
	if (IsCursorShown() && fHeld < 0)
		_AddOutline(quads, fCursor, kWhite, alpha);
	if (fHeld >= 0) {
		const BPoint at = fDragging ? fPointer + fGrip
			: _Middle(fCursor) + BPoint(0, -0.25f * fRadius);
		quads.push_back(make_quad(kQuadShadow, centered(at.x,
			at.y + fRadius * 0.12f, 1.7f * fRadius, 1.6f * fRadius),
			kDarkSlate, 0.5f * alpha, 0.8f * fRadius, 0.18f * fRadius));
		if (!_AddTile(atlas, quads, fGame.TileAt(fHeld), at, 1.06f, alpha))
			return false;
	}
	return true;
}


// #pragma mark - input


int
HexField::_PlaceAt(BPoint where) const
{
	int nearest = -1;
	float distance = fRadius;
	for (int i = 0; i < 2 * fGame.CountTiles(); i++) {
		const BPoint way = where - _Middle(i);
		const float far = hypotf(way.x, way.y);
		if (far < distance) {
			nearest = i;
			distance = far;
		}
	}
	return nearest;
}


void
HexField::_Drop(int place, BPoint from)
{
	bool moved;
	{
		Change change(this);
		const int held = fHeld;
		moved = place >= 0 && fGame.Move(held, place);
		fHeld = -1;
		fDragging = false;
		fGliding = moved ? place : held;
		fGlideFrom = from;
		fGlideStart = system_time();
	}
	if (moved)
		Listener()->FieldChanged();
}


void
HexField::FieldMouseDown(BPoint where, uint32 buttons)
{
	const int place = _PlaceAt(where);
	if (place < 0 || fGame.TileAt(place) < 0)
		return;
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		// Back to the loose tiles
		if (place < fGame.CountTiles()) {
			LockScene();
			fHeld = place;
			UnlockScene();
			_Drop(fGame.FreeLoosePlace(), _Middle(place));
		}
		return;
	}
	Change change(this);
	fHeld = place;
	fCursor = place;
	fDragging = true;
	fGliding = -1;
	fGrip = _Middle(place) - where;
	fPointer = where;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
HexField::MouseMoved(BPoint where, uint32 /*transit*/,
	const BMessage* /*dragMessage*/)
{
	if (!fDragging)
		return;
	Change change(this);
	fPointer = where;
}


void
HexField::MouseUp(BPoint where)
{
	if (fDragging)
		_Drop(_PlaceAt(where + fGrip), where + fGrip);
}


void
HexField::MoveCursor(int32 dx, int32 dy)
{
	Change change(this);
	// The two grids are one of twice the width.
	const int side = fGame.Side();
	const int count = fGame.CountTiles();
	int x = fCursor % count % side + (fCursor >= count ? side : 0);
	int y = fCursor % count / side;
	x = (x + dx + 2 * side) % (2 * side);
	y = (y + dy + side) % side;
	fCursor = y * side + x % side + (x >= side ? count : 0);
}


void
HexField::PressCursor()
{
	if (fHeld >= 0) {
		_Drop(fCursor, _Middle(fCursor) + BPoint(0, -0.25f * fRadius));
		return;
	}
	if (fGame.TileAt(fCursor) < 0)
		return;
	Change change(this);
	fHeld = fCursor;
	fDragging = false;
	fGliding = -1;
}
