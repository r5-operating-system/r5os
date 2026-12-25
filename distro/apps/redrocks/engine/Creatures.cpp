/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Yorps, Gargs and Vorticons. The robots are in Robots.cpp.
 */


#include "Creatures.h"

#include <algorithm>

#include "Choices.h"
#include "Stage.h"


namespace {


const int kLookPictureTicks = 32;
const int kWalkPictureTicks = 16;

const int kDeadHop = 80;
const int kDeadTicks = 40;

const int kYorpSpeed = 60;
const int kYorpHop = 128;
const int kYorpLookTicks = 200;
const int kYorpStunTicks = 800;

const int kGargSpeed = 60;
const int kGargCharge = 220;
const int kGargJump = 200;
const int kGargLookTicks = 80;

const int kVorticonSpeed = 90;
const int kVorticonFast = 120;
const int kVorticonJump = 300;
const int kVorticonLookTicks = 80;
const int kDyingPictures = 6;


}	// namespace


// #pragma mark - Walker


Walker::Walker(Stage& stage, int column, int row, bool lower, int sprite)
	:
	fDirection(0)
{
	fBody.sprite = sprite;
	fBody.Place(stage.Data(), column * kTile,
		row * kTile + (lower ? kTile / 2 : 0));
}


int
Walker::_TowardKeen(Stage& stage) const
{
	return stage.Keen().Place().x < fBody.x ? -1 : 1;
}


bool
Walker::_TouchesKeen(Stage& stage) const
{
	return stage.Keen().IsInPlay()
		&& overlap(stage.Keen().Place().area, fBody.area);
}


uint32_t
Walker::_Go(Stage& stage, int speed, int ticks)
{
	TileWalls walls(stage.Data(), stage.World());
	const int32_t dx = steady_distance(speed, ticks);
	const uint32_t hit = fBody.Move(stage.Data(), walls, dx,
		falling_distance(fBody.vy, ticks));
	if ((hit & (kHitFloor | kHitCeiling)) != 0)
		fBody.vy = 0;
	return hit;
}


void
Walker::_LieDown(Stage& stage, int firstSprite, int ticks)
{
	fBody.sprite = firstSprite + (fTicks > kDeadTicks ? 1 : 0);
	_Go(stage, 0, ticks);
}


// #pragma mark - Yorp


Yorp::Yorp(Stage& stage, int column, int row)
	:
	Walker(stage, column, row, true, kSpriteYorpLook),
	fState(kWalking)
{
}


void
Yorp::_SetState(State state)
{
	fState = state;
	fTicks = 0;
}


void
Yorp::Sleep()
{
	Actor::Sleep();
	if (fState == kDead)
		Remove();
	else if (fState == kStunned)
		_SetState(kLooking);
}


void
Yorp::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	switch (fState) {
		case kWalking:
		{
			if (fDirection == 0)
				fDirection = _TowardKeen(stage);
			fBody.sprite = _Picture(fDirection > 0 ? kSpriteYorpRight
				: kSpriteYorpLeft, 2, kWalkPictureTicks);
			const uint32_t hit = _Go(stage, fDirection * kYorpSpeed, ticks);
			if ((hit & (kHitLeft | kHitRight)) != 0)
				fDirection = (hit & kHitLeft) != 0 ? 1 : -1;
			if ((hit & kHitFloor) != 0) {
				if (stage.Chance().Chance(ticks))
					fBody.vy = -stage.Chance().UpTo(kYorpHop);
				if (stage.Chance().Chance(ticks))
					_SetState(kLooking);
			}
			break;
		}
		case kLooking:
			fBody.sprite = _Picture(kSpriteYorpLook, 4, kLookPictureTicks);
			_Go(stage, 0, ticks);
			if (fTicks > kYorpLookTicks) {
				fDirection = _TowardKeen(stage);
				_SetState(kWalking);
			}
			break;
		case kStunned:
			fBody.sprite = _Picture(kSpriteYorpStunned, 2,
				kYorpStunnedPictureTicks);
			_Go(stage, 0, ticks);
			if (fTicks > kYorpStunTicks)
				_SetState(kLooking);
			break;
		case kDead:
			_LieDown(stage, kSpriteYorpDead, ticks);
			break;
	}
	_MeetKeen(stage);
}


void
Yorp::_MeetKeen(Stage& stage)
{
	if (fState == kStunned || fState == kDead || !_TouchesKeen(stage))
		return;
	Keen& keen = stage.Keen();
	if (keen.IsFalling() && keen.Place().y + kTile / 2 <= fBody.y) {
		keen.StopFall();
		stage.Play(kSoundStunned);
		_SetState(kStunned);
		return;
	}
	keen.Push(stage, fState == kWalking ? fDirection : -1);
}


bool
Yorp::Hit(Stage& stage, bool)
{
	if (fState == kDead)
		return false;
	stage.Play(kSoundYorpDies);
	fBody.vy = -kDeadHop;
	_SetState(kDead);
	return true;
}


// #pragma mark - Garg


Garg::Garg(Stage& stage, int column, int row)
	:
	Walker(stage, column, row, false, kSpriteGargLook),
	fState(kLooking),
	fJumped(false)
{
}


void
Garg::_SetState(State state)
{
	fState = state;
	fTicks = 0;
	fJumped = false;
}


void
Garg::Sleep()
{
	Actor::Sleep();
	if (fState == kDead)
		Remove();
}


void
Garg::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	switch (fState) {
		case kLooking:
			fBody.sprite = _Picture(kSpriteGargLook, 4, kLookPictureTicks);
			_Go(stage, 0, ticks);
			if (fTicks > kGargLookTicks) {
				fDirection = _TowardKeen(stage);
				const bool level = stage.Keen().Place().area.bottom
					== fBody.area.bottom;
				_SetState(level ? kCharging : kWalking);
			}
			break;
		case kWalking:
		case kCharging:
		{
			const bool charging = fState == kCharging;
			fBody.sprite = _Picture(fDirection > 0 ? kSpriteGargRight
				: kSpriteGargLeft, 2, kWalkPictureTicks);
			const uint32_t hit = _Go(stage,
				fDirection * (charging ? kGargCharge : kGargSpeed), ticks);
			if ((hit & kHitFloor) != 0)
				fJumped = false;
			else if (charging && !fJumped) {
				fBody.vy = -kGargJump;
				fJumped = true;
			}
			if ((hit & (kHitLeft | kHitRight)) != 0) {
				fDirection = (hit & kHitLeft) != 0 ? 1 : -1;
				_SetState(kWalking);
			} else if (!charging && (hit & kHitFloor) != 0
				&& stage.Chance().Chance(ticks))
				_SetState(kLooking);
			break;
		}
		case kDead:
			_LieDown(stage, kSpriteGargDead, ticks);
			return;
	}
	if (_TouchesKeen(stage))
		stage.Keen().Kill(stage);
}


bool
Garg::Hit(Stage& stage, bool)
{
	if (fState == kDead)
		return false;
	stage.Play(kSoundGargDies);
	fBody.vy = -kDeadHop;
	_SetState(kDead);
	return true;
}


// #pragma mark - Vorticon


Vorticon::Vorticon(Stage& stage, int column, int row)
	:
	Walker(stage, column, row, false, kSpriteVorticonLook),
	fState(kWalking),
	fSpeed(kVorticonSpeed),
	fStrength(stage.VorticonStrength())
{
}


void
Vorticon::_SetState(State state)
{
	fState = state;
	fTicks = 0;
}


void
Vorticon::Update(Stage& stage, int ticks)
{
	fTicks += ticks;
	if (fDirection == 0)
		fDirection = _TowardKeen(stage);
	switch (fState) {
		case kWalking:
		{
			fBody.sprite = _Picture(fDirection > 0 ? kSpriteVorticonRight
				: kSpriteVorticonLeft, 4, kWalkPictureTicks);
			const uint32_t hit = _Go(stage, fDirection * fSpeed, ticks);
			if ((hit & (kHitLeft | kHitRight)) != 0) {
				fDirection = (hit & kHitLeft) != 0 ? 1 : -1;
				fSpeed = kVorticonSpeed;
			}
			if ((hit & kHitFloor) == 0)
				break;
			if (stage.Chance().Chance(2 * ticks)) {
				fBody.vy = -stage.Chance().UpTo(kVorticonJump);
				_SetState(kJumping);
			} else if (stage.Chance().Chance(2 * ticks)) {
				fSpeed = fSpeed == kVorticonSpeed ? kVorticonFast
					: kVorticonSpeed;
			}
			break;
		}
		case kJumping:
		{
			fBody.sprite = fDirection > 0 ? kSpriteVorticonJumpRight
				: kSpriteVorticonJumpLeft;
			const uint32_t hit = _Go(stage, fDirection * fSpeed, ticks);
			if ((hit & (kHitLeft | kHitRight)) != 0)
				fDirection = (hit & kHitLeft) != 0 ? 1 : -1;
			if ((hit & kHitFloor) != 0)
				_SetState(kLooking);
			break;
		}
		case kLooking:
			fBody.sprite = _Picture(kSpriteVorticonLook, 4,
				kLookPictureTicks);
			_Go(stage, 0, ticks);
			if (fTicks > kVorticonLookTicks) {
				fDirection = _TowardKeen(stage);
				fSpeed = kVorticonSpeed;
				_SetState(kWalking);
			}
			break;
		case kDead:
			fBody.sprite = kSpriteVorticonDying
				+ std::min(kDyingPictures - 1, fTicks / kDeadTicks);
			_Go(stage, 0, ticks);
			return;
	}
	if (_TouchesKeen(stage))
		stage.Keen().Kill(stage);
}


bool
Vorticon::Hit(Stage& stage, bool)
{
	if (fState == kDead)
		return false;
	if (--fStrength <= 0)
		Crush(stage);
	return true;
}


void
Vorticon::Crush(Stage& stage)
{
	if (fState == kDead)
		return;
	stage.Play(kSoundVorticonDies);
	stage.FlashBorder();
	_SetState(kDead);
}
