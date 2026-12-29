/*
 * SPDX-FileCopyrightText: 2026 Alan Shearer
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SETTINGS_FILE_H
#define SETTINGS_FILE_H


#include <SupportDefs.h>


class BMessage;
class BString;


// Puts the message in the file of that name in WebPositive's settings folder.
// It is written beside the old file first and takes its place when it is
// complete, so a crash, a full disk or a power cut leaves the old one. Only
// the person's own account can read it.
status_t	save_settings_file(const BMessage& settings, const char* name);

// Cuts a name that is too long for a file, on a whole UTF-8 character.
void		truncate_file_name(BString& name);


#endif	// SETTINGS_FILE_H
