/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Buffers: making them, their addresses, and showing them to a program and to
 * app_server.
 */


#include "Shell.h"

#include <errno.h>
#include <new>
#include <string.h>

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
	if (in.bytes == 0 || in.bytes > fLimits.max_bo_bytes)
		return _Refuse("BO_CREATE", "size", B_BAD_VALUE);
	if (in.domain != R5_GPU_DOMAIN_VRAM && in.domain != R5_GPU_DOMAIN_GTT)
		return _Refuse("BO_CREATE", "domain", B_BAD_VALUE);
	in.bytes = (in.bytes + B_PAGE_SIZE - 1) & ~(uint64)(B_PAGE_SIZE - 1);

	Memory* memory = new(std::nothrow) Memory;
	if (memory == NULL)
		return B_NO_MEMORY;
	memset(memory, 0, sizeof(*memory));

	_Lock();
	status = _CheckHandles(file, "BO_CREATE");
	if (status == B_OK)
		status = _CheckRoom(file, in.domain, in.bytes);
	if (status != B_OK) {
		_Unlock();
		delete memory;
		return status;
	}
	// The core may take long. What this one needs counts from now on.
	fHandles++;
	file->fPending++;
	file->fHeld[in.domain] += in.bytes;
	fUsed[in.domain] += in.bytes;
	_Unlock();

	status = to_status(fOps->bo_create(file->fCore, in.domain, &in.flags,
		in.bytes, &memory->bo));

	_Lock();
	fHandles--;
	file->fPending--;
	file->fHeld[in.domain] -= in.bytes;
	if (status != B_OK) {
		fUsed[in.domain] -= in.bytes;
		_Unlock();
		delete memory;
		return _Refuse("BO_CREATE", "core", status);
	}
	memory->refs = 1;
	memory->domain = in.domain;
	memory->flags = in.flags;
	memory->bytes = in.bytes;
	memory->creator = file;
	file->fMade[in.domain] += in.bytes;
	fMemories++;
	memory->next = fAllMemory;
	memory->link = &fAllMemory;
	if (memory->next != NULL)
		memory->next->link = &memory->next;
	fAllMemory = memory;

	status = _AddHandle(file, memory, &in.handle);
	if (status == B_OK) {
		in.area = -1;
		status = copy_out(buffer, length, &in, sizeof(in));
		// then the program does not know its number
		if (status != B_OK)
			_RemoveHandle(file, in.handle);
	}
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


/*!	Memory of the computer that a card uses stays locked. A file has a quarter
	of all at most, and all files half of it.
*/
status_t
Card::_CheckRoom(File* file, uint32 domain, uint64 bytes)
{
	// what only its exports still keep; two of them may be of one buffer
	uint64 held = file->fHeld[domain];
	for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++) {
		Memory* memory = file->fExported[i];
		if (memory == NULL || memory->domain != domain)
			continue;
		bool counted = false;
		for (uint32 k = 0; k < i && !counted; k++)
			counted = file->fExported[k] == memory;
		for (uint32 k = 1; k <= file->fMaxHandles && !counted; k++) {
			Handle* handle = file->HandleFor(k);
			counted = handle != NULL && handle->memory == memory;
		}
		if (!counted)
			held += memory->bytes;
	}

	if (domain == R5_GPU_DOMAIN_VRAM) {
		if (!r5_vram_fits(fFacts.info.vram_bytes, held, 0, bytes))
			return _Refuse("BO_CREATE", "vram", B_NO_MEMORY);
		return B_OK;
	}
	uint64 limit = file_memory_limit();
	if (limit == 0)
		return B_OK;
	if (!r5_gtt_fits(limit, held, bytes)
		|| !r5_gtt_fits(limit * 2, fUsed[domain], bytes))
		return _Refuse("BO_CREATE", "gtt", B_NO_MEMORY);
	return B_OK;
}


/*! Whether the file may have one more. */
status_t
Card::_CheckHandles(File* file, const char* call)
{
	// An export keeps the memory of a buffer without a handle.
	uint32 live = fHandles > fMemories ? fHandles : fMemories;
	// only then it matters who asks
	bool appServer = live >= fLimits.max_bo - fLimits.reserve
		&& caller_is_app_server();
	int reason = r5_share_slot_check_in(&fLimits, live,
		file->fHandleCount + file->fPending, appServer);
	if (reason == R5_SHARE_OK)
		return B_OK;
	if (!file->fLimitLogged) {
		file->fLimitLogged = true;
		dprintf("%s: buffer limit %" B_PRIu32 " reached, team %" B_PRId32 "\n",
			fSettings.driver, r5_share_limit_of_in(&fLimits, reason),
			team_get_current_team_id());
	}
	return _Refuse(call, r5_share_reason(reason), B_NO_MEMORY);
}


/*! Takes over a reference to the memory, also when it fails. */
status_t
Card::_AddHandle(File* file, Memory* memory, uint32* _number)
{
	uint32 number = file->fFreeNumber;
	while (number <= file->fMaxHandles && file->HandleFor(number) != NULL)
		number++;
	Handle* handle = number <= file->fMaxHandles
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
	for (uint32 i = 0; handle->ranges > 0; ) {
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
	fMemories--;
	fUsed[memory->domain] -= memory->bytes;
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


// #pragma mark - addresses


bool
Card::_AddressFits(uint64 va, uint64 bytes) const
{
	uint64 end = va + bytes;
	if (bytes == 0 || end < va || ((va | bytes) & (B_PAGE_SIZE - 1)) != 0)
		return false;
	const r5_gpu_info& info = fFacts.info;
	return (va >= info.va_offset && end <= info.va_max)
		|| (info.high_va_max != 0 && va >= info.high_va_offset
			&& end <= info.high_va_max);
}


/*!	For a core that has a buffer at one address in a file (whole_buffers). The
	program may have two handles of one buffer, when it took back what it gave
	away. "replaces": what is between the two addresses now will be gone.
*/
bool
Card::_MapsWhole(const File* file, const Handle* handle, const r5_gpu_va& in,
	bool replaces) const
{
	if (fFacts.whole_buffers == 0)
		return true;
	const Memory* memory = handle->memory;
	if (in.bo_offset != 0 || in.map_bytes != memory->bytes)
		return false;
	if (handle->ranges == 0 && memory->refs == 1)
		return true;
	for (uint32 i = 0; i < file->fMappingCount; i++) {
		const r5_core_mapping& other = file->fMappings[i];
		if (other.bo == memory->bo && !(replaces
				&& r5_range_overlap(in.gpu_va, in.map_bytes, other.va,
					other.bytes)))
			return false;
	}
	return true;
}


/*!	"replaces": what was there before is gone, and memory without contents may
	be around it.
*/
status_t
Card::_MapAddress(File* file, const r5_gpu_va& in, const char* call,
	bool replaces)
{
	if (in.context != 1 || !_AddressFits(in.gpu_va, in.map_bytes))
		return _Refuse(call, "fit", B_BAD_VALUE);
	if (in.handle == 0) {
		if ((in.flags & R5_GPU_VA_PRT) == 0 || in.bo_offset != 0)
			return _Refuse(call, "bo", B_BAD_VALUE);
		if (file->OverlapsEmpty(in.gpu_va, in.map_bytes)
			|| file->Overlaps(in.gpu_va, in.map_bytes))
			return _Refuse(call, "overlap", B_BAD_VALUE);
		return _MapEmpty(file, in, call);
	}

	if (!replaces && file->OverlapsEmpty(in.gpu_va, in.map_bytes))
		return _Refuse(call, "overlap", B_BAD_VALUE);
	Handle* handle = file->HandleFor(in.handle);
	if (handle == NULL)
		return _Refuse(call, "bo", B_BAD_VALUE);
	uint64 size = handle->memory->bytes;
	if ((in.bo_offset & (B_PAGE_SIZE - 1)) != 0 || in.bo_offset > size
		|| in.map_bytes > size - in.bo_offset)
		return _Refuse(call, "offset", B_BAD_VALUE);
	if (!_MapsWhole(file, handle, in, false))
		return _Refuse(call, "whole", B_NOT_SUPPORTED);
	// one part of a buffer has one address
	for (uint32 i = 0, left = handle->ranges; left > 0; i++) {
		const r5_core_mapping& other = file->fMappings[i];
		if (other.shell != handle)
			continue;
		left--;
		if (r5_range_overlap(in.bo_offset, in.map_bytes, other.offset,
				other.bytes)
			|| r5_range_overlap(in.gpu_va, in.map_bytes, other.va,
				other.bytes))
			return _Refuse(call, "overlap", B_BAD_VALUE);
	}
	if (handle->ranges == kMaxRanges)
		return _Refuse(call, "ranges", B_NO_MEMORY);
	if (file->Overlaps(in.gpu_va, in.map_bytes))
		return _Refuse(call, "mapped", B_BAD_VALUE);

	r5_core_mapping mapping;
	memset(&mapping, 0, sizeof(mapping));
	mapping.va = in.gpu_va;
	mapping.bytes = in.map_bytes;
	mapping.offset = in.bo_offset;
	mapping.bo = handle->memory->bo;
	mapping.flags = in.flags != 0
		? in.flags : R5_GPU_VA_READ | R5_GPU_VA_WRITE;
	mapping.shell = handle;
	status_t status = file->Insert(mapping);
	if (status != B_OK)
		return _Refuse(call, "table", status);
	if (fOps->va_map != NULL) {
		status = to_status(fOps->va_map(file->fCore, &mapping));
		if (status != B_OK) {
			file->Remove(file->FirstAfter(in.gpu_va));
			return _Refuse(call, "core", status);
		}
	}
	handle->ranges++;
	return B_OK;
}


/*! Memory without contents: writing there does nothing. */
status_t
Card::_MapEmpty(File* file, const r5_gpu_va& in, const char* call)
{
	if (fOps->va_map == NULL)
		return _Refuse(call, "prt", B_NOT_SUPPORTED);
	status_t status = file->AddEmpty(in.gpu_va, in.map_bytes);
	if (status != B_OK)
		return _Refuse(call, "prt", status);

	r5_core_mapping mapping;
	memset(&mapping, 0, sizeof(mapping));
	mapping.va = in.gpu_va;
	mapping.bytes = in.map_bytes;
	mapping.flags = in.flags;
	status = to_status(fOps->va_map(file->fCore, &mapping));
	if (status != B_OK) {
		file->RemoveEmpty(in.gpu_va, in.map_bytes);
		return _Refuse(call, "core", status);
	}
	return B_OK;
}


status_t
Card::_MapCall(File* file, void* buffer, size_t length)
{
	r5_gpu_va in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("VA_MAP", "copy", status);
	return _MapAddress(file, in, "VA_MAP", false);
}


status_t
Card::_ReplaceCall(File* file, void* buffer, size_t length, bool clearOnly)
{
	const char* call = clearOnly ? "VA_CLEAR" : "VA_REPLACE";
	r5_gpu_va in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse(call, "copy", status);
	if (in.context != 1 || !_AddressFits(in.gpu_va, in.map_bytes))
		return _Refuse(call, "fit", B_BAD_VALUE);
	if (!clearOnly && (in.handle == 0 ? (in.flags & R5_GPU_VA_PRT) == 0
			: file->HandleFor(in.handle) == NULL))
		return _Refuse(call, "bo", B_BAD_VALUE);
	if (file->Cuts(in.gpu_va, in.map_bytes))
		return _Refuse(call, "overlap", B_BAD_VALUE);
	if (!clearOnly && in.handle != 0
		&& !_MapsWhole(file, file->HandleFor(in.handle), in, true))
		return _Refuse(call, "whole", B_NOT_SUPPORTED);
	if (clearOnly && !file->RemoveEmpty(in.gpu_va, in.map_bytes))
		return _Refuse(call, "prt", B_NO_MEMORY);

	uint32 index = file->FirstAfter(in.gpu_va);
	while (index < file->fMappingCount
		&& file->fMappings[index].va < in.gpu_va + in.map_bytes) {
		((Handle*)file->fMappings[index].shell)->ranges--;
		file->Remove(index);
	}
	if (fOps->va_clear != NULL) {
		status = to_status(fOps->va_clear(file->fCore, in.gpu_va,
			in.map_bytes));
		if (status != B_OK)
			return _Refuse(call, "core", status);
	}
	if (clearOnly)
		return B_OK;
	if (in.handle == 0)
		return _MapEmpty(file, in, call);
	return _MapAddress(file, in, call, true);
}


status_t
Card::_UnmapCall(File* file, void* buffer, size_t length)
{
	r5_gpu_va in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("VA_UNMAP", "copy", status);
	Handle* handle = file->HandleFor(in.handle);
	if (handle == NULL || in.context != 1)
		return _Refuse("VA_UNMAP", "bo", B_BAD_VALUE);

	uint32 index = file->FirstAfter(in.gpu_va);
	if (index >= file->fMappingCount)
		return _Refuse("VA_UNMAP", "range", B_BAD_VALUE);
	const r5_core_mapping& mapping = file->fMappings[index];
	if (mapping.shell != handle || mapping.va != in.gpu_va
		|| mapping.offset != in.bo_offset || mapping.bytes != in.map_bytes)
		return _Refuse("VA_UNMAP", "range", B_BAD_VALUE);
	_RemoveMapping(file, index);
	return B_OK;
}


void
Card::_RemoveMapping(File* file, uint32 index)
{
	const r5_core_mapping mapping = file->fMappings[index];
	file->Remove(index);
	((Handle*)mapping.shell)->ranges--;
	// If this fails the core keeps the memory, so nobody else gets it.
	if (fOps->va_clear != NULL
		&& fOps->va_clear(file->fCore, mapping.va, mapping.bytes) != R5_CORE_OK)
		_Refuse("VA_UNMAP", "core", B_ERROR);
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
	status = _CheckHandles(file, "BO_IMPORT");
	if (status != B_OK)
		return status;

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
		memcpy(memory->ready, file->fLastOnRing, sizeof(memory->ready));
	else if (in.op != R5_GPU_MARK_GET)
		return B_BAD_VALUE;
	in.sequence = r5_sched_last(fJobs, kMaxJobs, memory->ready,
		R5_GPU_RING_MAX, fHighest);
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
