/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Protocol between unprivileged /boot/system/bin/sudo (and Installer) and
 * the uid 0 system service /boot/system/servers/sudo_server.
 *
 * Authentication and authorization always go over sudo_server's libr5admin
 * port (_kern_r5_read_port_with_info_etc()), where the kernel names sender.uid,
 * sender.gid, and sender.team. After authorization, sudo_server returns a
 * single-use 128-bit token; the client connects to the reply's "socket" path
 * and sends that token with SCM_RIGHTS carrying stdin/stdout/stderr.
 */
#ifndef _R5_SUDO_PROTOCOL_H
#define _R5_SUDO_PROTOCOL_H


#include <SupportDefs.h>


static const char* const kSudoServerSignature
	= "application/x-vnd.R5OS-sudo_server";
static const char* const kSudoSocketPath = "/boot/system/var/run/r5-sudo.sock";
static const char* const kSudoSocketName = "r5-sudo.sock";
// Used when B_SYSTEM_VAR_DIRECTORY cannot hold a socket, as on a DVD where
// /boot is a write_overlay. The folder is on the root file system ("/"),
// which is in memory. sudo_server sends the path it uses in the "socket"
// field of the kMsgSudoRun reply; kSudoSocketPath is only the old default.
static const char* const kSudoRuntimeSocketDir = "/run";
static const size_t kSudoTokenSize = 16;

// Check whether the caller is allowed to use sudo (member of group admin, not
// the system guest) and whether a password is needed.
static const uint32 kMsgSudoCheck = 'r5SC';

// Authenticate the caller with their own password and prepare a root command
// session. Reply has int32 "status", optional string "error", and on B_OK
// (unless "validate" was true) raw "token" (16 bytes) and string "socket".
static const uint32 kMsgSudoRun = 'r5SR';

// Retired 7 Dec 2026: the installer's ownership and shadow step for a
// non-root start. R5 is installed only as root now, so sudo_server no
// longer answers it. The number stays reserved.
static const uint32 kMsgSudoFinishInstall = 'r5SI';

// Installer helper (docs/design/INSTALLER.md, step 1): the administrator on
// the installed disk. Fields: string "target" (the mount point of the new R5
// volume, never /boot), "login", "name", "password". The image's account
// (home /boot/home/users/user, home layout of 9 Dec 2026; on a disk whose
// account files were kept, the account whose home is /boot/home) gets the
// new login name, the home /boot/home/users/<login> (the folder is renamed)
// and the real name, its group memberships follow the name, and shadow
// gets an Argon2id hash of the password. Reply: int32 "status", optional string "error".
// The password is never logged. Requires r5_admin_sender_elevated(sender):
// uid 0, or a team that got a Yes from the administrator prompt.
static const uint32 kMsgSudoInstallAccount = 'r5IA';

// Added 7 Dec 2026 for r5_efi_add_boot_entry() and r5_efi_set_boot_next()
// (<R5Admin.h>): the firmware boot entry "R5 Operating System". Both need
// r5_admin_sender_elevated(sender): uid 0 (the installer runs as
// root) or a team with a Yes from the administrator prompt. Replies have
// int32 "status".
// string "partition" (the EFI system partition, /dev/disk/...), string
// "loader" (\EFI\BOOT\BOOTX64.EFI); the reply has int32 "number".
static const uint32 kMsgSudoEfiAddBootEntry = 'r5SE';
// int32 "number": the Boot#### to start once at the next start.
static const uint32 kMsgSudoEfiSetBootNext = 'r5SN';
// Added 8 Dec 2026 for r5_efi_add_extra_boot_entry(): string "partition",
// "loader" and "description"; the reply has int32 "number". uid 0 only,
// like the two above.
static const uint32 kMsgSudoEfiAddExtraBootEntry = 'r5SX';

// Added 8 Dec 2026 (installer security audit C1): only root may change a
// disk or a partition. DriveSetup, started by a person, asks the
// administrator prompt (BAdminKit::BAdminRequest) and then sends this; with
// r5_admin_sender_elevated(sender) sudo_server starts
// /boot/system/apps/DriveSetup again as uid 0, with sudo_server's own
// environment, and the person's copy quits. No fields. Reply: int32
// "status", optional string "error".
static const uint32 kMsgSudoStartDriveSetup = 'r5SD';

// Added 8 Dec 2026: the boot counter R5BootTry (docs/BOOT-TRY.md) for
// r5_update_get_boot_try(), r5_update_arm_boot_try() and
// r5_update_confirm_boot_try() (<R5Update.h>). uid 0 only (the update service); a Yes from the
// administrator prompt is not enough, as for the firmware's start menu.
// Replies have int32 "status".
// The reply has int32 "mode", "tries left", "failed starts" and string
// "fallback state" when "status" is B_OK.
static const uint32 kMsgSudoBootTryRead = 'r5BR';
// string "fallback state": a package state name ("state_...").
static const uint32 kMsgSudoBootTryArm = 'r5BA';
// bool "newest": the newest package state is the one running.
static const uint32 kMsgSudoBootTryConfirm = 'r5BC';


#endif	// _R5_SUDO_PROTOCOL_H
