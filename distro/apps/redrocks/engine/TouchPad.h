/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The buttons for fingers, over the picture: a circle for the directions at
 * the left, three round buttons at the right.
 */
#ifndef REDROCKS_TOUCH_PAD_H
#define REDROCKS_TOUCH_PAD_H


#include <stdint.h>
#include <vector>

struct Input;


enum TouchPart {
	kNoTouchPart = -1,
	kTouchDirections = 0,
	kTouchJump,
	kTouchPogo,
	kTouchShoot,

	kTouchPartCount
};


class TouchPad {
public:
	struct Circle {
		float		x;
		float		y;
		float		radius;
	};

							TouchPad();

			// The size of the view, and of a finger's button in it.
			void			SetSize(float width, float height, float button);
			const Circle&	PartAt(int part) const { return fParts[part]; }

			// A finger that goes down or moves; one that goes down beside
			// the buttons does nothing. Returns whether it is on one.
			bool			Down(int32_t id, float x, float y);
			void			Move(int32_t id, float x, float y);
			void			Up(int32_t id);
			void			AllUp() { fFingers.clear(); }

			bool			IsPressed(int part) const;
			// Adds what the fingers hold to what the keys hold.
			void			AddTo(Input& input) const;

private:
	struct Finger {
		int32_t		id;
		int			part;
		float		x;
		float		y;
	};

			int				_PartOf(float x, float y) const;

			Circle			fParts[kTouchPartCount];
			std::vector<Finger> fFingers;
};


#endif	// REDROCKS_TOUCH_PAD_H
