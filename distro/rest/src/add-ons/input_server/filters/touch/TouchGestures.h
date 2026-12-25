/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * What one finger on a touch screen means, for programs that know a mouse
 * (docs/design/TOUCH.md, 1.2). Only the decisions: TouchFilter.cpp has the
 * messages, and the host test (scripts/touch-host) runs this file alone.
 */
#ifndef TOUCH_GESTURES_H
#define TOUCH_GESTURES_H


#include <vector>

#include <OS.h>
#include <Point.h>


struct TouchAction {
	enum Kind {
		POINTER,
			// "state" is a r5_touch_state: where the finger is
		MOVE,
		PRESS,
		RELEASE,
		WHEEL
			// "state" is an input_wheel_phase, "distance" what to scroll
	};

	Kind		kind;
	BPoint		where;
	int32		state;
	int32		buttons;
		// that are down after this
	int32		clicks;
	int32		serial;
	BPoint		distance;
		// in units, positive is on to the right or down in the page
};

typedef std::vector<TouchAction> TouchActions;


class TouchGestures {
public:
								TouchGestures();

			void				SetClickSpeed(bigtime_t speed);

			// The finger. "unitsPerMM" is 0 when the size of the screen is
			// not known.
			void				Down(BPoint where, bigtime_t when,
									float unitsPerMM, TouchActions& actions);
			void				Moved(BPoint where, bigtime_t when,
									TouchActions& actions);
			void				Up(bigtime_t when, bool canceled,
									TouchActions& actions);

			// app_server's answer to R5_TOUCH_DOWN (r5_touch_target)
			void				SetTarget(int32 serial, int32 target,
									bigtime_t now, TouchActions& actions);

			// To be called at NextDeadline(), B_INFINITE_TIMEOUT for none
			void				Tick(bigtime_t now, TouchActions& actions);
			bigtime_t			NextDeadline() const;

			// Another pointing device is used: the page stops gliding.
			void				StopGliding(TouchActions& actions);

			bool				IsDown() const { return fState != IDLE; }

private:
			enum State {
				IDLE,
				PENDING,
					// down, not clear yet what it does
				HELD,
					// long enough for the secondary click
				SCROLLING,
				DRAGGING
			};

			struct Sample {
				BPoint			where;
				bigtime_t		when;
			};

	static	const int32			kSamples = 16;

			void				_Add(TouchActions& actions,
									TouchAction::Kind kind, BPoint where,
									int32 state = 0, int32 buttons = 0,
									int32 clicks = 0);
			void				_Wheel(TouchActions& actions, int32 phase,
									BPoint distance);
			bool				_Beyond(BPoint from) const;
			void				_AddSample(BPoint where, bigtime_t when);
			BPoint				_Velocity(bigtime_t when) const;

			void				_PressPrimary(TouchActions& actions,
									bool countClicks);
			void				_StartDrag(TouchActions& actions,
									bool countClicks);
			void				_StartScroll(TouchActions& actions);
			void				_Decide(bigtime_t now,
									TouchActions& actions);
			void				_Glide(bigtime_t now, TouchActions& actions);
			void				_FlushRelease(TouchActions& actions);

private:
			State				fState;
			int32				fSerial;
			bigtime_t			fClickSpeed;

			BPoint				fOrigin;
			BPoint				fWhere;
			bigtime_t			fDownTime;
			float				fSlop;
			bool				fTargetKnown;
			bool				fDrags;
			bool				fStoppedGlide;
				// it came down on a gliding page: it clicks nothing

			// a double tap: the second one counts at the place of the first
			BPoint				fTapWhere;
			bigtime_t			fTapTime;
			int32				fTapClicks;
			BPoint				fDragOffset;

			// a release that is still to come
			bigtime_t			fReleaseTime;
			BPoint				fReleaseWhere;

			Sample				fSampleRing[kSamples];
			int32				fSampleCount;
			bool				fHorizontal;
			bool				fVertical;

			bool				fGliding;
			BPoint				fGlideVelocity;
			BPoint				fGlideDone;
			bigtime_t			fGlideStart;
			bigtime_t			fGlideNext;
};


#endif	// TOUCH_GESTURES_H
