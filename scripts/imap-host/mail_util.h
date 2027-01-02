/*
 * SPDX-FileCopyrightText: 2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-imap-deleted.cpp, see ImapHostKit.h. */
#pragma once

#include "ImapHostKit.h"


//!	As the mail kit's call, without the new name for one that is taken.
static inline status_t
move_mail(entry_ref& ref, ino_t directory)
{
	if (gDisk.Find(ref.directory, ref.name) == 0)
		return B_ENTRY_NOT_FOUND;
	if (gDisk.Find(directory, ref.name) != 0)
		return B_FILE_EXISTS;
	gDisk.Move(ref.directory, ref.name, directory, ref.name);
	ref.directory = directory;
	return B_OK;
}
