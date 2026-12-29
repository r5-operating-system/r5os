/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	What sync(), fsync() and the unmount of ext2 leave on the disk: commands for
	ext2_sync.py. removed-pages.cpp in the same program makes the locks work with
	real threads.

		r5mix <folder>		three threads write files, cut them and write them
							again, while another one calls sync() all the time
		r5leaf <folder>		files in many pieces, whose extents or indirect blocks
							are freed and then used for the data of another file
		r5check <folder> <count>
							the files of r5mix and r5leaf have to be complete
		r5write <file>		writes one block
		r5read <file>		that block has to be there
		r5fsync <file>		fsync()
		r5times <file>		the change time after each kind of change
		r5fdatasync <file>	writes a block, fdatasync(), and keeps the file open
		r5flush <file> <events>
							writes a block and calls fsync(). The last things that
							happen to the disk have to be these: W is one or more
							writes, F a flush of the cache of the drive.
		r5full <folder>		fills the volume, so that writing and setting a size
							fail, and then makes some room
		r5edge <file> <block size> <blocks>...
							a file that ends with its last direct block, or the
							last one of an indirect block: a little shorter, one
							block shorter, longer again. All sizes after each other.
		r5blocks			the number of indirect blocks, against a plain count
		r5append <file>		two threads that append to a file
		r5holes <folder> <reserved>
							cuts, writes to and removes the files that ext2_sync.py
							made with Linux tools (HOLES). reserved is 1 when there
							is one with blocks behind its end.
		r5far <file>		a hole of 4 GB
		r5extend <file> <blocks> <more>
							adds blocks to a file from Linux
		r5logfail <file> <other>
							writes a block, and then makes another file so large
							that the log has to be written, which fails. The first
							file has to stay.
		r5flushfail <file> <other>
							writes a block to the first file. Then the drive cannot
							write its cache once: the fsync() of the other file has
							to fail, and so has everything after it, also when the
							drive works again.
		r5badblock <folder>	makes files while one block of the disk cannot be
							written, until the log is full. That has to be an
							error, and what was made before it has to stay.
		r5split <file> <other>
							makes both so large that only the first change fits in
							the log. The power goes when that part is written.
		r5lookup <folder>	other threads look for a file, a folder and a symlink
							that are just being made. They may not find anything
							before it is complete, and nothing when it fails. Then
							one is removed again before the call has returned, or
							while another thread looks for it.
		r5number <folder>	a thread found the number of a file, which is then
							removed. A new file gets that number, or fails to. The
							thread may not get a file that is not there in the end,
							and one that it did get may not change the disk. It
							also has to wait until the file can be read, and until
							a folder has its "..".
		r5never <folder>	the first node that was never used gets a file that
							fails, while somebody has its number. The next file gets
							another one. After that, this one has to be usable.
		r5label <file>		another thread gives the volume a name during a write
		r5names <folder>	two threads make, rename and remove files while others
							look for them
		r5group <folder> [make]
							makes files, or removes one of them. Each time that
							changes a block, another thread needs a file that is
							not in memory yet.
		r5stop				ends the program without an unmount, as when the power
							goes
*/


#include "compatibility.h"

#include "fssh_dirent.h"
#include "fssh_fcntl.h"
#include "fssh_fs_info.h"
#include "fssh_node_monitor.h"
#include "fssh_os.h"
#include "fssh_stat.h"
#include "fssh_string.h"

#include "fssh.h"
#include "syscalls.h"
#include "vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>


namespace FSShell {

// syscalls.h has another parameter, which vfs.cpp does not know.
fssh_status_t	_kern_fsync(int fd);
fssh_status_t	_kern_fdatasync(int fd) __attribute__((weak));

}

// in removed-pages.cpp
extern std::string gDiskEvents;
extern bool gFailDisk;
extern bool gFailFlush;
extern fssh_off_t gBadBlock;
extern int gFindBadBlock;
extern int gStopAtFlush;
extern std::function<void()> gBeforeBlockChange;

// DataStream::IndirectBlocks(): the headers of ext2 do not fit in here.
extern fssh_off_t indirect_blocks(fssh_off_t blocks, uint32_t perBlock)
	__asm__("_ZN10DataStream14IndirectBlocksElj") __attribute__((weak));


static const int kThreads = 3;
static const int kFiles = 9;
static const int kRounds = 12;
static const size_t kBlockSize = 4096;
static const size_t kWriteSize = 65536;
static const size_t kMixSize = 1024 * 1024 + 777;
static const size_t kPieces = 24;
static const int kLeafFiles = 9;
static const unsigned kTimeout = 60;
	// seconds, for a driver that never ends

static std::atomic<bool> sStop;


static fssh_status_t
fail(const std::string& what, fssh_status_t status = FSSH_B_ERROR)
{
	printf("r5ext2: %s: %s\n", what.c_str(), fssh_strerror(status));
	return status < 0 ? status : FSSH_B_ERROR;
}


static std::string
file_path(const std::string& folder, int file)
{
	return folder + "/t" + std::to_string(file);
}


static std::vector<char>
pattern(int file, int round, size_t size)
{
	std::vector<char> data(size);
	for (size_t i = 0; i < size; i++)
		data[i] = (char)(file * 31 + round * 7 + (i >> 9) * 13 + i);
	return data;
}


static int
open_file(const std::string& path, int mode)
{
	return FSShell::_kern_open(-1, path.c_str(), mode, 0644);
}


static fssh_status_t
write_all(int fd, const std::vector<char>& data)
{
	for (size_t offset = 0; offset < data.size(); offset += kWriteSize) {
		size_t bytes = std::min(kWriteSize, data.size() - offset);
		if (FSShell::_kern_write(fd, offset, &data[offset], bytes)
				!= (fssh_ssize_t)bytes)
			return FSSH_B_IO_ERROR;
	}
	return FSSH_B_OK;
}


static fssh_status_t
set_size(int fd, fssh_off_t size)
{
	struct fssh_stat stat;
	memset(&stat, 0, sizeof(stat));
	stat.fssh_st_size = size;
	return FSShell::_kern_write_stat(fd, NULL, false, &stat, sizeof(stat),
		FSSH_B_STAT_SIZE);
}


static fssh_status_t
mix_file(const std::string& path, int file)
{
	int fd = open_file(path, FSSH_O_RDWR | FSSH_O_CREAT);
	for (int round = 0; fd >= 0; round++) {
		fssh_status_t status = write_all(fd, pattern(file, round, kMixSize));
		if (status == FSSH_B_OK && round < kRounds - 1) {
			std::this_thread::sleep_for(std::chrono::milliseconds(round % 3));
			if (round % 3 == 2) {
				FSShell::_kern_close(fd);
				fd = open_file(path, FSSH_O_RDWR | FSSH_O_TRUNC);
				continue;
			}
			status = set_size(fd, round % 3 == 0 ? 0 : 5000);
			if (status == FSSH_B_OK)
				continue;
		}
		FSShell::_kern_close(fd);
		return status;
	}
	return fd;
}


static fssh_status_t
command_mix(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	const std::string folder = argv[1];

	sStop = false;
	std::thread syncer([] {
		while (!sStop) {
			FSShell::_kern_sync();
			std::this_thread::sleep_for(std::chrono::milliseconds(3));
		}
	});
	std::atomic<int> failed(0);
	std::vector<std::thread> threads;
	for (int thread = 0; thread < kThreads; thread++) {
		threads.emplace_back([&, thread] {
			for (int file = thread; file < kFiles; file += kThreads) {
				fssh_status_t status = mix_file(file_path(folder, file), file);
				if (status != FSSH_B_OK) {
					fail("writing " + file_path(folder, file), status);
					failed++;
				}
			}
		});
	}
	for (std::thread& thread : threads)
		thread.join();
	sStop = true;
	syncer.join();
	return failed == 0 ? FSSH_B_OK : FSSH_B_ERROR;
}


/*!	Two files that grow by turns, a block at a time, so that neither has its
	blocks in a row. Then they are cut. On a volume of 16 MB the next files get
	all those blocks.
*/
static fssh_status_t
command_leaf(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	const std::string folder = argv[1];

	for (int file = 0; file < kLeafFiles; file++) {
		int fds[2];
		for (int i = 0; i < 2; i++) {
			fds[i] = open_file(folder + "/piece" + std::to_string(i),
				FSSH_O_RDWR | FSSH_O_CREAT);
			if (fds[i] < 0)
				return fail("opening a piece", fds[i]);
		}
		std::vector<char> block(kBlockSize, 'P');
		for (size_t i = 0; i < 2 * kPieces; i++) {
			if (FSShell::_kern_write(fds[i % 2], i / 2 * kBlockSize, &block[0],
					kBlockSize) != (fssh_ssize_t)kBlockSize)
				return fail("writing a piece");
		}
		for (int i = 0; i < 2; i++) {
			fssh_status_t status = set_size(fds[i], 0);
			FSShell::_kern_close(fds[i]);
			if (status != FSSH_B_OK)
				return fail("cutting a piece", status);
		}

		int fd = open_file(file_path(folder, file), FSSH_O_RDWR | FSSH_O_CREAT);
		fssh_status_t status = fd < 0 ? fd
			: write_all(fd, pattern(file, kRounds - 1, kMixSize));
		if (fd >= 0)
			FSShell::_kern_close(fd);
		if (status != FSSH_B_OK)
			return fail("writing a file", status);
	}
	return FSSH_B_OK;
}


static fssh_status_t
command_check(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;

	fssh_status_t status = FSSH_B_OK;
	for (int file = 0; file < atoi(argv[2]); file++) {
		const std::string path = file_path(argv[1], file);
		int fd = open_file(path, FSSH_O_RDONLY);
		if (fd < 0) {
			status = fail(path, fd);
			continue;
		}
		std::vector<char> data(kMixSize + 1);
		fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, &data[0], data.size());
		FSShell::_kern_close(fd);
		const std::vector<char> expected = pattern(file, kRounds - 1, kMixSize);
		size_t wrong = 0;
		for (size_t i = 0; i < kMixSize; i++)
			wrong += (fssh_ssize_t)i >= bytes || data[i] != expected[i];
		if (bytes != (fssh_ssize_t)kMixSize || wrong != 0) {
			status = fail(path + " has " + std::to_string(bytes) + " bytes, "
				+ std::to_string(wrong) + " wrong or missing");
		}
	}
	return status;
}


static fssh_status_t
command_write(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	int fd = open_file(argv[1], FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(argv[1], fd);
	fssh_status_t status = write_all(fd, std::vector<char>(kBlockSize, 'W'));
	FSShell::_kern_close(fd);
	return status != FSSH_B_OK ? fail(argv[1], status) : status;
}


static fssh_status_t
command_read(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	int fd = open_file(argv[1], FSSH_O_RDONLY);
	if (fd < 0)
		return fail(argv[1], fd);
	std::vector<char> data(kBlockSize + 1);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, &data[0], data.size());
	FSShell::_kern_close(fd);
	if (bytes != (fssh_ssize_t)kBlockSize
		|| std::count(data.begin(), data.end(), 'W') != (long)kBlockSize)
		return fail(std::string(argv[1]) + " has other contents");
	return FSSH_B_OK;
}


static fssh_status_t
command_fsync(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	int fd = open_file(argv[1], FSSH_O_RDWR);
	if (fd < 0)
		return fail(argv[1], fd);
	fssh_status_t status = FSShell::_kern_fsync(fd);
	FSShell::_kern_close(fd);
	return status != FSSH_B_OK ? fail(argv[1], status) : status;
}


static fssh_status_t
command_times(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;

	const time_t kOld = 1000000000;
	static const struct {
		const char*	name;
		int			mask;
		bool		modifies;
	} kChanges[] = {
		{ "the size", FSSH_B_STAT_SIZE, true },
		{ "the mode", FSSH_B_STAT_MODE, false },
		{ "the owner", FSSH_B_STAT_UID, false },
		{ "the group", FSSH_B_STAT_GID, false },
		{ "a write", 0, true },
		{ "O_TRUNC", -1, true }
	};

	const time_t start = time(NULL) - 2;
	int fd = open_file(argv[1], FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(argv[1], fd);
	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
		sizeof(stat));
	if (status == FSSH_B_OK && stat.fssh_st_ctim.tv_sec < start)
		status = fail("a new file has an old change time");

	for (const auto& change : kChanges) {
		if (status != FSSH_B_OK)
			break;
		status = write_all(fd, std::vector<char>(kBlockSize, 'W'));
		memset(&stat, 0, sizeof(stat));
		stat.fssh_st_mtim.tv_sec = stat.fssh_st_ctim.tv_sec = kOld;
		if (status == FSSH_B_OK) {
			status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
				sizeof(stat), FSSH_B_STAT_MODIFICATION_TIME
					| FSSH_B_STAT_CHANGE_TIME);
		}
		if (status == FSSH_B_OK && change.mask > 0) {
			memset(&stat, 0, sizeof(stat));
			stat.fssh_st_size = 100;
			stat.fssh_st_mode = 0600;
			status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
				sizeof(stat), change.mask);
		} else if (status == FSSH_B_OK && change.mask == 0)
			status = write_all(fd, std::vector<char>(kBlockSize, 'V'));
		else if (status == FSSH_B_OK) {
			FSShell::_kern_close(fd);
			fd = open_file(argv[1], FSSH_O_RDWR | FSSH_O_TRUNC);
			if (fd < 0)
				return fail(argv[1], fd);
		}
		if (status == FSSH_B_OK) {
			status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
				sizeof(stat));
		}
		if (status != FSSH_B_OK)
			status = fail(change.name, status);
		else if (stat.fssh_st_ctim.tv_sec < start)
			status = fail(std::string("no new change time after ") + change.name);
		else if ((stat.fssh_st_mtim.tv_sec >= start) != change.modifies)
			status = fail(std::string("the modification time after ")
				+ change.name);
	}
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
command_fdatasync(int argc, const char* const* argv)
{
	int fd = argc == 2 ? open_file(argv[1], FSSH_O_RDWR | FSSH_O_CREAT) : -1;
	if (fd < 0)
		return fail("opening the file", fd);
	fssh_status_t status = write_all(fd, std::vector<char>(kBlockSize, 'W'));
	if (status == FSSH_B_OK)
		status = FSShell::_kern_fdatasync(fd);
	return status != FSSH_B_OK ? fail(argv[1], status) : status;
}


static fssh_status_t
command_flush(int argc, const char* const* argv)
{
	int fd = argc == 3 ? open_file(argv[1], FSSH_O_RDWR | FSSH_O_CREAT) : -1;
	if (fd < 0)
		return fail("opening the file", fd);
	fssh_status_t status = write_all(fd, std::vector<char>(kBlockSize, 'W'));
	gDiskEvents.clear();
	if (status == FSSH_B_OK)
		status = FSShell::_kern_fsync(fd);
	std::string events = gDiskEvents;
	events.erase(std::unique(events.begin(), events.end()), events.end());
	FSShell::_kern_close(fd);
	if (status != FSSH_B_OK)
		return fail(argv[1], status);

	const std::string expected = argv[2];
	if (events.size() < expected.size() || events.compare(
			events.size() - expected.size(), std::string::npos, expected) != 0)
		return fail("fsync() did " + events + " and not " + expected);
	return FSSH_B_OK;
}


static fssh_status_t
command_full(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	const std::string path = std::string(argv[1]) + "/full";
	int fd = open_file(path, FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(path, fd);

	const std::vector<char> data(kWriteSize, 'D');
	fssh_off_t size = 0;
	while (FSShell::_kern_write(fd, size, &data[0], kWriteSize)
			== (fssh_ssize_t)kWriteSize)
		size += kWriteSize;
	if (set_size(fd, size + 64 * 1024 * 1024) == FSSH_B_OK)
		return fail("the volume did not get full");

	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
		sizeof(stat));
	if (status == FSSH_B_OK && stat.fssh_st_size != size) {
		status = fail("the size is " + std::to_string(stat.fssh_st_size)
			+ ", not " + std::to_string(size));
	}
	if (status == FSSH_B_OK)
		status = set_size(fd, size - 1024 * 1024);
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
command_edge(int argc, const char* const* argv)
{
	if (argc < 4)
		return FSSH_B_BAD_VALUE;
	int fd = open_file(argv[1], FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(argv[1], fd);

	const fssh_off_t blockSize = atoll(argv[2]);
	fssh_status_t status = FSSH_B_OK;
	for (int i = 3; i < argc; i++) {
		const fssh_off_t size = atoll(argv[i]) * blockSize;
		for (fssh_off_t next : { size, size - 100, size - blockSize, size,
				size + 1, size }) {
			if (status == FSSH_B_OK)
				status = set_size(fd, next);
		}
	}
	FSShell::_kern_close(fd);
	return status != FSSH_B_OK ? fail(argv[1], status) : status;
}


static fssh_status_t
command_blocks(int argc, const char* const* argv)
{
	if (indirect_blocks == NULL)
		return fail("there is no DataStream::IndirectBlocks()");

	for (fssh_off_t width : { 256, 512, 1024 }) {
		const fssh_off_t width2 = width * width;
		fssh_off_t count = 0;
		for (fssh_off_t blocks = 0; blocks < 2 * width2 + 5 * width; blocks++) {
			if (indirect_blocks(blocks, width) != count) {
				return fail("wrong number of indirect blocks for "
					+ std::to_string(blocks) + " blocks");
			}
			// what the block that comes next needs
			fssh_off_t index = blocks - 12;
			if (index < 0)
				continue;
			if (index < width) {
				count += index == 0;
				continue;
			}
			index -= width;
			if (index >= width2) {
				index -= width2;
				count += index % width2 == 0;
			}
			count += (index == 0) + (index % width == 0);
		}
	}
	return FSSH_B_OK;
}


static fssh_status_t
command_append(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	static const int kCount = 300;
	static const size_t kRecord = 100;
	const std::string path = argv[1];
	int fd = open_file(path, FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(path, fd);

	std::vector<std::thread> threads;
	for (char letter : { 'A', 'B' }) {
		threads.emplace_back([&path, letter] {
			int fd = open_file(path, FSSH_O_WRONLY | FSSH_O_APPEND);
			const std::vector<char> record(kRecord, letter);
			for (int i = 0; fd >= 0 && i < kCount; i++)
				FSShell::_kern_write(fd, 0, &record[0], kRecord);
			if (fd >= 0)
				FSShell::_kern_close(fd);
		});
	}
	for (std::thread& thread : threads)
		thread.join();

	std::vector<char> data(2 * kCount * kRecord + 1);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, &data[0], data.size());
	FSShell::_kern_close(fd);
	if (bytes != (fssh_ssize_t)(2 * kCount * kRecord)
		|| std::count(data.begin(), data.end(), 'A') != kCount * (long)kRecord)
		return fail("two threads appended " + std::to_string(bytes) + " bytes");
	return FSSH_B_OK;
}


/*!	A file, and what has to be in it. */
class HoleFile {
public:
	HoleFile(const std::string& path)
		:
		fPath(path),
		fFD(open_file(path, FSSH_O_RDWR)),
		fStatus(fFD < 0 ? fail(path, fFD) : FSSH_B_OK)
	{
	}

	~HoleFile()
	{
		if (fFD >= 0)
			FSShell::_kern_close(fFD);
	}

	HoleFile& Has(size_t block, size_t count, size_t step = 1)
	{
		for (size_t i = 0; i < count; i++)
			_Fill(block + i * step, 1, 'L');
		return *this;
	}

	HoleFile& SetSize(size_t size)
	{
		if (fStatus == FSSH_B_OK) {
			fStatus = set_size(fFD, size);
			if (fStatus != FSSH_B_OK)
				fail(fPath + ", size " + std::to_string(size), fStatus);
		}
		fData.resize(size);
		return *this;
	}

	HoleFile& Append(size_t blocks)
	{
		const size_t end = fData.size();
		const std::vector<char> data(blocks * kBlockSize, 'N');
		if (fStatus == FSSH_B_OK && FSShell::_kern_write(fFD, end, &data[0],
				data.size()) != (fssh_ssize_t)data.size())
			fStatus = fail(fPath + ": appending");
		fData.insert(fData.end(), data.begin(), data.end());
		return *this;
	}

	HoleFile& Sync()
	{
		if (fStatus == FSSH_B_OK)
			fStatus = FSShell::_kern_fsync(fFD);
		return *this;
	}

	HoleFile& Check(size_t size)
	{
		if (fStatus != FSSH_B_OK)
			return *this;
		fData.resize(size);
		std::vector<char> data(size + 1);
		fssh_ssize_t bytes = FSShell::_kern_read(fFD, 0, &data[0], data.size());
		size_t wrong = 0;
		for (fssh_ssize_t i = 0; i < bytes && i < (fssh_ssize_t)size; i++)
			wrong += data[i] != fData[i];
		if (bytes != (fssh_ssize_t)size || wrong != 0) {
			fStatus = fail(fPath + ": " + std::to_string(bytes) + " of "
				+ std::to_string(size) + " bytes, " + std::to_string(wrong)
				+ " wrong");
		}
		return *this;
	}

	HoleFile& Check() { return Check(fData.size()); }

	fssh_status_t Remove()
	{
		FSShell::_kern_close(fFD);
		fFD = -1;
		if (fStatus == FSSH_B_OK)
			fStatus = FSShell::_kern_unlink(-1, fPath.c_str());
		return fStatus;
	}

	fssh_status_t Status() const { return fStatus; }

private:
	void _Fill(size_t block, size_t count, char letter)
	{
		if (fData.size() < (block + count) * kBlockSize)
			fData.resize((block + count) * kBlockSize);
		std::fill_n(fData.begin() + block * kBlockSize, count * kBlockSize,
			letter);
	}

	std::string			fPath;
	int					fFD;
	fssh_status_t		fStatus;
	std::vector<char>	fData;
};


static fssh_status_t
command_holes(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	alarm(kTimeout);
	const std::string folder = std::string(argv[1]) + "/";
	const size_t kBlock = kBlockSize;

	fssh_status_t status = HoleFile(folder + "tail").Has(0, 10)
		.Check(300 * kBlock).SetSize(100 * kBlock + 5).SetSize(100 * kBlock)
		.Append(3).Check().Status();
	if (status == FSSH_B_OK) {
		status = HoleFile(folder + "middle").Has(0, 10).Has(50, 10).Check()
			.SetSize(30 * kBlock).Check().SetSize(60 * kBlock).Check().Status();
	}
	if (status == FSSH_B_OK) {
		// (more extents than fit in one block)
		status = HoleFile(folder + "pieces").Has(0, 400, 2).Check()
			.SetSize(700 * kBlock).Check().SetSize(101 * kBlock).Append(5)
			.Check().Status();
	}
	if (status == FSSH_B_OK) {
		// (without extents, the indirect block is missing)
		status = HoleFile(folder + "indirect").Has(0, 1).Has(1100, 2).Check()
			.SetSize(500 * kBlock).Append(2).Check().Status();
	}
	if (status == FSSH_B_OK && atoi(argv[2]) != 0) {
		status = HoleFile(folder + "reserved").Has(0, 2).Check().Append(20)
			.Check().Status();
	}
	for (const char* name : { "remove-tail", "remove-pieces", "remove-empty",
			"remove-indirect" }) {
		if (status == FSSH_B_OK)
			status = HoleFile(folder + name).Remove();
	}
	return status;
}


static fssh_status_t
command_far(int argc, const char* const* argv)
{
	int fd = argc == 2 ? open_file(argv[1], FSSH_O_RDWR) : -1;
	if (fd < 0)
		return fail("opening the file", fd);
	alarm(kTimeout);
	for (const auto& part : { std::make_pair((fssh_off_t)0, '\0'),
			std::make_pair((fssh_off_t)4 << 30, 'L') }) {
		std::vector<char> data(kBlockSize, 'x');
		if (FSShell::_kern_read(fd, part.first, &data[0], kBlockSize)
				!= (fssh_ssize_t)kBlockSize
			|| std::count(data.begin(), data.end(), part.second)
				!= (long)kBlockSize)
			return fail("reading at " + std::to_string(part.first));
	}
	FSShell::_kern_close(fd);
	return FSSH_B_OK;
}


static fssh_status_t
command_extend(int argc, const char* const* argv)
{
	if (argc != 4)
		return FSSH_B_BAD_VALUE;
	// Sync() writes the log before another change can start: from then on the
	// block cache itself leaves out what was given away.
	return HoleFile(argv[1]).Has(0, atoi(argv[2])).Append(atoi(argv[3])).Sync()
		.Check().Status();
}


static fssh_status_t
command_logfail(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	int fd = open_file(argv[2], FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(argv[2], fd);
	fssh_status_t status = command_write(2, argv);
	if (status == FSSH_B_OK) {
		// without the zeros, which would fail first
		struct fssh_stat stat;
		memset(&stat, 0, sizeof(stat));
		stat.fssh_st_size = 270 * 1024 * 1024;
			// needs more indirect blocks than the log has
		gFailDisk = true;
		if (FSShell::_kern_write_stat(fd, NULL, false, &stat, sizeof(stat),
				FSSH_B_STAT_SIZE | FSSH_B_STAT_SIZE_INSECURE) == FSSH_B_OK)
			status = fail("the log was not written");
		gFailDisk = false;
	}
	FSShell::_kern_close(fd);
	return status != FSSH_B_OK ? status : command_read(2, argv);
}


static fssh_status_t
command_badblock(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	const std::string folder = argv[1];
	const int kMost = 20000;
	fssh_status_t status = FSShell::_kern_sync();
	gFindBadBlock = 3;
		// one before the commit block and one after it
	int made = 0;
	for (; status == FSSH_B_OK && made < kMost; made++) {
		int fd = open_file(folder + "/bad" + std::to_string(made),
			FSSH_O_RDWR | FSSH_O_CREAT);
		if (fd < 0)
			break;
		if (made % 10 == 9) {
			// gives an error, but the log has to be written
			FSShell::_kern_fsync(fd);
		}
		FSShell::_kern_close(fd);
	}
	if (status == FSSH_B_OK && gBadBlock < 0)
		status = fail("no block was written");
	if (status == FSSH_B_OK && made == kMost)
		status = fail("the log never got full");
	gBadBlock = -1;
	gFindBadBlock = 0;
	for (int i = 0; status == FSSH_B_OK && i < made; i++) {
		int fd = open_file(folder + "/bad" + std::to_string(i), FSSH_O_RDONLY);
		if (fd < 0)
			status = fail("file " + std::to_string(i) + " is gone", fd);
		else
			FSShell::_kern_close(fd);
	}
	printf("%d files before the log was full\n", made);
	return status;
}


static fssh_status_t
command_flushfail(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	int fd = open_file(argv[2], FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fail(argv[2], fd);
	fssh_status_t status = command_write(2, argv);
	if (status == FSSH_B_OK)
		status = FSShell::_kern_fsync(fd);
	if (status == FSSH_B_OK)
		status = write_all(fd, std::vector<char>(kBlockSize, 'W'));
	if (status == FSSH_B_OK) {
		gFailFlush = true;
		if (FSShell::_kern_fsync(fd) == FSSH_B_OK)
			status = fail("fsync() did not see the error of the drive");
		gFailFlush = false;
		gDiskEvents.clear();
		if (FSShell::_kern_fsync(fd) == FSSH_B_OK)
			status = fail("the next fsync() gave no error");
		int other = open_file("/myfs/later", FSSH_O_RDWR | FSSH_O_CREAT);
		if (other >= 0) {
			FSShell::_kern_close(other);
			status = fail("a file could be made on the stopped volume");
		}
		if (!gDiskEvents.empty())
			status = fail("the stopped volume was written: " + gDiskEvents);
	}
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
command_split(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	int fds[2];
	for (int i = 0; i < 2; i++) {
		fds[i] = open_file(argv[i + 1], FSSH_O_RDWR | FSSH_O_CREAT);
		if (fds[i] < 0)
			return fail(argv[i + 1], fds[i]);
	}
	fssh_status_t status = FSShell::_kern_fsync(fds[0]);

	// The first is before the commit block of that part, the second after it.
	gStopAtFlush = 2;
	struct fssh_stat stat;
	memset(&stat, 0, sizeof(stat));
	stat.fssh_st_size = 135 * 1024 * 1024;
		// needs more than half as many indirect blocks as the log has
	for (int i = 0; i < 2 && status == FSSH_B_OK; i++) {
		status = FSShell::_kern_write_stat(fds[i], NULL, false, &stat,
			sizeof(stat), FSSH_B_STAT_SIZE | FSSH_B_STAT_SIZE_INSECURE);
	}
	gStopAtFlush = 0;
	return fail("the log was not written", status);
}


// #pragma mark - names


/*!	The entry cache: the shell has none. Every entry is the number of the file, or
	-1 when there is no such name. The VFS believes it without asking ext2.
*/
static std::map<std::pair<fssh_ino_t, std::string>, fssh_ino_t> sNames;
static std::mutex sNamesLock;

static thread_local bool sIsMaker;
	// the thread that makes something
static std::string sCall;
	// at this call of that thread, sMeanwhile runs
static std::function<void()> sMeanwhile;
static bool sCallFails;
static fssh_fs_volume* sPublishedVolume;
static fssh_ino_t sPublishedNode;


/*!	Returns whether the call has to fail. */
static bool
at_call(const char* call)
{
	if (!sIsMaker || sCall != call)
		return false;
	sCall = "";
	const bool fails = sCallFails;
	// (this can set the next one)
	const std::function<void()> meanwhile = sMeanwhile;
	meanwhile();
	return fails;
}


extern "C" {

fssh_status_t __real_fssh_publish_vnode(fssh_fs_volume* volume,
	fssh_ino_t vnodeID, void* privateNode, fssh_fs_vnode_ops* ops, int type,
	uint32_t flags);
fssh_status_t __real_fssh_get_vnode(fssh_fs_volume* volume, fssh_ino_t vnodeID,
	void** privateNode);
void* __real_fssh_file_cache_create(fssh_dev_t mountID, fssh_ino_t vnodeID,
	fssh_off_t size);
fssh_status_t __real__ZN11Transaction4DoneEb(void* transaction, bool success);


fssh_status_t
__wrap_fssh_publish_vnode(fssh_fs_volume* volume, fssh_ino_t vnodeID,
	void* privateNode, fssh_fs_vnode_ops* ops, int type, uint32_t flags)
{
	if (at_call("publish"))
		return FSSH_B_NO_MEMORY;
	fssh_status_t status = __real_fssh_publish_vnode(volume, vnodeID,
		privateNode, ops, type, flags);
	if (sIsMaker) {
		sPublishedVolume = volume;
		sPublishedNode = vnodeID;
	}
	at_call("published");
	return status;
}


fssh_status_t
__wrap_fssh_get_vnode(fssh_fs_volume* volume, fssh_ino_t vnodeID,
	void** privateNode)
{
	if (at_call("get"))
		return FSSH_B_BUSY;
	return __real_fssh_get_vnode(volume, vnodeID, privateNode);
}


void*
__wrap_fssh_file_cache_create(fssh_dev_t mountID, fssh_ino_t vnodeID,
	fssh_off_t size)
{
	if (at_call("cache"))
		return NULL;
	return __real_fssh_file_cache_create(mountID, vnodeID, size);
}


fssh_status_t
__wrap__ZN11Transaction4DoneEb(void* transaction, bool success)
{
	if (at_call("done"))
		return FSSH_B_IO_ERROR;
	fssh_status_t status = __real__ZN11Transaction4DoneEb(transaction, success);
	at_call("after");
	return status;
}


fssh_status_t
__wrap_fssh_entry_cache_add(fssh_dev_t mountID, fssh_ino_t folder,
	const char* name, fssh_ino_t node)
{
	if (sIsMaker && sCall == name) {
		// ext2_lookup() found it: the next get_vnode() is for this file.
		sCall = "get";
	}
	std::lock_guard<std::mutex> locker(sNamesLock);
	sNames[std::make_pair(folder, std::string(name))] = node;
	return FSSH_B_OK;
}


fssh_status_t
__wrap_fssh_entry_cache_add_missing(fssh_dev_t mountID, fssh_ino_t folder,
	const char* name)
{
	return __wrap_fssh_entry_cache_add(mountID, folder, name, -1);
}


fssh_status_t
__wrap_fssh_entry_cache_remove(fssh_dev_t mountID, fssh_ino_t folder,
	const char* name)
{
	std::lock_guard<std::mutex> locker(sNamesLock);
	return sNames.erase(std::make_pair(folder, std::string(name))) != 0
		? FSSH_B_OK : FSSH_B_ENTRY_NOT_FOUND;
}

}	// extern "C"


/*!	Asks ext2, not the cache. */
static fssh_status_t
node_of(const std::string& path, fssh_ino_t& node)
{
	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(-1, path.c_str(), false,
		&stat, sizeof(stat));
	node = status == FSSH_B_OK ? stat.fssh_st_ino : -1;
	return status;
}


/*!	Whether ext2 gives the name when it lists the folder. */
static fssh_status_t
list_folder(const std::string& folder, const std::string& name)
{
	int fd = FSShell::_kern_open_dir(-1, folder.c_str());
	if (fd < 0)
		return fd;

	fssh_status_t status = FSSH_B_ENTRY_NOT_FOUND;
	alignas(struct fssh_dirent) char buffer[sizeof(struct fssh_dirent)
		+ FSSH_B_FILE_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)buffer;
	fssh_ssize_t count;
	while ((count = FSShell::_kern_read_dir(fd, entry, sizeof(buffer), 1)) > 0) {
		if (name == entry->d_name)
			status = FSSH_B_OK;
	}
	FSShell::_kern_close(fd);
	return count < 0 ? (fssh_status_t)count : status;
}


static fssh_status_t
open_and_read(const std::string& path)
{
	int fd = open_file(path, FSSH_O_RDONLY);
	if (fd < 0)
		return fd;
	char byte;
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, &byte, 1);
	FSShell::_kern_close(fd);
	return bytes == 0 ? FSSH_B_OK : bytes < 0 ? (fssh_status_t)bytes
		: FSSH_B_BAD_DATA;
}


/*!	The cache may not say anything that is not so. */
static fssh_status_t
check_names(const std::string& folder)
{
	fssh_ino_t folderNode;
	if (node_of(folder, folderNode) != FSSH_B_OK)
		return fail(folder);
	std::map<std::pair<fssh_ino_t, std::string>, fssh_ino_t> names;
	{
		std::lock_guard<std::mutex> locker(sNamesLock);
		names = sNames;
	}
	for (const auto& entry : names) {
		if (entry.first.first != folderNode)
			continue;
		fssh_ino_t node;
		node_of(folder + "/" + entry.first.second, node);
		if (node != entry.second) {
			return fail("the entry cache has " + std::to_string(entry.second)
				+ " for " + entry.first.second + ", which is "
				+ std::to_string(node));
		}
	}
	return FSSH_B_OK;
}


static fssh_status_t
make(const std::string& path, const std::string& kind)
{
	if (kind == "folder")
		return FSShell::_kern_create_dir(-1, path.c_str(), 0755);
	if (kind == "link") {
		return FSShell::_kern_create_symlink(-1, path.c_str(),
			std::string(100, 'x').c_str(), 0777);
	}
	int fd = open_file(path, FSSH_O_RDWR | FSSH_O_CREAT | FSSH_O_EXCL);
	return fd < 0 ? fd : FSShell::_kern_close(fd);
}


static fssh_status_t
look_while_made(const std::string& folder, const std::string& kind,
	const std::string& call, bool fails)
{
	const std::string what = kind + (fails ? " that fails at " : " at ") + call;
	const std::string name = kind + "-" + call + (fails ? "-fails" : "");
	const std::string path = folder + "/" + name;
	fssh_ino_t folderNode;
	node_of(folder, folderNode);

	std::vector<std::function<fssh_status_t()> > looks = {
		[&path] { fssh_ino_t node; return node_of(path, node); },
		[&folder, &name] { return list_folder(folder, name); } };
	if (kind == "file")
		looks.push_back([&path] { return open_and_read(path); });
	std::vector<std::future<fssh_status_t> > found;
	std::atomic<int> early(0);
	bool reached = false, cached = false;

	sMeanwhile = [&] {
		reached = true;
		for (const auto& look : looks)
			found.push_back(std::async(std::launch::async, look));
		const auto end = std::chrono::steady_clock::now()
			+ std::chrono::milliseconds(200);
		for (auto& result : found) {
			if (result.wait_until(end) == std::future_status::ready)
				early++;
		}
		std::lock_guard<std::mutex> locker(sNamesLock);
		auto entry = sNames.find(std::make_pair(folderNode, name));
		cached = entry != sNames.end() && entry->second >= 0;
	};
	sCallFails = fails;
	sCall = call;
	sIsMaker = true;
	fssh_status_t status = make(path, kind);
	sIsMaker = false;
	sCall = "";

	std::string problem;
	for (auto& result : found) {
		fssh_status_t look = result.get();
		if (look != (fails ? FSSH_B_ENTRY_NOT_FOUND : FSSH_B_OK))
			problem = std::string("another thread got: ") + fssh_strerror(look);
	}
	if (!reached)
		problem = "that call never came";
	else if ((status != FSSH_B_OK) != fails)
		problem = std::string("it was made with: ") + fssh_strerror(status);
	else if (early > 0)
		problem = "another thread did not wait for it";
	else if (cached)
		problem = "the entry cache has it already";
	return problem.empty() ? FSSH_B_OK : fail(what + ": " + problem);
}


/*!	Another thread removes the file when it is just made, or when this one just
	found its name.
*/
static fssh_status_t
remove_meanwhile(const std::string& folder, const std::string& kind,
	const std::string& call)
{
	const std::string what = kind + " that is removed at " + call;
	const std::string name = kind + "-" + call;
	const std::string path = folder + "/" + name;
	fssh_ino_t node;
	if (node_of(path, node) != FSSH_B_ENTRY_NOT_FOUND)
		return fail(path);
	// The cache knows now that there is none.
	fssh_status_t status = call == "after" ? FSSH_B_OK : make(path, kind);
	if (status == FSSH_B_OK && call != "after")
		status = check_names(folder);
	if (status != FSSH_B_OK)
		return fail(what, status);

	std::future<fssh_status_t> removed;
	bool waits = true;
	sMeanwhile = [&] {
		removed = std::async(std::launch::async, [&path, &kind] {
			return kind == "folder" ? FSShell::_kern_remove_dir(-1, path.c_str())
				: FSShell::_kern_unlink(-1, path.c_str());
		});
		waits = removed.wait_for(std::chrono::seconds(1))
			!= std::future_status::ready;
	};
	sCallFails = false;
	sCall = call == "after" ? call : name;
	sIsMaker = true;
	status = call == "after" ? make(path, kind) : node_of(path, node);
	sIsMaker = false;
	sCall = "";
	if (!removed.valid())
		return fail(what + ": that call never came");
	const fssh_status_t removeStatus = removed.get();
	if (waits)
		return fail(what + ": it had to wait");
	if (removeStatus != FSSH_B_OK)
		return fail(what, removeStatus);
	if (call == "get" && status != FSSH_B_ENTRY_NOT_FOUND)
		return fail(what + ": it was found", status);
	if (call == "after" && status != FSSH_B_OK)
		return fail(what, status);
	return call == "after" ? check_names(folder) : FSSH_B_OK;
}


/*!	The other thread looks for a file and has its number. Then the file is removed,
	and a new one of the \a kind gets the number. At the \a call in that, the other
	thread goes on. For the kind "parent" it looks for ".." in what is a new folder
	then.
*/
static fssh_status_t
reuse_number(const std::string& folder, const std::string& kind,
	const std::string& call, bool fails)
{
	const std::string what = "the number of a " + kind + (fails
		? " that fails at " : " at ") + call;
	const std::string old = folder + "/old-" + kind + "-" + call
		+ (fails ? "-fails" : "");
	const std::string path = folder + "/new-" + kind + "-" + call
		+ (fails ? "-fails" : "");
	fssh_status_t status = make(old, "file");
	fssh_ino_t oldNode;
	if (status == FSSH_B_OK)
		status = node_of(old, oldNode);
	if (status != FSSH_B_OK)
		return fail(what, status);

	std::promise<void> reached, opened;
	std::future<fssh_status_t> made;
	std::future<void> wasOpened = opened.get_future();
	bool early = false, reachedCall = false;
	fssh_status_t removed = FSSH_B_ERROR;
	const bool parent = kind == "parent";

	sMeanwhile = [&] {
		removed = FSShell::_kern_unlink(-1, old.c_str());
		std::future<void> wasReached = reached.get_future();
		sMeanwhile = [&] {
			reachedCall = true;
			reached.set_value();
			early = wasOpened.wait_for(std::chrono::milliseconds(300))
				== std::future_status::ready;
		};
		sCallFails = fails;
		sCall = call;
		made = std::async(std::launch::async, [&] {
			sIsMaker = true;
			fssh_status_t status = make(path, parent ? "folder" : kind);
			sIsMaker = false;
			return status;
		});
		wasReached.wait_for(std::chrono::seconds(5));
	};
	sCallFails = false;
	sCall = old.substr(old.rfind('/') + 1);
	sIsMaker = true;
	fssh_ino_t foundParent = -1;
	int fd = kind == "folder" ? FSShell::_kern_open_dir(-1, old.c_str())
		: parent ? node_of(old + "/..", foundParent)
		: open_file(old, FSSH_O_RDWR);
	const fssh_status_t found = fd < 0 ? fd : FSSH_B_OK;
	char byte;
	fssh_ssize_t bytes = 0;
	if (kind == "file" && fd >= 0)
		bytes = FSShell::_kern_read(fd, 0, &byte, 1);
	sIsMaker = false;
	if (parent)
		fd = -1;
	opened.set_value();
	if (!made.valid())
		return fail(what + ": the file was not looked for");
	status = made.get();
	sCall = "";

	std::string problem;
	fssh_ino_t node = -1;
	if (removed != FSSH_B_OK)
		problem = "the old file was not removed";
	else if (!reachedCall)
		problem = "that call never came";
	else if ((status != FSSH_B_OK) != fails)
		problem = std::string("it was made with: ") + fssh_strerror(status);
	else if (!fails && (node_of(path, node) != FSSH_B_OK || node != oldNode))
		problem = "it has another number";
	else if ((call == "publish" || call == "published") && early
			&& found == FSSH_B_OK)
		problem = "the other thread got a file that was not made yet";
	else if (bytes != 0)
		problem = "the other thread could not read the new file";
	else if (call == "published" && found != FSSH_B_OK)
		problem = std::string("the other thread got: ") + fssh_strerror(found);
	if (parent && problem.empty()) {
		fssh_ino_t folderNode;
		node_of(folder, folderNode);
		std::lock_guard<std::mutex> locker(sNamesLock);
		auto entry = sNames.find(std::make_pair(oldNode, std::string("..")));
		if (found == FSSH_B_OK && foundParent != folderNode)
			problem = "it has another parent";
		else if (entry != sNames.end()
				&& entry->second != (fails ? -2 : folderNode))
			problem = "the entry cache has a wrong \"..\"";
	}

	if (fails && problem.empty()) {
		// Others need a number, also when the first free one is still open.
		for (int i = 0; i < 2 && problem.empty(); i++) {
			const std::string next = path + std::to_string(i);
			status = make(next, "file");
			if (status == FSSH_B_OK)
				status = node_of(next, node);
			if (status != FSSH_B_OK) {
				problem = std::string("the next file was made with: ")
					+ fssh_strerror(status);
			} else if (fd >= 0 && node == oldNode)
				problem = "two files have the same number";
		}
		if (fd >= 0 && kind != "folder") {
			if (FSShell::_kern_write(fd, 0, "lost", 4) >= 0)
				problem = "a file that was never made can be written";
			if (set_size(fd, 100000) == FSSH_B_OK)
				problem = "a file that was never made can grow";
		}
		if (fd >= 0 && kind == "folder") {
			alignas(struct fssh_dirent) char entry[sizeof(struct fssh_dirent)
				+ FSSH_B_FILE_NAME_LENGTH];
			if (FSShell::_kern_read_dir(fd, (struct fssh_dirent*)entry,
					sizeof(entry), 1) > 0)
				problem = "a folder that was never made can be read";
		}
	}
	if (fd >= 0)
		FSShell::_kern_close(fd);
	if (fails && problem.empty()) {
		// Now that nobody has it any more, the number can be used.
		status = make(path + "2", "file");
		if (status == FSSH_B_OK)
			status = node_of(path + "2", node);
		if (status != FSSH_B_OK || (fd >= 0 && node != oldNode))
			problem = "the number did not come back";
	}
	return problem.empty() ? FSSH_B_OK : fail(what + ": " + problem);
}


static fssh_status_t
command_never(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	const std::string path = std::string(argv[1]) + "/never";
	fssh_status_t held = FSSH_B_ERROR;
	fssh_fs_volume* volume = NULL;
	fssh_ino_t heldNode = -1;
	sMeanwhile = [&] {
		volume = sPublishedVolume;
		heldNode = sPublishedNode;
		void* node;
		held = __real_fssh_get_vnode(volume, heldNode, &node);
		sMeanwhile = [] {};
		sCallFails = true;
		sCall = "done";
	};
	sCallFails = false;
	sCall = "published";
	sIsMaker = true;
	fssh_status_t status = make(path, "file");
	sIsMaker = false;
	if (status == FSSH_B_OK || held != FSSH_B_OK)
		return fail("a file that fails and is held", held);

	fssh_ino_t node = -1;
	status = make(path + "0", "file");
	if (status == FSSH_B_OK)
		status = node_of(path + "0", node);
	if (status != FSSH_B_OK || node == heldNode)
		return fail("the next file", status);

	fssh_put_vnode(volume, heldNode);
	status = make(path + "1", "file");
	if (status == FSSH_B_OK)
		status = node_of(path + "1", node);
	if (status != FSSH_B_OK || node != heldNode)
		return fail("a file with the number that was held", status);
	return FSSH_B_OK;
}


static fssh_status_t
command_number(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	alarm(kTimeout);
	const std::string folder = argv[1];
	fssh_status_t status = FSSH_B_OK;
	for (const char* kind : { "file", "link", "folder" }) {
		for (const char* call : { "publish", "cache", "done" }) {
			if (kind != std::string("file") && call == std::string("cache"))
				continue;
			for (bool fails : { false, true }) {
				if (reuse_number(folder, kind, call, fails) != FSSH_B_OK)
					status = FSSH_B_ERROR;
			}
		}
	}

	// Where the vnode is there, and nothing in it yet.
	for (const char* kind : { "file", "folder", "parent" }) {
		if (reuse_number(folder, kind, "published", false) != FSSH_B_OK)
			status = FSSH_B_ERROR;
	}
	if (reuse_number(folder, "parent", "done", true) != FSSH_B_OK)
		status = FSSH_B_ERROR;

	// The VFS says this of a vnode that is just being removed.
	const std::string path = folder + "/busy";
	fssh_ino_t node;
	if (make(path, "file") != FSSH_B_OK)
		return fail(path);
	sMeanwhile = [] {};
	sCallFails = true;
	sCall = "busy";
	sIsMaker = true;
	const fssh_status_t busy = node_of(path, node);
	sIsMaker = false;
	sCall = "";
	if (busy != FSSH_B_ENTRY_NOT_FOUND)
		status = fail("a file that is being removed", busy);
	alarm(0);
	return status;
}


static fssh_status_t
command_label(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(-1, "/myfs", false, &stat,
		sizeof(stat));
	if (status != FSSH_B_OK)
		return fail("/myfs", status);
	const fssh_dev_t device = stat.fssh_st_dev;

	// A thread that waits for a lock forever ends the program.
	alarm(kTimeout);
	std::future<fssh_status_t> named;
	gBeforeBlockChange = [&] {
		if (!sIsMaker || named.valid())
			return;
		named = std::async(std::launch::async, [device] {
			struct fssh_fs_info info;
			memset(&info, 0, sizeof(info));
			strcpy(info.volume_name, "New name");
			return FSShell::_kern_write_fs_info(device, &info,
				FSSH_FS_WRITE_FSINFO_NAME);
		});
		named.wait_for(std::chrono::milliseconds(200));
	};
	sIsMaker = true;
	status = make(argv[1], "file");
	sIsMaker = false;
	gBeforeBlockChange = nullptr;
	if (status != FSSH_B_OK || !named.valid())
		status = fail("making a file", status);
	if (named.valid()) {
		const fssh_status_t nameStatus = named.get();
		if (nameStatus != FSSH_B_OK)
			status = fail("the name of the volume", nameStatus);
	}
	struct fssh_fs_info info;
	if (FSShell::_kern_read_fs_info(device, &info) != FSSH_B_OK
		|| strcmp(info.volume_name, "New name") != 0)
		status = fail("the volume has another name");
	alarm(0);
	return status;
}


static fssh_status_t
command_lookup(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	alarm(kTimeout);
	fssh_status_t status = FSSH_B_OK;
	for (const char* kind : { "file", "link", "folder" }) {
		for (const char* call : { "after", "get" }) {
			if (remove_meanwhile(argv[1], kind, call) != FSSH_B_OK)
				status = FSSH_B_ERROR;
		}
		for (const char* call : { "publish", "cache", "done" }) {
			if (kind != std::string("file") && call == std::string("cache"))
				continue;
			for (bool fails : { true, false }) {
				if (look_while_made(argv[1], kind, call, fails) != FSSH_B_OK
					|| check_names(argv[1]) != FSSH_B_OK)
					status = FSSH_B_ERROR;
			}
		}
	}
	alarm(0);
	return status;
}


/*!	Reads \a before names of a folder, one at a time. Then every second name goes
	away and other ones come, and the listing goes on. It has to give each name
	that stays once (#6130).
*/
static fssh_status_t
list_while_changed(const std::string& folder, int before)
{
	static const int kCount = 40;
	auto make = [&folder](const std::string& name) {
		int fd = open_file(folder + "/" + name, FSSH_O_RDWR | FSSH_O_CREAT
			| FSSH_O_EXCL);
		return fd < 0 ? fd : FSShell::_kern_close(fd);
	};
	auto name_of = [](int index) {
		return "name" + std::to_string(100 + index);
	};

	fssh_status_t status = FSShell::_kern_create_dir(-1, folder.c_str(), 0755);
	for (int i = 0; i < kCount && status >= 0; i++)
		status = make(name_of(i));
	if (status < 0)
		return fail("making " + folder, status);

	int fd = FSShell::_kern_open_dir(-1, folder.c_str());
	if (fd < 0)
		return fail("opening " + folder, fd);
	std::map<std::string, int> seen;
	alignas(struct fssh_dirent) char buffer[sizeof(struct fssh_dirent)
		+ FSSH_B_FILE_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)buffer;
	fssh_ssize_t count = 1;
	for (int i = 0; count > 0; i++) {
		if (i == before) {
			for (int j = 1; j < kCount && status >= 0; j += 2) {
				status = FSShell::_kern_unlink(-1,
					(folder + "/" + name_of(j)).c_str());
				if (status >= 0 && j % 4 == 1)
					status = make(std::string(1, char('A' + j / 4)));
			}
		}
		count = FSShell::_kern_read_dir(fd, entry, sizeof(buffer), 1);
		if (count > 0)
			seen[entry->d_name]++;
	}
	FSShell::_kern_close(fd);
	const std::string what = "listing a folder that changes after "
		+ std::to_string(before) + " names";
	if (status < 0)
		return fail(what + ": the change", status);
	if (count < 0)
		return fail(what, count);
	for (int i = 0; i < kCount; i += 2) {
		if (seen[name_of(i)] != 1) {
			return fail(what + ": " + name_of(i) + " came "
				+ std::to_string(seen[name_of(i)]) + " times");
		}
	}
	return FSSH_B_OK;
}


static fssh_status_t
command_names(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	static const int kNameRounds = 400;
	const std::string folder = argv[1];
	alarm(kTimeout);

	for (int before = 0; before <= 42; before++) {
		fssh_status_t status = list_while_changed(folder + "/list"
			+ std::to_string(before), before);
		if (status != FSSH_B_OK)
			return status;
	}

	std::atomic<int> failed(0), makers(2);
	auto check = [&failed](const std::string& what, fssh_status_t status) {
		if (status < 0 && failed++ < 3)
			fail(what, status);
	};
	std::vector<std::thread> threads;
	for (const char* letter : { "a", "b" }) {
		threads.emplace_back([&, letter] {
			for (int round = 0; round < kNameRounds; round++) {
				const std::string path = folder + "/" + letter
					+ std::to_string(round % 5);
				const std::string other = path + "-new";
				int fd = open_file(path, FSSH_O_RDWR | FSSH_O_CREAT
					| FSSH_O_EXCL);
				check("making " + path, fd);
				if (fd >= 0)
					FSShell::_kern_close(fd);
				check("renaming " + path, FSShell::_kern_rename(-1,
					path.c_str(), -1, other.c_str()));
				check("removing " + other, FSShell::_kern_unlink(-1,
					other.c_str()));
			}
			makers--;
		});
		threads.emplace_back([&, letter] {
			for (int round = 0; makers > 0; round++) {
				const std::string name = letter + std::to_string(round % 5)
					+ (round % 2 == 0 ? "-new" : "");
				fssh_ino_t node;
				fssh_status_t status = node_of(folder + "/" + name, node);
				if (status != FSSH_B_ENTRY_NOT_FOUND)
					check("looking for " + name, status);
				if (round % 7 == 0) {
					status = list_folder(folder, name);
					if (status != FSSH_B_ENTRY_NOT_FOUND)
						check("listing " + folder, status);
				}
			}
		});
	}
	for (std::thread& thread : threads)
		thread.join();
	alarm(0);
	return failed > 0 ? FSSH_B_ERROR : check_names(folder);
}


static fssh_status_t
command_group(int argc, const char* const* argv)
{
	if (argc < 2)
		return FSSH_B_BAD_VALUE;
	static const int kCount = 60;
	const std::string folder = argv[1];
	if (argc > 2) {
		for (int i = 0; i < kCount; i++) {
			int fd = open_file(file_path(folder, i),
				FSSH_O_RDWR | FSSH_O_CREAT);
			if (fd < 0)
				return fail("making a file", fd);
			FSShell::_kern_close(fd);
		}
		return FSSH_B_OK;
	}

	alarm(kTimeout);
	std::vector<std::future<fssh_status_t> > found;
	gBeforeBlockChange = [&] {
		const std::string path = file_path(folder, found.size() + 1);
		if (!sIsMaker || (int)found.size() + 1 >= kCount)
			return;
		found.push_back(std::async(std::launch::async, [path] {
			fssh_ino_t node;
			return node_of(path, node);
		}));
		// While the folder is locked, it has to wait for that.
		found.back().wait_for(std::chrono::milliseconds(100));
	};
	sIsMaker = true;
	fssh_status_t status = FSShell::_kern_unlink(-1,
		file_path(folder, 0).c_str());
	sIsMaker = false;
	gBeforeBlockChange = nullptr;
	if (status != FSSH_B_OK || found.empty())
		status = fail("removing a file", status);
	for (auto& result : found) {
		fssh_status_t look = result.get();
		if (look != FSSH_B_OK)
			status = fail("another file meanwhile", look);
	}
	alarm(0);
	return status;
}


static fssh_status_t
command_stop(int argc, const char* const* argv)
{
	fflush(stdout);
	_exit(0);
}


static struct RegisterCommands {
	RegisterCommands()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_mix, "r5mix", "write and cut files during sync()",
			command_leaf, "r5leaf", "use freed extent blocks for data",
			command_check, "r5check", "check the files of r5mix and r5leaf",
			command_write, "r5write", "write one block",
			command_read, "r5read", "check that block",
			command_fsync, "r5fsync", "fsync() a file",
			command_times, "r5times", "check the change time",
			command_fdatasync, "r5fdatasync", "write a block and fdatasync()",
			command_flush, "r5flush", "the order of writes and flushes",
			command_full, "r5full", "fill the volume",
			command_edge, "r5edge", "sizes around an indirect block",
			command_blocks, "r5blocks", "count indirect blocks",
			command_append, "r5append", "append with two threads",
			command_holes, "r5holes", "files with holes",
			command_far, "r5far", "a hole of 4 GB",
			command_extend, "r5extend", "add blocks to a file",
			command_logfail, "r5logfail", "an error while the log is written",
			command_flushfail, "r5flushfail", "the drive cannot flush its cache",
			command_badblock, "r5badblock", "a block that cannot be written",
			command_split, "r5split", "stop between two parts of a change",
			command_lookup, "r5lookup", "look for what is just being made",
			command_number, "r5number", "use the number of a removed file",
			command_never, "r5never", "fail with a node that was never used",
			command_label, "r5label", "name the volume during a write",
			command_names, "r5names", "look for names that come and go",
			command_group, "r5group", "free a node, and read others",
			command_stop, "r5stop", "end without an unmount",
			NULL);
	}
} sRegisterCommands;
