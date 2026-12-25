/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: how the hero walks, jumps, bounces and shoots.
 */


#include "LevelPlay.h"

#include <stdlib.h>

#include <algorithm>


namespace TinRocket {


namespace {


// Speeds in 1/256 pixel per tick, times in ticks.
const int32_t kFastestWalk = 120;
const int32_t kSpeedUp = 2;
const int32_t kSlowDown = 3;
const int32_t kIceSpeed = 180;
const int32_t kAirSlowDown = 1;

const int32_t kCrouchTime = 36;
const int32_t kJumpSpeed = 144;
const int32_t kJumpSpeedPerTick = 6;
	// the longer the crouch, the higher the jump

const int32_t kPogoTime = 22;
const int32_t kPogoSpeed = 200;
const int32_t kPogoHighSpeed = 330;
	// with jump held
const int32_t kPogoSpeedUp = 1;
const int32_t kPogoLift = 1;
	// holding jump on the way up

const int32_t kShootTime = 18;
const int32_t kShotSpeed = 400;
const int32_t kShotHeight = 9 * kPixel;
const int32_t kExitSpeed = 128;

const int32_t kDeathTime = 320;
const int32_t kDeathRises = 60;

const int32_t kStepLength = 6 * kPixel;
	// one of the four walking pictures

// The first sprite of each row, facing right and left.
const int32_t kWalkSprites[2] = { 0, 4 };
const int32_t kJumpSprites[2] = { 8, 14 };
const int32_t kShootSprites[2] = { 20, 21 };
const int32_t kPogoSprites[2] = { 24, 26 };
const int32_t kDeadSprite = 22;
const int32_t kFrozenSprite = 28;
const int32_t kShotSprite = 108;


int32_t
sprite_for(const int32_t sprites[2], const Actor& actor)
{
	return sprites[actor.facing > 0 ? 0 : 1];
}


}	// namespace


bool
LevelPlay::_HeroIsAlive() const
{
	return fHero.state != kDead && fHero.state != kLeaving;
}


void
LevelPlay::_LoseHero()
{
	if (!_HeroIsAlive())
		return;
	fHero.SetState(kDead);
	fHero.speedX = 0;
	fHero.speedY = 0;
	fSounds.PlaySound(kSoundDie);
}


void
LevelPlay::_StepHero(int32_t ticks, const Input& input)
{
	fHero.clock += ticks;
	fHero.timer += ticks;
	if (!_HeroIsAlive() || fHero.state == kFrozen) {
		_StepAlone(ticks);
		return;
	}

	if (input.IsPressed(kInputPogo) && fProgress.pogo)
		_ChangePogo();
	if (input.IsPressed(kInputFire)) {
		if (fHero.state == kWalking) {
			fHero.SetState(kShooting);
			fHero.speedX = 0;
			_Fire();
		} else if (fHero.state == kInAir || fHero.state == kPogoUp)
			_Fire();
	}

	switch (fHero.state) {
		case kWalking:
			_Walk(ticks, input);
			break;
		case kCrouching:
			_Crouch(ticks, input);
			break;
		case kShooting:
			_Shoot(ticks, input);
			break;
		case kPogoDown:
			_LandOnPogo(ticks, input);
			break;
		default:
			_Fly(ticks, input);
			break;
	}
	_KeepInLevel();
	if (_HeroIsAlive())
		_TouchTiles();
}


void
LevelPlay::_StepAlone(int32_t ticks)
{
	if (fHero.state == kDead) {
		// He lies still for a moment and then drifts out of the picture.
		fHero.sprite = kDeadSprite + (fHero.timer / 20) % 2;
		if (fHero.timer > kDeathRises) {
			fHero.x += 60 * ticks;
			fHero.y -= 160 * ticks;
		}
		if (fHero.timer >= kDeathTime)
			fResult = kLevelLost;
		return;
	}
	if (fHero.state == kLeaving) {
		fHero.sprite = kWalkSprites[0] + (fHero.clock / 16) % 4;
		if (fField.Move(fHero, kExitSpeed * ticks, 0) != 0
			|| fHero.x > fExitX + kTileSide)
			fResult = kLevelDone;
		return;
	}
	// Frozen: `timer` counts up to 0.
	fHero.sprite = kFrozenSprite + (fHero.timer > -60 ? 1 : 0);
	fHero.speedX = move_toward(fHero.speedX, 0, kSlowDown * ticks);
	fField.Fall(fHero, ticks);
	if (fHero.timer >= 0)
		fHero.SetState(kInAir);
	_KeepInLevel();
}


void
LevelPlay::_ChangePogo()
{
	switch (fHero.state) {
		case kWalking:
		case kCrouching:
			fHero.SetState(kPogoDown);
			break;
		case kInAir:
			fHero.SetState(kPogoUp);
			break;
		case kPogoDown:
			fHero.SetState(kWalking);
			break;
		case kPogoUp:
			fHero.SetState(kInAir);
			break;
		default:
			break;
	}
}


void
LevelPlay::_Steer(int32_t amount, int32_t direction)
{
	if (direction == 0)
		return;
	fHero.facing = direction;
	fHero.speedX = std::max(-kFastestWalk,
		std::min(kFastestWalk, fHero.speedX + amount * direction));
}


void
LevelPlay::_Walk(int32_t ticks, const Input& input)
{
	int32_t direction = input.Across();
	int32_t ground = fField.GroundUnder(fHero);
	_Steer(kSpeedUp * ticks, direction);
	if (ground == kTopIce) {
		int32_t way = fHero.speedX == 0 ? fHero.facing
			: fHero.speedX > 0 ? 1 : -1;
		fHero.speedX = kIceSpeed * way;
	} else if (direction == 0 && ground != kTopSlide)
		fHero.speedX = move_toward(fHero.speedX, 0, kSlowDown * ticks);

	if (input.IsPressed(kInputJump)) {
		fHero.SetState(kCrouching);
		return;
	}

	int32_t before = fHero.x;
	uint32_t hits = fField.Fall(fHero, ticks);
	int32_t oldStep = fWalked / kStepLength;
	bool still = direction == 0 && fHero.speedX == 0;
	fWalked = still ? 0
		: (fWalked + abs(fHero.x - before)) % (4 * kStepLength);
	int32_t step = fWalked / kStepLength;
	if (step != oldStep && step % 2 == 0 && !still)
		fSounds.PlaySound(step == 0 ? kSoundStep : kSoundStepAgain);
	if ((hits & kHitWall) != 0 && direction != 0 && fHero.clock % 24 < ticks)
		fSounds.PlaySound(kSoundBlocked);
	fHero.sprite = sprite_for(kWalkSprites, fHero) + step;
	if ((hits & kHitFloor) == 0)
		fHero.SetState(kInAir);
}


void
LevelPlay::_Crouch(int32_t ticks, const Input& input)
{
	fHero.speedX = move_toward(fHero.speedX, 0, kAirSlowDown * ticks);
	fField.Move(fHero, fHero.speedX * ticks, 0);
	fHero.sprite = sprite_for(kJumpSprites, fHero)
		+ std::min((int32_t)3, fHero.timer / 9);
	if (input.IsHeld(kInputJump) && fHero.timer < kCrouchTime)
		return;
	fHero.speedY = -(kJumpSpeed
		+ kJumpSpeedPerTick * std::min(fHero.timer, kCrouchTime));
	fHero.SetState(kInAir);
	fSounds.PlaySound(kSoundJump);
}


void
LevelPlay::_Fly(int32_t ticks, const Input& input)
{
	bool pogo = fHero.state == kPogoUp;
	int32_t direction = input.Across();
	_Steer((pogo ? kPogoSpeedUp : kSpeedUp) * ticks, direction);
	if (direction == 0 && !pogo)
		fHero.speedX = move_toward(fHero.speedX, 0, kAirSlowDown * ticks);
	if (pogo && fHero.speedY < 0 && input.IsHeld(kInputJump))
		fHero.speedY -= kPogoLift * ticks;

	uint32_t hits = fField.Fall(fHero, ticks);
	if ((hits & kHitCeiling) != 0)
		fSounds.PlaySound(kSoundBumpHead);
	bool landed = (hits & kHitFloor) != 0;
	if (pogo) {
		fHero.sprite = sprite_for(kPogoSprites, fHero);
		if (landed)
			fHero.SetState(kPogoDown);
		return;
	}
	fHero.sprite = sprite_for(kJumpSprites, fHero)
		+ (fHero.speedY < 0 ? 4 : 5);
	if (landed) {
		fHero.SetState(kWalking);
		fSounds.PlaySound(kSoundLand);
	}
}


void
LevelPlay::_LandOnPogo(int32_t ticks, const Input& input)
{
	if (input.Across() != 0)
		fHero.facing = input.Across();
	fHero.speedX = move_toward(fHero.speedX, 0, kSlowDown * ticks);
	fHero.sprite = sprite_for(kPogoSprites, fHero) + 1;
	fField.Fall(fHero, ticks);
	if (fHero.timer < kPogoTime)
		return;
	fHero.speedY = input.IsHeld(kInputJump) ? -kPogoHighSpeed : -kPogoSpeed;
	fHero.SetState(kPogoUp);
	fSounds.PlaySound(kSoundPogo);
}


void
LevelPlay::_Shoot(int32_t ticks, const Input& input)
{
	fHero.sprite = sprite_for(kShootSprites, fHero);
	fHero.speedX = 0;
	fField.Fall(fHero, ticks);
	if (fHero.timer < kShootTime)
		return;
	if (input.IsPressed(kInputFire)) {
		fHero.timer = 0;
		_Fire();
	} else if (!input.IsHeld(kInputFire))
		fHero.SetState(kWalking);
}


void
LevelPlay::_Fire()
{
	if (fProgress.shots <= 0) {
		fSounds.PlaySound(kSoundGunEmpty);
		return;
	}
	fProgress.shots--;
	Box box = fField.BoxOf(fHero);
	Actor shot(kHeroShot);
	shot.sprite = kShotSprite;
	shot.facing = fHero.facing;
	shot.x = fHero.facing > 0 ? (box.right + 1) * kPixel
		: fHero.x - 8 * kPixel;
	shot.y = fHero.y + kShotHeight;
	shot.speedX = kShotSpeed * fHero.facing;
	fShots.push_back(shot);
	fSounds.PlaySound(kSoundFire);
}


void
LevelPlay::_KeepInLevel()
{
	Box box = fField.BoxOf(fHero);
	if (box.left < 0)
		fHero.x -= box.left * kPixel;
	int32_t over = box.right + 1 - fMap.Width() * 16;
	if (over > 0)
		fHero.x -= over * kPixel;
	if (box.top > fMap.Height() * 16 && _HeroIsAlive()) {
		_LoseHero();
		fSounds.PlaySound(kSoundFallOut);
	}
}


}	// namespace TinRocket
