/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ReportStore.h"

#include <Catalog.h>
#include <DataIO.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>

#include <R5Storage.h>

#include <algorithm>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Reports"


static const off_t kMaxReportBytes = 8 * 1024 * 1024;
static const size_t kHeaderBytes = 4096;


BString
Report::Name() const
{
	if (IsKernel())
		return "R5";
	BString name(header.program);
	name.Remove(0, name.FindLast('/') + 1);
	return name;
}


BString
Report::WhatHappened() const
{
	if (IsKernel())
		return B_TRANSLATE("The computer stopped and started again.");
	const BString& reason = header.reason;
	if (reason.IFindFirst("out of memory") >= 0
		|| reason.IFindFirst("bad_alloc") >= 0) {
		return B_TRANSLATE("It ran out of memory.");
	}
	if (reason.StartsWith("Debugger call"))
		return B_TRANSLATE("It ran into a check that failed.");
	if (reason.StartsWith("Segment violation")
		|| reason.StartsWith("General protection fault")
		|| reason.StartsWith("Alignment")) {
		return B_TRANSLATE("It used memory that was not its own.");
	}
	if (reason.StartsWith("Divide error"))
		return B_TRANSLATE("It divided a number by zero.");
	if (reason.StartsWith("Invalid opcode"))
		return B_TRANSLATE("It ran into code that the processor can't run.");
	return B_TRANSLATE("It ran into an error.");
}


BString
Report::SystemVersion() const
{
	// "r5-10140-2026.1-alpha1 Jan  2 2027 (x86_64)"
	int build;
	char version[64];
	if (sscanf(header.system.String(), "r5-%d-%63s", &build, version) != 2)
		return header.system;
	BString text(B_TRANSLATE("%version%, build %build%"));
	text.ReplaceFirst("%version%", version);
	BString number;
	number << build;
	text.ReplaceFirst("%build%", number);
	return text;
}


BString
Report::Title() const
{
	// In English: this one is for the people who repair R5.
	BString title(Name());
	title << " stopped";
	if (!header.where.IsEmpty())
		title << " in " << header.where;
	title.TruncateChars(120);
	return title;
}


// #pragma mark -


ReportStore::ReportStore()
{
	BPath home;
	if (find_directory(B_USER_DIRECTORY, &home) == B_OK) {
		fSettingsPath = report_settings_path(home.Path());
		read_report_settings(fSettingsPath.String(), geteuid(), fSettings,
			&fMessage);
	}
}


static bool
newer_report(const Report& a, const Report& b)
{
	if (a.header.when != b.header.when)
		return a.header.when > b.header.when;
	return a.path.Compare(b.path) > 0;
}


void
ReportStore::Load()
{
	std::vector<Report> reports;
	BString folder;
	if (person_report_folder(folder) == B_OK) {
		prune_reports(folder.String(), fSettings.days);
		_LoadFolder(folder.String(), false, reports);
	}
	BPath system;
	if (find_directory(B_SYSTEM_VAR_DIRECTORY, &system) == B_OK
		&& system.Append("problem-reports") == B_OK) {
		_LoadFolder(system.Path(), true, reports);
	}
	std::sort(reports.begin(), reports.end(), newer_report);

	fGroups.clear();
	for (size_t i = 0; i < reports.size(); i++) {
		size_t group = 0;
		while (group < fGroups.size() && fGroups[group].Newest().header.program
				!= reports[i].header.program) {
			group++;
		}
		if (group == fGroups.size())
			fGroups.push_back(ReportGroup());
		fGroups[group].reports.push_back(reports[i]);
	}
}


void
ReportStore::_LoadFolder(const char* folder, bool system,
	std::vector<Report>& reports)
{
	DIR* dir = opendir(folder);
	if (dir == NULL)
		return;
	BMessage hidden;
	while (struct dirent* entry = readdir(dir)) {
		const BString name(entry->d_name);
		if (name[0] == '.' || !name.EndsWith(REPORT_SUFFIX))
			continue;
		if (system && fMessage.HasString("hidden")) {
			bool found = false;
			BString other;
			for (int32 i = 0; !found
					&& fMessage.FindString("hidden", i, &other) == B_OK; i++) {
				found = other == name;
			}
			if (found) {
				hidden.AddString("hidden", name);
				continue;
			}
		}
		BString path(folder);
		path << "/" << name;
		Report report;
		if (ReadHeader(path.String(), report)) {
			report.system = system;
			reports.push_back(report);
		}
	}
	closedir(dir);

	// Names of reports that are gone need not be kept.
	if (system) {
		fMessage.RemoveName("hidden");
		fMessage.Append(hidden);
	}
}


/*static*/ bool
ReportStore::ReadHeader(const char* path, Report& _report)
{
	struct stat st;
	BFile file(path, B_READ_ONLY);
	char buffer[kHeaderBytes + 1];
	if (file.InitCheck() != B_OK || file.GetStat(&st) != B_OK
		|| !S_ISREG(st.st_mode)) {
		return false;
	}
	const ssize_t bytes = file.Read(buffer, kHeaderBytes);
	if (bytes <= 0)
		return false;
	buffer[bytes] = '\0';
	_report.path = path;
	_report.size = st.st_size;
	_report.system = st.st_uid == 0;
	return read_report_header(buffer, _report.header);
}


/*static*/ status_t
ReportStore::ReadText(const Report& report, BString& _text)
{
	BFile file(report.path.String(), B_READ_ONLY);
	off_t size;
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	size = std::min(size, kMaxReportBytes);
	char* buffer = _text.LockBuffer(size);
	if (buffer == NULL)
		return B_NO_MEMORY;
	const ssize_t bytes = file.Read(buffer, size);
	_text.UnlockBuffer(bytes > 0 ? bytes : 0);
	return bytes < 0 ? bytes : B_OK;
}


status_t
ReportStore::Remove(const ReportGroup& group)
{
	status_t status = B_OK;
	bool changed = false;
	for (size_t i = 0; i < group.reports.size(); i++) {
		const Report& report = group.reports[i];
		if (!report.system) {
			if (unlink(report.path.String()) != 0 && errno != ENOENT)
				status = errno;
			continue;
		}
		BString name(report.path);
		name.Remove(0, name.FindLast('/') + 1);
		fMessage.AddString("hidden", name);
		changed = true;
	}
	if (changed) {
		const status_t saved = _Save();
		if (status == B_OK)
			status = saved;
	}
	return status;
}


status_t
ReportStore::SetSettings(const report_settings& settings)
{
	fSettings = settings;
	return _Save();
}


BRect
ReportStore::WindowFrame() const
{
	return fMessage.GetRect("frame", BRect());
}


void
ReportStore::SetWindowFrame(BRect frame)
{
	if (frame == WindowFrame())
		return;
	fMessage.RemoveName("frame");
	fMessage.AddRect("frame", frame);
	_Save();
}


status_t
ReportStore::_Save()
{
	fMessage.what = 'prob';
	fMessage.RemoveName("save");
	fMessage.RemoveName("days");
	fMessage.AddBool("save", fSettings.save);
	fMessage.AddInt32("days", fSettings.days);
	BMallocIO data;
	const status_t status = fMessage.Flatten(&data);
	if (status != B_OK)
		return status;
	return r5_save_file(fSettingsPath.String(), data.Buffer(),
		data.BufferLength(), 0600);
}
