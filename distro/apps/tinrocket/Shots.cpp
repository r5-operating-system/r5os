/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: shots, ice, sparks and chips.
 */


#include "LevelPlay.h"


namespace TinRocket {


static const int32_t kFreezeTime = 280;
static const int32_t kSparkTime = 20;
static const int32_t kChipTime = 100;
static const int32_t kFarAwayTime = 400;
	// a shot out of sight is dropped after this long

static const int32_t kSparkRight = 110;
static const int32_t kSparkLeft = 111;
static const int32_t kChipSprite = 113;


void
LevelPlay::_StepShots(int32_t ticks)
{
	size_t kept = 0;
	for (size_t i = 0; i < fShots.size(); i++) {
		if (_StepShot(fShots[i], ticks))
			fShots[kept++] = fShots[i];
	}
	fShots.resize(kept);
}


bool
LevelPlay::_StepShot(Actor& shot, int32_t ticks)
{
	shot.clock += ticks;
	uint32_t hits = fField.Move(shot, shot.speedX * ticks,
		shot.speedY * ticks);
	bool ice = shot.kind == kIceShot;
	if (hits != 0) {
		if (ice)
			_BreakIce(shot);
		else
			_AddSpark(shot);
		return false;
	}

	if (shot.kind == kHeroShot) {
		Box box = fField.BoxOf(shot);
		for (size_t i = 0; i < fCreatures.size(); i++) {
			Actor& creature = fCreatures[i];
			if (creature.kind != kCannon && creature.state != kDying
				&& creature.state != kDead
				&& box.Touches(fField.BoxOf(creature))) {
				_Hit(creature, shot);
				return false;
			}
		}
	} else if (_TouchesHero(shot) && !(ice && fHero.state == kFrozen)) {
		if (ice) {
			fHero.SetState(kFrozen, -kFreezeTime);
			fHero.speedX = 0;
			fHero.speedY = 0;
			fSounds.PlaySound(kSoundFrozen);
			_BreakIce(shot);
		} else
			_LoseHero();
		return false;
	}
	return shot.clock <= kFarAwayTime || _IsInView(shot);
}


void
LevelPlay::_StepSparks(int32_t ticks)
{
	size_t kept = 0;
	for (size_t i = 0; i < fSparks.size(); i++) {
		Actor& spark = fSparks[i];
		spark.timer -= ticks;
		if (spark.timer <= 0)
			continue;
		if (spark.kind == kIceChip)
			fField.Fall(spark, ticks);
		fSparks[kept++] = spark;
	}
	fSparks.resize(kept);
}


void
LevelPlay::_AddSpark(const Actor& shot)
{
	Actor spark(kSpark);
	spark.x = shot.x;
	spark.y = shot.y;
	spark.sprite = shot.facing > 0 ? kSparkRight : kSparkLeft;
	spark.timer = kSparkTime;
	fSparks.push_back(spark);
}


void
LevelPlay::_BreakIce(const Actor& shot)
{
	// Four chips, away to both sides, two of them higher.
	for (int32_t i = 0; i < 4; i++) {
		int32_t side = i % 2 == 0 ? -1 : 1;
		Actor chip(kIceChip);
		chip.x = shot.x;
		chip.y = shot.y;
		chip.speedX = side * (i < 2 ? 300 : 150);
		chip.speedY = i < 2 ? -150 : -300;
		chip.sprite = kChipSprite;
		chip.timer = kChipTime;
		fSparks.push_back(chip);
	}
	fSounds.PlaySound(kSoundIceBreaks);
}


}	// namespace TinRocket
