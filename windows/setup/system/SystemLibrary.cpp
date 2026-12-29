/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include "SystemLibrary.h"

#include <windows.h>

#include <stdio.h>


void*
r5_system_call(const wchar_t* library, const char* name)
{
	// The callers read Windows' last error after a call, never before it.
	HMODULE module = GetModuleHandleW(library);
	if (module == NULL) {
		module = LoadLibraryExW(library, NULL,
			LOAD_LIBRARY_SEARCH_SYSTEM32);
	}
	void* function = module != NULL
		? (void*)GetProcAddress(module, name) : NULL;
	if (function == NULL) {
		fprintf(stderr, "Windows' %ls has no %s\n", library, name);
		fflush(stderr);
		ExitProcess(1);
	}
	return function;
}


/*!	Before every other constructor: the C++ runtime's own ones already ask
	for a random number (rand_s()), for which advapi32 loads cryptbase.dll. That
	is no known DLL, and it would be taken from the program's own folder.
*/
__attribute__((constructor(101))) static void
system_libraries_only()
{
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
	LoadLibraryExW(L"cryptbase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
}
