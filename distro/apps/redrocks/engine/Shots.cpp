/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Shots and ice.
 */


#include "Shots.h"

#include "Choices.h"
#include "Stage.h"


namespace {


const int kShotSpeed = 400;
const int kTankShotSpeed = 350;
const int kBurstTicks = 20;
const int kPieceSpeed = 300;
const int kPieceTicks = 60;


}	// namespace


// #pragma mark - Shot


/*static*/ void
Shot::Fire(Stage& stage, const Body& from, int direction, int32_t down,
	bool ofTank)
{
	const int32_t x = from.x + (direction > 0 ? kShotStartRight
		: kShotStartLeft);
	Shot* shot = new Shot(stage, x, from.y + down, direction, ofTank);
	TileWalls walls(stage.Data(), stage.World());
	if (walls.IsClosed(square_of(x), square_of(from.y) + 1,
			direction > 0 ? kSideLeft : kSideRight))
		shot->_Burst(stage);
	stage.Add(shot);
}


Shot::Shot(Stage& stage, int32_t x, int32_t y, int direction, bool ofTank)
	:
	fOfTank(ofTank),
	fBurst(false)
{
	fBody.sprite = ofTank ? kSpriteTankShot : kSpriteShot;
	fBody.vx = direction * (ofTank ? kTankShotSpeed : kShotSpeed);
	fBody.Place(stage.Data(), x, y);
	Wake();
}


void
Shot::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	if (fBurst) {
		if (fTicks > kBurstTicks)
			Remove();
		return;
	}
	TileWalls walls(stage.Data(), stage.World());
	if (fBody.Move(stage.Data(), walls, steady_distance(fBody.vx, ticks), 0)
			!= 0) {
		_Burst(stage);
		return;
	}
	// The creatures may add others while they are hit; those come later.
	const size_t count = stage.Actors().size();
	for (size_t i = 0; i < count; i++) {
		Actor& actor = *stage.Actors()[i];
		if (&actor != this && !actor.IsRemoved()
			&& overlap(actor.Place().area, fBody.area)
			&& actor.Hit(stage, fOfTank)) {
			_Burst(stage);
			return;
		}
	}
	if (fOfTank && stage.Keen().IsInPlay()
		&& overlap(stage.Keen().Place().area, fBody.area)) {
		stage.Keen().Shoot(stage);
		_Burst(stage);
	}
}


void
Shot::_Burst(Stage& stage)
{
	fBurst = true;
	fTicks = 0;
	fBody.vx = 0;
	fBody.sprite = kSpriteHit + stage.Chance().UpTo(127) % 2;
	stage.Play(kSoundHit);
}


// #pragma mark - IceBlock


IceBlock::IceBlock(Stage& stage, int column, int row, int vx, int vy)
{
	fBody.sprite = kSpriteIce;
	fBody.vx = vx;
	fBody.vy = vy;
	fBody.Place(stage.Data(), column * kTile, row * kTile);
	Wake();
}


void
IceBlock::Update(Stage& stage, int ticks)
{
	TileWalls walls(stage.Data(), stage.World());
	if (fBody.Move(stage.Data(), walls, steady_distance(fBody.vx, ticks),
			steady_distance(fBody.vy, ticks)) != 0) {
		stage.Play(kSoundIceBreaks);
		for (int i = 0; i < 4; i++) {
			stage.Add(new IcePiece(stage, fBody,
				i % 2 == 0 ? -kPieceSpeed : kPieceSpeed,
				i < 2 ? -kPieceSpeed : kPieceSpeed));
		}
		Remove();
		return;
	}
	Keen& keen = stage.Keen();
	if (keen.IsInPlay() && overlap(keen.Place().area, fBody.area)) {
		keen.Freeze(stage, fBody.vx, fBody.vy);
		Remove();
	}
}


// #pragma mark - IcePiece


IcePiece::IcePiece(Stage& stage, const Body& block, int vx, int vy)
{
	fBody.sprite = kSpriteIcePiece;
	fBody.vx = vx;
	fBody.vy = vy;
	fBody.Place(stage.Data(), block.x, block.y);
	Wake();
}


void
IcePiece::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	if (fTicks > kPieceTicks) {
		Remove();
		return;
	}
	// Through the walls.
	const int32_t dx = steady_distance(fBody.vx, ticks);
	fBody.Place(stage.Data(), fBody.x + dx,
		fBody.y + falling_distance(fBody.vy, ticks));
}
