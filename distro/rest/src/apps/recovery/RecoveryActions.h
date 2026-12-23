/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the recovery app's actions do (docs/design/INSTALLER.md, section 16,
 * point 6). Copying files is done here. Rolling back, restoring, the
 * newest build and "started by itself" belong to the R5 updater of
 * docs/design/X1-TEST-UPDATER.md (the boot counter, the update service and
 * the offline install to another volume), which is built in its own
 * change; until its interface is in the tree, those calls are stubs that
 * answer B_NOT_SUPPORTED and say so in the syslog.
 */
#ifndef RECOVERY_ACTIONS_H
#define RECOVERY_ACTIONS_H


#include <Messenger.h>
#include <ObjectList.h>
#include <String.h>
#include <SupportDefs.h>


// Progress of a copy (ProgressReporter of the installer): float
// "progress", int64 "bytes done", "bytes total".
static const uint32 kMsgRecoveryProgress = 'RcPg';
// The copy ended: int32 "status", string "folder" (the folder made on the
// drive), bool "unmounted" (after a copy that worked, the drive was
// unmounted and can be taken out), int32 "links skipped" (links left out
// because the drive cannot hold them, FAT or exFAT), bool "changed" (a
// folder was made on the drive, also when the copy failed), bool "zip" (the
// homes are zip files), int32 "attributes left out" (too large for a zip).
// When the files do not fit, nothing is copied and int64 "bytes needed" and
// "bytes free" say why; string "too large" is a file that is larger than a
// FAT drive can hold.
static const uint32 kMsgRecoveryCopyDone = 'RcCd';


// X1 updater, the boot counter: true when the loader started recovery by
// itself after two failed starts. Stub: false.
bool		recovery_started_by_itself();

// X1 updater, the boot counter: start the state "stateFolder" of the R5
// volume (system/packages/administrative/state_...) at the next start, the
// same as "previous state..." in the boot menu. Stub: B_NOT_SUPPORTED.
status_t	recovery_start_state_next(const char* mainRoot,
				const char* stateFolder);

// X1 updater, the offline install: put the system packages of "sourceRoot"
// (recovery's own build, "/boot") on the R5 volume at "mainRoot", keep the
// packages the person installed, and keep the current state as an earlier
// state. Stub: B_NOT_SUPPORTED.
status_t	recovery_install_offline(const char* mainRoot,
				const char* sourceRoot);

// X1 updater, the test channel and the package server: the newest signed
// build ("R5 Operating System 2026.2 Build 10101") when it is newer than
// the one recovery holds. Stub: B_NOT_SUPPORTED, so only "Last known good
// configuration" is shown.
status_t	recovery_newest_build(BString& version);

// X1 updater: install the newest signed build offline on the R5 volume.
// Stub: B_NOT_SUPPORTED.
status_t	recovery_install_newest(const char* mainRoot);

// Erase everything (r6, "Forgot your password?") is not here: the window
// runs it in the installer's WorkerThread (StartR5Erase()).

// The version recovery holds, as About R5 writes it: "R5 Operating System
// 2026.1 Build 10087".
BString		recovery_own_version();


// One home to copy: the person's name (the folder on the drive) and the
// home on the mounted R5 volume.
struct HomeToCopy {
	BString		name;
	BString		home;
	bool		skipUsers;	// the administrator's home holds home/users
};

typedef BObjectList<HomeToCopy, true> HomeToCopyList;

// Copies the homes into a new folder "R5 files <day>" on the drive at
// "targetRoot", in a thread of its own, with the installer's CopyEngine.
// On a drive without attributes, FAT or exFAT, each home becomes a zip file
// (owner, 23 Dec 2026), which keeps attributes, links and every name.
// A link is copied as a link, or left out when the drive cannot hold one;
// it is never followed. Afterwards the drive is synced and unmounted.
// Progress and the end go to "target" (kMsgRecoveryProgress,
// kMsgRecoveryCopyDone). Takes the list. Returns the thread's status.
status_t	recovery_copy_homes(HomeToCopyList* homes, const char* targetRoot,
				BMessenger target);


#endif	// RECOVERY_ACTIONS_H
