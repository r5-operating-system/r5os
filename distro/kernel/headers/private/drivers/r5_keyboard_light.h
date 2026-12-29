/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_KEYBOARD_LIGHT_H
#define _R5_KEYBOARD_LIGHT_H


#include <SupportDefs.h>


/*!	The keyboard light of a laptop whose firmware changes it by itself (the
	ThinkPad's Fn+Space, HP's light key). A driver publishes
	power/keyboard_light/<driver>/<n>; a read() of an r5_keyboard_light
	returns the level at once the first time, then waits until the firmware
	changed it. Nothing writes the level: the firmware owns the light, the
	system only shows it (osd_server).
*/

#define R5_KEYBOARD_LIGHT_DIRECTORY	"/dev/power/keyboard_light"


/*!	The light in a microphone mute key that the firmware does not switch
	itself (the ThinkPad's). A driver publishes
	power/microphone_light/<driver>/<n>; a write() of an int32, 0 or 1,
	turns it off or on. osd_server writes it when it shows the microphone
	level, so the light follows the input mute.
*/

#define R5_MICROPHONE_LIGHT_DIRECTORY	"/dev/power/microphone_light"


typedef struct r5_keyboard_light {
	int32	level;		// 0 is off
	int32	maximum;	// the highest level, at least 1
} r5_keyboard_light;


#endif	// _R5_KEYBOARD_LIGHT_H
