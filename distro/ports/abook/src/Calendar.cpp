/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Days, appointments and when to say something about them.
 */


#include "Calendar.h"

#include <algorithm>


static const int kAllDayHour = 9;


bool
Day::operator==(const Day& other) const
{
	return year == other.year && month == other.month && day == other.day;
}


bool
Day::operator<(const Day& other) const
{
	if (year != other.year)
		return year < other.year;
	return month != other.month ? month < other.month : day < other.day;
}


static bool
is_leap_year(int year)
{
	return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}


int
days_in_month(int year, int month)
{
	static const int kDays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30,
		31 };
	return kDays[month - 1] + (month == 2 && is_leap_year(year) ? 1 : 0);
}


bool
is_valid(const Day& day)
{
	return day.year >= 1 && day.year <= 9999 && day.month >= 1
		&& day.month <= 12 && day.day >= 1
		&& day.day <= days_in_month(day.year, day.month);
}


int32_t
day_number(const Day& day)
{
	// Years that start in March have the leap day at the end.
	const int32_t year = day.month > 2 ? day.year : day.year - 1;
	const int32_t month = day.month > 2 ? day.month - 3 : day.month + 9;
	return 365 * year + year / 4 - year / 100 + year / 400
		+ (153 * month + 2) / 5 + day.day - 1 - 719468;
}


Day
day_of_number(int32_t number)
{
	// 400 years have 146097 days, so this is off by one year at most.
	Day day = { 1970 + (int)((int64_t)number * 400 / 146097), 1, 1 };
	while (day_number(day) > number)
		day.year--;
	Day next = { day.year + 1, 1, 1 };
	while (day_number(next) <= number) {
		day.year++;
		next.year++;
	}
	number -= day_number(day);
	while (number >= days_in_month(day.year, day.month))
		number -= days_in_month(day.year, day.month++);
	day.day += number;
	return day;
}


int
weekday(const Day& day)
{
	// 1 January 1970 was a Thursday.
	return ((day_number(day) + 4) % 7 + 7) % 7;
}


Day
day_of_time(time_t when)
{
	struct tm parts;
	localtime_r(&when, &parts);
	const Day day = { parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday };
	return day;
}


Day
add_months(const Day& day, int months)
{
	const int count = day.year * 12 + day.month - 1 + months;
	Day result = { count / 12, count % 12 + 1, day.day };
	result.day = std::min(result.day,
		days_in_month(result.year, result.month));
	return result;
}


// #pragma mark - Appointment


Appointment::Appointment()
	:
	day{ 1970, 1, 1 },
	hour(12),
	minute(0),
	allDay(false),
	repeat(kOnce),
	remind(kNoReminder),
	color(0)
{
}


bool
Appointment::operator==(const Appointment& other) const
{
	return day == other.day && hour == other.hour && minute == other.minute
		&& allDay == other.allDay && repeat == other.repeat
		&& remind == other.remind && color == other.color
		&& text == other.text;
}


bool
Appointment::IsOn(const Day& when) const
{
	if (when < day)
		return false;
	const int last = std::min(day.day, days_in_month(when.year, when.month));
	switch (repeat) {
		case kEveryWeek:
			return (day_number(when) - day_number(day)) % 7 == 0;
		case kEveryMonth:
			return when.day == last;
		case kEveryYear:
			return when.month == day.month && when.day == last;
		default:
			return when == day;
	}
}


time_t
Appointment::StartOn(const Day& when) const
{
	struct tm parts = {};
	parts.tm_year = when.year - 1900;
	parts.tm_mon = when.month - 1;
	parts.tm_mday = when.day;
	parts.tm_hour = allDay ? kAllDayHour : hour;
	parts.tm_min = allDay ? 0 : minute;
	parts.tm_isdst = -1;
	return mktime(&parts);
}


bool
is_earlier(const Appointment& one, const Appointment& other)
{
	if (one.allDay != other.allDay)
		return one.allDay;
	if (!one.allDay && (one.hour != other.hour || one.minute != other.minute))
		return one.hour * 60 + one.minute < other.hour * 60 + other.minute;
	return one.text < other.text;
}


std::vector<size_t>
on_day(const Appointments& all, const Day& day)
{
	std::vector<size_t> found;
	for (size_t i = 0; i < all.size(); i++) {
		if (all[i].IsOn(day))
			found.push_back(i);
	}
	std::stable_sort(found.begin(), found.end(),
		[&all](size_t one, size_t other) {
			return is_earlier(all[one], all[other]);
		});
	return found;
}


bool
next_day(const Appointment& appointment, const Day& from, Day* next)
{
	const Day& first = appointment.day;
	if (!(first < from)) {
		*next = first;
		return true;
	}
	switch (appointment.repeat) {
		case kEveryWeek:
		{
			const int32_t gap = (day_number(from) - day_number(first)) % 7;
			*next = day_of_number(day_number(from) + (7 - gap) % 7);
			return true;
		}
		case kEveryMonth:
		case kEveryYear:
		{
			const int step = appointment.repeat == kEveryMonth ? 1 : 12;
			const int months = (from.year - first.year) * 12
				+ from.month - first.month;
			int count = months - months % step;
			*next = add_months(first, count);
			if (*next < from)
				*next = add_months(first, count + step);
			return true;
		}
		default:
			return false;
	}
}


std::vector<Occurrence>
due_reminders(const Appointments& all, time_t from, time_t to)
{
	std::vector<Occurrence> due;
	const Day today = day_of_time(to);
	for (size_t i = 0; i < all.size(); i++) {
		const Appointment& appointment = all[i];
		if (appointment.remind == kNoReminder)
			continue;
		// Every time that it can be about, from today on.
		Day day = today;
		while (next_day(appointment, day, &day)) {
			const time_t when = appointment.StartOn(day)
				- (time_t)appointment.remind * 60;
			if (when > to)
				break;
			if (when > from) {
				const Occurrence occurrence = { i, day };
				due.push_back(occurrence);
			}
			day = day_of_number(day_number(day) + 1);
		}
	}
	return due;
}
