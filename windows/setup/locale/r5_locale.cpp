/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-locale: what R5 Setup for Windows takes from Windows for R5
	(docs/design/WINDOWS-SETUP.md, S10), as lines of name=value:

	R5_TIMEZONE		the IANA time zone, through Windows' own ICU
					(ucal_getTimeZoneIDForWindowsID(), Windows 10 1903 and
					later); empty without it
	R5_KEYMAP		the R5 keymap for the keyboard layout
					(r5_keymap_for_windows_layout())
	R5_LANGUAGE		the display language as a Locale Kit language
	R5_WINDOWS_ZONE, R5_REGION, R5_KLID: what they were made from

	It only reads. The window shows these on the overview with Change;
	r5-bfs-copy --install ... --location writes them.
*/


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>

#include <stdint.h>
#include <stdio.h>

#include <string>

#include "R5SetupChoices.h"


// File-local, also the types: R5Setup.exe links every tool into one program
// (app/Tools.cpp), where two tools' types of the same name must not meet.
namespace {


typedef int32_t (*TimeZoneForWindowsID)(const wchar_t* windowsID,
	int32_t length, const char* region, wchar_t* id, int32_t capacity,
	int* status);
typedef int (WINAPI *GetGeoName)(wchar_t* name, int capacity);


static std::string
ascii(const wchar_t* text)
{
	std::string result;
	for (; *text != L'\0'; text++) {
		if (*text < 0x20 || *text > 0x7e)
			return std::string();
		result += (char)*text;
	}
	return result;
}


static std::string
windows_region()
{
	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	GetGeoName getGeoName = kernel != NULL
		? (GetGeoName)(void*)GetProcAddress(kernel, "GetUserDefaultGeoName")
		: NULL;
	wchar_t name[16];
	if (getGeoName == NULL || getGeoName(name, 16) <= 0)
		return std::string();
	std::string region = ascii(name);
	// ICU wants a two-letter region; a UN M.49 number ("001") is no use.
	if (region.size() != 2)
		return std::string();
	return region;
}


static std::string
iana_time_zone(const wchar_t* windowsZone, const std::string& region)
{
	HMODULE icu = LoadLibraryExW(L"icu.dll", NULL,
		LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (icu == NULL)
		return std::string();
	TimeZoneForWindowsID convert = (TimeZoneForWindowsID)(void*)
		GetProcAddress(icu, "ucal_getTimeZoneIDForWindowsID");
	std::string zone;
	if (convert != NULL) {
		wchar_t id[128];
		int status = 0;
		int32_t length = convert(windowsZone, -1,
			region.empty() ? NULL : region.c_str(), id, 127, &status);
		if (status <= 0 && length > 0 && length < 127) {
			id[length] = L'\0';
			zone = ascii(id);
		}
	}
	FreeLibrary(icu);
	return zone;
}


}	// namespace


int
main(int, char**)
{
	DYNAMIC_TIME_ZONE_INFORMATION information;
	std::string windowsZone;
	std::string region = windows_region();
	std::string zone;
	if (GetDynamicTimeZoneInformation(&information) != TIME_ZONE_ID_INVALID
		&& information.TimeZoneKeyName[0] != L'\0') {
		windowsZone = ascii(information.TimeZoneKeyName);
		zone = iana_time_zone(information.TimeZoneKeyName, region);
	}

	wchar_t layout[KL_NAMELENGTH];
	std::string klid;
	if (GetKeyboardLayoutNameW(layout))
		klid = ascii(layout);

	wchar_t localeName[LOCALE_NAME_MAX_LENGTH];
	std::string language;
	if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT),
			localeName, LOCALE_NAME_MAX_LENGTH, 0) > 0) {
		language = r5_setup_language_from_windows(ascii(localeName).c_str());
	}

	if (!r5_setup_choice_usable(zone))
		zone.clear();
	printf("R5_WINDOWS_ZONE=%s\n", windowsZone.c_str());
	printf("R5_REGION=%s\n", region.c_str());
	printf("R5_TIMEZONE=%s\n", zone.c_str());
	printf("R5_KLID=%s\n", klid.c_str());
	printf("R5_KEYMAP=%s\n", r5_keymap_for_windows_layout(klid.c_str()));
	printf("R5_LANGUAGE=%s\n", language.c_str());
	return 0;
}
