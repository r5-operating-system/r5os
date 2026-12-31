/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the static TLS space (#5337,
 * distro/rest/src/system/runtime_loader/tls_static_space.h).
 *
 * Fixed cases: a load/unload loop takes the same space again, holes merge
 * with their neighbours, a larger alignment than the hole's start, and the
 * end moving back. Then a random run of loads and unloads of many sizes and
 * alignments, checked after every step against what is loaded: no two
 * images overlap, every image is aligned, the header is never handed out,
 * End() is the end of the last loaded image (no hole reaches it), the holes
 * are sorted and never touch, and every byte below End() is either loaded,
 * a hole or alignment padding counted in a hole.
 *
 * g++ -std=c++17 -O2 -Wall -Wextra scripts/test-tls-static-space.cpp && ./a.out
 */

#include "../distro/rest/src/system/runtime_loader/tls_static_space.h"

#include <stdio.h>
#include <vector>


using r5_tls::StaticHole;
using r5_tls::StaticSpace;


static int sFailed = 0;


static void
expect(bool ok, const char* what)
{
	if (!ok) {
		fprintf(stderr, "fail: %s\n", what);
		sFailed++;
	}
}


struct Image {
	size_t	offset;
	size_t	size;
	size_t	alignment;
};


static void
check(const StaticSpace& space, const std::vector<Image>& images,
	const char* step)
{
	size_t end = StaticSpace::kHeaderSize;
	std::vector<char> used(space.End() + 1, 0);
	for (const Image& image : images) {
		if (image.offset % image.alignment != 0) {
			fprintf(stderr, "fail %s: offset %zu not aligned to %zu\n", step,
				image.offset, image.alignment);
			sFailed++;
		}
		if (image.offset < (size_t)StaticSpace::kHeaderSize) {
			fprintf(stderr, "fail %s: image in the header\n", step);
			sFailed++;
		}
		if (image.size == 0)
			continue;
			// no bytes: its offset is only aligned, and may be past End()
		if (image.offset + image.size > space.End()) {
			fprintf(stderr, "fail %s: image past End()\n", step);
			sFailed++;
			continue;
		}
		for (size_t i = image.offset; i < image.offset + image.size; i++) {
			if (used[i] != 0) {
				fprintf(stderr, "fail %s: images overlap at %zu\n", step, i);
				sFailed++;
				return;
			}
			used[i] = 1;
		}
		if (image.size > 0 && image.offset + image.size > end)
			end = image.offset + image.size;
	}

	for (uint32_t i = 0; i < space.HoleCount(); i++) {
		const StaticHole& hole = space.Hole(i);
		if (hole.size == 0 || hole.offset < (size_t)StaticSpace::kHeaderSize
			|| hole.offset + hole.size >= space.End()) {
			fprintf(stderr, "fail %s: hole %zu+%zu out of place (end %zu)\n",
				step, hole.offset, hole.size, space.End());
			sFailed++;
		}
		if (i > 0) {
			const StaticHole& before = space.Hole(i - 1);
			if (before.offset + before.size >= hole.offset) {
				fprintf(stderr, "fail %s: holes not sorted or not merged "
					"(%zu+%zu, %zu+%zu)\n", step, before.offset, before.size,
					hole.offset, hole.size);
				sFailed++;
			}
		}
		for (size_t j = hole.offset;
				j < hole.offset + hole.size && j < used.size(); j++) {
			if (used[j] != 0) {
				fprintf(stderr, "fail %s: hole over an image at %zu\n", step,
					j);
				sFailed++;
				return;
			}
			used[j] = 2;
		}
	}

	if (space.End() != end) {
		fprintf(stderr, "fail %s: End() %zu, last image ends at %zu\n", step,
			space.End(), end);
		sFailed++;
	}
	// Every byte below End() is loaded or a hole: nothing is lost.
	for (size_t i = StaticSpace::kHeaderSize; i < space.End(); i++) {
		if (used[i] == 0) {
			fprintf(stderr, "fail %s: byte %zu is neither loaded nor a "
				"hole\n", step, i);
			sFailed++;
			return;
		}
	}
}


static void
fixed_cases()
{
	StaticSpace space = {};
	std::vector<Image> images;

	// The executable and libroot stay; a plugin is loaded and unloaded.
	Image exe = { space.Allocate(40, 16), 40, 16 };
	Image root = { space.Allocate(200, 16), 200, 16 };
	images.push_back(exe);
	images.push_back(root);
	size_t endBefore = space.End();
	uint32_t holesBefore = space.HoleCount();
		// the padding between exe and libroot
	size_t first = 0;
	for (int i = 0; i < 1000; i++) {
		size_t offset = space.Allocate(4096 + 8, 64);
		if (i == 0)
			first = offset;
		expect(offset == first, "a load/unload loop takes the same space");
		space.Release(offset, 4096 + 8);
	}
	expect(space.End() == endBefore, "the loop leaves End() where it was");
	check(space, images, "loop");

	// A plugin in the middle goes; its neighbours go after it and merge.
	Image a = { space.Allocate(100, 16), 100, 16 };
	Image b = { space.Allocate(100, 16), 100, 16 };
	Image c = { space.Allocate(100, 16), 100, 16 };
	Image d = { space.Allocate(100, 16), 100, 16 };
	images.push_back(a);
	images.push_back(b);
	images.push_back(c);
	images.push_back(d);
	check(space, images, "four loaded");
	space.Release(b.offset, b.size);
	images.erase(images.begin() + 3);
	check(space, images, "b unloaded");
	space.Release(a.offset, a.size);
	images.erase(images.begin() + 2);
	check(space, images, "a unloaded");
	space.Release(c.offset, c.size);
	images.erase(images.begin() + 2);
	check(space, images, "c unloaded");
	expect(space.HoleCount() == holesBefore + 1,
		"a, b and c merge into one hole with the padding around them");

	// An image with a larger alignment than the hole's start: the part
	// before it stays a hole.
	size_t holeStart = space.Hole(holesBefore).offset;
	Image wide = { space.Allocate(64, 256), 64, 256 };
	images.push_back(wide);
	check(space, images, "aligned 256 in a hole");
	expect(wide.offset >= holeStart, "the aligned image is in the hole or "
		"after it");

	// The last image goes: End() moves back over it and the holes before.
	space.Release(d.offset, d.size);
	for (size_t i = 0; i < images.size(); i++) {
		if (images[i].offset == d.offset)
			images.erase(images.begin() + i);
	}
	space.Release(wide.offset, wide.size);
	images.pop_back();
	check(space, images, "all plugins unloaded");
	expect(space.End() == endBefore, "End() is back to exe and libroot");
	expect(space.HoleCount() == holesBefore, "only the old padding is left");

	// Zero-sized images take no space.
	size_t offset = space.Allocate(0, 16);
	expect(offset % 16 == 0, "a zero-sized image is aligned");
	space.Release(offset, 0);
	check(space, images, "zero size");

	// Up to a limit: exactly fits, one byte more does not, and a refusal
	// changes nothing.
	size_t end = space.End();
	uint32_t holes = space.HoleCount();
	size_t limit = ((end + 63) & ~(size_t)63) + 1000;
	expect(space.Allocate(1001, 64, limit) == StaticSpace::kNoSpace,
		"one byte too many");
	expect(space.Allocate(~(size_t)0 - 100, 16, limit)
		== StaticSpace::kNoSpace, "a size that wraps around");
	expect(space.Allocate(16, 16, 0) == StaticSpace::kNoSpace,
		"no space at all");
	expect(space.End() == end && space.HoleCount() == holes,
		"a refusal changes nothing");
	Image last = { space.Allocate(1000, 64, limit), 1000, 64 };
	images.push_back(last);
	check(space, images, "up to the limit");
	expect(space.End() == limit, "the space ends at the limit");
	free(space.fHoles);
}


static void
random_run()
{
	int failedBefore = sFailed;
	StaticSpace space = {};
	std::vector<Image> images;
	uint32_t random = 12345;
	size_t highest = 0;
	for (int step = 0; step < 200000; step++) {
		random = random * 1103515245u + 12345u;
		bool load = images.size() < 4 || (images.size() < 60
			&& (random >> 16) % 3 != 0);
		if (load) {
			size_t size = ((random >> 4) % 4 == 0)
				? (random >> 8) % 9000 : (random >> 8) % 300;
			size_t alignment = (size_t)1 << ((random >> 20) % 9);
			Image image = { space.Allocate(size, alignment), size,
				alignment };
			images.push_back(image);
		} else {
			size_t index = (random >> 8) % images.size();
			space.Release(images[index].offset, images[index].size);
			images.erase(images.begin() + index);
		}
		if (space.End() > highest)
			highest = space.End();
		if (step % 97 == 0 || step < 2000) {
			check(space, images, "random");
			if (sFailed != failedBefore)
				break;
		}
	}
	check(space, images, "random end");
	printf("random run: %zu images loaded, End() %zu, highest %zu, %u holes\n",
		images.size(), space.End(), highest, space.HoleCount());
	// 60 images of at most 9000 bytes and 256 alignment fit in far less;
	// without reuse the run would reach hundreds of megabytes.
	expect(highest < 4 * 1024 * 1024, "the random run stays small");
	free(space.fHoles);
}


int
main()
{
	fixed_cases();
	random_run();
	if (sFailed != 0) {
		fprintf(stderr, "FAIL (%d)\n", sFailed);
		return 1;
	}
	printf("PASS\n");
	return 0;
}
