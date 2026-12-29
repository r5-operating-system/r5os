// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Helper for scripts/bfs-phase0-guest.sh, built and planted by
// scripts/bfs-phase0-test.py. Prints one line per call.
//
//   attr-short FILE NAME   rewrite the start of an attribute with 10 bytes,
//                          without O_TRUNC: the rest of the old value stays,
//                          and the index gets the 10 bytes (Haiku indexes the
//                          bytes of a write at position 0)
//   attr-pos FILE NAME     write an attribute only at position 8: not indexed
//   attr-extend FILE NAME  write 4 more bytes at position 4 of an int32
//                          attribute: the index keeps the first 4
//   slowdir DIR SECONDS    read the directory over and over, one entry every
//                          20 ms, while others change it; every pass must end
//                          without an error and list no name twice

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <fs_attr.h>
#include <OS.h>
#include <TypeConstants.h>

#include <set>
#include <string>


static int
attr_short(const char* file, const char* name)
{
	int fd = open(file, O_RDONLY);
	if (fd < 0) {
		printf("attr-short open %s\n", strerror(errno));
		return 1;
	}
	int attr = fs_fopen_attr(fd, name, B_STRING_TYPE, O_WRONLY);
	if (attr < 0) {
		printf("attr-short fs_fopen_attr %s\n", strerror(errno));
		close(fd);
		return 1;
	}
	ssize_t written = write(attr, "rewritten", 10);
	fs_close_attr(attr);
	close(fd);
	printf("attr-short %zd\n", written);
	return written == 10 ? 0 : 1;
}


static int
attr_pos(const char* file, const char* name)
{
	int fd = open(file, O_RDONLY);
	if (fd < 0) {
		printf("attr-pos open %s\n", strerror(errno));
		return 1;
	}
	ssize_t written = fs_write_attr(fd, name, B_STRING_TYPE, 8, "late", 5);
	close(fd);
	printf("attr-pos %zd\n", written);
	return written == 5 ? 0 : 1;
}


static int
attr_extend(const char* file, const char* name)
{
	int fd = open(file, O_RDONLY);
	if (fd < 0) {
		printf("attr-extend open %s\n", strerror(errno));
		return 1;
	}
	int32 more = 7;
	ssize_t written = fs_write_attr(fd, name, B_INT32_TYPE, 4, &more,
		sizeof(more));
	close(fd);
	printf("attr-extend %zd\n", written);
	return written == (ssize_t)sizeof(more) ? 0 : 1;
}


static int
slowdir(const char* path, int seconds)
{
	bigtime_t end = system_time() + (bigtime_t)seconds * 1000000;
	int passes = 0;
	int errors = 0;
	int doubles = 0;
	while (system_time() < end) {
		DIR* dir = opendir(path);
		if (dir == NULL) {
			errors++;
			snooze(100000);
			continue;
		}
		std::set<std::string> seen;
		while (true) {
			errno = 0;
			struct dirent* entry = readdir(dir);
			if (entry == NULL) {
				if (errno != 0)
					errors++;
				break;
			}
			if (!seen.insert(entry->d_name).second)
				doubles++;
			snooze(20000);
			if (system_time() >= end)
				break;
		}
		closedir(dir);
		passes++;
	}
	printf("slowdir passes %d errors %d doubles %d\n", passes, errors,
		doubles);
	return errors == 0 && doubles == 0 ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc == 4 && !strcmp(argv[1], "attr-short"))
		return attr_short(argv[2], argv[3]);
	if (argc == 4 && !strcmp(argv[1], "attr-pos"))
		return attr_pos(argv[2], argv[3]);
	if (argc == 4 && !strcmp(argv[1], "attr-extend"))
		return attr_extend(argv[2], argv[3]);
	if (argc == 4 && !strcmp(argv[1], "slowdir"))
		return slowdir(argv[2], atoi(argv[3]));

	fprintf(stderr, "usage: %s attr-short|attr-pos|attr-extend FILE NAME\n"
		"       %s slowdir DIR SECONDS\n", argv[0], argv[0]);
	return 2;
}
