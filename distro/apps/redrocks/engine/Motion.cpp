/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Speed, distance and walls.
 */


#include "Motion.h"

#include <algorithm>

#include "Choices.h"


static const int32_t kFarthest = 15 * kPixel;
	// that anything moves in one update


int32_t
steady_distance(int speed, int ticks)
{
	return speed * ticks;
}


int32_t
changing_distance(int& speed, int change, int limit, int ticks)
{
	int32_t distance = 0;
	for (int i = 0; i < ticks; i++) {
		if (change > 0 && speed < limit)
			speed = std::min(speed + change, limit);
		else if (change < 0 && speed > limit)
			speed = std::max(speed + change, limit);
		distance += i < ticks - 1 ? speed : speed * ticks;
	}
	return distance;
}


int32_t
falling_distance(int& speed, int ticks, int gravity)
{
	speed = std::max(speed, -kFastestRise);
	return changing_distance(speed, gravity, kFastestFall, ticks);
}


// #pragma mark - walls


TileWalls::TileWalls(const GameData& data, const Level& level)
	:
	fData(data),
	fLevel(level)
{
}


const TileInfo&
TileWalls::_Info(int column, int row) const
{
	return fData.tileInfo[fLevel.Tile(column, row)];
}


bool
TileWalls::IsClosed(int column, int row, Side side)
{
	const TileInfo& info = _Info(column, row);
	if (kDoorsStopAll && info.IsDoor())
		return true;
	switch (side) {
		case kSideTop:
			return info.top != kTopOpen;
		case kSideRight:
			return info.right != 0;
		case kSideBottom:
			return info.bottom != 0;
		case kSideLeft:
			return info.left != 0;
	}
	return false;
}


// #pragma mark - bodies


static Box
area_at(const Box& box, int32_t x, int32_t y)
{
	Box area;
	area.left = x + box.left;
	area.top = y + box.top;
	area.right = x + box.right;
	area.bottom = y + box.bottom;
	return area;
}


// Whether one of the tiles from `first` to `last` of a row or a column is
// closed at that side. All of them are asked, because a door opens when it
// is asked.
static bool
any_closed(Walls& walls, int line, int first, int last, Side side)
{
	bool closed = false;
	for (int i = first; i <= last; i++) {
		if (side == kSideTop || side == kSideBottom)
			closed |= walls.IsClosed(i, line, side);
		else
			closed |= walls.IsClosed(line, i, side);
	}
	return closed;
}


void
Body::Place(const GameData& data, int32_t newX, int32_t newY)
{
	x = newX;
	y = newY;
	area = area_at(data.sprites[sprite].box, x, y);
}


uint32_t
Body::Move(const GameData& data, Walls& walls, int32_t dx, int32_t dy)
{
	const Box& box = data.sprites[sprite].box;
	const Box before = area;
	uint32_t hit = 0;

	// Up and down, over the width it had: a wider picture must not make it
	// stand on the wall beside it.
	y += std::max(-kFarthest, std::min(kFarthest, dy));
	const int firstColumn = square_of(before.left);
	const int lastColumn = square_of(before.right);
	for (int row = square_of(before.bottom) + 1;
			row <= square_of(y + box.bottom); row++) {
		if (any_closed(walls, row, firstColumn, lastColumn, kSideTop)) {
			y = row * kTile - 1 - box.bottom;
			hit |= kHitFloor;
			break;
		}
	}
	for (int row = square_of(before.top) - 1;
			(hit & kHitFloor) == 0 && row >= square_of(y + box.top); row--) {
		if (any_closed(walls, row, firstColumn, lastColumn, kSideBottom)) {
			y = (row + 1) * kTile - box.top;
			hit |= kHitCeiling;
			break;
		}
	}

	x += std::max(-kFarthest, std::min(kFarthest, dx));
	const int firstRow = square_of(y + box.top);
	const int lastRow = square_of(y + box.bottom);
	for (int column = square_of(before.right) + 1;
			column <= square_of(x + box.right); column++) {
		if (any_closed(walls, column, firstRow, lastRow, kSideLeft)) {
			x = column * kTile - 1 - box.right;
			hit |= kHitRight;
			break;
		}
	}
	for (int column = square_of(before.left) - 1;
			(hit & kHitRight) == 0 && column >= square_of(x + box.left);
			column--) {
		if (any_closed(walls, column, firstRow, lastRow, kSideRight)) {
			x = (column + 1) * kTile - box.left;
			hit |= kHitLeft;
			break;
		}
	}

	area = area_at(box, x, y);
	return hit;
}
