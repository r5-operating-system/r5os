/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_UNINSTALL_ENTRY_H
#define R5_UNINSTALL_ENTRY_H


#include <stdint.h>

#include <string>


/*!	R5 in Settings > Apps > Installed apps (docs/design/WINDOWS-SETUP.md,
	section 7): a copy of R5 Setup in %ProgramFiles%\R5 Setup (ProgramCopy.h) and
	the key HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\
	R5OperatingSystem, whose UninstallString starts that copy with
	--uninstall. Functions return 0, or -1 with \a error in words.
*/

// The copy of R5 Setup that uninstalls R5, or empty when R5 is not listed.
std::string	r5_uninstall_program();

/*!	Copies \a setupProgram there and writes the key; \a partitionsBytes is
	the size of the two partitions, shown as the app's size.
*/
int			r5_uninstall_register(const std::string& setupProgram,
				uint64_t partitionsBytes, std::string& error);

/*!	Removes the key and the copy with its folder. A copy that is running
	(the uninstall itself) goes at the next restart.
*/
int			r5_uninstall_unregister(std::string& error);

bool		r5_uninstall_registered();


#endif	// R5_UNINSTALL_ENTRY_H
