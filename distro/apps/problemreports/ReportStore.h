/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef REPORT_STORE_H
#define REPORT_STORE_H


#include <Message.h>
#include <String.h>

#include <vector>

#include "ReportFormat.h"


struct Report {
	BString			path;
	report_header	header;
	off_t			size;
	bool			system;			// only root can remove the file

	bool			IsKernel() const
						{ return header.program == REPORT_KERNEL; }
	BString			Name() const;
	BString			WhatHappened() const;
	BString			SystemVersion() const;
					// Without names of people and folders: it goes into the
					// title of a report on the web.
	BString			Title() const;
};


// The reports of one program, the newest first.
struct ReportGroup {
	std::vector<Report>	reports;

	const Report&	Newest() const { return reports[0]; }
};


class ReportStore {
public:
								ReportStore();

			void				Load();
			const std::vector<ReportGroup>& Groups() const
									{ return fGroups; }

			// A report of the system stays on the disk for the other people
			// here, and is no longer shown to this one.
			status_t			Remove(const ReportGroup& group);

			const report_settings& Settings() const { return fSettings; }
			status_t			SetSettings(const report_settings& settings);
			BRect				WindowFrame() const;
			void				SetWindowFrame(BRect frame);

	static	status_t			ReadText(const Report& report, BString& _text);
	static	bool				ReadHeader(const char* path, Report& _report);

private:
			void				_LoadFolder(const char* folder, bool system,
									std::vector<Report>& reports);
			status_t			_Save();

			std::vector<ReportGroup> fGroups;
			report_settings		fSettings;
			BMessage			fMessage;
			BString				fSettingsPath;
};


#endif	// REPORT_STORE_H
