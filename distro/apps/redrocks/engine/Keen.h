/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Keen in a level.
 */
#ifndef REDROCKS_KEEN_H
#define REDROCKS_KEEN_H


#include "Motion.h"


class Stage;
struct Input;


class Keen {
public:
							Keen();

			void			Start(const GameData& data, int column, int row);
			void			Update(Stage& stage, const Input& input,
								int ticks);

			const Body&		Place() const { return fBody; }
			// Creatures, danger and the view still count for him.
			bool			IsInPlay() const;
			bool			IsHidden() const { return fState == kGone; }
			bool			IsFalling() const { return fBody.vy > 0; }
			// The exit he walks out of: its column and the row his head is
			// in. False when he does not.
			bool			GetExit(int& column, int& row) const;

	// What the creatures do to him.
			void			Kill(Stage& stage);
			// By a shot, which frees him when he is frozen.
			void			Shoot(Stage& stage);
			void			Freeze(Stage& stage, int vx, int vy);
			void			Push(Stage& stage, int direction);
			void			StopFall() { fBody.vy = 0; }

private:
	enum State {
		kWalking = 0,
		kCrouching,
		kInAir,
		kPogoStanding,
		kPogoInAir,
		kShooting,
		kFrozen,
		kDying,
		kLeaving,
		kGone
	};
	struct Held {
		bool		jump = false;
		bool		pogo = false;
		bool		shoot = false;
	};

			void			_SetState(State state);
			bool			_WantsToShoot(const Held& held, bool fresh)
								const;
			void			_StartShot();
			void			_Face(int direction);
			int32_t			_Glide(int direction, int faster, int slower,
								int ticks);
			uint32_t		_Move(Stage& stage, int32_t dx, int32_t dy);
			void			_TouchTiles(Stage& stage);

			void			_Walk(Stage& stage, const Held& held,
								int direction, int ticks);
			void			_StepSounds(Stage& stage, bool blocked,
								int ticks);
			void			_Crouch(Stage& stage, const Held& held,
								int direction, int ticks);
			void			_Fly(Stage& stage, const Held& held,
								int direction, int ticks);
			void			_StandOnPogo(Stage& stage, const Held& held,
								int ticks);
			void			_FlyOnPogo(Stage& stage, const Held& held,
								int direction, int ticks);
			void			_Fire(Stage& stage, const Held& held,
								int ticks);
			void			_Slide(Stage& stage, int ticks);
			void			_Die(Stage& stage, int ticks);
			void			_Leave(Stage& stage, int ticks);

			Body			fBody;
			State			fState;
			int				fTicks;
				// in the state
			int				fDirection;
				// where he looks: -1 or 1
			int				fFloor;
				// the kind of tile top he stands on
			Held			fBefore;
				// held at the last update
			bool			fWaiting;
				// for the keys to be let go
			int				fStepTicks;
			bool			fOtherStep;
			bool			fBlocked;
			bool			fPushed;
			int				fStrength;
				// of the jump
			int				fHeldTicks;
			int				fCrouchTicks;
			bool			fLetGo;
			bool			fFired;
			bool			fFromPogo;
				// he shot while he was on the pogo stick
			int				fExitColumn;
			int				fExitRow;
};


#endif	// REDROCKS_KEEN_H
