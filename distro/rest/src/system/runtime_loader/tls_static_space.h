/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The space of the static TLS block, handed out to TLS images (elf_tls.cpp,
 * _PlaceStatic()) and given back when an image is unloaded (#5337).
 *
 * Offsets count from the start of the block. The first kHeaderSize bytes
 * hold how many slots a thread has copied (Materialize()) and are never
 * handed out. End() is the end of the space in use. The block of a thread has
 * a fixed size; the caller gives it as the limit.
 *
 * Unloaded space is kept in a list of holes, sorted by offset, with
 * neighbours merged. Allocate() takes the first hole that fits the size at
 * the image's alignment; what is left before and after stays a hole. A hole
 * that reaches End() is not kept: End() moves back instead. A load/unload
 * loop of one library therefore takes the same space again and End() stops
 * growing.
 *
 * The caller holds the templates lock; nothing here is read without it.
 *
 * Header only, without Haiku headers, so scripts/test-tls-static-space.cpp
 * can run it on the host.
 */
#ifndef R5_TLS_STATIC_SPACE_H
#define R5_TLS_STATIC_SPACE_H


#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>


namespace r5_tls {


struct StaticHole {
	size_t	offset;
	size_t	size;
};


// No constructor: a static or zeroed StaticSpace is valid, with End() at
// kHeaderSize after the first call.
struct StaticSpace {
	enum {
		kHeaderSize = 16
	};

	static const size_t kNoSpace = ~(size_t)0;

	size_t End() const
	{
		return fEnd < (size_t)kHeaderSize ? (size_t)kHeaderSize : fEnd;
	}

	// alignment is a power of two. Returns the offset of size bytes at that
	// alignment, in a hole or else at End(). kNoSpace, and nothing changes,
	// when that would end after limit.
	size_t Allocate(size_t size, size_t alignment, size_t limit = kNoSpace)
	{
		if (alignment < 1)
			alignment = 1;
		if (fEnd < (size_t)kHeaderSize)
			fEnd = kHeaderSize;

		// An image without bytes takes no space and leaves End() alone.
		if (size == 0)
			return _AlignUp(fEnd, alignment);

		{
			for (uint32_t i = 0; i < fCount; i++) {
				StaticHole hole = fHoles[i];
				size_t start = _AlignUp(hole.offset, alignment);
				if (start < hole.offset
					|| start - hole.offset > hole.size
					|| hole.size - (start - hole.offset) < size)
					continue;
				if (start > limit || size > limit - start)
					break;
				size_t holeEnd = hole.offset + hole.size;
				size_t end = start + size;
				// What is left before and after the image stays a hole.
				// Removing first keeps the list sorted; the two pieces
				// cannot merge with anything, so _Insert() only adds them.
				_Remove(i);
				if (start > hole.offset)
					_Insert(hole.offset, start - hole.offset);
				if (holeEnd > end)
					_Insert(end, holeEnd - end);
				return start;
			}
		}

		// No hole touches End() (Release() moves End() back instead), so
		// the padding before the image cannot merge with one; it is a hole
		// of its own.
		size_t start = _AlignUp(fEnd, alignment);
		if (start < fEnd || start > limit || size > limit - start)
			return kNoSpace;
		if (start > fEnd)
			_Insert(fEnd, start - fEnd);
		fEnd = start + size;
		return start;
	}

	// The image at offset is unloaded. Its space becomes a hole, merged
	// with its neighbours, or moves End() back when it is the last thing in
	// use. If the list cannot grow (out of memory), the space is lost, as
	// before #5337.
	void Release(size_t offset, size_t size)
	{
		if (size == 0 || offset < (size_t)kHeaderSize)
			return;
		if (offset + size >= fEnd) {
			// The last image: give the space back at the end, and any hole
			// that now reaches the end too.
			fEnd = offset;
			while (fCount > 0) {
				StaticHole& last = fHoles[fCount - 1];
				if (last.offset + last.size != fEnd)
					break;
				fEnd = last.offset;
				fCount--;
			}
			return;
		}
		_Insert(offset, size);
	}

	// For the host test.
	uint32_t HoleCount() const	{ return fCount; }
	const StaticHole& Hole(uint32_t index) const	{ return fHoles[index]; }

	size_t		fEnd;
	StaticHole*	fHoles;
	uint32_t	fCount;
	uint32_t	fCapacity;

private:
	static size_t _AlignUp(size_t value, size_t alignment)
	{
		return (value + alignment - 1) & ~(alignment - 1);
	}

	void _Remove(uint32_t index)
	{
		memmove(&fHoles[index], &fHoles[index + 1],
			(fCount - index - 1) * sizeof(StaticHole));
		fCount--;
	}

	// Adds [offset, offset + size) to the sorted list and merges it with the
	// hole before and the hole after when they touch.
	void _Insert(size_t offset, size_t size)
	{
		uint32_t index = 0;
		while (index < fCount && fHoles[index].offset < offset)
			index++;

		bool mergeBefore = index > 0
			&& fHoles[index - 1].offset + fHoles[index - 1].size == offset;
		bool mergeAfter = index < fCount
			&& offset + size == fHoles[index].offset;

		if (mergeBefore && mergeAfter) {
			fHoles[index - 1].size += size + fHoles[index].size;
			_Remove(index);
			return;
		}
		if (mergeBefore) {
			fHoles[index - 1].size += size;
			return;
		}
		if (mergeAfter) {
			fHoles[index].offset = offset;
			fHoles[index].size += size;
			return;
		}

		if (fCount == fCapacity) {
			uint32_t capacity = fCapacity == 0 ? 8 : fCapacity * 2;
			StaticHole* holes = (StaticHole*)realloc(fHoles,
				capacity * sizeof(StaticHole));
			if (holes == NULL)
				return;
			fHoles = holes;
			fCapacity = capacity;
		}
		memmove(&fHoles[index + 1], &fHoles[index],
			(fCount - index) * sizeof(StaticHole));
		fHoles[index].offset = offset;
		fHoles[index].size = size;
		fCount++;
	}
};


}	// namespace r5_tls


#endif	// R5_TLS_STATIC_SPACE_H
