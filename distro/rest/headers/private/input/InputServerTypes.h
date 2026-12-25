/*
 * Copyright 2001-2005, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#ifndef INPUT_SERVER_TYPES_H
#define INPUT_SERVER_TYPES_H


#define IS_GET_MOUSE_TYPE				'Igmt'
#define IS_SET_MOUSE_TYPE 				'Ismt'
#define IS_GET_MOUSE_ACCELERATION 		'Igma'
#define IS_SET_MOUSE_ACCELERATION 		'Isma'
#define IS_GET_KEY_REPEAT_DELAY 		'Igrd'
#define IS_SET_KEY_REPEAT_DELAY 		'Isrd'
#define IS_GET_KEY_INFO 				'Igki'
#define IS_GET_MODIFIERS 				'Igmd'
#define IS_GET_MODIFIER_KEY			'Igmk'
#define IS_SET_MODIFIER_KEY 			'Ismk'
#define IS_SET_KEYBOARD_LOCKS 			'Iskl'
#define IS_GET_MOUSE_SPEED 				'Igms'
#define IS_SET_MOUSE_SPEED 				'Isms'
#define IS_SET_MOUSE_POSITION 			'Ismp'
#define IS_GET_MOUSE_MAP 				'Igmm'
#define IS_SET_MOUSE_MAP 				'Ismm'
#define IS_GET_KEYBOARD_ID 				'Igid'
#define IS_SET_KEYBOARD_ID 				'Isid'
#define IS_GET_CLICK_SPEED 				'Igcs'
#define IS_SET_CLICK_SPEED 				'Iscs'
#define IS_GET_KEY_REPEAT_RATE 			'Igrr'
#define IS_SET_KEY_REPEAT_RATE 			'Isrr'
#define IS_GET_KEY_MAP					'Igkm'
#define IS_RESTORE_KEY_MAP				'Iskm'
#define IS_FOCUS_IM_AWARE_VIEW 			'Ifim'
#define IS_UNFOCUS_IM_AWARE_VIEW 		'Iuim'

#define IS_FIND_DEVICES					'Ifdv'
#define IS_WATCH_DEVICES				'Iwdv'
#define IS_NOTIFY_DEVICE				'Intf'
#define IS_IS_DEVICE_RUNNING			'Idvr'
#define IS_START_DEVICE					'Istd'
#define IS_STOP_DEVICE					'Ispd'
#define IS_CONTROL_DEVICES				'Icnd'
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#define IS_RETRY_UNSTARTED_DEVICES		'Irud'
#define IS_R5_SET_POINTER_GUARD			'Irpg'
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Admin port (r5_admin_send()). Login (uid 0) names the person on screen,
// 0 for Sign in and the lock: "uid" int32. "keymap_uid" int32: whose keymap
// and touchpad settings apply (the person on screen, the locked person on the
// lock, 0 for Sign in's own); without it, "uid".
#define IS_R5_SET_INPUT_METHOD_UID		'Irmu'
// A person's input agent (input_agent, docs/MULTIUSER.md) registers its
// "messenger"; input_server keeps one per uid, named by the kernel. The
// message also carries that person's shortcuts as plain data, never an
// archived object: "serial" int32, and for each shortcut a "key" int32 and a
// "modifiers" B_RAW_TYPE table of kShortcutModifierTableSize bytes, one bit
// for each modifier state (r5_shortcut_modifier_index()).
#define IS_R5_REGISTER_INPUT_AGENT		'Irml'
// The input agent of the person on screen gives back the events its
// shortcut made: "event" BMessage, at most kMaxInjectedEvents.
#define IS_R5_INJECT_INPUT_EVENTS		'Irie'
// Sent to the input agent of the person on screen to start their screen
// saver (/boot/system/bin/screen_blanker, as that person), with the token.
// The agent's registration carries the person's screen saver settings:
// "saver_flags" int32, "saver_blank_time" int64, "saver_blank_corner" and
// "saver_never_corner" int32.
#define IS_R5_START_SCREEN_SAVER		'Irss'
// From the power service (uid 0, admin port): the accounts that hold the
// screen on, an int32 "uid" for each (none: nobody holds). The screen saver
// filter waits while the person on screen is one of them
// (docs/design/KEEP-SCREEN-ON.md).
#define IS_R5_SET_SCREEN_SAVER_HOLD		'Irsh'
// Sent to the input agent of the person on screen when a key event matches
// one of their shortcuts: the event, plus "be:r5_shortcut" int32 (the index),
// "be:r5_serial" int32, and the pointer as "be:r5_where" and
// "be:r5_buttons".
#define kShortcutIndexField				"be:r5_shortcut"
#define kShortcutSerialField			"be:r5_serial"
#define kShortcutWhereField				"be:r5_where"
#define kShortcutButtonsField			"be:r5_buttons"
// Set by input_server on the events an agent gave back, so they are not
// matched against the shortcuts again; removed before they are sent on.
#define kShortcutInjectedField			"be:r5_injected"
// The agent's own random "token" (B_RAW_TYPE, kAgentTokenSize bytes), sent
// with its registration over the admin port. input_server puts it in every
// message it sends to the agent, so the agent can tell them from a message
// another program wrote to its port.
#define kAgentTokenField				"be:r5_token"
#define kAgentTokenSize					32

#define kMaxShortcuts					96
	// 96 tables of 512 bytes fit in one admin request (64 KiB).
#define kMaxInjectedEvents				64
// 12 modifier states: four left keys, four right keys, caps, scroll and num
// lock, and the menu key.
#define kShortcutModifierStates			4096
#define kShortcutModifierTableSize		(kShortcutModifierStates / 8)
// Review A follow-up (9 Dec 2026): input_server puts kRealEventIdSize random
// bytes in this field of every B_KEY_DOWN, B_UNMAPPED_KEY_DOWN and
// B_MOUSE_DOWN that a device made (never in one an input agent gave back),
// and keeps the last kMaxRealEvents of them with their fields
// (r5_real_event_copy_fields()). A window of a uid 0 program asks on the
// admin port whether a message is one of them (IS_R5_CHECK_INPUT_EVENT,
// r5_admin_event_is_real()): "event" BMessage, those fields and the id. The
// answer's "status" is B_OK only for an event of the last kRealEventMaxAge
// microseconds whose fields are all the same. The id is new for every event,
// so a program learns only the ids of the events it was sent itself.
#define kRealEventField					"be:r5_event"
#define kRealEventIdSize				16
#define kMaxRealEvents					64
#define kRealEventMaxAge				3000000LL
#define IS_R5_CHECK_INPUT_EVENT			'Irce'
// From a program of the person on screen: "record" bool. While it records a
// key combination (the Keyboard shortcuts page of Settings), no shortcut
// runs, so that it can also be given one that is already in use (#5659). It
// ends with "record" false, when the program ends, when someone else comes on
// screen, or after kRecordKeysTimeout microseconds.
#define IS_R5_RECORD_KEYS				'Irrk'
#define kRecordKeysTimeout				60000000LL

#ifdef __cplusplus
#include <InterfaceDefs.h>
#include <Message.h>
#include <string.h>


/*!	The fields of an event that a window acts on, and that must be the same
	as in the event input_server sent: for a key the key, the modifiers, the
	characters and the time; for a click the buttons and the time. Only the
	first value of each field counts (FindData() index 0), as for the window.
	The id (kRealEventField) is copied too. \a to gets the "what" of \a from.
*/
static inline void
r5_real_event_copy_fields(const BMessage& from, BMessage& to)
{
	static const struct {
		const char*	name;
		type_code	type;
		bool		key;
		bool		mouse;
	} kFields[] = {
		{ kRealEventField, B_RAW_TYPE, true, true },
		{ "when", B_INT64_TYPE, true, true },
		{ "key", B_INT32_TYPE, true, false },
		{ "modifiers", B_INT32_TYPE, true, false },
		{ "raw_char", B_INT32_TYPE, true, false },
		{ "byte", B_INT8_TYPE, true, false },
		{ "bytes", B_STRING_TYPE, true, false },
		{ "buttons", B_INT32_TYPE, false, true }
	};
	to.MakeEmpty();
	to.what = from.what;
	bool mouse = from.what == B_MOUSE_DOWN;
	for (size_t i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++) {
		if (mouse ? !kFields[i].mouse : !kFields[i].key)
			continue;
		const void* data = NULL;
		ssize_t size = 0;
		if (from.FindData(kFields[i].name, kFields[i].type, 0, &data, &size)
				== B_OK && data != NULL && size >= 0) {
			to.AddData(kFields[i].name, kFields[i].type, data, size);
		}
	}
}


//!	True when the copies \a a and \a b (r5_real_event_copy_fields()) match.
static inline bool
r5_real_event_fields_equal(const BMessage& a, const BMessage& b)
{
	if (a.what != b.what || a.CountNames(B_ANY_TYPE)
			!= b.CountNames(B_ANY_TYPE)) {
		return false;
	}
	char* name;
	type_code type;
	for (int32 i = 0; a.GetInfo(B_ANY_TYPE, i, &name, &type) == B_OK; i++) {
		const void* dataA = NULL;
		const void* dataB = NULL;
		ssize_t sizeA = 0;
		ssize_t sizeB = 0;
		if (a.FindData(name, type, 0, &dataA, &sizeA) != B_OK
			|| b.FindData(name, type, 0, &dataB, &sizeB) != B_OK
			|| sizeA != sizeB || memcmp(dataA, dataB, sizeA) != 0) {
			return false;
		}
	}
	return true;
}

/*!	The modifier state of \a modifiers as an index into a shortcut's table.
	The generic bits (B_SHIFT_KEY, ...) follow from the left and right keys;
	a generic bit without a side counts as the left key.
*/
static inline uint32
r5_shortcut_modifier_index(uint32 modifiers)
{
	static const uint32 kSides[4][3] = {
		{ B_SHIFT_KEY, B_LEFT_SHIFT_KEY, B_RIGHT_SHIFT_KEY },
		{ B_COMMAND_KEY, B_LEFT_COMMAND_KEY, B_RIGHT_COMMAND_KEY },
		{ B_CONTROL_KEY, B_LEFT_CONTROL_KEY, B_RIGHT_CONTROL_KEY },
		{ B_OPTION_KEY, B_LEFT_OPTION_KEY, B_RIGHT_OPTION_KEY }
	};
	uint32 index = 0;
	for (int i = 0; i < 4; i++) {
		bool left = (modifiers & kSides[i][1]) != 0;
		bool right = (modifiers & kSides[i][2]) != 0;
		if ((modifiers & kSides[i][0]) != 0 && !left && !right)
			left = true;
		if (left)
			index |= 1 << i;
		if (right)
			index |= 1 << (4 + i);
	}
	if ((modifiers & B_CAPS_LOCK) != 0)
		index |= 1 << 8;
	if ((modifiers & B_SCROLL_LOCK) != 0)
		index |= 1 << 9;
	if ((modifiers & B_NUM_LOCK) != 0)
		index |= 1 << 10;
	if ((modifiers & B_MENU_KEY) != 0)
		index |= 1 << 11;
	return index;
}


//!	The modifiers word for a table index (the inverse of the call above).
static inline uint32
r5_shortcut_modifiers_for_index(uint32 index)
{
	static const uint32 kSides[4][3] = {
		{ B_SHIFT_KEY, B_LEFT_SHIFT_KEY, B_RIGHT_SHIFT_KEY },
		{ B_COMMAND_KEY, B_LEFT_COMMAND_KEY, B_RIGHT_COMMAND_KEY },
		{ B_CONTROL_KEY, B_LEFT_CONTROL_KEY, B_RIGHT_CONTROL_KEY },
		{ B_OPTION_KEY, B_LEFT_OPTION_KEY, B_RIGHT_OPTION_KEY }
	};
	uint32 modifiers = 0;
	for (int i = 0; i < 4; i++) {
		if ((index & (1 << i)) != 0)
			modifiers |= kSides[i][0] | kSides[i][1];
		if ((index & (1 << (4 + i))) != 0)
			modifiers |= kSides[i][0] | kSides[i][2];
	}
	if ((index & (1 << 8)) != 0)
		modifiers |= B_CAPS_LOCK;
	if ((index & (1 << 9)) != 0)
		modifiers |= B_SCROLL_LOCK;
	if ((index & (1 << 10)) != 0)
		modifiers |= B_NUM_LOCK;
	if ((index & (1 << 11)) != 0)
		modifiers |= B_MENU_KEY;
	return modifiers;
}
#endif
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The wheel of one mouse (#5670, the Mouse page of Settings): how far one
// step scrolls and which way. "mouse_name" string as for IS_GET_MOUSE_SPEED
// (none: every running mouse for a change, the first one for a question),
// "r5:wheel_speed" int32 in percent (kR5WheelSpeedMin to kR5WheelSpeedMax,
// 100 is Haiku's one step) and "r5:wheel_reverse" bool (natural scrolling:
// the content follows the wheel). Kept per mouse in Mouse_settings next to
// Haiku's values; a file without them gives the defaults. A touchpad has
// its own (touchpad_settings) and ignores these.
#define IS_R5_GET_MOUSE_WHEEL			'Irgw'
#define IS_R5_SET_MOUSE_WHEEL			'Irsw'
#define kR5WheelSpeedMin				25
#define kR5WheelSpeedMax				400
#define kR5DefaultWheelSpeed			100
#define kR5DefaultWheelReverse			false
// The settings of touch screens and their pens (touchscreen_settings.h), from
// the Touch screen page of Settings: "settings" message. They hold for the
// person on screen; input_server does not write them.
#define IS_R5_SET_TOUCHSCREEN_SETTINGS	'Irts'
// BInputDevice::Control() codes the pointing device add-ons answer. The first
// fills the message with "be:device_subtype" (int32,
// input_pointing_device_subtype of Input.h): B_TOUCHPAD_POINTING_DEVICE for a
// device that answers MS_IS_TOUCHPAD, else B_MOUSE_POINTING_DEVICE. A tablet,
// a pen and a touch screen say B_TABLET_POINTING_DEVICE; a touch screen adds
// "be:touch_screen" (bool), and one that is part of a display the fields of
// r5_add_digitizer_fields(). Any other device leaves the message empty. The
// second tells a mouse that its wheel settings changed; only input_server
// sends it.
#define B_R5_GET_POINTING_DEVICE_SUBTYPE	'R5ps'
#define B_R5_MOUSE_WHEEL_CHANGED			'R5mw'
// SPDX-SnippetEnd
#define SYSTEM_SHUTTING_DOWN			'SSDn'

#define IS_SAVE_SETTINGS			'Isst'
#define IS_SAVE_KEYMAP				'Iskp'

// app_server communication
#define IS_ACQUIRE_INPUT				'Iaqi'
#define IS_RELEASE_INPUT				'Irli'

// Method Replicant
#define IS_SET_METHOD					'MRsm'
#define IS_METHOD_REGISTER				'MRmr'
#define IS_UPDATE_NAME					'MRun'
#define IS_UPDATE_ICON					'MRui'
#define IS_UPDATE_MENU					'MRum'
#define IS_UPDATE_METHOD				'MRu!'
#define IS_ADD_METHOD					'MRa!'
#define IS_REMOVE_METHOD				'MRr!'

// Change screen resolution
#define IS_SCREEN_BOUNDS_UPDATED		'_FMM'
	// R5 compatible definition

#endif	/* INPUT_SERVER_TYPES_H */
