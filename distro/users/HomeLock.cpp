/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * R5OS home modes. Other accounts must not read private files.
 *
 * /boot/home is 0755 because extra homes live in /boot/home/users/<name>
 * and every account's Shared was /boot/home/Shared. 0711 was not enough:
 * BEntry opens the parent folder for reading, and BFS refuses that without
 * the read bit, so Tracker showed Shared as a broken link for every other
 * account (5625U, stick 81, 25 Nov 2026). Other accounts can list the names
 * directly under /boot/home, not what is in them: private names under
 * /boot/home are 0700/0600.
 * After Sign in, the first account is a person uid, so these bits apply.
 *
 * Home layout (owner, 9 Dec 2026): /boot/home belongs to root, like /home
 * on other systems, and every person has /boot/home/users/<name>. Once the
 * old administrator home has moved (marker "done", AccountAdmin.cpp), root
 * takes /boot/home back whenever this runs.
 *
 * The shared folder is /boot/home/users/Shared since 10 Dec 2026, mode
 * 01777 (ensure_shared_folder() in AccountAdmin.cpp moves the old
 * /boot/home/Shared there). The walk of users/ leaves it out: only an
 * account home (r5_admin_is_account_home()) is made 0700.
 */


#include "HomeLock.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <dirent.h>

#include <R5Admin.h>
#include <String.h>


static const char* kHome = "/boot/home";
static const char* kHomeLayoutMarker = "/boot/system/settings/r5-home-layout";


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// True when the marker of root, which others cannot write, says "done".
static bool
home_layout_done()
{
	int fd = open(kHomeLayoutMarker, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return false;
	char line[8];
	ssize_t length = -1;
	struct stat st;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0
		&& (st.st_mode & (S_IWGRP | S_IWOTH)) == 0)
		length = read(fd, line, sizeof(line));
	close(fd);
	return length >= 4 && strncmp(line, "done", 4) == 0;
}
// SPDX-SnippetEnd


// On a disk from before the home layout the administrator owns /boot/home
// until the first sign-in moves the files, and can put a link in it.
// Every entry is opened from its folder without following a link, and the
// mode is set on what was opened (25 Nov 2026, the review after issue
// #4643). The old lstat() and then chmod() followed a link put in between.
static void
lock_entry_at(int dirFd, const char* name, mode_t dirMode, mode_t fileMode,
	dev_t homeDevice)
{
	int fd = openat(dirFd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK
		| O_CLOEXEC);
	if (fd < 0)
		return;
	struct stat st;
	if (fstat(fd, &st) == 0 && st.st_dev == homeDevice
		&& (S_ISDIR(st.st_mode) || S_ISREG(st.st_mode))) {
		mode_t mode = S_ISDIR(st.st_mode) ? dirMode : fileMode;
		// A program or script the owner could run stays runnable by the
		// owner; others still get nothing (audit 9 Dec, A16).
		if (S_ISREG(st.st_mode) && (st.st_mode & S_IXUSR) != 0)
			mode |= S_IXUSR;
		if ((st.st_mode & 07777) != mode)
			fchmod(fd, mode);
	}
	close(fd);
}


static DIR*
open_listing(int dirFd)
{
	int listFd = dup(dirFd);
	if (listFd < 0)
		return NULL;
	DIR* dir = fdopendir(listFd);
	if (dir == NULL)
		close(listFd);
	return dir;
}


status_t
lock_private_homes()
{
	int homeFd = open(kHome, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (homeFd < 0)
		return errno != 0 ? errno : B_ENTRY_NOT_FOUND;
	struct stat homeStat;
	if (fstat(homeFd, &homeStat) != 0) {
		close(homeFd);
		return errno;
	}

	mkdirat(homeFd, "users", 0755);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whoever owns /boot/home can rename users/ and put a fake one there.
	if (geteuid() == 0 && (homeStat.st_uid != 0 || homeStat.st_gid != 0)
		&& home_layout_done())
		fchown(homeFd, 0, 0);
	// SPDX-SnippetEnd
	fchmod(homeFd, 0755);

	DIR* dir = open_listing(homeFd);
	if (dir == NULL) {
		close(homeFd);
		return errno;
	}
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0
			|| strcmp(entry->d_name, "users") == 0
			|| strcmp(entry->d_name, "Shared") == 0)
			continue;
		lock_entry_at(homeFd, entry->d_name, 0700, 0600, homeStat.st_dev);
	}
	closedir(dir);

	// The old place of Shared, a folder until Login moves it.
	int sharedFd = openat(homeFd, "Shared", O_RDONLY | O_DIRECTORY
		| O_NOFOLLOW | O_CLOEXEC);
	if (sharedFd >= 0) {
		struct stat sharedStat;
		if (fstat(sharedFd, &sharedStat) == 0
			&& sharedStat.st_dev == homeStat.st_dev
			&& (sharedStat.st_mode & 07777) != 01777)
			fchmod(sharedFd, 01777);
		close(sharedFd);
	}

	// /boot/home/users belongs to uid 0: whoever owns it can rename the
	// other homes. The first walk of /boot/home gave it to the
	// administrator until 25 Nov 2026 (issue #4644); this gives it back.
	int usersFd = openat(homeFd, "users", O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	close(homeFd);
	if (usersFd < 0)
		return B_OK;
	struct stat usersStat;
	if (fstat(usersFd, &usersStat) != 0
		|| usersStat.st_dev != homeStat.st_dev) {
		close(usersFd);
		return B_OK;
	}
	if (geteuid() == 0 && (usersStat.st_uid != 0 || usersStat.st_gid != 0))
		fchown(usersFd, 0, 0);
	fchmod(usersFd, 0755);

	dir = open_listing(usersFd);
	if (dir != NULL) {
		while (struct dirent* entry = readdir(dir)) {
			if (entry->d_name[0] == '.')
				continue;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// 10 Dec 2026: the shared folder is here too, and stays 01777.
			BString home(R5_ACCOUNT_HOMES_PATH "/");
			home << entry->d_name;
			if (!r5_admin_is_account_home(home.String())) {
				if (strcmp(entry->d_name, "Shared") == 0) {
					int fd = openat(usersFd, "Shared", O_RDONLY | O_DIRECTORY
						| O_NOFOLLOW | O_CLOEXEC);
					struct stat st;
					if (fd >= 0 && fstat(fd, &st) == 0
						&& st.st_dev == homeStat.st_dev
						&& (st.st_mode & 07777) != 01777)
						fchmod(fd, 01777);
					if (fd >= 0)
						close(fd);
				}
				continue;
			}
			// SPDX-SnippetEnd
			lock_entry_at(usersFd, entry->d_name, 0700, 0700,
				homeStat.st_dev);
		}
		closedir(dir);
	}
	close(usersFd);
	return B_OK;
}


status_t
ensure_temp_sticky()
{
	// "/tmp" is root's link to the system temp folder; the folder itself is
	// opened, so it is checked, not a name in it.
	int fd = open("/tmp", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	struct stat st;
	status_t status = B_OK;
	if (fstat(fd, &st) != 0)
		status = errno;
	else if (st.st_uid == 0 && (st.st_mode & S_IWOTH) != 0
		&& (st.st_mode & S_ISVTX) == 0
		&& fchmod(fd, (st.st_mode & 07777) | S_ISVTX) != 0) {
		status = errno;
	}
	close(fd);
	return status;
}
