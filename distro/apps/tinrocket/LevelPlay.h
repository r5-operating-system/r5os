/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: one level being played. The rules are in four files: the
 * level itself (LevelPlay.cpp), the hero (HeroMoves.cpp), the creatures
 * (Creatures.cpp) and what flies about (Shots.cpp).
 */
#ifndef LEVEL_PLAY_H
#define LEVEL_PLAY_H


#include "Canvas.h"
#include "Field.h"
#include "GameTypes.h"


namespace TinRocket {


enum LevelResult {
	kLevelGoesOn,
	kLevelDone,
	kLevelSecret,
		// left by the hidden way
	kLevelLost
};


class LevelPlay {
public:
								LevelPlay(const GameData& data, int32_t number,
									Progress& progress, SoundListener& sounds,
									Dice& dice);

			void				Step(int32_t ticks, const Input& input);
			void				Draw(Canvas& canvas) const;

			int32_t				Number() const { return fNumber; }
			LevelResult			Result() const { return fResult; }
			uint32_t			Keys() const { return fKeys; }
				// bits 0 to 3: yellow, red, green, blue
			bool				TakeStatueText(std::string& text);
				// true once, when the hero touches the statue

			const Actor&		Hero() const { return fHero; }
			const std::vector<Actor>& Creatures() const { return fCreatures; }

private:
								LevelPlay(const LevelPlay&);
			LevelPlay&			operator=(const LevelPlay&);

			// LevelPlay.cpp
			void				_Place(int32_t code, int32_t column,
									int32_t row);
			void				_TouchTiles();
			void				_TouchTile(int32_t column, int32_t row,
									int32_t action);
			void				_OpenDoor(int32_t column, int32_t row,
									int32_t action);
			void				_Take(int32_t column, int32_t row,
									int32_t action);
			void				_StartStone(const Actor& chain);
			void				_StepStone(int32_t ticks);
			void				_FindView(int32_t& x, int32_t& y) const;
			bool				_IsInView(const Actor& actor) const;
			void				_DrawTiles(Canvas& canvas, int32_t viewX,
									int32_t viewY, bool inFront) const;
			void				_DrawActors(Canvas& canvas, int32_t viewX,
									int32_t viewY) const;

			// HeroMoves.cpp
			void				_StepHero(int32_t ticks, const Input& input);
			void				_StepAlone(int32_t ticks);
				// dead, leaving or frozen: the keys do nothing
			void				_ChangePogo();
			void				_Walk(int32_t ticks, const Input& input);
			void				_Crouch(int32_t ticks, const Input& input);
			void				_Fly(int32_t ticks, const Input& input);
			void				_Shoot(int32_t ticks, const Input& input);
			void				_LandOnPogo(int32_t ticks, const Input& input);
			void				_Steer(int32_t amount, int32_t direction);
			void				_KeepInLevel();
			void				_Fire();
			void				_LoseHero();
			bool				_HeroIsAlive() const;

			// Creatures.cpp
			void				_StepCreature(Actor& actor, int32_t ticks);
			void				_StepYorp(Actor& actor, int32_t ticks);
			void				_StepGarg(Actor& actor, int32_t ticks);
			void				_StepVorticon(Actor& actor, int32_t ticks);
			void				_StepButler(Actor& actor, int32_t ticks);
			void				_StepTank(Actor& actor, int32_t ticks);
			void				_StepCannon(Actor& actor, int32_t ticks);
			bool				_StepRemains(Actor& actor, int32_t ticks);
			void				_FaceHero(Actor& actor) const;
			bool				_TouchesHero(const Actor& actor) const;
			void				_Push(const Actor& actor);
			void				_Hit(Actor& creature, const Actor& shot);

			// Shots.cpp
			void				_StepShots(int32_t ticks);
			bool				_StepShot(Actor& shot, int32_t ticks);
				// false when it is gone
			void				_StepSparks(int32_t ticks);
			void				_AddSpark(const Actor& shot);
			void				_BreakIce(const Actor& shot);

			const GameData&		fData;
			int32_t				fNumber;
			LevelMap			fMap;
				// a copy: doors open and things are taken
			Field				fField;
			Progress&			fProgress;
			SoundListener&		fSounds;
			Dice&				fDice;

			Actor				fHero;
			std::vector<Actor>	fCreatures;
			std::vector<Actor>	fShots;
			std::vector<Actor>	fSparks;

			LevelResult			fResult;
			uint32_t			fKeys;
			bool				fTouchesStatue;
			bool				fStatueSpeaks;
			int32_t				fExitX;
			int32_t				fClock;
			int32_t				fFlash;
				// ticks the screen still flashes
			int32_t				fWalked;
				// for the steps
			int32_t				fStonesLeft;
				// rows the stone still falls
			int32_t				fStoneClock;
			int32_t				fStoneColumn;
};


}	// namespace TinRocket


#endif	// LEVEL_PLAY_H
