/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * An archive (zip, and since #4973 to #4976 tar, 7z, rar and cab) opens as
 * a read-only folder (docs/design/TRACKER-2027.md, 3a): the Tracker side of
 * archivefs. The Archive Kit (R5Archive.h) says whether a
 * format opens as a folder; the mount server mounts it.
 */
#ifndef _ARCHIVE_FOLDERS_H
#define _ARCHIVE_FOLDERS_H


#include <Entry.h>
#include <SupportDefs.h>


class BBitmap;
class BMessage;
class BString;
class BWindow;


namespace BPrivate {


class BContainerWindow;


// File > Extract all…, and the answer of its save panel.
const uint32 kExtractAll = 'r5xa';
const uint32 kExtractAllTo = 'r5xt';
// A Tracker window stopped showing a folder of an archive (int32 "device",
// pointer "window").
const uint32 kArchiveWindowGone = 'r5xg';


// True for a volume of archivefs.
bool	IsArchiveVolume(dev_t device);

// When "mimeType" is a format that Settings, Archives opens as a folder:
// mounts the archive in a thread of its own and opens its window, and
// returns true. If it does not mount, the archive opens in its preferred
// program as before.
bool	OpenArchiveAsFolder(const entry_ref* ref, const char* mimeType);

// Called by a window that stops showing "device".
void	NoteArchiveWindowGone(dev_t device, BWindow* window);

// The archive is no longer shown: the mount server unmounts it when no file
// in it is open any more.
void	ReleaseArchiveVolume(dev_t device);

// File > Extract all…: asks where, a new folder next to the zip being the
// default, and copies everything in the copy queue.
void	ShowExtractAllPanel(BContainerWindow* window);
void	ExtractAll(BContainerWindow* window, BMessage* message);

// The alert for a drop into the window of the archive on "device", with
// the archive's name.
void	RefuseDropIntoArchive(dev_t device);

// The mini icon of the archive's own type (zip, tar.gz, 7z, ...) for the
// count line of a window on "device", or NULL.
BBitmap* ArchiveMark(dev_t device, float side);

// The location bar (owner's choice, 7 Dec 2026): a folder of an archive is
// shown as the archive's own path with the folder inside it
// (/boot/home/Documents.zip/Documents), not as where it is mounted. False
// when "path" is not in an archive.
bool	ArchiveDisplayPath(const char* path, BString& display);
// Up at the root of an archive: the folder that holds the archive, and the
// archive itself to select there.
bool	ArchiveRootParent(const char* path, BEntry* parent, node_ref* archive);
// A path that goes through an archive (/boot/home/Documents.zip/Documents),
// typed into the location bar or from Back and Forward: mounts the archive
// in a thread of its own, then switches "window" to that folder with the
// navigation "action" (NavigationAction). False when the longest part of
// the path that exists is not a file.
bool	OpenArchivePath(const char* path, BWindow* window, int32 action);


}	// namespace BPrivate


using namespace BPrivate;


#endif	// _ARCHIVE_FOLDERS_H
