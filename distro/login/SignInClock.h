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


#include <DataIO.h>
#include <String.h>

#include <sys/types.h>
#include <time.h>


class BTimeFormat;


class SignInClock {
public:
	// Reads "config/settings/Locale settings" under "home": the locked
	// account's home on the lock screen, NULL for the computer's own (uid
	// 0's home) on Sign in, "" for none (the defaults). The file is read
	// again when it changes, so a Locale change shows without a restart.
								SignInClock(const char* home);
								~SignInClock();

			void				Format(BString& text, time_t when);

private:
			void				_Reload();

			BString				fHome;
			bool				fOwn;
			BTimeFormat*		fFormat;
			bool				fLoaded;
			BMallocIO			fLast;
};


#endif	// SIGN_IN_CLOCK_H
