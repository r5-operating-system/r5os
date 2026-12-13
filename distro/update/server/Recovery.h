/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The recovery build (step 4 of docs/design/X1-TEST-UPDATER.md;
 * docs/design/INSTALLER.md section 16, "Keeping it current").
 */
#ifndef RECOVERY_H
#define RECOVERY_H


#include <String.h>
#include <SupportDefs.h>

#include "Channel.h"


// Copies the build that runs to the recovery partition of the disk /boot is
// on: every package of "installed" (the signed list it was installed from)
// whose active file here still has the list's size and sha256. Mounts the
// partition read-write at a folder of its own (root only), checks the
// recovery marker, installs offline (r5_update_install_offline(), no old
// state kept: recovery holds one build) and unmounts. A running package
// that does not match the list stops it before anything is written.
// B_ENTRY_NOT_FOUND without a recovery partition, B_BUSY when it is mounted.
// "result" says what happened, for the status and the log.
status_t	refresh_recovery(const ChannelList& installed, BString& result,
				BString& error);


#endif	// RECOVERY_H
