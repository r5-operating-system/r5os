/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: what the parts of the game tell each other.
 */


#include "GameTypes.h"


namespace TinRocket {


static const int32_t kPointsPerLife = 20000;
static const int32_t kFirstLives = 4;
static const int32_t kMostPoints = 100 * 1000 * 1000;
static const int32_t kMostOfAnything = 1000000;


Progress::Progress()
	:
	score(0),
	nextLife(kPointsPerLife),
	lives(kFirstLives),
	shots(0),
	levels(0),
	parts(0),
	pogo(false),
	onMap(false),
	mapX(0),
	mapY(0)
{
}


void
Progress::AddPoints(int32_t points, SoundListener& sounds)
{
	if (score > kMostPoints - points)
		return;
	score += points;
	while (score >= nextLife) {
		nextLife += kPointsPerLife;
		lives++;
		sounds.PlaySound(kSoundExtraLife);
	}
}


int32_t
Progress::CountLevels() const
{
	return __builtin_popcount(levels);
}


int32_t
Progress::CountParts() const
{
	return __builtin_popcount(parts);
}


bool
Progress::IsValid() const
{
	const uint32_t allLevels = ((1u << kLevelCount) - 1) << 1;
	const uint32_t allParts = (1u << kPartCount) - 1;
	return score >= 0 && score <= kMostPoints && nextLife > score
		&& nextLife <= kMostPoints + kPointsPerLife && lives >= 0
		&& lives <= kMostOfAnything && shots >= 0 && shots <= kMostOfAnything
		&& (levels & ~allLevels) == 0 && (parts & ~allParts) == 0;
}


int32_t
GameData::StatueIndex(int32_t level) const
{
	// The texts are in the order of the levels that have a statue.
	int32_t index = -1;
	for (int32_t i = 0; i < level && i < kLevelCount; i++) {
		const LevelMap& map = levels[i];
		bool found = false;
		for (int32_t cell = 0; cell < map.Width() * map.Height(); cell++) {
			found = found || program.Tiles().Action(map.Tile(
				cell % map.Width(), cell / map.Width())) == kTileStatue;
		}
		if (found)
			index++;
		else if (i == level - 1)
			return -1;
	}
	return index;
}


int32_t
Dice::Throw(int32_t sides)
{
	// xorshift, by George Marsaglia; never 0 for a state that is not 0.
	fState ^= fState << 13;
	fState ^= fState >> 17;
	fState ^= fState << 5;
	return sides > 0 ? (int32_t)(fState % (uint32_t)sides) : 0;
}


}	// namespace TinRocket
