/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The clock of a timed game, shared by Patience and Memory: it counts the
 * time while the game says it runs, and sends a tick a few times a second
 * so the window can show it. show_game_clock() puts the time, the best
 * time and the moves on the ScoreView, as the text of
 * BGameKit::format_game_time().
 */
#ifndef GAME_CLOCK_H
#define GAME_CLOCK_H


#include <Messenger.h>
#include <OS.h>


class BMessageRunner;
class ScoreView;

namespace BGameKit {
	class BHighScoreList;
}


class GameClock {
public:
								GameClock();
								~GameClock();

			// Where the tick goes while the clock runs.
			void				SetTarget(BMessenger target, uint32 tick);

			// Starts or stops the clock. Stopping keeps the time.
			void				Run(bool run);
			bool				IsRunning() const
									{ return fRunningSince != 0; }

			// The time so far, in microseconds.
			bigtime_t			Elapsed() const;
			// A stopped clock at `elapsed`: 0 for a new game, the saved
			// time for a game that is picked up again.
			void				Reset(bigtime_t elapsed = 0);

private:
								GameClock(const GameClock&);
			GameClock&			operator=(const GameClock&);

			BMessenger			fTarget;
			uint32				fTick;
			bigtime_t			fElapsed;
			bigtime_t			fRunningSince;
			BMessageRunner*		fRunner;
};


// The time at the top right; under it the best time of `list` (or "-")
// behind the crown, and `moves` behind the card glyph. `label` is what a
// screen reader says, translated by the game, with %time%, %best% and
// %moves% in it.
void					show_game_clock(ScoreView* view, bigtime_t elapsed,
							const BGameKit::BHighScoreList* list,
							int64 moves, const char* label);


#endif	// GAME_CLOCK_H
