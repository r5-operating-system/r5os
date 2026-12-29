/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The settings of touch screens and their pens (docs/design/TOUCH.md,
 * section 9). The Touch screen page of Settings writes them to
 * TOUCHSCREEN_SETTINGS_FILE of the person and sends them to input_server
 * (IS_R5_SET_TOUCHSCREEN_SETTINGS), which reads that file when another person
 * comes on screen.
 */
#ifndef TOUCHSCREEN_SETTINGS_H
#define TOUCHSCREEN_SETTINGS_H


#include <math.h>
#include <string.h>

#include <InterfaceDefs.h>
#include <Message.h>
#include <OS.h>
#include <Point.h>


#define TOUCHSCREEN_SETTINGS_FILE	"Touchscreen_settings"

// milliseconds
const int32 kMinTouchHoldTime = 250;
const int32 kMaxTouchHoldTime = 800;
const int32 kDefaultTouchHoldTime = 500;


/*!	The screen a person chose for a touch screen. It is known by its name and
	size: the name counts the devices in the order they were plugged in.
*/
struct r5_touchscreen_choice {
	char	device[B_OS_NAME_LENGTH];
	BPoint	size;
		// in millimeters, 0 when not known
	char	key[64];
		// r5_monitor_key() of the screen; "" to find it by itself, for one of
		// two touch screens of the same size
	char	screen[128];
		// its name, to show while it is not connected
};


struct r5_touchscreen_settings {
	static const int32 kMaxChoices = 8;

	bool	enabled;
	int32	holdTime;
	bool	showCircle;
	bool	penIgnoresFingers;
	int32	penButton;
		// a mouse button, for the button on the pen

	r5_touchscreen_choice choices[kMaxChoices];
	int32	choiceCount;

	r5_touchscreen_settings()
		:
		enabled(true),
		holdTime(kDefaultTouchHoldTime),
		showCircle(true),
		penIgnoresFingers(true),
		penButton(B_SECONDARY_MOUSE_BUTTON),
		choices(),
		choiceCount(0)
	{
	}
};


/*!	A monitor gives its size in whole centimeters or millimeters, and the
	glass is a little larger or smaller than the picture.
*/
inline bool
r5_touch_same_size(BPoint screen, BPoint glass)
{
	const float kPlay = 0.06f;
	return screen.x > 0 && screen.y > 0 && glass.x > 0 && glass.y > 0
		&& fabsf(screen.x - glass.x) <= max_c(10.0f, glass.x * kPlay)
		&& fabsf(screen.y - glass.y) <= max_c(10.0f, glass.y * kPlay);
}


/*!	The index of the choice for a touch screen or its pen, or -1: first the one
	with its name, then the one of its size. The pen has a name of its own, and
	a touch screen can get another one when it is plugged in again. Two of the
	same size are told apart by their names alone.
*/
inline int32
r5_find_touch_choice(const r5_touchscreen_settings& settings,
	const char* device, BPoint size)
{
	int32 found = -1;
	for (int32 i = 0; i < settings.choiceCount; i++) {
		const r5_touchscreen_choice& choice = settings.choices[i];
		bool sized = size.x > 0 && choice.size.x > 0;
		bool sameSize = r5_touch_same_size(choice.size, size);
		if (device != NULL && strcmp(choice.device, device) == 0
			&& (sameSize || !sized))
			return i;
		if (!sameSize)
			continue;
		if (found >= 0
			&& strcmp(settings.choices[found].key, choice.key) != 0)
			found = -2;
		else if (found == -1)
			found = i;
	}
	return found < 0 ? -1 : found;
}


inline void
r5_copy_touch_string(char* to, const char* from, size_t size)
{
	strncpy(to, from, size - 1);
	to[size - 1] = '\0';
}


/*!	Chooses the screen with \a key for a touch screen, or with "" that R5
	finds it. "connected" are the names of the touch screens that are there:
	one of the same size that is not had this one's name before.
*/
inline void
r5_set_touch_choice(r5_touchscreen_settings& settings, const char* device,
	BPoint size, const char* key, const char* screen,
	const char* const* connected, int32 connectedCount)
{
	int32 left = 0;
	for (int32 i = 0; i < settings.choiceCount; i++) {
		const r5_touchscreen_choice& choice = settings.choices[i];
		bool there = false;
		for (int32 j = 0; j < connectedCount; j++)
			there = there || strcmp(connected[j], choice.device) == 0;
		bool same = strcmp(choice.device, device) == 0;
		if (same || (!there && r5_touch_same_size(choice.size, size)))
			continue;
		settings.choices[left++] = choice;
	}
	settings.choiceCount = left;

	if (key[0] == '\0' && r5_find_touch_choice(settings, device, size) < 0)
		return;
	if (settings.choiceCount == settings.kMaxChoices) {
		// the oldest one
		settings.choiceCount--;
		for (int32 i = 0; i < settings.choiceCount; i++)
			settings.choices[i] = settings.choices[i + 1];
	}
	r5_touchscreen_choice& choice = settings.choices[settings.choiceCount++];
	r5_copy_touch_string(choice.device, device, sizeof(choice.device));
	r5_copy_touch_string(choice.key, key, sizeof(choice.key));
	r5_copy_touch_string(choice.screen, screen, sizeof(choice.screen));
	choice.size = size;
}


/*!	What is missing keeps its default, and what cannot be is not taken. */
inline void
r5_read_touchscreen_settings(const BMessage& message,
	r5_touchscreen_settings& settings)
{
	settings = r5_touchscreen_settings();
	settings.enabled = message.GetBool("enabled", settings.enabled);
	settings.showCircle = message.GetBool("show_circle",
		settings.showCircle);
	settings.penIgnoresFingers = message.GetBool("pen_ignores_fingers",
		settings.penIgnoresFingers);
	int32 hold = message.GetInt32("hold_time", settings.holdTime);
	settings.holdTime = min_c(max_c(hold, kMinTouchHoldTime),
		kMaxTouchHoldTime);
	int32 button = message.GetInt32("pen_button", settings.penButton);
	if (button > 0 && button < (1 << B_MAX_MOUSE_BUTTONS)
		&& (button & (button - 1)) == 0)
		settings.penButton = button;

	const char* device;
	const char* key;
	for (int32 i = 0; settings.choiceCount < settings.kMaxChoices
			&& message.FindString("screen:device", i, &device) == B_OK
			&& message.FindString("screen:key", i, &key) == B_OK; i++) {
		if (device[0] == '\0')
			continue;
		r5_touchscreen_choice& choice
			= settings.choices[settings.choiceCount++];
		r5_copy_touch_string(choice.device, device, sizeof(choice.device));
		r5_copy_touch_string(choice.key, key, sizeof(choice.key));
		const char* screen = "";
		message.FindString("screen:name", i, &screen);
		r5_copy_touch_string(choice.screen, screen, sizeof(choice.screen));
		choice.size = BPoint(0, 0);
		message.FindPoint("screen:size", i, &choice.size);
	}
}


inline void
r5_write_touchscreen_settings(const r5_touchscreen_settings& settings,
	BMessage& message)
{
	message.MakeEmpty();
	message.AddBool("enabled", settings.enabled);
	message.AddInt32("hold_time", settings.holdTime);
	message.AddBool("show_circle", settings.showCircle);
	message.AddBool("pen_ignores_fingers", settings.penIgnoresFingers);
	message.AddInt32("pen_button", settings.penButton);
	for (int32 i = 0; i < settings.choiceCount; i++) {
		const r5_touchscreen_choice& choice = settings.choices[i];
		message.AddString("screen:device", choice.device);
		message.AddPoint("screen:size", choice.size);
		message.AddString("screen:key", choice.key);
		message.AddString("screen:name", choice.screen);
	}
}


#endif	// TOUCHSCREEN_SETTINGS_H
