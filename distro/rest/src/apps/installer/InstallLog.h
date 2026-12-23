/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INSTALL_LOG_H
#define INSTALL_LOG_H


#include <String.h>
#include <SupportDefs.h>


// The installer's log (docs/design/INSTALLER.md, section 5): one text file in
// the system temporary folder (B_SYSTEM_TEMP_DIRECTORY) of the live system.
// "Save log" copies it to a folder, such as a USB drive, or with NULL to the
// Desktop on the installation medium. Never write a password into it
// (AGENTS.md).
void		install_log(const char* format, ...)
				__attribute__((format(printf, 1, 2)));
const char*	install_log_path();
status_t	install_log_save_copy(const char* folder,
				BString& savedPath);


#endif	// INSTALL_LOG_H
