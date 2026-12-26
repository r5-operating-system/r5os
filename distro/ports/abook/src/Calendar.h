/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Days, appointments and when to say something about them.
 */
#ifndef CALENDAR_H
#define CALENDAR_H


#include <stdint.h>
#include <time.h>

#include <string>
#include <vector>


struct Day {
			int					year;
			int					month;
				// 1 to 12
			int					day;

			bool				operator==(const Day& other) const;
			bool				operator<(const Day& other) const;
};

int			days_in_month(int year, int month);
bool		is_valid(const Day& day);
// The days since 1 January 1970, so that days can be added and compared.
int32_t		day_number(const Day& day);
Day			day_of_number(int32_t number);
int			weekday(const Day& day);
				// 0 is Sunday
Day			day_of_time(time_t when);
// The same day in another month, or the last one of that month.
Day			add_months(const Day& day, int months);


enum repeat_kind {
	kOnce,
	kEveryWeek,
	kEveryMonth,
	kEveryYear,

	kRepeatCount
};

static const int32_t kNoReminder = -1;


struct Appointment {
								Appointment();

			// A monthly one on the 31st is on the 30th in a shorter month,
			// and one of 29 February on the 28th.
			bool				IsOn(const Day& when) const;
			// When it starts on this day. An all-day one counts from nine
			// o'clock, so that nobody hears of it at midnight.
			time_t				StartOn(const Day& when) const;

			bool				operator==(const Appointment& other) const;

			Day					day;
				// the first time
			int					hour;
			int					minute;
			bool				allDay;
			repeat_kind			repeat;
			int32_t				remind;
				// minutes before, or kNoReminder
			int					color;
			std::string			text;
};

typedef std::vector<Appointment> Appointments;

// All-day ones first, then by the clock.
bool		is_earlier(const Appointment& one, const Appointment& other);

struct Occurrence {
			size_t				index;
			Day					day;
};

// What is on a day, in the order of the day.
std::vector<size_t> on_day(const Appointments& all, const Day& day);

// The first time from this day on. False when there is none.
bool		next_day(const Appointment& appointment, const Day& from,
				Day* next);

// The reminders that belong after "from" and not after "to". One of which the
// day is over is left out.
std::vector<Occurrence> due_reminders(const Appointments& all, time_t from,
				time_t to);


#endif	// CALENDAR_H
