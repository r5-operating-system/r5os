/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Folders by reference (docs/MULTIUSER.md, "Folders by reference"): an
 * entry_ref, a node_ref, a query result or a node monitor reaches a node
 * without a path walk. For a caller that is not uid 0 the kernel allows it
 * only when a path walk would: search permission on the node's directory
 * and on every directory above it, across mount points, up to the root.
 */
#ifndef _KERNEL_FS_R5_REF_ACCESS_H
#define _KERNEL_FS_R5_REF_ACCESS_H


#include <OS.h>


/*!	BFS ioctl, kernel only (NULL cookie, kernel buffer): the ino_t of the
	directory a file is in. BFS has no hard links, so it is the only one. */
#define R5_BFS_IOCTL_GET_PARENT	0x72357061	/* 'r5pa' */


/*!	For the calling thread: B_OK when it may reach the node (device, node).
	A directory is checked itself; a file through its directory. */
status_t r5_vfs_check_node_reachable(dev_t device, ino_t node);

/*!	For \a team (a live query owner): B_OK when the team may reach the
	directory (device, directory). Must be called without file system locks
	held; the live query worker in node_monitor.cpp does. */
status_t r5_vfs_check_dir_reachable_for_team(dev_t device, ino_t directory,
	team_id team);


#endif	// _KERNEL_FS_R5_REF_ACCESS_H
