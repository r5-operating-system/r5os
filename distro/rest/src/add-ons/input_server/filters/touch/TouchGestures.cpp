/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026, air/OS.
 * Copyright 2026 Renku Mobile contributors.
 * Copyright 2026 R5 Operating System Contributors
 *
 * The press that is held back, the release a moment later, the axis lock and
 * the glide, with their numbers, are those of air/OS'
 * src/add-ons/input_server/filters/mobile_touch/MobileTouchFilter.cpp
 * (184d47e7ad). R5's own: the distances in millimeters, the secondary click
 * on lifting, the drag after a hold, what is under the finger, and the
 * double tap at one place.
 */


#include "TouchGestures.h"

#include <math.h>

#include <InterfaceDefs.h>
#include <Input.h>
#include <View.h>

#include <R5TouchEvents.h>


// A finger that stays this long gives the secondary click or drags.
static const bigtime_t kHoldTime = 500000;
// How far a finger may roll before it moves: 3 mm on the glass, or 20 units
// when the size of the screen is not known.
static const float kSlopMillimeters = 3;
static const float kSlopUnits = 20;
// Two taps are a double tap within this many times that distance.
static const float kDoubleTapSlops = 2;
// Menus, among others, ask for the buttons now and then (BMenu every 50 ms)
// and miss a press that is already over.
static const bigtime_t kTapRelease = 100000;
// app_server answers what is under the finger in a millisecond or so. When it
// is busy for this long, the finger scrolls.
static const bigtime_t kTargetTimeout = 100000;

// A finger that moves this many times further one way than the other scrolls
// only that way.
static const float kAxisLock = 2;

// The glide: the speed of the last moments of the finger, falling off with
// this time constant.
static const bigtime_t kVelocityWindow = 100000;
static const bigtime_t kVelocityPause = 50000;
	// a finger that stood still this long before it was lifted lets go
	// without a push
static const float kGlideDecay = 0.35;
static const float kGlideMinimum = 250;
static const float kGlideMaximum = 6000;
static const float kGlideStop = 20;
	// units per second
static const bigtime_t kGlideStep = 1000000 / 60;


TouchGestures::TouchGestures()
	:
	fState(IDLE),
	fSerial(0),
	fClickSpeed(500000),
	fDownTime(0),
	fSlop(kSlopUnits),
	fTargetKnown(false),
	fDrags(false),
	fStoppedGlide(false),
	fTapTime(0),
	fTapClicks(0),
	fReleaseTime(0),
	fSampleCount(0),
	fHorizontal(false),
	fVertical(false),
	fGliding(false),
	fGlideStart(0),
	fGlideNext(0)
{
}


void
TouchGestures::SetClickSpeed(bigtime_t speed)
{
	fClickSpeed = speed;
}


// #pragma mark - the finger


void
TouchGestures::Down(BPoint where, bigtime_t when, float unitsPerMM,
	TouchActions& actions)
{
	if (fState != IDLE)
		Up(when, true, actions);

	// the tap before this one is over
	_FlushRelease(actions);
	fStoppedGlide = fGliding;
	StopGliding(actions);

	fState = PENDING;
	fSerial++;
	fOrigin = where;
	fWhere = where;
	fDownTime = when;
	fSlop = unitsPerMM > 0 ? unitsPerMM * kSlopMillimeters : kSlopUnits;
	fTargetKnown = false;
	fDrags = false;
	fDragOffset = BPoint(0, 0);
	fSampleCount = 0;
	_AddSample(where, when);

	_Add(actions, TouchAction::POINTER, where, R5_TOUCH_DOWN);
}


void
TouchGestures::Moved(BPoint where, bigtime_t when, TouchActions& actions)
{
	if (fState == IDLE)
		return;

	BPoint last = fWhere;
	fWhere = where;
	_AddSample(where, when);
	_Add(actions, TouchAction::POINTER, where, R5_TOUCH_MOVED);

	switch (fState) {
		case IDLE:
			break;

		case PENDING:
			_Decide(when, actions);
			break;

		case HELD:
			if (_Beyond(fOrigin))
				_StartDrag(actions, false);
			break;

		case SCROLLING:
		{
			// the page follows the finger
			BPoint distance(fHorizontal ? last.x - where.x : 0,
				fVertical ? last.y - where.y : 0);
			if (distance != BPoint(0, 0))
				_Wheel(actions, B_WHEEL_PHASE_CHANGED, distance);
			break;
		}

		case DRAGGING:
			_Add(actions, TouchAction::MOVE, where + fDragOffset, 0,
				B_PRIMARY_MOUSE_BUTTON);
			break;
	}
}


void
TouchGestures::Up(bigtime_t when, bool canceled, TouchActions& actions)
{
	if (fState == IDLE)
		return;

	// A flick that was over before app_server answered: what it did is clear.
	if (fState == PENDING && !canceled && _Beyond(fOrigin))
		_StartScroll(actions);

	State state = fState;
	fState = IDLE;
	_Add(actions, TouchAction::POINTER, fWhere, R5_TOUCH_UP);

	switch (state) {
		case IDLE:
			break;

		case PENDING:
			if (canceled || fStoppedGlide)
				break;
			_PressPrimary(actions, true);
			fReleaseTime = when + kTapRelease;
			fReleaseWhere = fTapWhere;
			break;

		case HELD:
			if (canceled)
				break;
			_Add(actions, TouchAction::MOVE, fOrigin);
			_Add(actions, TouchAction::PRESS, fOrigin, 0,
				B_SECONDARY_MOUSE_BUTTON, 1);
			fReleaseTime = when + kTapRelease;
			fReleaseWhere = fOrigin;
			break;

		case SCROLLING:
		{
			BPoint velocity = canceled ? BPoint(0, 0) : _Velocity(when);
			float speed = hypotf(velocity.x, velocity.y);
			if (speed < kGlideMinimum) {
				_Wheel(actions, B_WHEEL_PHASE_ENDED, BPoint(0, 0));
				break;
			}
			if (speed > kGlideMaximum) {
				velocity.x *= kGlideMaximum / speed;
				velocity.y *= kGlideMaximum / speed;
			}
			fGliding = true;
			fGlideVelocity = velocity;
			fGlideDone = BPoint(0, 0);
			fGlideStart = when;
			fGlideNext = when + kGlideStep;
			break;
		}

		case DRAGGING:
			_Add(actions, TouchAction::RELEASE, fWhere + fDragOffset);
			break;
	}
}


void
TouchGestures::SetTarget(int32 serial, int32 target, bigtime_t now,
	TouchActions& actions)
{
	if (fState != PENDING || serial != fSerial || fTargetKnown)
		return;
	fTargetKnown = true;
	fDrags = target == R5_TOUCH_DRAGS;
	_Decide(now, actions);
}


void
TouchGestures::Tick(bigtime_t now, TouchActions& actions)
{
	if (fReleaseTime != 0 && now >= fReleaseTime)
		_FlushRelease(actions);
	if (fState == PENDING)
		_Decide(now, actions);
	if (fGliding && now >= fGlideNext)
		_Glide(now, actions);
}


bigtime_t
TouchGestures::NextDeadline() const
{
	bigtime_t next = B_INFINITE_TIMEOUT;
	if (fReleaseTime != 0)
		next = min_c(next, fReleaseTime);
	if (fState == PENDING) {
		if (_Beyond(fOrigin))
			next = min_c(next, fDownTime + kTargetTimeout);
		else if (!fStoppedGlide)
			next = min_c(next, fDownTime + kHoldTime);
	}
	if (fGliding)
		next = min_c(next, fGlideNext);
	return next;
}


void
TouchGestures::StopGliding(TouchActions& actions)
{
	if (!fGliding)
		return;
	fGliding = false;
	_Wheel(actions, B_WHEEL_PHASE_ENDED, BPoint(0, 0));
}


// #pragma mark - private


void
TouchGestures::_Add(TouchActions& actions, TouchAction::Kind kind,
	BPoint where, int32 state, int32 buttons, int32 clicks)
{
	TouchAction action;
	action.kind = kind;
	action.where = where;
	action.state = state;
	action.buttons = buttons;
	action.clicks = clicks;
	action.serial = fSerial;
	action.distance = BPoint(0, 0);
	actions.push_back(action);
}


void
TouchGestures::_Wheel(TouchActions& actions, int32 phase, BPoint distance)
{
	_Add(actions, TouchAction::WHEEL, fOrigin, phase);
	actions.back().distance = distance;
}


/*!	Whether the finger moved away from \a from. */
bool
TouchGestures::_Beyond(BPoint from) const
{
	return hypotf(fWhere.x - from.x, fWhere.y - from.y) > fSlop;
}


void
TouchGestures::_AddSample(BPoint where, bigtime_t when)
{
	Sample& sample = fSampleRing[fSampleCount++ % kSamples];
	sample.where = where;
	sample.when = when;
}


/*!	The speed of the page over the last moments, in units per second. */
BPoint
TouchGestures::_Velocity(bigtime_t when) const
{
	if (fSampleCount < 2)
		return BPoint(0, 0);
	const Sample& last = fSampleRing[(fSampleCount - 1) % kSamples];
	if (when - last.when > kVelocityPause)
		return BPoint(0, 0);

	const Sample* first = &last;
	for (int32 i = 2; i <= min_c(fSampleCount, kSamples); i++) {
		const Sample& sample = fSampleRing[(fSampleCount - i) % kSamples];
		if (when - sample.when > kVelocityWindow)
			break;
		first = &sample;
	}
	// A move of one report says little: a millisecond of jitter in its time
	// would be a wild speed.
	bigtime_t time = last.when - first->when;
	if (time < 5000)
		return BPoint(0, 0);

	float seconds = time / 1000000.0f;
	return BPoint(fHorizontal ? (first->where.x - last.where.x) / seconds : 0,
		fVertical ? (first->where.y - last.where.y) / seconds : 0);
}


/*!	The primary button at the place the finger came down. A second tap near the
	first one is put at its place: app_server and programs only count clicks
	at one point as a double click, which no finger hits.
*/
void
TouchGestures::_PressPrimary(TouchActions& actions, bool countClicks)
{
	BPoint where = fOrigin;
	int32 clicks = 1;
	if (countClicks && fTapClicks > 0 && fDownTime - fTapTime <= fClickSpeed
		&& hypotf(where.x - fTapWhere.x, where.y - fTapWhere.y)
			<= fSlop * kDoubleTapSlops) {
		where = fTapWhere;
		clicks = fTapClicks + 1;
	}
	fTapWhere = where;
	fTapTime = fDownTime;
	fTapClicks = countClicks ? clicks : 0;

	_Add(actions, TouchAction::MOVE, where);
	_Add(actions, TouchAction::PRESS, where, 0, B_PRIMARY_MOUSE_BUTTON, clicks);
}


/*!	From here on the finger is the mouse with its button held. */
void
TouchGestures::_StartDrag(TouchActions& actions, bool countClicks)
{
	_PressPrimary(actions, countClicks);
	fDragOffset = fTapWhere - fOrigin;
	fState = DRAGGING;
	if (fWhere != fOrigin) {
		_Add(actions, TouchAction::MOVE, fWhere + fDragOffset, 0,
			B_PRIMARY_MOUSE_BUTTON);
	}
}


void
TouchGestures::_StartScroll(TouchActions& actions)
{
	fState = SCROLLING;
	fTapClicks = 0;
	float x = fabsf(fWhere.x - fOrigin.x);
	float y = fabsf(fWhere.y - fOrigin.y);
	fHorizontal = y <= x * kAxisLock;
	fVertical = x <= y * kAxisLock;

	// The wheel goes to what is under the pointer. It stays where the finger
	// came down, also when the finger moves over something else.
	_Add(actions, TouchAction::MOVE, fOrigin);
	_Wheel(actions, B_WHEEL_PHASE_BEGAN, BPoint(0, 0));
}


/*!	A finger is down: does it scroll, drag, or was it held long enough? */
void
TouchGestures::_Decide(bigtime_t now, TouchActions& actions)
{
	if (fTargetKnown && fDrags) {
		_StartDrag(actions, true);
		return;
	}

	if (_Beyond(fOrigin)) {
		if (fTargetKnown || now - fDownTime >= kTargetTimeout)
			_StartScroll(actions);
		return;
	}

	if (!fStoppedGlide && now - fDownTime >= kHoldTime) {
		fState = HELD;
		fTapClicks = 0;
		_Add(actions, TouchAction::POINTER, fWhere, R5_TOUCH_HELD);
	}
}


void
TouchGestures::_Glide(bigtime_t now, TouchActions& actions)
{
	float time = (now - fGlideStart) / 1000000.0f;
	float left = expf(-time / kGlideDecay);
	BPoint done(fGlideVelocity.x * kGlideDecay * (1 - left),
		fGlideVelocity.y * kGlideDecay * (1 - left));
	BPoint distance = done - fGlideDone;
	fGlideDone = done;

	bool over = hypotf(fGlideVelocity.x, fGlideVelocity.y) * left < kGlideStop;
	if (over)
		fGliding = false;
	else
		fGlideNext = now + kGlideStep;
	_Wheel(actions, over ? B_WHEEL_PHASE_ENDED : B_WHEEL_PHASE_CHANGED,
		distance);
}


void
TouchGestures::_FlushRelease(TouchActions& actions)
{
	if (fReleaseTime == 0)
		return;
	fReleaseTime = 0;
	_Add(actions, TouchAction::RELEASE, fReleaseWhere);
}
