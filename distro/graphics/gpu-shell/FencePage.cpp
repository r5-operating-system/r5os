/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The page on which a program reads the state of its sync objects without a
 * call. r5_gpu.h says what a reader may count on.
 */


#include "Shell.h"

#include <new>

#include <string.h>

#include <KernelExport.h>
#include <team.h>
#include <vm/vm.h>


namespace R5Shell {


static_assert(sizeof(r5_gpu_fence_page) <= R5_GPU_FENCE_BLOCK_BYTES
	&& R5_GPU_FENCE_BLOCK_BYTES % B_PAGE_SIZE == 0, "a block of a fence page");


static r5_gpu_fence_page*
block_of(FenceTeam* team, uint32 block)
{
	return (r5_gpu_fence_page*)(team->pages + block * R5_GPU_FENCE_BLOCK_BYTES);
}


/*!	A number that is odd while the rest changes. The fences keep the rest between
	the two, also on a processor that writes in another order.
*/
static void
write_begin(r5_gpu_fence_page* page)
{
	__atomic_store_n(&page->seq, page->seq + 1, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
}


static void
write_end(r5_gpu_fence_page* page)
{
	__atomic_thread_fence(__ATOMIC_RELEASE);
	__atomic_store_n(&page->seq, page->seq + 1, __ATOMIC_RELAXED);
}


/*!	One count for all teams and cards. A program can lose its pages and get others,
	and an old file must not pass for a new one then (r5_drm_file_key()).
*/
static uint32
next_generation()
{
	static int32 sLast = 0;
	uint32 next;
	do {
		next = (uint32)atomic_add(&sLast, 1) + 1;
	} while (next == 0);
	return next;
}


/*!	Only for the team that asked first. A child after fork() has the area, too,
	and reads its parent's block.
*/
status_t
Card::_FencePage(File* file, void* buffer, size_t length)
{
	r5_gpu_fence_page_map in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	team_id team = team_get_current_team_id();
	if (file->fFenceTeam == NULL)
		status = _AttachPage(file, team);
	else if (file->fFenceTeam->team != team)
		status = B_NOT_ALLOWED;
	else
		status = _ShowPages(file->fFenceTeam);
	if (status != B_OK)
		return status;

	in.area = file->fFenceTeam->userArea;
	in.offset = file->fFenceBlock * R5_GPU_FENCE_BLOCK_BYTES;
	in.generation = block_of(file->fFenceTeam, file->fFenceBlock)->generation;
	in._pad = 0;
	return copy_out(buffer, length, &in, sizeof(in));
}


status_t
Card::_AttachPage(File* file, team_id teamID)
{
	_ReapPages();
	FenceTeam* team = fFenceTeams;
	while (team != NULL && team->team != teamID)
		team = team->next;
	// After exec() a child of the old program can still read its pages. The new
	// program gets others, unless a file from before is still open.
	if (team != NULL && team->used == 0 && !_HasArea(team)) {
		_DropPages(team);
		team = NULL;
	}
	if (team == NULL) {
		if (!_MakeFenceRoom(file->fUid))
			return B_NO_MEMORY;
		team = new(std::nothrow) FenceTeam;
		if (team == NULL)
			return B_NO_MEMORY;
		const size_t size = kFenceBlocks * R5_GPU_FENCE_BLOCK_BYTES;
		void* pages = NULL;
		area_id area = create_area("r5 gpu fence pages", &pages,
			B_ANY_KERNEL_ADDRESS, size, B_FULL_LOCK,
			B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		if (area < 0) {
			delete team;
			return area;
		}
		memset(pages, 0, size);
		team->next = fFenceTeams;
		fFenceTeams = team;
		team->team = teamID;
		team->uid = file->fUid;
		team->kernelArea = area;
		team->userArea = -1;
		team->pages = (uint8*)pages;
		team->used = 0;
	}

	status_t status = _ShowPages(team);
	uint32 block = 0;
	while (block < kFenceBlocks && (team->used & (1u << block)) != 0)
		block++;
	if (status == B_OK && block == kFenceBlocks)
		status = B_BUSY;
	if (status != B_OK) {
		if (team->used == 0)
			_DropPages(team);
		return status;
	}

	r5_gpu_fence_page* page = block_of(team, block);
	write_begin(page);
	page->magic = R5_GPU_FENCE_MAGIC;
	page->version = R5_GPU_FENCE_VERSION;
	// until _PublishPage(), at the end of this call
	page->flags = R5_GPU_FENCE_GONE;
	page->generation = next_generation();
	page->slot_count = R5_GPU_FENCE_SLOTS;
	page->retired = 0;
	memset(page->slot, 0, sizeof(page->slot));
	write_end(page);
	team->used |= 1u << block;
	file->fFenceTeam = team;
	file->fFenceBlock = block;
	file->fDirty = true;
	return B_OK;
}


/*! Not after exec(), which takes all areas of the team. */
bool
Card::_HasArea(const FenceTeam* team) const
{
	area_info info;
	return team->userArea >= 0
		&& get_area_info(team->userArea, &info) == B_OK
		&& info.team == team->team;
}


status_t
Card::_ShowPages(FenceTeam* team)
{
	if (_HasArea(team))
		return B_OK;

	// The program can neither write there nor take the area away.
	void* address = NULL;
	area_id area = vm_clone_area(team->team, "r5 gpu fence page", &address,
		B_ANY_ADDRESS, B_READ_AREA | B_KERNEL_AREA, REGION_NO_PRIVATE_MAP,
		team->kernelArea, true);
	if (area < 0)
		return area;
	team->userArea = area;
	return B_OK;
}


/*! Writes what changed, and nothing when nothing did. */
void
Card::_PublishPage(File* file)
{
	r5_gpu_fence_page* page = block_of(file->fFenceTeam, file->fFenceBlock);
	memset(fSlots, 0, sizeof(fSlots));
	for (uint32 i = 0; i < kMaxSync; i++) {
		if (!file->fSyncs[i].live)
			continue;
		fSlots[i].point = file->fSyncs[i].point;
		fSlots[i].submitted = file->fSyncs[i].submitted;
		fSlots[i].flags = R5_GPU_FENCE_SLOT_LIVE;
	}
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (!fJobs[i].live)
			continue;
		for (uint32 k = 0; k < fJobs[i].signalCount; k++) {
			SyncObject* sync = fJobs[i].signals[k];
			if (sync != NULL && sync->owner == file)
				fSlots[sync - file->fSyncs].flags |= R5_GPU_FENCE_SLOT_PENDING;
		}
	}
	uint32 flags = _Gone(file) ? R5_GPU_FENCE_GONE : 0;

	if (page->flags == flags && page->retired == file->fRetired
		&& memcmp(page->slot, fSlots, sizeof(fSlots)) == 0)
		return;
	write_begin(page);
	page->flags = flags;
	page->retired = file->fRetired;
	for (uint32 i = 0; i < kMaxSync; i++) {
		if (memcmp(&page->slot[i], &fSlots[i], sizeof(fSlots[i])) != 0)
			page->slot[i] = fSlots[i];
	}
	write_end(page);
}


/*!	The program keeps the area, so a thread of it that still looks there finds
	that the block is closed, and does not crash.
*/
void
Card::_ClosePage(File* file)
{
	FenceTeam* team = file->fFenceTeam;
	if (team == NULL)
		return;
	file->fFenceTeam = NULL;
	r5_gpu_fence_page* page = block_of(team, file->fFenceBlock);
	write_begin(page);
	page->flags = R5_GPU_FENCE_GONE | R5_GPU_FENCE_CLOSED;
	page->generation = next_generation();
	page->retired = 0;
	memset(page->slot, 0, sizeof(page->slot));
	write_end(page);
	team->used &= ~(1u << file->fFenceBlock);
	_ReapPages();
}


/*!	A program without an open file keeps its pages while it lives. Its next file
	gets a block in them, not one more area in the program.
*/
void
Card::_ReapPages()
{
	FenceTeam* next;
	for (FenceTeam* team = fFenceTeams; team != NULL; team = next) {
		next = team->next;
		if (team->used == 0 && !team_is_valid(team->team))
			_DropPages(team);
	}
}


void
Card::_DropPages(FenceTeam* team)
{
	FenceTeam** link = &fFenceTeams;
	while (*link != team)
		link = &(*link)->next;
	*link = team->next;
	delete_area(team->kernelArea);
	delete team;
}


/*!	Room for one more program of this account. At the limit, one of its programs
	without an open file loses its pages; its next file gets another area.
*/
bool
Card::_MakeFenceRoom(uid_t uid)
{
	if (uid == 0)
		return true;
	uint32 count = 0;
	FenceTeam* unused = NULL;
	for (FenceTeam* team = fFenceTeams; team != NULL; team = team->next) {
		if (team->uid != uid)
			continue;
		count++;
		if (team->used == 0)
			unused = team;
	}
	if (count < kMaxUserFenceTeams)
		return true;
	if (unused == NULL)
		return false;
	_DropPages(unused);
	return true;
}


}	// namespace R5Shell
