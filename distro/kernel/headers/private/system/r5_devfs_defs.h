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


// ioctl() on an open partition or disk of /dev/disk, root only, no argument:
// nobody mounts it or changes it through the disk device manager as long as
// this descriptor is open. A child gets the hold with the descriptor, and it
// ends when the last copy is closed, also when a program is killed. It does not
// stop a program that writes to the device by itself: that is what it is for.
// B_BUSY: it is mounted, held, or being changed, or something on it or around
// it is. The number is far from those of the drivers.
#define R5_DEVFS_HOLD_PARTITION	0x52354850	/* 'R5HP' */


#endif	// _R5_DEVFS_DEFS_H
