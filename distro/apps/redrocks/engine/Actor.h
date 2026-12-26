/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Something in a level that moves by itself.
 */
#ifndef REDROCKS_ACTOR_H
#define REDROCKS_ACTOR_H


#include "Motion.h"


class Stage;


class Actor {
public:
							Actor()
								:
								fAwake(false),
								fRemoved(false),
								fTicks(0)
							{
							}
	virtual					~Actor() {}

			const Body&		Place() const { return fBody; }
			bool			IsRemoved() const { return fRemoved; }
			void			Remove() { fRemoved = true; }

			bool			IsAwake() const { return fAwake; }
			void			Wake() { fAwake = true; }
	// It is far from the view now.
	virtual	void			Sleep() { fAwake = false; }

	virtual	void			Update(Stage& stage, int ticks) = 0;

	// A shot of Keen or of a tank touches it. False when it flies on.
	virtual	bool			Hit(Stage&, bool) { return false; }
	// Dies at once, whatever strength it has left.
	virtual	void			Crush(Stage&) {}
	virtual	bool			IsVorticon() const { return false; }

protected:
			// The picture `count` pictures from `first` on show, each for
			// `ticks`, by the time in this state.
			int				_Picture(int first, int count, int ticks) const
								{ return first + fTicks / ticks % count; }

			Body			fBody;
			bool			fAwake;
			bool			fRemoved;
			int				fTicks;
				// in the present state
};


#endif	// REDROCKS_ACTOR_H
