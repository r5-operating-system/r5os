/*
 * Copyright 2003-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jonas Sundström, jonas@kirilla.com
 *		Peter Folk <pfolk@uni.uiuc.edu>
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 *
 * Since 7 Dec 2026 (#5005) the archive is made with the Archive Kit's
 * BArchiveWriter (R5Archive.h, docs/LIBR5.md "Archive Kit") in the format
 * the person picks in the window, no longer by running /bin/zip. One entry
 * is added per ExecuteUnit(), so the count, the pause and Stop work between
 * two files as before.
 */


#include "ZipperThread.h"

#include <errno.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <new>
// SPDX-SnippetEnd
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <sys/stat.h>
// SPDX-SnippetEnd
#include <unistd.h>

#include <Catalog.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Directory.h>
// SPDX-SnippetEnd
#include <FindDirectory.h>
#include <Locale.h>
#include <Message.h>
#include <Path.h>

#include <private/tracker/tracker_private.h>

#include "ZipOMaticMisc.h"
#include "ZipOMaticWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "file:ZipperThread.cpp"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
using BArchiveKit::BArchiveRoster;
using BArchiveKit::BArchiveWriter;
using BArchiveKit::archive_format_info;


ZipperThread::ZipperThread(BMessage* refsMessage, BWindow* window,
	const char* format)
	:
	GenericThread("ZipperThread", B_NORMAL_PRIORITY, refsMessage),
	fWindowMessenger(window),
	fFormat(format),
	fWriter(NULL),
	fFinished(false),
	fPaused(0)
{
	fThreadDataStore = new BMessage(*refsMessage);
}


ZipperThread::~ZipperThread()
{
	delete fWriter;
}
// SPDX-SnippetEnd


status_t
ZipperThread::ThreadStartup()
{
	type_code type = B_REF_TYPE;
	int32 refCount = 0;
	entry_ref ref;
	entry_ref lastRef;
	bool sameFolder = true;

	status_t status = fThreadDataStore->GetInfo("refs", &type, &refCount);
	if (status != B_OK || refCount < 1) {
		_SendMessageToWindow(ZIPPO_THREAD_EXIT_ERROR);
		Quit();
		return B_ERROR;
	}

	for	(int index = 0; index < refCount; index++) {
		fThreadDataStore->FindRef("refs", index, &ref);

		if (index > 0) {
			if (lastRef.directory != ref.directory) {
				sameFolder = false;
				break;
			}
		}
		lastRef = ref;
	}

	entry_ref dirRef;
	bool gotDirRef = false;

	status = fThreadDataStore->FindRef("dir_ref", 0, &dirRef);
	if (status == B_OK) {
		BEntry dirEntry(&dirRef);
		BNode dirNode(&dirRef);

		if (dirEntry.InitCheck() == B_OK
			&& dirEntry.Exists()
			&& dirNode.InitCheck() == B_OK
			&& dirNode.IsDirectory())
			gotDirRef = true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The folder the archive goes in, as Haiku chose the working folder of
	// /bin/zip.
	entry_ref outputDirectory;
	if (gotDirRef) {
		outputDirectory = dirRef;
	} else if (sameFolder) {
		BEntry entry(&lastRef);
		status = entry.GetParent(&entry);
		if (status == B_OK)
			status = entry.GetRef(&outputDirectory);
		if (status != B_OK)
			return status;
	} else {
		BPath path;
		status = find_directory(B_DESKTOP_DIRECTORY, &path);
		if (status == B_OK)
			status = get_ref_for_path(path.Path(), &outputDirectory);
		if (status != B_OK)
			return status;
	}

	// The format's first extension: "zip", "tar.gz", "7z".
	archive_format_info info;
	BArchiveRoster* roster = BArchiveRoster::Default();
	status = roster != NULL ? roster->FindFormat(fFormat.String(), &info)
		: B_NO_MEMORY;
	if (status != B_OK)
		return status;
	BString extension(info.extensions);
	int32 space = extension.FindFirst(' ');
	if (space >= 0)
		extension.Truncate(space);
	if (extension.IsEmpty())
		extension = info.name;
	BDirectory directory(&outputDirectory);
	status = directory.InitCheck();
	if (status != B_OK)
		return status;
// SPDX-SnippetEnd

	BString archiveName;

	if (refCount > 1)
		archiveName = B_TRANSLATE("Archive");
	else
		archiveName = lastRef.name;

	int index = 1;
	for (;; index++) {
		BString tryName = archiveName;

		if (index != 1)
			tryName << " " << index;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		tryName << "." << extension;

		BEntry entry(&directory, tryName.String());
		if (!entry.Exists()) {
			archiveName = tryName;
			entry.GetRef(&fOutputEntryRef);
			break;
		}
// SPDX-SnippetEnd
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Without options the writer uses the level and Solid of Settings,
	// Archives. It removes the file again when Finish() is not reached.
	fWriter = new(std::nothrow) BArchiveWriter(&outputDirectory,
		archiveName.String(), fFormat.String());
	if (fWriter == NULL)
		return B_NO_MEMORY;
	status = fWriter->InitCheck();
	if (status != B_OK)
		return status;

	// The entries as /bin/zip named them: by name when they share a
	// folder, else by their whole path (the kit drops the '/' in front).
	for (int index = 0; index < refCount; index++) {
		Pending pending;
		if (fThreadDataStore->FindRef("refs", index, &pending.ref) != B_OK)
			continue;

		if (gotDirRef || sameFolder) {
			pending.path = pending.ref.name;
		} else {
			BPath path(&pending.ref);
			status = path.InitCheck();
			if (status != B_OK)
				return status;
			pending.path = path.Path();
		}
		fPending.push_back(pending);
	}
// SPDX-SnippetEnd

	_SendMessageToWindow(ZIPPO_TASK_DESCRIPTION, "archive_filename",
		archiveName.String());
	_SendMessageToWindow(ZIPPO_LINE_OF_STDOUT, "zip_output",
		B_TRANSLATE("Preparing to archive"));

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
ZipperThread::ExecuteUnit()
{
	while (atomic_get(&fPaused) != 0 && !HasQuitBeenRequested())
		snooze(100000);
	if (HasQuitBeenRequested())
		return B_OK;

	if (fPending.empty()) {
		status_t status = fWriter->Finish();
		if (status != B_OK)
			return status;
		fFinished = true;
		return EOF;
	}

	Pending pending = fPending.front();
	fPending.pop_front();
	return _Add(pending);
}


// One file, link or folder. A folder is written first and what is in it
// comes next, so the writer gets folders before their contents.
status_t
ZipperThread::_Add(const Pending& pending)
{
	BEntry entry(&pending.ref);
	struct stat st;
	status_t status = entry.GetStat(&st);
	if (status != B_OK)
		return status;

	if (S_ISDIR(st.st_mode)) {
		status = fWriter->AddDirectory(pending.path.String(), st.st_mtime);
		if (status != B_OK)
			return status;
		BDirectory directory(&pending.ref);
		status = directory.InitCheck();
		if (status != B_OK)
			return status;
		std::deque<Pending> children;
		BEntry child;
		while (directory.GetNextEntry(&child) == B_OK) {
			Pending next;
			if (child.GetRef(&next.ref) != B_OK)
				continue;
			next.path = pending.path;
			next.path << "/" << next.ref.name;
			children.push_back(next);
		}
		fPending.insert(fPending.begin(), children.begin(), children.end());
		return B_OK;
	}

	status = fWriter->AddEntry(entry, pending.path.String());
	if (status != B_OK)
		return status;
	_SendMessageToWindow(ZIPPO_ENTRY_ADDED, "path", pending.path.String());
	return B_OK;
}
// SPDX-SnippetEnd


status_t
ZipperThread::ThreadShutdown()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A writer that did not finish removes its file: Stop leaves nothing.
	delete fWriter;
	fWriter = NULL;

	if (fFinished)
		_SelectInTracker();
// SPDX-SnippetEnd

	return B_OK;
}


void
ZipperThread::ThreadStartupFailed(status_t status)
{
	fprintf(stderr, "ZipperThread::ThreadStartupFailed(): %s\n",
		strerror(status));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete fWriter;
	fWriter = NULL;
	_SendMessageToWindow(ZIPPO_THREAD_EXIT_ERROR, "error", strerror(status));
// SPDX-SnippetEnd

	Quit();
}


void
ZipperThread::ExecuteUnitFailed(status_t status)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fFinished) {
		// the archive is complete
		_SendMessageToWindow(ZIPPO_THREAD_EXIT);
	} else {
		fprintf(stderr, "ZipperThread::ExecuteUnitFailed(): %s\n",
			strerror(status));
		// explicit error - communicate error to Window
		_SendMessageToWindow(ZIPPO_THREAD_EXIT_ERROR, "error",
			strerror(status));
	}
// SPDX-SnippetEnd

	Quit();
}


void
ZipperThread::ThreadShutdownFailed(status_t status)
{
	fprintf(stderr, "ZipperThread::ThreadShutdownFailed(): %s\n",
		strerror(status));
}


void
ZipperThread::_SendMessageToWindow(uint32 what, const char* name,
	const char* value)
{
	BMessage msg(what);
	if (name != NULL && value != NULL)
		msg.AddString(name, value);

	fWindowMessenger.SendMessage(&msg);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ZipperThread::PauseZipping()
{
	atomic_set(&fPaused, 1);
}


void
ZipperThread::ResumeZipping()
{
	atomic_set(&fPaused, 0);
}
// SPDX-SnippetEnd


status_t
ZipperThread::_SelectInTracker()
{
	entry_ref parentRef;
	BEntry entry(&fOutputEntryRef);

	if (!entry.Exists())
		return B_ENTRY_NOT_FOUND;

	entry.GetParent(&entry);
	entry.GetRef(&parentRef);

	BMessenger trackerMessenger(kTrackerSignature);
	if (!trackerMessenger.IsValid())
		return B_ERROR;

	BMessage request, reply;
	request.what = B_REFS_RECEIVED;
	request.AddRef("refs", &parentRef);
	status_t status = trackerMessenger.SendMessage(&request, &reply);
	if (status != B_OK)
		return status;

	// Wait 0.3 seconds to give Tracker time to populate.
	snooze(300000);

	request.MakeEmpty();
	request.what = BPrivate::kSelect;
	request.AddRef("refs", &fOutputEntryRef);

	reply.MakeEmpty();
	return trackerMessenger.SendMessage(&request, &reply);
}
