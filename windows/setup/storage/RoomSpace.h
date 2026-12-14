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


/*!	Windows' volume \a letter, its disk (GPT, not USB) and the space after
	it, up to the next partition (often Windows' own recovery partition) or
	the end of the disk. Returns 0, or 1 with \a error in words.
*/
int		r5_room_space(StorageSession& storage, char letter, RoomSpace& space,
			std::string& error);

/*!	The largest R5 partition when Windows shrinks as far as it allows and
	the recovery partition takes the end; 0 when there is none.
*/
int64_t	r5_room_most(const RoomSpace& space);

/*!	The one EFI system partition on the disk of Windows' volume \a letter
	and its volume path ("\\?\Volume{...}\"), shared by r5-start and
	r5-check. Returns 0, or 1 with \a error in words.
*/
int		r5_find_esp(StorageSession& storage, char letter, DiskInfo& disk,
			PartitionInfo& partition, std::string& volume,
			std::string& error);


#endif	// R5_ROOM_SPACE_H
