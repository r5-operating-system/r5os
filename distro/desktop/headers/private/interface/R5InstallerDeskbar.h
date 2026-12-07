/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The messages between the installer and Deskbar in its installer mode
 * (docs/design/INSTALLER.md, step 2). Private to the two programs.
 *
 * The launch target "installer" (data/launch/r5-installer) starts Deskbar
 * with R5_INSTALLER_DESKBAR_ARGUMENT. Deskbar keeps that mode in memory
 * only: it reads and writes no settings, shows no applications, and its
 * pebble menu holds only "Try R5 without installing", Terminal and
 * DriveSetup. Only that job passes the argument, so a normal session's
 * Deskbar never starts in it.
 */
#ifndef _R5_INSTALLER_DESKBAR_H
#define _R5_INSTALLER_DESKBAR_H


#include <SupportDefs.h>


#define R5_INSTALLER_DESKBAR_ARGUMENT	"--installer"

#define R5_INSTALLER_SIGNATURE			"application/x-vnd.Haiku-Installer"


// Installer to Deskbar: the disk is being written (bool "busy"). While it
// is, the items of the pebble menu are gray.
static const uint32 R5_INSTALLER_BUSY = 'R5ib';

// Deskbar to the installer: "Try R5 without installing" was chosen. The
// installer asks first, then closes and starts Try R5 (the launch target
// "login"). It does nothing while the disk is written.
static const uint32 R5_INSTALLER_TRY_R5 = 'R5it';


#endif	// _R5_INSTALLER_DESKBAR_H
