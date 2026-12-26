/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * How A-Book counts days, repeats appointments and finds reminders.
 */


#include "Calendar.cpp"

#include <stdio.h>
#include <stdlib.h>


#define CHECK(expression) check(expression, #expression, __LINE__)

static int sFailed = 0;


static void
check(bool ok, const char* what, int line)
{
	if (ok)
		return;
	printf("line %d: %s\n", line, what);
	sFailed++;
}


static Day
day(int year, int month, int number)
{
	const Day result = { year, month, number };
	return result;
}


static Appointment
appointment(const Day& first, int hour, int minute, repeat_kind repeat,
	int32_t remind)
{
	Appointment result;
	result.day = first;
	result.hour = hour;
	result.minute = minute;
	result.repeat = repeat;
	result.remind = remind;
	return result;
}


static time_t
at(int year, int month, int number, int hour, int minute)
{
	return appointment(day(year, month, number), hour, minute, kOnce, 0)
		.StartOn(day(year, month, number));
}


static void
test_days()
{
	CHECK(days_in_month(2000, 2) == 29);
	CHECK(days_in_month(1900, 2) == 28);
	CHECK(days_in_month(2028, 2) == 29);
	CHECK(days_in_month(2026, 12) == 31);
	CHECK(day_number(day(1970, 1, 1)) == 0);
	CHECK(day_number(day(2000, 3, 1)) == 11017);
	CHECK(weekday(day(2026, 12, 25)) == 5);
	CHECK(weekday(day(1969, 12, 31)) == 3);
	CHECK(!is_valid(day(2026, 2, 29)));
	CHECK(!is_valid(day(2026, 13, 1)));
	CHECK(!is_valid(day(2026, 0, 1)));
	Day previous = day_of_number(-300001);
	for (int32_t number = -300000; number < 800000; number++) {
		const Day now = day_of_number(number);
		if (!is_valid(now) || day_number(now) != number || !(previous < now)) {
			check(false, "every day has its own number", __LINE__);
			break;
		}
		previous = now;
	}
	CHECK(add_months(day(2026, 1, 31), 1) == day(2026, 2, 28));
	CHECK(add_months(day(2026, 1, 31), -1) == day(2025, 12, 31));
	CHECK(add_months(day(2026, 12, 5), 1) == day(2027, 1, 5));
}


static void
test_repeats()
{
	const Appointment week = appointment(day(2026, 12, 25), 9, 0, kEveryWeek,
		0);
	CHECK(week.IsOn(day(2027, 1, 1)));
	CHECK(!week.IsOn(day(2027, 1, 2)));
	CHECK(!week.IsOn(day(2026, 12, 18)));
	const Appointment month = appointment(day(2026, 1, 31), 9, 0, kEveryMonth,
		0);
	CHECK(month.IsOn(day(2026, 2, 28)));
	CHECK(!month.IsOn(day(2028, 2, 28)));
	CHECK(month.IsOn(day(2028, 2, 29)));
	CHECK(month.IsOn(day(2026, 3, 31)));
	const Appointment year = appointment(day(2024, 2, 29), 9, 0, kEveryYear,
		0);
	CHECK(year.IsOn(day(2026, 2, 28)));
	CHECK(year.IsOn(day(2028, 2, 29)));
	CHECK(!year.IsOn(day(2028, 2, 28)));

	// next_day() finds what IsOn() says, whatever the day is.
	const Appointment all[] = { week, month, year,
		appointment(day(2026, 5, 5), 9, 0, kOnce, 0) };
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
		for (int32_t from = day_number(day(2023, 12, 1));
				from < day_number(day(2029, 1, 1)); from += 3) {
			Day found;
			const bool some = next_day(all[i], day_of_number(from), &found);
			int32_t number = from;
			while (number < from + 1500
				&& !all[i].IsOn(day_of_number(number))) {
				number++;
			}
			const bool expected = number < from + 1500;
			if (some != expected || (some && day_number(found) != number)) {
				check(false, "the next day is the first one that it is on",
					__LINE__);
				break;
			}
		}
	}
}


static void
test_order()
{
	Appointments all;
	all.push_back(appointment(day(2026, 12, 25), 15, 30, kOnce, 0));
	all.push_back(appointment(day(2026, 12, 25), 9, 45, kOnce, 0));
	all.push_back(appointment(day(2026, 12, 24), 8, 0, kOnce, 0));
	all.push_back(appointment(day(2020, 12, 25), 0, 0, kEveryYear, 0));
	all[3].allDay = true;
	const std::vector<size_t> found = on_day(all, day(2026, 12, 25));
	CHECK(found.size() == 3 && found[0] == 3 && found[1] == 1
		&& found[2] == 0);
}


static void
test_reminders()
{
	Appointments all;
	all.push_back(appointment(day(2026, 12, 25), 15, 30, kOnce, 60));
	CHECK(due_reminders(all, at(2026, 12, 25, 14, 29),
		at(2026, 12, 25, 14, 30)).size() == 1);
	CHECK(due_reminders(all, at(2026, 12, 25, 14, 30),
		at(2026, 12, 25, 14, 31)).empty());
	CHECK(due_reminders(all, at(2026, 12, 25, 14, 28),
		at(2026, 12, 25, 14, 29)).empty());
	// The computer was off: later that day it still says so, but not the
	// next day.
	CHECK(due_reminders(all, at(2026, 12, 20, 8, 0),
		at(2026, 12, 25, 20, 0)).size() == 1);
	CHECK(due_reminders(all, at(2026, 12, 20, 8, 0),
		at(2026, 12, 26, 8, 0)).empty());

	// A day before, over the change of the clock on 25 October 2026.
	all[0] = appointment(day(2026, 10, 25), 10, 0, kEveryWeek, 24 * 60);
	const std::vector<Occurrence> due = due_reminders(all,
		at(2026, 10, 24, 10, 59), at(2026, 10, 24, 11, 0));
	CHECK(due.size() == 1 && due[0].day == day(2026, 10, 25));

	all[0].allDay = true;
	all[0].remind = 0;
	CHECK(due_reminders(all, at(2026, 11, 1, 8, 59),
		at(2026, 11, 1, 9, 0)).size() == 1);
	all[0].remind = kNoReminder;
	CHECK(due_reminders(all, 0, at(2026, 11, 1, 9, 0)).empty());
}


int
main()
{
	setenv("TZ", "Europe/Amsterdam", 1);
	tzset();
	test_days();
	test_repeats();
	test_order();
	test_reminders();
	if (sFailed != 0)
		return 1;
	printf("calendar_test: ok\n");
	return 0;
}
