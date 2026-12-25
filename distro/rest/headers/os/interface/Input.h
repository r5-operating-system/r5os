/*
 * Copyright 2008, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 */
#ifndef _INPUT_H
#define _INPUT_H


#include <Messenger.h>


enum input_method_op {
	B_INPUT_METHOD_STARTED			= 0,
	B_INPUT_METHOD_STOPPED			= 1,
	B_INPUT_METHOD_CHANGED			= 2,
	B_INPUT_METHOD_LOCATION_REQUEST	= 3
};


enum input_device_type {
	B_POINTING_DEVICE	= 0,
	B_KEYBOARD_DEVICE	= 1,
	B_UNDEFINED_DEVICE	= 2
};


enum input_pointing_device_subtype {
	B_UNKNOWN_POINTING_DEVICE	= 0,
	B_MOUSE_POINTING_DEVICE		= 1,
	B_TOUCHPAD_POINTING_DEVICE	= 2,
	B_TABLET_POINTING_DEVICE	= 3
};


// "be:wheel_phase" of a B_MOUSE_WHEEL_CHANGED message from a touchpad or a
// touch screen. One from a touch screen also has "be:wheel_pixel_delta_x" and
// "be:wheel_pixel_delta_y", the distance to scroll in view coordinates, so
// that what is under the finger stays under it.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
enum input_wheel_phase {
	B_WHEEL_PHASE_NONE		= 0,
	B_WHEEL_PHASE_BEGAN		= 1,
	B_WHEEL_PHASE_CHANGED	= 2,
	B_WHEEL_PHASE_ENDED		= 3
};
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Messages for a view that asks for them with BView::SetEventMask():

// B_PINCH_EVENTS: two fingers on a touch screen or a touchpad that move apart
// or together.
//	"be:pinch_phase"	int32	input_wheel_phase
//	"be:pinch_scale"	float	how far apart they are now, 1 at the start
//	"be:view_where"		BPoint	the point between them, in the view
//	"be:device_subtype"	int32	input_pointing_device_subtype
#define B_PINCH_CHANGED		'_PNC'

// B_TOUCH_EVENTS: every finger on a touch screen, as long as one of those that
// came down in the view is there. The view gets no mouse messages and no
// scrolling for them. One entry in each field for a finger:
//	"be:touch_id"		int32	the same as long as the finger is down
//	"be:touch_phase"	int32	input_touch_phase
//	"be:touch_where"	BPoint	in the view, also when it is outside of it
#define B_TOUCH_CHANGED		'_TCH'

enum input_touch_phase {
	B_TOUCH_PHASE_BEGAN			= 1,
	B_TOUCH_PHASE_MOVED			= 2,
	B_TOUCH_PHASE_STATIONARY	= 3,
	B_TOUCH_PHASE_ENDED			= 4,
	B_TOUCH_PHASE_CANCELED		= 5
		// not lifted: it is a palm, or the pen came near. What it did does
		// not count.
};
// SPDX-SnippetEnd


enum input_device_notification {
	B_INPUT_DEVICE_ADDED	= 0x0001,
	B_INPUT_DEVICE_STARTED	= 0x0002,
	B_INPUT_DEVICE_STOPPED	= 0x0004,
	B_INPUT_DEVICE_REMOVED	= 0x0008
};


class BInputDevice;
class BList;

BInputDevice*	find_input_device(const char* name);
status_t		get_input_devices(BList* list);
status_t		watch_input_devices(BMessenger target, bool start);


class BInputDevice {
public:
								~BInputDevice();

			const char*			Name() const;
			input_device_type	Type() const;
			bool				IsRunning() const;

			status_t			Start();
			status_t			Stop();
			status_t			Control(uint32 code, BMessage* message);

	static	status_t			Start(input_device_type type);
	static	status_t			Stop(input_device_type type);
	static	status_t			Control(input_device_type type, uint32 code,
									BMessage* message);

private:
	friend BInputDevice* find_input_device(const char* name);
	friend status_t get_input_devices(BList* list);

								BInputDevice();
			void				_SetNameAndType(const char* name,
									input_device_type type);

			char*				fName;
			input_device_type	fType;
			uint32				_reserved[4];
};

#endif	// _INPUT_H
