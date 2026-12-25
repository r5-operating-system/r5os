/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Keen in a level: walking, jumping, the pogo stick, shooting, and the ways
 * in which he leaves it.
 */


#include "Keen.h"

#include <algorithm>
#include <stdlib.h>

#include "Shots.h"
#include "Stage.h"


namespace {


const int kFastest = 120;
const int kWalkFaster = 2;
const int kWalkSlower = 3;
const int kSlidingSpeed = 180;
const int kStepTicks = 32;
const int kPictureTicks = 16;

const int kCrouchTicks = 36;
const int kCrouchPictureTicks = 6;
const int kCrouchPictures = 5;
const int kStrengthPerTick = 6;
const int kShortPress = 12;
const int kAfterShortPress = 12;

const int kPogoStandTicks = 22;
const int kPogoJump = 200;
const int kPogoRiseGravity = 2;

const int kShootTicks = 30;
const int32_t kShotDown = 9 * kPixel;

const int kPushSpeed = 240;
const int kFrozenTicks = 800;
const int kMeltingTicks = 50;
const int kFrozenPictureTicks = 32;

const int kLieTicks = 200;
const int kFlyAwaySpeed = 400;
const int kLeaveSpeed = 60;
const int kLeaveColumns = 2;

// How far he may go in a level, in tiles from its edges.
const int kLeastColumn = 2;
const int kColumnsRight = 3;
const int kLeastRow = 2;


// The walls as they are for Keen: a door is one, unless he has its key.
class KeenWalls : public TileWalls {
public:
	KeenWalls(Stage& stage)
		:
		TileWalls(stage.Data(), stage.World()),
		fStage(stage),
		fFloor(kTopOpen)
	{
	}

	virtual bool IsClosed(int column, int row, Side side)
	{
		if (_Info(column, row).IsDoor()) {
			if (!fStage.HasKeyFor(column, row))
				return true;
			fStage.OpenDoor(column, row);
			return false;
		}
		if (side == kSideTop)
			fFloor = std::max(fFloor, _Info(column, row).top);
		return TileWalls::IsClosed(column, row, side);
	}

	int Floor() const { return fFloor; }

private:
	Stage&	fStage;
	int		fFloor;
};


}	// namespace


Keen::Keen()
	:
	fState(kGone),
	fTicks(0),
	fDirection(1),
	fFloor(kTopClosed),
	fBefore(),
	fWaiting(false),
	fStepTicks(0),
	fOtherStep(false),
	fBlocked(false),
	fPushed(false),
	fStrength(0),
	fHeldTicks(0),
	fCrouchTicks(0),
	fLetGo(false),
	fFired(false),
	fExitColumn(0),
	fExitRow(0)
{
}


void
Keen::Start(const GameData& data, int column, int row)
{
	fBody.sprite = kSpriteWalkRight;
	fBody.Place(data, column * kTile, row * kTile + kTile / 2);
	_SetState(kWalking);
	// The key that brought him in does nothing until it is up.
	fWaiting = true;
}


void
Keen::Update(Stage& stage, const Input& input, int ticks)
{
	Held held = { input.jump, input.pogo, input.shoot };
	if (fWaiting) {
		fWaiting = held.jump || held.pogo || held.shoot;
		held = Held();
	}
	const int direction = (input.right ? 1 : 0) - (input.left ? 1 : 0);
	fTicks += ticks;
	switch (fState) {
		case kWalking:
			_Walk(stage, held, direction, ticks);
			break;
		case kCrouching:
			_Crouch(stage, held, direction, ticks);
			break;
		case kInAir:
			_Fly(stage, held, direction, ticks);
			break;
		case kPogoStanding:
			_StandOnPogo(stage, held, ticks);
			break;
		case kPogoInAir:
			_FlyOnPogo(stage, held, direction, ticks);
			break;
		case kShooting:
			_Fire(stage, held, ticks);
			break;
		case kFrozen:
			_Slide(stage, ticks);
			break;
		case kDying:
			_Die(stage, ticks);
			break;
		case kLeaving:
			_Leave(stage, ticks);
			break;
		case kGone:
			// He fell out of the level; the sound plays to its end.
			if (fTicks >= (int)stage.Data().sounds[kSoundFall - 1]
					.values.size())
				stage.Finish(kStageLost);
			break;
	}
	fBefore = held;
	fPushed = false;

	if (!IsInPlay())
		return;
	if (fBody.y > stage.World().height * kTile) {
		stage.Play(kSoundFall);
		_SetState(kGone);
		return;
	}
	_TouchTiles(stage);
}


bool
Keen::IsInPlay() const
{
	return fState != kDying && fState != kLeaving && fState != kGone;
}


bool
Keen::GetExit(int& column, int& row) const
{
	if (fState != kLeaving)
		return false;
	column = fExitColumn;
	row = fExitRow;
	return true;
}


// #pragma mark - what others do to him


void
Keen::Kill(Stage& stage)
{
	if (!IsInPlay())
		return;
	_SetState(kDying);
	fBody.sprite = kSpriteDead;
	fBody.vx = fBody.vy = 0;
	fBody.Place(stage.Data(), fBody.x, fBody.y + kTile / 2);
	stage.Play(kSoundDie);
}


void
Keen::Shoot(Stage& stage)
{
	if (fState == kFrozen)
		_SetState(kInAir);
	else
		Kill(stage);
}


void
Keen::Freeze(Stage& stage, int vx, int vy)
{
	if (!IsInPlay())
		return;
	_SetState(kFrozen);
	fBody.vx = vx;
	fBody.vy = vy;
	stage.Play(kSoundFrozen);
}


void
Keen::Push(Stage& stage, int direction)
{
	if (!IsInPlay())
		return;
	fBody.vx = direction * kPushSpeed;
	fBody.vy = 0;
	if (!fPushed)
		stage.Play(kSoundPushed);
	fPushed = true;
}


// #pragma mark - helpers


void
Keen::_SetState(State state)
{
	fState = state;
	fTicks = 0;
}


bool
Keen::_WantsToShoot(const Held& held, bool fresh) const
{
	// The two keys of the game together, or the key of its own that this
	// program adds.
	if (held.shoot && !fBefore.shoot)
		return true;
	return held.jump && held.pogo
		&& (!fresh || (!fBefore.jump && !fBefore.pogo));
}


void
Keen::_Face(int direction)
{
	if (direction != 0)
		fDirection = direction;
}


int32_t
Keen::_Glide(int direction, int faster, int slower, int ticks)
{
	// Sideways, with a direction held or without one.
	int& speed = fBody.vx;
	if (direction != 0)
		return changing_distance(speed, direction * faster,
			direction * kFastest, ticks);
	if (speed == 0 || slower == 0)
		return steady_distance(speed, ticks);
	return changing_distance(speed, speed > 0 ? -slower : slower, 0, ticks);
}


uint32_t
Keen::_Move(Stage& stage, int32_t dx, int32_t dy)
{
	KeenWalls walls(stage);
	const Level& level = stage.World();
	uint32_t hit = fBody.Move(stage.Data(), walls, dx, dy);
	const int32_t x = std::max(kLeastColumn * kTile,
		std::min((level.width - kColumnsRight) * kTile, fBody.x));
	const int32_t y = std::max(kLeastRow * kTile, fBody.y);
	// The ends of the level are walls for him.
	if (x != fBody.x)
		hit |= x > fBody.x ? kHitLeft : kHitRight;
	if (x != fBody.x || y != fBody.y)
		fBody.Place(stage.Data(), x, y);

	if ((hit & (kHitLeft | kHitRight)) != 0)
		fBody.vx = 0;
	if ((hit & kHitFloor) != 0) {
		fFloor = walls.Floor();
		fBody.vy = 0;
	}
	if ((hit & kHitCeiling) != 0) {
		fBody.vy = 0;
		if (fState != kFrozen)
			stage.Play(kSoundCeiling);
	}
	return hit;
}


void
Keen::_TouchTiles(Stage& stage)
{
	// What he is in, and the closed sides he is against: he cannot come
	// into a tile with those, such as a floor of spikes.
	TileWalls walls(stage.Data(), stage.World());
	const Box area = fBody.area;
	const int left = square_of(area.left);
	const int top = square_of(area.top);
	const int right = square_of(area.right);
	const int bottom = square_of(area.bottom);
	for (int row = square_of(area.top - 1);
			row <= square_of(area.bottom + 1); row++) {
		for (int column = square_of(area.left - 1);
				column <= square_of(area.right + 1); column++) {
			const bool besides = column < left || column > right;
			const bool above = row < top || row > bottom;
			if (besides && above)
				continue;
			if ((row > bottom && !walls.IsClosed(column, row, kSideTop))
				|| (row < top && !walls.IsClosed(column, row, kSideBottom))
				|| (column > right && !walls.IsClosed(column, row, kSideLeft))
				|| (column < left
					&& !walls.IsClosed(column, row, kSideRight)))
				continue;

			const int action = stage.Data().tileInfo[
				stage.World().Tile(column, row)].action;
			if (action == kActionExit) {
				// Only from the ground.
				if (fState != kWalking)
					continue;
				_SetState(kLeaving);
				fExitColumn = column;
				fExitRow = square_of(fBody.y);
				fDirection = 1;
				stage.Play(kSoundLevelDone);
				return;
			}
			stage.Touch(column, row);
			if (!IsInPlay())
				return;
		}
	}
}


// #pragma mark - the states


void
Keen::_Walk(Stage& stage, const Held& held, int direction, int ticks)
{
	const bool sliding = fFloor == kTopSliding;
	int32_t dx;
	if (sliding) {
		fBody.vx = fDirection * kSlidingSpeed;
		dx = steady_distance(fBody.vx, ticks);
	} else {
		_Face(direction);
		const bool slippery = fFloor == kTopSlippery;
		if (!slippery && direction * fBody.vx < 0) {
			// He turns round: first to a stop.
			dx = _Glide(0, 0, kWalkSlower, ticks);
		} else {
			dx = _Glide(direction, kWalkFaster, slippery ? 0 : kWalkSlower,
				ticks);
		}
	}
	const int first = fDirection > 0 ? kSpriteWalkRight : kSpriteWalkLeft;
	const bool walking = !sliding && (direction != 0 || fBody.vx != 0);
	fBody.sprite = first + (walking ? fTicks / kPictureTicks % 4 : 0);
	if (!walking)
		fTicks = 0;

	const uint32_t hit = _Move(stage, dx, falling_distance(fBody.vy, ticks));
	if ((hit & kHitFloor) == 0) {
		stage.Play(kSoundFall);
		_SetState(kInAir);
		return;
	}
	_StepSounds(stage, (hit & (kHitLeft | kHitRight)) != 0,
		direction != 0 && !sliding ? ticks : 0);

	if (_WantsToShoot(held, true)) {
		_SetState(kShooting);
		fFired = false;
	} else if (held.jump) {
		_SetState(kCrouching);
		fTicks = ticks;
		fHeldTicks = ticks;
		fStrength = kStrengthPerTick * ticks;
		fCrouchTicks = kCrouchTicks;
		fLetGo = false;
	} else if (held.pogo && !fBefore.pogo) {
		if (stage.Game().pogo)
			_SetState(kPogoStanding);
		else
			fBody.vx = 0;
	}
}


void
Keen::_StepSounds(Stage& stage, bool blocked, int ticks)
{
	if (ticks == 0) {
		fStepTicks = 0;
		fBlocked = false;
		return;
	}
	fStepTicks += ticks;
	if (blocked && !fBlocked) {
		stage.Play(kSoundWall);
		fStepTicks = 0;
	} else if (fStepTicks >= kStepTicks) {
		fStepTicks -= kStepTicks;
		if (blocked)
			stage.Play(kSoundWall);
		else {
			stage.Play(fOtherStep ? kSoundOtherStep : kSoundStep);
			fOtherStep = !fOtherStep;
		}
	}
	fBlocked = blocked;
}


void
Keen::_Crouch(Stage& stage, const Held& held, int direction, int ticks)
{
	// The update in which he lets go still counts: he held the key for a
	// part of it.
	if (!fLetGo) {
		fHeldTicks += ticks;
		if (fTicks <= kCrouchTicks)
			fStrength += kStrengthPerTick * ticks;
		if (!held.jump) {
			fLetGo = true;
			if (fHeldTicks <= kShortPress)
				fCrouchTicks = fHeldTicks + kAfterShortPress;
		}
	}
	_Face(direction);
	_Glide(direction, kWalkFaster, 0, ticks);
	const int first = fDirection > 0 ? kSpriteJumpRight : kSpriteJumpLeft;
	fBody.sprite = first + std::min(kCrouchPictures - 1,
		fTicks / kCrouchPictureTicks);
	_Move(stage, 0, falling_distance(fBody.vy, ticks));

	if (_WantsToShoot(held, false)) {
		_SetState(kShooting);
		fFired = false;
	} else if (fTicks >= fCrouchTicks) {
		fBody.vy = -fStrength;
		stage.Play(kSoundJump);
		_SetState(kInAir);
	}
}


void
Keen::_Fly(Stage& stage, const Held& held, int direction, int ticks)
{
	_Face(direction);
	fBody.sprite = (fDirection > 0 ? kSpriteJumpRight : kSpriteJumpLeft)
		+ kCrouchPictures;
	const int32_t dx = _Glide(direction, 2, 1, ticks);
	const uint32_t hit = _Move(stage, dx, falling_distance(fBody.vy, ticks));
	if (_WantsToShoot(held, true)) {
		_SetState(kShooting);
		fFired = false;
	} else if ((hit & kHitFloor) != 0) {
		stage.Play(kSoundLand);
		_SetState(kWalking);
	} else if (held.pogo && !fBefore.pogo && stage.Game().pogo)
		_SetState(kPogoInAir);
}


void
Keen::_StandOnPogo(Stage& stage, const Held& held, int ticks)
{
	fBody.sprite = (fDirection > 0 ? kSpritePogoRight : kSpritePogoLeft) + 1;
	_Move(stage, 0, falling_distance(fBody.vy, ticks));
	if (_WantsToShoot(held, false)) {
		_SetState(kShooting);
		fFired = false;
	} else if (held.pogo && !fBefore.pogo)
		_SetState(kWalking);
	else if (fTicks > kPogoStandTicks) {
		fBody.vy = -kPogoJump;
		stage.Play(kSoundJump);
		_SetState(kPogoInAir);
	}
}


void
Keen::_FlyOnPogo(Stage& stage, const Held& held, int direction, int ticks)
{
	_Face(direction);
	fBody.sprite = fDirection > 0 ? kSpritePogoRight : kSpritePogoLeft;
	const int32_t dx = _Glide(direction, 1, 0, ticks);
	const int gravity = held.jump && fBody.vy < 0
		? kPogoRiseGravity : kGravity;
	const uint32_t hit = _Move(stage, dx,
		falling_distance(fBody.vy, ticks, gravity));
	if (_WantsToShoot(held, false)) {
		_SetState(kShooting);
		fFired = false;
	} else if (held.pogo && !fBefore.pogo)
		_SetState(kInAir);
	else if ((hit & kHitFloor) != 0)
		_SetState(kPogoStanding);
}


void
Keen::_Fire(Stage& stage, const Held& held, int ticks)
{
	fBody.sprite = fDirection > 0 ? kSpriteShootRight : kSpriteShootLeft;
	const int32_t dx = _Glide(0, 0, 1, ticks);
	const uint32_t hit = _Move(stage, dx, falling_distance(fBody.vy, ticks));
	if (!fFired) {
		fFired = true;
		Progress& game = stage.Game();
		if (game.shots > 0) {
			game.shots--;
			stage.Play(kSoundShot);
			Shot::Fire(stage, fBody, fDirection, kShotDown, false);
		} else
			stage.Play(kSoundNoShots);
	}
	if (fTicks > kShootTicks && !held.jump && !held.pogo && !held.shoot)
		_SetState((hit & kHitFloor) != 0 ? kWalking : kInAir);
}


void
Keen::_Slide(Stage& stage, int ticks)
{
	const bool melting = fTicks > kFrozenTicks;
	fBody.sprite = melting ? kSpriteMelting
		: kSpriteFrozen + fTicks / kFrozenPictureTicks % 2;
	_Move(stage, steady_distance(fBody.vx, ticks),
		falling_distance(fBody.vy, ticks));
	if (fTicks > kFrozenTicks + kMeltingTicks)
		_SetState(kInAir);
}


void
Keen::_Die(Stage& stage, int ticks)
{
	fBody.sprite = kSpriteDead + fTicks / kPictureTicks % 2;
	if (fTicks <= kLieTicks)
		return;
	if (fBody.vy == 0) {
		fBody.vy = -kFlyAwaySpeed;
		fBody.vx = stage.Chance().UpTo(255) - 128;
	}
	// Through everything, until he is out of the view.
	fBody.Place(stage.Data(), fBody.x + steady_distance(fBody.vx, ticks),
		fBody.y + steady_distance(fBody.vy, ticks));
	if (fBody.y + 2 * kTile < stage.Seen().y)
		stage.Finish(kStageLost);
}


void
Keen::_Leave(Stage& stage, int ticks)
{
	fBody.sprite = kSpriteWalkRight + fTicks / kPictureTicks % 4;
	fBody.Place(stage.Data(), fBody.x + steady_distance(kLeaveSpeed, ticks),
		fBody.y);
	if (fBody.x >= (fExitColumn + kLeaveColumns) * kTile)
		stage.Finish(kStageDone);
}
