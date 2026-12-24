/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for distro/app_server/skia/MemoryRows.h (#5587): a program that
 * writes its bitmap while a drawing is copied into it is always noticed.
 * An "image" beside the memory stands for the GPU's copy. The rule under
 * test: when MemoryRows says the memory is known, it equals the image.
 */


#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "MemoryRows.h"


static const int32 kRows = 40;
static const size_t kRowBytes = 64 * 4 + 12;
	// 64 pixels and some padding

static int sFailed = 0;


static void
check(bool ok, const char* what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		sFailed++;
	}
}


struct Bitmap {
	std::vector<uint8> memory;
	std::vector<uint8> image;
	MemoryRows rows;

	Bitmap()
		:
		memory(kRows * kRowBytes, 0x11),
		image(memory)
	{
		std::vector<uint64> hashes;
		MemoryRows::Read(&memory[0], kRowBytes, kRows, hashes);
		rows.Set(hashes);
	}

	bool Known()
	{
		std::vector<uint64> hashes;
		return MemoryRows::Read(&memory[0], kRowBytes, kRows, hashes)
			&& rows.Matches(hashes);
	}

	//!	A drawing in the image, then its rows into the memory.
	void Draw(int32 left, int32 right, int32 top, int32 bottom, uint8 value)
	{
		for (int32 y = top; y <= bottom; y++) {
			memset(&image[y * kRowBytes + left * 4], value,
				(right - left + 1) * 4);
		}
	}

	void DeliverRow(int32 left, int32 right, int32 y)
	{
		std::vector<size_t> pieces;
		pieces.push_back(left * 4);
		pieces.push_back((right - left + 1) * 4);
		rows.WriteRow(&memory[y * kRowBytes], kRowBytes, y, pieces,
			&image[y * kRowBytes + left * 4], left * 4);
	}
};


int
main()
{
	{
		Bitmap b;
		check(b.Known(), "known after the first upload");
		b.Draw(5, 20, 3, 9, 0x22);
		for (int32 y = 3; y <= 9; y++)
			b.DeliverRow(5, 20, y);
		check(b.memory == b.image, "the drawing is in the memory");
		check(b.Known(), "known after a drawing, so no upload");
	}
	{
		// #5587 itself: a write outside the drawing's rows
		Bitmap b;
		b.Draw(5, 20, 3, 9, 0x22);
		b.memory[30 * kRowBytes] = 0x33;
		for (int32 y = 3; y <= 9; y++)
			b.DeliverRow(5, 20, y);
		check(!b.Known(), "a write in another row is noticed");
	}
	{
		// in a row of the drawing, beside it, before and after that row
		Bitmap b;
		b.Draw(5, 20, 3, 9, 0x22);
		b.memory[4 * kRowBytes + 30 * 4] = 0x33;
		for (int32 y = 3; y <= 9; y++)
			b.DeliverRow(5, 20, y);
		check(!b.Known(), "a write beside the drawing is noticed");
	}
	{
		Bitmap b;
		b.Draw(5, 20, 3, 9, 0x22);
		for (int32 y = 3; y <= 9; y++) {
			b.DeliverRow(5, 20, y);
			if (y == 6)
				b.memory[4 * kRowBytes + 30 * 4] = 0x33;
		}
		check(!b.Known(), "a write into a row that was done is noticed");
	}
	{
		// two pieces in one row
		Bitmap b;
		b.Draw(2, 4, 7, 7, 0x44);
		b.Draw(50, 63, 7, 7, 0x55);
		std::vector<size_t> pieces;
		pieces.push_back(2 * 4);
		pieces.push_back(3 * 4);
		pieces.push_back(50 * 4);
		pieces.push_back(14 * 4);
		b.rows.WriteRow(&b.memory[7 * kRowBytes], kRowBytes, 7, pieces,
			&b.image[7 * kRowBytes + 2 * 4], 2 * 4);
		check(b.memory == b.image && b.Known(), "two pieces in a row");
	}
	{
		// nothing known: the drawing still comes
		Bitmap b;
		b.rows.Forget();
		b.Draw(0, 63, 0, kRows - 1, 0x66);
		for (int32 y = 0; y < kRows; y++)
			b.DeliverRow(0, 63, y);
		check(b.memory == b.image && !b.Known(), "forgotten stays forgotten");
	}

	// any order of drawings and writes: known means equal
	srand(5587);
	int known = 0;
	for (int round = 0; round < 3000; round++) {
		Bitmap b;
		for (int step = 0; step < 4; step++) {
			int32 left = rand() % 64;
			int32 right = left + rand() % (64 - left);
			int32 top = rand() % kRows;
			int32 bottom = top + rand() % (kRows - top);
			b.Draw(left, right, top, bottom, (uint8)rand());
			int32 writeAt = rand() % 4 == 0
				? top + rand() % (bottom - top + 1) : -1;
			for (int32 y = top; y <= bottom; y++) {
				if (y == writeAt)
					b.memory[rand() % (kRows * kRowBytes)] ^= 0x80;
				b.DeliverRow(left, right, y);
			}
		}
		if (b.Known()) {
			known++;
			if (b.memory != b.image) {
				check(false, "known, but the memory is not the image");
				break;
			}
		}
	}
	check(known > 300, "drawings without a write stay known");

	if (sFailed == 0)
		printf("ok memory rows (%d of 3000 random rounds known)\n", known);
	return sFailed == 0 ? 0 : 1;
}
