/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The files of A-Book.
 */


#include "ABook.h"

#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>
#include <String.h>

#include <R5UI.h>

#include <stdlib.h>
#include <string.h>

#include <algorithm>


const char* const kSignature = "application/x-a-book-application";
const char* const kDeskbarSignature = "application/x-vnd.R5-ABookDeskbar";
const char* const kDeskbarFile = "abook_deskbar";
const char* const kRemindArgument = "--remind";

static const char* const kDatesFile = "dates.a-book";
static const char* const kSettingsFile = "a-book.settings";
static const char* const kRemindedFile = "a-book.reminded";

static const char* const kWatchField = "WATCHDATES";
static const char* const kMinutesField = "MINBEFORE";
static const char* const kFrameField = "MAINWINRECT";

static const int32 kLongestReminder = 60 * 24 * 366;
static const off_t kLargestFile = 32 * 1024 * 1024;


static BString
settings_path(const char* name)
{
	BPath folder;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &folder, true) != B_OK
		|| folder.Append(name) != B_OK) {
		return "";
	}
	return folder.Path();
}


static status_t
read_message(const char* name, BMessage* message)
{
	BFile file(settings_path(name), B_READ_ONLY);
	status_t status = file.InitCheck();
	off_t size = 0;
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status == B_OK && size > kLargestFile)
		status = B_BAD_DATA;
	return status == B_OK ? message->Unflatten(&file) : status;
}


static status_t
write_message(const char* name, const BMessage& message)
{
	BMallocIO flat;
	const status_t status = message.Flatten(&flat);
	return status == B_OK ? r5_replace_file(settings_path(name),
		flat.Buffer(), flat.BufferLength()) : status;
}


// #pragma mark - Settings


Settings::Settings()
	:
	remind(true),
	minutesBefore(60)
{
}


void
Settings::Load()
{
	BMessage saved;
	if (read_message(kSettingsFile, &saved) != B_OK)
		return;
	remind = saved.GetBool(kWatchField, remind);
	minutesBefore = saved.GetInt32(kMinutesField, minutesBefore);
	if (minutesBefore < kNoReminder || minutesBefore > kLongestReminder)
		minutesBefore = 60;
	frame = saved.GetRect(kFrameField, frame);
}


status_t
Settings::Save() const
{
	// What else A-Book 1.1 had in there stays.
	BMessage saved;
	read_message(kSettingsFile, &saved);
	saved.SetBool(kWatchField, remind);
	saved.SetInt32(kMinutesField, minutesBefore);
	saved.SetRect(kFrameField, frame);
	return write_message(kSettingsFile, saved);
}


// #pragma mark - appointments


void
add_appointment(BMessage& message, const Appointment& appointment)
{
	// The month of A-Book counts from 0.
	message.AddInt16("day", appointment.day.day);
	message.AddInt16("month", appointment.day.month - 1);
	message.AddInt16("year", appointment.day.year);
	message.AddInt16("hour", appointment.hour);
	message.AddInt16("minute", appointment.minute);
	message.AddString("note", appointment.text.c_str());
	message.AddBool("allDay", appointment.allDay);
	message.AddInt32("repeat", appointment.repeat);
	message.AddInt32("remind", appointment.remind);
	message.AddInt32("color", appointment.color);
}


bool
get_appointment(const BMessage& message, int32 index, int32 defaultRemind,
	Appointment* appointment)
{
	Appointment found;
	found.day.day = message.GetInt16("day", index, 0);
	found.day.month = message.GetInt16("month", index, -1) + 1;
	found.day.year = message.GetInt16("year", index, 0);
	if (!is_valid(found.day))
		return false;
	found.hour = std::max(0, std::min(23,
		(int)message.GetInt16("hour", index, 0)));
	found.minute = std::max(0, std::min(59,
		(int)message.GetInt16("minute", index, 0)));
	found.text = message.GetString("note", index, "");
	found.allDay = message.GetBool("allDay", index, false);
	const int32 repeat = message.GetInt32("repeat", index, kOnce);
	if (repeat > kOnce && repeat < kRepeatCount)
		found.repeat = (repeat_kind)repeat;
	found.remind = message.GetInt32("remind", index, defaultRemind);
	if (found.remind < kNoReminder || found.remind > kLongestReminder)
		found.remind = defaultRemind;
	found.color = std::max((int32)0, message.GetInt32("color", index, 0));
	*appointment = found;
	return true;
}


status_t
load_appointments(Appointments* appointments)
{
	appointments->clear();
	BMessage saved;
	const status_t status = read_message(kDatesFile, &saved);
	if (status != B_OK)
		return status;
	Settings settings;
	settings.Load();
	type_code type;
	int32 count = 0;
	saved.GetInfo("day", &type, &count);
	for (int32 i = 0; i < count; i++) {
		Appointment appointment;
		if (get_appointment(saved, i, settings.minutesBefore, &appointment))
			appointments->push_back(appointment);
	}
	return B_OK;
}


status_t
save_appointments(const Appointments& appointments)
{
	BMessage message;
	for (size_t i = 0; i < appointments.size(); i++)
		add_appointment(message, appointments[i]);
	return write_message(kDatesFile, message);
}


void
keep_damaged_file()
{
	BString name(kDatesFile);
	name << ".damaged";
	BEntry(settings_path(kDatesFile)).Rename(name, true);
}


// #pragma mark - reminders


time_t
last_reminded()
{
	BFile file(settings_path(kRemindedFile), B_READ_ONLY);
	char text[32];
	const ssize_t size = file.InitCheck() == B_OK
		? file.Read(text, sizeof(text) - 1) : 0;
	const time_t now = time(NULL);
	time_t last = 0;
	if (size > 0) {
		text[size] = '\0';
		last = (time_t)strtoll(text, NULL, 10);
	}
	// None yet, or from before the clock was set right.
	return last <= 0 || last > now ? now - 120 : last;
}


status_t
set_last_reminded(time_t when)
{
	BString text;
	text << (int64)when;
	return r5_replace_file(settings_path(kRemindedFile), text.String(),
		text.Length());
}
