/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Commands of bfs_shell for bfs_log.py, which looks at what BFS leaves on the
	disk when the computer stops at any write.

		r5fsync <file or folder>		fsync()
		r5fdatasync <file>				fdatasync()
		r5batch <folder> <name> <count> [<first>]	makes the files <name><first>
										(or 0) up to <count> in one transaction
		r5chmods <folder> <name> <count> [<mode>]	gives them other permissions
										(or 0400), in one transaction
		r5growchmods <folder> <name> <count> <file> <size>	gives a file of the
										folder that size first, in the same
										transaction, and then writes x in it
		r5panic <folder>				the volume is found to be damaged
		r5fill <file>					makes it longer until the volume is full
*/


// (first: the names of the shell's API are macros in the other headers)
#include "fssh.h"

#include "BPlusTree.h"
#include "Inode.h"
#include "Journal.h"
#include "Volume.h"

#include "syscalls.h"

// a member of fs_vnode_ops here
#undef open_dir


namespace FSShell {
	// not in syscalls.h
	status_t	_kern_fsync(int fd);
	status_t	_kern_fdatasync(int fd);
}

extern fs_vnode_ops gBFSVnodeOps;

static const char* sName;
static int sFirst;
static int sCount;
static int sMode;
static const char* sGrow;
static off_t sGrowSize;
static status_t (*sOpenDir)(fs_volume* volume, fs_vnode* node, void** _cookie);


static status_t
command_fsync(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;

	int fd = FSShell::_kern_open(-1, argv[1], O_RDONLY, 0);
	if (fd < 0)
		return fd;
	status_t status = strcmp(argv[0], "r5fdatasync") == 0
		? FSShell::_kern_fdatasync(fd) : FSShell::_kern_fsync(fd);
	FSShell::_kern_close(fd);
	return status;
}


static status_t
change_files(fs_volume* _volume, fs_vnode* node, void** _cookie)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* folder = (Inode*)node->private_node;

	Transaction transaction(volume, folder->BlockNumber());
	Vnode grownNode;
	Inode* grown = NULL;
	if (sGrow != NULL) {
		ino_t id;
		status_t status = folder->Tree()->Find((uint8*)sGrow,
			(uint16)strlen(sGrow), &id);
		if (status != B_OK)
			return status;

		grownNode.SetTo(volume, id);
		status = grownNode.Get(&grown);
		if (status != B_OK)
			return status;
		grown->WriteLockInTransaction(transaction);
		status = grown->SetFileSize(transaction, sGrowSize);
		if (status == B_OK)
			status = grown->WriteBack(transaction);
		if (status != B_OK)
			return status;
	}
	for (int i = 0; i < sCount; i++) {
		char name[B_FILE_NAME_LENGTH];
		snprintf(name, sizeof(name), "%s%d", sName, i);
		ino_t id;
		status_t status = folder->Tree()->Find((uint8*)name,
			(uint16)strlen(name), &id);
		if (status != B_OK)
			return status;

		Vnode vnode(volume, id);
		Inode* inode;
		status = vnode.Get(&inode);
		if (status != B_OK)
			return status;
		inode->WriteLockInTransaction(transaction);
		inode->Node().mode = HOST_ENDIAN_TO_BFS_INT32(S_FILE | sMode);
		status = inode->WriteBack(transaction);
		if (status != B_OK)
			return status;
	}
	status_t status = transaction.Done();
	if (status == B_OK && grown != NULL) {
		// as Inode::WriteAt(): the contents go out with nothing in between
		size_t size = sGrowSize;
		void* data = malloc(size);
		if (data == NULL)
			return B_NO_MEMORY;
		memset(data, 'x', size);
		status = file_cache_write(grown->FileCache(), 0, data, &size);
		free(data);
	}
	return status != B_OK ? status : sOpenDir(_volume, node, _cookie);
}


static status_t
create_files(fs_volume* _volume, fs_vnode* node, void** _cookie)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* folder = (Inode*)node->private_node;

	Transaction transaction(volume, folder->BlockNumber());
	for (int i = sFirst; i < sCount; i++) {
		char name[B_FILE_NAME_LENGTH];
		snprintf(name, sizeof(name), "%s%d", sName, i);
		status_t status = Inode::Create(transaction, folder, name,
			S_FILE | 0644, O_EXCL, 0);
		if (status != B_OK)
			return status;
	}
	status_t status = transaction.Done();
	return status != B_OK ? status : sOpenDir(_volume, node, _cookie);
}


static status_t
panic_volume(fs_volume* _volume, fs_vnode* node, void** _cookie)
{
	((Volume*)_volume->private_volume)->Panic();
	return sOpenDir(_volume, node, _cookie);
}


static status_t
command_panic(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;

	sOpenDir = gBFSVnodeOps.open_dir;
	gBFSVnodeOps.open_dir = &panic_volume;
	int fd = FSShell::_kern_open_dir(-1, argv[1]);
	gBFSVnodeOps.open_dir = sOpenDir;
	return fd < 0 ? fd : FSShell::_kern_close(fd);
}


static status_t
command_batch(int argc, const char* const* argv)
{
	if (argc < 4)
		return B_BAD_VALUE;

	// (the easiest way to get at the inode)
	sName = argv[2];
	sCount = atoi(argv[3]);
	const bool grow = strcmp(argv[0], "r5growchmods") == 0;
	if (grow && argc != 6)
		return B_BAD_VALUE;
	sGrow = grow ? argv[4] : NULL;
	sGrowSize = grow ? strtoll(argv[5], NULL, 0) : 0;
	sFirst = argc > 4 && !grow ? atoi(argv[4]) : 0;
	sMode = argc > 4 && !grow ? strtol(argv[4], NULL, 8) : 0400;
	sOpenDir = gBFSVnodeOps.open_dir;
	gBFSVnodeOps.open_dir = grow || strcmp(argv[0], "r5chmods") == 0
		? &change_files : &create_files;
	int fd = FSShell::_kern_open_dir(-1, argv[1]);
	gBFSVnodeOps.open_dir = sOpenDir;
	if (fd < 0)
		return fd;
	return FSShell::_kern_close(fd);
}


static status_t
command_fill(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;

	int fd = FSShell::_kern_open(-1, argv[1], O_RDWR | O_CREAT, 0644);
	if (fd < 0)
		return fd;
	struct stat stat;
	stat.st_size = 0;
	for (off_t step = 1024 * 1024 * 1024; step >= 1024;) {
		stat.st_size += step;
		if (FSShell::_kern_write_stat(fd, NULL, false, &stat, sizeof(stat),
				B_STAT_SIZE) != B_OK) {
			stat.st_size -= step;
			step /= 2;
		}
	}
	return FSShell::_kern_close(fd);
}


static struct RegisterLogCommands {
	RegisterLogCommands()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_fsync, "r5fsync", "fsync() a file",
			command_fsync, "r5fdatasync", "fdatasync() a file",
			command_batch, "r5batch", "make files in one transaction",
			command_batch, "r5growchmods", "the same, and a file grows",
			command_batch, "r5chmods", "change files in one transaction",
			command_panic, "r5panic", "find damage on a volume",
			command_fill, "r5fill", "fill the volume with a file",
			NULL);
	}
} sRegisterLogCommands;
