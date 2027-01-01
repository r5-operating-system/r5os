/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stress test of the runtime loader's TLS slot table (#4700,
 * distro/rest/src/system/runtime_loader/tls_slot_table.h).
 *
 * One thread loads and unloads "libraries" in a loop, the way dlopen() and
 * dlclose() call Register() and Unregister() under the templates lock. Other
 * threads look slots up without a lock, as __tls_get_addr does: through the
 * count they copied themselves (the fast path) and through Count() (the slow
 * path). Every placement they get must be the one that slot was given. At the
 * end the table must hold one chunk per kSlotsPerChunk slots and no more:
 * memory grows with the number of loads, never with loads times images as
 * the old snapshots did.
 *
 * On a busy computer the readers may not get a turn during the fixed number
 * of cycles, so the writer goes on until they looked up something on both
 * paths, for at most kReaderTimeout (#5756). Readers that are really stuck
 * still fail the test.
 *
 * g++ -std=c++17 -O2 -pthread scripts/test-tls-slot-table.cpp && ./a.out
 * g++ -std=c++17 -O1 -g -fsanitize=thread -pthread \
 *     scripts/test-tls-slot-table.cpp && ./a.out
 */

#include "../distro/rest/src/system/runtime_loader/tls_slot_table.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <stdio.h>
#include <thread>
#include <vector>


using r5_tls::SlotTable;
using r5_tls::kMaxSlots;
using r5_tls::kSlotsPerChunk;


static SlotTable sTable;
static std::mutex sTemplatesLock;
static uint32_t sTemplates = 0;
	// fTemplates.size(), under sTemplatesLock
static std::atomic<bool> sStop(false);
static std::atomic<long> sFailed(0);
static std::atomic<long> sFastHits(0);
static std::atomic<long> sSlowHits(0);


static uint64_t
placement_of(uint32_t slot)
{
	// Any value that cannot be mistaken for another slot's.
	return 16 + (uint64_t)slot * 4096 + 0x5a;
}


static uint32_t
register_image()
{
	std::lock_guard<std::mutex> locker(sTemplatesLock);
	uint32_t slot = sTemplates++;
	sTable.Publish(slot, placement_of(slot));
	sTable.SetCount(sTemplates);
	return slot;
}


static void
unregister_image(uint32_t slot)
{
	std::lock_guard<std::mutex> locker(sTemplatesLock);
	sTable.Withdraw(slot);
}


static void
reader(unsigned seed)
{
	uint32_t copied = 0;
		// TLS_STATIC_TLS_READY of this thread
	uint32_t random = seed * 2654435761u + 1;
	while (!sStop.load(std::memory_order_relaxed)) {
		random = random * 1103515245u + 12345u;

		// Materialize(): under the lock, take everything published.
		if ((random >> 24) == 0) {
			std::lock_guard<std::mutex> locker(sTemplatesLock);
			copied = sTemplates;
		}

		uint64_t placement;
		if (copied > 0) {
			uint32_t slot = (random >> 8) % copied;
			if (sTable.Lookup(slot, &placement)) {
				if (placement != placement_of(slot)) {
					fprintf(stderr, "fail fast: slot %u placement %llu\n",
						slot, (unsigned long long)placement);
					sFailed++;
				}
				sFastHits++;
			}
		}

		uint32_t count = sTable.Count();
		if (count > 0) {
			uint32_t slot = count - 1 - (random >> 16) % (count < 8 ? count : 8);
			if (sTable.Lookup(slot, &placement)) {
				if (placement != placement_of(slot)) {
					fprintf(stderr, "fail slow: slot %u placement %llu\n",
						slot, (unsigned long long)placement);
					sFailed++;
				}
				sSlowHits++;
			}
		}
	}
}


static void
expect(bool ok, const char* what)
{
	if (!ok) {
		fprintf(stderr, "fail: %s\n", what);
		sFailed++;
	}
}


int
main()
{
	// Libraries that stay loaded, like libroot and libbe.
	std::vector<uint32_t> resident;
	for (int i = 0; i < 40; i++)
		resident.push_back(register_image());

	unsigned readerCount = std::thread::hardware_concurrency();
	if (readerCount < 4)
		readerCount = 4;
	if (readerCount > 16)
		readerCount = 16;
	std::vector<std::thread> readers;
	for (unsigned i = 0; i < readerCount; i++)
		readers.emplace_back(reader, i + 1);

	// dlopen/dlclose cycles. One load in eight stays loaded for a while, so
	// lookups race with Withdraw() of a slot they can still see.
	const uint32_t kCycles = 20000;
	const uint32_t kMaxCycles = kMaxSlots / 2;
	const std::chrono::seconds kReaderTimeout(30);
	const auto start = std::chrono::steady_clock::now();
	std::vector<uint32_t> lingering;
	uint32_t cycles = 0;
	for (; cycles < kMaxCycles; cycles++) {
		if (cycles >= kCycles) {
			if (sFastHits.load() > 0 && sSlowHits.load() > 0)
				break;
			if (std::chrono::steady_clock::now() - start > kReaderTimeout)
				break;
			// Give the readers the processor, and do not use up the slots
			// before the time limit.
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		uint32_t slot = register_image();
		if (cycles % 8 == 0)
			lingering.push_back(slot);
		else
			unregister_image(slot);
		if (lingering.size() > 16) {
			unregister_image(lingering.front());
			lingering.erase(lingering.begin());
		}
	}
	for (uint32_t slot : lingering)
		unregister_image(slot);

	sStop = true;
	for (std::thread& thread : readers)
		thread.join();

	uint32_t slots = 40 + cycles;
	uint32_t chunks = (slots + kSlotsPerChunk - 1) / kSlotsPerChunk;
	expect(sTable.Count() == slots, "count after the cycles");
	expect(sTable.ChunksAllocated() == chunks,
		"one chunk per kSlotsPerChunk slots");

	uint64_t placement;
	for (uint32_t slot : resident) {
		expect(sTable.Lookup(slot, &placement)
			&& placement == placement_of(slot), "a resident slot stays");
	}
	expect(!sTable.Lookup(40, &placement), "an unloaded slot is gone");
	expect(!sTable.Lookup(slots - 1, &placement),
		"the last unloaded slot is gone");

	// The kind goes with the placement, and can change while an image loads.
	expect(sTable.Publish(40, 3, r5_tls::kSlotDynamic)
		&& sTable.Lookup(40, &placement) == r5_tls::kSlotDynamic
		&& placement == 3, "a dynamic slot");
	expect(sTable.Publish(40, 640, r5_tls::kSlotStatic)
		&& sTable.Lookup(40, &placement) == r5_tls::kSlotStatic
		&& placement == 640, "a dynamic slot becomes static");
	sTable.Withdraw(40);

	// Past the table: not published, and the caller takes the locked path.
	expect(!sTable.Publish(kMaxSlots, 1), "a slot past kMaxSlots");
	expect(!sTable.Lookup(kMaxSlots, &placement), "lookup past kMaxSlots");

	// What #4697's snapshots would have leaked for the same run: one
	// snapshot per Register() and per Unregister(), each one byte and one
	// uint64 per slot so far.
	unsigned long long old = 0;
	for (uint32_t n = 41; n <= slots; n++)
		old += 2ULL * (sizeof(uint32_t) + 2 * sizeof(void*) + 9ULL * n);
	unsigned long long now = (unsigned long long)sTable.ChunksAllocated()
		* sizeof(r5_tls::SlotChunk);
	printf("%u cycles, %u readers: %ld fast and %ld slow lookups\n", cycles,
		readerCount, sFastHits.load(), sSlowHits.load());
	printf("table %llu bytes in %u chunks; the snapshots leaked %llu bytes\n",
		now, sTable.ChunksAllocated(), old);

	expect(sFastHits.load() > 0 && sSlowHits.load() > 0,
		"the readers looked something up");

	if (sFailed.load() != 0) {
		fprintf(stderr, "FAIL (%ld)\n", sFailed.load());
		return 1;
	}
	printf("PASS\n");
	return 0;
}
