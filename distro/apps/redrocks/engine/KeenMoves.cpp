/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Keen in a level: walking, jumping, the pogo stick, shooting, and the ways
 * in which he leaves it.
 */


#include "Keen.h"

#include <algorithm>

#include "Choices.h"
#include "Shots.h"
#include "Stage.h"


namespace {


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

const int kFrozenTicks = 800;
const int kMeltingTicks = 50;
const int kFrozenPictureTicks = 32;

const int kLieTicks = 200;
const int kFlyAwaySpeed = 400;
const int kLeaveSpeed = 60;
const int kLeaveColumns = 2;


}	// namespace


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

	if (_WantsToShoot(held, true))
		_StartShot();
	else if (held.jump) {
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

	if (_WantsToShoot(held, false))
		_StartShot();
	else if (fTicks >= fCrouchTicks) {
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
	if (_WantsToShoot(held, true))
		_StartShot();
	else if ((hit & kHitFloor) != 0) {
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
	if (_WantsToShoot(held, false))
		_StartShot();
	else if (held.pogo && !fBefore.pogo)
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
	if (_WantsToShoot(held, false))
		_StartShot();
	else if (held.pogo && !fBefore.pogo)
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
	if (fTicks <= kShootTicks || held.jump || held.pogo || held.shoot)
		return;
	const bool landed = (hit & kHitFloor) != 0;
	if (fFromPogo && kPogoAfterShot)
		_SetState(landed ? kPogoStanding : kPogoInAir);
	else
		_SetState(landed ? kWalking : kInAir);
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
