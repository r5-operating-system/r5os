/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SYSTEM_LIBRARY_H
#define R5_SYSTEM_LIBRARY_H


/*!	R5 Setup runs with an administrator's rights, and often from Downloads.
	A DLL the program is linked to is searched next to it first, so a file
	there with the name of one of Windows' DLLs would run with those rights.
	Only Windows' "known DLLs" (kernel32, user32, ole32, ...) always come from
	System32; R5 Setup is linked to those alone, which its build checks.

	The functions of every other DLL are called through this macro, which
	loads the DLL from System32. After the DLL's header:

	#define WinHttpOpen R5_SYSTEM_CALL("winhttp.dll", WinHttpOpen)
*/
#define R5_SYSTEM_CALL(library, name) \
	((decltype(&::name))r5_system_call(L"" library, #name))


/*!	The function \a name of the DLL \a library in System32. Every Windows R5
	Setup runs on has them; without it the program ends.
*/
void*	r5_system_call(const wchar_t* library, const char* name);

/*!	The first call of the program: what Windows' own DLLs load later comes
	from System32 too.
*/
void	r5_system_libraries_only();


#endif	// R5_SYSTEM_LIBRARY_H
