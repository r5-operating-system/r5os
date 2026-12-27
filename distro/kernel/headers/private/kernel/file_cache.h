/*
 * Copyright 2004-2008, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef _KERNEL_FILE_CACHE_H
#define _KERNEL_FILE_CACHE_H


#include <vfs.h>
#include <vm/vm_types.h>
#include <module.h>


// temporary/optional cache syscall API
#define CACHE_SYSCALLS "cache"

#define CACHE_CLEAR			1	// takes no parameters
#define CACHE_SET_MODULE	2	// gets the module name as parameter

#define CACHE_MODULES_NAME	"file_cache"

#define FILE_CACHE_SEQUENTIAL_ACCESS	0x01
#define FILE_CACHE_LOADED_COMPLETELY	0x02
#define FILE_CACHE_NO_IO				0x04

struct cache_module_info {
	module_info	info;

	void (*node_opened)(struct vnode *vnode, dev_t mountID,
				ino_t parentID, ino_t vnodeID, const char *name, off_t size);
	void (*node_closed)(struct vnode *vnode, dev_t mountID,
				ino_t vnodeID, int32 accessType);
	void (*node_launched)(size_t argCount, char * const *args);
};

#ifdef __cplusplus
extern "C" {
#endif

extern void cache_node_opened(struct vnode *vnode, VMCache *cache,
				dev_t mountID, ino_t parentID, ino_t vnodeID, const char *name);
extern void cache_node_closed(struct vnode *vnode, VMCache *cache,
				dev_t mountID, ino_t vnodeID);
extern void cache_node_launched(size_t argCount, char * const *args);
extern void cache_prefetch_vnode(struct vnode *vnode, off_t offset, size_t size);
extern void cache_prefetch(dev_t mountID, ino_t vnodeID, off_t offset, size_t size);

extern status_t file_map_init(void);
extern status_t file_cache_init_post_boot_device(void);
extern status_t file_cache_init(void);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// For file systems: the pages of a file cache. The pointer is good as long as
// the file cache is; it is not a reference.
extern struct VMCache* file_cache_vm_cache(void* cacheRef);

// Call it after file_cache_set_size() made a file shorter, before anybody can
// make it longer again: VMCache::WaitForRemovedPages(). Without a lock held
// that write_pages(), read_pages() or io() of the file needs.
extern void file_cache_wait_for_removed_pages(void* cacheRef);

// Before a file system writes something that says the contents are on the disk:
// VMCache::WriteBack(). Unlike file_cache_sync(), it also waits for pages that
// somebody else is writing, and tells when they failed. Without a lock held
// that write_pages(), read_pages() or io() of the file needs. Who writes many
// files shares one object for the failures, so that it ends when the disk is
// gone (vm/PageWriteFailures.h).
extern status_t file_cache_write_back(void* cacheRef,
	struct PageWriteFailures* failures);
// SPDX-SnippetEnd

#ifdef __cplusplus
}
#endif

#endif	/* _KRENEL_FILE_CACHE_H */
