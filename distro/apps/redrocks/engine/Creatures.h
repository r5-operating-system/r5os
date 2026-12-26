/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The creatures that walk about in the levels.
 */
#ifndef REDROCKS_CREATURES_H
#define REDROCKS_CREATURES_H


#include "Actor.h"


// What they have in common: they walk, fall, and look at Keen.
class Walker : public Actor {
protected:
							Walker(Stage& stage, int column, int row,
								bool lower, int sprite);

			int				_TowardKeen(Stage& stage) const;
			bool			_TouchesKeen(Stage& stage) const;
			// Sideways at a steady `speed`, and down by gravity. Takes
			// the speed away at a wall or a floor.
			uint32_t		_Go(Stage& stage, int speed, int ticks);
			// Dead: up a little, then it lies where it falls.
			void			_LieDown(Stage& stage, int firstSprite,
								int ticks);

			int				fDirection;
};


class Yorp : public Walker {
public:
							Yorp(Stage& stage, int column, int row);

	virtual	void			Sleep();
	virtual	void			Update(Stage& stage, int ticks);
	virtual	bool			Hit(Stage& stage, bool ofTank);

private:
	enum State { kWalking, kLooking, kStunned, kDead };
			void			_SetState(State state);
			void			_MeetKeen(Stage& stage);

			State			fState;
};


class Garg : public Walker {
public:
							Garg(Stage& stage, int column, int row);

	virtual	void			Sleep();
	virtual	void			Update(Stage& stage, int ticks);
	virtual	bool			Hit(Stage& stage, bool ofTank);

private:
	enum State { kLooking, kWalking, kCharging, kDead };
			void			_SetState(State state);

			State			fState;
			bool			fJumped;
};


class Vorticon : public Walker {
public:
							Vorticon(Stage& stage, int column, int row);

	virtual	void			Update(Stage& stage, int ticks);
	virtual	bool			Hit(Stage& stage, bool ofTank);
	virtual	void			Crush(Stage& stage);
	virtual	bool			IsVorticon() const { return true; }

private:
	enum State { kWalking, kJumping, kLooking, kDead };
			void			_SetState(State state);

			State			fState;
			int				fSpeed;
			int				fStrength;
				// shots it can still take
};


// The two robots: they turn at walls and edges, and push.
class Robot : public Walker {
public:
	virtual	bool			Hit(Stage& stage, bool ofTank);

protected:
							Robot(Stage& stage, int column, int row,
								bool lower, int sprite);

			// Rolls on; starts to turn at a wall or an edge.
			void			_Roll(Stage& stage, int ticks);
			void			_Turn(Stage& stage, int ticks, int sprite);
			void			_PushKeen(Stage& stage, int direction);
			bool			_IsTurning() const { return fTurning; }
			void			_StartTurn();

private:
			bool			fTurning;
			bool			fOnFloor;
};


class Butler : public Robot {
public:
							Butler(Stage& stage, int column, int row);

	virtual	void			Update(Stage& stage, int ticks);
};


class Tank : public Robot {
public:
							Tank(Stage& stage, int column, int row);

	virtual	void			Update(Stage& stage, int ticks);
	virtual	bool			Hit(Stage& stage, bool ofTank);

private:
			bool			fAiming;
			bool			fShot;
			bool			fTurnsToKeen;
				// after a shot
};


// The chain that holds the stone.
class Chain : public Actor {
public:
							Chain(Stage& stage, int column, int row);

	virtual	void			Update(Stage& stage, int ticks);
	virtual	bool			Hit(Stage& stage, bool ofTank);
};


#endif	// REDROCKS_CREATURES_H
