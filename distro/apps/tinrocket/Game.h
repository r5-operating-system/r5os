/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the whole game: the title, the map, the levels and what the
 * person has reached. It draws and it says what happened; words, windows and
 * files are the program's.
 */
#ifndef GAME_H
#define GAME_H


#include "LevelPlay.h"
#include "MapPlay.h"

#include <memory>


namespace TinRocket {


enum GameEvent {
	kNothingHappened,
	kStatueSpoke,
		// Game::StatueText()
	kShipNeedsParts,
	kBackOnMap,
		// a level was left: a good moment to save
	kGameLost,
	kGameWon
};


class Game {
public:
	enum {
		kStepTicks	= 2
			// 70 steps a second
	};

								Game(const GameData& data,
									SoundListener& sounds, uint32_t seed);

			void				Start(const Progress& progress);
			void				ShowTitle();
			GameEvent			GiveUpLevel();
				// as if the hero had died

			bool				IsOnTitle() const { return fMap == NULL; }
			bool				IsInLevel() const { return fLevel != NULL; }
			const Progress&		CurrentProgress() const { return fProgress; }
			// What a saved game keeps: in a level, how it was before that
			// level, for what is taken in a level cannot be taken twice.
			const Progress&		ProgressToSave() const
									{ return fLevel != NULL ? fBeforeLevel
										: fProgress; }
			uint32_t			Keys() const
									{ return fLevel != NULL ? fLevel->Keys()
										: 0; }
			const std::string&	StatueText() const { return fStatueText; }

			// One step of kStepTicks. `held` are the keys that are down,
			// `tapped` those that went down since the last step, also when
			// they are up again.
			GameEvent			Step(uint32_t held, uint32_t tapped);
			void				Draw(Canvas& canvas) const;

			const LevelPlay*	Level() const { return fLevel.get(); }
			const MapPlay*		Map() const { return fMap.get(); }

private:
								Game(const Game&);
			Game&				operator=(const Game&);

			void				_StartMap();
			GameEvent			_StepMap(const Input& input);
			GameEvent			_StepLevel(const Input& input);
			GameEvent			_LoseLife();
			void				_DrawTitle(Canvas& canvas) const;

			const GameData&		fData;
			SoundListener&		fSounds;
			Dice				fDice;
			Progress			fProgress;
			Progress			fBeforeLevel;
			std::unique_ptr<MapPlay> fMap;
			std::unique_ptr<LevelPlay> fLevel;
			std::string			fStatueText;
			int32_t				fClock;
};


}	// namespace TinRocket


#endif	// GAME_H
