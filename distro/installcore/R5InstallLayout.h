/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_INSTALL_LAYOUT_H
#define _R5_INSTALL_LAYOUT_H

/*!	Where R5 and its recovery partition go next to another system: the
	rules of the R5 installer (distro/rest/src/apps/installer/DiskList.cpp,
	install_align_up(), install_align_down(), install_room_next_to_recovery()
	and WorkerThread::_CreateR5AndRecovery()), in plain C++ so that R5 Setup
	for Windows (windows/setup, docs/design/WINDOWS-SETUP.md, section 8)
	makes exactly the same layout.

	Header only, no Haiku types: int64_t byte offsets. The installer still
	has its own copy of these rules; until it includes this header (#5502), a
	change goes into both.
*/

#include <stdint.h>

#include "../kernel/headers/private/storage/R5RecoveryPartition.h"


/*!	The GPT partition type of R5's BFS partition: Haiku's BFS GUID
	(src/add-ons/kernel/partitioning_systems/gpt/gpt_known_guids.h).
*/
#define R5_BFS_PARTITION_GUID_STRING \
	"{42465331-3ba3-10f1-802a-4861696b7521}"

/*!	R5_RECOVERY_GUID_DATA1 to _DATA4 of R5RecoveryPartition.h as text. */
#define R5_RECOVERY_PARTITION_GUID_STRING \
	"{4c7718a1-ccbb-4d23-844e-96b814cdddda}"

/*!	The volume name of R5's partition (WorkerThread.cpp, kR5VolumeName). */
#define R5_VOLUME_NAME					"R5"

/*!	What the recovery partition gets besides the system
	(WorkerThread::_SetUpRecovery()): net_server's services file that starts
	nothing, the installed one kept next to it, and the marker
	R5_RECOVERY_MARKER that makes it start Recovery instead of Sign in.
*/
#define R5_RECOVERY_SERVICES_PATH		"system/settings/network/services"
#define R5_RECOVERY_KEPT_SERVICES_PATH \
	"system/settings/network/services.r5-installed"
#define R5_RECOVERY_SERVICES_TEXT \
	"# Recovery mode: no network services " \
	"(docs/design/INSTALLER.md, section 16).\n"
#define R5_RECOVERY_MARKER_TEXT			"R5 Operating System recovery partition\n"

/*!	The installer's EFI partition (kInstallEFISize) and smallest R5
	(install_minimum_floor()) in DiskList.cpp.
*/
#define R5_INSTALL_EFI_SIZE				(300LL * 1024 * 1024)
#define R5_INSTALL_MINIMUM_FLOOR		(4LL * 1024 * 1024 * 1024)

/*!	Every partition starts and ends on 1 MiB. */
static const int64_t kR5InstallAlignment = 1024LL * 1024;


static inline int64_t
r5_install_align_up(int64_t offset)
{
	return (offset + kR5InstallAlignment - 1) / kR5InstallAlignment
		* kR5InstallAlignment;
}


static inline int64_t
r5_install_align_down(int64_t offset)
{
	return offset / kR5InstallAlignment * kR5InstallAlignment;
}


/*!	The size of R5's partition in the space from \a offset for \a size
	bytes when the recovery partition takes the end of it.
*/
static inline int64_t
r5_install_room_next_to_recovery(int64_t offset, int64_t size)
{
	int64_t end = r5_install_align_down(offset + size);
	int64_t start = r5_install_align_up(offset);
	int64_t r5End = r5_install_align_down(end - R5_RECOVERY_PARTITION_SIZE);
	return r5End - start;
}


/*!	The two partitions in the space from \a offset for \a size bytes, as
	WorkerThread::_CreateR5AndRecovery() places them: R5 from the first
	1 MiB boundary, the recovery partition after it up to the last one.
	Returns false when R5 would get nothing.
*/
static inline bool
r5_install_place_next_to_recovery(int64_t offset, int64_t size,
	int64_t& r5Offset, int64_t& r5Size, int64_t& recoveryOffset,
	int64_t& recoverySize)
{
	int64_t end = r5_install_align_down(offset + size);
	r5Size = r5_install_room_next_to_recovery(offset, size);
	r5Offset = r5_install_align_up(offset);
	if (r5Size <= 0)
		return false;

	recoveryOffset = r5_install_align_up(r5Offset + r5Size);
	recoverySize = end - recoveryOffset;
	return true;
}


/*!	The smallest R5 partition next to Windows, which has its own EFI
	partition: the installer's rule (DiskList.cpp, the medium's used bytes
	plus a fifth for the first start plus the EFI partition, at least
	R5_INSTALL_MINIMUM_FLOOR) without the EFI partition, as
	install_erased_disk_needed() leaves it out of R5's partition.
*/
static inline int64_t
r5_install_minimum_next_to_windows(int64_t mediumUsed)
{
	int64_t needed = mediumUsed + mediumUsed / 5 + R5_INSTALL_EFI_SIZE;
	if (needed < R5_INSTALL_MINIMUM_FLOOR)
		needed = R5_INSTALL_MINIMUM_FLOOR;
	return needed - R5_INSTALL_EFI_SIZE;
}


#endif	// _R5_INSTALL_LAYOUT_H
