/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Fingers for programs that know a mouse (docs/design/TOUCH.md, 1.2). A touch
 * screen's add-on reports a finger as the pointer messages of a tablet; this
 * filter takes those and sends what the finger means (TouchGestures.cpp).
 * Every other device passes through untouched.
 *
 * All of it runs on input_server's event loop. The filter's thread only waits
 * for the next moment something is to happen without the finger (the release
 * of a tap, press and hold, the glide) and then puts a tick among the events.
 */


#include <math.h>
#include <new>

#include <InputServerFilter.h>
#include <InterfaceDefs.h>
#include <Input.h>
#include <List.h>
#include <Message.h>
#include <OS.h>

#include <R5TouchEvents.h>

#include "TouchGestures.h"


extern "C" _EXPORT BInputServerFilter* instantiate_input_filter();
// input_server's (InputServer.cpp): puts an event among those of the devices.
// The message belongs to input_server when this returns B_OK.
extern "C" status_t _r5_input_server_enqueue_event(BMessage* event);


static const uint32 kMsgTick = 'R5tk';

// A page of text moves this much for one step of a wheel (three lines), so
// this is the distance for views that only know whole steps.
static const float kUnitsPerStep = 48;


class TouchFilter : public BInputServerFilter {
public:
								TouchFilter();
	virtual						~TouchFilter();

	virtual	status_t			InitCheck();
	virtual	filter_result		Filter(BMessage* message, BList* _list);

private:
			filter_result		_Finger(BMessage* message, BList* list);
			filter_result		_Send(const TouchActions& actions,
									BList* list);
			void				_AddWheel(BMessage* message,
									const TouchAction& action);
			void				_SetDeadline();

	static	status_t			_Clock(void* data);

private:
			TouchGestures		fGestures;
			int32				fDevice;
				// the touch screen whose finger is down
			BPoint				fUnits;
			BPoint				fSteps;
				// what was scrolled and not sent yet, as less than one

			sem_id				fClockSem;
			thread_id			fClock;
			int64				fDeadline;
};


TouchFilter::TouchFilter()
	:
	fDevice(-1),
	fUnits(0, 0),
	fSteps(0, 0),
	fClock(-1),
	fDeadline(B_INFINITE_TIMEOUT)
{
	fClockSem = create_sem(0, "touch filter clock");
	if (fClockSem < 0)
		return;
	fClock = spawn_thread(&_Clock, "touch filter clock",
		B_REAL_TIME_DISPLAY_PRIORITY, this);
	if (fClock >= 0)
		resume_thread(fClock);
}


TouchFilter::~TouchFilter()
{
	delete_sem(fClockSem);
	if (fClock >= 0) {
		status_t result;
		wait_for_thread(fClock, &result);
	}
}


status_t
TouchFilter::InitCheck()
{
	if (fClockSem < 0)
		return fClockSem;
	return fClock < 0 ? fClock : B_OK;
}


filter_result
TouchFilter::Filter(BMessage* message, BList* _list)
{
	TouchActions actions;
	switch (message->what) {
		case kMsgTick:
			fGestures.Tick(system_time(), actions);
			return _Send(actions, _list);

		case B_R5_TOUCH_TARGET:
			fGestures.SetTarget(message->GetInt32("serial", 0),
				message->GetInt32("target", R5_TOUCH_CONTENT), system_time(),
				actions);
			return _Send(actions, _list);

		case B_MOUSE_DOWN:
		case B_MOUSE_UP:
		case B_MOUSE_MOVED:
			if (message->HasInt32(R5_TOUCH_FIELD))
				return _Finger(message, _list);
			break;

		case B_MOUSE_WHEEL_CHANGED:
			break;

		default:
			return B_DISPATCH_MESSAGE;
	}

	// The mouse, a touchpad or a pen: a page that still glides stops.
	fGestures.StopGliding(actions);
	if (!actions.empty()) {
		_Send(actions, _list);
		BMessage* copy = new(std::nothrow) BMessage(*message);
		if (copy != NULL)
			_list->AddItem(copy);
	}
	return B_DISPATCH_MESSAGE;
}


filter_result
TouchFilter::_Finger(BMessage* message, BList* list)
{
	BPoint where;
	int32 device = message->GetInt32(R5_TOUCH_FIELD, -1);
	if (message->FindPoint("where", &where) != B_OK
		|| (fGestures.IsDown() && device != fDevice)) {
		// one finger, so one touch screen at a time
		return B_SKIP_MESSAGE;
	}

	TouchActions actions;
	bigtime_t when = message->GetInt64("when", system_time());
	switch (message->what) {
		case B_MOUSE_DOWN:
			fDevice = device;
			fGestures.SetClickSpeed(
				message->GetInt64(R5_TOUCH_CLICK_SPEED_FIELD, 500000));
			fGestures.Down(where, when,
				message->GetFloat(R5_TOUCH_UNITS_FIELD, 0), actions);
			break;

		case B_MOUSE_MOVED:
			fGestures.Moved(where, when, actions);
			break;

		case B_MOUSE_UP:
			fGestures.Up(when, message->GetBool(R5_TOUCH_CANCELED_FIELD, false),
				actions);
			break;
	}
	return _Send(actions, list);
}


/*!	Puts the actions among the events in place of the current one. These are
	events of a device like any other: input_server marks a press as real
	when it sends it (InputServer::_DispatchEvent()).
*/
filter_result
TouchFilter::_Send(const TouchActions& actions, BList* list)
{
	_SetDeadline();

	bigtime_t now = system_time();
		// Not the time of the finger: a press that was held back is new, and
		// app_server drops moves that are older than 100 ms.
	for (size_t i = 0; i < actions.size(); i++) {
		const TouchAction& action = actions[i];
		BMessage* message = new(std::nothrow) BMessage;
		if (message == NULL)
			break;
		message->AddInt64("when", now);
		message->AddInt32("be:device_subtype", B_TABLET_POINTING_DEVICE);
		message->AddInt32(R5_TOUCH_FIELD, fDevice);

		switch (action.kind) {
			case TouchAction::POINTER:
				message->what = B_R5_TOUCH_POINTER;
				message->AddPoint("where", action.where);
				message->AddInt32("state", action.state);
				message->AddInt32("serial", action.serial);
				break;

			case TouchAction::MOVE:
				message->what = B_MOUSE_MOVED;
				message->AddPoint("where", action.where);
				message->AddInt32("buttons", action.buttons);
				break;

			case TouchAction::PRESS:
				message->what = B_MOUSE_DOWN;
				message->AddPoint("where", action.where);
				message->AddInt32("buttons", action.buttons);
				message->AddInt32("clicks", action.clicks);
				break;

			case TouchAction::RELEASE:
				message->what = B_MOUSE_UP;
				message->AddPoint("where", action.where);
				message->AddInt32("buttons", action.buttons);
				break;

			case TouchAction::WHEEL:
				message->what = B_MOUSE_WHEEL_CHANGED;
				_AddWheel(message, action);
				break;
		}
		list->AddItem(message);
	}

	return list->IsEmpty() ? B_SKIP_MESSAGE : B_DISPATCH_MESSAGE;
}


/*!	The distance in units for what can follow a finger, whole steps of a wheel
	for what cannot. What is less than one is kept for the next message.
*/
void
TouchFilter::_AddWheel(BMessage* message, const TouchAction& action)
{
	if (action.state == B_WHEEL_PHASE_BEGAN)
		fUnits = fSteps = BPoint(0, 0);

	fUnits += action.distance;
	BPoint units(truncf(fUnits.x), truncf(fUnits.y));
	fUnits -= units;

	BPoint precise(action.distance.x / kUnitsPerStep,
		action.distance.y / kUnitsPerStep);
	fSteps += precise;
	BPoint steps(truncf(fSteps.x), truncf(fSteps.y));
	fSteps -= steps;

	message->AddFloat("be:wheel_delta_x", steps.x);
	message->AddFloat("be:wheel_delta_y", steps.y);
	message->AddFloat("be:wheel_precise_delta_x", precise.x);
	message->AddFloat("be:wheel_precise_delta_y", precise.y);
	message->AddFloat("be:wheel_pixel_delta_x", units.x);
	message->AddFloat("be:wheel_pixel_delta_y", units.y);
	message->AddInt32("be:wheel_phase", action.state);
}


void
TouchFilter::_SetDeadline()
{
	bigtime_t deadline = fGestures.NextDeadline();
	if (atomic_get_and_set64(&fDeadline, deadline) != deadline)
		release_sem(fClockSem);
}


/*static*/ status_t
TouchFilter::_Clock(void* data)
{
	TouchFilter* self = static_cast<TouchFilter*>(data);
	while (true) {
		int64 deadline = atomic_get64(&self->fDeadline);
		status_t status = acquire_sem_etc(self->fClockSem, 1,
			B_ABSOLUTE_TIMEOUT, deadline);
		if (status == B_BAD_SEM_ID)
			return B_OK;
		if (status != B_TIMED_OUT)
			continue;

		// One tick for a deadline; the event loop sets the next one.
		if (atomic_test_and_set64(&self->fDeadline, B_INFINITE_TIMEOUT,
				deadline) != deadline)
			continue;
		BMessage* tick = new(std::nothrow) BMessage(kMsgTick);
		if (tick != NULL && _r5_input_server_enqueue_event(tick) != B_OK)
			delete tick;
	}
}


BInputServerFilter*
instantiate_input_filter()
{
	return new(std::nothrow) TouchFilter();
}
