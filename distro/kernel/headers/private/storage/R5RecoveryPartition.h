/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The recovery partition (docs/design/INSTALLER.md, section 16): one BFS
 * partition of 6 GB at the end of the disk, with its own GPT partition type.
 * The installer makes it, the loader starts it ("R5 Operating System,
 * recovery..." under Advanced options), and the normal R5 never mounts it.
 *
 * Shared by the GPT module (kernel and loader), the kernel's boot mount, the
 * loader menu, mount_server, Tracker's Mount menu, mountvolume, DriveSetup,
 * the installer and the recovery app. Plain C, constants only.
 */
#ifndef _R5_RECOVERY_PARTITION_H
#define _R5_RECOVERY_PARTITION_H


/* The GPT partition type GUID: 4c7718a1-ccbb-4d23-844e-96b814cdddda, in the
 * field layout of gpt_known_guids.h (data4 is big-endian there). Chosen at
 * random on 8 Dec 2026; it never changes. */
#define R5_RECOVERY_GUID_DATA1			0x4C7718A1
#define R5_RECOVERY_GUID_DATA2			0xCCBB
#define R5_RECOVERY_GUID_DATA3			0x4D23
#define R5_RECOVERY_GUID_DATA4			0x844E96B814CDDDDALL

/* The partition type name that the GPT module gives that GUID
 * (BPartition::Type(), KPartition::Type()). The content type stays
 * "Be File System". */
#define R5_RECOVERY_PARTITION_TYPE		"R5 recovery"

/* The volume name the installer gives it. */
#define R5_RECOVERY_VOLUME_NAME			"R5 Recovery"

/* The size the installer makes it: 6 GiB (owner, 10 Dec 2026; it was 14 GiB
 * until then, and such a partition is still used again). It holds the
 * recovery system, at most the medium's BFS volume (HAIKU_IMAGE_SIZE, 2 GiB in
 * distro/UserBuildConfig), plus one update of the system packages, which
 * keeps the replaced ones in a state folder until it is done: at most twice
 * that volume. A larger HAIKU_IMAGE_SIZE must be checked against this size
 * (docs/design/INSTALLER.md, section 16). */
#define R5_RECOVERY_PARTITION_SIZE		(6LL * 1024 * 1024 * 1024)

/* The partition map may take a few blocks off the end of the disk: a
 * recovery partition up to this much smaller still counts. */
#define R5_RECOVERY_PARTITION_SLACK		(4LL * 1024 * 1024)

/* The marker on the recovery volume, relative to its root. The recovery
 * system reads /boot/system/settings/r5-recovery to know what it is. */
#define R5_RECOVERY_MARKER				"system/settings/r5-recovery"
#define R5_RECOVERY_MARKER_PATH			"/boot/system/settings/r5-recovery"

/* Boot volume field (kernel_args boot_volume KMessage, bool): the loader
 * started the recovery partition. The kernel then mounts it read-only with
 * the write_overlay layer, so every write stays in memory. */
#define R5_BOOT_VOLUME_RECOVERY			"r5 recovery"


#ifdef __cplusplus

#include <string.h>

/* True for a partition of the recovery type. "type" may be NULL. */
static inline bool
r5_is_recovery_partition_type(const char* type)
{
	return type != NULL && strcmp(type, R5_RECOVERY_PARTITION_TYPE) == 0;
}

#endif


#endif	/* _R5_RECOVERY_PARTITION_H */
