/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for PageWriteRetry.h (#5808): when the page writer tries pages
 * again whose write failed. The second half is a small model of the page
 * writer in vm_page_writer.cpp with a disk that has bad blocks. It is a
 * model: the real loop only runs in the kernel.
 *
 *   g++ -std=c++17 -Idistro/kernel/src/system/kernel/vm \
 *       scripts/test-page-write-retry.cpp -o /tmp/test-page-write-retry
 */


#define R5_PAGE_WRITE_RETRY_HOST_TEST
#include "PageWriteRetry.h"

#include <stdio.h>

#include <deque>
#include <set>
#include <vector>


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (false)


static void
test_rounds()
{
	PageWriteRetry retry;
	retry.Update(0, 0);
	CHECK(!retry.MayTry());
	CHECK(retry.TimeLeft(0, 0, 3000000) == 3000000);

	// a round tries each page once
	bigtime_t now = 1000;
	retry.Update(2, now);
	CHECK(retry.MayTry());
	CHECK(retry.TimeLeft(2, now, 3000000) == 0);
	retry.Tried(now);
	CHECK(retry.MayTry());
	retry.Tried(now);
	CHECK(!retry.MayTry());

	// the pauses get longer, up to the limit
	bigtime_t expected = PageWriteRetry::kMinDelay;
	const bigtime_t maxDelay = PageWriteRetry::kMaxDelay;
	for (int i = 0; i < 8; i++) {
		retry.Update(1, now + expected - 1);
		CHECK(!retry.MayTry());
		CHECK(retry.TimeLeft(1, now + expected - 1, 3000000) == 1);
		now += expected;
		retry.Update(1, now);
		CHECK(retry.MayTry());
		retry.Tried(now);
		expected = expected * 2 < maxDelay ? expected * 2 : maxDelay;
	}
	CHECK(expected == maxDelay);

	// the disk is back: short pauses again
	retry.Recovered();
	now += maxDelay;
	retry.Update(1, now);
	retry.NoneFound(now);
	CHECK(!retry.MayTry());
	retry.Update(1, now + PageWriteRetry::kMinDelay);
	CHECK(retry.MayTry());
}


static void
test_limit()
{
	// 4 kB pages: 1 GB, 4 GB, 64 GB
	CHECK(PageWriteRetry::FailedPagesLimit(262144) == 8192);
	CHECK(PageWriteRetry::FailedPagesLimit(1048576) == 32768);
	CHECK(PageWriteRetry::FailedPagesLimit(16777216) == 32768);
}


struct Disk {
	std::set<int>	bad;
	bool			gone = false;
	int				writes = 0;

	bool Write(const std::vector<int>& pages)
	{
		writes++;
		if (gone)
			return false;
		for (int page : pages) {
			if (bad.count(page) != 0)
				return false;
		}
		return true;
	}
};


struct Writer {
	static const int	kRunPages = 256;
	static const int	kRetriesPerRun = 32;
	static const int	kMaxSingleFailures = 16;

	Disk&				disk;
	PageWriteRetry		retry;
	std::deque<int>		queue;
	std::set<int>		failed;
	bigtime_t			now = 0;

	Writer(Disk& _disk, int pages)
		:
		disk(_disk)
	{
		for (int i = 0; i < pages; i++)
			queue.push_back(i);
	}

	void Pass()
	{
		retry.Update(failed.size(), now);

		std::vector<int> together;
		std::vector<int> alone;
		size_t left = queue.size();
		for (; left > 0 && together.size() + alone.size() < kRunPages; left--) {
			int page = queue.front();
			queue.pop_front();
			queue.push_back(page);
			if (failed.count(page) == 0)
				together.push_back(page);
			else if (retry.MayTry() && (int)alone.size() < kRetriesPerRun) {
				alone.push_back(page);
				retry.Tried(now);
			}
		}
		if (alone.empty() && left == 0)
			retry.NoneFound(now);

		if (!together.empty()) {
			if (disk.Write(together)) {
				for (int page : together)
					_Remove(page);
			} else {
				// finish_transfer(): each of them alone
				int failuresInARow = 0;
				for (int page : together) {
					bool written = false;
					if (failuresInARow < kMaxSingleFailures) {
						written = disk.Write({page});
						failuresInARow = written ? 0 : failuresInARow + 1;
					}
					_Remove(page);
					if (!written) {
						failed.insert(page);
						queue.push_back(page);
					}
				}
			}
		}
		for (int page : alone) {
			if (disk.Write({page})) {
				failed.erase(page);
				_Remove(page);
				retry.Recovered();
			} else {
				_Remove(page);
				queue.push_back(page);
			}
		}
	}

private:
	void _Remove(int page)
	{
		for (auto it = queue.begin(); it != queue.end(); it++) {
			if (*it == page) {
				queue.erase(it);
				return;
			}
		}
	}
};


static void
test_bad_blocks()
{
	Disk disk;
	disk.bad = {100, 900};
	Writer writer(disk, 2048);

	// without any time passing, all that can be written is written
	for (int i = 0; i < 20; i++)
		writer.Pass();
	CHECK(writer.queue.size() == 2);
	CHECK(writer.failed == disk.bad);

	// and the bad ones are not tried all the time
	const int before = disk.writes;
	for (int i = 0; i < 6000; i++) {
		writer.now += 10000;
		writer.Pass();
	}
	const int tries = disk.writes - before;
	CHECK(tries >= 2 * 12 && tries <= 2 * 20);

	// new pages get through while the bad ones stay
	for (int i = 10000; i < 11000; i++)
		writer.queue.push_back(i);
	for (int i = 0; i < 10; i++)
		writer.Pass();
	CHECK(writer.queue.size() == 2);

	// the disk works again: nothing was lost
	disk.bad.clear();
	writer.now += PageWriteRetry::kMaxDelay;
	writer.Pass();
	CHECK(writer.queue.empty());
	CHECK(writer.failed.empty());
}


static void
test_many_bad_blocks()
{
	// more bad pages than one run tries, and good ones among them
	Disk disk;
	for (int i = 0; i < 1024; i++) {
		if (i % 8 != 0 || (i > 200 && i < 400))
			disk.bad.insert(i);
	}
	Writer writer(disk, 1024);
	for (int i = 0; i < 6000; i++) {
		writer.now += 10000;
		writer.Pass();
	}
	CHECK(writer.failed == disk.bad);
	CHECK(writer.queue.size() == disk.bad.size());
}


static void
test_disk_gone()
{
	Disk disk;
	disk.gone = true;
	Writer writer(disk, 2048);
	for (int i = 0; i < 1000; i++)
		writer.Pass();

	// all pages are still there, and none was tried without end
	CHECK(writer.queue.size() == 2048);
	CHECK(writer.failed.size() == 2048);
	CHECK(disk.writes <= 2048 * 2 + 8);

	disk.gone = false;
	writer.now += PageWriteRetry::kMaxDelay;
	for (int i = 0; i < 100; i++)
		writer.Pass();
	CHECK(writer.queue.empty());
}


int
main()
{
	test_rounds();
	test_limit();
	test_bad_blocks();
	test_many_bad_blocks();
	test_disk_gone();
	if (sFailures != 0) {
		printf("%d checks failed\n", sFailures);
		return 1;
	}
	printf("page write retry: all passed\n");
	return 0;
}
