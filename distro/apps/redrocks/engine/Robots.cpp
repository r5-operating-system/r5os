/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The robots, which cannot be destroyed, and the chain of the stone.
 */


#include "Creatures.h"

#include "Choices.h"
#include "Shots.h"
#include "Stage.h"


namespace {


const int kRobotSpeed = 90;
const int kTurnTicks = 50;
const int kButlerPictureTicks = 32;
const int kTankPictureTicks = 8;

const int kAimTicks = 80;
const int kStandTicks = 120;
const int32_t kTankShotDown = 5 * kPixel;


}	// namespace


// #pragma mark - Robot


Robot::Robot(Stage& stage, int column, int row, bool lower, int sprite)
	:
	Walker(stage, column, row, lower, sprite),
	fTurning(false),
	fOnFloor(false)
{
}


bool
Robot::Hit(Stage&, bool)
{
	return true;
}


void
Robot::_Roll(Stage& stage, int ticks)
{
	if (!fOnFloor) {
		// First down to the floor.
		fOnFloor = (_Go(stage, 0, ticks) & kHitFloor) != 0;
		return;
	}
	const Body before = fBody;
	const uint32_t hit = _Go(stage, fDirection * kRobotSpeed, ticks);
	fOnFloor = (hit & kHitFloor) != 0;
	bool stop = (hit & (kHitLeft | kHitRight)) != 0;
	if (fOnFloor && !stop) {
		// Not over an edge: the floor must go on under its front.
		TileWalls walls(stage.Data(), stage.World());
		const int32_t front = fDirection > 0 ? fBody.area.right
			: fBody.area.left;
		if (!walls.IsClosed(square_of(front),
				square_of(fBody.area.bottom) + 1, kSideTop)) {
			fBody = before;
			stop = true;
		}
	}
	if (stop)
		_StartTurn();
}


void
Robot::_StartTurn()
{
	fTurning = true;
	fTicks = 0;
}


void
Robot::_Turn(Stage& stage, int ticks, int sprite)
{
	fBody.sprite = _Picture(sprite, 2, kRobotTurnPictureTicks);
	fOnFloor = (_Go(stage, 0, ticks) & kHitFloor) != 0;
	if (fTicks >= kTurnTicks) {
		fDirection = -fDirection;
		fTurning = false;
		fTicks = 0;
	}
}


void
Robot::_PushKeen(Stage& stage, int direction)
{
	if (_TouchesKeen(stage))
		stage.Keen().Push(stage, direction);
}


// #pragma mark - Butler


Butler::Butler(Stage& stage, int column, int row)
	:
	Robot(stage, column, row, false, kSpriteButlerRight)
{
}


void
Butler::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	if (fDirection == 0)
		fDirection = -_TowardKeen(stage);
	if (_IsTurning()) {
		_Turn(stage, ticks, kSpriteButlerTurn);
		_PushKeen(stage, -1);
		return;
	}
	fBody.sprite = _Picture(fDirection > 0 ? kSpriteButlerRight
		: kSpriteButlerLeft, 4, kButlerPictureTicks);
	_Roll(stage, ticks);
	_PushKeen(stage, fDirection);
}


// #pragma mark - Tank


Tank::Tank(Stage& stage, int column, int row)
	:
	Robot(stage, column, row, true, kSpriteTankRight),
	fAiming(false),
	fShot(false),
	fTurnsToKeen(false)
{
}


void
Tank::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	if (fDirection == 0)
		fDirection = -_TowardKeen(stage);
	if (_IsTurning()) {
		_Turn(stage, ticks, kSpriteTankTurn);
		if (fTurnsToKeen && !_IsTurning()) {
			fTurnsToKeen = false;
			fDirection = _TowardKeen(stage);
		}
		_PushKeen(stage, -1);
		return;
	}
	const int first = fDirection > 0 ? kSpriteTankRight : kSpriteTankLeft;
	if (fAiming) {
		fBody.sprite = first;
		_Go(stage, 0, ticks);
		if (!fShot && fTicks >= kAimTicks) {
			fShot = true;
			stage.Play(kSoundTankShot);
			Shot::Fire(stage, fBody, fDirection, kTankShotDown, true);
		}
		if (fTicks >= kStandTicks) {
			fAiming = false;
			fTurnsToKeen = true;
			_StartTurn();
		}
	} else {
		fBody.sprite = _Picture(first, 4, kTankPictureTicks);
		_Roll(stage, ticks);
		if (!_IsTurning() && stage.Chance().Chance(ticks)) {
			fAiming = true;
			fShot = false;
			fTicks = 0;
		}
	}
	_PushKeen(stage, fAiming ? -1 : fDirection);
}


bool
Tank::Hit(Stage& stage, bool ofTank)
{
	return !ofTank && Robot::Hit(stage, ofTank);
}


// #pragma mark - Chain


Chain::Chain(Stage& stage, int column, int row)
{
	fBody.sprite = kSpriteChain;
	fBody.Place(stage.Data(), column * kTile, row * kTile);
}


void
Chain::Update(Stage&, int)
{
}


bool
Chain::Hit(Stage& stage, bool)
{
	Remove();
	stage.DropStone(square_of(fBody.x), square_of(fBody.y));
	return true;
}
