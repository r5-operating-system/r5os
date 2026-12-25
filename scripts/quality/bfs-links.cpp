/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Writing to a symbolic link itself, for the BFS test of host-tests.py.

	A program can open a link with O_NOTRAVERSE, also for writing: its attributes
	need that. But nobody may change its target. BFS has a short target in the
	inode, where a file has its data stream.

		r5link <how> <link> <length>

	<length> is the length of the target, or of the attribute. <how> is one of:

		make	makes the link
		check	reads the target
		open	open(O_TRUNC)
		write	write()
		size	ftruncate()
		sizepath	the same by the path of the link
		attribute	cuts an attribute of the link, and writes <length> bytes to
			it: that has to work

	These get past the checks of the VFS, for those of BFS itself:

		create	open(O_CREAT | O_TRUNC), which the shell gives to BFS as it is
		hook	open(), and BFS gets O_TRUNC as well
		resize	open(), and then Inode::SetFileSize()
*/


// (first: the names of the shell's API are macros in the other headers)
#include "fssh.h"

#include "Inode.h"
#include "Journal.h"
#include "Volume.h"

#include "syscalls.h"

// a member of fs_vnode_ops here
#undef open


extern fs_vnode_ops gBFSVnodeOps;

static bool sResize;
static status_t (*sOpen)(fs_volume* volume, fs_vnode* node, int openMode,
	void** _cookie);


static status_t
changed_open(fs_volume* _volume, fs_vnode* node, int openMode, void** _cookie)
{
	if (!sResize)
		return sOpen(_volume, node, openMode | O_TRUNC, _cookie);

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)node->private_node;
	Transaction transaction(volume, inode->BlockNumber());
	inode->WriteLockInTransaction(transaction);
	status_t status = inode->SetFileSize(transaction, 0);
	if (status == B_OK)
		status = transaction.Done();
	return status != B_OK ? status : sOpen(_volume, node, openMode, _cookie);
}


static status_t
write_attribute(const char* path, const char* data, size_t length)
{
	int fd = FSShell::_kern_open(-1, path, O_RDWR | O_NOTRAVERSE, 0);
	if (fd < 0)
		return fd;
	int attribute = FSShell::_kern_create_attr(fd, "R5:data", B_RAW_TYPE,
		O_WRONLY | O_TRUNC);
	FSShell::_kern_close(fd);
	if (attribute < 0)
		return attribute;

	ssize_t written = 0;
	if (length > 0)
		written = FSShell::_kern_write(attribute, 0, data, length);
	struct stat stat;
	status_t status = FSShell::_kern_read_stat(attribute, NULL, false, &stat,
		sizeof(stat));
	FSShell::_kern_close(attribute);
	if (written < 0 || status != B_OK)
		return written < 0 ? written : status;
	return stat.st_size == (off_t)length ? B_OK : B_BAD_DATA;
}


static status_t
command_link(int argc, const char* const* argv)
{
	char target[4096];
	const size_t length = argc == 4 ? strtoul(argv[3], NULL, 0) : sizeof(target);
	if (length >= sizeof(target))
		return B_BAD_VALUE;

	const char* how = argv[1];
	const char* path = argv[2];
	// The smallest numbers that text can be: the most likely to look right.
	memset(target, 1, length);
	for (size_t i = 50; i < length; i += 100)
		target[i] = '/';
	target[length] = '\0';

	if (strcmp(how, "make") == 0)
		return FSShell::_kern_create_symlink(-1, path, target, 0777);
	if (strcmp(how, "check") == 0) {
		char buffer[1024];
		size_t bytes = sizeof(buffer);
		status_t status = FSShell::_kern_read_link(-1, path, buffer, &bytes);
		if (status != B_OK)
			return status;
		return bytes == length && memcmp(buffer, target, length) == 0
			? B_OK : B_BAD_DATA;
	}
	if (strcmp(how, "attribute") == 0)
		return write_attribute(path, target, length);

	struct stat stat;
	memset(&stat, 0, sizeof(stat));
	if (strcmp(how, "sizepath") == 0) {
		return FSShell::_kern_write_stat(-1, path, false, &stat, sizeof(stat),
			B_STAT_SIZE);
	}

	int openMode = O_RDWR | O_NOTRAVERSE;
	if (strcmp(how, "open") == 0)
		openMode |= O_TRUNC;
	else if (strcmp(how, "create") == 0)
		openMode |= O_CREAT | O_TRUNC;

	sResize = strcmp(how, "resize") == 0;
	const bool change = sResize || strcmp(how, "hook") == 0;
	if (change) {
		sOpen = gBFSVnodeOps.open;
		gBFSVnodeOps.open = &changed_open;
	}
	int fd = FSShell::_kern_open(-1, path, openMode, 0644);
	if (change)
		gBFSVnodeOps.open = sOpen;
	if (fd < 0)
		return fd;

	status_t status = B_OK;
	if (strcmp(how, "write") == 0) {
		ssize_t written = FSShell::_kern_write(fd, 0, "new", 3);
		status = written < 0 ? written : B_OK;
	} else if (strcmp(how, "size") == 0) {
		status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
			sizeof(stat), B_STAT_SIZE);
	}
	FSShell::_kern_close(fd);
	return status;
}


static struct RegisterLinkCommand {
	RegisterLinkCommand()
	{
		FSShell::CommandManager::Default()->AddCommand(command_link, "r5link",
			"write to a symbolic link itself");
	}
} sRegisterLinkCommand;
