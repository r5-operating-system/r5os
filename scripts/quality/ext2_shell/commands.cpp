/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


// Extra commands of the ext2 host test: the plain system calls. The shell's own
// mv moves into an existing directory, and its rm looks before it removes.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "fssh.h"
#include "fssh_dirent.h"
#include "fssh_errors.h"
#include "fssh_fcntl.h"
#include "fssh_fs_interface.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "fssh_uio.h"
#include "syscalls.h"
#include "vfs.h"

// members of fs_vnode_ops here
#undef close
#undef open


extern fssh_fs_vnode_ops gExt2VnodeOps;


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


static std::string sFailing;


/*!	Whether the file system gets an error from \a call (ext2_host.h). */
extern "C" bool
test_fails(const char* call)
{
	return sFailing == call;
}


extern "C" fssh_status_t __real__ZN11Transaction4DoneEb(void* transaction,
	bool success);

/*!	Transaction::Done(), as when the log cannot be written. The destructor then
	aborts the transaction.
*/
extern "C" fssh_status_t
__wrap__ZN11Transaction4DoneEb(void* transaction, bool success)
{
	if (test_fails("Transaction::Done"))
		return FSSH_B_IO_ERROR;
	return __real__ZN11Transaction4DoneEb(transaction, success);
}


namespace FSShell {


/*!	fail CALL: every such call of the file system fails, until another one. */
static fssh_status_t
command_fail(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	sFailing = argv[1];
	return FSSH_B_OK;
}


/*!	Creates an empty file, with a third argument one without a file cache. */
static fssh_status_t
command_create(int argc, const char* const* argv)
{
	if (argc < 2)
		return FSSH_B_BAD_VALUE;
	int fd = _kern_open(-1, argv[1], FSSH_O_WRONLY | FSSH_O_CREAT
		| FSSH_O_EXCL | (argc > 2 ? FSSH_O_NOCACHE : 0), 0644);
	if (fd < 0)
		return fd;
	return _kern_close(fd);
}


static fssh_status_t
command_open_uncached(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	int fd = _kern_open(-1, argv[1], FSSH_O_RDONLY | FSSH_O_NOCACHE, 0);
	return fd < 0 ? fd : _kern_close(fd);
}


/*!	A target with that many characters: link_target() in ext2_volume.py. */
static std::string
link_target(const char* length)
{
	std::string target;
	for (int i = 0; i < atoi(length); i++)
		target += i % 10 == 6 ? '/' : 'a' + i % 23;
	return target;
}


static fssh_status_t
command_symlink(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	return _kern_create_symlink(-1, argv[1], link_target(argv[2]).c_str(),
		0777);
}


/*!	Reads a symlink, which must have the target that "symlink" gave it. */
static fssh_status_t
command_readlink(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	char buffer[FSSH_B_PATH_NAME_LENGTH];
	fssh_size_t size = sizeof(buffer);
	fssh_status_t status = _kern_read_link(-1, argv[1], buffer, &size);
	if (status != FSSH_B_OK)
		return status;
	return std::string(buffer, std::min(size, sizeof(buffer)))
		== link_target(argv[2]) ? FSSH_B_OK : FSSH_B_BAD_DATA;
}


static fssh_status_t (*sOpen)(fssh_fs_volume* volume, fssh_fs_vnode* node,
	int openMode, void** _cookie);


static fssh_status_t
open_truncated(fssh_fs_volume* volume, fssh_fs_vnode* node, int openMode,
	void** _cookie)
{
	return sOpen(volume, node, openMode | FSSH_O_TRUNC, _cookie);
}


static fssh_status_t
open_and_write(fssh_fs_volume* volume, fssh_fs_vnode* node, int openMode,
	void** _cookie)
{
	fssh_status_t status = sOpen(volume, node, openMode, _cookie);
	if (status != FSSH_B_OK)
		return status;
	fssh_size_t length = 3;
	status = gExt2VnodeOps.write(volume, node, *_cookie, 0, "new", &length);
	if (status != FSSH_B_OK) {
		gExt2VnodeOps.close(volume, node, *_cookie);
		gExt2VnodeOps.free_cookie(volume, node, *_cookie);
	}
	return status;
}


/*!	Writes to a symlink itself, which has to fail. The VFS refuses most of it, so
	"ext2-open" and "ext2-write" only ask ext2.
*/
static fssh_status_t
command_change_link(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	const std::string how = argv[1];
	int openMode = FSSH_O_RDWR | FSSH_O_NOTRAVERSE;
	if (how == "open")
		openMode |= FSSH_O_TRUNC;
	else if (how == "create")
		openMode |= FSSH_O_CREAT | FSSH_O_TRUNC;

	sOpen = gExt2VnodeOps.open;
	if (how == "ext2-open")
		gExt2VnodeOps.open = &open_truncated;
	else if (how == "ext2-write")
		gExt2VnodeOps.open = &open_and_write;
	int fd = _kern_open(-1, argv[2], openMode, 0644);
	gExt2VnodeOps.open = sOpen;
	if (fd < 0)
		return fd;

	fssh_status_t status = FSSH_B_OK;
	if (how == "write") {
		fssh_ssize_t written = _kern_write(fd, 0, "new", 3);
		status = written < 0 ? written : FSSH_B_OK;
	} else if (how == "size") {
		struct fssh_stat stat = {};
		status = _kern_write_stat(fd, NULL, false, &stat, sizeof(stat),
			FSSH_B_STAT_SIZE);
	}
	_kern_close(fd);
	return status;
}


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


/*!	Writes the last page of a file, as the page writer of the kernel does: the
	whole page, also what is behind the end of the file. That is a P here.
*/
static fssh_status_t
command_page(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	int fd = _kern_open(-1, argv[1], FSSH_O_RDWR, 0);
	if (fd < 0)
		return fd;

	const fssh_size_t kPageSize = 4096;
	struct fssh_stat stat = {};
	void* node = NULL;
	fssh_status_t status = _kern_read_stat(fd, NULL, false, &stat,
		sizeof(stat));
	if (status == FSSH_B_OK)
		status = vfs_get_vnode_from_fd(fd, true, &node);
	if (status == FSSH_B_OK) {
		std::vector<char> page(kPageSize, 'P');
		const fssh_size_t inPage = stat.fssh_st_size % kPageSize;
		std::fill_n(page.begin(), inPage, 'W');
		fssh_iovec vec = { page.data(), kPageSize };
		fssh_size_t bytes = kPageSize;
		status = vfs_write_pages(node, NULL, stat.fssh_st_size - inPage, &vec,
			1, &bytes);
		vfs_put_vnode(node);
	}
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


/*!	Reads a whole folder. The shell's own ls does not return an error. */
static fssh_status_t
command_list(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	int fd = _kern_open_dir(-1, argv[1]);
	if (fd < 0)
		return fd;

	alignas(struct fssh_dirent) char buffer[1024];
	fssh_ssize_t count;
	do {
		count = _kern_read_dir(fd, (struct fssh_dirent*)buffer, sizeof(buffer),
			1);
	} while (count > 0);
	_kern_close(fd);
	return count;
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
	CommandManager::Default()->AddCommand(command_list, "list",
		"read a folder");
	CommandManager::Default()->AddCommand(command_zeros, "zeros",
		"check that a part of a file is zeros");
	CommandManager::Default()->AddCommand(command_write, "write",
		"write into a file");
	CommandManager::Default()->AddCommand(command_page, "page",
		"write the last page of a file");
	CommandManager::Default()->AddCommand(command_fail, "fail",
		"let a call of the file system fail");
	CommandManager::Default()->AddCommand(command_create, "create",
		"create an empty file");
	CommandManager::Default()->AddCommand(command_open_uncached,
		"open_uncached", "open with O_NOCACHE");
	CommandManager::Default()->AddCommand(command_symlink, "symlink",
		"create a symlink with a target of that length");
	CommandManager::Default()->AddCommand(command_change_link, "change_link",
		"write to a symlink itself");
	CommandManager::Default()->AddCommand(command_readlink, "readlink",
		"check the target of such a symlink");
	CommandManager::Default()->AddCommand(command_append_in_turn,
		"append_in_turn", "append blocks to two files in turn");
}


}	// namespace FSShell
