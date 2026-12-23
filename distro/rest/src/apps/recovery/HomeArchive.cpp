/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "HomeArchive.h"

#include <dirent.h>
#include <errno.h>
#include <new>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>

#include <Entry.h>
#include <fs_info.h>
#include <Message.h>
#include <StringList.h>

#include "ProgressReporter.h"


using BArchiveKit::BArchiveWriter;


// The largest file FAT holds is one byte less than 4 GB.
static const off_t kMaxFatFile = 4LL * 1024 * 1024 * 1024 - 1;
// What a zip needs besides the data of one file: its attributes (64 KB at
// most), headers, and what deflate adds to data it cannot make smaller.
static const off_t kEntryRoom = 256 * 1024;
static const off_t kMaxFileInFat = kMaxFatFile - 64LL * 1024 * 1024;
// The Archive Kit's zip add-on opens no zip with more entries.
static const int32 kMaxEntries = 100000;
// The entry in the directory at the end of a zip, without the path.
static const off_t kDirectoryEntrySize = 128;


static bool
is_fat(const char* folder)
{
	fs_info info;
	return fs_stat_dev(dev_for_path(folder), &info) == B_OK
		&& strcmp(info.fsh_name, "fat") == 0;
}


// The names in a folder, or the error that stopped the reading.
static status_t
read_folder(const char* path, BStringList& names)
{
	DIR* dir = opendir(path);
	if (dir == NULL)
		return errno;
	status_t status = B_OK;
	errno = 0;
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") != 0
			&& strcmp(entry->d_name, "..") != 0
			&& !names.Add(entry->d_name)) {
			status = B_NO_MEMORY;
			break;
		}
		errno = 0;
	}
	if (status == B_OK)
		status = errno;
	closedir(dir);
	return status;
}


HomeArchive::HomeArchive(const char* folder, const char* name,
	ProgressReporter* reporter, const CopyEngine::EntryFilter* filter)
	:
	fFolder(folder),
	fName(name),
	fReporter(reporter),
	fFilter(filter),
	fLimited(is_fat(folder)),
	fWriter(NULL),
	fNumber(0),
	fEntries(0),
	fDirectorySize(0),
	fAttributesLeftOut(0)
{
}


HomeArchive::~HomeArchive()
{
	// A zip that was not finished is removed.
	delete fWriter;
}


status_t
HomeArchive::Write(const char* home)
{
	status_t status = _NextPart();
	if (status == B_OK)
		status = _Add(home, "");
	if (status == B_OK)
		status = _FinishPart();
	return status;
}


status_t
HomeArchive::FindTooLarge(const char* folder, const char* home,
	const CopyEngine::EntryFilter* filter, BString& path)
{
	if (!is_fat(folder))
		return B_ENTRY_NOT_FOUND;

	// "path" is where the search is now.
	BString current(home);
	if (!path.IsEmpty())
		current << '/' << path;
	BStringList names;
	status_t status = read_folder(current.String(), names);
	if (status != B_OK)
		return status;
	BString parent(path);
	for (int32 i = 0; i < names.CountStrings(); i++) {
		path = parent;
		if (!path.IsEmpty())
			path << '/';
		path << names.StringAt(i);
		BString full(home);
		full << '/' << path;
		struct stat st;
		if (lstat(full.String(), &st) != 0)
			return errno;
		if (!filter->ShouldCopyEntry(BEntry(full.String()), path.String(),
				st)) {
			continue;
		}
		if (S_ISREG(st.st_mode) && st.st_size > kMaxFileInFat)
			return B_OK;
		if (S_ISDIR(st.st_mode)) {
			status = FindTooLarge(folder, home, filter, path);
			if (status != B_ENTRY_NOT_FOUND)
				return status;
		}
	}
	path = parent;
	return B_ENTRY_NOT_FOUND;
}


/*!	The entry at \a path and what is in it. \a relative is its place in the
	home, "" for the home itself.
*/
status_t
HomeArchive::_Add(const BString& path, const BString& relative)
{
	struct stat st;
	if (lstat(path.String(), &st) != 0)
		return errno;
	BEntry entry(path.String());
	status_t status = entry.InitCheck();
	if (status != B_OK)
		return status;
	if (!fFilter->ShouldCopyEntry(entry, relative.String(), st))
		return B_OK;

	BString inArchive(fName);
	if (!relative.IsEmpty())
		inArchive << '/' << relative;
	bool isFolder = S_ISDIR(st.st_mode);
	status = _MakeRoom(S_ISREG(st.st_mode) ? st.st_size : 0,
		inArchive.String());
	if (status == B_OK) {
		status = isFolder ? fWriter->AddFolder(entry, inArchive.String())
			: fWriter->AddEntry(entry, inArchive.String());
	}
	if (status != B_OK) {
		syslog(LOG_ERR, "Recovery: %s does not go in the zip: %s\n",
			path.String(), strerror(status));
		return status;
	}
	fReporter->ItemsWritten(1, S_ISREG(st.st_mode) ? st.st_size : 0,
		relative.String(), fPartPath.String());
	if (!isFolder)
		return B_OK;

	BStringList names;
	status = read_folder(path.String(), names);
	for (int32 i = 0; status == B_OK && i < names.CountStrings(); i++) {
		BString child(path);
		child << '/' << names.StringAt(i);
		BString childRelative(relative);
		if (!childRelative.IsEmpty())
			childRelative << '/';
		childRelative << names.StringAt(i);
		status = _Add(child, childRelative);
	}
	return status;
}


/*!	Starts the next zip when one more file of \a size does not fit in this
	one.
*/
status_t
HomeArchive::_MakeRoom(off_t size, const char* path)
{
	off_t directoryEntry = kDirectoryEntrySize + strlen(path);
	bool full = fEntries >= kMaxEntries;
	if (fLimited && fEntries > 0) {
		struct stat st;
		if (stat(fPartPath.String(), &st) != 0)
			return errno;
		// Deflate adds at most 5 bytes per 16 KB.
		full = full || st.st_size + size + size / 1024 + kEntryRoom
			+ fDirectorySize + directoryEntry > kMaxFatFile;
	}
	if (full) {
		status_t status = _FinishPart();
		if (status == B_OK)
			status = _NextPart();
		if (status != B_OK)
			return status;
	}
	fEntries++;
	fDirectorySize += directoryEntry;
	return B_OK;
}


status_t
HomeArchive::_NextPart()
{
	// Fast: the drive is slower than the processor, and most of what is
	// large in a home, photos and films, does not get smaller.
	BMessage options;
	options.AddInt32(B_ARCHIVE_LEVEL_OPTION, BArchiveKit::B_ARCHIVE_LEVEL_FAST);
	options.AddBool(B_ARCHIVE_ATTRIBUTES_OPTION, true);

	// Two people can have the same name: a name that exists is never used.
	status_t status = B_FILE_EXISTS;
	while (status == B_FILE_EXISTS) {
		fNumber++;
		fPartPath = fFolder;
		fPartPath << '/' << fName;
		if (fNumber > 1)
			fPartPath << ' ' << fNumber;
		fPartPath << ".zip";
		fWriter = new(std::nothrow) BArchiveWriter(fPartPath.String(), "zip",
			&options);
		status = fWriter != NULL ? fWriter->InitCheck() : B_NO_MEMORY;
		if (status != B_OK) {
			delete fWriter;
			fWriter = NULL;
		}
	}
	fEntries = 0;
	fDirectorySize = 0;
	return status;
}


status_t
HomeArchive::_FinishPart()
{
	status_t status = fWriter->Finish();
	fAttributesLeftOut += fWriter->CountAttributesLeftOut();
	delete fWriter;
	fWriter = NULL;
	syslog(status == B_OK ? LOG_INFO : LOG_ERR, "Recovery: %s with %" B_PRId32
		" entries: %s\n", fPartPath.String(), fEntries, strerror(status));
	return status;
}
