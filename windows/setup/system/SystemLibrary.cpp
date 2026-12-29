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


void
r5_system_libraries_only()
{
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
}
