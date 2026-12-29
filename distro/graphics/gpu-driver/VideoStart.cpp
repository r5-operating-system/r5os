/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "VideoStart.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <KernelExport.h>


static const size_t kTextSize = 256;
static const size_t kPathSize = 512;


VideoStart::VideoStart(const char* driver, const char* file,
	const char* const* folders, int32 folderCount, const char* maker,
	const char* version, const char* what)
	:
	fDriver(driver),
	fFile(file),
	fFolders(folders),
	fFolderCount(folderCount),
	fMaker(maker),
	fVersion(version),
	fWhat(what),
	fBegan(false)
{
}


bool
VideoStart::Begin(bool wanted)
{
	if (!wanted) {
		unlink(fFile);
		return false;
	}

	char text[kTextSize];
	snprintf(text, sizeof(text), "R5 %s\nfirmware %016llx\n", fVersion,
		(unsigned long long)_Firmware());
	if (_IsThere(text)) {
		dprintf("%s: the last start with %s did not end well, so this one is "
			"without. A new version of R5 or of the firmware is tried again\n",
			fDriver, fWhat);
		return false;
	}

	status_t status = _Write(text);
	if (status != B_OK) {
		// Without the file a card that gives up would do so at every start.
		dprintf("%s: this start is without %s, because %s cannot be written: "
			"%s\n", fDriver, fWhat, fFile, strerror(status));
		return false;
	}
	fBegan = true;
	return true;
}


void
VideoStart::Done()
{
	if (fBegan && unlink(fFile) != 0) {
		dprintf("%s: %s cannot be removed, so the next start is without %s: %s\n",
			fDriver, fFile, fWhat, strerror(errno));
	}
	fBegan = false;
}


/*!	One number for all files of the maker: their names, sizes and times. The order
	in which a folder gives them does not count.
*/
uint64
VideoStart::_Firmware() const
{
	uint64 sum = 0;
	for (int32 i = 0; i < fFolderCount; i++) {
		char path[kPathSize];
		snprintf(path, sizeof(path), "%s%s", fFolders[i], fMaker);
		DIR* folder = opendir(path);
		if (folder == NULL)
			continue;
		while (struct dirent* entry = readdir(folder)) {
			struct stat info;
			if (snprintf(path, sizeof(path), "%s%s/%s", fFolders[i], fMaker,
					entry->d_name) >= (int)sizeof(path)
				|| stat(path, &info) != 0 || !S_ISREG(info.st_mode))
				continue;
			char line[kPathSize + 64];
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


bool
VideoStart::_IsThere(const char* text) const
{
	int fd = open(fFile, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	char there[kTextSize];
	ssize_t length = read(fd, there, sizeof(there));
	close(fd);
	return length == (ssize_t)strlen(text) && memcmp(there, text, length) == 0;
}


status_t
VideoStart::_Write(const char* text) const
{
	int fd = open(fFile, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return errno;
	ssize_t length = strlen(text);
	errno = B_OK;
	status_t status = B_OK;
	if (write(fd, text, length) != length)
		status = errno != B_OK ? errno : B_IO_ERROR;
	// Its contents, and its name in the folder: the next thing may stop the
	// computer.
	else if (fsync(fd) != 0)
		status = errno;
	close(fd);
	if (status != B_OK)
		unlink(fFile);
	return status;
}
