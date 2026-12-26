/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Changes that stop inside BFS, for the BFS test of host-tests.py.

		r5fail insert <count>
			the next <count> numbers that go into an index are refused with an
			I/O error, after the old number was removed
		r5fail start <skip>
			the first <skip> transactions start, the next one does not: there is
			no memory for it
		r5fail left
			fails when an r5fail before it was not used up, and forgets it

	The linker puts __wrap_...() in the place of the calls (--wrap).
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fs_cache.h"

#include "fssh.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>


static int sFailInserts = 0;
static int sFailStart = -1;


extern "C" int32_t __real_fssh_cache_start_transaction(void* cache);

// BPlusTree::Insert(Transaction&, const uint8*, uint16, off_t)
extern "C" fssh_status_t __real__ZN9BPlusTree6InsertER11TransactionPKhtl(
	void* tree, void* transaction, const uint8_t* key, uint16_t keyLength,
	long value);


static bool
start_fails()
{
	return sFailStart >= 0 && sFailStart-- == 0;
}


extern "C" int32_t
__wrap_fssh_cache_start_transaction(void* cache)
{
	return start_fails()
		? FSSH_B_NO_MEMORY : __real_fssh_cache_start_transaction(cache);
}


extern "C" fssh_status_t
__wrap__ZN9BPlusTree6InsertER11TransactionPKhtl(void* tree, void* transaction,
	const uint8_t* key, uint16_t keyLength, long value)
{
	if (sFailInserts > 0 && keyLength == sizeof(int64_t)) {
		sFailInserts--;
		return FSSH_B_IO_ERROR;
	}
	return __real__ZN9BPlusTree6InsertER11TransactionPKhtl(tree, transaction,
		key, keyLength, value);
}


static fssh_status_t
command_fail(int argc, const char* const* argv)
{
	if (argc == 3 && strcmp(argv[1], "insert") == 0)
		sFailInserts = atoi(argv[2]);
	else if (argc == 3 && strcmp(argv[1], "start") == 0)
		sFailStart = atoi(argv[2]);
	else if (argc == 2 && strcmp(argv[1], "left") == 0) {
		const bool left = sFailInserts > 0 || sFailStart >= 0;
		sFailInserts = 0;
		sFailStart = -1;
		return left ? FSSH_B_ERROR : FSSH_B_OK;
	} else
		return FSSH_B_BAD_VALUE;
	return FSSH_B_OK;
}


static struct RegisterCommands {
	RegisterCommands()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_fail, "r5fail", "let the next change stop inside BFS",
			NULL);
	}
} sRegisterCommands;
