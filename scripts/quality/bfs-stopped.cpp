/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Changes that stop inside BFS, for the BFS test of host-tests.py.

		r5fail insert <count> [<skip>]
			<skip> numbers go into an index, and the next <count> are refused with
			an I/O error, after the old number was removed
		r5fail start <skip>
		r5fail done <skip>
			<skip> transactions start (or end) as usual, the next one fails
		r5fail refused <count>
			fails when another number of inserts was refused since "insert"
		r5fail left
			fails when an r5fail before it was not used up, and forgets it

	The linker puts __wrap_...() in the place of the call (--wrap).
*/


#include "compatibility.h"

#include "fssh_errno.h"

#include "fssh.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static int sFailInserts = 0;
static int sSkipInserts = 0;
static int sRefusedInserts = 0;
static int sFailStart = -1;
static int sFailDone = -1;


// BPlusTree::Insert(Transaction&, const uint8*, uint16, off_t)
extern "C" fssh_status_t __real__ZN9BPlusTree6InsertER11TransactionPKhtl(
	void* tree, void* transaction, const uint8_t* key, uint16_t keyLength,
	long value);


extern "C" fssh_status_t
__wrap__ZN9BPlusTree6InsertER11TransactionPKhtl(void* tree, void* transaction,
	const uint8_t* key, uint16_t keyLength, long value)
{
	if (sFailInserts > 0 && keyLength == sizeof(int64_t)) {
		if (sSkipInserts > 0)
			sSkipInserts--;
		else {
			sFailInserts--;
			sRefusedInserts++;
			return FSSH_B_IO_ERROR;
		}
	}
	return __real__ZN9BPlusTree6InsertER11TransactionPKhtl(tree, transaction,
		key, keyLength, value);
}


// Transaction::Start(Volume*, off_t, bool)
extern "C" fssh_status_t __real__ZN11Transaction5StartEP6Volumelb(
	void* transaction, void* volume, long refBlock, bool canWait);


extern "C" fssh_status_t
__wrap__ZN11Transaction5StartEP6Volumelb(void* transaction, void* volume,
	long refBlock, bool canWait)
{
	if (sFailStart >= 0 && sFailStart-- == 0)
		return FSSH_B_NO_MEMORY;
	return __real__ZN11Transaction5StartEP6Volumelb(transaction, volume,
		refBlock, canWait);
}


// Journal::Unlock(Transaction*, bool), which Transaction::Done() calls
extern "C" fssh_status_t __real__ZN7Journal6UnlockEP11Transactionb(
	void* journal, void* transaction, bool success);


extern "C" fssh_status_t
__wrap__ZN7Journal6UnlockEP11Transactionb(void* journal, void* transaction,
	bool success)
{
	if (success && sFailDone >= 0 && sFailDone-- == 0)
		return FSSH_B_IO_ERROR;
	return __real__ZN7Journal6UnlockEP11Transactionb(journal, transaction,
		success);
}


static fssh_status_t
command_fail(int argc, const char* const* argv)
{
	if (argc >= 3 && strcmp(argv[1], "insert") == 0) {
		sFailInserts = atoi(argv[2]);
		sSkipInserts = argc > 3 ? atoi(argv[3]) : 0;
		sRefusedInserts = 0;
	} else if (argc == 3 && strcmp(argv[1], "start") == 0) {
		sFailStart = atoi(argv[2]);
	} else if (argc == 3 && strcmp(argv[1], "done") == 0) {
		sFailDone = atoi(argv[2]);
	} else if (argc == 3 && strcmp(argv[1], "refused") == 0) {
		printf("%d inserts were refused\n", sRefusedInserts);
		return sRefusedInserts == atoi(argv[2]) ? FSSH_B_OK : FSSH_B_ERROR;
	} else if (argc == 2 && strcmp(argv[1], "left") == 0) {
		const bool left = sFailInserts > 0 || sFailStart >= 0 || sFailDone >= 0;
		sFailInserts = 0;
		sFailStart = sFailDone = -1;
		return left ? FSSH_B_ERROR : FSSH_B_OK;
	} else
		return FSSH_B_BAD_VALUE;
	return FSSH_B_OK;
}


static struct RegisterStopCommands {
	RegisterStopCommands()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_fail, "r5fail", "let the next change stop inside BFS",
			NULL);
	}
} sRegisterStopCommands;
