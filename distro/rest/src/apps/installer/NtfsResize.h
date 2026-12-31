/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef NTFS_RESIZE_H
#define NTFS_RESIZE_H


#include <DiskDeviceDefs.h>
#include <Errors.h>
#include <String.h>


/*!	Shrinking Windows' NTFS partition for "Install next to Windows"
	(docs/design/INSTALLER.md, section 6 step 4).

	The work is done by ntfsresize (NTFS-3G, GPL-2.0-or-later), a separate
	program in the package ntfsresize (distro/ntfsresize). These calls only
	start it and read what it prints; no NTFS-3G code is linked here.

	ntfsresize changes only the file system. The partition keeps its size
	until the partition map is changed (the next step of the installer
	work, see the PR text): a smaller NTFS in a larger partition is valid,
	Windows' chkdsk runs once on its next start.

	The order for that next step (it goes into docs/design/INSTALLER.md
	with that change):
	  - shrink the partition only after install_ntfs_shrink() returned
	    B_OK, and never below newSize;
	  - before that, read the new NTFS size back (ntfsresize --info) and
	    use it, not the size that was asked for;
	  - after kInstallNtfsWriteFailed, write nothing more to the disk, do
	    not try again, and tell the person to start Windows, which will
	    run chkdsk. The partition stays held until this program ends.
*/


// Called for each line ntfsresize prints. percent is 0 to 100 on a
// progress line, -1 on any other line.
typedef void (*install_ntfs_hook)(float percent, const char* line,
	void* cookie);


// install_ntfs_shrink() failed after ntfsresize began to write, or may have
// begun: the volume can be half moved.
static const status_t kInstallNtfsWriteFailed = B_ERRORS_END + 1;


// The ntfsresize program, B_ENTRY_NOT_FOUND when the package is missing.
status_t install_ntfs_resize_program(BString* path);

// The smallest size the NTFS volume on the partition device  devicePath
// can be shrunk to ("ntfsresize --info-mb-only"; the size is in MB of
// 1000 * 1000 bytes there). Only reads.
status_t install_ntfs_minimum_size(const char* devicePath, off_t* minimum,
	BString* log);

// Holds the partition device: nobody can mount it, or change it or its
// partition table with DriveSetup, as long as the returned descriptor is open
// (R5_DEVFS_HOLD_PARTITION, r5_devfs_defs.h). A negative result is the error;
// B_BUSY: it is mounted, held or being changed. Root only.
int install_ntfs_hold(const char* devicePath);

// "ntfsresize --no-action --size newSize": everything the real resize does,
// without writing. B_OK only when the program ends with 0 and says "The
// read-only test run ended successfully.".
status_t install_ntfs_resize_dry_run(const char* devicePath, off_t newSize,
	install_ntfs_hook hook, void* cookie, BString* log);

// The real resize of  partition to  newSize bytes. In this order, and it
// stops at the first that fails:
//   1. the partition is NTFS, not mounted (B_BUSY otherwise: unmount it
//      first), newSize is a multiple of 1 MiB and smaller than now, and the
//      disk is not one whose medium can be taken out, such as a memory card
//      (B_NOT_SUPPORTED);
//   2. SystemCheck again: no BitLocker, not hibernated, no Fast Startup,
//      no journal left open, no read error, no NTFS volume that could not
//      be looked into (B_NOT_ALLOWED);
//   3. install_ntfs_hold(), until ntfsresize has ended, also when the
//      Installer ends before it (B_BUSY when something mounted it). Its
//      place, size, content and path are still those of step 1 (B_BUSY);
//   4. newSize is at least the minimum of ntfsresize --info-mb-only
//      (B_BAD_VALUE);
//   5. the dry run with the same size passes;
//   6. only then ntfsresize --size newSize, answering its question with
//      "y". B_OK only when it ends with 0 and says "Successfully resized
//      NTFS on device". A shutdown waits until it has ended.
//      kInstallNtfsWriteFailed when it failed after its first write: then the
//      hold stays until this program ends, because R5 would mount the half
//      moved volume. Any other error: nothing was written.
// The full output goes to  log (for the installer log; it has no
// passwords).
status_t install_ntfs_shrink(partition_id partition, off_t newSize,
	install_ntfs_hook hook, void* cookie, BString* log);


#endif	// NTFS_RESIZE_H
