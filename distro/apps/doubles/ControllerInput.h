/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The game controller of a board game, shared by Doubles, Sudoku,
 * Patience and Memory: the first controller that opens, its buttons as
 * presses, the left stick as one push per direction like the d-pad, and
 * the rumble (BGameController and BGameKit::BRumblePlayer, R5Book
 * game-kit.html). Taken out of Doubles' window.
 */
#ifndef CONTROLLER_INPUT_H
#define CONTROLLER_INPUT_H


#include <Messenger.h>

#include <RumblePlayer.h>


class BGameController;
class BMessageRunner;


// The directions of the stick, in the order of Doubles' Direction.
enum {
	kStickLeft = 0,
	kStickRight,
	kStickUp,
	kStickDown
};


class ControllerInput {
public:
								ControllerInput();
								~ControllerInput();

			// Opens the first controller that opens, and sends `poll` to
			// `target` about 60 times a second while it is open. Returns
			// whether one is open.
			bool				Open(BMessenger target, uint32 poll);
			void				Close();
			bool				IsOpen() const;
			BGameController*	Controller() const { return fController; }
			const char*			DeviceName() const;

			// Reads the controller. `pressed` gets the buttons pressed
			// since the last call (1 << B_CONTROLLER_BUTTON_...), `stick`
			// a push of the left stick (kStickLeft ...) or -1. False when
			// the controller is gone; it is closed then.
			bool				Poll(uint32& pressed, int32& stick);
			// One direction (kStickLeft ...) out of what Poll() gave: the
			// d-pad or the stick, left, right, up, down in that order; -1
			// for none.
	static	int32				Direction(uint32 pressed, int32 stick);
			// Forgets held buttons and the stick, as when the window
			// loses the focus.
			void				Reset();

			void				Rumble(BGameKit::rumble_pattern pattern,
									float strength);
			void				Rumble(const BGameKit::rumble_step* steps,
									int32 count);
			void				StopRumble();

private:
			BGameController*	fController;
			BGameKit::BRumblePlayer* fRumble;
			BMessageRunner*		fPollRunner;
			uint32				fButtons;
			int32				fStickDirection;
};


#endif	// CONTROLLER_INPUT_H
