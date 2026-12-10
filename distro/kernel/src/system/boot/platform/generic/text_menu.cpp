/*
 * Copyright 2004-2010, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2011, Rene Gollent, rene@gollent.com.
 * Distributed under the terms of the MIT License.
 */


#include <boot/platform.h>
#include <boot/menu.h>
#include <boot/platform/generic/text_console.h>
#include <boot/platform/generic/text_menu.h>

#include <string.h>
#include <system_revision.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: the layout and colours of the boot menu mockup
// (docs/design/installer-mockup/screens/n7-glass.png): the title at the
// left, no welcome, copyright or revision lines, the help line (B2) and the
// countdown (B3) under the list, the selected item on blue.
// SPDX-SnippetEnd

// position
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const int32 kFirstLine = 7;
static const int32 kTitleLine = kFirstLine - 3;
// SPDX-SnippetEnd
static const int32 kOffsetX = 10;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const int32 kHelpLines = 4;
	// the help line (B2) and the countdown, then two lines of item help
static const int32 kItemEndPercent = 57;
	// the selected item's bar ends at 57 % of the width, as in the mockup
// SPDX-SnippetEnd

// colors
static const console_color kBackgroundColor = BLACK;
static const console_color kTextColor = WHITE;
static const console_color kTitleColor = YELLOW;
static const console_color kTitleBackgroundColor = kBackgroundColor;
static const console_color kHelpTextColor = WHITE;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const console_color kHelpLineColor = DARK_GRAY;
static const console_color kCountdownColor = GRAY;
// SPDX-SnippetEnd

static const console_color kItemColor = GRAY;
static const console_color kSelectedItemColor = WHITE;
static const console_color kItemBackgroundColor = kBackgroundColor;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const console_color kSelectedItemBackgroundColor = BLUE;
// SPDX-SnippetEnd
static const console_color kDisabledColor = DARK_GRAY;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// B2 of docs/design/INSTALLER.md, section 14, word for word
static const char* const kHelpLine
	= "Use the arrow keys to choose, then press Enter.";

static MenuItem* sCountdownItem = NULL;
static int32 sCountdownSeconds = 0;
static text_menu_wait_for_key_hook sWaitForKey = NULL;
static bool sLeaveMenus = false;
static bool sCanShowEllipsis = false;
// SPDX-SnippetEnd

static const console_color kSliderColor = CYAN;
static const console_color kSliderBackgroundColor = DARK_GRAY;
static const console_color kArrowColor = GRAY;

static int32 sMenuOffset = 0;


static void run_menu(Menu* menu);


static int32
menu_height()
{
	return console_height() - kFirstLine - 1 - kHelpLines;
}


static void
print_spacing(int32 count)
{
	for (int32 i = 0; i < count; i++)
		putchar(' ');
}


static void
print_centered(int32 line, const char *text, bool resetPosition = true)
{
	console_set_cursor(console_width() / 2 - strlen(text) / 2, line);
	printf("%s", text);

	if (resetPosition) {
		console_set_cursor(0, 0);
			// this avoids unwanted line feeds
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: print_right() went with the revision line. Labels are UTF-8; these
// count columns instead of bytes and show "..." for U+2026 on a console that
// cannot draw it (the BIOS text screen, a firmware font without it).

static int32
prepare_text(const char* text, char* buffer, size_t bufferSize)
{
	size_t length = 0;
	int32 columns = 0;

	for (const uint8* c = (const uint8*)text;
			*c != '\0' && length + 4 < bufferSize; c++) {
		if (!sCanShowEllipsis && c[0] == 0xe2 && c[1] == 0x80
			&& c[2] == 0xa6) {
			memcpy(buffer + length, "...", 3);
			length += 3;
			columns += 3;
			c += 2;
			continue;
		}

		buffer[length++] = *c;
		if ((*c & 0xc0) != 0x80)
			columns++;
	}

	buffer[length] = '\0';
	return columns;
}


static int32
print_text(const char* text)
{
	char buffer[256];
	int32 columns = prepare_text(text, buffer, sizeof(buffer));
	printf("%s", buffer);
	return columns;
}


static int32
help_text_line()
{
	return console_height() - kHelpLines + 1;
}
// SPDX-SnippetEnd


static void
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
print_help_line(Menu* menu)
{
	int32 line = console_height() - kHelpLines;

	console_set_cursor(0, line);
	console_set_color(kHelpLineColor, kBackgroundColor);
	print_spacing(console_width() - 1);

	console_set_cursor(kOffsetX, line);
	print_text(kHelpLine);

	if (sCountdownItem != NULL && menu->Type() == MAIN_MENU) {
		// B3: "<default> starts in 5 seconds"
		char text[128];
		snprintf(text, sizeof(text), "%s starts in %d %s",
			sCountdownItem->Label(), (int)sCountdownSeconds,
			sCountdownSeconds == 1 ? "second" : "seconds");

		char buffer[256];
		int32 columns = prepare_text(text, buffer, sizeof(buffer));
		console_set_cursor(console_width() - kOffsetX - columns, line);
		console_set_color(kCountdownColor, kBackgroundColor);
		printf("%s", buffer);
	}

	console_set_cursor(0, 0);
		// this avoids unwanted line feeds
}


static void
stop_countdown(Menu* menu)
{
	if (sCountdownItem == NULL)
		return;

	sCountdownItem = NULL;
	sCountdownSeconds = 0;
	print_help_line(menu);
}
// SPDX-SnippetEnd


static void
print_item_at(int32 line, MenuItem *item, bool clearHelp = true)
{
	bool selected = item->IsSelected();

	line -= sMenuOffset;
	if (line < 0 || line >= menu_height())
		return;

	console_color background = selected
		? kSelectedItemBackgroundColor : kItemBackgroundColor;
	console_color foreground = selected
		? kSelectedItemColor : kItemColor;

	if (!item->IsEnabled())
		foreground = kDisabledColor;

	console_set_cursor(kOffsetX, line + kFirstLine);
	console_set_color(foreground, background);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: columns, not bytes (UTF-8 labels), and the bar of the mockup
	int32 length = 1;
	// SPDX-SnippetEnd

	if (item->Type() == MENU_ITEM_MARKABLE) {
		console_set_color(DARK_GRAY, background);
		printf(" [");
		console_set_color(foreground, background);
		printf("%c", item->IsMarked() ? 'x' : ' ');
		console_set_color(DARK_GRAY, background);
		printf("] ");
		console_set_color(foreground, background);

		length += 4;
	} else
		printf(" ");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	length += print_text(item->Label());

	// An item whose label ends in the ellipsis ("previous state…") opens a
	// page of its own, as in the mockup (r0): no current choice after it.
	const char* label = item->Label();
	size_t labelLength = strlen(label);
	bool opensPage = labelLength >= 3
		&& strcmp(label + labelLength - 3, "\xe2\x80\xa6") == 0;

	if (item->Submenu() && item->Submenu()->Type() == CHOICE_MENU
		&& !opensPage) {
	// SPDX-SnippetEnd
		// show the current choice (if any)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		length += print_text(" (Current: ");
		// SPDX-SnippetEnd

		Menu *subMenu = item->Submenu();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const char *text = subMenu->ChoiceText() != NULL
			? subMenu->ChoiceText() : "None";

		console_set_color(selected ? GRAY : WHITE, background);

		length += print_text(text);
		// SPDX-SnippetEnd

		console_set_color(foreground, background);
		putchar(')');
		length++;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	print_spacing(console_width() * kItemEndPercent / 100 - kOffsetX
		- length);
	// SPDX-SnippetEnd

	if (!selected)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: the item help sits under the help line (B2)
	console_set_cursor(0, help_text_line());
	// SPDX-SnippetEnd
	console_set_color(kHelpTextColor, kBackgroundColor);

	if (clearHelp) {
		// clear help text area
		for (int32 i = 0; i < console_width() - 1; i++)
			putchar(' ');
		putchar('\n');
		for (int32 i = 0; i < console_width() - 1; i++)
			putchar(' ');

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		console_set_cursor(0, help_text_line());
		// SPDX-SnippetEnd
	}

	if (item->HelpText() != NULL) {
		// show help text at the bottom of the screen,
		// center it, and wrap it correctly

		const char *text = item->HelpText();
		int32 width = console_width() - 2 * kOffsetX;
		int32 length = strlen(text);

		if (length > width * 2)
			width += 2 * kOffsetX - 1;

		char* buffer = (char*)malloc(width + 1);
		if (buffer == NULL)
			return;
		buffer[width] = '\0';
			// make sure the buffer is always terminated

		int32 row = 0;

		for (int32 i = 0; i < length && row < 2; i++) {
			while (text[i] == ' ')
				i++;

			// copy as much bytes as possible
			int32 bytes = width;
			if (bytes > length - i)
				bytes = length - i;

			memcpy(buffer, text + i, bytes);
			buffer[bytes] = '\0';

			char *pos = strchr(buffer, '\n');
			if (pos != NULL)
				bytes = pos - buffer;
			else if (bytes < length - i) {
				// search for possible line breaks
				pos = strrchr(buffer, ' ');
				if (pos != NULL)
					bytes = pos - buffer;
				else {
					// no wrapping possible
				}
			}

			i += bytes;
			buffer[bytes] = '\0';
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			print_centered(help_text_line() + row, buffer);
			// SPDX-SnippetEnd
			row++;
		}

		free(buffer);
	}
}


static void
draw_menu(Menu *menu)
{
	console_set_color(kTextColor, kBackgroundColor);
	console_clear_screen();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: B1 of docs/design/INSTALLER.md, section 14: the title only, no
	// product name and no copyright line. The revision is in the syslog.
	// SPDX-SnippetEnd
	if (menu->Title()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		console_set_cursor(kOffsetX, kTitleLine);
		// SPDX-SnippetEnd
		console_set_color(kTitleColor, kTitleBackgroundColor);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		print_text(menu->Title());
	}

	print_help_line(menu);
		// SPDX-SnippetEnd

	MenuItemIterator iterator = menu->ItemIterator();
	MenuItem *item;
	int32 i = 0;

	while ((item = iterator.Next()) != NULL) {
		if (item->Type() == MENU_ITEM_SEPARATOR) {
			putchar('\n');
			i++;
			continue;
		}

		print_item_at(i++, item, false);
	}

	int32 height = menu_height();
	if (menu->CountItems() >= height) {
		int32 x = console_width() - kOffsetX;
		console_set_cursor(x, kFirstLine);
		console_set_color(kArrowColor, kBackgroundColor);
		putchar(30/*24*/);
		height--;

		int32 start = sMenuOffset * height / menu->CountItems();
		int32 end = (sMenuOffset + height) * height / menu->CountItems();

		for (i = 1; i < height; i++) {
			console_set_cursor(x, kFirstLine + i);
			if (i >= start && i <= end)
				console_set_color(WHITE, kSliderColor);
			else
				console_set_color(WHITE, kSliderBackgroundColor);

			putchar(' ');
		}

		console_set_cursor(x, kFirstLine + i);
		console_set_color(kArrowColor, kBackgroundColor);
		putchar(31/*25*/);
	}
}


static int32
first_selectable_item(Menu *menu)
{
	int32 index = -1;
	MenuItem *item;

	while ((item = menu->ItemAt(++index)) != NULL) {
		if (item->IsEnabled() && item->Type() != MENU_ITEM_SEPARATOR)
			break;
	}

	return index;
}


static int32
last_selectable_item(Menu *menu)
{
	int32 index = menu->CountItems();
	MenuItem *item;

	while ((item = menu->ItemAt(--index)) != NULL) {
		if (item->IsEnabled() && item->Type() != MENU_ITEM_SEPARATOR)
			break;
	}

	return index;
}


static bool
make_item_visible(Menu *menu, int32 selected)
{
	if (sMenuOffset > selected
		|| sMenuOffset + menu_height() <= selected) {
		if (sMenuOffset > selected)
			sMenuOffset = selected;
		else
			sMenuOffset = selected + 1 - menu_height();

		draw_menu(menu);
		return true;
	}

	return false;
}


static int32
select_previous_valid_item(Menu *menu, int32 selected)
{
	MenuItem *item;
	while ((item = menu->ItemAt(selected)) != NULL) {
		if (item->IsEnabled() && item->Type() != MENU_ITEM_SEPARATOR)
			break;

		selected--;
	}

	if (selected < 0)
		return first_selectable_item(menu);

	return selected;
}


static int32
select_next_valid_item(Menu *menu, int32 selected)
{
	MenuItem *item;
	while ((item = menu->ItemAt(selected)) != NULL) {
		if (item->IsEnabled() && item->Type() != MENU_ITEM_SEPARATOR)
			break;

		selected++;
	}

	if (selected >= menu->CountItems())
		return last_selectable_item(menu);

	return selected;
}


static bool
invoke_item(Menu* menu, MenuItem* item, int32& selected, char key)
{
	// leave the menu
	if (item->Submenu() != NULL && key == TEXT_CONSOLE_KEY_RETURN) {
		int32 offset = sMenuOffset;
		menu->Hide();

		run_menu(item->Submenu());
		if (item->Target() != NULL)
			(*item->Target())(menu, item);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: an item deeper down (Safe mode) asked to leave every menu
		if (sLeaveMenus) {
			if (menu->Type() == MAIN_MENU)
				sLeaveMenus = false;
			return true;
		}
		// SPDX-SnippetEnd

		// restore current menu
		sMenuOffset = offset;
		menu->FindSelected(&selected);
		menu->Show();
		draw_menu(menu);
	} else if (item->Type() == MENU_ITEM_MARKABLE) {
		// toggle state
		item->SetMarked(!item->IsMarked());
		print_item_at(selected, item);

		if (item->Target() != NULL)
			(*item->Target())(menu, item);
	} else if (key == TEXT_CONSOLE_KEY_RETURN) {
		// the space key does not exit the menu, only return does
		if (menu->Type() == CHOICE_MENU
			&& item->Type() != MENU_ITEM_NO_CHOICE
			&& item->Type() != MENU_ITEM_TITLE)
			item->SetMarked(true);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: in the main menu, a target that returns false keeps the menu
		// open: another operating system that could not be started.
		if (item->Target() != NULL && !(*item->Target())(menu, item)
			&& menu->Type() == MAIN_MENU) {
			draw_menu(menu);
			return false;
		}
		// SPDX-SnippetEnd
		return true;
	}

	return false;
}


static void
run_menu(Menu* menu)
{
	sMenuOffset = 0;
	menu->Entered();
	menu->Show();

	draw_menu(menu);

	// Get selected entry, or select the last one, if there is none
	int32 selected;
	MenuItem *item = menu->FindSelected(&selected);
	if (item == NULL) {
		selected = 0;
		item = menu->ItemAt(selected);
		if (item != NULL)
			item->Select(true);
	}

	make_item_visible(menu, selected);

	while (true) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: B3, the countdown to the default system; any key stops it
		int key;
		if (sCountdownItem != NULL && menu->Type() == MAIN_MENU) {
			key = sWaitForKey(1000000);
			if (key == TEXT_CONSOLE_NO_KEY) {
				if (--sCountdownSeconds > 0) {
					print_help_line(menu);
					continue;
				}

				// the time is up: start the default as if Return was pressed
				item = sCountdownItem;
				stop_countdown(menu);

				int32 index = menu->IndexOf(item);
				if (index < 0 || !item->IsEnabled())
					continue;

				selected = index;
				item->Select(true);
				make_item_visible(menu, selected);
				if (invoke_item(menu, item, selected,
						TEXT_CONSOLE_KEY_RETURN)) {
					break;
				}
				continue;
			}

			stop_countdown(menu);
		} else
			key = console_wait_for_key();
		// SPDX-SnippetEnd

		item = menu->ItemAt(selected);

		if (TEXT_CONSOLE_IS_CURSOR_KEY(key) || key == 'j' || key == 'J'
			|| key == 'k' || key == 'K') {
			if (item == NULL)
				continue;

			int32 oldSelected = selected;

			switch (key) {
				case TEXT_CONSOLE_KEY_UP:
				case 'k':
				case 'K':
					selected = select_previous_valid_item(menu, selected - 1);
					break;
				case TEXT_CONSOLE_KEY_DOWN:
				case 'j':
				case 'J':
					selected = select_next_valid_item(menu, selected + 1);
					break;
				case TEXT_CONSOLE_KEY_PAGE_UP:
				case TEXT_CONSOLE_KEY_LEFT:
					selected = select_previous_valid_item(menu,
						selected - menu_height() + 1);
					break;
				case TEXT_CONSOLE_KEY_PAGE_DOWN:
				case TEXT_CONSOLE_KEY_RIGHT:
					selected = select_next_valid_item(menu,
						selected + menu_height() - 1);
					break;
				case TEXT_CONSOLE_KEY_HOME:
					selected = first_selectable_item(menu);
					break;
				case TEXT_CONSOLE_KEY_END:
					selected = last_selectable_item(menu);
					break;
			}

			// check if selected has changed
			if (selected != oldSelected) {
				MenuItem *item = menu->ItemAt(selected);
				if (item != NULL)
					item->Select(true);

				make_item_visible(menu, selected);
				// make sure that the new selected entry is visible
				if (sMenuOffset > selected
					|| sMenuOffset + menu_height() <= selected) {
					if (sMenuOffset > selected)
						sMenuOffset = selected;
					else
						sMenuOffset = selected + 1 - menu_height();

					draw_menu(menu);
				}
			}
		} else if (key == TEXT_CONSOLE_KEY_RETURN
			|| key == TEXT_CONSOLE_KEY_SPACE) {
			if (item != NULL && invoke_item(menu, item, selected, key))
				break;
		} else if (key == '\t') {
			if (item == NULL)
				continue;

			int32 oldSelected = selected;

			// Use tab to cycle between items (on some platforms, arrow keys
			// are not available)
			selected = select_next_valid_item(menu, selected + 1);

			if (selected == oldSelected)
				selected = first_selectable_item(menu);

			// check if selected has changed
			if (selected != oldSelected) {
				MenuItem *item = menu->ItemAt(selected);
				if (item != NULL)
					item->Select(true);

				make_item_visible(menu, selected);
				// make sure that the new selected entry is visible
				if (sMenuOffset > selected
					|| sMenuOffset + menu_height() <= selected) {
					if (sMenuOffset > selected)
						sMenuOffset = selected;
					else
						sMenuOffset = selected + 1 - menu_height();

					draw_menu(menu);
				}
			}
		} else if (key == TEXT_CONSOLE_KEY_ESCAPE
			&& menu->Type() != MAIN_MENU) {
			// escape key was hit
			break;
		} else {
			// Shortcut processing
			shortcut_hook function = menu->FindShortcut(key);
			if (function != NULL)
				function(key);
			else {
				item = menu->FindItemByShortcut(key);
				if (item != NULL && invoke_item(menu, item, selected,
						TEXT_CONSOLE_KEY_RETURN)) {
					break;
				}
			}
		}
	}

	menu->Hide();
	menu->Exited();
}


//	#pragma mark -


void
platform_generic_update_text_menu_item(Menu *menu, MenuItem *item)
{
	if (menu->IsHidden())
		return;

	int32 index = menu->IndexOf(item);
	if (index == -1)
		return;

	print_item_at(index, item);
}


void
platform_generic_run_text_menu(Menu *menu)
{
//	platform_switch_to_text_mode();

	run_menu(menu);

//	platform_switch_to_logo();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (menu->Type() == MAIN_MENU) {
		sCountdownItem = NULL;
		sLeaveMenus = false;
	}
}


void
platform_generic_set_text_menu_countdown(MenuItem* item, int32 seconds,
	text_menu_wait_for_key_hook waitForKey)
{
	if (item == NULL || seconds <= 0 || waitForKey == NULL) {
		sCountdownItem = NULL;
		sCountdownSeconds = 0;
		return;
	}

	sCountdownItem = item;
	sCountdownSeconds = seconds;
	sWaitForKey = waitForKey;
}


void
platform_generic_leave_text_menus()
{
	sLeaveMenus = true;
}


void
platform_generic_set_text_menu_ellipsis(bool canShowEllipsis)
{
	sCanShowEllipsis = canShowEllipsis;
	// SPDX-SnippetEnd
}


size_t
platform_generic_get_user_input_text(Menu* menu, MenuItem* item, char* buffer,
	size_t bufferSize)
{
	size_t pos = 0;

	memset(buffer, 0, bufferSize);

	int32 promptLength = strlen(item->Label()) + 2;
	int32 line = menu->IndexOf(item) - sMenuOffset;
	if (line < 0 || line >= menu_height())
		return 0;

	line += kFirstLine;
	console_set_cursor(kOffsetX, line);
	int32 x = kOffsetX + 1;
	console_set_cursor(0, line);
	console_set_color(kSelectedItemColor, kSelectedItemBackgroundColor);
	print_spacing(console_width());
	console_set_color(kTextColor, kBackgroundColor);
	console_set_cursor(0, line);
	print_spacing(x);
	printf(item->Label());
	printf(": ");
	x += promptLength;
	console_set_color(kSelectedItemColor, kSelectedItemBackgroundColor);
	console_show_cursor();
	console_set_cursor(x, line);

	int32 scrollOffset = 0;
	bool doScroll = false;
	int key = 0;
	size_t dataLength = 0;
	while (true) {
		key = console_wait_for_key();
		if (key == TEXT_CONSOLE_KEY_RETURN || key == TEXT_CONSOLE_KEY_ESCAPE)
			break;
		else if (key >= TEXT_CONSOLE_CURSOR_KEYS_START
			&& key < TEXT_CONSOLE_CURSOR_KEYS_END)
		{
			switch (key)	{
				case TEXT_CONSOLE_KEY_LEFT:
					if (pos > 0)
						pos--;
					else if (scrollOffset > 0) {
						scrollOffset--;
						doScroll = true;
					}
					break;
				case TEXT_CONSOLE_KEY_RIGHT:
					if (pos < dataLength) {
						if (x + (int32)pos == console_width() - 1) {
							scrollOffset++;
							doScroll = true;
						} else
							pos++;
					}
					break;
				default:
					break;
			}
		} else if (key == TEXT_CONSOLE_KEY_BACKSPACE) {
			if (pos != 0 || scrollOffset > 0) {
				if (pos > 0)
					pos--;
				else if (scrollOffset > 0)
					scrollOffset--;
				dataLength--;
				int32 offset = pos + scrollOffset;
				memmove(buffer + offset, buffer + offset + 1, dataLength - offset);
				console_set_cursor(x + pos, line);
				putchar(' ');
				// if this was a mid-line backspace, the line will need to be redrawn
				if (pos + scrollOffset < dataLength)
					doScroll = true;
			}
			// only accept printable ascii characters
		} else if (key > 32 || key == TEXT_CONSOLE_KEY_SPACE) {
			if (pos < (bufferSize - 1)) {
				buffer[pos + scrollOffset] = key;
				if (x + (int32)pos < console_width() - 1) {
					putchar(key);
					pos++;
				} else {
					scrollOffset++;
					doScroll = true;
				}

				dataLength++;
			}
		}

		if (doScroll) {
			console_set_cursor(x, line);
			for (int32 i = x; i < console_width() - 1; i++)
				putchar(buffer[scrollOffset + i - x]);
			doScroll = false;
		}
		console_set_cursor(x + pos, line);
	}

	console_hide_cursor();
	draw_menu(menu);

	return key == TEXT_CONSOLE_KEY_RETURN ? pos : 0;
}
