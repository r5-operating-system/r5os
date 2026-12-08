/*
 * Copyright 2011, Rene Gollent <rene@gollent.com>.
 * Copyright 2005, Ingo Weinhold <bonefish@cs.tu-berlin.de>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */

#ifndef GENERIC_TEXT_MENU_H
#define GENERIC_TEXT_MENU_H

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <SupportDefs.h>
// SPDX-SnippetEnd

class Menu;
class MenuItem;

void platform_generic_update_text_menu_item(Menu* menu, MenuItem* item);
void platform_generic_run_text_menu(Menu* menu);
size_t platform_generic_get_user_input_text(Menu* menu, MenuItem* item,
	char* buffer, size_t bufferSize);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

// R5: the boot menu of docs/design/INSTALLER.md, section 14.

// Waits at most timeout microseconds for a key; returns TEXT_CONSOLE_NO_KEY
// when none was pressed.
typedef int (*text_menu_wait_for_key_hook)(bigtime_t timeout);

// The main menu counts down from the given seconds and then chooses the item
// as if Return had been pressed. Any key stops the countdown. Only a platform
// that can wait with a timeout calls this.
void platform_generic_set_text_menu_countdown(MenuItem* item, int32 seconds,
	text_menu_wait_for_key_hook waitForKey);

// Closes every open menu, as if Return had been pressed on the main menu's
// selected item. Used by "Safe mode", which starts at once.
void platform_generic_leave_text_menus();

// Tells whether the console can draw U+2026 (the ellipsis). Without it, the
// menu shows "..." in its place. The default is false.
void platform_generic_set_text_menu_ellipsis(bool canShowEllipsis);
// SPDX-SnippetEnd

#endif	/* GENERIC_TEXT_MENU_H */
