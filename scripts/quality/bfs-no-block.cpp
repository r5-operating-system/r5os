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

	The linker puts __wrap_...() in the place of the call (--wrap).
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fs_cache.h"

#include "fssh.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>


static int sFailGet = -1;
static fssh_status_t sGetError = FSSH_B_IO_ERROR;


static bool
get_fails()
{
	return sFailGet >= 0 && sFailGet-- == 0;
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
			command_no_block, "r5noblock", "let a block not be there", NULL);
	}
} sRegisterNoBlockCommand;
