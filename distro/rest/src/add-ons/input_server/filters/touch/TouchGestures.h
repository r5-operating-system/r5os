/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * What fingers on a touch screen mean, for programs that know a mouse
 * (docs/design/TOUCH.md, 1.2). Only the decisions: TouchFilter.cpp has the
 * messages, and the host test (scripts/touch-host) runs this file alone.
 */
#ifndef TOUCH_GESTURES_H
#define TOUCH_GESTURES_H


#include <vector>

#include <OS.h>
#include <Point.h>


// A finger, or what the device takes for a palm
struct TouchContact {
	int32		id;
	BPoint		where;
	bool		palm;
};

typedef std::vector<TouchContact> TouchContacts;


struct TouchAction {
	enum Kind {
		POINTER,
			// "state" is a r5_touch_state: where the finger is
		MOVE,
		PRESS,
		RELEASE,
		WHEEL,
			// "state" is an input_wheel_phase, "distance" what to scroll
		PINCH,
			// "state" is an input_wheel_phase, "scale" how far apart the
			// two fingers are, "where" is between them
		FINGERS
			// for a view that asks for them: "fingers"
	};

	struct Finger {
		int32	id;
		int32	phase;
			// input_touch_phase
		BPoint	where;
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
	float		scale;
	std::vector<Finger> fingers;
};

typedef std::vector<TouchAction> TouchActions;


class TouchGestures {
public:
								TouchGestures();

			void				SetClickSpeed(bigtime_t speed);
			void				SetHoldTime(bigtime_t time);
				// after which a finger that rests is press and hold

			// Everything that is on the screen now. "unitsPerMM" is 0 when
			// the size of the screen is not known. With "canceled" what was
			// there is not lifted, but its device or screen is gone.
			void				Frame(const TouchContacts& contacts,
									bigtime_t when, float unitsPerMM,
									bool canceled, TouchActions& actions);

			// The hand of a pen that is near is not to do anything. One call
			// with false for each with true.
			void				SetPenNear(bool isNear, bigtime_t when,
									TouchActions& actions);

			// app_server's answer to R5_TOUCH_DOWN (r5_touch_target)
			void				SetTarget(int32 serial, int32 target,
									bigtime_t now, TouchActions& actions);

			// To be called at NextDeadline(), B_INFINITE_TIMEOUT for none
			void				Tick(bigtime_t now, TouchActions& actions);
			bigtime_t			NextDeadline() const;

			// Another pointing device is used: the page stops gliding.
			void				StopGliding(TouchActions& actions);

			// whether the fingers of a screen are followed or waited for
			bool				IsDown() const
									{ return fState != IDLE || fWaiting; }

private:
			enum State {
				IDLE,
				PENDING,
					// down, not clear yet what it does
				HELD,
					// long enough for the secondary click
				SCROLLING,
					// with one finger, or with two (fPair)
				DRAGGING,
				PAIR,
					// two fingers, not clear yet what they do
				PINCHING,
				RAW
					// the view gets the fingers
			};

			struct Sample {
				BPoint			where;
				bigtime_t		when;
			};

	static	const int32			kSamples = 16;

			void				_Down(const TouchContact& finger,
									bigtime_t when, float unitsPerMM,
									TouchActions& actions);
			void				_Moved(BPoint finger, BPoint where,
									bigtime_t when, TouchActions& actions);
			void				_Up(bigtime_t when, bool canceled,
									TouchActions& actions);
			void				_Cancel(bigtime_t when,
									TouchActions& actions);

			void				_StartPair(const TouchContact& second,
									bigtime_t when, TouchActions& actions);
			void				_PairMoved(BPoint first, BPoint second,
									bigtime_t when, TouchActions& actions);
			void				_DecidePair(TouchActions& actions);
			void				_Pinch(TouchActions& actions, int32 phase);

			void				_StartRaw(TouchActions& actions);
			void				_RawFrame(const TouchContacts& fingers,
									bool canceled, TouchActions& actions);
	static	const TouchContact*	_Find(const TouchContacts& contacts,
									int32 id);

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
			void				_StartScroll(BPoint from,
									TouchActions& actions);
			void				_Decide(bigtime_t now,
									TouchActions& actions);
			void				_Glide(bigtime_t now, TouchActions& actions);
			void				_FlushRelease(TouchActions& actions);

private:
			State				fState;
			int32				fSerial;
			bigtime_t			fClickSpeed;
			bigtime_t			fHoldTime;

			TouchContacts		fFingers;
				// of the last frame
			TouchContacts		fPalms;
				// what is or was taken for one, until it is off the screen
			bool				fWaiting;
				// for all fingers to be lifted, before the next touch
			int32				fPensNear;

			int32				fFirst;
			BPoint				fFinger;
				// the finger that came down first
			BPoint				fOrigin;
				// where that was
			BPoint				fWhere;
				// the finger, or the point between two
			bigtime_t			fDownTime;
			float				fSlop;
			bool				fTargetKnown;
			bool				fDrags;
			bool				fPinches;
			bool				fStoppedGlide;
				// it came down on a gliding page: it clicks nothing

			bool				fPair;
			int32				fSecond;
			float				fSpread;
				// how far apart the two are, and what they began with
			float				fPairSpread;
			BPoint				fPairMiddle;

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
