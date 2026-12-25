/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the ground of a level.
 */


#include "Field.h"

#include <algorithm>


namespace TinRocket {


Field::Field(const LevelMap& map, const TileTable& tiles,
	const PictureSet& pictures)
	:
	fMap(map),
	fTiles(tiles),
	fPictures(pictures)
{
}


Box
Field::BoxOf(const Actor& actor) const
{
	int32_t x = actor.x >> 8;
	int32_t y = actor.y >> 8;
	Box box = { x, y, x + 15, y + 15 };
	const Picture* picture = fPictures.Sprite(actor.sprite);
	if (picture != NULL) {
		box.left = x + picture->left;
		box.top = y + picture->top;
		box.right = x + picture->right;
		box.bottom = y + picture->bottom;
	}
	return box;
}


uint32_t
Field::Move(Actor& actor, int32_t dx, int32_t dy) const
{
	uint32_t hits = 0;
	if (dy > 0 && _MoveDown(actor, dy))
		hits |= kHitFloor;
	else if (dy < 0 && _MoveUp(actor, dy))
		hits |= kHitCeiling;
	if (hits != 0)
		actor.speedY = 0;
	if (dx != 0 && _MoveSideways(actor, dx)) {
		hits |= kHitWall;
		actor.speedX = 0;
	}
	return hits;
}


uint32_t
Field::Fall(Actor& actor, int32_t ticks) const
{
	int32_t distance = 0;
	for (int32_t i = 0; i < ticks; i++) {
		actor.speedY = std::max(kFastestRise,
			std::min(kFastestFall, actor.speedY + kGravity));
		distance += actor.speedY;
	}
	return Move(actor, actor.speedX * ticks, distance);
}


uint32_t
Field::Walk(Actor& actor, int32_t speed, int32_t ticks) const
{
	actor.speedX = speed * actor.facing;
	return Fall(actor, ticks);
}


bool
Field::IsOnGround(const Actor& actor) const
{
	Box box = BoxOf(actor);
	return ((box.bottom + 1) & 15) == 0
		&& _RowIsSolid(kSideTop, box, (box.bottom + 1) >> 4);
}


int32_t
Field::GroundUnder(const Actor& actor) const
{
	Box box = BoxOf(actor);
	return fTiles.Side(kSideTop, fMap.Tile(((box.left + box.right) / 2) >> 4,
		(box.bottom + 1) >> 4));
}


bool
Field::EndsAhead(const Actor& actor) const
{
	Box box = BoxOf(actor);
	int32_t x = actor.facing > 0 ? box.right + 1 : box.left - 1;
	return !_IsSolid(kSideTop, x >> 4, (box.bottom + 1) >> 4);
}


void
Field::PutOnGround(Actor& actor) const
{
	Box box = BoxOf(actor);
	for (int32_t row = (box.top >> 4) + 1; row <= box.bottom >> 4; row++) {
		if (_RowIsSolid(kSideTop, box, row)) {
			actor.y -= (box.bottom + 1 - row * 16) * kPixel;
			return;
		}
	}
}


bool
Field::_IsSolid(TileSide side, int32_t column, int32_t row) const
{
	// The sides of a level are walls; above and below it there is nothing.
	if (row < 0 || row >= fMap.Height())
		return false;
	if (column < 0 || column >= fMap.Width())
		return true;
	return fTiles.Side(side, fMap.Tile(column, row)) != kTopOpen;
}


bool
Field::_RowIsSolid(TileSide side, const Box& box, int32_t row) const
{
	for (int32_t column = box.left >> 4; column <= box.right >> 4; column++) {
		if (_IsSolid(side, column, row))
			return true;
	}
	return false;
}


bool
Field::_ColumnIsSolid(TileSide side, const Box& box, int32_t column) const
{
	for (int32_t row = box.top >> 4; row <= box.bottom >> 4; row++) {
		if (_IsSolid(side, column, row))
			return true;
	}
	return false;
}


bool
Field::_MoveDown(Actor& actor, int32_t distance) const
{
	Box box = BoxOf(actor);
	int32_t below = box.bottom - (actor.y >> 8);
	int32_t last = (((actor.y + distance) >> 8) + below) >> 4;
	for (int32_t row = (box.bottom >> 4) + 1; row <= last; row++) {
		if (_RowIsSolid(kSideTop, box, row)) {
			// The last 1/256 pixel above that tile, so that the next tick of
			// falling meets it again.
			actor.y = (row * 16 - below) * kPixel - 1;
			return true;
		}
	}
	actor.y += distance;
	return false;
}


bool
Field::_MoveUp(Actor& actor, int32_t distance) const
{
	Box box = BoxOf(actor);
	int32_t above = box.top - (actor.y >> 8);
	int32_t last = (((actor.y + distance) >> 8) + above) >> 4;
	for (int32_t row = (box.top >> 4) - 1; row >= last; row--) {
		if (_RowIsSolid(kSideBottom, box, row)) {
			actor.y = ((row + 1) * 16 - above) * kPixel;
			return true;
		}
	}
	actor.y += distance;
	return false;
}


bool
Field::_MoveSideways(Actor& actor, int32_t distance) const
{
	Box box = BoxOf(actor);
	int32_t x = actor.x >> 8;
	int32_t moved = (actor.x + distance) >> 8;
	if (distance > 0) {
		int32_t last = (moved + box.right - x) >> 4;
		for (int32_t column = (box.right >> 4) + 1; column <= last; column++) {
			if (_ColumnIsSolid(kSideLeft, box, column)) {
				actor.x = (column * 16 - (box.right - x)) * kPixel - 1;
				return true;
			}
		}
	} else {
		int32_t last = (moved + box.left - x) >> 4;
		for (int32_t column = (box.left >> 4) - 1; column >= last; column--) {
			if (_ColumnIsSolid(kSideRight, box, column)) {
				actor.x = ((column + 1) * 16 - (box.left - x)) * kPixel;
				return true;
			}
		}
	}
	actor.x += distance;
	return false;
}


}	// namespace TinRocket
