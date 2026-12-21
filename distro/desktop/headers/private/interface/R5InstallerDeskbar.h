/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The messages between the installer and Deskbar in its installer mode
 * (docs/design/INSTALLER.md, step 2), and the welcome screen before it.
 * Private to the installer, FirstBootPrompt and Deskbar.
 *
 * The launch target "installer" (data/launch/r5-installer) starts Deskbar
 * with R5_INSTALLER_DESKBAR_ARGUMENT. Deskbar keeps that mode in memory
 * only: it reads and writes no settings, shows no applications, and its
 * pebble menu holds only "Try R5 without installing", Terminal and
 * DriveSetup. Only that job and the full-screen welcome screen of the
 * installation media pass the argument, so a normal session's Deskbar
 * never starts in it.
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


// The welcome screen of the installation media (FirstBootPrompt,
// docs/design/INSTALLER.md, section 1a) starts Deskbar with
// R5_INSTALLER_DESKBAR_ARGUMENT and R5_INSTALLER_WELCOME_ARGUMENT: the same
// pill, but the pebble menu has no "Try R5 without installing", because
// Try R5 is a card on that screen. Deskbar is B_EXCLUSIVE_LAUNCH, so a
// Deskbar that already runs in installer mode gets the arguments as
// B_ARGV_RECEIVED and switches: with R5_INSTALLER_WELCOME_ARGUMENT to the
// welcome screen's items, without it (the launch target "installer") to
// the installer's. The pill stays on screen between the two programs.
#define R5_INSTALLER_WELCOME_ARGUMENT	"--welcome"

#define R5_WELCOME_SIGNATURE			"application/x-vnd.Haiku-FirstBootPrompt"

// Installer to the welcome screen: the installer's window is on screen, so
// the welcome screen, which stayed in place until then, can quit.
static const uint32 R5_INSTALLER_SHOWN = 'R5is';

// Deskbar to the welcome screen: the pill's window is on screen. Showing it
// made it the active window, so the welcome screen activates its own again
// and Enter works without a click first. Sent once, when the pill starts
// with R5_INSTALLER_WELCOME_ARGUMENT; no pill menu can be open then. Since
// 8 Dec 2026 also to the recovery app (R5_RECOVERY_SIGNATURE) when the pill
// starts with R5_RECOVERY_DESKBAR_ARGUMENT.
static const uint32 R5_INSTALLER_PILL_SHOWN = 'R5ps';

// Deskbar to the welcome screen: "Try R5 without installing" was chosen in
// the pill while the welcome screen still runs (after Install R5, before
// the installer's window is up). The welcome screen does Try R5 as its
// own card does: it quits the pill, stops the launch target "installer"
// and starts the launch target "login". Added 8 Dec 2026.
static const uint32 R5_WELCOME_TRY_R5 = 'R5wt';


// The recovery system (docs/design/INSTALLER.md, section 16) starts the
// same pill with R5_INSTALLER_DESKBAR_ARGUMENT and
// R5_RECOVERY_DESKBAR_ARGUMENT: no pebble and no clock; Terminal and
// DriveSetup, then the language, the keyboard and Wi-Fi as in the
// installer, then Restart, all as items of the pill (owner, 8 Dec 2026).
// Terminal and DriveSetup run as root there, so they stay gray until an
// administrator has signed in to the recovery app (R5_RECOVERY_SIGNED_IN).
// Added 8 Dec 2026.
#define R5_RECOVERY_DESKBAR_ARGUMENT	"--recovery"

#define R5_RECOVERY_SIGNATURE			"application/x-vnd.R5-Recovery"

// The recovery app to Deskbar: an administrator signed in (bool
// "signed in"), or signed out again. A gate for the pill's items, not a
// permission: everything in recovery runs as root.
static const uint32 R5_RECOVERY_SIGNED_IN = 'R5rs';

// Deskbar to the recovery app: Restart or Shut down was chosen in the pill
// (bool "reboot"). Recovery does it as its own Restart button does, and
// not while it erases the disk. Added 8 Dec 2026, after the w25 test.
static const uint32 R5_RECOVERY_RESTART = 'R5rr';

// The installer's launch job (data/launch/user) and the name of the
// installer's thread that checks the disks for other systems
// (BStorageKit::BSystemCheck). That thread mounts another system's
// partition read-only and unmounts it before it ends, so the welcome screen
// never ends an installer while it runs. Added 16 Dec 2026.
#define R5_INSTALLER_JOB				"x-vnd.Haiku-Installer"
#define R5_INSTALLER_CHECK_THREAD		"r5 system check"


#endif	// _R5_INSTALLER_DESKBAR_H
