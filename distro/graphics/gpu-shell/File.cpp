/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * An open file of the card, and the copies from and to its program.
 */


#include "Shell.h"

#include <errno.h>
#include <string.h>

#include <kernel.h>
#include <KernelExport.h>
#include <team.h>


namespace R5Shell {


// #pragma mark - copying


status_t
copy_in(void* buffer, size_t length, void* local, size_t bytes)
{
	if (buffer == NULL || length < bytes)
		return B_BAD_VALUE;
	if (!is_user_address_range(buffer, bytes)
		|| user_memcpy(local, buffer, bytes) != B_OK)
		return B_BAD_ADDRESS;
	// every call starts with its size
	uint32 size;
	memcpy(&size, local, sizeof(size));
	return size == bytes ? B_OK : B_BAD_VALUE;
}


status_t
copy_out(void* buffer, size_t length, const void* local, size_t bytes)
{
	if (length < bytes || !is_user_address_range(buffer, bytes)
		|| user_memcpy(buffer, local, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
copy_list_in(void* local, uint64 address, size_t bytes)
{
	const void* from = (const void*)(addr_t)address;
	if (bytes == 0)
		return B_OK;
	if (!is_user_address_range(from, bytes)
		|| user_memcpy(local, from, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
copy_list_out(uint64 address, const void* local, size_t bytes)
{
	void* to = (void*)(addr_t)address;
	if (bytes == 0)
		return B_OK;
	if (!is_user_address_range(to, bytes)
		|| user_memcpy(to, local, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
to_status(int answer)
{
	switch (answer) {
		case R5_CORE_OK:
			return B_OK;
		case R5_CORE_NO_MEMORY:
			return B_NO_MEMORY;
		case R5_CORE_BAD_VALUE:
			return B_BAD_VALUE;
		case R5_CORE_BUSY:
			return B_BUSY;
		case R5_CORE_NOT_SUPPORTED:
			return B_NOT_SUPPORTED;
		case R5_CORE_LOST:
			return ECANCELED;
	}
	return B_ERROR;
}


/*!	Its first argument is a path that any program can choose, so the team must
	be root's as well (r5_share_compositor_caller()).
*/
bool
caller_is_app_server()
{
	team_info info;
	if (_get_team_info(B_CURRENT_TEAM, &info, sizeof(info)) != B_OK)
		return false;
#ifdef R5_SCREEN_TEST
	// r5-screen-test makes pictures for the screen as app_server does. The kernel
	// has the path that was started here, not the name that a program gives itself.
	static const char kTest[] = "/boot/system/non-packaged/bin/r5-screen-test";
	const size_t length = sizeof(kTest) - 1;
	if (geteuid() == 0 && strncmp(info.args, kTest, length) == 0
		&& (info.args[length] == ' ' || info.args[length] == '\0'))
		return true;
#endif
	return r5_share_compositor_caller((uint32)geteuid(), info.args) != 0;
}


uint64
system_memory()
{
	system_info info;
	if (get_system_info(&info) != B_OK)
		return 0;
	return (uint64)info.max_pages * B_PAGE_SIZE;
}


// #pragma mark - File


File::File(team_id team, uid_t uid)
	:
	fNext(NULL),
	fCore(NULL),
	fTeam(team),
	fUid(uid),
	fDesktop(false),
	fContexts(0),
	fContextNumber(0),
	fLost(false),
	fGuilty(false),
	fLimitLogged(false),
	fVersionLogged(false),
	fHandles(NULL),
	fMaxHandles(0),
	fHandleCount(0),
	fFreeNumber(1),
	fMappings(NULL),
	fMappingCount(0),
	fMappingRoom(0),
	fLast(0),
	fOldContext(0),
	fStale(false),
	fFinished(0),
	fRetired(0),
	fFenceTeam(NULL),
	fFenceBlock(0),
	fDirty(false)
{
	memset(fHeld, 0, sizeof(fHeld));
	memset(fMade, 0, sizeof(fMade));
	memset(fExports, 0, sizeof(fExports));
	memset(fExported, 0, sizeof(fExported));
	memset(fEmpty, 0, sizeof(fEmpty));
	memset(fSyncs, 0, sizeof(fSyncs));
	memset(fLastOnRing, 0, sizeof(fLastOnRing));
	memset(fBusy, 0, sizeof(fBusy));
}


File::~File()
{
	free(fMappings);
	free(fHandles);
}


/*! Makes the table larger when it has to be. */
bool
File::HasRoomFor(uint32 number)
{
	if (number <= fMaxHandles)
		return true;
	const uint32 room = fMaxHandles == 0 ? 64 : fMaxHandles * 2;
	void* handles = realloc(fHandles, room * sizeof(Handle*));
	if (handles == NULL)
		return false;
	fHandles = (Handle**)handles;
	memset(fHandles + fMaxHandles, 0, (room - fMaxHandles) * sizeof(Handle*));
	fMaxHandles = room;
	return true;
}


Handle*
File::HandleFor(uint32 number) const
{
	if (number == 0 || number > fMaxHandles)
		return NULL;
	return fHandles[number - 1];
}


SyncObject*
File::SyncFor(uint32 number)
{
	if (number == 0 || number > kMaxSync || !fSyncs[number - 1].live)
		return NULL;
	return fSyncs + number - 1;
}


uint32
File::FirstAfter(uint64 va) const
{
	uint32 low = 0;
	uint32 high = fMappingCount;
	while (low < high) {
		uint32 middle = (low + high) / 2;
		if (fMappings[middle].va + fMappings[middle].bytes > va)
			high = middle;
		else
			low = middle + 1;
	}
	return low;
}


bool
File::Overlaps(uint64 va, uint64 bytes) const
{
	uint32 index = FirstAfter(va);
	return index < fMappingCount && fMappings[index].va < va + bytes;
}


bool
File::Cuts(uint64 va, uint64 bytes) const
{
	uint64 end = va + bytes;
	for (uint32 i = FirstAfter(va); i < fMappingCount; i++) {
		const r5_core_mapping& mapping = fMappings[i];
		if (mapping.va >= end)
			break;
		if (mapping.va < va || mapping.va + mapping.bytes > end)
			return true;
	}
	return false;
}


bool
File::Covers(uint64 va, uint64 bytes) const
{
	uint64 end = va + bytes;
	for (uint32 i = FirstAfter(va); i < fMappingCount; i++) {
		if (fMappings[i].va > va)
			return false;
		va = fMappings[i].va + fMappings[i].bytes;
		if (va >= end)
			return true;
	}
	return false;
}


status_t
File::Insert(const r5_core_mapping& mapping)
{
	if (fMappingCount == fMappingRoom) {
		uint32 room = fMappingRoom == 0 ? 64 : fMappingRoom * 2;
		void* mappings = realloc(fMappings, room * sizeof(r5_core_mapping));
		if (mappings == NULL)
			return B_NO_MEMORY;
		fMappings = (r5_core_mapping*)mappings;
		fMappingRoom = room;
	}
	uint32 index = FirstAfter(mapping.va);
	memmove(&fMappings[index + 1], &fMappings[index],
		(fMappingCount - index) * sizeof(r5_core_mapping));
	fMappings[index] = mapping;
	fMappingCount++;
	return B_OK;
}


void
File::Remove(uint32 index)
{
	fMappingCount--;
	memmove(&fMappings[index], &fMappings[index + 1],
		(fMappingCount - index) * sizeof(r5_core_mapping));
}


bool
File::OverlapsEmpty(uint64 va, uint64 bytes) const
{
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (fEmpty[i].bytes != 0 && fEmpty[i].va < va + bytes
			&& va < fEmpty[i].va + fEmpty[i].bytes)
			return true;
	}
	return false;
}


status_t
File::AddEmpty(uint64 va, uint64 bytes)
{
	int32 free = -1;
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (fEmpty[i].bytes == 0)
			free = free < 0 ? (int32)i : free;
		else if (fEmpty[i].va <= va
			&& va + bytes <= fEmpty[i].va + fEmpty[i].bytes)
			return B_OK;
	}
	if (free < 0)
		return B_NO_MEMORY;
	fEmpty[free].va = va;
	fEmpty[free].bytes = bytes;
	return B_OK;
}


/*!	Ranges can lie in each other. What they leave in front of this one all ends
	where it begins, so the longest of those covers the others; behind it the same.
	Without room for the two nothing changes.
*/
bool
File::RemoveEmpty(uint64 va, uint64 bytes)
{
	uint32 room = 0;
	uint64 front = 0;
	uint64 back = 0;
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (fEmpty[i].bytes == 0) {
			room++;
			continue;
		}
		if (!r5_range_overlap(va, bytes, fEmpty[i].va, fEmpty[i].bytes))
			continue;
		room++;
		uint64 before = 0;
		uint64 after = 0;
		r5_range_cut(fEmpty[i].va, fEmpty[i].bytes, va, bytes, &before, &after);
		front = max_c(front, before);
		back = max_c(back, after);
	}
	// a range that this one does not touch may cover one of them
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		const uint64 start = fEmpty[i].va;
		const uint64 end = start + fEmpty[i].bytes;
		if (start == end || (start < va + bytes && va < end))
			continue;
		if (start <= va - front && end >= va)
			front = 0;
		if (start <= va + bytes && end >= va + bytes + back)
			back = 0;
	}
	if ((front != 0 ? 1u : 0u) + (back != 0 ? 1u : 0u) > room)
		return false;

	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (r5_range_overlap(va, bytes, fEmpty[i].va, fEmpty[i].bytes))
			fEmpty[i].bytes = 0;
	}
	if (front != 0)
		AddEmpty(va - front, front);
	if (back != 0)
		AddEmpty(va + bytes, back);
	return true;
}


}	// namespace R5Shell
