/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_ROOM_SPACE_H
#define R5_ROOM_SPACE_H


#include <stdint.h>

#include <string>
#include <vector>

#include "StorageSession.h"


/*!	The space R5 can get after the Windows volume (docs/design/
	WINDOWS-SETUP.md, section 3), shared by r5-room and r5-check.
*/
struct RoomSpace {
	DiskInfo		disk;
	PartitionInfo	windows;
	std::vector<PartitionInfo> partitions;	// the disk's, by offset
	uint64_t		windowsSizeMin;		// GetSupportedSize()'s SizeMin
	int64_t			spaceEnd;			// the next partition, or the end
};


struct RoomPlacement {
	int64_t			windowsSize;		// the volume's new size
	int64_t			r5Offset;
	int64_t			r5Size;
	int64_t			recoveryOffset;
	int64_t			recoverySize;
};


/*!	Windows' volume \a letter, its disk (GPT, not USB) and the space after
	it, up to the next partition (often Windows' own recovery partition) or
	the end of the disk; windowsSizeMin stays 0. Returns 0, or 1 with \a error
	in words.
*/
int		r5_room_disk(StorageSession& storage, char letter, RoomSpace& space,
			std::string& error);

/*!	The same, with the smallest size Windows allows. Windows cannot always
	say that, for a volume that needs a repair for one.
*/
int		r5_room_space(StorageSession& storage, char letter, RoomSpace& space,
			std::string& error);

/*!	The largest R5 partition when Windows shrinks as far as it allows and
	the recovery partition takes the end; 0 when there is none. \a reserve
	bytes are still going to be written to the Windows volume before it
	shrinks. r5_room_place() has room for every size up to this one.
*/
int64_t	r5_room_most(const RoomSpace& space, int64_t reserve = 0);

/*!	Where the partitions go for an R5 partition of at least \a r5Wanted
	bytes. Free space that is there already is used first; Windows only gives
	the rest. False when Windows can't give that much.
*/
bool	r5_room_place(const RoomSpace& space, int64_t r5Wanted,
			RoomPlacement& placement);

/*!	The one EFI system partition on the disk of Windows' volume \a letter
	and its volume path ("\\?\Volume{...}\"), shared by r5-start and
	r5-check. Returns 0, or 1 with \a error in words.
*/
int		r5_find_esp(StorageSession& storage, char letter, DiskInfo& disk,
			PartitionInfo& partition, std::string& volume,
			std::string& error);

/*!	True when the EFI system partition \a volume holds the start files of
	another system than Windows (Linux, another loader): \a folder is its
	name in EFI. R5 does not install there (the installer's rule).
*/
bool	r5_esp_has_other_system(const std::string& volume,
			std::string& folder);

/*!	Moves the complete file \a temporary to \a path and waits for the disk,
	so a power cut leaves the old file or the new one, never half of one.
*/
bool	r5_replace_file(const std::string& temporary,
			const std::string& path);

/*!	False only when \a path does not exist; an error counts as there. */
bool	r5_file_there(const std::string& path);


#endif	// R5_ROOM_SPACE_H
