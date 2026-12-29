/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include "ProgramCopy.h"

#include <windows.h>

#include <stdio.h>


unsigned long
r5_copy_program(const std::wstring& program, const std::wstring& folder,
	std::wstring& copy)
{
	FILETIME now;
	GetSystemTimePreciseAsFileTime(&now);
	wchar_t name[48];
	swprintf(name, 48, L"\\R5Setup-%08lx%08lx.exe",
		(unsigned long)now.dwHighDateTime, (unsigned long)now.dwLowDateTime);
	copy = folder + name;
	return CopyFileW(program.c_str(), copy.c_str(), TRUE) ? ERROR_SUCCESS
		: GetLastError();
}


bool
r5_delete_programs(const std::wstring& folder, const std::wstring& keep,
	bool& _later)
{
	_later = false;
	bool ok = true;
	WIN32_FIND_DATAW entry;
	HANDLE find = FindFirstFileW(
		(folder + L"\\" R5_PROGRAM_COPY_PATTERN).c_str(), &entry);
	if (find == INVALID_HANDLE_VALUE)
		return true;
	do {
		std::wstring path = folder + L"\\" + entry.cFileName;
		if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
			|| path == keep || DeleteFileW(path.c_str())) {
			continue;
		}
		if (MoveFileExW(path.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT))
			_later = true;
		else
			ok = false;
	} while (FindNextFileW(find, &entry));
	FindClose(find);
	return ok;
}
