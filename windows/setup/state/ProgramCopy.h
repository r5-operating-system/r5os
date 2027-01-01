/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_PROGRAM_COPY_H
#define R5_PROGRAM_COPY_H


#include <string>


/*!	R5 Setup's copies of itself: the one RunOnce starts and the one that
	uninstalls R5. A copy that runs can only be deleted at the next restart,
	and Windows then deletes what has that name, whoever made it. So each copy
	gets a name of its own (R5Setup-<the time in hexadecimal>.exe), which is
	never used again.
*/
#define R5_PROGRAM_COPY_PATTERN	L"R5Setup*.exe"

/*!	Copies \a program into \a folder. Returns Windows' error, or 0 with the
	copy's path in \a copy.
*/
unsigned long	r5_copy_program(const std::wstring& program,
					const std::wstring& folder, std::wstring& copy);

/*!	Deletes the copies in \a folder except \a keep (a path, or empty); one
	that runs goes at the next restart, and \a _later says so. False when one
	stays.
*/
bool			r5_delete_programs(const std::wstring& folder,
					const std::wstring& keep, bool& _later);


#endif	// R5_PROGRAM_COPY_H
