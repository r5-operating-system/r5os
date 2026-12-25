/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: what the parts of the game tell each other.
 */
#ifndef GAME_TYPES_H
#define GAME_TYPES_H


#include "ProgramFile.h"
#include "ToneSet.h"
#include "LevelMap.h"
#include "PictureSet.h"


namespace TinRocket {


static const int32_t kTicksPerSecond = 140;
static const int32_t kLevelCount = 16;
static const int32_t kPartCount = 4;


// The keys and buttons, as bits.
enum {
	kInputLeft	= 0x01,
	kInputRight	= 0x02,
	kInputUp	= 0x04,
	kInputDown	= 0x08,
	kInputJump	= 0x10,
	kInputPogo	= 0x20,
	kInputFire	= 0x40
};

struct Input {
			uint32_t			held;
			uint32_t			pressed;
				// went down since the last step

			bool				IsHeld(uint32_t bit) const
									{ return (held & bit) != 0; }
			bool				IsPressed(uint32_t bit) const
									{ return (pressed & bit) != 0; }
			int32_t				Across() const
									{ return IsHeld(kInputRight)
										- IsHeld(kInputLeft); }
			int32_t				Down() const
									{ return IsHeld(kInputDown)
										- IsHeld(kInputUp); }
};


// The sounds, by their number in SOUNDS.CK1.
enum SoundNumber {
	kSoundMapStep		= 1,
	kSoundMapBlocked	= 2,
	kSoundEnterLevel	= 3,
	kSoundStep			= 4,
	kSoundBlocked		= 5,
	kSoundJump			= 6,
	kSoundLand			= 7,
	kSoundDie			= 8,
	kSoundPoints		= 9,
	kSoundItem			= 10,
	kSoundPart			= 11,
	kSoundFire			= 12,
	kSoundPogo			= 13,
	kSoundLevelDone		= 15,
	kSoundGameOver		= 16,
	kSoundHighScore		= 17,
	kSoundTeleport		= 18,
	kSoundIceBreaks		= 19,
	kSoundBumpHead		= 21,
	kSoundCannon		= 23,
	kSoundFallOut		= 27,
	kSoundExtraLife		= 28,
	kSoundYorpBump		= 29,
	kSoundStepAgain		= 30,
	kSoundYorpHit		= 31,
	kSoundKey			= 32,
	kSoundDoor			= 33,
	kSoundYorpDies		= 34,
	kSoundGargDies		= 35,
	kSoundGunEmpty		= 36,
	kSoundShotHits		= 37,
	kSoundTankFires		= 38,
	kSoundVorticonDies	= 39,
	kSoundFrozen		= 40
};

class SoundListener {
public:
	virtual						~SoundListener() {}
	virtual	void				PlaySound(SoundNumber sound) = 0;
};


// What the person has reached; this is what a saved game keeps.
struct Progress {
								Progress();

			void				AddPoints(int32_t points,
									SoundListener& sounds);
			bool				IsDone(int32_t level) const
									{ return (levels & (1u << level)) != 0; }
			int32_t				CountLevels() const;
			int32_t				CountParts() const;
			bool				IsValid() const;
				// no value a game cannot reach, for a saved game

			int32_t				score;
			int32_t				nextLife;
			int32_t				lives;
			int32_t				shots;
			uint32_t			levels;
				// bit n: level n is done
			uint32_t			parts;
				// bits 0 to 3
			bool				pogo;
			bool				onMap;
				// has a place on the map
			int32_t				mapX;
			int32_t				mapY;
};


// Everything out of the person's files.
struct GameData {
			ProgramFile			program;
			PictureSet			pictures;
			ToneSet				tones;
			LevelMap			levels[kLevelCount];
				// level n at n - 1
			LevelMap			worldMap;
			LevelMap			titleMap;

			int32_t				StatueIndex(int32_t level) const;
				// the statue's text, or -1 without a statue
};


// The game's own dice: the same run of numbers for the same seed.
class Dice {
public:
								Dice(uint32_t seed) : fState(seed) {}

			int32_t				Throw(int32_t sides);
				// 0 to sides - 1

private:
			uint32_t			fState;
};


}	// namespace TinRocket


#endif	// GAME_TYPES_H
