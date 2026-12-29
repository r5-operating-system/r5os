/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "VideoStart.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <KernelExport.h>

#include <r5_start_mark.h>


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

	char text[R5_START_MARK_SIZE];
	r5_start_mark_text(text, fVersion, fFolders, fFolderCount, fMaker);
	if (r5_start_mark_is_there(fFile, text)) {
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
