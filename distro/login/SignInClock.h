/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The clock of the Sign in screen and of the lock screen (#5221): the short
 * time format of a Locale settings file, as the Deskbar clock shows it, so
 * the 12- or 24-hour choice of Locale holds there too.
 */
#ifndef SIGN_IN_CLOCK_H
#define SIGN_IN_CLOCK_H


#include <String.h>

#include <sys/types.h>
#include <time.h>


class BTimeFormat;


class SignInClock {
public:
	// "settingsFolder" holds "Locale settings": the computer's own (uid 0's
	// B_USER_SETTINGS_DIRECTORY) on Sign in, the locked account's
	// "<home>/config/settings" on the lock screen. The file is read again
	// when it changes, so a Locale change shows without a restart.
								SignInClock(const char* settingsFolder);
								~SignInClock();

			void				Format(BString& text, time_t when);

private:
			void				_Reload();

			BString				fFolder;
			BTimeFormat*		fFormat;
			bool				fLoaded;
			time_t				fModified;
			off_t				fSize;
			ino_t				fNode;
};


#endif	// SIGN_IN_CLOCK_H
