/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Touch screens, from the device add-on through input_server and its touch
 * filter to app_server and back (docs/design/TOUCH.md, sections 1 and 2).
 *
 * A device add-on reports a finger as the pointer messages of a tablet with
 * the fields below. input_server puts it on the right screen, and the touch
 * filter turns it into a tap, a scroll, a secondary click or a drag. None of
 * these fields is for applications.
 */
#ifndef R5_TOUCH_EVENTS_H
#define R5_TOUCH_EVENTS_H


#include <new>

#include <InputServerDevice.h>
#include <InterfaceDefs.h>
#include <Input.h>
#include <Message.h>
#include <Point.h>
#include <View.h>


// #pragma mark - device add-on to input_server


// bool: the position is a place on a screen (a touch screen or its pen),
// not on the desktop like that of a tablet on the desk
#define R5_DIGITIZER_FIELD			"be:display_digitizer"
// bool: it is part of the computer, so it belongs to the built-in screen
#define R5_DIGITIZER_BUILT_IN_FIELD	"be:digitizer_built_in"
// point: width and height in millimeters, when the device says so
#define R5_DIGITIZER_SIZE_FIELD		"be:digitizer_size"

// int32: a finger on a touch screen, and which touch screen
#define R5_TOUCH_FIELD				"be:touch_device"
// bool, with B_MOUSE_UP: the finger was not lifted, its device is gone
#define R5_TOUCH_CANCELED_FIELD		"be:touch_canceled"

// int64: the double click speed, which the filter counts taps with
#define R5_TOUCH_CLICK_SPEED_FIELD	"be:touch_click_speed"

// float, added by input_server for the touch filter: how many units of the
// screen are a millimeter on the glass, when the size is known
#define R5_TOUCH_UNITS_FIELD		"be:touch_units_per_mm"


// #pragma mark - touch filter to app_server


// Where the finger is: for the circle around it, and to ask what is under it.
//	"where"		point	like that of a pointer message
//	"state"		int32	r5_touch_state
//	"serial"	int32	the same for one touch, from R5_TOUCH_DOWN on
#define B_R5_TOUCH_POINTER			'R5tp'

enum r5_touch_state {
	R5_TOUCH_DOWN	= 1,
		// app_server answers with B_R5_TOUCH_TARGET
	R5_TOUCH_MOVED	= 2,
	R5_TOUCH_HELD	= 3,
		// long enough for the secondary click or a drag
	R5_TOUCH_UP		= 4
};


// #pragma mark - app_server to the touch filter


// The answer, posted to input_server's admin port, which takes it only from
// app_server and puts it among the events for the filter.
//	"serial"	int32	of the question
//	"target"	int32	r5_touch_target
#define B_R5_TOUCH_TARGET			'R5tt'

enum r5_touch_target {
	R5_TOUCH_CONTENT	= 0,
		// a moving finger scrolls
	R5_TOUCH_DRAGS		= 1
		// a window tab or edge, or a view with B_TOUCH_DRAGS: the finger is
		// the mouse with its button held, from the start
};


// #pragma mark -


/*!	Which digitizer a pointer message is from. */
struct r5_digitizer_info {
	bool	onDisplay;
	bool	builtIn;
	float	width;
	float	height;
		// in millimeters, 0 when not known
};


inline void
r5_add_digitizer_fields(BMessage* message, const r5_digitizer_info& info)
{
	if (!info.onDisplay)
		return;
	message->AddBool(R5_DIGITIZER_FIELD, true);
	if (info.builtIn)
		message->AddBool(R5_DIGITIZER_BUILT_IN_FIELD, true);
	if (info.width > 0 && info.height > 0) {
		message->AddPoint(R5_DIGITIZER_SIZE_FIELD,
			BPoint(info.width, info.height));
	}
}


/*!	Sends what one finger does for a device add-on: the move to where it came
	down first and then the press, and always a release at the end.
*/
class R5TouchReporter {
public:
	R5TouchReporter(BInputServerDevice& device)
		:
		fDevice(device),
		fInfo(),
		fClickSpeed(500000),
		fDown(false),
		fX(0),
		fY(0)
	{
		static int32 sNextID = 1;
		fID = atomic_add(&sNextID, 1);
	}

	void SetTo(const r5_digitizer_info& info)
	{
		fInfo = info;
	}

	void SetClickSpeed(bigtime_t speed)
	{
		fClickSpeed = speed;
	}

	/*!	One report: where the finger is (0 to 1 over the screen), or that it
		is not there.
	*/
	void Report(bool down, float x, float y, bigtime_t when)
	{
		if (!down) {
			if (fDown)
				_Send(B_MOUSE_UP, 0, when, false);
			fDown = false;
			return;
		}

		bool moved = x != fX || y != fY;
		fX = x;
		fY = y;
		if (!fDown) {
			_Send(B_MOUSE_MOVED, 0, when, false);
			_Send(B_MOUSE_DOWN, B_PRIMARY_MOUSE_BUTTON, when, false);
			fDown = true;
		} else if (moved)
			_Send(B_MOUSE_MOVED, B_PRIMARY_MOUSE_BUTTON, when, false);
	}

	/*!	The device is gone. */
	void Cancel()
	{
		if (fDown)
			_Send(B_MOUSE_UP, 0, system_time(), true);
		fDown = false;
	}

private:
	void _Send(uint32 what, int32 buttons, bigtime_t when, bool canceled)
	{
		BMessage* message = new(std::nothrow) BMessage(what);
		if (message == NULL)
			return;
		message->AddInt64("when", when);
		message->AddInt32("buttons", buttons);
		message->AddFloat("x", fX);
		message->AddFloat("y", fY);
		if (what == B_MOUSE_DOWN) {
			message->AddInt32("clicks", 1);
			message->AddInt64(R5_TOUCH_CLICK_SPEED_FIELD, fClickSpeed);
		}
		message->AddInt32("be:device_subtype", B_TABLET_POINTING_DEVICE);
		message->AddInt32(R5_TOUCH_FIELD, fID);
		if (canceled)
			message->AddBool(R5_TOUCH_CANCELED_FIELD, true);
		r5_add_digitizer_fields(message, fInfo);
		if (fDevice.EnqueueMessage(message) != B_OK)
			delete message;
	}

	BInputServerDevice&	fDevice;
	r5_digitizer_info	fInfo;
	int32				fID;
	bigtime_t			fClickSpeed;
	bool				fDown;
	float				fX;
	float				fY;
};


#endif	// R5_TOUCH_EVENTS_H
