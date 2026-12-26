/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the files of A-Book share.
 */
#ifndef A_BOOK_H
#define A_BOOK_H


#include <Message.h>
#include <Rect.h>

#include "Calendar.h"


extern const char* const kSignature;
extern const char* const kDeskbarSignature;
extern const char* const kDeskbarFile;
extern const char* const kRemindArgument;
	// starts A-Book for the reminders, without a window

enum {
	kMsgAbout = 'abab',
	kMsgNew = 'abnw',
	kMsgSelectDay = 'absd',
		// "day": int32, a day_number()
	kMsgEditOne = 'abeo',
		// "appointment": message
	kMsgSaved = 'absv',
		// "old" and "new": message; without "old" it is a new one
	kMsgRemove = 'abrm',
		// "old": message
	kMsgRemindersOff = 'abro'
};


struct Settings {
								Settings();

			void				Load();
			status_t			Save() const;

			bool				remind;
			int32				minutesBefore;
				// for a new appointment
			BRect				frame;
};

// The fields of A-Book 1.1, and those that R5 added.
void		add_appointment(BMessage& message, const Appointment& appointment);
bool		get_appointment(const BMessage& message, int32 index,
				int32 defaultRemind, Appointment* appointment);

status_t	load_appointments(Appointments* appointments);
				// B_ENTRY_NOT_FOUND when there is no file yet
status_t	save_appointments(const Appointments& appointments);
// Puts a file that cannot be read aside, so that it is not written over.
void		keep_damaged_file();

// Until when the reminders were shown.
time_t		last_reminded();
status_t	set_last_reminded(time_t when);


#endif	// A_BOOK_H
