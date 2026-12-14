/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_SETUP_CHOICES_H
#define _R5_SETUP_CHOICES_H

/*!	Location, keyboard and language taken from Windows
	(docs/design/WINDOWS-SETUP.md, S10). R5 Setup for Windows cannot write
	the BMessages "Locale settings" and "Time settings", so it leaves the
	choices in R5_SETUP_CHOICES_PATH, a driver settings file. On the first
	start FirstBootPrompt (distro/rest/src/apps/firstbootprompt/
	BootPrompt.cpp, _ApplySetupChoices()) writes them with the Locale Kit
	and the Keymap code, as the installer's _CarrySettings() and _SetClock()
	do, and removes the file. RTC_time_settings is plain text, so R5 Setup
	writes it itself, before the first start reads it.

	Nothing here does I/O.
*/

#include <string>


// Relative to the root of the new volume; root's alone (0600).
#define R5_SETUP_CHOICES_PATH			"system/settings/r5-setup-choices"
// Root's settings (home layout, 9 Dec 2026), which Sign in reads.
#define R5_ROOT_SETTINGS_PATH			"system/var/root/config/settings"
// The installer's _SetClock(): local time next to Windows (owner, 10 Dec
// 2026), without a line end.
#define R5_RTC_TIME_SETTINGS_NAME		"RTC_time_settings"
#define R5_RTC_LOCAL_TEXT				"local"
// The installer's fallback, and the keymap of a Windows layout that is not
// in the table.
#define R5_FALLBACK_KEYMAP				"US-International"


/*!	The R5 keymap (a file in /boot/system/data/Keymaps) for a Windows
	keyboard layout ID, eight hexadecimal digits as GetKeyboardLayoutName()
	gives it ("00000407"). Unknown layouts, and Cyrillic layouts (as
	FirstBootPrompt's language table: R5 needs a Latin keymap first), give
	R5_FALLBACK_KEYMAP. Dutch is US-International too (owner, 14 Dec 2026).
*/
const char*	r5_keymap_for_windows_layout(const char* klid);

/*!	Windows' language name ("nl-NL", "zh-Hans-CN") as a Locale Kit
	language ("nl_NL"); empty when it is not letters, digits and '-'.
*/
std::string	r5_setup_language_from_windows(const char* name);

/*!	True when \a value can go into the choices file: printable ASCII
	without '"', '\\', '#' or a line end, at most 64 bytes.
*/
bool		r5_setup_choice_usable(const std::string& value);

/*!	The text of R5_SETUP_CHOICES_PATH. A value that is empty or not usable
	is left out; FirstBootPrompt then keeps R5's default for it.
*/
std::string	r5_setup_choices_text(const std::string& timeZone,
				const std::string& keymap, const std::string& language,
				const std::string& login);


#endif	// _R5_SETUP_CHOICES_H
