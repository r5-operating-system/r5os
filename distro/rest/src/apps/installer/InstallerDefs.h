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
static const uint32 MSG_WRITE_BOOT_SECTOR = 'iWBS';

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
// SPDX-SnippetEnd


#endif	// INSTALLER_DEFS_H
