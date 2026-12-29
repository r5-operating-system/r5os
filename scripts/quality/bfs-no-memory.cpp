/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Transactions that do not start, for the BFS test of host-tests.py.

		r5nomem <skip>
			the first <skip> transactions start, the next one does not: there is
			no memory for it
		r5nomem used
			fails when the r5nomem before it was not used up, and forgets it

	The linker puts __wrap_...() in the place of the call (--wrap).
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fs_cache.h"

#include "fssh.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>


static int sFailStart = -1;


extern "C" int32_t __real_fssh_cache_start_transaction(void* cache);


extern "C" int32_t
__wrap_fssh_cache_start_transaction(void* cache)
{
	if (sFailStart >= 0 && sFailStart-- == 0)
		return FSSH_B_NO_MEMORY;
	return __real_fssh_cache_start_transaction(cache);
}


static fssh_status_t
command_no_memory(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	if (strcmp(argv[1], "used") == 0) {
		const bool left = sFailStart >= 0;
		sFailStart = -1;
		return left ? FSSH_B_ERROR : FSSH_B_OK;
	}
	sFailStart = atoi(argv[1]);
	return FSSH_B_OK;
}


static struct RegisterNoMemoryCommand {
	RegisterNoMemoryCommand()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_no_memory, "r5nomem", "let a transaction not start", NULL);
	}
} sRegisterNoMemoryCommand;
