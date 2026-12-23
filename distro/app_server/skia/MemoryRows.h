/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * GPU perf round 1, A14, and #5587: what an offscreen bitmap's memory holds
 * when it is the same as the bitmap's GPU image, one hash per row. No
 * app_server class is used here, so the host test
 * distro/tests/app_server/memory_rows_test.cpp runs the same code.
 */
#ifndef SKIA_MEMORY_ROWS_H
#define SKIA_MEMORY_ROWS_H


#include <SupportDefs.h>

#include <stddef.h>
#include <string.h>

#include <new>
#include <vector>


/*!	M13 step 1: a fast 64-bit hash of a bitmap's bytes, so a cached texture
	is checked without a copy of the bitmap and a memcmp against it. A
	program writes its BBitmap's memory at any time, so every byte counts:
	four lanes of 8-byte words (multiply and rotate), the tail byte by
	byte. Not for an attacker: a collision only shows the program's own
	old picture.
*/
static inline uint64
bitmap_hash(const uint8* bits, int32 length)
{
	// 4-lane nonlinear 64-bit multiply-xor-rotate hash over every byte:
	// keeps the full-bitmap guarantee (#4684) with 64 bits per lane so
	// single-lane/column edits cannot hit linear 32-bit CRC collisions.
	const uint64 kPrime = 0x9e3779b97f4a7c15ull;
	uint64 l0 = kPrime;
	uint64 l1 = kPrime * 3;
	uint64 l2 = kPrime * 5;
	uint64 l3 = kPrime * 7;
	int32 words = length / 8;
	int32 i = 0;
	for (; i + 4 <= words; i += 4) {
		uint64 w0, w1, w2, w3;
		const uint8* p = bits + (size_t)i * 8;
		memcpy(&w0, p, 8);
		memcpy(&w1, p + 8, 8);
		memcpy(&w2, p + 16, 8);
		memcpy(&w3, p + 24, 8);
		uint64 h0 = (l0 ^ w0) * kPrime;
		uint64 h1 = (l1 ^ w1) * kPrime;
		uint64 h2 = (l2 ^ w2) * kPrime;
		uint64 h3 = (l3 ^ w3) * kPrime;
		l0 = (h0 << 31) | (h0 >> 33);
		l1 = (h1 << 31) | (h1 >> 33);
		l2 = (h2 << 31) | (h2 >> 33);
		l3 = (h3 << 31) | (h3 >> 33);
	}
	uint64 hash = (uint64)length;
	hash = (hash ^ l0) * kPrime;
	hash = (hash ^ l1) * kPrime;
	hash = (hash ^ l2) * kPrime;
	hash = (hash ^ l3) * kPrime;
	for (; i < words; i++) {
		uint64 word;
		memcpy(&word, bits + (size_t)i * 8, 8);
		hash = (hash ^ word) * kPrime;
	}
	for (int32 j = words * 8; j < length; j++)
		hash = (hash ^ bits[j]) * kPrime;
	return hash ^ (hash >> 29);
}


/*!	The program writes its bitmap's memory whenever it likes, also while a
	drawing is copied into it. So this never takes bytes for known because
	they were there after the copy. The hashes change only by what
	app_server itself writes: a row is read once into a copy, the copy must
	have the known hash, the drawing goes into the copy and into the
	memory, and the copy's hash is the new one. A write of the program next
	to the drawing, at any moment, makes a row differ from its hash, now or
	at the next Matches().
	The caller locks.
*/
class MemoryRows {
public:
	MemoryRows()
		:
		fKnown(false)
	{
	}

	bool IsKnown() const { return fKnown; }
	void Forget() { fKnown = false; }

	//!	The hashes of the memory now. False without memory for them.
	static bool Read(const uint8* bits, size_t bytesPerRow, int32 rows,
		std::vector<uint64>& hashes)
	{
		if (bits == NULL || bytesPerRow == 0 || bytesPerRow > INT32_MAX
			|| rows <= 0)
			return false;
		try {
			hashes.resize(rows);
		} catch (const std::bad_alloc&) {
			return false;
		}
		for (int32 y = 0; y < rows; y++)
			hashes[y] = bitmap_hash(bits + y * bytesPerRow, (int32)bytesPerRow);
		return true;
	}

	bool Matches(const std::vector<uint64>& hashes) const
	{
		return fKnown && hashes == fHashes;
	}

	//!	The image holds the bytes these hashes were read from.
	void Set(std::vector<uint64>& hashes)
	{
		fHashes.swap(hashes);
		fKnown = true;
	}

	/*!	Copies one row of a drawing into the memory: count pieces, given as
		pairs of offset and length in bytes, from source, whose first byte
		belongs at offset sourceOffset.
	*/
	void WriteRow(uint8* row, size_t bytesPerRow, int32 y,
		const std::vector<size_t>& pieces, const uint8* source,
		size_t sourceOffset)
	{
		uint8* copy = NULL;
		if (fKnown && y >= 0 && (size_t)y < fHashes.size()) {
			try {
				fRow.resize(bytesPerRow);
				copy = &fRow[0];
			} catch (const std::bad_alloc&) {
			}
		}
		if (copy != NULL) {
			memcpy(copy, row, bytesPerRow);
			if (bitmap_hash(copy, (int32)bytesPerRow) != fHashes[y])
				copy = NULL;
		}
		if (copy == NULL)
			fKnown = false;
		for (size_t i = 0; i + 1 < pieces.size(); i += 2) {
			const uint8* from = source + (pieces[i] - sourceOffset);
			memcpy(row + pieces[i], from, pieces[i + 1]);
			if (copy != NULL)
				memcpy(copy + pieces[i], from, pieces[i + 1]);
		}
		if (copy != NULL)
			fHashes[y] = bitmap_hash(copy, (int32)bytesPerRow);
	}

private:
	std::vector<uint64>			fHashes;
	std::vector<uint8>			fRow;
	bool						fKnown;
};


#endif	// SKIA_MEMORY_ROWS_H
