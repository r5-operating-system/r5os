/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ReportFormat.h"

#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>

#include <R5Storage.h>

#include <algorithm>
#include <cxxabi.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <utility>
#include <vector>


static const char* const kFirstLine = "R5 problem report";
static const char* const kSystemLog = "/boot/system/var/log/syslog";
static const off_t kLogBytes = 12 * 1024;
static const off_t kMaxSettingsBytes = 64 * 1024;


static status_t
report_folder(directory_which base, mode_t mode, BString& _path)
{
	BPath path;
	status_t status = find_directory(base, &path, true);
	if (status == B_OK)
		status = path.Append("problem-reports");
	if (status != B_OK)
		return status;
	if (mkdir(path.Path(), mode) != 0 && errno != EEXIST)
		return errno;
	struct stat st;
	if (lstat(path.Path(), &st) != 0)
		return errno;
	if (!S_ISDIR(st.st_mode))
		return B_NOT_A_DIRECTORY;
	_path = path.Path();
	return B_OK;
}


status_t
system_report_folder(BString& _path)
{
	return report_folder(B_SYSTEM_VAR_DIRECTORY, 0755, _path);
}


status_t
person_report_folder(BString& _path)
{
	return report_folder(B_USER_VAR_DIRECTORY, 0700, _path);
}


BString
report_settings_path(const char* home)
{
	BString path(home);
	path << "/config/settings/Problem Reports";
	return path;
}


status_t
read_report_settings(const char* path, uid_t owner, report_settings& _settings,
	BMessage* _all)
{
	const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return errno;
	struct stat st;
	status_t status = B_BAD_DATA;
	BMessage message;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == owner
		&& st.st_size > 0 && st.st_size <= kMaxSettingsBytes) {
		std::vector<char> data(st.st_size);
		if (read(fd, &data[0], data.size()) == (ssize_t)data.size()) {
			BMemoryIO stream(&data[0], data.size());
			status = message.Unflatten(&stream);
		}
	}
	close(fd);
	if (status != B_OK)
		return status;

	_settings.save = message.GetBool("save", true);
	_settings.days = std::max((int32)0,
		message.GetInt32("days", kDefaultReportDays));
	if (_all != NULL)
		*_all = message;
	return B_OK;
}


static void
add_line(BString& out, const char* name, const BString& value)
{
	if (value.IsEmpty())
		return;
	BString line(value);
	line.ReplaceAll('\n', ' ');
	line.ReplaceAll('\r', ' ');
	out << name << ": " << line << "\n";
}


void
write_report_header(const report_header& header, BString& out)
{
	out << kFirstLine << "\n";
	add_line(out, "Program", header.program);
	add_line(out, "Version", header.version);
	char date[64];
	struct tm when;
	localtime_r(&header.when, &when);
	strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &when);
	out << "Time: " << (int64)header.when << " (" << date << ")\n";
	add_line(out, "System", header.system);
	add_line(out, "Reason", header.reason);
	add_line(out, "Where", header.where);
	out << "\n";
}


bool
read_report_header(const char* text, report_header& _header)
{
	const size_t length = strlen(kFirstLine);
	if (strncmp(text, kFirstLine, length) != 0 || text[length] != '\n')
		return false;
	text += length + 1;
	while (*text != '\0' && *text != '\n') {
		const char* end = strchr(text, '\n');
		if (end == NULL)
			end = text + strlen(text);
		const BString line(text, end - text);
		const int32 colon = line.FindFirst(": ");
		if (colon > 0) {
			BString name, value;
			line.CopyInto(name, 0, colon);
			line.CopyInto(value, colon + 2, line.Length());
			if (name == "Program")
				_header.program = value;
			else if (name == "Version")
				_header.version = value;
			else if (name == "System")
				_header.system = value;
			else if (name == "Reason")
				_header.reason = value;
			else if (name == "Where")
				_header.where = value;
			else if (name == "Time")
				_header.when = (time_t)strtoll(value.String(), NULL, 10);
		}
		text = *end == '\n' ? end + 1 : end;
	}
	return !_header.program.IsEmpty();
}


BString
running_system()
{
	struct utsname name;
	BString system;
	if (uname(&name) == 0) {
		// The revision alone: the date behind it does not fit in the field.
		system = name.version;
		const int32 space = system.FindFirst(' ');
		if (space >= 0)
			system.Truncate(space);
		system << " (" << name.machine << ")";
	}
	return system;
}


bool
function_of_stack_line(const BString& line, BString& _function)
{
	// The Debugger writes "<frame> <address> <function> + 0x4c" with tabs,
	// debug_server "<library> <function> + 0x4c" after the addresses.
	int32 start = line.FindFirst("> ");
	if (start >= 0)
		start += 2;
	else {
		start = line.FindLast("\t");
		if (start < 0)
			return false;
		start++;
	}
	BString function;
	line.CopyInto(function, start, line.Length() - start);
	const int32 offset = function.FindLast(" + ");
	if (offset >= 0)
		function.Truncate(offset);
	function.Trim();
	if (function.StartsWith("_Z")) {
		// debug_server writes the names as the compiler made them, some with
		// ".localalias" and the like behind them
		const int32 dot = function.FindFirst('.');
		if (dot >= 0)
			function.Truncate(dot);
		int status;
		char* readable = abi::__cxa_demangle(function.String(), NULL, NULL,
			&status);
		if (readable != NULL)
			function = readable;
		free(readable);
	}

	// Nothing that a person can look up: no name, a file, or the way that
	// every failed check takes.
	static const char* const kSkipped[] = { "?", "/", "0x", "(", "debugger",
		"abort", "raise", "panic", "__assert", "_kern_", "__pthread_kill",
		"__cxa_", "__cxxabiv1", "__gnu_cxx::", "std::terminate",
		"std::__throw", "commpage",
		// the way into the kernel debugger
		"arch_debug_", "debug_call_with", "kernel_debugger", "invoke_",
		"stack_trace", "execute_debugger", "evaluate_" };
	if (function.IsEmpty())
		return false;
	for (size_t i = 0; i < B_COUNT_OF(kSkipped); i++) {
		if (function.StartsWith(kSkipped[i]))
			return false;
	}
	_function = function;
	return true;
}


void
append_system_log(BString& out)
{
	const int fd = open(kSystemLog, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	struct stat st;
	if (fstat(fd, &st) == 0) {
		const off_t start = std::max((off_t)0, st.st_size - kLogBytes);
		std::vector<char> data(kLogBytes);
		const ssize_t bytes = pread(fd, &data[0], data.size(), start);
		size_t from = 0;
		// a whole line first
		while (start > 0 && bytes > 0 && from < (size_t)bytes
			&& data[from++] != '\n') {
		}
		if (bytes > 0 && from < (size_t)bytes) {
			std::replace(data.begin(), data.begin() + bytes, '\0', ' ');
			out << "\nSystem log:\n";
			out.Append(&data[from], bytes - from);
		}
	}
	close(fd);
}


status_t
save_report(const char* folder, const report_header& header,
	const BString& text, BString* _path)
{
	BString name(header.program);
	const int32 slash = name.FindLast('/');
	if (slash >= 0)
		name.Remove(0, slash + 1);
	if (name.IsEmpty())
		name = "program";
	name.Truncate(100);

	char date[32];
	struct tm when;
	localtime_r(&header.when, &when);
	strftime(date, sizeof(date), "%Y%m%d-%H%M%S", &when);

	BString path;
	struct stat st;
	for (int32 i = 1;; i++) {
		path = folder;
		path << "/" << name << "-" << date;
		if (i > 1)
			path << "-" << i;
		path << REPORT_SUFFIX;
		if (lstat(path.String(), &st) != 0)
			break;
		if (i == 100)
			return B_FILE_EXISTS;
	}
	const mode_t mode = geteuid() == 0 ? 0644 : 0600;
	const status_t status = r5_save_file(path.String(), text.String(),
		text.Length(), mode);
	if (status == B_OK && _path != NULL)
		*_path = path;
	return status;
}


void
prune_reports(const char* folder, int32 days)
{
	DIR* dir = opendir(folder);
	if (dir == NULL)
		return;
	typedef std::pair<time_t, std::string> Report;
	std::vector<Report> reports;
	while (struct dirent* entry = readdir(dir)) {
		const BString name(entry->d_name);
		if (!name.EndsWith(REPORT_SUFFIX))
			continue;
		BString path(folder);
		path << "/" << name;
		struct stat st;
		if (lstat(path.String(), &st) == 0 && S_ISREG(st.st_mode))
			reports.push_back(Report(st.st_mtime, path.String()));
	}
	closedir(dir);

	std::sort(reports.begin(), reports.end());
	const time_t oldest = days > 0 ? time(NULL) - (time_t)days * 24 * 3600 : 0;
	size_t left = reports.size();
	for (size_t i = 0; i < reports.size(); i++) {
		if (left <= (size_t)kMaxReports
			&& (days == 0 || reports[i].first >= oldest)) {
			break;
		}
		unlink(reports[i].second.c_str());
		left--;
	}
}
