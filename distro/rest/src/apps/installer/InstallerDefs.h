/*
 * Copyright 2013, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#ifndef INSTALLER_DEFS_H
#define INSTALLER_DEFS_H


#include <SupportDefs.h>


static const uint32 MSG_STATUS_MESSAGE = 'iSTM';
static const uint32 MSG_INSTALL_FINISHED = 'iIFN';
static const uint32 MSG_RESET = 'iRSI';

extern const char* const kPackagesDirectoryPath;
extern const char* const kSourcesDirectoryPath;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

// The R5 installer (docs/design/INSTALLER.md). The window sends the
// person's choices to WorkerThread::StartR5Install() in one message:
//   int32  "mode"       one of the install_mode values
//   int32  "source"     the partition R5 runs from
//   int32  "disk"       the disk (erase), or the disk of the partition
//   int32  "partition"  an existing partition (R5_INSTALL_PARTITION)
//   int64  "offset", "size"  free space (R5_INSTALL_FREE_SPACE)
//   string "login", "name", "password"  the administrator account
// The password is only in this message and in the one to sudo_server; it is
// never logged.
static const uint32 MSG_R5_START_INSTALL = 'r5IS';

// Recovery's "Erase everything and install R5 again"
// (docs/design/INSTALLER.md, section 16): WorkerThread::StartR5Erase()
// formats the R5 partition "partition" and copies the recovery system
// (/boot) onto it. Only on the recovery system, as root. Progress, failure
// and the end are the same messages as an install: MSG_STATUS_MESSAGE,
// MSG_RESET, MSG_INSTALL_FINISHED.
static const uint32 MSG_R5_START_ERASE = 'r5ER';

// MSG_STATUS_MESSAGE during the copies carries int32 "part" and "parts":
// an install copies twice, R5 (part 0) and then the recovery partition
// (part 1, "Setting up recovery"), and one bar covers both.

enum install_mode {
	R5_INSTALL_ERASE_DISK	= 0,
	R5_INSTALL_PARTITION	= 1,
	R5_INSTALL_FREE_SPACE	= 2
};

// MSG_RESET from the R5 path carries int32 "stage" (where it stopped) and
// bool "disk changed" (whether the chosen disk was already written).
enum install_stage {
	R5_STAGE_PREPARE	= 0,
	R5_STAGE_COPY		= 1,
	R5_STAGE_ACCOUNT	= 2,
	R5_STAGE_SETTINGS	= 3,
	R5_STAGE_START		= 4
};

// Why the worker refused before it wrote anything, int32 "refusal" in
// MSG_RESET: the window says what the person can do about it.
enum install_refusal {
	R5_REFUSAL_OTHER			= 0,
	R5_REFUSAL_WINDOWS_ASLEEP	= 1,
		// hibernated, or Fast Startup kept its session
	R5_REFUSAL_START_FULL		= 2,
		// no room for R5's start file on the EFI partition
	R5_REFUSAL_SECTOR_SIZE		= 3
		// R5 cannot start from this disk; trying again does not help
};
// SPDX-SnippetEnd


#endif	// INSTALLER_DEFS_H
