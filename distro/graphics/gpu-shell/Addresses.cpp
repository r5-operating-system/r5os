/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which buffer a file has at which address.
 */


#include "Shell.h"

#include <string.h>


namespace R5Shell {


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


/*! Memory without contents has no type. */
bool
Card::_TypeFits(const r5_gpu_va& in) const
{
	return (in.flags & R5_GPU_VA_MEMORY_TYPE) == 0
		|| (in.handle != 0 && in.memory_type < fFacts.memory_types);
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
	if (!_TypeFits(in))
		return _Refuse(call, "type", B_BAD_VALUE);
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
	// one part of a buffer has one address, unless the core takes more
	uint32 left = fFacts.more_addresses == 0 ? handle->ranges : 0;
	for (uint32 i = left > 0 ? file->FirstAfter(handle->firstVa) : 0; left > 0;
			i++) {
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
	mapping.memory_type = in.memory_type;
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
	if (handle->ranges == 0 || in.gpu_va < handle->firstVa)
		handle->firstVa = in.gpu_va;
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
	if (!clearOnly && !_TypeFits(in))
		return _Refuse(call, "type", B_BAD_VALUE);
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

	if (in.gpu_va == 0 && in.map_bytes == 0 && in.bo_offset == 0) {
		// all of its addresses
		uint32 at = handle->ranges > 0 ? file->FirstAfter(handle->firstVa) : 0;
		while (handle->ranges > 0) {
			if (file->fMappings[at].shell == handle)
				_RemoveMapping(file, at);
			else
				at++;
		}
		return B_OK;
	}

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


}	// namespace R5Shell
