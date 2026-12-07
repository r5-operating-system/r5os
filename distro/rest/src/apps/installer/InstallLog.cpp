/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "InstallLog.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <Autolock.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Path.h>


static const char* kLogDirectory = "/boot/system/cache/tmp";
static BLocker sLogLock("installer log");


// The log of root, the welcome screen's installer, is in the system cache.
// Another account cannot write there (and may meet root's file), so its
// log goes to its own file in /tmp (installer review, 7 Dec 2026).
static const char*
log_path()
{
	static char sPath[B_PATH_NAME_LENGTH];
	if (sPath[0] == '\0') {
		if (geteuid() == 0) {
			snprintf(sPath, sizeof(sPath), "%s/r5-installer.log",
				kLogDirectory);
		} else {
			snprintf(sPath, sizeof(sPath), "/tmp/r5-installer-%d.log",
				(int)geteuid());
		}
	}
	return sPath;
}


const char*
install_log_path()
{
	BAutolock _(sLogLock);
	return log_path();
}


void
install_log(const char* format, ...)
{
	BAutolock _(sLogLock);
	if (geteuid() == 0)
		create_directory(kLogDirectory, 0755);
	FILE* file = fopen(log_path(), "a");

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

	if (file != NULL) {
		fprintf(file, "%s %s\n", stamp, line);
		fclose(file);
	}
	// Also on the terminal and in the syslog of a debug run.
	fprintf(stderr, "Installer: %s\n", line);
}


/*!	Copies the log to the installation medium: the Desktop of the live
	system's home, which is on the medium R5 runs from. Returns the path in
	\a savedPath.
*/
status_t
install_log_save_copy(BString& savedPath)
{
	BAutolock _(sLogLock);
	BFile source(log_path(), B_READ_ONLY);
	status_t status = source.InitCheck();
	if (status != B_OK)
		return status;

	BPath path;
	status = find_directory(B_DESKTOP_DIRECTORY, &path, true);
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

	BFile target(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = target.InitCheck();
	if (status != B_OK)
		return status;
	char buffer[16 * 1024];
	for (;;) {
		ssize_t bytesRead = source.Read(buffer, sizeof(buffer));
		if (bytesRead < 0)
			return (status_t)bytesRead;
		if (bytesRead == 0)
			break;
		ssize_t written = target.Write(buffer, bytesRead);
		if (written != bytesRead)
			return written < 0 ? (status_t)written : B_IO_ERROR;
	}
	target.Sync();
	savedPath = path.Path();
	return B_OK;
}
