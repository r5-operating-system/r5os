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

}


static const int kThreads = 3;
static const int kFiles = 9;
static const int kRounds = 12;
static const size_t kBlockSize = 4096;
static const size_t kWriteSize = 65536;
static const size_t kMixSize = 1024 * 1024 + 777;
static const size_t kPieces = 24;
static const int kLeafFiles = 9;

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
			command_stop, "r5stop", "end without an unmount",
			NULL);
	}
} sRegisterCommands;
