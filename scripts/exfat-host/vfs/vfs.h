/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXFAT_VFS_VFS_H
#define EXFAT_VFS_VFS_H

#include "system_dependencies.h"

struct vnode;

// The page cache of a file is its file cache here.
struct VMCache {
	void	Lock() {}
	void	Unlock() {}
	void	ReleaseRef() {}
};

status_t vfs_lookup_vnode(dev_t device, ino_t node, struct vnode** _vnode);
status_t vfs_get_vnode_cache(struct vnode* vnode, VMCache** _cache,
	bool allocate);
status_t vm_page_write_modified_page_range(VMCache* cache, uint32 firstPage,
	uint32 endPage);

#endif
