/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the ground of a level: what stops something that moves.
 * Each tile is open or solid on each side by itself, so a platform can be
 * jumped through from below and stood on from above.
 */
#ifndef FIELD_H
#define FIELD_H


#include "Actor.h"
#include "LevelMap.h"
#include "PictureSet.h"
#include "ProgramFile.h"


namespace TinRocket {


// In pixels, right and bottom included.
struct Box {
			int32_t				left;
			int32_t				top;
			int32_t				right;
			int32_t				bottom;

			bool				Touches(const Box& other) const
									{ return left <= other.right
										&& other.left <= right
										&& top <= other.bottom
										&& other.top <= bottom; }
};

// What Move() ran into.
enum {
	kHitWall	= 1,
	kHitFloor	= 2,
	kHitCeiling	= 4
};


class Field {
public:
								Field(const LevelMap& map,
									const TileTable& tiles,
									const PictureSet& pictures);

			Box					BoxOf(const Actor& actor) const;

			// Moves by a distance in 1/256 pixel, at most up to what is in
			// the way, and stops the speed in that direction.
			uint32_t			Move(Actor& actor, int32_t dx, int32_t dy) const;
			// `ticks` of falling, with the actor's own speed.
			uint32_t			Fall(Actor& actor, int32_t ticks) const;
			uint32_t			Walk(Actor& actor, int32_t speed,
									int32_t ticks) const;
				// `speed` the way it faces, and falling

			bool				IsOnGround(const Actor& actor) const;
			int32_t				GroundUnder(const Actor& actor) const;
				// kTopOpen ... kTopIce, in the middle under it
			bool				EndsAhead(const Actor& actor) const;
				// no ground at the next step
			void				PutOnGround(Actor& actor) const;
				// up, out of a floor it was placed in

private:
			bool				_IsSolid(TileSide side, int32_t column,
									int32_t row) const;
			bool				_RowIsSolid(TileSide side, const Box& box,
									int32_t row) const;
			bool				_ColumnIsSolid(TileSide side, const Box& box,
									int32_t column) const;
			bool				_MoveDown(Actor& actor, int32_t distance) const;
			bool				_MoveUp(Actor& actor, int32_t distance) const;
			bool				_MoveSideways(Actor& actor,
									int32_t distance) const;

			const LevelMap&		fMap;
			const TileTable&	fTiles;
			const PictureSet&	fPictures;
};


}	// namespace TinRocket


#endif	// FIELD_H
