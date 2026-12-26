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
		r5removed <file>
			writes a file and closes it, and the file is removed just before the
			transaction of the close starts: it may not get into an index again

	The linker puts __wrap_...() in the place of the calls (--wrap).
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fcntl.h"
#include "fssh_fs_cache.h"

#include "fssh.h"
#include "syscalls.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>


static int sFailInserts = 0;
static int sFailStart = -1;
static const char* sRemove = NULL;
static int sInserts = 0;


extern "C" int32_t __real_fssh_cache_start_transaction(void* cache);

// BPlusTree::Insert(Transaction&, const uint8*, uint16, off_t)
extern "C" fssh_status_t __real__ZN9BPlusTree6InsertER11TransactionPKhtl(
	void* tree, void* transaction, const uint8_t* key, uint16_t keyLength,
	long value);


// Transaction::Start(Volume*, off_t, bool)
extern "C" fssh_status_t __real__ZN11Transaction5StartEP6Volumelb(
	void* transaction, void* volume, long refBlock, bool canWait);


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
	if (keyLength == sizeof(int64_t))
		sInserts++;
	if (sFailInserts > 0 && keyLength == sizeof(int64_t)) {
		sFailInserts--;
		return FSSH_B_IO_ERROR;
	}
	return __real__ZN9BPlusTree6InsertER11TransactionPKhtl(tree, transaction,
		key, keyLength, value);
}


extern "C" fssh_status_t
__wrap__ZN11Transaction5StartEP6Volumelb(void* transaction, void* volume,
	long refBlock, bool canWait)
{
	if (sRemove != NULL) {
		const char* path = sRemove;
		sRemove = NULL;
		if (FSShell::_kern_unlink(-1, path) != FSSH_B_OK)
			abort();
		sInserts = 0;
	}
	return __real__ZN11Transaction5StartEP6Volumelb(transaction, volume,
		refBlock, canWait);
}


static fssh_status_t
command_removed(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;

	int fd = FSShell::_kern_open(-1, argv[1], FSSH_O_RDWR | FSSH_O_CREAT, 0644);
	if (fd < 0)
		return fd;
	char data[5000];
	memset(data, 'r', sizeof(data));
	fssh_ssize_t written = FSShell::_kern_write(fd, 0, data, sizeof(data));

	sRemove = argv[1];
	fssh_status_t status = FSShell::_kern_close(fd);
	if (written != (fssh_ssize_t)sizeof(data) || sRemove != NULL) {
		// closing it did not start a transaction
		sRemove = NULL;
		return FSSH_B_ERROR;
	}
	return status == FSSH_B_OK && sInserts > 0 ? FSSH_B_ERROR : status;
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
			command_removed, "r5removed", "remove a file while it is closed",
			NULL);
	}
} sRegisterCommands;
