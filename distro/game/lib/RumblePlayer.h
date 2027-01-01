/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BRumblePlayer: plays a rumble pattern, a row of steps, on a
 * BGameController from a thread of its own (docs/LIBR5.md, "Game Kit";
 * R5Book game-kit.html). libr5game.so. The patterns are those of Doubles
 * (docs/design/DOUBLES.md, "Rumble"), for any game.
 */
#ifndef _GAME_RUMBLE_PLAYER_H
#define _GAME_RUMBLE_PLAYER_H


#include <OS.h>
#include <SupportDefs.h>


class BGameController;


namespace BGameKit {


// The numbers are part of the contract; new patterns are added at the end.
enum rumble_pattern {
	B_RUMBLE_TICK			= 1,
		// a short tick on the light motor, 40 ms; strength 0 to 1 makes
		// it 0.25 to 0.6 (a merge, a piece that lands)
	B_RUMBLE_BUMP			= 2,
		// a dull bump on the heavy motor, 60 ms (a move that is not
		// possible)
	B_RUMBLE_HIT			= 3,
		// a hard hit on both motors, 120 ms
	B_RUMBLE_WAVE			= 4,
		// both motors swell and fade over 0.8 s (a win)
	B_RUMBLE_DOUBLE_PULSE	= 5
		// two slow, low pulses (game over)
};

struct rumble_step {
	float				strong;
	float				weak;
							// each 0 to 1, as BGameController::SetRumble()
	bigtime_t			duration;
};


class BRumblePlayer {
public:
	enum {
		B_RUMBLE_MAX_STEPS = 32
	};

								// The controller is not owned. Delete the
								// player (or Stop() it) before the
								// controller is closed or deleted.
								BRumblePlayer(BGameController* controller);
								~BRumblePlayer();

			status_t			InitCheck() const;

			// Starts the pattern at once, in place of one that plays.
			// B_NOT_SUPPORTED when the controller cannot rumble.
			status_t			Play(rumble_pattern pattern,
									float strength = 1.0f);
			status_t			Play(const rumble_step* steps, int32 count);
			// Stops the motors and the pattern.
			status_t			Stop();
			bool				IsPlaying() const;

			// The steps of a pattern, for a program that plays them
			// itself. Returns how many there are (at most maxCount are
			// written), or 0 for an unknown pattern.
	static	int32				GetPattern(rumble_pattern pattern,
									float strength, rumble_step* steps,
									int32 maxCount);

private:
			struct Data;

	static	status_t			_ThreadEntry(void* data);
			void				_Run();

								BRumblePlayer(const BRumblePlayer&);
			BRumblePlayer&		operator=(const BRumblePlayer&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BGameKit


#endif	// _GAME_RUMBLE_PLAYER_H
