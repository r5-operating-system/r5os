/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which code a uid 0 team may load (audit R1, R4, R8 of
 * docs/reviews/AUDIT-ROOT-SERVICES-2026-12.md). One check, shared by the
 * runtime_loader (load_add_on() and dlopen() with a path, when the effective
 * uid is 0) and libr5admin.so (r5_add_on_path_is_trusted(), for a service
 * that refuses a path before it gets as far as the loader). It uses only
 * system calls, because the runtime_loader has no libroot.
 *
 * A file is trusted when
 *  - its normalized path is inside one of the system folders below that
 *    hold code (add-ons, libraries, and the programs in apps, preferences,
 *    servers and bin, which a team loads as an add-on for its replicant,
 *    like the Deskbar does for NetworkStatus); a person cannot write there,
 *  - it is a regular file owned by uid 0 that group and others cannot write,
 *  - every folder from /boot/system down to it is owned by uid 0 and cannot
 *    be written by group or others, so nobody else can swap the file after
 *    the check,
 *  - and, for an add-on, the name given is not a symbolic link.
 *
 * Packagefs reports every file of a package as uid 0, so everything that
 * comes in a package passes. A file under /boot/system/non-packaged passes
 * when root put it there with a mode that others cannot write.
 */
#ifndef _R5_TRUSTED_ADD_ON_H
#define _R5_TRUSTED_ADD_ON_H


#include <SupportDefs.h>

#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>

#include <syscalls.h>


static inline bool
r5_trusted_owner_and_mode(const struct stat* st)
{
	return st->st_uid == 0 && (st->st_mode & (S_IWGRP | S_IWOTH)) == 0;
}


static inline bool
r5_effective_uid_is_root(void)
{
	uid_t effectiveUid = 1;
	return _kern_getresuid(NULL, &effectiveUid, NULL) == B_OK
		&& effectiveUid == 0;
}


/*!	B_OK when \a path is code that a uid 0 team may load, as described
	above. \a fd, when >= 0, is the file the caller already opened from
	\a path; it must be the same file. \a allowLinkLeaf lets the last name be
	a symbolic link (shared libraries are found through their soname links);
	its target is still checked. B_NOT_ALLOWED when the file is not trusted,
	B_BAD_VALUE for an empty path, or the error of the failing stat.
*/
static inline status_t
r5_check_trusted_code(const char* path, int fd, bool allowLinkLeaf)
{
	if (path == NULL || path[0] == '\0')
		return B_BAD_VALUE;

	struct stat leafStat;
	status_t status = _kern_read_stat(AT_FDCWD, path, false, &leafStat,
		sizeof(leafStat));
	if (status != B_OK)
		return status;
	if (S_ISLNK(leafStat.st_mode) && !allowLinkLeaf)
		return B_NOT_ALLOWED;

	static const char* const kRoot = "/boot/system";
	static const char* const kFolders[] = {
		"/boot/system/add-ons/",
		"/boot/system/non-packaged/add-ons/",
		"/boot/system/lib/",
		"/boot/system/non-packaged/lib/",
		"/boot/system/apps/",
		"/boot/system/non-packaged/apps/",
		"/boot/system/preferences/",
		"/boot/system/non-packaged/preferences/",
		"/boot/system/servers/",
		"/boot/system/non-packaged/servers/",
		"/boot/system/bin/",
		"/boot/system/non-packaged/bin/",
	};

	char normalized[PATH_MAX];
	status = _kern_normalize_path(path, true, normalized);
	if (status != B_OK)
		return status;

	size_t rootLength = strlen(kRoot);
	bool inside = false;
	for (size_t i = 0; i < sizeof(kFolders) / sizeof(kFolders[0]); i++) {
		size_t length = strlen(kFolders[i]);
		if (strncmp(normalized, kFolders[i], length) == 0
			&& normalized[length] != '\0') {
			inside = true;
			break;
		}
	}
	if (!inside)
		return B_NOT_ALLOWED;

	// The file itself.
	struct stat fileStat;
	status = _kern_read_stat(AT_FDCWD, normalized, false, &fileStat,
		sizeof(fileStat));
	if (status != B_OK)
		return status;
	if (!S_ISREG(fileStat.st_mode) || !r5_trusted_owner_and_mode(&fileStat))
		return B_NOT_ALLOWED;

	if (fd >= 0) {
		struct stat openStat;
		status = _kern_read_stat(fd, NULL, false, &openStat,
			sizeof(openStat));
		if (status != B_OK)
			return status;
		if (openStat.st_dev != fileStat.st_dev
			|| openStat.st_ino != fileStat.st_ino) {
			return B_NOT_ALLOWED;
		}
	}

	// Every folder from /boot/system down to the file.
	char folder[PATH_MAX];
	strlcpy(folder, normalized, sizeof(folder));
	char* slash = strchr(folder + rootLength, '/');
	for (;;) {
		char saved = '\0';
		if (slash != NULL) {
			saved = *slash;
			*slash = '\0';
		}

		struct stat folderStat;
		status = _kern_read_stat(AT_FDCWD, folder, false, &folderStat,
			sizeof(folderStat));
		if (status != B_OK)
			return status;
		if (!S_ISDIR(folderStat.st_mode)
			|| !r5_trusted_owner_and_mode(&folderStat)) {
			return B_NOT_ALLOWED;
		}

		if (slash == NULL)
			break;
		*slash = saved;
		slash = strchr(slash + 1, '/');
		if (slash == NULL)
			break;
			// the last component is the file, checked above
	}

	return B_OK;
}


#endif	// _R5_TRUSTED_ADD_ON_H
