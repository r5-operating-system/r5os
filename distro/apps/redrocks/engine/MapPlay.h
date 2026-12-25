/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The map between the levels.
 */
#ifndef REDROCKS_MAP_PLAY_H
#define REDROCKS_MAP_PLAY_H


#include "Stage.h"


class MapPlay {
public:
							MapPlay(const GameData& data, Progress& progress,
								SoundSink& sounds);

			void			Update(const Input& input, int ticks);
			void			Draw(Canvas& canvas) const;

			// What he chose since the last call: the number of a level, 0
			// for none; and the ship.
			int				TakeLevel();
			bool			TakeShip();

			// Puts him at a place of the teleporters, as if he came there
			// with one.
			void			ArriveAt(int place);

			const Body&		Place() const { return fBody; }
			const Level&	World() const { return fLevel; }

private:
	enum State { kWalking, kGoing, kComing };

			void			_MarkDone();
			void			_Walk(const Input& input, int ticks);
			void			_Use();
			void			_Animate();
			void			_StartAnimation(State state, int place);

			const GameData&	fData;
			Progress&		fProgress;
			SoundSink&		fSounds;
			Level			fLevel;
			Body			fBody;
			View			fView;
			State			fState;
			uint32_t		fTicks;
			int				fStepTicks;
			bool			fWaiting;
				// for the keys to be let go
			int				fChosenLevel;
			bool			fAtShip;
			int				fPlace;
				// of the teleporter that works
			int				fDestination;
			int				fUpdates;
};


#endif	// REDROCKS_MAP_PLAY_H
