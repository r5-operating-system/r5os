/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef REPORT_FORMAT_H
#define REPORT_FORMAT_H


#include <String.h>
#include <SupportDefs.h>

#include <sys/types.h>
#include <time.h>

class BMessage;


// What a problem report looks like, and where it is. Problem Reports and
// debug_server both use this file. A report is a text: a first line, lines
// "Name: value", an empty line, and then the stack, the parts of the program
// and the system log.


#define REPORT_APP_NAME			"ProblemReports"
#define REPORT_APP_PATH			"/boot/system/apps/" REPORT_APP_NAME
#define REPORT_APP_SIGNATURE	"application/x-vnd.R5-ProblemReports"
#define REPORT_SUFFIX			".report"
#define REPORT_KERNEL			"kernel"
	// the program of a report about the kernel itself

static const int32 kDefaultReportDays = 30;
static const int32 kMaxReports = 200;
	// in one folder, so that a program that stops again and again cannot fill
	// the disk


struct report_header {
	BString	program;		// the path, or REPORT_KERNEL
	BString	version;
	BString	system;
	BString	reason;			// in the words of debug_server
	BString	where;			// the function
	time_t	when;

	report_header() : when(0) {}
};


struct report_settings {
	bool	save;
	int32	days;			// 0: reports stay

	report_settings() : save(true), days(kDefaultReportDays) {}
};


// The reports about programs of the system itself. Only root writes there.
status_t	system_report_folder(BString& _path);
// The reports of the person this program runs as; made when it is missing.
status_t	person_report_folder(BString& _path);

// The settings file of a person whose home is "home". It belongs to that
// person, so root does not follow a link and reads no more than it needs.
BString		report_settings_path(const char* home);
status_t	read_report_settings(const char* path, uid_t owner,
				report_settings& _settings, BMessage* _all = NULL);

void		write_report_header(const report_header& header, BString& out);
// False when "text" does not start with a header.
bool		read_report_header(const char* text, report_header& _header);

BString		running_system();
// The function in the first line of a stack that says something: not
// debugger() or abort(), which the fault went through. "line" is one line of
// debug_server's own stack or of the Debugger's report.
bool		function_of_stack_line(const BString& line, BString& _function);

// The last lines of the system log.
void		append_system_log(BString& out);

status_t	save_report(const char* folder, const report_header& header,
				const BString& text, BString* _path = NULL);
// Removes reports older than "days" (0: none), and the oldest above
// kMaxReports.
void		prune_reports(const char* folder, int32 days);


#endif	// REPORT_FORMAT_H
