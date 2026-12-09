/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A service that appends a name from a message or a settings file to a
 * system add-on folder (a print driver, a print transport, a screen saver, a
 * userlandfs add-on) checks the name first (audit R4, R8). The runtime_loader
 * refuses an add-on outside the system folders for a uid 0 team anyway
 * (r5_trusted_add_on.h); this keeps the name inside the folder it was meant
 * for.
 */
#ifndef _R5_ADD_ON_NAME_H
#define _R5_ADD_ON_NAME_H


#include <string.h>


/*!	True when \a name is one plain file name: not empty, no '/', and not
	"." or "..".
*/
static inline bool
r5_is_plain_add_on_name(const char* name)
{
	return name != NULL && name[0] != '\0' && strchr(name, '/') == NULL
		&& strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}


#endif	// _R5_ADD_ON_NAME_H
