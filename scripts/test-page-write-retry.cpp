/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for the rules of failed page writes (#5808): PageWriteRetry.h
 * (when the page writer tries pages again, and the quota of modified pages) and
 * PageWriteFailures.h (when fsync() and sync() give up). The second half is a
 * small model of vm_page_writer.cpp with a disk that has bad blocks and takes
 * time. It is a model: the real loops only run in the kernel.
 *
 *   g++ -std=c++17 -Idistro/kernel/src/system/kernel/vm \
 *       -Idistro/kernel/headers/private/kernel/vm \
 *       scripts/test-page-write-retry.cpp -o /tmp/test-page-write-retry
 */


#define R5_PAGE_WRITE_RETRY_HOST_TEST
#include "PageWriteFailures.h"
#include "PageWriteRetry.h"

#include <stdio.h>

#include <algorithm>
#include <list>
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
	const bigtime_t minDelay = PageWriteRetry::kMinDelay;
	retry.Recovered(now);
	CHECK(retry.TimeLeft(1, now, 3000000) == minDelay);
	now += minDelay;
	retry.Update(1, now);
	retry.NoneFound(now);
	CHECK(!retry.MayTry());
	retry.Update(1, now + minDelay);
	CHECK(retry.MayTry());
}


static void
test_round_without_success()
{
	const uint32 few = PageWriteRetry::kFewTriesPerRun;
	const uint32 maxTries = PageWriteRetry::kMaxTriesWithoutSuccess;

	// only a few in each run, and the round ends long before all were tried
	PageWriteRetry retry;
	retry.Update(32768, 0);
	CHECK(retry.MayTry(few - 1));
	CHECK(!retry.MayTry(few));
	uint32 tries = 0;
	for (; retry.MayTry(); tries++)
		retry.Tried(0);
	CHECK(tries == maxTries);

	// one that works: more in each run, and all of them
	retry.Update(32768, PageWriteRetry::kMinDelay);
	retry.Tried(PageWriteRetry::kMinDelay);
	retry.Recovered(PageWriteRetry::kMinDelay);
	CHECK(retry.MayTry(PageWriteRetry::kMaxTriesPerRun - 1));
	CHECK(!retry.MayTry(PageWriteRetry::kMaxTriesPerRun));
	for (tries = 1; retry.MayTry(); tries++) {
		retry.Tried(PageWriteRetry::kMinDelay);
		retry.Recovered(PageWriteRetry::kMinDelay);
	}
	CHECK(tries == 32768);
}


static void
test_quota()
{
	const bigtime_t kSlow = 125 * 1000;

	// nothing to wait for: whoever writes must not wait
	CHECK(!PageWriteQuota::IsOver(0, kSlow, 32, 0));
	CHECK(!PageWriteQuota::IsOver(0, kSlow, 1000000, PageWriteQuota::kGlobal));
	// something to wait for, in this queue or in others
	CHECK(PageWriteQuota::IsOver(1, kSlow, 32, kSlow));
	CHECK(PageWriteQuota::IsOver(0, kSlow, 32, PageWriteQuota::kGlobal + 1));
	CHECK(PageWriteQuota::IsOver(3001, 1000, 0, 3001 * 1000));
	CHECK(!PageWriteQuota::IsOver(2000, 1000, 32, 2000 * 1000));

	// 8 pages, 1 s until the bus was reset, and then all of them written
	CHECK(PageWriteQuota::NewAverage(1000, 1008000, 8, true) == 1000);
	CHECK(PageWriteQuota::NewAverage(1000, 16000, 8, false) == 2000);
	CHECK(PageWriteQuota::NewAverage(1000, 16000, 7, false) == 1000);
	CHECK(PageWriteQuota::NewAverage(1000, 0, 256, false) == 1);
}


/*!	A disk image and the disk its file is on. Writing a page of the image writes
	one to the disk, which waits for the quota of the disk first.
	\return whether the image gets written; false when it waits for itself.
*/
static bool
image_gets_written(uint64 imagePages, uint64 diskPages, bigtime_t average,
	bool isDiskImage)
{
	while (imagePages > 0) {
		const bigtime_t global
			= PageWriteQuota::GlobalShare(imagePages, average, isDiskImage)
				+ PageWriteQuota::GlobalShare(diskPages, average, false);
		if (!PageWriteQuota::IsOver(diskPages, average, 1, global)) {
			imagePages--;
			diskPages++;
		} else if (diskPages > 0) {
			// the page writer of the disk needs nobody
			diskPages--;
		} else
			return false;
	}
	return true;
}


static void
test_disk_image()
{
	const bigtime_t kAverage = 1000;

	CHECK(PageWriteQuota::GlobalShare(100, kAverage, false) == 100 * kAverage);
	CHECK(PageWriteQuota::GlobalShare(100, kAverage, true) == 0);

	// up to the quota of all queues both ways work
	CHECK(image_gets_written(4000, 0, kAverage, false));
	CHECK(image_gets_written(4000, 0, kAverage, true));
	// more than that: an image that counts for its own disk waits for ever
	CHECK(!image_gets_written(6000, 0, kAverage, false));
	CHECK(!image_gets_written(6000, 2000, kAverage, false));
	CHECK(image_gets_written(6000, 0, kAverage, true));
	CHECK(image_gets_written(1000000, 6000, kAverage, true));

	// a program that writes to the image still waits, for the image itself and
	// for the disks
	CHECK(PageWriteQuota::IsOver(3001, kAverage, 0, 0));
	CHECK(PageWriteQuota::IsOver(1, kAverage, 0,
		PageWriteQuota::GlobalShare(5001, kAverage, false)));
}


static void
test_failures()
{
	const uint32 maxInARow = PageWriteFailures::kMaxInARow;
	const bigtime_t maxTime = PageWriteFailures::kMaxFailingTime;

	PageWriteFailures failures;
	for (uint32 i = 1; i < maxInARow; i++)
		failures.Failed(-5, 0, 1000);
	CHECK(!failures.ShouldStop());
	failures.Failed(-5, 0, 1000);
	CHECK(failures.ShouldStop());
	CHECK(failures.Error() == -5);
	// failed fast: this file is left, the next one is tried
	CHECK(!failures.IsDiskGone());
	failures.BeginFile();
	CHECK(!failures.ShouldStop());

	// failed for too long: no other file is tried
	failures.Failed(-5, maxTime - 1000, maxTime);
	CHECK(failures.IsDiskGone());
	failures.BeginFile();
	CHECK(failures.ShouldStop());
	failures.Written();
	CHECK(!failures.ShouldStop());

	// one write that takes very long is not enough
	failures.Failed(-5, 0, 2 * maxTime);
	CHECK(!failures.ShouldStop());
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
	int				failOnce = 0;
	int				writes = 0;
	bigtime_t		now = 0;
	bigtime_t		pageTime = 0;
	bigtime_t		failTime = 0;

	bool Write(const std::vector<int>& pages)
	{
		writes++;
		bool ok = !gone;
		if (failOnce > 0) {
			failOnce--;
			ok = false;
		}
		for (size_t i = 0; ok && i < pages.size(); i++)
			ok = bad.count(pages[i]) == 0;
		now += ok ? pageTime * (bigtime_t)pages.size() : failTime;
		return ok;
	}

	//! note_write()
	bool Write(const std::vector<int>& pages, PageWriteFailures& failures)
	{
		const bigtime_t started = now;
		const bool ok = Write(pages);
		if (ok)
			failures.Written();
		else
			failures.Failed(-1, started, now);
		return ok;
	}
};


struct Writer {
	static const int	kRunPages = 256;

	Disk&				disk;
	PageWriteRetry		retry;
	std::list<int>		queue;
	std::set<int>		failed;
	bigtime_t			average = 1000;
	uint64				steps = 0;

	Writer(Disk& _disk, int pages)
		:
		disk(_disk)
	{
		for (int i = 0; i < pages; i++)
			queue.push_back(i);
	}

	//! ModifiedPageQueue::IsOverQuota()
	bool IsOverQuota(int additionalPages)
	{
		const uint64 writable = queue.size() - failed.size();
		return PageWriteQuota::IsOver(writable, average, additionalPages,
			writable * average);
	}

	//! One run of ModifiedPageQueue::_PageWriter()
	void Pass()
	{
		retry.Update(failed.size(), disk.now);

		std::vector<int> together;
		std::vector<int> alone;
		size_t left = queue.size();
		size_t unmarkedLeft = queue.size() - failed.size();
		while (left > 0 && together.size() + alone.size() < kRunPages) {
			const bool mayRetry = retry.MayTry(alone.size());
			if (unmarkedLeft == 0 && !mayRetry)
				break;

			steps++;
			left--;
			int page = queue.front();
			queue.splice(queue.end(), queue, queue.begin());
			if (failed.count(page) == 0) {
				unmarkedLeft--;
				together.push_back(page);
			} else if (mayRetry) {
				alone.push_back(page);
				retry.Tried(disk.now);
			}
		}
		if (alone.empty() && left == 0)
			retry.NoneFound(disk.now);

		const bigtime_t started = disk.now;
		bool anyFailed = false;
		std::set<int> written;
		if (!together.empty()) {
			if (disk.Write(together))
				written.insert(together.begin(), together.end());
			else {
				// finish_transfer(): each of them alone
				anyFailed = true;
				PageWriteFailures failures;
				for (int page : together) {
					if (!failures.ShouldStop() && disk.Write({page}, failures))
						written.insert(page);
					else
						failed.insert(page);
				}
			}
		}
		for (int page : alone) {
			if (disk.Write({page})) {
				failed.erase(page);
				written.insert(page);
				retry.Recovered(disk.now);
			} else
				anyFailed = true;
		}
		average = PageWriteQuota::NewAverage(average, disk.now - started,
			together.size() + alone.size(), anyFailed);

		if (!written.empty()) {
			queue.remove_if([&](int page) {
				return written.count(page) != 0;
			});
		}
	}
};


/*!	vm_page_write_modified_page_range(): the pages of one file. Those written
	are taken out of \a file and \a failed.
*/
static bool
write_file(Disk& disk, std::set<int>& file, std::set<int>& failed,
	PageWriteFailures& failures)
{
	bool ok = true;
	failures.BeginFile();
	for (int pass = 0; pass < 2; pass++) {
		std::vector<int> pages;
		for (int page : file) {
			if ((failed.count(page) != 0) == (pass == 1))
				pages.push_back(page);
		}
		if (pass == 1 && failures.SkipsFailedPages())
			break;

		const size_t step = pass == 0 ? 256 : 1;
		for (size_t i = 0; i < pages.size() && !failures.ShouldStop();
				i += step) {
			std::vector<int> group(pages.begin() + i,
				pages.begin() + std::min(i + step, pages.size()));
			bool written = group.size() == 1
				? disk.Write(group, failures) : disk.Write(group);
			for (int page : group) {
				bool pageWritten = written;
				if (!written && group.size() > 1 && !failures.ShouldStop())
					pageWritten = disk.Write({page}, failures);
				if (pageWritten) {
					file.erase(page);
					failed.erase(page);
				} else {
					failed.insert(page);
					ok = false;
				}
			}
		}
	}
	return ok && !failures.ShouldStop();
}


/*!	PageWriterRun::Finish() for the page writer: a run of 256 pages, in groups
	that were written at the same time. Returns how many pages were written.
*/
static int
finish_run(Disk& disk, int groupPages)
{
	const bigtime_t started = disk.now;
	disk.now += disk.failTime;

	PageWriteFailures failures;
	int written = 0;
	for (int first = 0; first < Writer::kRunPages; first += groupPages) {
		std::vector<int> group;
		for (int i = 0; i < groupPages; i++)
			group.push_back(first + i);

		failures.BeginFile();
		bool ok = !disk.gone;
		for (int page : group)
			ok = ok && disk.bad.count(page) == 0;
		if (ok || groupPages == 1) {
			if (ok)
				failures.Written();
			else
				failures.Failed(-1, started, disk.now);
			written += ok ? groupPages : 0;
			continue;
		}
		for (int page : group) {
			if (!failures.ShouldStop() && disk.Write({page}, failures))
				written++;
		}
	}
	return written;
}


static void
test_run()
{
	// 128 groups on a disk that fails each write after 30 s: the first write
	// of all of them, and two pages alone
	for (int groupPages : {1, 2, 32}) {
		Disk disk;
		disk.gone = true;
		disk.failTime = 30 * 1000 * 1000;
		CHECK(finish_run(disk, groupPages) == 0);
		CHECK(disk.now <= 90 * 1000 * 1000);
	}

	// bad blocks that fail fast: a group with 16 of them does not stop the
	// groups after it
	Disk disk;
	disk.failTime = 1000;
	for (int i = 0; i < 32; i++)
		disk.bad.insert(i);
	disk.bad.insert(100);
	CHECK(finish_run(disk, 32) == 256 - 33);
}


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
		disk.now += 10000;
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
	disk.now += PageWriteRetry::kMaxDelay;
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
		disk.now += 10000;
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
	disk.now += PageWriteRetry::kMaxDelay;
	for (int i = 0; i < 100; i++)
		writer.Pass();
	CHECK(writer.queue.empty());
}


static void
test_transient_failure()
{
	// The write of 8 pages fails after 1 s, then all of them can be written.
	// A program that wants to write 32 more must not wait for ever.
	Disk disk;
	disk.pageTime = 1000;
	disk.failTime = 1000000;
	disk.failOnce = 1;
	Writer writer(disk, 8);
	writer.Pass();
	CHECK(writer.queue.empty());
	CHECK(!writer.IsOverQuota(32));
	int passes = 0;
	for (; writer.IsOverQuota(32) && passes < 1000; passes++)
		writer.Pass();
	CHECK(passes == 0);

	// a disk that really is that slow
	disk.pageTime = 125000;
	for (int i = 0; i < 16; i++)
		writer.queue.push_back(i);
	writer.Pass();
	CHECK(writer.average == 125000);
	CHECK(!writer.IsOverQuota(32));
}


static void
test_many_failed_pages()
{
	// 128 MB that cannot be written, 1 s for each try, and new pages that can
	const int kFailed = 32768;
	Disk disk;
	for (int i = 0; i < kFailed; i++)
		disk.bad.insert(i);
	disk.pageTime = 100;
	disk.failTime = 1000000;
	Writer writer(disk, kFailed);
	writer.failed = disk.bad;

	bigtime_t longest = 0;
	const uint64 stepsBefore = writer.steps;
	for (int i = 0; i < 200; i++) {
		const bigtime_t added = disk.now;
		writer.queue.push_back(kFailed + i);
		while (writer.queue.size() > (size_t)kFailed)
			writer.Pass();
		longest = std::max(longest, disk.now - added);
		disk.now += 100000;
	}
	CHECK(longest < 5 * 1000 * 1000);
	CHECK(writer.steps - stepsBefore <= 200 * (uint64)(kFailed + 1));

	// nothing to write, and not the time to try again: no search at all
	while (writer.retry.MayTry())
		writer.Pass();
	const uint64 steps = writer.steps;
	for (int i = 0; i < 100; i++)
		writer.Pass();
	CHECK(writer.steps == steps);

	// one whole round without other pages does not go through the queue for
	// each run
	disk.now += PageWriteRetry::kMaxDelay;
	writer.Pass();
	while (writer.retry.MayTry())
		writer.Pass();
	CHECK(writer.steps - steps <= PageWriteRetry::kMaxTriesWithoutSuccess);
}


static void
test_sync()
{
	// one file of 32 MB on a disk that fails by timeout
	{
		Disk disk;
		disk.gone = true;
		disk.failTime = 1000000;
		std::set<int> file;
		for (int i = 0; i < 8192; i++)
			file.insert(i);
		std::set<int> failed = file;
		PageWriteFailures failures;
		CHECK(!write_file(disk, file, failed, failures));
		CHECK(file.size() == 8192);
		CHECK(disk.writes == 16);

		// and when it is asked again
		CHECK(!write_file(disk, file, failed, failures));
		CHECK(disk.now <= 32 * 1000 * 1000);
	}

	// 8192 files of one page, as sync() at a shutdown
	{
		Disk disk;
		disk.gone = true;
		disk.failTime = 1000000;
		std::set<int> failed;
		PageWriteFailures failures;
		for (int i = 0; i < 8192 && !failures.IsDiskGone(); i++) {
			std::set<int> file = {i};
			CHECK(!write_file(disk, file, failed, failures));
		}
		CHECK(disk.now <= 31 * 1000 * 1000);
	}

	// a bad part of the disk: the files after it are written, and in the file
	// itself all that was not known to be bad
	{
		Disk disk;
		disk.failTime = 1000000;
		std::set<int> failed;
		std::set<int> file;
		for (int i = 0; i < 1000; i++)
			file.insert(i);
		for (int i = 100; i < 400; i++) {
			disk.bad.insert(i);
			failed.insert(i);
		}
		PageWriteFailures failures;
		CHECK(!write_file(disk, file, failed, failures));
		CHECK(file == disk.bad);
		for (int i = 0; i < 100; i++) {
			std::set<int> other = {2000 + i};
			CHECK(!failures.IsDiskGone());
			CHECK(write_file(disk, other, failed, failures));
			CHECK(other.empty());
		}
	}

	// pages that are written only in part: with a limit for all files together
	{
		PageWriteFailures failures;
		failures.WrittenInPart(PageWriteFailures::kMaxPartialTime - 1);
		CHECK(failures.MayGoOn());
		failures.BeginFile();
		failures.WrittenInPart(1);
		CHECK(!failures.MayGoOn());
		CHECK(!failures.ShouldStop());
		CHECK(!PageWriteFailures(true).MayGoOn());
	}

	// low memory: what is known to fail is not tried
	{
		Disk disk;
		disk.bad = {1};
		std::set<int> file = {0, 1, 2};
		std::set<int> failed = {1};
		PageWriteFailures failures(true);
		write_file(disk, file, failed, failures);
		CHECK(file == disk.bad);
		CHECK(disk.writes == 1);
	}
}


/*!	The loop of the page writer, with one page that is written only in part.
	\a gone After that many parts somebody else writes the page, cuts the file
		or deletes it; then the queue is empty and no run comes any more.
	\return How often the loop went round until the page writer slept, after it
		woke up for that page.
*/
static int
rounds_until_sleep(int parts, int gone)
{
	PageWriterSleep sleep;
	int written = 0;
	bool pending = false;
	for (int round = 1; round <= 1000; round++) {
		const uint64 pages = written < parts && written < gone ? 1 : 0;
		if (sleep.MaySleep(pages, 256, 0, false, false)) {
			if (pending) {
				pending = false;
				sleep.RunEnded(written < parts);
				continue;
			}
			// (the page is written after the first sleep)
			if (pages == 0 || written > 0)
				return round;
		}
		if (pages == 0) {
			if (pending)
				sleep.RunEnded(written < parts);
			pending = false;
			continue;
		}
		if (pending) {
			// the page is busy until its run ends, there is no other
			pending = false;
			sleep.RunEnded(written < parts);
			continue;
		}
		written++;
		pending = true;
	}
	return -1;
}


static void
test_page_writer_sleep()
{
	PageWriterSleep sleep;
	CHECK(sleep.MaySleep(0, 256, 0, false, false));
	CHECK(sleep.MaySleep(255, 256, 0, false, false));
	CHECK(!sleep.MaySleep(256, 256, 0, false, false));
	CHECK(sleep.MaySleep(256, 256, 1, false, false));
	CHECK(!sleep.MaySleep(1, 256, 1, true, false));
	CHECK(!sleep.MaySleep(1, 256, 0, false, true));

	// a run that wrote in part counts for one round, whatever else is true
	sleep.RunEnded(true);
	CHECK(!sleep.MaySleep(1, 256, 0, false, false));
	CHECK(sleep.MaySleep(1, 256, 0, false, false));
	sleep.RunEnded(true);
	CHECK(!sleep.MaySleep(1000, 256, 0, false, false));
	CHECK(sleep.MaySleep(1, 256, 0, false, false));
	sleep.RunEnded(true);
	sleep.RunEnded(false);
	CHECK(sleep.MaySleep(1, 256, 0, false, false));

	// it ends when the page is written, and when somebody took it away
	CHECK(rounds_until_sleep(0, 0) == 1);
	CHECK(rounds_until_sleep(12, 12) >= 12);
	for (int gone = 1; gone <= 12; gone++) {
		const int rounds = rounds_until_sleep(12, gone);
		CHECK(rounds > 0 && rounds <= 3 * gone + 2);
	}
}


int
main()
{
	test_rounds();
	test_round_without_success();
	test_quota();
	test_disk_image();
	test_failures();
	test_limit();
	test_run();
	test_bad_blocks();
	test_many_bad_blocks();
	test_disk_gone();
	test_transient_failure();
	test_many_failed_pages();
	test_sync();
	test_page_writer_sleep();
	if (sFailures != 0) {
		printf("%d checks failed\n", sFailures);
		return 1;
	}
	printf("page write retry: all passed\n");
	return 0;
}
