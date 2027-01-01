/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What elf_tls.h and elf_tls.cpp take from the Haiku headers, for
 * scripts/test-tls-blocks.cpp on a Linux host. The headers next to this one
 * only include it.
 */
#ifndef R5_TLS_HOST_H
#define R5_TLS_HOST_H


#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include <algorithm>
#include <new>
#include <vector>


typedef int8_t		int8;
typedef uint8_t		uint8;
typedef int32_t		int32;
typedef uint32_t	uint32;
typedef int64_t		int64;
typedef uint64_t	uint64;
typedef uintptr_t	addr_t;
typedef int32		status_t;
typedef int32		area_id;
typedef int32		team_id;

#define B_OK			0
#define B_NO_MEMORY		((status_t)0x80000000)
#define B_CURRENT_TEAM	0
#define B_PAGE_SIZE		4096
#define TLS_MAX_KEYS	64
#define B_HAIKU_64_BIT	1

#define B_RANDOMIZED_ANY_ADDRESS	6
#define B_NO_LOCK		0
#define B_READ_AREA		1
#define B_WRITE_AREA	2


struct area_info {
	area_id	area;
	size_t	size;
	void*	address;
};

// The test's threads and areas.
status_t _kern_get_next_area_info(team_id team, ssize_t* cookie,
	area_info* info);
area_id _kern_create_area(const char* name, void** address,
	uint32 addressSpec, size_t size, uint32 lock, uint32 protection);
area_id _kern_area_for(void* address);
status_t _kern_delete_area(area_id area);
void _kern_debugger(const char* message);
void _kern_exit_team(status_t status);

extern bool gProgramLoaded;

void* tls_get(int32 index);
void tls_set(int32 index, void* value);


struct recursive_lock {
	pthread_mutex_t	mutex;
};

#define RECURSIVE_LOCK_INITIALIZER(name) \
	{ PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP }

inline void
recursive_lock_init(recursive_lock* lock, const char*)
{
	*lock = RECURSIVE_LOCK_INITIALIZER("");
}


class RecursiveLocker {
public:
	RecursiveLocker(recursive_lock& lock)
		:
		fLock(lock)
	{
		pthread_mutex_lock(&fLock.mutex);
	}

	~RecursiveLocker()
	{
		pthread_mutex_unlock(&fLock.mutex);
	}

private:
	recursive_lock&	fLock;
};


namespace utility {
	using std::vector;
}


#endif	// R5_TLS_HOST_H
