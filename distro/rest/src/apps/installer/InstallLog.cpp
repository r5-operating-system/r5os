/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "InstallLog.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <Autolock.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Path.h>


static BLocker sLogLock("installer log");


// root, the welcome screen's installer, writes r5-installer.log in the
// system's log folder (B_SYSTEM_LOG_DIRECTORY, /boot/system/var/log), which
// only root writes, so no other account can put a file or a link at that
// name first (installer security audit L1). The copy leaves that folder
// empty on the new disk. Another account cannot write there and gets a
// file of its own in the system's temporary folder, so it never meets
// root's file (installer review, 7 Dec 2026).
static const char*
log_path()
{
	static char sPath[B_PATH_NAME_LENGTH];
	if (sPath[0] == '\0') {
		BPath path;
		if (geteuid() == 0) {
			if (find_directory(B_SYSTEM_LOG_DIRECTORY, &path, true) != B_OK)
				path.SetTo("/boot/system/var/log");
			path.Append("r5-installer.log");
		} else {
			if (find_directory(B_SYSTEM_TEMP_DIRECTORY, &path, true) != B_OK)
				path.SetTo("/tmp");
			BString name;
			name.SetToFormat("r5-installer-%d.log", (int)geteuid());
			path.Append(name.String());
		}
		strlcpy(sPath, path.Path(), sizeof(sPath));
	}
	return sPath;
}


const char*
install_log_path()
{
	BAutolock _(sLogLock);
	return log_path();
}


/*!	The log, opened to append. The temporary folder is shared by every
	account, so the file is never reached through a link, is made mode 0600,
	and is used only when it is a regular file of this account with one
	link (installer security audit L1). NULL otherwise: the line still goes
	to stderr.
*/
static FILE*
open_log()
{
	int fd = open(log_path(), O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW
		| O_CLOEXEC, 0600);
	if (fd < 0)
		return NULL;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1
		|| st.st_uid != geteuid()) {
		close(fd);
		return NULL;
	}
	FILE* file = fdopen(fd, "a");
	if (file == NULL)
		close(fd);
	return file;
}


void
install_log(const char* format, ...)
{
	BAutolock _(sLogLock);
	FILE* file = open_log();

	char stamp[32];
	time_t now = time(NULL);
	struct tm local;
	localtime_r(&now, &local);
	strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);

	va_list args;
	va_start(args, format);
	char line[1024];
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	// One line per entry: a disk or volume name with a new line or an
	// escape sequence in it cannot forge lines or move a terminal (L1).
	for (char* c = line; *c != '\0'; c++) {
		if ((unsigned char)*c < 0x20 || *c == 0x7f)
			*c = '?';
	}

	if (file != NULL) {
		fprintf(file, "%s %s\n", stamp, line);
		fclose(file);
	}
	// Also on the terminal and in the syslog of a debug run.
	fprintf(stderr, "Installer: %s\n", line);
}


/*!	Copies the log to \a folder. With NULL that is the installation medium:
	the Desktop of the live system's home, which is on the medium R5 runs
	from. Returns the path in \a savedPath.
*/
status_t
install_log_save_copy(const char* folder, BString& savedPath)
{
	BAutolock _(sLogLock);
	BPath path;
	status_t status = folder != NULL ? path.SetTo(folder)
		: find_directory(B_DESKTOP_DIRECTORY, &path, true);
	if (status != B_OK)
		return status;
	char name[64];
	time_t now = time(NULL);
	struct tm local;
	localtime_r(&now, &local);
	strftime(name, sizeof(name), "Installer log %Y-%m-%d %H-%M.txt", &local);
	status = path.Append(name);
	if (status != B_OK)
		return status;

	// Neither end is reached through a link (installer security audit L1):
	// the log is opened as open_log() opens it, and the copy is a new file.
	// A copy saved in the same minute is replaced: unlink() removes the
	// name itself, also a link, and O_EXCL then refuses anything put there
	// again in between.
	int source = open(log_path(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (source < 0)
		return errno;
	struct stat st;
	if (fstat(source, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(source);
		return B_BAD_TYPE;
	}
	if (unlink(path.Path()) != 0 && errno != ENOENT) {
		status = errno;
		close(source);
		return status;
	}
	// On a USB drive the person reads it on another computer, not as root.
	int target = open(path.Path(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW
		| O_CLOEXEC, folder != NULL ? 0644 : 0600);
	if (target < 0) {
		status = errno;
		close(source);
		return status;
	}

	char buffer[16 * 1024];
	status = B_OK;
	while (status == B_OK) {
		ssize_t bytesRead = read(source, buffer, sizeof(buffer));
		if (bytesRead < 0) {
			status = errno;
			break;
		}
		if (bytesRead == 0)
			break;
		ssize_t done = 0;
		while (done < bytesRead) {
			ssize_t bytesWritten = write(target, buffer + done,
				bytesRead - done);
			if (bytesWritten <= 0) {
				status = bytesWritten < 0 ? errno : B_IO_ERROR;
				break;
			}
			done += bytesWritten;
		}
	}
	if (status == B_OK && fsync(target) != 0)
		status = errno;
	close(source);
	if (close(target) != 0 && status == B_OK)
		status = errno;
	if (status != B_OK) {
		unlink(path.Path());
		return status;
	}
	savedPath = path.Path();
	return B_OK;
}
