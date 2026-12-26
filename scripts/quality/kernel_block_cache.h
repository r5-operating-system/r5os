/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef KERNEL_BLOCK_CACHE_H
#define KERNEL_BLOCK_CACHE_H


// host-tests.py includes this before the block cache of the kernel, which then
// takes the place of the one of fs_shell in a second bfs_shell. The kernel
// headers that it asks for are empty files there. What they have to give is
// here, with the calls of fs_shell where it has them.

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <new>

#include "fssh_api_wrapper.h"
#include "fssh_auto_locker.h"
#include "fssh_lock.h"
#include "DoublyLinkedList.h"
#include "OpenHashTable.h"


// The parts for the kernel debugger, tracing and prefetching stay out.
#define BUILDING_USERLAND_FS_SERVER	1
#define DEBUG_BLOCK_CACHE				0
#define BLOCK_CACHE_DEBUG_CHANGED		0
#define BLOCK_CACHE_BLOCK_TRACING		0
#define BLOCK_CACHE_TRANSACTION_TRACING	0


#define ASSERT(x) \
	do { \
		if (!(x)) \
			panic("block cache, line %d: assert failed: %s\n", __LINE__, #x); \
	} while (0)


// #pragma mark - one thread


// bfs_shell has one thread, so there is nobody to wait for. This thread is the
// one that calls the hooks of the transactions as well: the block cache does
// that at once then, in wait_for_notifications(). Without the thread for it,
// blocks are only written when BFS asks for that.
#define spawn_kernel_thread(...)	find_thread(NULL)
#undef resume_thread
#define resume_thread(thread)


struct single_mutex {
	bool	locked;
};
#undef mutex
#define mutex single_mutex
#undef MUTEX_INITIALIZER
#define MUTEX_INITIALIZER(name)	{ false }
#undef mutex_lock
#define mutex_lock				single_mutex_lock
#undef mutex_unlock
#define mutex_unlock			single_mutex_unlock
#undef ASSERT_LOCKED_MUTEX
#define ASSERT_LOCKED_MUTEX(mutex)	ASSERT(is_locked(mutex))


// How many of them are held. They are for all volumes, so bfs-write-faults.cpp
// does not allow a call of the drive then.
extern "C" {
int r5_held_mutexes = 0;
}


static inline bool
is_locked(const single_mutex* lock)
{
	return lock->locked;
}


static inline bool
is_locked(const fssh_rw_lock* lock)
{
	// (the kernel asks this for the lock of a cache as well)
	return lock->holder >= 0;
}


static inline void
single_mutex_lock(single_mutex* lock)
{
	ASSERT(!lock->locked);
	lock->locked = true;
	r5_held_mutexes++;
}


static inline void
single_mutex_unlock(single_mutex* lock)
{
	ASSERT(lock->locked);
	lock->locked = false;
	r5_held_mutexes--;
}


class SingleMutexLocking {
public:
	inline bool Lock(single_mutex* lock)
	{
		single_mutex_lock(lock);
		return true;
	}

	inline void Unlock(single_mutex* lock)
	{
		single_mutex_unlock(lock);
	}
};

typedef AutoLocker<single_mutex, SingleMutexLocking> SingleMutexLocker;
#define MutexLocker SingleMutexLocker


struct spinlock {
};
#define B_INITIALIZE_SPINLOCK(lock)


struct InterruptsSpinLocker {
	InterruptsSpinLocker(spinlock&) {}
	~InterruptsSpinLocker() {}
};


struct ConditionVariableEntry {
	void Wait()
	{
		panic("block cache: waits, but there is no other thread\n");
	}
};


struct ConditionVariable {
	void Init(const void*, const char*) {}
	void Add(ConditionVariableEntry*) {}
	void NotifyOne() {}
	void NotifyAll() {}
};


// #pragma mark - memory


struct object_cache {
	size_t	size;
};

#define CACHE_NO_DEPOT		0
#define CACHE_LARGE_SLAB	0


static inline object_cache*
create_object_cache(const char*, size_t size, uint32)
{
	object_cache* cache = (object_cache*)malloc(sizeof(object_cache));
	if (cache != NULL)
		cache->size = size;
	return cache;
}


static inline void
delete_object_cache(object_cache* cache)
{
	free(cache);
}


static inline void*
object_cache_alloc(object_cache* cache, uint32)
{
	return malloc(cache->size);
}


static inline void
object_cache_free(object_cache*, void* object, uint32)
{
	free(object);
}


static inline void
object_cache_get_usage(object_cache*, size_t* _used)
{
	*_used = 0;
}


#define B_KERNEL_RESOURCE_PAGES			0x01
#define B_KERNEL_RESOURCE_MEMORY		0x02
#define B_KERNEL_RESOURCE_ADDRESS_SPACE	0x08
#define B_NO_LOW_RESOURCE				0
#define B_LOW_RESOURCE_NOTE				1
#define B_LOW_RESOURCE_WARNING			2
#define B_LOW_RESOURCE_CRITICAL			3


static inline int32
low_resource_state(uint32)
{
	return B_NO_LOW_RESOURCE;
}


static inline status_t
register_low_resource_handler(void (*)(void*, uint32, int32), void*, uint32,
	int32)
{
	return B_OK;
}


static inline status_t
unregister_low_resource_handler(void (*)(void*, uint32, int32), void*)
{
	return B_OK;
}


static inline size_t
vm_page_num_pages()
{
	return 1024 * 1024;
}


#ifndef B_PAGE_SIZE
#	define B_PAGE_SIZE	4096
#endif
#ifndef SIZE_MAX
#	define SIZE_MAX	UINTPTR_MAX
#endif

// defined in the block cache, after their first use
size_t block_cache_used_memory();
status_t block_cache_init();


namespace FSShell {

fssh_status_t
block_cache_init()
{
	return ::block_cache_init();
}

}	// namespace FSShell


#endif	// KERNEL_BLOCK_CACHE_H
