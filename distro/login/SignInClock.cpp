/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SignInClock.h"

#include <DataIO.h>
#include <FormattingConventions.h>
#include <Language.h>
#include <Message.h>
#include <R5Admin.h>
#include <TimeFormat.h>

#include <errno.h>
#include <fcntl.h>
#include <new>
#include <sys/stat.h>
#include <unistd.h>


// Locale settings is a small flattened BMessage; Login (uid 0) reads the
// locked account's copy, so it reads no link and no large file.
static const off_t kMaxSettingsSize = 64 * 1024;


SignInClock::SignInClock(const char* settingsFolder)
	:
	fFolder(settingsFolder),
	fFormat(NULL),
	fLoaded(false),
	fModified(0),
	fSize(-1),
	fNode(0)
{
}


SignInClock::~SignInClock()
{
	delete fFormat;
}


void
SignInClock::Format(BString& text, time_t when)
{
	_Reload();

	text.Truncate(0);
	if (fFormat != NULL)
		fFormat->Format(text, when, B_SHORT_TIME_FORMAT);
	if (text.IsEmpty()) {
		struct tm local;
		localtime_r(&when, &local);
		char buffer[64];
		strftime(buffer, sizeof(buffer), "%H:%M", &local);
		text = buffer;
	}
}


void
SignInClock::_Reload()
{
	int fd = fFolder.IsEmpty() ? -1
		: r5_admin_open_nofollow(fFolder.String(), "Locale settings",
			O_RDONLY);
	struct stat st;
	bool usable = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
		&& st.st_size > 0 && st.st_size <= kMaxSettingsSize;
	if (!usable) {
		if (fd >= 0)
			close(fd);
		st.st_mtime = 0;
		st.st_size = -1;
		st.st_ino = 0;
	}
	if (fLoaded && st.st_mtime == fModified && st.st_size == fSize
		&& st.st_ino == fNode) {
		if (fd >= 0 && usable)
			close(fd);
		return;
	}
	fLoaded = true;
	fModified = st.st_mtime;
	fSize = st.st_size;
	fNode = st.st_ino;

	// Without a usable file: what Haiku's locale roster takes then
	// (LocaleRosterData::_LoadLocaleSettings()), as the Deskbar does.
	BMessage settings;
	bool read = false;
	if (usable) {
		char* buffer = new(std::nothrow) char[st.st_size];
		if (buffer != NULL
			&& read_pos(fd, 0, buffer, st.st_size) == st.st_size) {
			BMemoryIO data(buffer, st.st_size);
			read = settings.Unflatten(&data) == B_OK;
		}
		delete[] buffer;
		close(fd);
	}

	BString languageID;
	if (!read || settings.FindString("language", &languageID) != B_OK)
		languageID = "en";
	BFormattingConventions conventions("en_US");
	if (read)
		conventions = BFormattingConventions(&settings);

	delete fFormat;
	fFormat = new(std::nothrow) BTimeFormat(BLanguage(languageID.String()),
		conventions);
}
