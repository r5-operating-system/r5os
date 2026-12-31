/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_START_MARK_H
#define R5_START_MARK_H


/*!	What is in the file that a driver leaves on the disk before a start that can go
	wrong (VideoStart.h of the GPU drivers): the versions of R5 and of the maker's
	firmware, and which card it was. While all three are the same, that start is not
	tried again. A disk that goes to another computer, or a new card, begins again. Everybody who
	looks at such a file asks here, so that all of them say the same. For drivers.
*/


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SupportDefs.h>


#define R5_START_MARK_SIZE	256

/*	The words of r5_firmware_list.h of the layer, which not every driver has. Files
	that have both do not compile when they differ. */
#define R5_FIRMWARE_FOLDERS { \
	"/boot/system/non-packaged/data/firmware/", \
	"/boot/system/data/firmware/" \
}


/*!	One number for all files of the maker: their names, sizes and times. The order
	in which a folder gives them does not count. A function of its own, because the
	stack of the kernel is small.
*/
static __attribute__((noinline, unused)) uint64
r5_firmware_sum(const char* const* folders, int32 folderCount, const char* maker)
{
	uint64 sum = 0;
	for (int32 i = 0; i < folderCount; i++) {
		char path[512];
		snprintf(path, sizeof(path), "%s%s", folders[i], maker);
		DIR* folder = opendir(path);
		if (folder == NULL)
			continue;
		while (struct dirent* entry = readdir(folder)) {
			struct stat info;
			if (snprintf(path, sizeof(path), "%s%s/%s", folders[i], maker,
					entry->d_name) >= (int)sizeof(path)
				|| stat(path, &info) != 0 || !S_ISREG(info.st_mode))
				continue;
			char line[sizeof(path) + 64];
			snprintf(line, sizeof(line), "%s %lld %lld", path,
				(long long)info.st_size, (long long)info.st_mtime);
			// FNV-1a
			uint64 hash = 0xcbf29ce484222325ull;
			for (const char* c = line; *c != '\0'; c++)
				hash = (hash ^ (uint8)*c) * 0x100000001b3ull;
			sum += hash;
		}
		closedir(folder);
	}
	return sum;
}


static inline void
r5_start_mark_text(char text[R5_START_MARK_SIZE], const char* version,
	uint16 vendor, uint16 device, const char* const* folders, int32 folderCount,
	const char* maker)
{
	snprintf(text, R5_START_MARK_SIZE, "R5 %s\ncard %04x:%04x\nfirmware %016llx\n",
		version, vendor, device,
		(unsigned long long)r5_firmware_sum(folders, folderCount, maker));
}


/*!	The file is whole on the disk after this, or not there: the next thing may stop
	the computer.
*/
static inline status_t
r5_start_mark_write(const char* file, const char* text)
{
	int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return errno;
	ssize_t length = strlen(text);
	errno = B_OK;
	status_t status = B_OK;
	if (write(fd, text, length) != length)
		status = errno != B_OK ? errno : B_IO_ERROR;
	// its contents, and its name in the folder
	else if (fsync(fd) != 0)
		status = errno;
	close(fd);
	if (status != B_OK)
		unlink(file);
	return status;
}


/*!	Whether the file has exactly this text. */
static inline bool
r5_start_mark_is_there(const char* file, const char* text)
{
	int fd = open(file, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	char there[R5_START_MARK_SIZE];
	ssize_t length = read(fd, there, sizeof(there));
	close(fd);
	return length == (ssize_t)strlen(text) && memcmp(there, text, length) == 0;
}


#endif	/* R5_START_MARK_H */
