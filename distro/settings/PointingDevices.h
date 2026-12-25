/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the Mouse and Touchpad pages share (#5670): which pointing devices
 * are mice and which are touchpads, the wheel of a mouse, and the pointer
 * size. Built into settings_mouse, settings_touchpad and
 * settings_touchscreen.
 */
#ifndef R5_SETTINGS_POINTING_DEVICES_H
#define R5_SETTINGS_POINTING_DEVICES_H


#include <Point.h>
#include <String.h>
#include <StringList.h>
#include <SupportDefs.h>

#include <vector>


enum pointing_kind {
	kPointingMouse,
	kPointingTouchpad
};

// A touch screen, or the pen of a display.
struct r5_digitizer {
	BString		name;
	bool		pen;
	bool		builtIn;
	BPoint		size;
		// in millimeters, 0 when not known
};


// The running pointing devices of one kind, by name, in input_server's
// order. A touchpad is a device that says so (the mouse add-on answers
// B_R5_GET_POINTING_DEVICE_SUBTYPE from MS_IS_TOUCHPAD); every other
// pointing device is not one. The Mouse page lists those, a tablet included,
// as Haiku's Input did, but not a touch screen or the pen of a display: those
// are on the Touch screen page.
status_t	r5_list_pointing_devices(pointing_kind kind, BStringList& names);

// The touch screens and the pens of displays, in input_server's order.
status_t	r5_list_digitizers(std::vector<r5_digitizer>& digitizers);

// The wheel of one mouse (IS_R5_GET_MOUSE_WHEEL): percent of a step, and
// natural scrolling.
status_t	r5_get_mouse_wheel(const char* name, int32& speed, bool& reverse);
status_t	r5_set_mouse_wheel(const char* name, int32 speed, bool reverse);

// The pointer size of the person, 1.0 to 2.0 (~/config/settings/
// r5_cursor_scale, the file Input's slider writes and app_server reads).
// Writing it tells app_server, which shows the new size at once.
float		r5_read_pointer_scale();
status_t	r5_write_pointer_scale(float scale);


#endif	// R5_SETTINGS_POINTING_DEVICES_H
