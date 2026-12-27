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
		r5fill <file> <letter> <blocks>	writes a file of this letter, so large
										that only so many blocks are free then
		r5growchmods <folder> <name> <count> <file> <size>	gives a file of the
										folder that size first, in the same
										transaction, and then writes x in it
		r5takeback <folder> <file> <other> <size>	cuts the file to nothing and
										gives the other one that size, in one
										transaction, and takes that back
		r5takenew <folder> <name> <count>	makes that many files, and each of
										them first in a transaction that is
										taken back. Fails when the name index
										has other names as soon as its lock is
										free
		r5panic <folder>				the volume is found to be damaged
		r5full <file>					makes it longer until the volume is full
		r5free <folder> [same|<count>]	remembers how many blocks are free, or
										fails when it is another number now, or
										more than <count>
		r5shrink <folder> <size> [<file>]	resizefs. Before the first inode is
										moved, another program fills the volume
										with that file and deletes it
		r5badcheck						starts checkfs in a way that BFS refuses
		r5hold <file>					opens a file and keeps it open
		r5hold							writes 3000 h to the end of it, and closes it
		r5hold - write					the same, and it stays open
		r5cachesplit <image>			splits a transaction of the block cache, with
										that file as the disk
*/


// (first: the names of the shell's API are macros in the other headers)
#include "fssh.h"

#include "BPlusTree.h"
#include "Index.h"
#include "Inode.h"
#include "Journal.h"
#include "ResizeVisitor.h"
#include "Volume.h"
#include "bfs_control.h"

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
set_size(Transaction& transaction, Inode* folder, const char* name, off_t size)
{
	ino_t id;
	status_t status = folder->Tree()->Find((uint8*)name, (uint16)strlen(name),
		&id);
	if (status != B_OK)
		return status;

	Vnode vnode(transaction.GetVolume(), id);
	Inode* inode;
	status = vnode.Get(&inode);
	if (status != B_OK)
		return status;
	inode->WriteLockInTransaction(transaction);
	return inode->SetFileSize(transaction, size);
}


static status_t
take_back(fs_volume* _volume, fs_vnode* node, void** _cookie)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* folder = (Inode*)node->private_node;

	Transaction transaction(volume, folder->BlockNumber());
	status_t status = set_size(transaction, folder, sName, 0);
	if (status == B_OK)
		status = set_size(transaction, folder, sGrow, sGrowSize);
	return status != B_OK ? status : B_CANCELED;
}


static status_t
command_take_back(int argc, const char* const* argv)
{
	if (argc != 5)
		return B_BAD_VALUE;

	sName = argv[2];
	sGrow = argv[3];
	sGrowSize = strtoll(argv[4], NULL, 0);
	sOpenDir = gBFSVnodeOps.open_dir;
	gBFSVnodeOps.open_dir = &take_back;
	int fd = FSShell::_kern_open_dir(-1, argv[1]);
	gBFSVnodeOps.open_dir = sOpenDir;
	return fd < 0 ? fd : FSShell::_kern_close(fd);
}


// The inode of the index that is read as soon as its lock is free
static Inode* sWatched;
static int sNames;
static int sReads;
static bool sIsWrong;


static int
count_names(Inode* index)
{
	TreeIterator iterator(index->Tree());
	char name[B_FILE_NAME_LENGTH];
	uint16 length;
	off_t id;
	int count = 0;
	while (iterator.GetNextEntry(name, &length, sizeof(name), &id) == B_OK)
		count++;
	return count;
}


extern "C" status_t __real_fssh_rw_lock_write_unlock(rw_lock* lock);


/*!	A search that waits for the lock reads the index right after this. */
extern "C" status_t
__wrap_fssh_rw_lock_write_unlock(rw_lock* lock)
{
	status_t status = __real_fssh_rw_lock_write_unlock(lock);
	if (sWatched != NULL && lock == &sWatched->Lock() && lock->count == 0) {
		Inode* index = sWatched;
		sWatched = NULL;
		sReads++;
		const int names = count_names(index);
		if (names != sNames) {
			printf("r5takenew: %d names in the index, and not %d\n", names,
				sNames);
			sIsWrong = true;
		}
	}
	return status;
}


static status_t
take_back_new(fs_volume* _volume, fs_vnode* node, void** _cookie)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* folder = (Inode*)node->private_node;

	Index index(volume);
	status_t status = index.SetTo("name");
	if (status != B_OK)
		return status;
	sNames = count_names(index.Node());

	Transaction transaction(volume, folder->BlockNumber());
	status = Inode::Create(transaction, folder, sName, S_FILE | 0644, O_EXCL,
		0);
	sWatched = index.Node();
	transaction.Abort();
	sWatched = NULL;
	return status != B_OK ? status : sOpenDir(_volume, node, _cookie);
}


static status_t
command_take_new(int argc, const char* const* argv)
{
	if (argc != 4)
		return B_BAD_VALUE;

	const int count = atoi(argv[3]);
	sReads = 0;
	sIsWrong = false;
	for (int i = 0; i < count; i++) {
		char name[B_FILE_NAME_LENGTH];
		snprintf(name, sizeof(name), "%s%d", argv[2], i);
		sName = name;
		sOpenDir = gBFSVnodeOps.open_dir;
		gBFSVnodeOps.open_dir = &take_back_new;
		int fd = FSShell::_kern_open_dir(-1, argv[1]);
		gBFSVnodeOps.open_dir = sOpenDir;
		if (fd < 0)
			return fd;
		FSShell::_kern_close(fd);

		char path[B_PATH_NAME_LENGTH];
		snprintf(path, sizeof(path), "%s/%s", argv[1], name);
		fd = FSShell::_kern_open(-1, path, O_WRONLY | O_CREAT | O_EXCL, 0644);
		if (fd < 0)
			return fd;
		FSShell::_kern_close(fd);
	}
	printf("r5takenew: the index was read %d times\n", sReads);
	return sReads == count && !sIsWrong ? B_OK : B_ERROR;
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
	if (argc != 4)
		return B_BAD_VALUE;

	int fd = FSShell::_kern_open(-1, argv[1], O_WRONLY | O_CREAT | O_TRUNC,
		0644);
	if (fd < 0)
		return fd;

	static char buffer[65536];
	memset(buffer, argv[2][0], sizeof(buffer));

	struct stat stat;
	status_t status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
		sizeof(stat));
	fs_info info;
	if (status == B_OK)
		status = FSShell::_kern_read_fs_info(stat.st_dev, &info);
	off_t left = status == B_OK
		? (info.free_blocks - atoi(argv[3])) * info.block_size : 0;
	while (left > 0 && status == B_OK) {
		ssize_t written = FSShell::_kern_write(fd, -1, buffer,
			min_c(left, (off_t)sizeof(buffer)));
		if (written <= 0)
			status = written < 0 ? written : B_DEVICE_FULL;
		else
			left -= written;
	}
	if (status != B_OK)
		printf("r5fill: %lld bytes left: %s\n", (long long)left,
			fssh_strerror(status));
	status_t closed = FSShell::_kern_close(fd);
	return status != B_OK ? status : closed;
}


static status_t
command_full(int argc, const char* const* argv)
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


class BusyResizer : public ResizeVisitor {
public:
	BusyResizer(Volume* volume, off_t size, const char* file)
		:
		ResizeVisitor(volume),
		fEnd(size / volume->BlockSize()),
		fFile(file)
	{
	}

	virtual status_t VisitInode(Inode* inode, const char* treeName)
	{
		if (inode->BlockNumber() >= fEnd) {
			fMoved++;
			if (fFile != NULL) {
				const char* const arguments[] = {"r5full", fFile};
				status_t status = command_full(2, arguments);
				if (status == B_OK)
					status = FSShell::_kern_unlink(-1, fFile);
				printf("r5shrink: a full volume: %s\n", fssh_strerror(status));
				fFile = NULL;
			}
		}
		return ResizeVisitor::VisitInode(inode, treeName);
	}

	int Moved() const
	{
		return fMoved;
	}

private:
	off_t		fEnd;
	const char*	fFile;
	int			fMoved = 0;
};


static status_t
shrink_volume(fs_volume* _volume, fs_vnode* node, void** _cookie)
{
	Volume* volume = (Volume*)_volume->private_volume;
	BusyResizer resizer(volume, sGrowSize, sName);
	status_t status = resizer.Resize(sGrowSize, false, -1);
	printf("r5shrink: %d inodes to move: %s\n", resizer.Moved(),
		fssh_strerror(status));
	return status != B_OK ? status : sOpenDir(_volume, node, _cookie);
}


static status_t
command_shrink(int argc, const char* const* argv)
{
	if (argc != 3 && argc != 4)
		return B_BAD_VALUE;

	sGrowSize = strtoll(argv[2], NULL, 0);
	sName = argc == 4 ? argv[3] : NULL;
	sOpenDir = gBFSVnodeOps.open_dir;
	gBFSVnodeOps.open_dir = &shrink_volume;
	int fd = FSShell::_kern_open_dir(-1, argv[1]);
	gBFSVnodeOps.open_dir = sOpenDir;
	return fd < 0 ? fd : FSShell::_kern_close(fd);
}


static status_t
command_hold(int argc, const char* const* argv)
{
	static int sHeld = -1;

	if (argc == 2) {
		sHeld = FSShell::_kern_open(-1, argv[1], O_RDWR, 0);
		return sHeld < 0 ? sHeld : B_OK;
	}
	const bool stays = argc == 3 && strcmp(argv[2], "write") == 0;
	if ((argc != 1 && !stays) || sHeld < 0)
		return B_BAD_VALUE;

	struct stat stat;
	status_t status = FSShell::_kern_read_stat(sHeld, NULL, false, &stat,
		sizeof(stat));
	char data[3000];
	memset(data, 'h', sizeof(data));
	if (status == B_OK && FSShell::_kern_write(sHeld, stat.st_size, data,
			sizeof(data)) != (ssize_t)sizeof(data))
		status = B_IO_ERROR;
	if (stays)
		return status;
	status_t closed = FSShell::_kern_close(sHeld);
	sHeld = -1;
	return status != B_OK ? status : closed;
}


static status_t
command_free(int argc, const char* const* argv)
{
	static off_t sFree;

	if (argc != 2 && argc != 3)
		return B_BAD_VALUE;

	int fd = FSShell::_kern_open_dir(-1, argv[1]);
	if (fd < 0)
		return fd;
	struct stat stat;
	fs_info info;
	status_t status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
		sizeof(stat));
	if (status == B_OK)
		status = FSShell::_kern_read_fs_info(stat.st_dev, &info);
	FSShell::_kern_close(fd);
	if (status != B_OK)
		return status;

	printf("r5free: %lld blocks\n", (long long)info.free_blocks);
	if (argc == 3) {
		const bool right = strcmp(argv[2], "same") == 0
			? info.free_blocks == sFree : info.free_blocks <= atoi(argv[2]);
		return right ? B_OK : B_BAD_DATA;
	}
	sFree = info.free_blocks;
	return B_OK;
}


static void
cache_split_written(int32 id, int32 event, void* data)
{
	(*(int32*)data)++;
}


/*!	The block cache alone, with \a argv[1] as the disk. A block that a finished
	change wrote to is given back in the change that is split off, and that one is
	aborted. The disk has to have what the finished change wrote, from the split
	on: nobody else will write it, and the block is in use again.
*/
static status_t
command_cache_split(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;

	const size_t size = 2048;
	const off_t number = 3;
	int fd = open(argv[1], O_RDWR);
	if (fd < 0)
		return errno;
	void* cache = block_cache_create(fd, 16, size, false);
	if (cache == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}

	int32 written = 0;
	int32 id = cache_start_transaction(cache);
	void* block = block_cache_get_writable(cache, number, id);
	if (block != NULL) {
		memset(block, 'p', size);
		block_cache_put(cache, number);
	}
	cache_start_sub_transaction(cache, id);
	block_cache_discard(cache, number, 1);
	// (a split needs something that is left in the new one)
	block = block_cache_get_writable(cache, number + 1, id);
	if (block != NULL) {
		memset(block, 's', size);
		block_cache_put(cache, number + 1);
	}
	int32 newID = cache_detach_sub_transaction(cache, id,
		cache_split_written, &written);

	char atSplit = 0;
	char atEnd = 0;
	char aborted = 0;
	read_pos(fd, number * size, &atSplit, 1);
	if (newID >= 0)
		cache_abort_transaction(cache, newID);
	block_cache_sync(cache);
	block_cache_delete(cache, true);
	read_pos(fd, number * size, &atEnd, 1);
	read_pos(fd, (number + 1) * size, &aborted, 1);
	close(fd);

	printf("r5cachesplit: %d, %d at the split, %d after it, %d aborted, told %d "
		"times\n", (int)newID, atSplit, atEnd, aborted, (int)written);
	return newID >= 0 && atSplit == 'p' && atEnd == 'p' && aborted == 0
		&& written == 1
		? B_OK : B_BAD_DATA;
}


static status_t
command_bad_check(int argc, const char* const* argv)
{
	int fd = FSShell::_kern_open_dir(-1, "/myfs");
	if (fd < 0)
		return fd;

	// (without BFS_IOCTL_CHECK_MAGIC)
	check_control control;
	memset(&control, 0, sizeof(control));
	status_t status = FSShell::_kern_ioctl(fd, BFS_IOCTL_START_CHECKING,
		&control, sizeof(control));
	FSShell::_kern_close(fd);
	return status == B_BAD_VALUE ? B_OK : B_ERROR;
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
			command_take_back, "r5takeback", "change two files, and undo it",
			command_take_new, "r5takenew", "make files at the second attempt",
			command_panic, "r5panic", "find damage on a volume",
			command_fill, "r5fill", "write a file, and leave some blocks",
			command_full, "r5full", "fill the volume with a file",
			command_free, "r5free", "compare the number of free blocks",
			command_hold, "r5hold", "keep a file open",
			command_shrink, "r5shrink", "make the volume smaller",
			command_bad_check, "r5badcheck", "start a check that is refused",
			command_cache_split, "r5cachesplit", "split a change in the cache",
			NULL);
	}
} sRegisterLogCommands;
