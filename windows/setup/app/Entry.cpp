/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Where Windows starts R5Setup.exe (the linker's --entry, CMakeLists.txt):
	before the C runtime. That one already asks for a random number
	(rand_s()), for which advapi32 loads cryptbase.dll. It is no known DLL
	(system/SystemLibrary.h), so it would be taken from the program's own
	folder. Nothing of the runtime works here yet: only calls of kernel32.
*/


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>


// MinGW-w64 gives its Unicode start (-municode) this name too.
extern "C" int WinMainCRTStartup(void);


extern "C" int
r5_setup_entry(void)
{
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
	LoadLibraryExW(L"cryptbase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	return WinMainCRTStartup();
}
