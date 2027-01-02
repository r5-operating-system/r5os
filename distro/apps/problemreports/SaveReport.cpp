/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SaveReport.h"

#include <AppFileInfo.h>
#include <AppMisc.h>
#include <File.h>
#include <FindDirectory.h>
#include <image.h>
#include <OS.h>
#include <Path.h>
#include <Roster.h>
#include <StringList.h>

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ReportFormat.h"


extern char** environ;

static const bigtime_t kDebuggerTimeout = 60 * 1000000LL;
static const off_t kMaxDebuggerReport = 8 * 1024 * 1024;


static BString
version_of(const char* path)
{
	BString text;
	BFile file(path, B_READ_ONLY);
	BAppFileInfo info(&file);
	version_info version;
	if (info.GetVersionInfo(&version, B_APP_VERSION_KIND) != B_OK)
		return text;
	text << version.major << "." << version.middle;
	if (version.minor != 0)
		text << "." << version.minor;
	return text;
}


// The Debugger's own report of the team, which ends the team as well.
static bool
debugger_report(team_id team, const BString& path, BString& _text)
{
	BString target("--save-report=");
	target << path;
	BString teamText;
	teamText << team;
	const char* arguments[] = { "/boot/system/apps/Debugger", target.String(),
		"--team", teamText.String(), NULL };
	const thread_id thread = load_image(4, arguments, (const char**)environ);
	if (thread < 0 || resume_thread(thread) != B_OK)
		return false;
	status_t result;
	if (wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT, kDebuggerTimeout,
			&result) != B_OK) {
		kill_team(thread);
		return false;
	}

	BFile file(path.String(), B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0
		|| size > kMaxDebuggerReport) {
		return false;
	}
	char* buffer = _text.LockBuffer(size);
	const ssize_t bytes = buffer != NULL ? file.Read(buffer, size) : 0;
	_text.UnlockBuffer(bytes > 0 ? bytes : 0);
	return bytes > 0;
}


static BString
function_of_thread(const BString& report, thread_id thread)
{
	BString marker("\tthread ");
	marker << thread << ":";
	BString function;
	int32 position = report.FindFirst(marker);
	if (position < 0)
		return function;
	position = report.FindFirst('\n', position);
	while (position >= 0) {
		position++;
		int32 end = report.FindFirst('\n', position);
		if (end < 0)
			break;
		BString line;
		report.CopyInto(line, position, end - position);
		if (line.StartsWith("\tthread ") || line.FindFirst("Registers:") >= 0)
			break;
		if (line.StartsWith("\t\t0") && function_of_stack_line(line, function))
			break;
		position = end;
	}
	return function;
}


int
save_report_of_team(int argc, char** argv)
{
	if (argc < 5)
		return 1;
	const team_id team = strtol(argv[2], NULL, 10);
	const thread_id thread = strtol(argv[3], NULL, 10);
	bool always = false;
	bool open = false;
	for (int i = 5; i < argc; i++) {
		always |= strcmp(argv[i], "--always") == 0;
		open |= strcmp(argv[i], "--open") == 0;
	}

	BPath home;
	report_settings settings;
	if (find_directory(B_USER_DIRECTORY, &home) == B_OK) {
		read_report_settings(report_settings_path(home.Path()).String(),
			geteuid(), settings);
	}

	BString saved;
	BString folder;
	if ((settings.save || always) && person_report_folder(folder) == B_OK) {
		report_header header;
		char program[B_PATH_NAME_LENGTH];
		if (BPrivate::get_app_path(team, program) == B_OK) {
			header.program = program;
			header.version = version_of(program);
		} else
			header.program = "program";
		header.when = time(NULL);
		header.system = running_system();
		header.reason = argv[4];

		BString path(folder);
		path << "/.debugger-" << team;
		BString report;
		if (!debugger_report(team, path, report))
			report = "The Debugger could not write its part.\n";
		unlink(path.String());
		header.where = function_of_thread(report, thread);

		BString text;
		write_report_header(header, text);
		text << report;
		append_system_log(text);
		save_report(folder.String(), header, text, &saved);
		prune_reports(folder.String(), settings.days);
	}

	// Nobody else ends the program when the Debugger did not get that far.
	kill_team(team);

	if (open && !saved.IsEmpty()) {
		const char* arguments[] = { saved.String(), NULL };
		be_roster->Launch(REPORT_APP_SIGNATURE, 1, arguments);
	}
	return saved.IsEmpty() && (settings.save || always) ? 1 : 0;
}
