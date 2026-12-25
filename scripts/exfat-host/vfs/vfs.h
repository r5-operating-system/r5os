/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXFAT_VFS_VFS_H
#define EXFAT_VFS_VFS_H

#include "system_dependencies.h"

struct vnode;
class PageWriteFailures;

// The page cache of a file is its file cache here.
struct VMCache {
	void	Lock() {}
	void	Unlock() {}
	void	ReleaseRef() {}
};

enum { VM_PAGE_WRITTEN_IN_PART = -500 };

status_t vfs_lookup_vnode(dev_t device, ino_t node, struct vnode** _vnode);
status_t vfs_get_vnode_cache(struct vnode* vnode, VMCache** _cache,
	bool allocate);
VMCache* file_cache_vm_cache(void* cache);
void file_cache_wait_for_removed_pages(void* cache);
status_t vm_page_write_modified_page_range(VMCache* cache, uint32 firstPage,
	uint32 endPage, bool testMapModifications = true,
	PageWriteFailures* failures = NULL);
status_t vm_page_write_back_range(VMCache* cache, uint32 firstPage,
	uint32 endPage, PageWriteFailures* failures = NULL);
bool vm_page_has_unwritten_pages(VMCache* cache, uint32 firstPage,
	uint32 endPage);

enum { B_CAN_INTERRUPT = 1 };
struct Thread;
inline Thread* thread_get_current_thread() { return NULL; }
bool thread_is_interrupted(Thread* thread, uint32 flags);

#endif
