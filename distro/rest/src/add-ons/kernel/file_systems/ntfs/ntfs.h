/*
 * Copyright 2021 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier, <waddlesplash>
 */
#ifndef NTFS_H
#define NTFS_H


#include <StorageDefs.h>
#include <lock.h>
#include <fs_volume.h>

extern "C" {
#include "libntfs/types.h"
#include "libntfs/volume.h"

#include "lowntfs.h"
}


extern fs_volume_ops gNtfsVolumeOps;
extern fs_vnode_ops gNtfsVnodeOps;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
struct vnode_waiter {
	ino_t				id;
	int32				loaded;
	vnode_waiter*		next;
};
// SPDX-SnippetEnd


struct volume {
	volume()
	{
		mutex_init(&lock, "NTFS volume lock");
		lowntfs.abs_mnt_point = NULL;
	}
	~volume()
	{
		mutex_destroy(&lock);
		free(lowntfs.abs_mnt_point);
	}

	mutex				lock;
	uint32				fs_info_flags;

	ntfs_volume*		ntfs;
	lowntfs_context		lowntfs;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
	// SPDX-License-Identifier: MIT
	vnode_waiter*		waiters = NULL;
		// who waits for a busy vnode, see wait_for_busy_vnode()
	// SPDX-SnippetEnd
};

typedef struct vnode {
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	vnode()
	{
		mutex_init(&size_lock, "NTFS file size");
	}
	// SPDX-SnippetEnd
	~vnode()
	{
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		mutex_destroy(&size_lock);
		// SPDX-SnippetEnd
		free(name);
	}

	u64			inode;
	u64			parent_inode;

	mode_t		mode;
	uid_t		uid;
	gid_t		gid;
	s64			size;

	int			lowntfs_close_state = 0;
	u64			lowntfs_ghost = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
	// SPDX-License-Identifier: MIT
	u64			lowntfs_ghost_parent = 0;
	// SPDX-SnippetEnd

	char*		name = NULL;
	void*		file_cache = NULL;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT

	mutex		size_lock;
		// Held by whoever changes the size, until the pages that the file
		// cache lost are written (SizeLocker). Taken before volume::lock,
		// and not needed to read or write a page.
	int32		open_count = 0;
		// how many programs have the file open
	// SPDX-SnippetEnd
} vnode;


typedef struct file_cookie {
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	~file_cookie()
	{
		if (node != NULL)
			atomic_add(&node->open_count, -1);
	}

	void SetNode(vnode* _node)
	{
		node = _node;
		atomic_add(&node->open_count, 1);
	}

	vnode*		node = NULL;
	// SPDX-SnippetEnd

	int			open_mode;

	s64			last_size = 0;
	bigtime_t	last_notification = 0;
#define INODE_NOTIFICATION_INTERVAL	1000000LL
} file_cookie;

typedef struct directory_cookie {
	typedef struct entry {
		entry* next;

		u64 inode;
		u32 name_length;
		char name[1]; /* variable length! */
	} entry;
	entry* first, *current;
} directory_cookie;


#endif	// NTFS_H
