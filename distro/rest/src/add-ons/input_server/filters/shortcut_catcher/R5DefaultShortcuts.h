/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_DEFAULT_SHORTCUTS_H
#define R5_DEFAULT_SHORTCUTS_H


/*!	The keyboard shortcuts of a person who has no shortcuts_settings yet
	(docs/design/AIROS-G6-KEYS.md, "Shortcuts"). The keys are HID usages,
	(page << 16) | usage, as the keyboard drivers report them. One list: the
	input agent runs it while the file is missing, and the Keyboard shortcuts
	page of Settings (distro/settings/ShortcutsModule.cpp, #5658) shows it
	then and writes it with the first change, so a change does not take a
	key away. Defaults on that page puts back exactly this list.

	Haiku's Shortcuts preferences had the three volume keys; air/OS added
	the brightness keys, R5 the microphone key.
*/


#include <SupportDefs.h>
#include <usb/USB_hid.h>


struct r5_default_shortcut {
	const char*	command;
	uint32		key;
};


static const r5_default_shortcut kR5DefaultShortcuts[] = {
	{ "/bin/setvolume -t",
		(B_HID_USAGE_PAGE_CONSUMER << 16) | B_HID_UID_CON_MUTE },
	{ "/bin/setvolume -i",
		(B_HID_USAGE_PAGE_CONSUMER << 16) | B_HID_UID_CON_VOLUME_INCREMENT },
	{ "/bin/setvolume -d",
		(B_HID_USAGE_PAGE_CONSUMER << 16) | B_HID_UID_CON_VOLUME_DECREMENT },
	{ "/bin/screenmode -b +0.0625",
		(B_HID_USAGE_PAGE_CONSUMER << 16)
			| B_HID_UID_CON_DISPLAY_BRIGHTNESS_INCREMENT },
	{ "/bin/screenmode -b -0.0625",
		(B_HID_USAGE_PAGE_CONSUMER << 16)
			| B_HID_UID_CON_DISPLAY_BRIGHTNESS_DECREMENT },
	{ "/bin/setvolume -M",
		(B_HID_USAGE_PAGE_TELEPHONY << 16) | B_HID_UID_TEL_PHONE_MUTE },
};

static const int32 kR5DefaultShortcutCount
	= sizeof(kR5DefaultShortcuts) / sizeof(kR5DefaultShortcuts[0]);


#endif	// R5_DEFAULT_SHORTCUTS_H
