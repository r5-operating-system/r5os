/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Changes that stop inside BFS, for the BFS test of host-tests.py.

		r5fail insert <count> [<skip>]
			<skip> numbers go into an index, and the next <count> are refused with
			B_NO_MEMORY, after the old number was removed; "insert32" does that
			with numbers of 32 bits, the others with those of 64 bits
		r5fail start <skip>
		r5fail done <skip>
			<skip> transactions start (or end) as usual, the next one fails
		r5fail attribute <skip>
			<skip> times the first bytes of an attribute can be read, then not
		r5fail name <skip>
			<skip> times the name of a node can be read, then not
		r5fail refused <count>
			fails when another number of inserts was refused since "insert"
		r5fail told <count>
			fails when the live queries heard another number of changes since the
			last time
		r5fail query <query>
			a program asks for the first file of a query, and closes it
		r5rmattr <file> <attribute>
		r5rmindex <name>
		r5fail left
			fails when an r5fail before it was not used up, and forgets it

	The linker puts __wrap_...() in the place of the call (--wrap).
*/


#include "compatibility.h"

#include "fssh_dirent.h"
#include "fssh_errno.h"
#include "fssh_fcntl.h"
#include "fssh_stat.h"

#include "fssh.h"
#include "syscalls.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static int sFailInserts = 0;
static uint16_t sFailKeyLength = sizeof(int64_t);
static int sSkipInserts = 0;
static int sRefusedInserts = 0;
static int sFailStart = -1;
static int sFailDone = -1;
static int sFailAttribute = -1;
static int sFailName = -1;
static int sTold = 0;


// BPlusTree::Insert(Transaction&, const uint8*, uint16, off_t)
extern "C" fssh_status_t __real__ZN9BPlusTree6InsertER11TransactionPKhtl(
	void* tree, void* transaction, const uint8_t* key, uint16_t keyLength,
	long value);


extern "C" fssh_status_t
__wrap__ZN9BPlusTree6InsertER11TransactionPKhtl(void* tree, void* transaction,
	const uint8_t* key, uint16_t keyLength, long value)
{
	if (sFailInserts > 0 && keyLength == sFailKeyLength) {
		if (sSkipInserts > 0)
			sSkipInserts--;
		else {
			sFailInserts--;
			sRefusedInserts++;
			return FSSH_B_NO_MEMORY;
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
	if (sFailStart == 0 && !canWait) {
		// BFS only tries it here, and waits for it later: that has to fail, too
		return FSSH_B_NO_MEMORY;
	}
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


// Inode::ReadAttribute(const char*, int32, off_t, uint8*, size_t*)
extern "C" fssh_status_t __real__ZN5Inode13ReadAttributeEPKcilPhPm(
	void* inode, const char* name, int32_t type, long pos, uint8_t* buffer,
	unsigned long* _length);


extern "C" fssh_status_t
__wrap__ZN5Inode13ReadAttributeEPKcilPhPm(void* inode, const char* name,
	int32_t type, long pos, uint8_t* buffer, unsigned long* _length)
{
	// (checkfs reads one byte to see if there is an attribute)
	if (*_length > 1 && sFailAttribute >= 0 && sFailAttribute-- == 0)
		return FSSH_B_IO_ERROR;
	return __real__ZN5Inode13ReadAttributeEPKcilPhPm(inode, name, type, pos,
		buffer, _length);
}


// Inode::GetName(char*, size_t) const
extern "C" fssh_status_t __real__ZNK5Inode7GetNameEPcm(const void* inode,
	char* buffer, unsigned long size);


extern "C" fssh_status_t
__wrap__ZNK5Inode7GetNameEPcm(const void* inode, char* buffer,
	unsigned long size)
{
	if (sFailName >= 0 && sFailName-- == 0)
		return FSSH_B_IO_ERROR;
	return __real__ZNK5Inode7GetNameEPcm(inode, buffer, size);
}


// Volume::UpdateLiveQueries(Inode*, const char*, int32, const uint8*, size_t,
//	const uint8*, size_t)
extern "C" void __real__ZN6Volume17UpdateLiveQueriesEP5InodePKciPKhmS5_m(
	void* volume, void* inode, const char* attribute, int32_t type,
	const uint8_t* oldKey, unsigned long oldLength, const uint8_t* newKey,
	unsigned long newLength);


extern "C" void
__wrap__ZN6Volume17UpdateLiveQueriesEP5InodePKciPKhmS5_m(void* volume,
	void* inode, const char* attribute, int32_t type, const uint8_t* oldKey,
	unsigned long oldLength, const uint8_t* newKey, unsigned long newLength)
{
	sTold++;
	__real__ZN6Volume17UpdateLiveQueriesEP5InodePKciPKhmS5_m(volume, inode,
		attribute, type, oldKey, oldLength, newKey, newLength);
}


static fssh_status_t
command_remove_attribute(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	int fd = FSShell::_kern_open(-1, argv[1], FSSH_O_RDWR, 0);
	if (fd < 0)
		return fd;
	fssh_status_t status = FSShell::_kern_remove_attr(fd, argv[2]);
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
command_remove_index(int argc, const char* const* argv)
{
	struct fssh_stat stat;
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	fssh_status_t status = FSShell::_kern_read_stat(-1, "/myfs", true, &stat,
		sizeof(stat));
	return status != FSSH_B_OK ? status
		: FSShell::_kern_remove_index(stat.fssh_st_dev, argv[1]);
}


static fssh_status_t
command_fail(int argc, const char* const* argv)
{
	if (argc >= 3 && (strcmp(argv[1], "insert") == 0
			|| strcmp(argv[1], "insert32") == 0)) {
		sFailKeyLength = strcmp(argv[1], "insert") == 0
			? sizeof(int64_t) : sizeof(int32_t);
		sFailInserts = atoi(argv[2]);
		sSkipInserts = argc > 3 ? atoi(argv[3]) : 0;
		sRefusedInserts = 0;
	} else if (argc == 3 && strcmp(argv[1], "start") == 0) {
		sFailStart = atoi(argv[2]);
	} else if (argc == 3 && strcmp(argv[1], "done") == 0) {
		sFailDone = atoi(argv[2]);
	} else if (argc == 3 && strcmp(argv[1], "attribute") == 0) {
		sFailAttribute = atoi(argv[2]);
	} else if (argc == 3 && strcmp(argv[1], "name") == 0) {
		sFailName = atoi(argv[2]);
	} else if (argc == 3 && strcmp(argv[1], "refused") == 0) {
		printf("%d inserts were refused\n", sRefusedInserts);
		return sRefusedInserts == atoi(argv[2]) ? FSSH_B_OK : FSSH_B_ERROR;
	} else if (argc == 3 && strcmp(argv[1], "told") == 0) {
		const int told = sTold;
		sTold = 0;
		printf("the live queries heard %d changes\n", told);
		return told == atoi(argv[2]) ? FSSH_B_OK : FSSH_B_ERROR;
	} else if (argc == 3 && strcmp(argv[1], "query") == 0) {
		struct fssh_stat stat;
		fssh_status_t status = FSShell::_kern_read_stat(-1, "/myfs", false,
			&stat, sizeof(stat));
		if (status != FSSH_B_OK)
			return status;
		int fd = FSShell::_kern_open_query(stat.fssh_st_dev, argv[2],
			strlen(argv[2]), 0, -1, -1);
		if (fd < 0)
			return fd;
		char buffer[sizeof(fssh_dirent)
			+ FSSH_B_FILE_NAME_LENGTH];
		const fssh_ssize_t count = FSShell::_kern_read_dir(fd,
			(fssh_dirent*)buffer, sizeof(buffer), 1);
		status = FSShell::_kern_close(fd);
		return count == 1 ? status : FSSH_B_ENTRY_NOT_FOUND;
	} else if (argc == 2 && strcmp(argv[1], "left") == 0) {
		const bool left = sFailInserts > 0 || sFailStart >= 0 || sFailDone >= 0
			|| sFailAttribute >= 0 || sFailName >= 0;
		sFailInserts = 0;
		sFailStart = sFailDone = sFailAttribute = sFailName = -1;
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
			command_remove_attribute, "r5rmattr", "remove an attribute",
			command_remove_index, "r5rmindex", "remove an index",
			NULL);
	}
} sRegisterStopCommands;
