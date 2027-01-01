/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One person's home as zip files, for a USB drive that cannot hold
 * attributes, links or every file name (FAT, exFAT). Made with the Archive
 * Kit (R5Archive.h) and its option "attributes"; Expander puts everything
 * back.
 */
#ifndef HOME_ARCHIVE_H
#define HOME_ARCHIVE_H


#include <String.h>

#include <R5Archive.h>

#include "CopyEngine.h"


class HomeArchive {
public:
	// "folder" is on the drive; "name" is the name of the zip and of the
	// folder in it. On FAT, where a file ends at 4 GB, a home is split over
	// "name.zip", "name 2.zip" and so on, each a whole zip of its own.
								HomeArchive(const char* folder,
									const char* name,
									ProgressReporter* reporter,
									const CopyEngine::EntryFilter* filter);
								~HomeArchive();

			status_t			Write(const char* home);
			int32				CountAttributesLeftOut() const
									{ return fAttributesLeftOut; }

	// The first file under "home" that is too large for a zip on the volume
	// of "folder", relative to "home"; B_ENTRY_NOT_FOUND when all fit.
	static	status_t			FindTooLarge(const char* folder,
									const char* home,
									const CopyEngine::EntryFilter* filter,
									BString& path);

private:
			status_t			_Add(const BString& path,
									const BString& relative);
			status_t			_MakeRoom(off_t size, const char* path);
			status_t			_NextPart();
			status_t			_FinishPart();

private:
			BString				fFolder;
			BString				fName;
			ProgressReporter*	fReporter;
			const CopyEngine::EntryFilter* fFilter;
			bool				fLimited;	// files end at 4 GB
			BArchiveKit::BArchiveWriter* fWriter;
			BString				fPartPath;
			int32				fNumber;
			int32				fEntries;	// in this part
			off_t				fDirectorySize;	// of this part, about
			int32				fAttributesLeftOut;
};


#endif	// HOME_ARCHIVE_H
