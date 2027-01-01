/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Areas, teams and users for a host test. An area is memory of the test; a
 * clone is the same memory under another number. The calling team is what the
 * test says.
 */

#ifndef R5_GPU_HOST_AREAS_H
#define R5_GPU_HOST_AREAS_H

#include <pthread.h>
#include <unistd.h>

#define B_KERNEL_AREA (1 << 14)
#define REGION_NO_PRIVATE_MAP 0
#define kHostAreas 8192

struct host_pages {
	void*	base;
	int		refs;
	void	(*gone)(void* base);	/* NULL: free() */
};

struct host_area {
	bool		live;
	team_id		team;		/* 0: the kernel */
	size_t		size;
	host_pages*	pages;
};

static host_area gHostAreas[kHostAreas];
static area_id gHostNextArea = 1;
static pthread_mutex_t gHostAreaLock = PTHREAD_MUTEX_INITIALIZER;
/* The caller. */
static __thread team_id tHostTeam = 7;
static __thread uid_t tHostUser = 1000;
static __thread const char* tHostArgs = "/bin/test";
/* An address no program may use, and one it may only read. */
static uint8 gHostBad[64];
static uint8 gHostReadOnly[4096];
/* A team that ended. */
static bool gHostTeamGone[256];

#define geteuid() tHostUser


static inline bool
host_inside(const void* at, size_t size, const uint8* from, size_t bytes)
{
	return (uintptr_t)at + size > (uintptr_t)from
		&& (uintptr_t)at < (uintptr_t)from + bytes;
}


static inline bool
is_user_address_range(const void* at, size_t size)
{
	return at != NULL && !host_inside(at, size, gHostBad, sizeof(gHostBad));
}


static inline status_t
user_memcpy(void* to, const void* from, size_t bytes)
{
	if (host_inside(to, bytes, gHostReadOnly, sizeof(gHostReadOnly)))
		return B_BAD_ADDRESS;
	if (bytes > 0)
		memcpy(to, from, bytes);
	return B_OK;
}


static inline status_t
_get_team_info(team_id, team_info* info, size_t)
{
	memset(info, 0, sizeof(*info));
	strncpy(info->args, tHostArgs, sizeof(info->args) - 1);
	return B_OK;
}


/* With the lock. */
static inline area_id
host_area_add(team_id team, size_t size, host_pages* pages)
{
	for (int i = 0; i < kHostAreas; i++) {
		area_id at = gHostNextArea;
		gHostNextArea = at + 1 < kHostAreas ? at + 1 : 1;
		if (!gHostAreas[at].live) {
			pages->refs++;
			gHostAreas[at].live = true;
			gHostAreas[at].team = team;
			gHostAreas[at].size = size;
			gHostAreas[at].pages = pages;
			return at;
		}
	}
	return B_NO_MEMORY;
}


static inline area_id
create_area(const char*, void** address, uint32, size_t size, uint32, uint32)
{
	host_pages* pages = (host_pages*)calloc(1, sizeof(host_pages));
	pages->base = aligned_alloc(B_PAGE_SIZE, size);
	memset(pages->base, 0, size);
	*address = pages->base;
	pthread_mutex_lock(&gHostAreaLock);
	area_id area = host_area_add(0, size, pages);
	pthread_mutex_unlock(&gHostAreaLock);
	if (area < 0) {
		free(pages->base);
		free(pages);
	}
	return area;
}


static inline status_t
delete_area(area_id id)
{
	if (id <= 0 || id >= kHostAreas)
		return B_BAD_VALUE;
	pthread_mutex_lock(&gHostAreaLock);
	if (!gHostAreas[id].live) {
		pthread_mutex_unlock(&gHostAreaLock);
		return B_BAD_VALUE;
	}
	host_pages* pages = gHostAreas[id].pages;
	gHostAreas[id].live = false;
	bool last = --pages->refs == 0;
	pthread_mutex_unlock(&gHostAreaLock);
	if (last) {
		if (pages->gone != NULL)
			pages->gone(pages->base);
		else
			free(pages->base);
		free(pages);
	}
	return B_OK;
}


static inline status_t
get_area_info(area_id id, area_info* info)
{
	if (id <= 0 || id >= kHostAreas)
		return B_BAD_VALUE;
	pthread_mutex_lock(&gHostAreaLock);
	bool live = gHostAreas[id].live;
	if (live) {
		info->team = gHostAreas[id].team;
		info->address = gHostAreas[id].pages->base;
		info->size = gHostAreas[id].size;
	}
	pthread_mutex_unlock(&gHostAreaLock);
	return live ? B_OK : B_BAD_VALUE;
}


extern "C" inline area_id
vm_clone_area(team_id team, const char*, void** address, uint32, uint32, uint32,
	area_id source, bool)
{
	if (source <= 0 || source >= kHostAreas)
		return B_BAD_VALUE;
	area_id area = B_BAD_VALUE;
	pthread_mutex_lock(&gHostAreaLock);
	const host_area& from = gHostAreas[source];
	if (from.live) {
		*address = from.pages->base;
		area = host_area_add(team, from.size, from.pages);
	}
	pthread_mutex_unlock(&gHostAreaLock);
	return area;
}


extern "C" inline status_t
vm_delete_area(team_id team, area_id id, bool)
{
	area_info info;
	if (get_area_info(id, &info) != B_OK || info.team != team)
		return B_BAD_VALUE;
	return delete_area(id);
}


/* What the kernel does when a program ends. */
static inline void
host_team_ends(team_id team)
{
	__atomic_store_n(&gHostTeamGone[team], true, __ATOMIC_SEQ_CST);
	for (int i = 1; i < kHostAreas; i++) {
		area_info info;
		if (get_area_info(i, &info) == B_OK && info.team == team)
			delete_area(i);
	}
}


static inline int
host_areas_left()
{
	int left = 0;
	for (int i = 1; i < kHostAreas; i++)
		left += gHostAreas[i].live ? 1 : 0;
	return left;
}


extern "C" inline status_t
vm_set_area_page_memory_type(area_id, uint32)
{
	return B_OK;
}


extern "C" inline team_id team_get_current_team_id(void) { return tHostTeam; }


extern "C" inline bool
team_is_valid(team_id team)
{
	return !__atomic_load_n(&gHostTeamGone[team], __ATOMIC_SEQ_CST);
}


static inline status_t
get_memory_map_etc(team_id, const void* at, size_t size, physical_entry* table,
	uint32* count)
{
	table[0].address = (phys_addr_t)(addr_t)at;
	table[0].size = size;
	*count = 1;
	return B_OK;
}

#endif
