/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Buffers: making them, their addresses, and showing them to a program and to
 * app_server.
 */


#include "Shell.h"
#include "r5_screen_calls.h"

#include <errno.h>
#include <new>
#include <string.h>

#include <GraphicsDefs.h>
#include <kernel.h>
#include <KernelExport.h>
#include <team.h>
#include <util/Random.h>
#include <vm/vm.h>


namespace R5Shell {


static status_t
share_status(int reason)
{
	switch (r5_share_error(reason)) {
		case R5_SHARE_E_OK:
			return B_OK;
		case R5_SHARE_E_NOT_ALLOWED:
			return B_NOT_ALLOWED;
		case R5_SHARE_E_NO_MEMORY:
			return B_NO_MEMORY;
		case R5_SHARE_E_CANCELED:
			return ECANCELED;
	}
	return B_BAD_VALUE;
}


// #pragma mark - making and freeing


status_t
Card::_CreateBuffer(File* file, void* buffer, size_t length)
{
	r5_gpu_bo in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("BO_CREATE", "copy", status);
	if (in.bytes == 0 || in.bytes > ~(uint64)0 - B_PAGE_SIZE)
		return _Refuse("BO_CREATE", "size", B_BAD_VALUE);
	if (in.domain != R5_GPU_DOMAIN_VRAM && in.domain != R5_GPU_DOMAIN_GTT
		&& in.domain != R5_GPU_DOMAIN_OA)
		return _Refuse("BO_CREATE", "domain", B_BAD_VALUE);
	in.bytes = (in.bytes + B_PAGE_SIZE - 1) & ~(uint64)(B_PAGE_SIZE - 1);

	status = _MakeBuffer(file, "BO_CREATE", in.domain, &in.flags, &in.bytes, NULL,
		false, &in.handle);
	if (status != B_OK)
		return status;

	in.area = -1;
	status = copy_out(buffer, length, &in, sizeof(in));
	// then the program does not know its number
	if (status != B_OK)
		_RemoveHandle(file, in.handle);
	_Unlock();
	return status;
}


/*!	When it returns B_OK the caller has the lock. It must not let go of it before
	the program has the number, or the buffer is gone again: another thread of the
	program can guess the number and free it, and then it may be another buffer's.
*/
status_t
Card::_MakeBuffer(File* file, const char* call, uint32 domain, uint32* flags,
	uint64* _bytes, r5_core_picture* picture, bool own, uint32* _number)
{
	Memory* memory = new(std::nothrow) Memory;
	if (memory == NULL)
		return B_NO_MEMORY;
	memset(memory, 0, sizeof(*memory));
	memory->domain = domain;
	memory->bytes = *_bytes;
	memory->desktop = file->fDesktop
		&& team_get_current_team_id() == file->fTeam;

	const uint64 bytes = *_bytes;
	_Lock();
	status_t status = _CheckRoom(file, memory);
	if (status != B_OK) {
		_Unlock();
		delete memory;
		return status;
	}
	// The core may take long. What this one needs counts from now on.
	_Count(memory, true);
	file->fHeld[domain] += bytes;
	_Unlock();

	if (picture != NULL) {
		status = to_status(fOps->scanout(file->fCore, own, picture,
			&memory->bo));
	} else {
		status = to_status(fOps->bo_create(file->fCore, domain, flags, bytes,
			&memory->bo));
	}

	_Lock();
	file->fHeld[domain] -= bytes;
	if (status != B_OK) {
		_Count(memory, false);
		_Unlock();
		delete memory;
		return _Refuse(call, "core", status);
	}
	if (picture != NULL && picture->bytes != bytes) {
		// the core knows how large it is, and made it already
		_Count(memory, false);
		memory->bytes = *_bytes = picture->bytes;
		_Count(memory, true);
	}
	memory->refs = 1;
	memory->flags = *flags;
	memory->creator = file;
	file->fMade[domain] += memory->bytes;
	memory->next = fAllMemory;
	memory->link = &fAllMemory;
	if (memory->next != NULL)
		memory->next->link = &memory->next;
	fAllMemory = memory;

	status = _AddHandle(file, memory, _number);
	if (status != B_OK)
		_Unlock();
	return status;
}


/*!	A buffer for a screen, at an address of the caller. Showing it is not done
	here: app_server does that through its accelerant.
*/
status_t
Card::_Scanout(File* file, void* buffer, size_t length)
{
	if (fOps->scanout == NULL)
		return B_NOT_SUPPORTED;
	r5_gpu_scanout in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.flags != 0
		|| (in.which != R5_GPU_SCANOUT_MAIN && in.which != R5_GPU_SCANOUT_NEW))
		return _Refuse("SCANOUT_BO", "which", B_BAD_VALUE);
	if (!caller_is_app_server())
		return _Refuse("SCANOUT_BO", "team", B_NOT_ALLOWED);

	const bool own = in.which == R5_GPU_SCANOUT_MAIN;
	r5_core_picture picture;
	memset(&picture, 0, sizeof(picture));
	in.bytes = 0;
	if (!own) {
		if (in.width == 0 || in.height == 0 || in.width > 16384
			|| in.height > 16384 || in.bytes_per_row < in.width * 4
			|| in.bytes_per_row % R5_GPU_SCANOUT_PITCH_ALIGN != 0
			|| (uint64)in.bytes_per_row * in.height > R5_GPU_SCANOUT_MAX_BYTES)
			return _Refuse("SCANOUT_BO", "size", B_BAD_VALUE);
		// 0: the program does not say it, an ordinary picture
		if (in.format != 0 && in.format != B_RGB32
			&& in.format != R5_GPU_SCANOUT_RGB10)
			return _Refuse("SCANOUT_BO", "format", B_BAD_VALUE);
		if (in.format == R5_GPU_SCANOUT_RGB10)
			picture.format = R5_SCREEN_FORMAT_10;
		picture.width = in.width;
		picture.height = in.height;
		picture.bytes_per_row = in.bytes_per_row;
		in.bytes = ((uint64)in.bytes_per_row * in.height + B_PAGE_SIZE - 1)
			& ~(uint64)(B_PAGE_SIZE - 1);
		picture.bytes = in.bytes;
	}
	uint32 flags = 0;
	// a card inside a processor may have no memory of its own
	status = _MakeBuffer(file, "SCANOUT_BO", fFacts.info.vram_bytes != 0
			? R5_GPU_DOMAIN_VRAM : R5_GPU_DOMAIN_GTT, &flags,
		&in.bytes, &picture, own, &in.handle);
	if (status != B_OK)
		return status;

	// the places where R5's own driver puts them too
	r5_gpu_va map;
	memset(&map, 0, sizeof(map));
	map.context = 1;
	map.handle = in.handle;
	map.map_bytes = in.bytes;
	map.gpu_va = 4ull << 30;
	while (file->Overlaps(map.gpu_va, map.map_bytes)
		|| file->OverlapsEmpty(map.gpu_va, map.map_bytes))
		map.gpu_va += R5_GPU_SCANOUT_MAX_BYTES;
	status = _MapAddress(file, map, "SCANOUT_BO", false);
	if (status == B_OK) {
		in.gpu_va = map.gpu_va;
		in.width = picture.width;
		in.height = picture.height;
		in.bytes_per_row = picture.bytes_per_row;
		in.format = picture.format == R5_SCREEN_FORMAT_10
			? R5_GPU_SCANOUT_RGB10 : (uint32)B_RGB32;
		in.display_offset = picture.number;
		status = copy_out(buffer, length, &in, sizeof(in));
	}
	if (status != B_OK)
		_RemoveHandle(file, in.handle);
	_Unlock();
	return status;
}


status_t
Card::_FreeBuffer(File* file, void* buffer, size_t length)
{
	r5_gpu_bo in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (file->HandleFor(in.handle) == NULL)
		return B_BAD_VALUE;
	_RemoveHandle(file, in.handle);
	return B_OK;
}


/*!	Memory is what limits a program, not a number of buffers. What a card uses of
	the computer's memory stays locked, so all programs together have half of it.
	The last part of that is only for app_server: then the program that asks for
	too much is refused, and not the desktop.
*/
status_t
Card::_CheckRoom(File* file, const Memory* memory)
{
	const uint64 bytes = memory->bytes;
	if (memory->domain == R5_GPU_DOMAIN_VRAM) {
		// what only its exports still keep; two of them may be of one buffer
		uint64 held = file->fHeld[R5_GPU_DOMAIN_VRAM];
		for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++) {
			const Memory* other = file->fExported[i];
			if (other == NULL || other->domain != R5_GPU_DOMAIN_VRAM
				|| other->creator != file || other->creatorHandles > 0)
				continue;
			bool counted = false;
			for (uint32 k = 0; k < i && !counted; k++)
				counted = file->fExported[k] == other;
			if (!counted)
				held += other->bytes;
		}
		if (!r5_vram_fits(fFacts.info.vram_bytes, held, 0, bytes))
			return _Refuse("BO_CREATE", "vram", B_NO_MEMORY);
	}

	const uint64 all = fUsed[R5_GPU_DOMAIN_GTT] + fMemories * kBufferCost;
	const uint64 desktop = fDesktopUsed[R5_GPU_DOMAIN_GTT]
		+ fDesktopMemories * kBufferCost;
	const uint64 locked = memory->domain == R5_GPU_DOMAIN_GTT ? bytes : 0;
	const char* why = NULL;
	if (locked > ~(uint64)0 - kBufferCost
		|| !r5_gtt_fits(fMemoryLimit, all, locked + kBufferCost)
		|| (!memory->desktop && !r5_gtt_fits(fMemoryLimit - fDesktopPart,
			all - desktop, locked + kBufferCost)))
		why = "gtt";
	else if (fMemories >= fMaxMemories
		|| (!memory->desktop && fMemories - fDesktopMemories
			>= fMaxMemories - fMaxMemories / 4))
		why = "buffers";
	if (why == NULL)
		return B_OK;
	if (!file->fLimitLogged) {
		file->fLimitLogged = true;
		dprintf("%s: no room (%s) for %" B_PRIu64 " KB of team %" B_PRId32
			": all programs hold %" B_PRIu64 " MB in %" B_PRIu32 " buffers, "
			"app_server %" B_PRIu64 " MB of it\n", fSettings.driver, why,
			bytes >> 10, team_get_current_team_id(),
			fUsed[R5_GPU_DOMAIN_GTT] >> 20, fMemories,
			fDesktopUsed[R5_GPU_DOMAIN_GTT] >> 20);
	}
	return _Refuse("BO_CREATE", why, B_NO_MEMORY);
}


/*! Adds a buffer to what is in use, or takes it off. */
void
Card::_Count(const Memory* memory, bool add)
{
	const uint64 bytes = add ? memory->bytes : -memory->bytes;
	const uint32 one = add ? 1 : -1;
	fUsed[memory->domain] += bytes;
	fMemories += one;
	if (!memory->desktop)
		return;
	fDesktopUsed[memory->domain] += bytes;
	fDesktopMemories += one;

	const uint64 now = fDesktopUsed[R5_GPU_DOMAIN_VRAM]
		+ fDesktopUsed[R5_GPU_DOMAIN_GTT];
	if (now <= fDesktopMost)
		return;
	fDesktopMost = now;
	if (now < fDesktopLogged + kDesktopLogStep)
		return;
	fDesktopLogged = now;
	dprintf("%s: app_server holds %" B_PRIu64 " MB of the computer and %"
		B_PRIu64 " MB of the card, in %" B_PRIu32 " buffers\n",
		fSettings.driver, fDesktopUsed[R5_GPU_DOMAIN_GTT] >> 20,
		fDesktopUsed[R5_GPU_DOMAIN_VRAM] >> 20, fDesktopMemories);
}


/*! Takes over a reference to the memory, also when it fails. */
status_t
Card::_AddHandle(File* file, Memory* memory, uint32* _number)
{
	uint32 number = file->fFreeNumber;
	while (file->HandleFor(number) != NULL)
		number++;
	Handle* handle = file->HasRoomFor(number)
		? new(std::nothrow) Handle : NULL;
	if (handle == NULL) {
		_PutMemory(memory);
		return B_NO_MEMORY;
	}

	memset(handle, 0, sizeof(*handle));
	handle->file = file;
	handle->memory = memory;
	handle->area = -1;
	handle->areaTeam = -1;
	file->fHandles[number - 1] = handle;
	file->fFreeNumber = number + 1;
	file->fHandleCount++;
	file->fHeld[memory->domain] += memory->bytes;
	if (memory->creator == file)
		memory->creatorHandles++;
	fHandles++;
	*_number = number;
	return B_OK;
}


/*!	A job may still use the buffer, or wait for its turn to use it. Then the
	buffer and its addresses stay until that is done.
*/
void
Card::_RemoveHandle(File* file, uint32 number)
{
	Handle* handle = file->HandleFor(number);
	file->fHandles[number - 1] = NULL;
	if (number < file->fFreeNumber)
		file->fFreeNumber = number;
	file->fHandleCount--;
	file->fHeld[handle->memory->domain] -= handle->memory->bytes;
	if (handle->memory->creator == file)
		handle->memory->creatorHandles--;

	if (!r5_sched_any_live_up_to(fJobs, kMaxJobs, file->fLast)) {
		_ReleaseHandle(handle);
		return;
	}
	handle->parkedFor = file->fLast;
	handle->next = fParked;
	fParked = handle;
}


void
Card::_ReleaseHandle(Handle* handle)
{
	for (uint32 i = handle->ranges > 0
			? handle->file->FirstAfter(handle->firstVa) : 0;
			handle->ranges > 0; ) {
		if (handle->file->fMappings[i].shell == handle)
			_RemoveMapping(handle->file, i);
		else
			i++;
	}
	// A team that ended took its areas with it.
	if (handle->area >= 0 && team_is_valid(handle->areaTeam))
		vm_delete_area(handle->areaTeam, handle->area, true);
	_PutMemory(handle->memory);
	fHandles--;
	delete handle;
}


void
Card::_ReleaseParked()
{
	Handle** link = &fParked;
	while (*link != NULL) {
		Handle* handle = *link;
		if (r5_sched_any_live_up_to(fJobs, kMaxJobs, handle->parkedFor)) {
			link = &handle->next;
			continue;
		}
		*link = handle->next;
		_ReleaseHandle(handle);
	}
}


void
Card::_PutMemory(Memory* memory)
{
	if (!r5_share_ref_drop(&memory->refs))
		return;
	fOps->bo_put(memory->bo);
	*memory->link = memory->next;
	if (memory->next != NULL)
		memory->next->link = memory->link;
	_Count(memory, false);
	if (memory->creator != NULL)
		memory->creator->fMade[memory->domain] -= memory->bytes;
	delete memory;
}


/*!	Another program does not get this buffer: a child after fork() has the area
	already, and app_server imports it.
*/
status_t
Card::_MapBuffer(File* file, void* buffer, size_t length)
{
	r5_gpu_bo in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("BO_MAP", "copy", status);
	Handle* handle = file->HandleFor(in.handle);
	if (handle == NULL)
		return _Refuse("BO_MAP", "bo", B_BAD_VALUE);

	team_id team = team_get_current_team_id();
	if (handle->area >= 0 && handle->areaTeam == team) {
		// the program may have deleted it
		area_info info;
		if (get_area_info(handle->area, &info) != B_OK || info.team != team)
			handle->area = -1;
	}
	if (handle->area >= 0 && handle->areaTeam != team)
		return _Refuse("BO_MAP", "team", B_NOT_ALLOWED);
	if (handle->area < 0) {
		int32 area = -1;
		status = to_status(fOps->bo_map(handle->memory->bo, &area));
		if (status != B_OK)
			return _Refuse("BO_MAP", "core", status);
		handle->area = area;
		handle->areaTeam = team;
	}
	in.area = handle->area;
	return copy_out(buffer, length, &in, sizeof(in));
}


// #pragma mark - sharing


void
Card::_RemoveExport(File* file, uint32 index)
{
	if (!file->fExports[index].live)
		return;
	memset(&file->fExports[index], 0, sizeof(r5_share_export));
	Memory* memory = file->fExported[index];
	file->fExported[index] = NULL;
	_PutMemory(memory);
}


/*! Whether there are any left that nobody took yet. */
bool
Card::_PurgeExports(bigtime_t now)
{
	bool left = false;
	for (File* file = fFiles; file != NULL; file = file->fNext) {
		for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++) {
			if (!file->fExports[i].live)
				continue;
			if (r5_share_expired(now, file->fExports[i].made))
				_RemoveExport(file, i);
			else
				left = true;
		}
	}
	return left;
}


status_t
Card::_Export(File* file, void* buffer, size_t length)
{
	r5_gpu_bo_export in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("BO_EXPORT", "copy", status);
	if (in.version != 1)
		return _Refuse("BO_EXPORT", "version", B_BAD_VALUE);
	Handle* handle = file->HandleFor(in.handle);
	if (handle == NULL)
		return _Refuse("BO_EXPORT", "bo", B_BAD_VALUE);

	bigtime_t now = system_time();
	_PurgeExports(now);
	int reason = r5_share_check_export(in.target, R5_GPU_SHARE_COMPOSITOR,
		in.target_team, in.flags,
		r5_share_pending(file->fExports, R5_SHARE_EXPORTS_PER_FILE));
	if (reason != R5_SHARE_OK) {
		return _Refuse("BO_EXPORT", r5_share_reason(reason),
			share_status(reason));
	}

	uint32 index = 0;
	while (file->fExports[index].live)
		index++;
	r5_share_export& record = file->fExports[index];
	r5_share_make_token(++fTokens, secure_get_random<uint32>(),
		secure_get_random<uint32>(), record.token);
	record.team = team_get_current_team_id();
	record.made = now;
	record.target = in.target;
	record.live = 1;
	Memory* memory = handle->memory;
	file->fExported[index] = memory;
	r5_share_ref_hold(&memory->refs);
	memcpy(memory->exported, file->fLastOnRing, sizeof(memory->exported));

	in.bytes = memory->bytes;
	memcpy(in.token, record.token, sizeof(in.token));
	status = copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		_RemoveExport(file, index);
	else
		_Wake();		// it does not live for ever
	return status;
}


/*!	A number that is refused stays where it is, so nobody takes it from the
	program that made it.
*/
status_t
Card::_Import(File* file, void* buffer, size_t length)
{
	r5_gpu_bo_import in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("BO_IMPORT", "copy", status);
	if (in.version != 1)
		return _Refuse("BO_IMPORT", "version", B_BAD_VALUE);

	bool appServer = caller_is_app_server();
	File* exporter = appServer ? fFiles : NULL;
	int32 index = -1;
	while (exporter != NULL) {
		index = r5_share_find(exporter->fExports, R5_SHARE_EXPORTS_PER_FILE,
			in.token);
		if (index >= 0)
			break;
		exporter = exporter->fNext;
	}
	bigtime_t now = system_time();
	int reason = r5_share_check_import(appServer, in.flags,
		exporter != NULL ? &exporter->fExports[index] : NULL, in.client_team,
		now, exporter != NULL && _Gone(exporter));
	_PurgeExports(now);
	if (reason != R5_SHARE_OK) {
		return _Refuse("BO_IMPORT", r5_share_reason(reason),
			share_status(reason));
	}

	// The handle takes over the reference of the export.
	Memory* memory = exporter->fExported[index];
	r5_share_ref_hold(&memory->refs);
	status = _AddHandle(file, memory, &in.handle);
	if (status != B_OK)
		return status;
	_RemoveExport(exporter, index);

	in.domain = memory->domain;
	in.bo_flags = memory->flags;
	in._pad = 0;
	in.bytes = memory->bytes;
	status = copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		_RemoveHandle(file, in.handle);
	return status;
}


/*!	Everything that is shown is drawn on ring 0, and a job there starts after the
	jobs that it waits for. The last job on another ring can be for a later
	picture, because a video decoder works ahead. So only ring 0 counts.
*/
status_t
Card::_Mark(File* file, void* buffer, size_t length)
{
	r5_gpu_bo_mark in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	Handle* handle = file->HandleFor(in.handle);
	if (in.version != 1 || handle == NULL)
		return B_BAD_VALUE;

	Memory* memory = handle->memory;
	if (in.op == R5_GPU_MARK_SET)
		memory->ready = file->fLastOnRing[0];
	else if (in.op != R5_GPU_MARK_GET)
		return B_BAD_VALUE;
	in.sequence = memory->ready;
	return copy_out(buffer, length, &in, sizeof(in));
}


status_t
Card::_BufferFence(File* file, void* buffer, size_t length)
{
	r5_gpu_bo_fence in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.version != 1 || in.count == 0
		|| in.count > R5_GPU_BO_FENCE_HANDLES || in.up_to > fHighest)
		return B_BAD_VALUE;
	for (uint32 i = 0; i < in.count; i++) {
		if (file->HandleFor(in.handles[i]) == NULL)
			return B_ENTRY_NOT_FOUND;
	}

	if (in.op == R5_GPU_BO_FENCE_SET) {
		if (in.sequence == 0 || in.sequence > fHighest || in.up_to != 0)
			return B_BAD_VALUE;
		Job* job = _JobOf(in.sequence);
		if (job == NULL || job->owner != file)
			return B_OK;
		for (uint32 i = 0; i < in.count; i++) {
			if (job->useCount == kMaxUses) {
				job->usesAny = true;
				break;
			}
			job->uses[job->useCount++] = file->HandleFor(in.handles[i])->memory;
		}
		return B_OK;
	}
	if (in.op != R5_GPU_BO_FENCE_GET || in.count != 1)
		return B_BAD_VALUE;

	const Memory* memory = file->HandleFor(in.handles[0])->memory;
	if (in.up_to == 0)
		in.up_to = fHighest;
	in.sequence = 0;
	for (uint32 i = 0; i < R5_GPU_RING_MAX; i++) {
		uint64 exported = memory->exported[i];
		if (exported > in.sequence && exported <= in.up_to && !_Done(exported))
			in.sequence = exported;
	}
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (!job.live || job.sched > in.up_to || job.sched <= in.sequence)
			continue;
		bool uses = job.usesAny;
		for (uint32 k = 0; k < job.useCount && !uses; k++)
			uses = job.uses[k] == memory;
		if (uses)
			in.sequence = job.sched;
	}
	return copy_out(buffer, length, &in, sizeof(in));
}


}	// namespace R5Shell
