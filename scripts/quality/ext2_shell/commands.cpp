/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


// Extra commands of the ext2 host test: the plain system calls. The shell's own
// mv moves into an existing directory, and its rm looks before it removes.


#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <vector>

#include "fssh.h"
#include "fssh_errors.h"
#include "fssh_fcntl.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "syscalls.h"


extern "C" fssh_status_t __real_fssh_file_cache_write(void* cacheRef,
	fssh_off_t offset, const void* buffer, fssh_size_t* _size);

/*!	No buffer means zeros. The file cache of the shell does not know that. */
extern "C" fssh_status_t
__wrap_fssh_file_cache_write(void* cacheRef, fssh_off_t offset,
	const void* buffer, fssh_size_t* _size)
{
	if (buffer != NULL)
		return __real_fssh_file_cache_write(cacheRef, offset, buffer, _size);

	const std::vector<char> zeros(1024 * 1024);
	const fssh_size_t size = *_size;
	*_size = 0;
	while (*_size < size) {
		fssh_size_t bytes = std::min(size - *_size,
			(fssh_size_t)zeros.size());
		fssh_status_t status = __real_fssh_file_cache_write(cacheRef,
			offset + *_size, zeros.data(), &bytes);
		if (status != FSSH_B_OK)
			return status;
		if (bytes == 0)
			break;
		*_size += bytes;
	}
	return FSSH_B_OK;
}


namespace FSShell {


static fssh_status_t
command_rename(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	return _kern_rename(-1, argv[1], -1, argv[2]);
}


static fssh_status_t
command_rmdir(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	return _kern_remove_dir(-1, argv[1]);
}


static fssh_status_t
command_truncate(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	struct fssh_stat stat = {};
	stat.fssh_st_size = strtoll(argv[2], NULL, 10);
	return _kern_write_stat(-1, argv[1], false, &stat, sizeof(stat),
		FSSH_B_STAT_SIZE);
}


/*!	Reads a part of a file, which must be zeros. */
static fssh_status_t
command_zeros(int argc, const char* const* argv)
{
	if (argc != 4)
		return FSSH_B_BAD_VALUE;
	int fd = _kern_open(-1, argv[1], FSSH_O_RDONLY, 0);
	if (fd < 0)
		return fd;

	const fssh_size_t size = strtoul(argv[3], NULL, 10);
	std::vector<char> buffer(size, 'x');
	fssh_ssize_t bytes = _kern_read(fd, strtoll(argv[2], NULL, 10),
		buffer.data(), size);
	_kern_close(fd);
	if (bytes < 0)
		return bytes;
	for (fssh_size_t i = 0; i < size; i++) {
		if (buffer[i] != 0)
			return FSSH_B_BAD_DATA;
	}
	return FSSH_B_OK;
}


static fssh_status_t
write_all(int fd, fssh_off_t offset, const std::vector<char>& data)
{
	fssh_ssize_t bytes = _kern_write(fd, offset, data.data(), data.size());
	if (bytes < 0)
		return bytes;
	return bytes == (fssh_ssize_t)data.size() ? FSSH_B_OK : FSSH_B_IO_ERROR;
}


/*!	Writes a part of a file that exists, all of it "W". */
static fssh_status_t
command_write(int argc, const char* const* argv)
{
	if (argc != 4)
		return FSSH_B_BAD_VALUE;
	int fd = _kern_open(-1, argv[1], FSSH_O_WRONLY, 0);
	if (fd < 0)
		return fd;

	fssh_status_t status = write_all(fd, strtoll(argv[2], NULL, 10),
		std::vector<char>(strtoul(argv[3], NULL, 10), 'W'));
	_kern_close(fd);
	return status;
}


/*!	Appends COUNT blocks of 1 KB to two files in turn, so that the blocks of each
	are all apart. Every block holds its own number.
*/
static fssh_status_t
command_append_in_turn(int argc, const char* const* argv)
{
	if (argc != 4)
		return FSSH_B_BAD_VALUE;

	int fds[2] = { -1, -1 };
	fssh_status_t status = FSSH_B_OK;
	struct fssh_stat stat = {};
	for (int i = 0; i < 2 && status == FSSH_B_OK; i++) {
		fds[i] = _kern_open(-1, argv[i + 1], FSSH_O_WRONLY | FSSH_O_CREAT,
			0644);
		status = fds[i] < 0 ? fds[i]
			: _kern_read_stat(fds[i], NULL, false, &stat, sizeof(stat));
	}

	const int start = stat.fssh_st_size / 1024;
	const int count = atoi(argv[3]);
	for (int i = start; i < start + count && status == FSSH_B_OK; i++) {
		std::vector<char> block(1025);
		snprintf(block.data(), block.size(), "%01023d\n", i);
		block.pop_back();
		for (int j = 0; j < 2 && status == FSSH_B_OK; j++)
			status = write_all(fds[j], (fssh_off_t)i * 1024, block);
	}

	for (int i = 0; i < 2; i++) {
		if (fds[i] >= 0)
			_kern_close(fds[i]);
	}
	return status;
}


static fssh_status_t
command_unlink(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	return _kern_unlink(-1, argv[1]);
}


void
register_additional_commands()
{
	CommandManager::Default()->AddCommand(command_rename, "rename",
		"rename(2)");
	CommandManager::Default()->AddCommand(command_rmdir, "rmdir",
		"rmdir(2)");
	CommandManager::Default()->AddCommand(command_truncate, "truncate",
		"truncate(2)");
	CommandManager::Default()->AddCommand(command_unlink, "unlink",
		"unlink(2)");
	CommandManager::Default()->AddCommand(command_zeros, "zeros",
		"check that a part of a file is zeros");
	CommandManager::Default()->AddCommand(command_write, "write",
		"write into a file");
	CommandManager::Default()->AddCommand(command_append_in_turn,
		"append_in_turn", "append blocks to two files in turn");
}


}	// namespace FSShell
