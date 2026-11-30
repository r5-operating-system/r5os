/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Each account's own default printer: a fixed printer, or the printer it
 * used last. Kept by print_server in one file for the whole computer,
 * /boot/system/settings/print_server_people (uid 0, mode 0600).
 */
#ifndef R5_PEOPLE_H
#define R5_PEOPLE_H


#include <Message.h>
#include <String.h>


class R5People {
public:
								R5People();

			void				Load();
			status_t			Save();

			// R5_PSRV_DEFAULT_FIXED or R5_PSRV_DEFAULT_LAST_USED; empty
			// when the account has not chosen.
			BString				Mode(uid_t uid) const;
			BString				Fixed(uid_t uid) const;
			BString				LastUsed(uid_t uid) const;

			void				SetChoice(uid_t uid, const char* mode,
									const char* printer);
			void				SetLastUsed(uid_t uid, const char* printer);

			// A printer was renamed or removed: follow it, or forget it.
			void				RenamePrinter(const char* oldName,
									const char* newName);
			void				ForgetPrinter(const char* name);

private:
			BMessage			_Entry(uid_t uid) const;
			void				_SetEntry(uid_t uid, const BMessage& entry);

			BMessage			fPeople;
};


#endif	// R5_PEOPLE_H
