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
 * on lifting, the drag after a hold, what is under the finger, the double
 * tap at one place, two fingers, palms and the pen.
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
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHoldTime = kHoldTime;
	fWaiting = false;
	fPensNear = 0;
	fFirst = 0;
	fPinches = false;
	fPair = false;
	fSecond = 0;
	fSpread = 0;
	fPairSpread = 0;
	// SPDX-SnippetEnd
}


void
TouchGestures::SetClickSpeed(bigtime_t speed)
{
	fClickSpeed = speed;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
TouchGestures::SetHoldTime(bigtime_t time)
{
	fHoldTime = time;
}
// SPDX-SnippetEnd


// #pragma mark - the fingers


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
TouchGestures::Frame(const TouchContacts& contacts, bigtime_t when,
	float unitsPerMM, bool canceled, TouchActions& actions)
{
	// Once a palm, always a palm: a hand that rolls over the glass is one
	// moment this and the next that.
	TouchContacts fingers;
	TouchContacts palms;
	for (const TouchContact& contact : contacts) {
		if (contact.palm || _Find(fPalms, contact.id) != NULL)
			palms.push_back(contact);
		else
			fingers.push_back(contact);
	}
	fPalms.swap(palms);

	if (canceled || fPensNear > 0) {
		_Cancel(when, actions);
		fWaiting = !fingers.empty();
		return;
	}
	if (fWaiting) {
		// The rest of a touch that is over: another finger does not take the
		// place of the one that was lifted.
		fWaiting = !fingers.empty();
		return;
	}

	if (fState == RAW) {
		_RawFrame(fingers, false, actions);
		return;
	}

	if (fState == IDLE) {
		if (fingers.empty())
			return;
		_Down(fingers[0], when, unitsPerMM, actions);
	}

	const TouchContact* first = _Find(fingers, fFirst);
	const TouchContact* second = fPair ? _Find(fingers, fSecond) : NULL;
	if (first == NULL || (fPair && second == NULL)) {
		// One is lifted, or it is a palm: then the touch did nothing.
		_Up(when, (first == NULL && _Find(fPalms, fFirst) != NULL)
			|| (fPair && second == NULL && _Find(fPalms, fSecond) != NULL),
			actions);
		fWaiting = !fingers.empty();
		return;
	}

	fFingers = fingers;
	if (!fPair && fingers.size() > 1) {
		second = fingers[0].id == fFirst ? &fingers[1] : &fingers[0];
		_StartPair(*second, when, actions);
	}
	if (fPair && second != NULL)
		_PairMoved(first->where, second->where, when, actions);
	else
		_Moved(first->where, first->where, when, actions);
}


void
TouchGestures::SetPenNear(bool isNear, bigtime_t when, TouchActions& actions)
{
	if (!isNear) {
		if (fPensNear > 0)
			fPensNear--;
		return;
	}

	fPensNear++;
	if (fState != IDLE) {
		_Cancel(when, actions);
		fWaiting = true;
	}
}


void
TouchGestures::_Cancel(bigtime_t when, TouchActions& actions)
{
	if (fState == RAW)
		_RawFrame(TouchContacts(), true, actions);
	else
		_Up(when, true, actions);
}


/*static*/ const TouchContact*
TouchGestures::_Find(const TouchContacts& contacts, int32 id)
{
	for (const TouchContact& contact : contacts) {
		if (contact.id == id)
			return &contact;
	}
	return NULL;
}


void
TouchGestures::_Down(const TouchContact& finger, bigtime_t when,
	float unitsPerMM, TouchActions& actions)
{
	// the tap before this one is over
	_FlushRelease(actions);
	fStoppedGlide = fGliding;
	StopGliding(actions);

	fState = PENDING;
	fSerial++;
	fFirst = finger.id;
	fFinger = finger.where;
	fOrigin = finger.where;
	fWhere = finger.where;
	fPair = false;
	fDownTime = when;
	fSlop = unitsPerMM > 0 ? unitsPerMM * kSlopMillimeters : kSlopUnits;
	fTargetKnown = false;
	fDrags = false;
	fPinches = false;
	fDragOffset = BPoint(0, 0);
	fSampleCount = 0;
	_AddSample(fWhere, when);

	_Add(actions, TouchAction::POINTER, fWhere, R5_TOUCH_DOWN);
}


/*!	\a finger is where the first one is, \a where what is followed: that, or
	the point between two.
*/
void
TouchGestures::_Moved(BPoint finger, BPoint where, bigtime_t when,
	TouchActions& actions)
{
	if (finger != fFinger) {
		fFinger = finger;
		_Add(actions, TouchAction::POINTER, finger, R5_TOUCH_MOVED);
	}

	_AddSample(where, when);
	if (where == fWhere && fState != PAIR && fState != PINCHING)
		return;
	BPoint last = fWhere;
	fWhere = where;

	switch (fState) {
		case IDLE:
		case RAW:
			break;

		case PAIR:
			_DecidePair(actions);
			break;

		case PINCHING:
			_Pinch(actions, B_WHEEL_PHASE_CHANGED);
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
TouchGestures::_Up(bigtime_t when, bool canceled, TouchActions& actions)
{
	if (fState == IDLE)
		return;

	// A flick that was over before app_server answered: what it did is clear.
	if (!canceled && fState == PENDING && _Beyond(fOrigin))
		_StartScroll(fOrigin, actions);
	else if (!canceled && fState == PAIR && !fTargetKnown) {
		fTargetKnown = true;
		_DecidePair(actions);
	}

	State state = fState;
	fState = IDLE;
	fFingers.clear();
	_Add(actions, TouchAction::POINTER, fFinger, R5_TOUCH_UP);

	switch (state) {
		case IDLE:
		case PAIR:
		case RAW:
			break;

		case PINCHING:
			_Pinch(actions, B_WHEEL_PHASE_ENDED);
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
	if ((fState != PENDING && fState != PAIR) || serial != fSerial
		|| fTargetKnown) {
		return;
	}
	fTargetKnown = true;
	fDrags = (target & R5_TOUCH_DRAGS) != 0;
	fPinches = (target & R5_TOUCH_PINCHES) != 0;

	if ((target & R5_TOUCH_RAW) != 0) {
		_StartRaw(actions);
		return;
	}
	if (fState == PAIR) {
		if (!fDrags) {
			_DecidePair(actions);
			return;
		}
		// The first finger drags, and the second was not needed.
		fState = PENDING;
		fPair = false;
		fWhere = fFinger;
	}
	_Decide(now, actions);
}


void
TouchGestures::Tick(bigtime_t now, TouchActions& actions)
{
	if (fReleaseTime != 0 && now >= fReleaseTime)
		_FlushRelease(actions);
	if (fState == PENDING)
		_Decide(now, actions);
	if (fState == PAIR && !fTargetKnown && now - fDownTime >= kTargetTimeout) {
		fTargetKnown = true;
		_DecidePair(actions);
	}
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
			next = min_c(next, fDownTime + fHoldTime);
	}
	if (fState == PAIR && !fTargetKnown)
		next = min_c(next, fDownTime + kTargetTimeout);
	if (fGliding)
		next = min_c(next, fGlideNext);
	return next;
}
// SPDX-SnippetEnd


void
TouchGestures::StopGliding(TouchActions& actions)
{
	if (!fGliding)
		return;
	fGliding = false;
	_Wheel(actions, B_WHEEL_PHASE_ENDED, BPoint(0, 0));
}


// #pragma mark - two fingers


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A second finger came down. While the first one drags it means nothing, and
	while the first one scrolls only something for a view that can pinch.
*/
void
TouchGestures::_StartPair(const TouchContact& second, bigtime_t when,
	TouchActions& actions)
{
	if (fState == SCROLLING && fPinches)
		_Wheel(actions, B_WHEEL_PHASE_ENDED, BPoint(0, 0));
	else if (fState != PENDING && fState != HELD)
		return;

	fState = PAIR;
	fPair = true;
	fSecond = second.id;
	fTapClicks = 0;

	const TouchContact* first = _Find(fFingers, fFirst);
	fPairMiddle = BPoint((first->where.x + second.where.x) / 2,
		(first->where.y + second.where.y) / 2);
	fPairSpread = hypotf(first->where.x - second.where.x,
		first->where.y - second.where.y);
	fWhere = fPairMiddle;
	fSampleCount = 0;
	_AddSample(fWhere, when);
}


void
TouchGestures::_PairMoved(BPoint first, BPoint second, bigtime_t when,
	TouchActions& actions)
{
	fSpread = hypotf(first.x - second.x, first.y - second.y);
	_Moved(first, BPoint((first.x + second.x) / 2, (first.y + second.y) / 2),
		when, actions);
}


/*!	Do the two fingers scroll or pinch? What moved most, once it is more than
	a finger rolls, and it stays that until one is lifted.
*/
void
TouchGestures::_DecidePair(TouchActions& actions)
{
	if (!fTargetKnown)
		return;

	float spread = fabsf(fSpread - fPairSpread);
	float shift = hypotf(fWhere.x - fPairMiddle.x, fWhere.y - fPairMiddle.y);
	if (fPinches && spread > fSlop && spread >= shift) {
		fState = PINCHING;
		// from here on, so that the picture does not jump
		fPairSpread = max_c(fSpread, 1.0f);
		_Pinch(actions, B_WHEEL_PHASE_BEGAN);
	} else if (shift > fSlop)
		_StartScroll(fPairMiddle, actions);
}


void
TouchGestures::_Pinch(TouchActions& actions, int32 phase)
{
	_Add(actions, TouchAction::PINCH, fWhere, phase);
	actions.back().scale = phase == B_WHEEL_PHASE_BEGAN
		? 1 : max_c(fSpread, 1.0f) / fPairSpread;
}


// #pragma mark - a view that asks for the fingers


void
TouchGestures::_StartRaw(TouchActions& actions)
{
	TouchContacts fingers;
	fingers.swap(fFingers);
	fState = RAW;
	fPair = false;
	_RawFrame(fingers, false, actions);
}


void
TouchGestures::_RawFrame(const TouchContacts& fingers, bool canceled,
	TouchActions& actions)
{
	std::vector<TouchAction::Finger> changes;
	bool changed = false;
	for (const TouchContact& old : fFingers) {
		const TouchContact* now = _Find(fingers, old.id);
		TouchAction::Finger finger = { old.id, B_TOUCH_PHASE_ENDED, old.where };
		if (now != NULL) {
			finger.phase = now->where != old.where
				? B_TOUCH_PHASE_MOVED : B_TOUCH_PHASE_STATIONARY;
			finger.where = now->where;
		} else if (canceled || _Find(fPalms, old.id) != NULL)
			finger.phase = B_TOUCH_PHASE_CANCELED;
		changed = changed || finger.phase != B_TOUCH_PHASE_STATIONARY;
		changes.push_back(finger);
	}
	for (const TouchContact& now : fingers) {
		if (_Find(fFingers, now.id) == NULL) {
			TouchAction::Finger finger
				= { now.id, B_TOUCH_PHASE_BEGAN, now.where };
			changes.push_back(finger);
			changed = true;
		}
	}
	fFingers = fingers;

	if (changed) {
		_Add(actions, TouchAction::FINGERS, fFinger);
		actions.back().fingers.swap(changes);
	}

	// the circle stays with one of them
	if (fingers.empty()) {
		fState = IDLE;
		_Add(actions, TouchAction::POINTER, fFinger, R5_TOUCH_UP);
		return;
	}
	const TouchContact* first = _Find(fingers, fFirst);
	if (first == NULL)
		first = &fingers[0];
	fFirst = first->id;
	if (first->where != fFinger) {
		fFinger = first->where;
		_Add(actions, TouchAction::POINTER, fFinger, R5_TOUCH_MOVED);
	}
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
	action.scale = 1;
	actions.push_back(action);
}
// SPDX-SnippetEnd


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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	\a from is where what is followed was when it came down. */
void
TouchGestures::_StartScroll(BPoint from, TouchActions& actions)
{
	fState = SCROLLING;
	fTapClicks = 0;
	float x = fabsf(fWhere.x - from.x);
	float y = fabsf(fWhere.y - from.y);
	fHorizontal = y <= x * kAxisLock;
	fVertical = x <= y * kAxisLock;

	// The wheel goes to what is under the pointer. It stays where the finger
	// came down, also when the finger moves over something else.
	_Add(actions, TouchAction::MOVE, fOrigin);
	_Wheel(actions, B_WHEEL_PHASE_BEGAN, BPoint(0, 0));
}
// SPDX-SnippetEnd


/*!	A finger is down: does it scroll, drag, or was it held long enough? */
void
TouchGestures::_Decide(bigtime_t now, TouchActions& actions)
{
	if (fTargetKnown && fDrags) {
		_StartDrag(actions, true);
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_Beyond(fOrigin)) {
		if (fTargetKnown || now - fDownTime >= kTargetTimeout)
			_StartScroll(fOrigin, actions);
		return;
	}

	if (!fStoppedGlide && now - fDownTime >= fHoldTime) {
		fState = HELD;
		fTapClicks = 0;
		_Add(actions, TouchAction::POINTER, fWhere, R5_TOUCH_HELD);
	}
	// SPDX-SnippetEnd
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
