/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The generic syscall of R5's devfs (installer security audit C1,
 * docs/MULTIUSER.md "Devices"). A "seat" device (/dev/graphics, /dev/joystick,
 * /dev/ports) belongs to the person whose desktop is shown, mode 0600.
 * Userland: _kern_generic_syscall(R5_DEVFS_SYSCALLS, function, &owner,
 * sizeof(owner)); libr5admin's r5_admin_assign_seat_devices() is the only
 * caller. Functions that shipped do not change; new ones get new numbers.
 */
#ifndef _R5_DEVFS_DEFS_H
#define _R5_DEVFS_DEFS_H


#include <sys/types.h>


#define R5_DEVFS_SYSCALLS		"r5_devfs"

enum {
	// Root only. Gives every seat device, now and later, to "uid":"gid"
	// (0:0 when nobody's desktop is shown).
	R5_DEVFS_SET_SEAT_OWNER = 1,
	// Anyone. Reads the current seat owner.
	R5_DEVFS_GET_SEAT_OWNER = 2
};

typedef struct r5_devfs_seat_owner {
	uid_t	uid;
	gid_t	gid;
} r5_devfs_seat_owner;


#endif	// _R5_DEVFS_DEFS_H
