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
		r5notroot [boot]				makes the calls that only root may make, as
										another user and as root. The boot block
										is changed only with "boot"
		r5stopcheck <count>				starts checkfs with repairs, and stops
										it like Ctrl-C, so many nodes after it
										emptied the indices to fill them again
		r5hold <file>					opens a file and keeps it open
		r5hold							writes 3000 h to the end of it, and closes it
		r5hold - write					the same, and it stays open
		r5saver <folder>				what the thread of the volume does after some
										seconds (bfs_shell has no threads),
										and when it does that again
		r5cachesplit <image>			splits a transaction of the block cache, with
										that file as the disk
		r5cacheabort <image>			takes changes of the block cache back, or
										lets them fail, with that file as the disk
*/


#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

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
// not in fs_shell, its files are those of the host
#undef dup2
extern "C" int dup2(int oldFD, int newFD);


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
		// (the contents go out with nothing in between)
		size_t size = sGrowSize;
		void* data = malloc(size);
		if (data == NULL)
			return B_NO_MEMORY;
		memset(data, 'x', size);
		Transaction none;
		status = grown->WriteAt(none, 0, (const uint8*)data, &size);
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
	CachedNode cached;
	char name[B_FILE_NAME_LENGTH];
	uint16 length;
	off_t id;
	int count = 0;
	while (iterator.GetNextEntry(cached, name, &length, sizeof(name), &id)
			== B_OK)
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


/*!	Searches that have read a part of an index each. When the change was taken
	back they go on, and have to find every other name once.
*/
struct Search {
	Search(Inode* index, int read, int8 direction)
		:
		fIterator(index->Tree()),
		fDirection(direction),
		fStart(read)
	{
		if (direction == BPLUSTREE_BACKWARD) {
			CachedNode cached;
			fIterator.Goto(cached, BPLUSTREE_END);
		}
		while (read-- > 0 && _Next())
			;
	}

	void Finish(const char* what)
	{
		while (_Next())
			;
		if ((int)fNames.size() != sNames || fRead != sNames) {
			printf("r5takenew: %s: a search %s from name %d on read %d names, "
				"%d of them once, and not %d\n", what,
				fDirection == BPLUSTREE_FORWARD ? "forward" : "backward", fStart,
				fRead, (int)fNames.size(), sNames);
			sIsWrong = true;
		}
	}

private:
	bool _Next()
	{
		char name[B_FILE_NAME_LENGTH];
		uint16 length;
		off_t id;
		CachedNode cached;
		if (fIterator.Traverse(cached, fDirection, name, &length,
				sizeof(name), &id) != B_OK)
			return false;
		fRead++;
		fNames.insert(std::string(name, length) + "/" + std::to_string(id));
		return true;
	}

	TreeIterator			fIterator;
	int8					fDirection;
	int						fStart;
	int						fRead = 0;
	std::set<std::string>	fNames;
};


static std::vector<std::unique_ptr<Search>>
start_searches(Inode* index)
{
	std::vector<std::unique_ptr<Search>> searches;
	// other places each time
	for (int read = sNames % 7; read <= sNames; read += 1 + sNames / 9) {
		searches.emplace_back(new Search(index, read, BPLUSTREE_FORWARD));
		searches.emplace_back(new Search(index, read, BPLUSTREE_BACKWARD));
	}
	return searches;
}


/*!	A query leaves out the other files with a key that it does not want. That a
	change is taken back right after that brings none of them back.
*/
static status_t
skip_duplicates(Volume* volume, Inode* index,
	const std::vector<std::pair<std::string, off_t>>& names, size_t count)
{
	BPlusTree* tree = index->Tree();
	const uint8* key = (const uint8*)"dup";
	const auto change = [&](bool add) {
		Transaction transaction(volume, index->BlockNumber());
		index->WriteLockInTransaction(transaction);
		status_t status = B_OK;
		for (size_t i = 0; i < count && status == B_OK; i++) {
			status = add ? tree->Insert(transaction, key, 3, names[i].second)
				: tree->Remove(transaction, key, 3, names[i].second);
		}
		return status == B_OK ? transaction.Done() : status;
	};
	status_t status = change(true);
	if (status != B_OK)
		return status;
	{
		TreeIterator iterator(tree);
		CachedNode cached;
		char name[B_FILE_NAME_LENGTH];
		uint16 length;
		uint16 duplicate = 0;
		off_t id;
		while (status == B_OK && duplicate == 0) {
			status = iterator.GetNextEntry(cached, name, &length,
				sizeof(name), &id, &duplicate);
		}
		cached.Unset();
		if (status == B_OK) {
			Transaction transaction(volume, index->BlockNumber());
			index->WriteLockInTransaction(transaction);
			status = tree->Insert(transaction, (const uint8*)"duo", 3,
				names[0].second);
			iterator.SkipDuplicates();
			transaction.Abort();
		}
		if (status == B_OK && iterator.GetNextEntry(cached, name, &length,
				sizeof(name), &id, &duplicate) == B_OK && duplicate != 0) {
			printf("r5takenew: %d of the %d files with one name came back\n",
				(int)count - duplicate + 1, (int)count);
			sIsWrong = true;
		}
	}
	return status == B_OK ? change(false) : status;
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
	std::vector<std::unique_ptr<Search>> searches
		= start_searches(index.Node());

	Transaction transaction(volume, folder->BlockNumber());
	status = Inode::Create(transaction, folder, sName, S_FILE | 0644, O_EXCL,
		0);
	sWatched = index.Node();
	transaction.Abort();
	sWatched = NULL;
	for (auto& search : searches)
		search->Finish("a new file");
	if (status != B_OK)
		return status;

	// The same with all names taken out, so that nodes go away.
	std::vector<std::pair<std::string, off_t>> names;
	{
		TreeIterator iterator(index.Node()->Tree());
		CachedNode cached;
		char name[B_FILE_NAME_LENGTH];
		uint16 length;
		off_t id;
		while (iterator.GetNextEntry(cached, name, &length, sizeof(name), &id)
				== B_OK)
			names.emplace_back(std::string(name, length), id);
	}
	searches = start_searches(index.Node());
	Transaction removal(volume, folder->BlockNumber());
	index.Node()->WriteLockInTransaction(removal);
	BPlusTree* tree = index.Node()->Tree();
	for (size_t i = 0; i < names.size() && status == B_OK; i++) {
		// from both ends, so that a node also merges with one that is untouched
		const auto& name = names[sNames % 2 == 0 ? i : names.size() - 1 - i];
		if (i % 5 == 4)
			continue;
		status = tree->Remove(removal, (const uint8*)name.first.data(),
			name.first.size(), name.second);
	}
	removal.Abort();
	for (auto& search : searches)
		search->Finish("removed names");
	if (status != B_OK || names.empty())
		return status != B_OK ? status : sOpenDir(_volume, node, _cookie);

	// The first name, which was read already, goes away for real. After that a
	// change is taken back, and only that one.
	searches.clear();
	for (int read = 1; read <= sNames; read += 1 + sNames / 9)
		searches.emplace_back(new Search(index.Node(), read, BPLUSTREE_FORWARD));
	const auto change = [&](const std::string& name, bool add, bool keep) {
		Transaction transaction(volume, folder->BlockNumber());
		index.Node()->WriteLockInTransaction(transaction);
		const uint8* key = (const uint8*)name.data();
		status_t status = add
			? tree->Insert(transaction, key, name.size(), names[0].second)
			: tree->Remove(transaction, key, name.size(), names[0].second);
		if (keep && status == B_OK)
			return transaction.Done();
		transaction.Abort();
		return status;
	};
	status = change(names[0].first, false, true);
	if (status == B_OK)
		status = change("!", true, false);
	for (auto& search : searches)
		search->Finish("one kept, one not");
	if (status == B_OK)
		status = change(names[0].first, true, true);

	// Nodes that are less than half full: one that gets nearly empty merges
	// with the next one, in which nothing has changed yet.
	const auto thin = [&](bool add) {
		Transaction transaction(volume, folder->BlockNumber());
		index.Node()->WriteLockInTransaction(transaction);
		status_t status = B_OK;
		for (size_t i = 0; i < names.size() && status == B_OK; i++) {
			const uint8* key = (const uint8*)names[i].first.data();
			const uint16 length = names[i].first.size();
			if (i % 3 != 0) {
				status = add
					? tree->Insert(transaction, key, length, names[i].second)
					: tree->Remove(transaction, key, length, names[i].second);
			}
		}
		return status == B_OK ? transaction.Done() : status;
	};
	// (a few are in a part of a node, and more have a node of their own)
	for (size_t count : {4, 20}) {
		if (status == B_OK && names.size() >= count)
			status = skip_duplicates(volume, index.Node(), names, count);
	}
	if (status == B_OK && sNames % 10 == 0) {
		const int all = sNames;
		status = thin(false);
		sNames = count_names(index.Node());
		searches = start_searches(index.Node());
		{
			Transaction transaction(volume, folder->BlockNumber());
			index.Node()->WriteLockInTransaction(transaction);
			for (size_t i = 0; i < names.size() / 2 && status == B_OK; i += 3) {
				status = tree->Remove(transaction,
					(const uint8*)names[i].first.data(), names[i].first.size(),
					names[i].second);
			}
			transaction.Abort();
		}
		for (auto& search : searches)
			search->Finish("nodes that merge");
		sNames = all;
		if (status == B_OK)
			status = thin(true);
	}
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


static bigtime_t sSizesDue;


static status_t
save_sizes(fs_volume* volume, fs_vnode* node, void** _cookie)
{
	const status_t status
		= ((Volume*)volume->private_volume)->SaveSizes();
	sSizesDue = ((Volume*)volume->private_volume)->SizesDue();
	return status != B_OK ? status : sOpenDir(volume, node, _cookie);
}


static status_t
command_saver(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;

	sOpenDir = gBFSVnodeOps.open_dir;
	gBFSVnodeOps.open_dir = &save_sizes;
	int fd = FSShell::_kern_open_dir(-1, argv[1]);
	gBFSVnodeOps.open_dir = sOpenDir;
	if (sSizesDue != 0) {
		printf("the next time is in %d s\n",
			(int)((sSizesDue - system_time() + 500000) / 1000000));
	}
	return fd < 0 ? fd : FSShell::_kern_close(fd);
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


// The block cache cannot get memory of this size.
static size_t sNoMemorySize;

extern "C" void* __real_malloc(size_t size);

extern "C" void*
__wrap_malloc(size_t size)
{
	return sNoMemorySize != 0 && size == sNoMemorySize
		? NULL : __real_malloc(size);
}


static const size_t kCacheBlockSize = 2048;


/*!	Fills the block with \a value in the transaction, and puts it back. */
static bool
change_block(void* cache, off_t number, int32 id, char value,
	bool empty = false)
{
	void* block = empty ? block_cache_get_empty(cache, number, id)
		: block_cache_get_writable(cache, number, id);
	if (block == NULL)
		return false;
	memset(block, value, kCacheBlockSize);
	block_cache_put(cache, number);
	return true;
}


static bool
change_without_memory(void* cache, off_t number, int32 id)
{
	sNoMemorySize = kCacheBlockSize;
	bool changed = change_block(cache, number, id, 'n');
	sNoMemorySize = 0;
	return changed;
}


static char
value_in_cache(void* cache, off_t number)
{
	const void* block = block_cache_get(cache, number);
	if (block == NULL)
		return '?';
	char value = *(const char*)block;
	block_cache_put(cache, number);
	return value;
}


static char
value_on_disk(int fd, off_t number)
{
	char value = '?';
	read_pos(fd, number * kCacheBlockSize, &value, 1);
	return value;
}


static void
write_to_disk(int fd, off_t number, char value)
{
	write_pos(fd, number * kCacheBlockSize, &value, 1);
}


static bool
is_right(const char* what, bool right)
{
	if (!right)
		printf("r5cacheabort: wrong: %s\n", what);
	return right;
}


/*!	A block of a finished change, which is not written yet, is changed in a sub
	transaction, and that one is aborted, twice. The disk has to get what the
	finished change wrote, once: with that, the block has no changes any more. So a
	second sync must leave alone what is put on the disk in between.
*/
static bool
check_abort_of_waiting_block(void* cache, int fd)
{
	const off_t number = 3;
	int32 written = 0;
	int32 id = cache_start_transaction(cache);
	change_block(cache, number, id, 'p');
	cache_end_transaction(cache, id, cache_split_written, &written);

	bool right = true;
	id = cache_start_transaction(cache);
	for (int i = 0; i < 2; i++) {
		cache_start_sub_transaction(cache, id);
		change_block(cache, number, id, 's');
		cache_abort_sub_transaction(cache, id);
		right &= is_right("waiting block, in the cache",
			value_in_cache(cache, number) == 'p');
	}

	block_cache_sync(cache);
	right &= is_right("waiting block, on the disk",
		value_on_disk(fd, number) == 'p' && written == 1);
	write_to_disk(fd, number, 'o');
	block_cache_sync(cache);
	right &= is_right("waiting block, written twice",
		value_on_disk(fd, number) == 'o');

	// (the shell's own cache only forgets a listener that has a hook)
	int32 rest = 0;
	cache_end_transaction(cache, id, cache_split_written, &rest);
	return right;
}


/*!	A new block of a transaction that is aborted can get the data of a file. It
	may not be written after that, and nobody uses it: when it is discarded, the
	cache has to forget it.
*/
static bool
check_abort_of_new_block(void* cache, int fd)
{
	const off_t number = 4;
	int32 id = cache_start_transaction(cache);
	change_block(cache, number, id, 'e', true);
	cache_abort_transaction(cache, id);
	write_to_disk(fd, number, 'f');
	block_cache_sync(cache);
	bool right = is_right("new block, written after the abort",
		value_on_disk(fd, number) == 'f');
	block_cache_discard(cache, number, 1);
	return is_right("new block, kept after the abort",
		value_in_cache(cache, number) == 'f') && right;
}


/*!	There is no memory for the old contents of a block. The block has to stay as
	the parent transaction left it.
*/
static bool
check_abort_without_memory(void* cache, int fd)
{
	const off_t number = 5;
	const off_t unchanged = 6;
	const off_t discarded = 7;
	value_in_cache(cache, unchanged);

	int32 id = cache_start_transaction(cache);
	change_block(cache, number, id, 'q');
	change_block(cache, discarded, id, 'd');
	bool right = is_right("no memory, a block that is not changed",
		!change_without_memory(cache, unchanged, id)
			&& cache_blocks_in_transaction(cache, id) == 2);

	cache_start_sub_transaction(cache, id);
	right &= is_right("no memory for the parent",
		!change_without_memory(cache, number, id));
	cache_abort_sub_transaction(cache, id);
	right &= is_right("no memory, what the parent changed",
		value_in_cache(cache, number) == 'q'
			&& cache_blocks_in_transaction(cache, id) == 2);

	cache_start_sub_transaction(cache, id);
	block_cache_discard(cache, discarded, 1);
	right &= is_right("no memory for a discarded block",
		!change_without_memory(cache, discarded, id));

	int32 written = 0;
	cache_end_transaction(cache, id, cache_split_written, &written);
	block_cache_sync(cache);
	right &= is_right("no memory, on the disk",
		value_on_disk(fd, number) == 'q' && written == 1);
	return is_right("no memory, a discarded block is written",
		value_on_disk(fd, discarded) == 0) && right;
}


/*!	A block of an earlier transaction cannot be written when the next one ends.
	Either that one does not need it, or it stays open and can end later.
*/
static bool
check_end_with_write_error(void* cache, int fd, const char* path)
{
	const off_t number = 8;
	int32 earlier = 0;
	int32 later = 0;
	int32 id = cache_start_transaction(cache);
	change_block(cache, number, id, 'a');
	cache_end_transaction(cache, id, cache_split_written, &earlier);

	id = cache_start_transaction(cache);
	change_block(cache, number, id, 'b');

	const int writable = dup(fd);
	const int readOnly = open(path, O_RDONLY);
	dup2(readOnly, fd);
	status_t status = cache_end_transaction(cache, id, cache_split_written,
		&later);
	dup2(writable, fd);
	close(writable);
	close(readOnly);

	if (status != B_OK)
		status = cache_end_transaction(cache, id, cache_split_written, &later);
	block_cache_sync(cache);
	bool right = is_right("write error at the end",
		status == B_OK && value_on_disk(fd, number) == 'b' && earlier == 1
			&& later == 1);
	write_to_disk(fd, number, 'o');
	block_cache_sync(cache);
	return is_right("write error at the end, written twice",
		value_on_disk(fd, number) == 'o') && right;
}


/*!	The disk ends before the block. There is no error number for that. */
static bool
check_short_read(int fd)
{
	void* cache = block_cache_create(fd, 64, kCacheBlockSize, false);
	if (cache == NULL)
		return false;

	int32 id = cache_start_transaction(cache);
	fssh_set_errno(FSSH_B_OK);
	bool right = is_right("a block after the end of the disk",
		!change_block(cache, 40, id, 'x') && value_in_cache(cache, 40) == '?'
			&& cache_blocks_in_transaction(cache, id) == 0);
	cache_abort_transaction(cache, id);
	block_cache_delete(cache, false);
	return right;
}


/*!	The block cache alone, with \a argv[1] as the disk: what is left of a change
	that is taken back, or that fails.
*/
static status_t
command_cache_abort(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;

	int fd = open(argv[1], O_RDWR);
	if (fd < 0)
		return errno;
	void* cache = block_cache_create(fd, 16, kCacheBlockSize, false);
	if (cache == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}

	bool right = check_abort_of_waiting_block(cache, fd);
	right &= check_abort_of_new_block(cache, fd);
	right &= check_abort_without_memory(cache, fd);
	right &= check_end_with_write_error(cache, fd, argv[1]);
	right &= check_short_read(fd);

	block_cache_delete(cache, true);
	close(fd);
	return right ? B_OK : B_BAD_DATA;
}


static status_t
command_stop_check(int argc, const char* const* argv)
{
	if (argc != 2)
		return B_BAD_VALUE;
	int fd = FSShell::_kern_open(-1, "/myfs", O_RDONLY, 0);
	if (fd < 0)
		return fd;

	check_control control;
	memset(&control, 0, sizeof(control));
	control.magic = BFS_IOCTL_CHECK_MAGIC;
	control.flags = BFS_FIX_BITMAP_ERRORS | BFS_REMOVE_WRONG_TYPES
		| BFS_REMOVE_INVALID | BFS_FIX_NAME_MISMATCHES | BFS_FIX_BPLUSTREES;
	status_t status = FSShell::_kern_ioctl(fd, BFS_IOCTL_START_CHECKING,
		&control, sizeof(control));
	int left = atoi(argv[1]);
	while (status == B_OK) {
		status = FSShell::_kern_ioctl(fd, BFS_IOCTL_CHECK_NEXT_NODE, &control,
			sizeof(control));
		if (control.pass == BFS_CHECK_PASS_INDEX && left-- <= 0)
			break;
	}
	// (without BFS_IOCTL_STOP_CHECKING)
	FSShell::_kern_close(fd);
	return status;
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


static uid_t sUser = 0;


// (weak: removed-pages.cpp has its own, for the shell of removed_pages.py)
extern "C" __attribute__((weak)) uid_t
__wrap_fssh_geteuid(void)
{
	return sUser;
}


/*!	A check and the boot block are for root. Nothing may have happened to the
	volume when another user asks for them.
*/
static status_t
command_not_root(int argc, const char* const* argv)
{
	int fd = FSShell::_kern_open_dir(-1, "/myfs");
	if (fd < 0)
		return fd;

	uint8 code[4] = {'r', '5', 'r', '5'};
	update_boot_block update;
	update.offset = 504;
	update.data = code;
	update.length = sizeof(code);

	check_control control;
	status_t status = B_OK;
	// (the second time with a check of root that is not done yet)
	for (int32 i = 0; i < 2 && status == B_OK; i++) {
		sUser = 1000;
		for (uint32 cmd : {BFS_IOCTL_START_CHECKING, BFS_IOCTL_CHECK_NEXT_NODE,
				BFS_IOCTL_STOP_CHECKING}) {
			memset(&control, 0, sizeof(control));
			control.magic = BFS_IOCTL_CHECK_MAGIC;
			control.flags = BFS_FIX_BITMAP_ERRORS;
			if (FSShell::_kern_ioctl(fd, cmd, &control, sizeof(control))
					!= B_NOT_ALLOWED) {
				fssh_dprintf("r5notroot: call %d was allowed\n", (int)cmd);
				status = B_ERROR;
			}
		}
		if (FSShell::_kern_ioctl(fd, BFS_IOCTL_UPDATE_BOOT_BLOCK, &update,
				sizeof(update)) != B_NOT_ALLOWED) {
			fssh_dprintf("r5notroot: the boot block was changed\n");
			status = B_ERROR;
		}
		uint32 version = 0;
		if (FSShell::_kern_ioctl(fd, BFS_IOCTL_VERSION, &version,
				sizeof(version)) != B_OK) {
			fssh_dprintf("r5notroot: the version was refused\n");
			status = B_ERROR;
		}
		sUser = 0;

		memset(&control, 0, sizeof(control));
		control.magic = BFS_IOCTL_CHECK_MAGIC;
		if (status == B_OK) {
			status = FSShell::_kern_ioctl(fd, i == 0
				? BFS_IOCTL_START_CHECKING : BFS_IOCTL_STOP_CHECKING, &control,
				sizeof(control));
		}
	}
	if (status == B_OK && argc > 1) {
		status = FSShell::_kern_ioctl(fd, BFS_IOCTL_UPDATE_BOOT_BLOCK, &update,
			sizeof(update));
	}
	FSShell::_kern_close(fd);
	return status;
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
			command_saver, "r5saver", "save the sizes of files",
			command_shrink, "r5shrink", "make the volume smaller",
			command_bad_check, "r5badcheck", "start a check that is refused",
			command_not_root, "r5notroot", "ask what only root may ask",
			command_stop_check, "r5stopcheck", "start a check and stop it",
			command_cache_split, "r5cachesplit", "split a change in the cache",
			command_cache_abort, "r5cacheabort", "take a change back",
			NULL);
	}
} sRegisterLogCommands;
