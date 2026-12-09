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
// Haiku's private BCopyEngine (headers/private/storage), not the
// installer's own "CopyEngine.h".
#include <CopyEngine.h>


static BLocker sLogLock("installer log");


// The log is in the system's temporary folder (B_SYSTEM_TEMP_DIRECTORY).
// root, the welcome screen's installer, writes r5-installer.log; another
// account gets a file of its own there, so it never meets root's file
// (installer review, 7 Dec 2026).
static const char*
log_path()
{
	static char sPath[B_PATH_NAME_LENGTH];
	if (sPath[0] == '\0') {
		BPath path;
		if (find_directory(B_SYSTEM_TEMP_DIRECTORY, &path, true) != B_OK)
			path.SetTo("/tmp");
		if (geteuid() == 0)
			path.Append("r5-installer.log");
		else {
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


/*!	Copies the log to the installation medium: the Desktop of the live
	system's home, which is on the medium R5 runs from. Returns the path in
	\a savedPath.
*/
status_t
install_log_save_copy(BString& savedPath)
{
	BAutolock _(sLogLock);
	BPath path;
	status_t status = find_directory(B_DESKTOP_DIRECTORY, &path, true);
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

	status = BPrivate::BCopyEngine(BPrivate::BCopyEngine::UNLINK_DESTINATION)
		.CopyEntry(log_path(), path.Path());
	if (status != B_OK)
		return status;
	savedPath = path.Path();
	return B_OK;
}
