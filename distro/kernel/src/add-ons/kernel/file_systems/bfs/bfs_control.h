/*
 * Copyright 2001-2014, Axel Dörfler, axeld@pinc-software.de
 * Copyright 2012, Andreas Henriksson, sausageboy@gmail.com
 * This file may be used under the terms of the MIT License.
 */
#ifndef BFS_CONTROL_H
#define BFS_CONTROL_H

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers. The copyright and license notice above still cover
 * the original work.
 */


//! additional functionality exported via ioctl()


#ifdef FS_SHELL
#	include "system_dependencies.h"
#else
#	include <SupportDefs.h>
#endif


/* ioctl to check the version of BFS used - parameter is a uint32 *
 * where the number is stored
 */
#define BFS_IOCTL_VERSION			14200

#define BFS_IOCTL_UPDATE_BOOT_BLOCK	14204

struct update_boot_block {
	uint32			offset;
	const uint8*	data;
	uint32			length;
};


/* ioctls to use the "chkbfs" feature from the outside
 * all calls use a struct check_result as single parameter
 */
#define	BFS_IOCTL_START_CHECKING	14201
#define BFS_IOCTL_STOP_CHECKING		14202
#define BFS_IOCTL_CHECK_NEXT_NODE	14203

/* The "pass" field constants */
#define BFS_CHECK_PASS_BITMAP		0
#define BFS_CHECK_PASS_INDEX		1

/* All fields except "flags", and "name" must be set to zero before
 * BFS_IOCTL_START_CHECKING is called, and magic must be set.
 */
struct check_control {
	uint32		magic;
	uint32		pass;
	uint32		flags;
	char		name[B_FILE_NAME_LENGTH];
	ino_t		inode;
	uint32		mode;
	uint32		errors;
	struct {
		uint64	missing;
		uint64	already_set;
		uint64	freed;

		uint64	direct_block_runs;
		uint64	indirect_block_runs;
		uint64	indirect_array_blocks;
		uint64	double_indirect_block_runs;
		uint64	double_indirect_array_blocks;
		uint64	blocks_in_direct;
		uint64	blocks_in_indirect;
		uint64	blocks_in_double_indirect;
		uint64	partial_block_runs;
		uint32	block_size;
	} stats;
	status_t	status;
};

/* values for the flags field */
#define BFS_FIX_BITMAP_ERRORS	1
#define BFS_REMOVE_WRONG_TYPES	2
	/* files that shouldn't be part of its parent will be removed
	 * (i.e. a directory contains an attribute, ...)
	 * Works only if B_FIX_BITMAP_ERRORS is set, too
	 */
#define BFS_REMOVE_INVALID		4
	/* removes nodes that couldn't be opened at all from its parent
	 * directory.
	 * Also requires the B_FIX_BITMAP_ERRORS to be set.
	 */
#define BFS_FIX_NAME_MISMATCHES	8
#define BFS_FIX_BPLUSTREES		16
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#define BFS_FIX_SMALL_DATA		32
	/* cuts the attributes stored in an inode at the first one that runs
	 * past the inode */
// SPDX-SnippetEnd

/* values for the errors field */
#define BFS_MISSING_BLOCKS		1
#define BFS_BLOCKS_ALREADY_SET	2
#define BFS_INVALID_BLOCK_RUN	4
#define BFS_COULD_NOT_OPEN		8
#define BFS_WRONG_TYPE			16
#define BFS_NAMES_DONT_MATCH	32
#define BFS_INVALID_BPLUSTREE	64
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#define BFS_INDEX_ENTRY_MISSING	128
	/* the node is missing from an index it belongs in */
#define BFS_INDEX_STALE_ENTRIES	256
	/* the index holds entries for nodes that are gone or have another
	 * value; check_control.stats does not count them, the line names the
	 * index */
#define BFS_INVALID_SMALL_DATA	512
	/* an attribute stored in the inode runs past the inode */
#define BFS_ENTRY_KEPT			4096
	/* left as it is, because blocks of a file would be freed otherwise: a
	 * folder that could not be opened, or an entry that files belong to, and
	 * was not removed although that was asked; or a file that an index leads
	 * to, but no folder */
/* These two are about the whole run: BFS_IOCTL_STOP_CHECKING returns them. */
#define BFS_CHECK_INCOMPLETE	1024
	/* not every node could be visited: the block bitmap, names and missing
	 * index entries were not repaired, and the numbers in
	 * check_control.stats leave those nodes out */
#define BFS_REPAIR_FAILED		2048
	/* something that was to be repaired is still wrong */
// SPDX-SnippetEnd

/* check control magic value */
#define BFS_IOCTL_CHECK_MAGIC	'BChk'


/* A "back door" to side-step the regular resize interface, primarily for
 * testing with bfs_shell. The parameter is a uint64 with the desired size.
 */
#define BFS_IOCTL_RESIZE		14205

struct resize_control {
	uint64	new_size;
	bool	dry_run;
};

#endif	/* BFS_CONTROL_H */
