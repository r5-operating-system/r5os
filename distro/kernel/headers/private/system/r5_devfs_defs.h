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
	R5_DEVFS_GET_SEAT_OWNER = 2,
	// Anyone, without a buffer. B_BUSY: a program is between
	// R5_DEVFS_BEGIN_WRITE and R5_DEVFS_END_WRITE. The registrar waits for that
	// before it ends the programs for a shutdown.
	R5_DEVFS_CHECK_WRITES = 3
};

typedef struct r5_devfs_seat_owner {
	uid_t	uid;
	gid_t	gid;
} r5_devfs_seat_owner;


// ioctl() on an open partition of /dev/disk, root only, no argument: nobody
// mounts it, changes it or its partition table through the disk device manager
// as long as this descriptor is open. So its name in /dev/disk stays too. A
// child gets the hold with the descriptor, and it ends when the last copy is
// closed, also when a program is killed. It does not stop a program that writes
// to the device by itself: that is what it is for.
// B_BUSY: it is mounted, held, or being changed, or something on it or around
// it is. B_NOT_SUPPORTED: not a partition, such as a whole disk ("raw").
// The numbers are far from those of the drivers.
#define R5_DEVFS_HOLD_PARTITION		0x52354850	/* 'R5HP' */

// Ends the hold at once, for every copy of this descriptor. For a program that
// knows that the one it gave a copy to has ended: that copy itself can be closed
// a moment after waitpid() returned. B_BAD_VALUE: there is no hold.
#define R5_DEVFS_RELEASE_PARTITION	0x52355250	/* 'R5RP' */

// The program that holds the partition begins a write that must not stop
// halfway, or has ended it. Between the two a shutdown waits. The end of the
// hold also ends the write. B_BAD_VALUE: there is no hold; B_BUSY: a write has
// begun already.
#define R5_DEVFS_BEGIN_WRITE		0x52354257	/* 'R5BW' */
#define R5_DEVFS_END_WRITE			0x52354557	/* 'R5EW' */


#endif	// _R5_DEVFS_DEFS_H
