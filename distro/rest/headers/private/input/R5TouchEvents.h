/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Touch screens, from the device add-on through input_server and its touch
 * filter to app_server and back (docs/design/TOUCH.md, sections 1 and 2).
 *
 * A device add-on sends every frame of a touch screen: all fingers that are on
 * it. input_server puts them on the right screen, and the touch filter turns
 * them into a tap, a scroll, a secondary click, a drag or a pinch, or passes
 * them on to a view that asks for fingers. None of these fields is for
 * applications; what they get is in Input.h.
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
// string: the name of the device
#define R5_DIGITIZER_NAME_FIELD		"be:digitizer_name"

// A frame of a touch screen. One entry for each finger that is on it:
//	"id"		int32	the same as long as it is down
//	"x", "y"	float	0 to 1 over the screen; input_server makes "where" of it
//	"palm"		bool	the device does not trust it to be a finger
#define B_R5_TOUCH_FRAME			'R5tf'

// A pen of a display came near or went away.
//	"near"		bool
#define B_R5_PEN_NEAR				'R5pn'

// int32: from fingers on a touch screen, and which touch screen
#define R5_TOUCH_FIELD				"be:touch_device"
// bool, with a frame: the fingers were not lifted, their device is gone or its
// screen is off
#define R5_TOUCH_CANCELED_FIELD		"be:touch_canceled"

// int64: the double click speed, which the filter counts taps with
#define R5_TOUCH_CLICK_SPEED_FIELD	"be:touch_click_speed"

// float, added by input_server for the touch filter: how many units of the
// screen are a millimeter on the glass, when the size is known
#define R5_TOUCH_UNITS_FIELD		"be:touch_units_per_mm"

// int64 and bool, added by input_server too: how long is press and hold, and
// whether a circle is shown (touchscreen_settings.h)
#define R5_TOUCH_HOLD_FIELD			"be:touch_hold_time"
#define R5_TOUCH_CIRCLE_FIELD		"be:touch_circle"


// #pragma mark - touch filter to app_server


// Where the finger is: for the circle around it, and to ask what is under it.
//	"where"		point	like that of a pointer message
//	"state"		int32	r5_touch_state
//	"serial"	int32	the same for one touch, from R5_TOUCH_DOWN on
//	"circle"	bool	false when the person does not want the circle
#define B_R5_TOUCH_POINTER			'R5tp'

enum r5_touch_state {
	R5_TOUCH_DOWN	= 1,
		// app_server answers with B_R5_TOUCH_TARGET
	R5_TOUCH_MOVED	= 2,
	R5_TOUCH_HELD	= 3,
		// long enough for the secondary click or a drag
	R5_TOUCH_UP		= 4
};

// The filter also sends B_PINCH_CHANGED and B_TOUCH_CHANGED (Input.h), with
// "where" in place of the points an application gets. They go to the view
// that was under the finger at the last R5_TOUCH_DOWN.


// #pragma mark - app_server to the touch filter


// The answer, posted to input_server's admin port, which takes it only from
// app_server and puts it among the events for the filter.
//	"serial"	int32	of the question
//	"target"	int32	r5_touch_target
#define B_R5_TOUCH_TARGET			'R5tt'

enum r5_touch_target {
	R5_TOUCH_CONTENT	= 0,
		// a moving finger scrolls
	// and any of these
	R5_TOUCH_DRAGS		= 1,
		// a window tab or edge, or a view with B_TOUCH_DRAGS: the finger is
		// the mouse with its button held, from the start
	R5_TOUCH_PINCHES	= 2,
		// a view with B_PINCH_EVENTS
	R5_TOUCH_RAW		= 4
		// a view with B_TOUCH_EVENTS: it gets the fingers themselves
};


// #pragma mark -


/*!	Which digitizer a pointer message is from. */
struct r5_digitizer_info {
	bool	onDisplay;
	bool	builtIn;
	float	width;
	float	height;
		// in millimeters, 0 when not known
	const char* name;
};


inline void
r5_add_digitizer_fields(BMessage* message, const r5_digitizer_info& info)
{
	if (!info.onDisplay)
		return;
	message->AddBool(R5_DIGITIZER_FIELD, true);
	if (info.builtIn)
		message->AddBool(R5_DIGITIZER_BUILT_IN_FIELD, true);
	if (info.name != NULL)
		message->AddString(R5_DIGITIZER_NAME_FIELD, info.name);
	if (info.width > 0 && info.height > 0) {
		message->AddPoint(R5_DIGITIZER_SIZE_FIELD,
			BPoint(info.width, info.height));
	}
}


struct r5_touch_contact {
	int32	id;
	float	x;
	float	y;
		// 0 to 1 over the screen
	bool	palm;
};


/*!	Sends the frames of a touch screen for a device add-on, and an empty one at
	the end.
*/
class R5TouchReporter {
public:
	static const int32 kMaxContacts = 10;

	R5TouchReporter(BInputServerDevice& device)
		:
		fDevice(device),
		fInfo(),
		fClickSpeed(500000),
		fCount(0)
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

	/*!	One frame. Fingers that rest are no news. */
	void Report(const r5_touch_contact* contacts, int32 count, bigtime_t when)
	{
		count = min_c(count, kMaxContacts);
		bool changed = count != fCount;
		for (int32 i = 0; i < count; i++) {
			const r5_touch_contact& a = contacts[i];
			const r5_touch_contact& b = fContacts[i];
			changed = changed || a.id != b.id || a.x != b.x || a.y != b.y
				|| a.palm != b.palm;
			fContacts[i] = a;
		}
		fCount = count;
		if (changed)
			_Send(when, false);
	}

	/*!	The device is gone. */
	void Cancel()
	{
		if (fCount == 0)
			return;
		fCount = 0;
		_Send(system_time(), true);
	}

private:
	void _Send(bigtime_t when, bool canceled)
	{
		BMessage* message = new(std::nothrow) BMessage(B_R5_TOUCH_FRAME);
		if (message == NULL)
			return;
		message->AddInt64("when", when);
		for (int32 i = 0; i < fCount; i++) {
			message->AddInt32("id", fContacts[i].id);
			message->AddFloat("x", fContacts[i].x);
			message->AddFloat("y", fContacts[i].y);
			message->AddBool("palm", fContacts[i].palm);
		}
		message->AddInt64(R5_TOUCH_CLICK_SPEED_FIELD, fClickSpeed);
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
	r5_touch_contact	fContacts[kMaxContacts];
	int32				fCount;
};


#endif	// R5_TOUCH_EVENTS_H
