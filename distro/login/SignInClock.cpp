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

#include <new>
#include <string.h>


// Locale settings is a small flattened BMessage; Login (uid 0) reads the
// locked account's copy, so it reads no link and no large file.
static const size_t kMaxSettingsSize = 64 * 1024;
static const char* kSettingsFile = "config/settings/Locale settings";


SignInClock::SignInClock(const char* home)
	:
	fHome(home != NULL ? home : ""),
	fOwn(home == NULL),
	fFormat(NULL),
	fLoaded(false)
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
	// r5_admin_read_home_file() follows no link on the way below the home
	// folder (also not "config") and takes only a regular file with one
	// hard link, owned by the owner of the home folder or by uid 0.
	BMallocIO data;
	bool read = false;
	if (fOwn || !fHome.IsEmpty()) {
		read = r5_admin_read_home_file(fOwn ? NULL : fHome.String(),
			kSettingsFile, data, kMaxSettingsSize) == B_OK
			&& data.BufferLength() > 0;
	}
	if (!read)
		data.SetSize(0);

	if (fLoaded && data.BufferLength() == fLast.BufferLength()
		&& (data.BufferLength() == 0
			|| memcmp(data.Buffer(), fLast.Buffer(), data.BufferLength())
				== 0)) {
		return;
	}
	fLoaded = true;
	fLast.SetSize(0);
	fLast.Seek(0, SEEK_SET);
	if (data.BufferLength() > 0)
		fLast.Write(data.Buffer(), data.BufferLength());

	// Without a usable file: what Haiku's locale roster takes then
	// (LocaleRosterData::_LoadLocaleSettings()), as the Deskbar does.
	BMessage settings;
	if (read) {
		data.Seek(0, SEEK_SET);
		read = settings.Unflatten(&data) == B_OK;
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
