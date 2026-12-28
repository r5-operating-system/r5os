/*
 * Copyright 2008, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Distributed under the terms of the MIT License.
 */

#include "compatibility.h"

#include "partition_support.h"

#include <errno.h>
#include <unistd.h>

#include <list>

#include "fssh_errno.h"
#include "fssh_stat.h"
#include "fssh_unistd.h"
#include "stat_priv.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "fssh_fcntl.h"
// SPDX-SnippetEnd


using namespace FSShell;


namespace FSShell {


struct FileRestriction {
	FileRestriction(fssh_dev_t device, fssh_ino_t node, fssh_off_t startOffset,
			fssh_off_t endOffset)
		:
		device(device),
		node(node),
		startOffset(startOffset),
		endOffset(endOffset)
	{
	}

	fssh_dev_t	device;
	fssh_ino_t	node;
	fssh_off_t	startOffset;
	fssh_off_t	endOffset;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
typedef std::list<FileRestriction> FileRestrictionList;
// SPDX-SnippetEnd

static FileRestrictionList sFileRestrictions;


static FileRestriction*
find_file_restriction(fssh_dev_t device, fssh_ino_t node)
{
	for (FileRestrictionList::iterator it = sFileRestrictions.begin();
			it != sFileRestrictions.end(); ++it) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		FileRestriction* restriction = &*it;
		// SPDX-SnippetEnd
		if (restriction->device == device && restriction->node == node)
			return restriction;
	}

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Sets a size in sectors. The fields have 32 bits: a larger disk gets more
	heads, and loses less than one cylinder.
*/
static void
r5_set_geometry_size(fssh_device_geometry* geometry, fssh_off_t sectors)
{
	const fssh_off_t heads = sectors / UINT32_MAX + 1;
	geometry->head_count = heads;
	geometry->cylinder_count = sectors / heads;
	geometry->sectors_per_track = 1;
}
// SPDX-SnippetEnd


static FileRestriction*
find_file_restriction(int fd)
{
	struct fssh_stat st;
	if (unrestricted_fstat(fd, &st) < 0)
		return NULL;

	return find_file_restriction(st.fssh_st_dev, st.fssh_st_ino);
}


void
add_file_restriction(const char* fileName, fssh_off_t startOffset,
	fssh_off_t endOffset)
{
	struct fssh_stat st;
	if (unrestricted_stat(fileName, &st) < 0)
		return;

	fssh_dev_t device = st.fssh_st_dev;
	fssh_ino_t node = st.fssh_st_ino;

	FileRestriction* restriction = find_file_restriction(device, node);
	if (restriction)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The size of a disk is not in its stat data. The restriction is not in the
	// list yet, so this is the size of the whole disk (#6234).
	fssh_off_t size = st.fssh_st_size;
	if (!FSSH_S_ISREG(st.fssh_st_mode)) {
		int fd = fssh_open(fileName, FSSH_O_RDONLY);
		fssh_device_geometry geometry;
		if (fd >= 0 && fssh_ioctl(fd, FSSH_B_GET_GEOMETRY, &geometry,
				sizeof(geometry)) == 0) {
			size = (fssh_off_t)geometry.head_count * geometry.cylinder_count
				* geometry.sectors_per_track * geometry.bytes_per_sector;
		}
		if (fd >= 0)
			fssh_close(fd);
	}

	if (endOffset < 0 || (size > 0 && endOffset > size))
		endOffset = size;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	sFileRestrictions.push_back(
		FileRestriction(device, node, startOffset, endOffset));
	// SPDX-SnippetEnd
}


void
restricted_file_opened(int fd)
{
	FileRestriction* restriction = find_file_restriction(fd);
	if (!restriction)
		return;

	lseek(fd, restriction->startOffset, SEEK_SET);
}


void
restricted_file_duped(int oldFD, int newFD)
{
}


void
restricted_file_closed(int fd)
{
}


int
restricted_file_restrict_io(int fd, fssh_off_t& pos, fssh_off_t size)
{
	FileRestriction* restriction = find_file_restriction(fd);
	if (!restriction)
		return 0;

	if (pos < 0) {
		pos = lseek(fd, 0, SEEK_CUR);
		if (pos < 0)
			return -1;
	} else
		pos += restriction->startOffset;

	if (pos < restriction->startOffset || pos > restriction->endOffset) {
		fssh_set_errno(B_BAD_VALUE);
		return -1;
	}

	fssh_off_t maxSize = restriction->endOffset - pos;
	if (size > maxSize)
		size = maxSize;

	return 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	What of \a size is left up to the end of the part of the disk. \a pos is the
	one that restricted_file_restrict_io() gave back.
*/
fssh_size_t
r5_restricted_file_limit_size(int fd, fssh_off_t pos, fssh_size_t size)
{
	FileRestriction* restriction = find_file_restriction(fd);
	if (restriction == NULL)
		return size;

	const fssh_off_t left = restriction->endOffset - pos;
	return (fssh_off_t)size > left ? (fssh_size_t)left : size;
}


/*!	A disk of which only a part is used has the size of that part, as an image
	file has in restricted_file_restrict_stat().
*/
void
r5_restricted_file_restrict_geometry(int fd, fssh_device_geometry* geometry)
{
	FileRestriction* restriction = find_file_restriction(fd);
	if (restriction == NULL || geometry->bytes_per_sector == 0)
		return;

	fssh_off_t size = restriction->endOffset - restriction->startOffset;
	if (size < 0)
		size = 0;
	r5_set_geometry_size(geometry, size / geometry->bytes_per_sector);
}
// SPDX-SnippetEnd


void
restricted_file_restrict_stat(struct fssh_stat* st)
{
	FileRestriction* restriction = find_file_restriction(st->fssh_st_dev,
		st->fssh_st_ino);
	if (!restriction)
		return;

	st->fssh_st_size = restriction->endOffset - restriction->startOffset;
}


static int
to_platform_seek_mode(int fsshWhence)
{
	switch (fsshWhence) {
		case FSSH_SEEK_CUR:
			return SEEK_CUR;
		case FSSH_SEEK_END:
			return SEEK_END;
		case FSSH_SEEK_SET:
		default:
			return SEEK_SET;
	}
}


}	// namespace FSShell


fssh_off_t
fssh_lseek(int fd, fssh_off_t offset, int whence)
{
	FileRestriction* restriction = find_file_restriction(fd);
	if (!restriction)
		return lseek(fd, offset, to_platform_seek_mode(whence));

	fssh_off_t pos;

	switch (whence) {
		case FSSH_SEEK_CUR:
		{
			pos = lseek(fd, 0, SEEK_CUR);
			if (pos < 0)
				return pos;
			pos += offset;
			break;
		}
		case FSSH_SEEK_END:
			pos = restriction->endOffset + offset;
			break;
		case FSSH_SEEK_SET:
		default:
			pos = restriction->startOffset + offset;
			break;
	}

	if (pos < restriction->startOffset) {
		fssh_set_errno(B_BAD_VALUE);
		return -1;
	}

	pos = lseek(fd, pos, SEEK_SET);
	if (pos >= 0)
		pos -= restriction->startOffset;

	return pos;
}
