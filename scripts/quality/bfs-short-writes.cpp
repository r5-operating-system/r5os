/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Writes that stop early, for the BFS test of host-tests.py.

	In R5 the file cache writes less than it was asked to when a signal arrives
	or when a part of the program's buffer cannot be read. The file cache of
	bfs_shell never does, so the linker sends BFS's calls to it through the
	function here (--wrap), and four more commands of bfs_shell use it:

		r5write <file> <attribute> <letter> <pos> <length> <how> <bytes>
		r5size <file> <size> <how> <bytes>
		r5rename <file> <new name> <how> <bytes>
		r5read <file> <attribute> <host file>

	The data is <letter>. An attribute "-" is the file itself, and "-cut" is the
	file, which is cut to nothing when it is opened. "-cut:name" and "-new:name"
	do that with an attribute, by opening and by creating it. "R5:typed" is a
	string, the others have no type. <how> is one of:

		all		nothing stops
		short	the data stops after <bytes>, and that is not an error
		error	the data stops after <bytes> with an error
		gap		the zeros in front of the data stop after <bytes> with an error

	r5write prints what the call returned. An error is also the status of the
	command.
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fcntl.h"
#include "fssh_fs_cache.h"
#include "fssh_fs_interface.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "fssh_string.h"
#include "fssh_type_constants.h"

#include "fssh.h"
#include "syscalls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>


fssh_status_t held_file_cache_write(void* cacheRef, fssh_off_t offset,
	const void* buffer, fssh_size_t* _size);
	// bfs-held-contents.cpp: the file cache of bfs_shell, or that one


static std::string sHow = "all";
static fssh_size_t sBytesLeft;


extern "C" fssh_status_t
__wrap_fssh_file_cache_write(void* cacheRef, fssh_off_t offset,
	const void* buffer, fssh_size_t* _size)
{
	// No buffer means zeros. The file cache of bfs_shell does not know that.
	std::vector<char> zeros;
	const bool isGap = buffer == NULL;
	if (isGap) {
		zeros.resize(*_size);
		buffer = zeros.data();
	}

	if (sHow == "all" || isGap != (sHow == "gap") || *_size <= sBytesLeft) {
		if (sHow != "all" && isGap == (sHow == "gap"))
			sBytesLeft -= *_size;
		return held_file_cache_write(cacheRef, offset, buffer, _size);
	}

	fssh_size_t written = sBytesLeft;
	sBytesLeft = 0;
	if (written > 0) {
		fssh_status_t status = held_file_cache_write(cacheRef, offset,
			buffer, &written);
		if (status != FSSH_B_OK)
			return status;
	}
	if (sHow != "short") {
		// like the file cache of the kernel, which leaves *_size alone then
		return FSSH_B_INTERRUPTED;
	}
	*_size = written;
	return FSSH_B_OK;
}


static int
open_stream(const char* path, const char* attribute, int openMode)
{
	if (strcmp(attribute, "-cut") == 0) {
		openMode |= FSSH_O_TRUNC;
		attribute = "-";
	}
	const bool cut = strncmp(attribute, "-cut:", 5) == 0;
	const bool isNew = strncmp(attribute, "-new:", 5) == 0;
	if (cut || isNew) {
		// (the file is there, and making it would be a transaction)
		openMode &= ~FSSH_O_CREAT;
	}
	int fd = FSShell::_kern_open(-1, path, openMode, 0644);
	if (fd < 0 || strcmp(attribute, "-") == 0)
		return fd;

	int attributeFD = -1;
	if (cut) {
		attributeFD = FSShell::_kern_open_attr(fd, attribute + 5,
			openMode | FSSH_O_TRUNC);
	} else if (isNew) {
		attributeFD = FSShell::_kern_create_attr(fd, attribute + 5,
			FSSH_B_RAW_TYPE, openMode | FSSH_O_TRUNC);
	} else if ((openMode & FSSH_O_CREAT) != 0) {
		attributeFD = FSShell::_kern_open_attr(fd, attribute,
			openMode & ~FSSH_O_CREAT);
		if (attributeFD < 0) {
			attributeFD = FSShell::_kern_create_attr(fd, attribute,
				strcmp(attribute, "R5:typed") == 0
					? FSSH_B_STRING_TYPE : FSSH_B_RAW_TYPE, openMode);
		}
	} else
		attributeFD = FSShell::_kern_open_attr(fd, attribute, openMode);
	FSShell::_kern_close(fd);
	return attributeFD;
}


static fssh_status_t
command_write(int argc, const char* const* argv)
{
	if (argc != 8)
		return FSSH_B_BAD_VALUE;

	int fd = open_stream(argv[1], argv[2], FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fd;

	const size_t size = atoll(argv[5]);
	std::vector<char> data(size + 1, argv[3][0]);
		// (also an address for nothing)
	sHow = argv[6];
	sBytesLeft = atoll(argv[7]);
	fssh_ssize_t written = FSShell::_kern_write(fd, atoll(argv[4]),
		data.data(), size);
	sHow = "all";
	printf("r5write returned %lld\n", (long long)written);
	fssh_status_t status = FSShell::_kern_close(fd);
	return written < 0 ? (fssh_status_t)written : status;
}


static fssh_status_t
command_size(int argc, const char* const* argv)
{
	if (argc != 5)
		return FSSH_B_BAD_VALUE;

	int fd = open_stream(argv[1], "-", FSSH_O_RDWR);
	if (fd < 0)
		return fd;

	struct fssh_stat stat;
	memset(&stat, 0, sizeof(stat));
	stat.fssh_st_size = atoll(argv[2]);
	sHow = argv[3];
	sBytesLeft = atoll(argv[4]);
	fssh_status_t status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
		sizeof(stat), FSSH_B_STAT_SIZE);
	sHow = "all";
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
command_rename(int argc, const char* const* argv)
{
	if (argc != 5)
		return FSSH_B_BAD_VALUE;

	sHow = argv[3];
	sBytesLeft = atoll(argv[4]);
	fssh_status_t status = FSShell::_kern_rename(-1, argv[1], -1, argv[2]);
	sHow = "all";
	return status;
}


static fssh_status_t
command_read(int argc, const char* const* argv)
{
	if (argc != 4)
		return FSSH_B_BAD_VALUE;

	int fd = open_stream(argv[1], argv[2], FSSH_O_RDONLY);
	if (fd < 0)
		return fd;

	FILE* file = fopen(argv[3], "wb");
	fssh_ssize_t bytes = file != NULL ? 0 : FSSH_B_ERROR;
	std::vector<char> data(65536);
	fssh_off_t pos = 0;
	while (file != NULL && (bytes = FSShell::_kern_read(fd, pos, data.data(),
			data.size())) > 0) {
		fwrite(data.data(), 1, bytes, file);
		pos += bytes;
	}
	if (file != NULL)
		fclose(file);
	FSShell::_kern_close(fd);
	return bytes;
}


/*!	A file is open twice, for writing and for reading, when the volume fails.
	Only the first may say so when it is closed.
*/
static fssh_status_t
command_close(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;

	int writer = open_stream(argv[1], "-", FSSH_O_RDWR | FSSH_O_CREAT);
	int reader = open_stream(argv[1], "-", FSSH_O_RDONLY);
	if (writer < 0 || reader < 0)
		return FSSH_B_ERROR;

	fssh_size_t written = 1;
	fssh_status_t status = FSShell::_kern_write(writer, 0, "x", written);
	fssh_status_t synced = status < 0 ? status : FSShell::_kern_sync();
	fssh_status_t readerClosed = FSShell::_kern_close(reader);
	fssh_status_t writerClosed = FSShell::_kern_close(writer);
	printf("r5close: sync: %s, reader: %s, writer: %s\n",
		synced == FSSH_B_OK ? "ok" : "error",
		readerClosed == FSSH_B_OK ? "ok" : "error",
		writerClosed == FSSH_B_OK ? "ok" : "error");
	return FSSH_B_OK;
}


static struct RegisterCommands {
	RegisterCommands()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_write, "r5write", "write, and stop early",
			command_size, "r5size", "set the size, and stop early",
			command_rename, "r5rename", "rename, and stop early",
			command_read, "r5read", "copy a file or an attribute out",
			command_close, "r5close", "close a file, and show the errors",
			NULL);
	}
} sRegisterCommands;
