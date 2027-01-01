/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test tool for scripts/iso-guest.sh (#4977), cross-built by
 * scripts/make-iso-test.sh.
 *
 *   iso-test-tool
 *       prints "uid=N euid=N gid=N egid=N". The test image holds a copy that
 *       is setuid root; run from the mounted image it must not get euid 0.
 *   iso-test-tool as UID GID FOLDER [FILE]
 *       (as root) becomes UID and GID, then lists FOLDER and reads FILE, and
 *       prints what happened.
 */


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


int
main(int argc, char** argv)
{
	if (argc >= 5 && strcmp(argv[1], "as") == 0) {
		uid_t uid = (uid_t)atoi(argv[2]);
		gid_t gid = (gid_t)atoi(argv[3]);
		gid_t groups[1] = { gid };
		if (setgroups(1, groups) != 0 || setgid(gid) != 0
			|| setuid(uid) != 0) {
			printf("as %d: %s\n", (int)uid, strerror(errno));
			return 2;
		}

		DIR* dir = opendir(argv[4]);
		if (dir == NULL)
			printf("list: %s\n", strerror(errno));
		else {
			int count = 0;
			while (readdir(dir) != NULL)
				count++;
			closedir(dir);
			printf("list: %d entries\n", count);
		}

		if (argc >= 6) {
			int fd = open(argv[5], O_RDONLY);
			if (fd < 0)
				printf("read: %s\n", strerror(errno));
			else {
				char buffer[64];
				ssize_t bytes = read(fd, buffer, sizeof(buffer));
				printf("read: %d bytes\n", (int)bytes);
				close(fd);
			}
		}
		return 0;
	}

	printf("uid=%d euid=%d gid=%d egid=%d\n", (int)getuid(), (int)geteuid(),
		(int)getgid(), (int)getegid());
	return geteuid() == 0 ? 1 : 0;
}
