/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One owner for a whole read-only volume, as for a personal USB stick
 * (#4977): a disk image a person opens is mounted by the mount_server with
 * "uid <n> gid <n>" in the mount arguments. Every node then belongs to that
 * person and nobody else may open it. The image's own owners and
 * permissions, and its setuid and setgid bits, are not used: an image
 * someone made could otherwise hand out root.
 *
 * Used by iso9660 and UDF. The mount_server passes them for a disc in a
 * drive too (#5433). A volume mounted without these arguments (by hand, with
 * mount) keeps the owners and permissions the image gives.
 */
#ifndef _KERNEL_FS_R5_FS_OWNER_H
#define _KERNEL_FS_R5_FS_OWNER_H


#include <fs_interface.h>
#include <SupportDefs.h>

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


struct r5_fs_owner {
	bool	set;
	uid_t	uid;
	gid_t	gid;
};


/*!	Reads "uid <n>" and "gid <n>" from the mount arguments (driver settings
	syntax, as the mount_server writes them, like FAT's
	dosfs_owner_from_args()). Only a uid 0 caller may name an owner, and the
	owner is set only when both are given.
*/
static inline void
r5_fs_owner_from_args(const char* args, r5_fs_owner* owner)
{
	owner->set = false;
	owner->uid = 0;
	owner->gid = 0;
	if (args == NULL || geteuid() != 0)
		return;

	bool haveUid = false;
	bool haveGid = false;
	const char* p = args;
	while (*p != '\0') {
		while (*p == ' ' || *p == '\t' || *p == '\n' || *p == ';' || *p == ',')
			p++;
		bool isUid = strncmp(p, "uid", 3) == 0;
		bool isGid = strncmp(p, "gid", 3) == 0;
		if ((isUid || isGid) && (p[3] == ' ' || p[3] == '\t' || p[3] == '=')) {
			p += 4;
			while (*p == ' ' || *p == '\t')
				p++;
			char* end;
			unsigned long value = strtoul(p, &end, 10);
			if (end != p && value <= 0x7fffffff) {
				if (isUid) {
					owner->uid = (uid_t)value;
					haveUid = true;
				} else {
					owner->gid = (gid_t)value;
					haveGid = true;
				}
			}
			p = end;
		}
		while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n' && *p != ';'
			&& *p != ',') {
			p++;
		}
	}
	owner->set = haveUid && haveGid;
}


/*!	The mode a node has on a volume with one owner: the type, read for the
	owner, and execute (enter, for a folder) when the image marks the file
	as executable for anyone. Nothing for the group, which is the shared
	"users" group, or for others; no setuid, setgid or sticky bit; never
	write, the volume is read-only.
*/
static inline mode_t
r5_fs_owner_mode(mode_t imageMode)
{
	mode_t mode = (imageMode & S_IFMT) | S_IRUSR;
	if (S_ISDIR(imageMode) || (imageMode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0)
		mode |= S_IXUSR;
	return mode;
}


//!	Puts the volume's owner into a stat that has the image's values.
static inline void
r5_fs_owner_apply(const r5_fs_owner& owner, struct stat* st)
{
	if (!owner.set)
		return;
	st->st_uid = owner.uid;
	st->st_gid = owner.gid;
	st->st_mode = r5_fs_owner_mode(st->st_mode);
}


/*!	Whether the caller may do "accessMode" (R_OK, W_OK, X_OK) with a node of
	"imageMode" on a volume with one owner. B_OK when the volume has none:
	then the file system behaves as before.
*/
static inline status_t
r5_fs_owner_check(const r5_fs_owner& owner, mode_t imageMode, int accessMode)
{
	if (!owner.set)
		return B_OK;
	if ((accessMode & W_OK) != 0)
		return B_READ_ONLY_DEVICE;
	return check_access_permissions(accessMode, r5_fs_owner_mode(imageMode),
		owner.gid, owner.uid);
}


#endif	// _KERNEL_FS_R5_FS_OWNER_H
