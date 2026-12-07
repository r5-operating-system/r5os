/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5storage.so: folders of a person that find_directory() has no
 * constant for (docs/LIBR5.md, "Storage calls"). The shape is
 * find_directory(): a BPath to fill, "create" to make a missing folder,
 * and a status_t.
 *
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef _R5_STORAGE_H
#define _R5_STORAGE_H


#include <SupportDefs.h>
#include <sys/types.h>


class BPath;


// The person a call is for when no uid is given: the one this program
// runs as.
#define R5_CURRENT_USER	((uid_t)-1)


// The Documents folder in a person's home. Without "user" it is the home of
// the person this program runs as (find_directory(B_USER_DIRECTORY)). With
// a uid it is the home in that account's passwd entry, for a service that
// works for someone (the PDF printer); then the home and Documents must
// belong to that uid, else B_PERMISSION_DENIED, and a folder made here gets
// that uid and its group. A folder made here is mode 0700, like the one
// Users & Accounts makes. Without "create" a missing folder is
// B_ENTRY_NOT_FOUND.
status_t	r5_find_documents_directory(BPath* path, bool create = false,
				uid_t user = R5_CURRENT_USER);


#endif	// _R5_STORAGE_H
