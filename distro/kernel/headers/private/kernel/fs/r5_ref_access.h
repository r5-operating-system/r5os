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
#include <sys/types.h>


/*!	BFS ioctl, kernel only (NULL cookie, kernel buffer): the ino_t of the
	directory a file is in. BFS has no hard links, so it is the only one. */
#define R5_BFS_IOCTL_GET_PARENT	0x72357061	/* 'r5pa' */


#ifdef __cplusplus
extern "C" {
#endif


/*!	For the calling thread: B_OK when it may reach the node (device, node).
	A directory is checked itself; a file through its directory. */
status_t r5_vfs_check_node_reachable(dev_t device, ino_t node);

/*!	For the person \a uid in \a team (the team that opened a live query or
	started a watch): B_OK when they may reach the directory (device,
	directory), B_PERMISSION_DENIED when not. The team supplies the groups;
	when it is gone only the owner and "other" bits count. With \a canWait
	false a busy directory answers B_BUSY at once. Any other error means
	the directory could not be found (it may be gone).
	Must be called without file system locks held; the notice worker in
	node_monitor.cpp does. */
status_t r5_vfs_check_dir_reachable_for(dev_t device, ino_t directory,
	team_id team, uid_t uid, bool canWait);

/*!	As r5_vfs_check_node_reachable(), for the person \a uid in \a team
	(the team that started a watch): a directory is checked itself, a BFS
	file through its directory, another file through the root of its
	volume. Waits for busy directories. Must be called without file system
	locks held; the notice worker in node_monitor.cpp does (#5197). */
status_t r5_vfs_check_node_reachable_for(dev_t device, ino_t node,
	team_id team, uid_t uid);

/*!	port.cpp: B_OK when the calling team may read \a port (it owns it, made
	it, or is uid 0), B_NOT_ALLOWED when not, B_BAD_PORT_ID when it is
	gone. A live query is only opened on such a port. */
status_t r5_port_check_use(port_id port);


/*	node_monitor.cpp: who opened a live query. vfs.cpp registers the opener
	of every live query opened by a caller that is not the kernel and not
	uid 0, before the file system opens it, and unregisters it after the
	file system freed it. Every notice of that query is checked against the
	opener, never against the owner of the port. */

/*!	Registers the opener (team, uid) of a live query (device, port, token).
	B_BUSY when another team or uid already has a live query with the same
	port, token and device: the notices could not be told apart. */
status_t r5_live_query_register(dev_t device, port_id port, int32 token,
	team_id team, uid_t uid, void** _handle);

//!	Remembers the file system's query cookie for \a handle.
void r5_live_query_set_cookie(void* handle, void* cookie);

/*!	Finds the registration of the query with \a cookie and detaches it from
	the cookie (the cookie is about to be freed). Returns NULL when the
	query was opened without one. */
void* r5_live_query_detach(void* cookie);

/*!	Ends a registration: notices that still wait for it are dropped. Call
	after the file system freed the query, so no notice comes in after. */
void r5_live_query_unregister(void* handle);

/*!	Counts the changes of a mode or an owner of any node (#5197). Read it
	before a check whose answer is passed to r5_live_query_note_reachable().
*/
uint32 r5_permission_generation(void);

/*!	query_read() found that \a reader may reach (device, directory) for a
	result of the query with \a cookie. When the reader is the opener, the
	answer is kept, so that a later removal from that directory can still
	be sent after the directory itself is gone. \a generation is
	r5_permission_generation() from before the check: when a mode or an
	owner changed since, the answer is not kept. */
void r5_live_query_note_reachable(void* cookie, team_id reader,
	dev_t device, ino_t directory, uint32 generation);


#ifdef __cplusplus
}
#endif


#endif	// _KERNEL_FS_R5_REF_ACCESS_H
