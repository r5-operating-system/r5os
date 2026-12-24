/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef COPY_TARGETS_H
#define COPY_TARGETS_H


#include <DiskDeviceDefs.h>
#include <ObjectList.h>
#include <String.h>


// A USB drive or external disk that files can be copied to.
struct CopyTarget {
	partition_id	disk;
	BString		name;
	BString		path;		// its mount point
	off_t		capacity;
	off_t		free;
};

typedef BObjectList<CopyTarget, true> CopyTargetList;

// The mounted, writable, removable volumes, without the boot volume.
int32			external_copy_targets(CopyTargetList& targets);


#endif	// COPY_TARGETS_H
