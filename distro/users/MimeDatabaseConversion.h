/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef MIME_DATABASE_CONVERSION_H
#define MIME_DATABASE_CONVERSION_H


#include <SupportDefs.h>

#include <sys/types.h>


// An account keeps only what was changed about a file type, in
// ~/config/settings/mime_db_changes (docs/design/MIME-OWN-CHANGES.md). Before
// that it had whole copies of types in ~/config/settings/mime_db, which hid
// what R5 changed later (issue #5775). This takes the changes out of the
// copies, once, at the sign-in before the desktop starts. The old folder stays
// as it is: an older R5 on the same home uses it. For uid 0; never follows a
// link in the home.
status_t convert_user_mime_db(const char* home, uid_t uid, gid_t gid);


#endif	// MIME_DATABASE_CONVERSION_H
