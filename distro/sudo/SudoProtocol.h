/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Protocol between unprivileged /boot/system/bin/sudo (and Installer) and
 * the uid 0 system service /boot/system/servers/sudo_server.
 *
 * Authentication and authorization always go over sudo_server's libr5admin
 * port (get_port_message_info_etc()), where the kernel names sender.uid,
 * sender.gid, and sender.team. After authorization, sudo_server returns a
 * single-use 128-bit token; the client connects to kSudoSocketPath and sends
 * that token with SCM_RIGHTS carrying stdin/stdout/stderr.
 */
#ifndef _R5_SUDO_PROTOCOL_H
#define _R5_SUDO_PROTOCOL_H


#include <SupportDefs.h>


static const char* const kSudoServerSignature
	= "application/x-vnd.R5OS-sudo_server";
static const char* const kSudoSocketDir = "/boot/system/var/run";
static const char* const kSudoSocketPath = "/boot/system/var/run/r5-sudo.sock";
static const size_t kSudoTokenSize = 16;

// Check whether the caller is allowed to use sudo (member of group admin, not
// the system guest) and whether a password is needed.
static const uint32 kMsgSudoCheck = 'r5SC';

// Authenticate the caller with their own password and prepare a root command
// session. Reply has int32 "status", optional string "error", and on B_OK
// (unless "validate" was true) raw "token" (16 bytes) and string "socket".
static const uint32 kMsgSudoRun = 'r5SR';

// Installer helper: mirror uid/gid ownership from source volume to target
// volume and copy /system/settings/etc/shadow (mode 0600, 0:0) if missing on
// target. Requires r5_admin_sender_elevated(sender): uid 0, or a team
// that got a Yes from the administrator prompt.
static const uint32 kMsgSudoFinishInstall = 'r5SI';

// Installer helper (docs/design/INSTALLER.md, step 1): the administrator on
// the installed disk. Fields: string "target" (the mount point of the new R5
// volume, never /boot), "login", "name", "password". The account whose home
// is /boot/home in the target's passwd gets the new login name and real
// name, its group memberships follow the name, and shadow gets an Argon2id
// hash of the password. Reply: int32 "status", optional string "error".
// The password is never logged. Same rule as kMsgSudoFinishInstall:
// r5_admin_sender_elevated(sender).
static const uint32 kMsgSudoInstallAccount = 'r5IA';


#endif	// _R5_SUDO_PROTOCOL_H
