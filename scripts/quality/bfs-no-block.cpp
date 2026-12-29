/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Blocks that cannot be had, for the BFS test of host-tests.py.

		r5noblock <skip>
			the first <skip> blocks that BFS wants to change are there, the next
			one is not: a read error, or no memory
		r5noblock <skip> memory
			the same, and there is no memory for it
		r5noblock used
			fails when the r5noblock before it was not used up, and forgets it
		r5noread <skip> [<times>] [memory]
			the same for blocks that BFS only reads, so many times in a row
		r5noread at <block> [timeout]
			that block can never be read, until "r5noread used"; "timeout"
			gives the error of a slow USB disk
		r5noread used
			fails when not one read did
		r5rmdir <folder>
			removes one folder, which the shell itself cannot
		r5say <words>
			to find the answers in the log

	The linker puts __wrap_...() in the place of the call (--wrap).
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fs_cache.h"
#include "fssh_string.h"

#include "fssh.h"
#include "syscalls.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static int sFailGet = -1;
static fssh_status_t sGetError = FSSH_B_IO_ERROR;
static int sFailRead = -1;
static int sReadFailures = 0;
static fssh_off_t sBadBlock = -1;
static bool sReadFailed = false;
static fssh_status_t sReadError = FSSH_B_IO_ERROR;


static bool
get_fails()
{
	return sFailGet >= 0 && sFailGet-- == 0;
}


static bool
read_fails(fssh_off_t block = -1)
{
	if (block >= 0 && block == sBadBlock) {
		sReadFailed = true;
		return true;
	}
	if (sFailRead < 0)
		return false;
	if (sFailRead > 0) {
		sFailRead--;
		return false;
	}
	sReadFailed = true;
	if (--sReadFailures <= 0)
		sFailRead = -1;
	return true;
}


extern "C" void* __real_fssh_block_cache_get_writable(void* cache,
	fssh_off_t block, int32_t transaction);
extern "C" fssh_status_t __real_fssh_block_cache_get_writable_etc(void* cache,
	fssh_off_t block, int32_t transaction, void** _block);
extern "C" fssh_status_t __real_fssh_block_cache_make_writable(void* cache,
	fssh_off_t block, int32_t transaction);


extern "C" void*
__wrap_fssh_block_cache_get_writable(void* cache, fssh_off_t block,
	int32_t transaction)
{
	return get_fails() ? NULL
		: __real_fssh_block_cache_get_writable(cache, block, transaction);
}


extern "C" fssh_status_t
__wrap_fssh_block_cache_get_writable_etc(void* cache, fssh_off_t block,
	int32_t transaction, void** _block)
{
	return get_fails() ? sGetError
		: __real_fssh_block_cache_get_writable_etc(cache, block, transaction,
			_block);
}


extern "C" fssh_status_t
__wrap_fssh_block_cache_make_writable(void* cache, fssh_off_t block,
	int32_t transaction)
{
	return get_fails() ? FSSH_B_NO_MEMORY
		: __real_fssh_block_cache_make_writable(cache, block, transaction);
}


extern "C" const void* __real_fssh_block_cache_get(void* cache,
	fssh_off_t block);
extern "C" fssh_status_t __real_fssh_block_cache_get_etc(void* cache,
	fssh_off_t block, const void** _block);


extern "C" const void*
__wrap_fssh_block_cache_get(void* cache, fssh_off_t block)
{
	return read_fails(block) ? NULL : __real_fssh_block_cache_get(cache, block);
}


extern "C" fssh_status_t
__wrap_fssh_block_cache_get_etc(void* cache, fssh_off_t block,
	const void** _block)
{
	return read_fails(block) ? sReadError
		: __real_fssh_block_cache_get_etc(cache, block, _block);
}


// bfs-held-contents.cpp
fssh_status_t held_file_cache_read(void* cache, fssh_off_t offset, void* buffer,
	fssh_size_t* _size);


extern "C" fssh_status_t
__wrap_fssh_file_cache_read(void* cache, fssh_off_t offset, void* buffer,
	fssh_size_t* _size)
{
	return read_fails() ? sReadError
		: held_file_cache_read(cache, offset, buffer, _size);
}


static fssh_status_t
command_say(int argc, const char* const* argv)
{
	for (int i = 1; i < argc; i++)
		printf("%s%s", argv[i], i + 1 < argc ? " " : "\n");
	return FSSH_B_OK;
}


static fssh_status_t
command_rmdir(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	const fssh_status_t status = FSShell::_kern_remove_dir(-1, argv[1]);
	if (status != FSSH_B_OK)
		printf("%s stays: %s\n", argv[1], fssh_strerror(status));
	return status;
}


static fssh_status_t
command_no_read(int argc, const char* const* argv)
{
	if (argc < 2)
		return FSSH_B_BAD_VALUE;
	if (strcmp(argv[1], "used") == 0) {
		sFailRead = -1;
		sBadBlock = -1;
		return sReadFailed ? FSSH_B_OK : FSSH_B_ERROR;
	}
	if (strcmp(argv[1], "at") == 0 && argc >= 3) {
		sReadFailed = false;
		sReadError = argc == 4 && strcmp(argv[3], "timeout") == 0
			? FSSH_B_TIMED_OUT : FSSH_B_IO_ERROR;
		sBadBlock = atoll(argv[2]);
		return FSSH_B_OK;
	}
	const bool memory = strcmp(argv[argc - 1], "memory") == 0;
	sReadFailed = false;
	sFailRead = atoi(argv[1]);
	sReadFailures = argc - memory > 2 ? atoi(argv[2]) : 1;
	sReadError = memory ? FSSH_B_NO_MEMORY : FSSH_B_IO_ERROR;
	return FSSH_B_OK;
}


static fssh_status_t
command_no_block(int argc, const char* const* argv)
{
	if (argc != 2 && (argc != 3 || strcmp(argv[2], "memory") != 0))
		return FSSH_B_BAD_VALUE;
	if (strcmp(argv[1], "used") == 0) {
		const bool left = sFailGet >= 0;
		sFailGet = -1;
		return left ? FSSH_B_ERROR : FSSH_B_OK;
	}
	sFailGet = atoi(argv[1]);
	sGetError = argc == 3 ? FSSH_B_NO_MEMORY : FSSH_B_IO_ERROR;
	return FSSH_B_OK;
}


static struct RegisterNoBlockCommand {
	RegisterNoBlockCommand()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_no_block, "r5noblock", "let a block not be there",
			command_no_read, "r5noread", "let a block not be read",
			command_rmdir, "r5rmdir", "remove one folder",
			command_say, "r5say", "write words in the log", NULL);
	}
} sRegisterNoBlockCommand;
