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
		r5stop				ends the program without an unmount, as when the power
							goes
*/


#include "compatibility.h"

#include "fssh_fcntl.h"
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
			command_stop, "r5stop", "end without an unmount",
			NULL);
	}
} sRegisterCommands;
