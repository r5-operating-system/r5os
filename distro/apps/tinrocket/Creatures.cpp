/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: what the creatures of a level do. Their speeds and times are
 * guesses from how the game looks when it is played.
 */


#include "LevelPlay.h"

#include <algorithm>


namespace TinRocket {


namespace {


// The sprites of a creature: `looks` pictures while it looks round, then
// `steps` to the right, `steps` to the left.
struct CreatureSprites {
	int32_t	look;
	int32_t	looks;
	int32_t	right;
	int32_t	left;
	int32_t	steps;
	int32_t	ticks;
		// per step
};

const CreatureSprites kYorpSprites = { 48, 4, 52, 54, 2, 16 };
const CreatureSprites kGargSprites = { 60, 4, 64, 66, 2, 10 };
const CreatureSprites kVorticonSprites = { 78, 2, 74, 70, 4, 10 };
const CreatureSprites kButlerSprites = { 96, 2, 92, 88, 4, 10 };
const CreatureSprites kTankSprites = { 106, 2, 102, 98, 4, 10 };

const int32_t kYorpStunnedSprite = 56;
const int32_t kYorpDeadSprite = 58;
const int32_t kGargDeadSprite = 68;
const int32_t kVorticonJumpRight = 80;
const int32_t kVorticonJumpLeft = 81;
const int32_t kVorticonDeadSprite = 82;
const int32_t kVorticonDeadSprites = 6;
const int32_t kTankShotSprite = 109;
const int32_t kIceSprite = 112;

const int32_t kLookTime = 200;
const int32_t kShortLookTime = 80;
const int32_t kStunTime = 200;
const int32_t kPushSpeed = 120;


void
show_look(Actor& actor, const CreatureSprites& sprites)
{
	actor.sprite = sprites.look + (actor.clock / 20) % sprites.looks;
}


void
show_step(Actor& actor, const CreatureSprites& sprites)
{
	actor.sprite = (actor.facing > 0 ? sprites.right : sprites.left)
		+ (actor.clock / sprites.ticks) % sprites.steps;
}


}	// namespace


void
LevelPlay::_FaceHero(Actor& actor) const
{
	actor.facing = fHero.x < actor.x ? -1 : 1;
}


bool
LevelPlay::_TouchesHero(const Actor& actor) const
{
	return _HeroIsAlive()
		&& fField.BoxOf(fHero).Touches(fField.BoxOf(actor));
}


void
LevelPlay::_Push(const Actor& actor)
{
	// The hero moves out of its way, unless a wall is behind him.
	if (fHero.state == kFrozen)
		return;
	Box hero = fField.BoxOf(fHero);
	Box other = fField.BoxOf(actor);
	bool toLeft = hero.left + hero.right < other.left + other.right;
	int32_t distance = toLeft ? other.left - hero.right - 1
		: other.right - hero.left + 1;
	fField.Move(fHero, distance * kPixel, 0);
	fHero.speedX = toLeft ? -kPushSpeed : kPushSpeed;
	if (fHero.clock % 30 < 8)
		fSounds.PlaySound(kSoundYorpBump);
}


void
LevelPlay::_StepCreature(Actor& actor, int32_t ticks)
{
	actor.clock += ticks;
	actor.timer -= ticks;
	if (actor.y > (fMap.Height() + 4) * kTileSide) {
		// It fell out of the level.
		actor.SetState(kDead);
		return;
	}
	if (_StepRemains(actor, ticks))
		return;
	switch (actor.kind) {
		case kYorp:
			_StepYorp(actor, ticks);
			break;
		case kGarg:
			_StepGarg(actor, ticks);
			break;
		case kVorticon:
			_StepVorticon(actor, ticks);
			break;
		case kButler:
			_StepButler(actor, ticks);
			break;
		case kTank:
			_StepTank(actor, ticks);
			break;
		case kCannon:
			_StepCannon(actor, ticks);
			break;
		default:
			break;
	}
}


bool
LevelPlay::_StepRemains(Actor& actor, int32_t ticks)
{
	if (actor.state != kDying && actor.state != kDead)
		return false;
	if (actor.kind == kChain)
		return true;
	int32_t frame = actor.clock / 20;
	if (actor.kind == kYorp)
		actor.sprite = kYorpDeadSprite + std::min(frame, (int32_t)1);
	else if (actor.kind == kGarg)
		actor.sprite = kGargDeadSprite + std::min(frame, (int32_t)1);
	else {
		actor.sprite = kVorticonDeadSprite
			+ std::min(frame / 2, kVorticonDeadSprites - 1);
	}
	actor.speedX = 0;
	fField.Fall(actor, ticks);
	return true;
}


void
LevelPlay::_StepYorp(Actor& actor, int32_t ticks)
{
	if (actor.state == kWalking) {
		if (fField.IsOnGround(actor) && fDice.Throw(256) < ticks)
			actor.speedY = -fDice.Throw(128);
		if ((fField.Walk(actor, 60, ticks) & kHitWall) != 0)
			actor.facing = -actor.facing;
		show_step(actor, kYorpSprites);
		if (actor.timer <= 0)
			actor.SetState(kLooking, kLookTime);
	} else {
		actor.speedX = 0;
		fField.Fall(actor, ticks);
		if (actor.state == kStunned)
			actor.sprite = kYorpStunnedSprite + (actor.clock / 12) % 2;
		else
			show_look(actor, kYorpSprites);
		if (actor.timer <= 0) {
			if (actor.state == kStunned)
				actor.SetState(kLooking, kLookTime);
			else {
				actor.SetState(kWalking, 100 + fDice.Throw(300));
				_FaceHero(actor);
			}
		}
	}

	if (actor.state == kStunned || !_TouchesHero(actor))
		return;
	// A jump on its head stuns it, else it pushes.
	bool onHead = fHero.speedY > 0 && fField.BoxOf(fHero).bottom
		<= fField.BoxOf(actor).top + 6;
	if (!onHead) {
		_Push(actor);
		return;
	}
	actor.SetState(kStunned, kStunTime);
	fHero.speedY = -120;
	fSounds.PlaySound(kSoundYorpHit);
}


void
LevelPlay::_StepGarg(Actor& actor, int32_t ticks)
{
	if (actor.state == kLooking) {
		actor.speedX = 0;
		fField.Fall(actor, ticks);
		show_look(actor, kGargSprites);
		if (actor.timer <= 0) {
			// It charges when the hero is at its own height.
			Box hero = fField.BoxOf(fHero);
			Box garg = fField.BoxOf(actor);
			bool sees = hero.top <= garg.bottom && garg.top <= hero.bottom;
			_FaceHero(actor);
			actor.SetState(sees ? kCharging : kWalking,
				100 + fDice.Throw(200));
			actor.acted = false;
		}
	} else {
		bool charges = actor.state == kCharging;
		if (charges && !actor.acted && fField.IsOnGround(actor)
			&& fField.EndsAhead(actor)) {
			// Over a gap, once.
			actor.speedY = -200;
			actor.acted = true;
		}
		bool blocked = (fField.Walk(actor, charges ? 220 : 60, ticks)
			& kHitWall) != 0;
		show_step(actor, kGargSprites);
		if (charges ? blocked : actor.timer <= 0)
			actor.SetState(kLooking, kShortLookTime);
		else if (blocked)
			actor.facing = -actor.facing;
	}
	if (_TouchesHero(actor))
		_LoseHero();
}


void
LevelPlay::_StepVorticon(Actor& actor, int32_t ticks)
{
	const int32_t speed = fNumber >= 13 ? 120 : 90;
	if (actor.state == kLooking) {
		actor.speedX = 0;
		fField.Fall(actor, ticks);
		show_look(actor, kVorticonSprites);
		if (actor.timer <= 0) {
			actor.SetState(kWalking);
			_FaceHero(actor);
		}
	} else {
		if (actor.state == kWalking && fField.IsOnGround(actor)
			&& fDice.Throw(256) < 2 * ticks) {
			actor.SetState(kInAir);
			actor.speedY = -100 - fDice.Throw(200);
		}
		uint32_t hits = fField.Walk(actor, speed, ticks);
		if ((hits & kHitWall) != 0)
			actor.facing = -actor.facing;
		if (actor.state == kWalking)
			show_step(actor, kVorticonSprites);
		else {
			actor.sprite = actor.facing > 0 ? kVorticonJumpRight
				: kVorticonJumpLeft;
			if ((hits & kHitFloor) != 0)
				actor.SetState(kLooking, kShortLookTime);
		}
	}
	if (_TouchesHero(actor))
		_LoseHero();
}


void
LevelPlay::_StepButler(Actor& actor, int32_t ticks)
{
	if (actor.state == kPausing) {
		actor.speedX = 0;
		fField.Fall(actor, ticks);
		show_look(actor, kButlerSprites);
		if (actor.timer <= 0) {
			actor.SetState(kWalking);
			actor.facing = -actor.facing;
		}
	} else {
		uint32_t hits = fField.Walk(actor, 90, ticks);
		show_step(actor, kButlerSprites);
		if ((hits & kHitWall) != 0
			|| (fField.IsOnGround(actor) && fField.EndsAhead(actor)))
			actor.SetState(kPausing, 50);
	}
	if (_TouchesHero(actor))
		_Push(actor);
}


void
LevelPlay::_StepTank(Actor& actor, int32_t ticks)
{
	if (actor.state == kPausing) {
		actor.speedX = 0;
		fField.Fall(actor, ticks);
		show_look(actor, kTankSprites);
		if (actor.timer <= 40 && !actor.acted) {
			actor.acted = true;
			Actor shot(kTankShot);
			shot.sprite = kTankShotSprite;
			shot.facing = actor.facing;
			shot.x = actor.x + actor.facing * kTileSide;
			shot.y = actor.y + 8 * kPixel;
			shot.speedX = 350 * actor.facing;
			fShots.push_back(shot);
			fSounds.PlaySound(kSoundTankFires);
		}
		if (actor.timer <= 0) {
			actor.SetState(kWalking);
			_FaceHero(actor);
		}
	} else {
		bool grounded = fField.IsOnGround(actor);
		uint32_t hits = fField.Walk(actor, grounded ? 90 : 0, ticks);
		show_step(actor, kTankSprites);
		if ((hits & kHitWall) != 0 || (grounded && fField.EndsAhead(actor)))
			actor.facing = -actor.facing;
		if (grounded && fDice.Throw(256) < ticks) {
			actor.SetState(kPausing, 120);
			actor.acted = false;
		}
	}
	if (_TouchesHero(actor))
		_Push(actor);
}


void
LevelPlay::_StepCannon(Actor& actor, int32_t)
{
	// Up to the right, up, down, up to the left.
	static const int32_t kDirections[4][2] = {
		{ 1, -1 }, { 0, -1 }, { 0, 1 }, { -1, -1 }
	};
	if (actor.timer > 0)
		return;
	actor.timer += 128;
	if (!_IsInView(actor))
		return;
	Actor ice(kIceShot);
	ice.sprite = kIceSprite;
	ice.x = actor.x;
	ice.y = actor.y;
	ice.speedX = 200 * kDirections[actor.variant & 3][0];
	ice.speedY = 200 * kDirections[actor.variant & 3][1];
	fShots.push_back(ice);
	fSounds.PlaySound(kSoundCannon);
}


void
LevelPlay::_Hit(Actor& creature, const Actor& shot)
{
	SoundNumber sound = kSoundShotHits;
	bool dies = true;
	switch (creature.kind) {
		case kYorp:
			sound = kSoundYorpDies;
			break;
		case kGarg:
			sound = kSoundGargDies;
			break;
		case kVorticon:
			dies = creature.strength-- <= 0;
			if (dies) {
				sound = kSoundVorticonDies;
				fFlash = 20;
			}
			break;
		case kChain:
			_StartStone(creature);
			break;
		default:
			// The robots do not mind.
			dies = false;
			_AddSpark(shot);
			break;
	}
	if (dies) {
		creature.SetState(kDying);
		creature.clock = 0;
		if (creature.kind == kChain)
			creature.state = kDead;
	}
	fSounds.PlaySound(sound);
}


}	// namespace TinRocket
