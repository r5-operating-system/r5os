/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef MIME_DATABASE_REFRESH_H
#define MIME_DATABASE_REFRESH_H


#include <SupportDefs.h>

#include <sys/types.h>


// An account's own file type database (~/config/settings/mime_db) hides the
// system's: a type that is in it is read from there only. Programs copy a
// type into it whenever they set something on it, so an icon that R5 changes
// later was never seen (issue #5775). At every sign-in, before the desktop
// starts, this brings each such type up to date and leaves alone what the
// person changed. For uid 0; never follows a link in the home.
status_t refresh_user_mime_db(const char* home, uid_t uid, gid_t gid);


#endif	// MIME_DATABASE_REFRESH_H
