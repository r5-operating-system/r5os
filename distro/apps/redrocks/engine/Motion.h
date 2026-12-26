/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * How things move, and what stops them.
 */
#ifndef REDROCKS_MOTION_H
#define REDROCKS_MOTION_H


#include "GameData.h"


static const int kGravity = 3;
static const int kFastestFall = 200;
static const int kFastestRise = 400;


// The distance of an update at a speed that does not change.
int32_t					steady_distance(int speed, int ticks);

// The distance of an update in which the speed changes by `change` a tick,
// but not past `limit`; `speed` becomes the new one. This is almost twice
// the steady distance, also at the limit: that is how the game feels.
int32_t					changing_distance(int& speed, int change, int limit,
							int ticks);

// Down by gravity; `gravity` is how much a tick adds.
int32_t					falling_distance(int& speed, int ticks,
							int gravity = kGravity);


enum Side {
	kSideTop = 0,
	kSideRight,
	kSideBottom,
	kSideLeft
};

// What stops something that moves.
class Walls {
public:
	virtual					~Walls() {}

	// Whether the tile stops what comes in at that side of it.
	virtual	bool			IsClosed(int column, int row, Side side) = 0;
};

// The sides of the tiles, as the program file has them.
class TileWalls : public Walls {
public:
							TileWalls(const GameData& data,
								const Level& level);

	virtual	bool			IsClosed(int column, int row, Side side);

protected:
			const TileInfo&	_Info(int column, int row) const;

			const GameData&	fData;
			const Level&	fLevel;
};


enum {
	kHitFloor = 0x1,
	kHitCeiling = 0x2,
	kHitRight = 0x4,
		// a wall at the right
	kHitLeft = 0x8
};

struct Body {
	int32_t		x = 0;
	int32_t		y = 0;
	int			vx = 0;
	int			vy = 0;
	int			sprite = 0;
	Box			area;
		// the collision box, in the world

	// Puts it down without looking at walls.
	void Place(const GameData& data, int32_t newX, int32_t newY);
	// First down or up, then sideways; stops at walls. The box is that of
	// the present sprite. Returns what was hit.
	uint32_t Move(const GameData& data, Walls& walls, int32_t dx,
		int32_t dy);
};

inline bool
overlap(const Box& a, const Box& b)
{
	return a.left <= b.right && b.left <= a.right && a.top <= b.bottom
		&& b.top <= a.bottom;
}

// The row or column of a place; also right for places before the first.
inline int
square_of(int32_t place)
{
	return place >= 0 ? place / kTile : -1 - (-1 - place) / kTile;
}


#endif	// REDROCKS_MOTION_H
