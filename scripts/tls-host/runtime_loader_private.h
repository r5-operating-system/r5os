/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What elf_tls.h and elf_tls.cpp take from the Haiku headers, for
 * scripts/test-tls-generation.cpp on a Linux host. The headers next to this
 * one only include it. Everything is in one thread, so the locks are empty.
 */
#ifndef R5_TLS_HOST_H
#define R5_TLS_HOST_H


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
#define TLS_DTV_OFFSET	0


struct area_info {
	area_id	area;
	size_t	size;
	void*	address;
};

// The test's stack: thread pointer and static TLS block.
status_t _kern_get_next_area_info(team_id team, ssize_t* cookie,
	area_info* info);
status_t _kern_resize_area(area_id area, size_t newSize);

void* tls_get(int32 index);
void** tls_address(int32 index);
void tls_set(int32 index, void* value);


struct recursive_lock {
	const char*	name;
};

#define RECURSIVE_LOCK_INITIALIZER(name) { name }

inline void
recursive_lock_init(recursive_lock*, const char*)
{
}


class RecursiveLocker {
public:
	RecursiveLocker(recursive_lock&) {}
	~RecursiveLocker() {}
};


namespace utility {
	using std::vector;
}


#endif	// R5_TLS_HOST_H
