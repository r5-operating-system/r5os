/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Old pages of a file that was cut, for the tests of removed_pages.py.

	When a file gets shorter, the file cache drops pages that the page writer may
	still have: it marked them, and calls the file system for them later. The
	file system has to wait for that (file_cache_wait_for_removed_pages()) before
	the file can grow again. The shell's file cache has no pages, so the linker
	sends some of its calls through this file (--wrap), which plays the page
	writer:

	- fssh_file_cache_set_size(): when the file gets shorter, the page writer
	  still has every page behind the new end. Another file has to be readable
	  now, because the real call can wait for a program that reads a mapped file.
	- fssh_file_cache_wait_for_removed_pages(): the page writer writes them now,
	  in a thread of its own. If that does not end, the caller holds a lock that
	  the write needs. Another thread tries to make the file longer, which must
	  not work before the wait is over.

	The page writer takes pages of several files in one run. So it first writes a
	page of another file, and when an attribute is cut, a page of the file it
	belongs to. Nobody may wait with a lock held that one of these needs.

	If nobody waited, the page writer writes the old pages after the new data is
	in the file, which is the worst moment there is.

	The shell has one thread, so its semaphores never wait and every thread has
	the same ID. Those calls come through here as well, and get real threads.

		r5cut <file> <attribute> <how> <new size>

	writes O to the file (or the attribute, if that is not "-"), makes it
	shorter, writes N to all of it, and reads it back: all has to be N. <how> is
	one of:

		open	open(O_TRUNC)
		create	open(O_CREAT | O_TRUNC)
		size	set the size
		undo	a write that grows the file and then writes less
		first	the same, but it is the first write to the attribute, and the
			file has no other attributes
		error	as first, but the write ends with an error
		behind	as undo, but another write makes the file longer before the
			first one has failed: what that one wrote has to stay
		after	as behind, but the other write only writes the last page: what
			is between has to be zeros, not what the disk held there
		times	set the size: the file gets the time of now, not what is in the
			rest of the stat, which truncate() leaves as it is
		link	set the size of a symbolic link itself: that has to fail
		denied	set the size as a person who may only read the file: that has
			to fail, and the file has to stay as it is
		fsync	fsync() of the file, while another thread sets its size
		sync	the same with sync()

		gap		set a larger size, while another thread writes the last page: that
			page has to stay, and what is between has to be zeros
		gapcut	the same, while another thread empties the file: both have to end
		half	a write of 100 bytes at the end of a small file stops halfway: the
			file ends there, and has zeros behind that when it grows
		zeros	the zeros for a larger size cannot be written: the file has to
			keep its size
		zeroswrite	the same, for a write behind the end of the file
		both	four threads write pieces at the end (O_APPEND): every piece has
			to be in the file once, and not mixed with another
		append	a write of 100 bytes at the end of a small file fails: the file
			has to have its old size, and zeros behind that when it grows
		disk	open(O_TRUNC), while no block of metadata can be changed
		disksize	the same, but set the size
		diskkept, disksizekept
				the same two, for a file system that takes back the whole change:
				the file has to keep its size and what was in it
		diskgrow	the same, with a write that makes the file 10 bytes longer:
			the size of the file and that of its file cache have to agree

	The next ones are about something that is made in a transaction which is
	aborted, while the page writer still has a reference to its node. After it,
	a file with a lower block is removed and many are made: they come past the
	block of the inode that is gone, and may only get it when the page writer is
	done. Everything in the files has to stay when it writes its pages.

		aborted	the data of the first attribute cannot be written
		late	it can, but the inode cannot be written after that
		link	(with a new size of 0) the target of a long symbolic link

	And these are about the locks while something is made. The page writer writes
	a page of the file and one of what is being made, each time that data goes
	into the file cache. It must get the locks it needs for that.

		writer	the first attribute, behind its end, so it gets zeros too
		rename	a longer name, for which a small attribute gets a file, while
				another file has that name and goes

	With "publish", the VFS does not take the node of a new file. There may be
	nothing left of it then. The first time the VFS has removed the node itself,
	as the one of R5 does when it cannot make a FIFO, the second time it has not.

	With "second", another thread opens a new file in the moment that its name is
	known and its transaction has not ended, which then fails. It writes twice,
	with a new size and without, sets a size and closes the file, while its blocks
	get to another file. Nothing on the disk may change, and that file has to
	keep its data. With "nocache" there is no memory for the file cache of a long
	symbolic link.

	fsync and sync are not about old pages. While the file system writes the pages
	of the file, the other thread takes the locks to set a size and waits for the
	next one. Then a page is written, which has to work. Nobody may write the
	pages of a file with a lock held that one of the two needs.
*/


#include "compatibility.h"

#include "fssh_drivers.h"
#include "fssh_errno.h"
#include "fssh_fcntl.h"
#include "fssh_fs_cache.h"
#include "fssh_fs_interface.h"
#include "fssh_lock.h"
#include "fssh_node_monitor.h"
#include "fssh_os.h"
#include "fssh_stat.h"
#include "fssh_string.h"
#include "fssh_type_constants.h"
#include "fssh_uio.h"
#include "fssh_unistd.h"

#include "fssh.h"
#include "syscalls.h"
#include "vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>


namespace FSShell {

// The same as in file_cache.cpp, which keeps it to itself.
struct file_cache_ref {
	fssh_mutex		lock;
	fssh_mount_id	mountID;
	fssh_vnode_id	nodeID;
	struct vnode*	node;
	fssh_off_t		virtual_size;
};

// syscalls.h has another parameter, which vfs.cpp does not know.
fssh_status_t	_kern_fsync(int fd);

}


extern "C" fssh_status_t __real_fssh_file_cache_set_size(void* cacheRef,
	fssh_off_t size);
extern "C" fssh_status_t __real_fssh_file_cache_sync(void* cacheRef);
extern "C" fssh_status_t __real_fssh_file_cache_write_back(void* cacheRef,
	struct PageWriteFailures* failures);
extern "C" fssh_status_t __real_fssh_file_cache_write(void* cacheRef,
	fssh_off_t offset, const void* buffer, fssh_size_t* _size);

extern "C" fssh_sem_id __real_fssh_create_sem(int32_t count,
	const char* name);
extern "C" fssh_status_t __real_fssh_delete_sem(fssh_sem_id id);
extern "C" fssh_status_t __real_fssh_acquire_sem_etc(fssh_sem_id id,
	int32_t count, uint32_t flags, fssh_bigtime_t timeout);
extern "C" fssh_status_t __real_fssh_release_sem_etc(fssh_sem_id id,
	int32_t count, uint32_t flags);
extern "C" fssh_thread_id __real_fssh_find_thread(const char* name);
extern "C" int __real_fssh_ioctl(int fd, unsigned long op, ...);
extern "C" fssh_ssize_t __real_fssh_read_pos(int fd, fssh_off_t pos,
	void* buffer, fssh_size_t count);
extern "C" fssh_ssize_t __real_fssh_write_pos(int fd, fssh_off_t pos,
	const void* buffer, fssh_size_t count);
extern "C" fssh_ssize_t __real_fssh_readv_pos(int fd, fssh_off_t pos,
	const struct fssh_iovec* vecs, int count);
extern "C" fssh_ssize_t __real_fssh_writev_pos(int fd, fssh_off_t pos,
	const struct fssh_iovec* vecs, int count);
extern "C" fssh_status_t __real_fssh_check_access_permissions(int accessMode,
	fssh_mode_t mode, fssh_gid_t nodeGroupID, fssh_uid_t nodeUserID);


static const fssh_size_t kPageSize = 4096;
static const fssh_size_t kPages = 5;
static const fssh_size_t kFileSize = kPages * kPageSize;

static bool sPlaying;
	// between the first write of r5cut and its end
static thread_local bool sFailWrite;
	// writes to the file cache write nothing
static std::function<void()> sDuringZeros;
	// what another thread does when the first zeros are written
static thread_local bool sInHook;
	// the block cache tells the driver that a transaction is written, with its
	// lock for all volumes held
static bool sFailBlocks;
	// no block of metadata can be changed
bool gFailDisk;
	// for ext2-sync.cpp: nothing gets to the disk
bool gFailFlush;
	// also: the drive cannot write its cache
fssh_off_t gBadBlock = -1;
	// also: this place on the disk cannot be written
int gFindBadBlock;
	// also: it is the first one after this many flushes of the drive
int gStopAtFlush;
	// also: the power goes at this flush of the drive, counted from here
std::function<void()> gBeforeBlockChange;
	// also for ext2-sync.cpp
static bool sFailZeros;
static bool sWriteHalf;
	// a write to the file cache stops halfway, and says so
static bool sFailAfterAccess;
	// from open() on, not while it looks for the name
static fssh_status_t sWriteError;
	// what they return then
static bool sOtherWrite;
	// another thread writes to the file before they return
static fssh_off_t sOtherWriteStart;
	// from here to kFileSize
static bool sIsLink;
	// NTFS finds a symbolic link and not a file
static std::thread sOtherWriter;
static bool sWritePages;
	// the page writer comes along during every write to the file cache
static int sPagesWrittenMeanwhile;
static bool sFailBlocksAfterWrite;
static bool sForgetDuringWrite;
	// the page writer is done during the next one
static bool sFailPublish;
static bool sRemoveUnpublished;
	// and the node is gone when it returns
static bool sNoFileCache;
static bool sFailEndOfTransaction;
	// the next one that should be written: its owner has to abort it
static std::function<void()> sWhenNameIsKnown;
	// what another thread does when the name of a new file is in the entry cache
static int sNamesAdded;
static bool sInCommand;
static int sBlocksChanged;
static fssh_fs_volume* sNewVolume;
static fssh_fs_vnode sNewVnode;
static fssh_vnode_id sNewNode;
	// the last inode that was made
static fssh_uid_t sUser;
static std::atomic<void*> sCutCache;
	// the cache whose pages the page writer still has
static FSShell::vnode* sCutNode;
static fssh_off_t sOldPages, sOldPagesEnd;
static size_t sOldPageWrites;
	// how many of them got to the disk
static std::vector<void*> sOtherNodes;
	// the page writer has the first page of these as well
static std::atomic<bool> sWaiting, sGrewTooEarly;
static std::promise<void> sPagesWritten;
static std::shared_future<void> sPagesWrittenFuture;
static std::string sPath, sAttribute;
static FSShell::vnode* sSyncNode;
	// another thread cuts this file as soon as its pages are written
static int sSyncFD;
static std::thread sSyncCutter;
static fssh_status_t sSyncCutterStatus;
static std::thread sGrower;
static fssh_status_t sGrowerStatus;


// #pragma mark - threads


extern "C" fssh_thread_id __wrap_fssh_find_thread(const char* name);


static std::mutex&
sem_lock()
{
	static std::mutex lock;
	return lock;
}


static std::condition_variable&
sem_released()
{
	static std::condition_variable condition;
	return condition;
}


extern "C" fssh_sem_id
__wrap_fssh_create_sem(int32_t count, const char* name)
{
	std::lock_guard<std::mutex> locker(sem_lock());
	return __real_fssh_create_sem(count, name);
}


extern "C" fssh_status_t
__wrap_fssh_delete_sem(fssh_sem_id id)
{
	std::lock_guard<std::mutex> locker(sem_lock());
	fssh_status_t status = __real_fssh_delete_sem(id);
	sem_released().notify_all();
	return status;
}


extern "C" fssh_status_t
__wrap_fssh_acquire_sem_etc(fssh_sem_id id, int32_t count, uint32_t flags,
	fssh_bigtime_t timeout)
{
	std::unique_lock<std::mutex> locker(sem_lock());
	if (flags != 0)
		return __real_fssh_acquire_sem_etc(id, count, flags, timeout);

	// First come, first served, as in the kernel. The locks for reading and
	// writing are semaphores here, and in the kernel nobody gets one for
	// reading either while another thread waits to write.
	static std::map<fssh_sem_id, std::deque<fssh_thread_id> > sQueues;
	std::deque<fssh_thread_id>& queue = sQueues[id];
	const fssh_thread_id thread = __wrap_fssh_find_thread(NULL);
	queue.push_back(thread);
	fssh_status_t status = FSSH_B_WOULD_BLOCK;
	while (true) {
		if (queue.front() == thread) {
			status = __real_fssh_acquire_sem_etc(id, count,
				FSSH_B_RELATIVE_TIMEOUT, 0);
			if (status != FSSH_B_WOULD_BLOCK)
				break;
		}
		sem_released().wait(locker);
	}
	queue.pop_front();
	sem_released().notify_all();
	return status;
}


extern "C" fssh_status_t
__wrap_fssh_acquire_sem(fssh_sem_id id)
{
	return __wrap_fssh_acquire_sem_etc(id, 1, 0, 0);
}


extern "C" fssh_status_t
__wrap_fssh_release_sem_etc(fssh_sem_id id, int32_t count, uint32_t flags)
{
	std::lock_guard<std::mutex> locker(sem_lock());
	fssh_status_t status = __real_fssh_release_sem_etc(id, count, flags);
	sem_released().notify_all();
	return status;
}


extern "C" fssh_status_t
__wrap_fssh_release_sem(fssh_sem_id id)
{
	return __wrap_fssh_release_sem_etc(id, 1, 0);
}


// What the driver does with the disk, for ext2-sync.cpp: a W for each write, an F
// for each flush of the cache of the drive.
std::string gDiskEvents;


/*!	On the host these are an lseek() and then a read() or write(). Another thread
	must not move the position in between, or the data ends up elsewhere on the
	volume.
*/
static std::mutex&
io_lock()
{
	static std::mutex lock;
	return lock;
}


extern "C" fssh_ssize_t
__wrap_fssh_read_pos(int fd, fssh_off_t pos, void* buffer, fssh_size_t count)
{
	std::lock_guard<std::mutex> locker(io_lock());
	return __real_fssh_read_pos(fd, pos, buffer, count);
}


static void
check_hook()
{
	if (sInHook) {
		printf("r5ext2: the driver uses the disk while the block cache has the "
			"lock for all volumes\n");
	}
}


extern "C" fssh_ssize_t
__wrap_fssh_write_pos(int fd, fssh_off_t pos, const void* buffer,
	fssh_size_t count)
{
	std::lock_guard<std::mutex> locker(io_lock());
	if (gFindBadBlock == 1) {
		gBadBlock = pos;
		gFindBadBlock = 0;
	}
	if (gFailDisk || (gBadBlock >= pos && gBadBlock < pos + (fssh_off_t)count))
		return FSSH_B_IO_ERROR;
	check_hook();
	gDiskEvents += 'W';
	return __real_fssh_write_pos(fd, pos, buffer, count);
}


extern "C" fssh_ssize_t
__wrap_fssh_readv_pos(int fd, fssh_off_t pos, const struct fssh_iovec* vecs,
	int count)
{
	std::lock_guard<std::mutex> locker(io_lock());
	return __real_fssh_readv_pos(fd, pos, vecs, count);
}


extern "C" fssh_ssize_t
__wrap_fssh_writev_pos(int fd, fssh_off_t pos, const struct fssh_iovec* vecs,
	int count)
{
	std::lock_guard<std::mutex> locker(io_lock());
	if (gFailDisk)
		return FSSH_B_IO_ERROR;
	gDiskEvents += 'W';
	return __real_fssh_writev_pos(fd, pos, vecs, count);
}


/*!	The drive does not know how to flush its cache. That may not be an error for
	anybody.
*/
extern "C" int
__wrap_fssh_ioctl(int fd, unsigned long op, void* argument)
{
	if (op != FSSH_B_FLUSH_DRIVE_CACHE)
		return __real_fssh_ioctl(fd, op, argument);
	std::lock_guard<std::mutex> locker(io_lock());
	check_hook();
	gDiskEvents += 'F';
	if (gFindBadBlock > 1)
		gFindBadBlock--;
	if (gStopAtFlush > 0 && --gStopAtFlush == 0)
		_exit(0);
	fssh_set_errno(gFailFlush ? FSSH_B_IO_ERROR : FSSH_ENOTTY);
	return -1;
}


extern "C" fssh_thread_id
__wrap_fssh_find_thread(const char* name)
{
	static std::atomic<fssh_thread_id> sNext(100000);
	static const std::thread::id sMain = std::this_thread::get_id();
	static thread_local fssh_thread_id sID
		= std::this_thread::get_id() == sMain
			? __real_fssh_find_thread(NULL) : sNext++;
	return name != NULL ? __real_fssh_find_thread(name) : sID;
}


// #pragma mark - the thread of a driver (only for ext2)


struct DriverThread {
	fssh_thread_func	function;
	void*				argument;
	std::thread			thread;
};

static std::mutex sThreadsLock;
static std::map<fssh_thread_id, DriverThread> sThreads;


extern "C" fssh_thread_id
__wrap_fssh_spawn_kernel_thread(fssh_thread_func function, const char* name,
	int32_t priority, void* argument)
{
	static fssh_thread_id sNextThread = 200000;
	std::lock_guard<std::mutex> locker(sThreadsLock);
	DriverThread& thread = sThreads[sNextThread];
	thread.function = function;
	thread.argument = argument;
	return sNextThread++;
}


extern "C" fssh_status_t
__wrap_fssh_resume_thread(fssh_thread_id id)
{
	std::lock_guard<std::mutex> locker(sThreadsLock);
	auto found = sThreads.find(id);
	if (found == sThreads.end())
		return FSSH_B_BAD_THREAD_ID;
	DriverThread& thread = found->second;
	thread.thread = std::thread(thread.function, thread.argument);
	return FSSH_B_OK;
}


extern "C" fssh_status_t
__wrap_fssh_wait_for_thread(fssh_thread_id id, fssh_status_t* _result)
{
	std::thread thread;
	{
		std::lock_guard<std::mutex> locker(sThreadsLock);
		auto found = sThreads.find(id);
		if (found == sThreads.end())
			return FSSH_B_BAD_THREAD_ID;
		thread = std::move(found->second.thread);
		sThreads.erase(found);
	}
	thread.join();
	if (_result != NULL)
		*_result = FSSH_B_OK;
	return FSSH_B_OK;
}


// #pragma mark - the page writer


static void
write_old_pages()
{
	std::vector<char> page(kPageSize, 'X');
	fssh_iovec otherVec = { page.data(), kPageSize };
	for (void* node : sOtherNodes) {
		fssh_size_t bytes = kPageSize;
		fssh_status_t status = FSShell::vfs_write_pages(node, NULL, 0,
			&otherVec, 1, &bytes);
		if (status != FSSH_B_OK)
			printf("r5cut: a page of another file: %s\n", fssh_strerror(status));
	}

	page.assign(kPageSize, 'O');
	const size_t events = gDiskEvents.size();
	for (fssh_off_t offset = sOldPages; offset < sOldPagesEnd;
			offset += kPageSize) {
		fssh_iovec vec = { page.data(), kPageSize };
		fssh_size_t bytes = kPageSize;
		// Behind the end of the file this can fail, and that is fine.
		FSShell::vfs_write_pages(sCutNode, NULL, offset, &vec, 1, &bytes);
	}
	sOldPageWrites = gDiskEvents.size() - events;
}


/*!	Making the cache smaller waits for a page that is being copied from or to
	the memory of a program. That can be a mapped file, which is read then.
*/
static void
read_other_page()
{
	std::vector<char> page(kPageSize);
	fssh_iovec vec = { page.data(), kPageSize };
	fssh_size_t bytes = kPageSize;
	fssh_status_t status = FSShell::vfs_read_pages(sOtherNodes[0], NULL, 0,
		&vec, 1, &bytes);
	if (status != FSSH_B_OK)
		printf("r5cut: reading another file: %s\n", fssh_strerror(status));
}


/*!	The page writer keeps a reference to the node of a page that it writes. */
static void
forget_old_pages()
{
	if (sCutNode != NULL)
		FSShell::vfs_put_vnode(sCutNode);
	sCutNode = NULL;
	sCutCache = NULL;
}


/*!	Ends the program when \a function does not return: a lock that is held is
	still held then, so nothing here can go on.
*/
template<typename Function>
static void
run_or_stop(Function function, const char* problem)
{
	std::promise<void> done;
	std::future<void> future = done.get_future();
	std::thread thread([&] {
		function();
		done.set_value();
	});
	if (future.wait_for(std::chrono::seconds(10))
			!= std::future_status::ready) {
		printf("r5cut: %s\n", problem);
		fflush(stdout);
		_exit(3);
	}
	thread.join();
}


static int
open_stream(int openMode)
{
	if (sAttribute == "-")
		return FSShell::_kern_open(-1, sPath.c_str(), openMode, 0644);

	int fd = FSShell::_kern_open(-1, sPath.c_str(), FSSH_O_RDWR | FSSH_O_CREAT,
		0644);
	if (fd < 0)
		return fd;
	int attribute = (openMode & FSSH_O_CREAT) != 0
		? FSShell::_kern_create_attr(fd, sAttribute.c_str(), FSSH_B_RAW_TYPE,
			openMode)
		: FSShell::_kern_open_attr(fd, sAttribute.c_str(), openMode);
	FSShell::_kern_close(fd);
	return attribute;
}


/*!	Opens the file or the attribute, and makes the attribute if it is not there
	(create() of NTFS does not take a file that is there).
*/
static int
open_or_create()
{
	return open_stream(FSSH_O_RDWR | (sAttribute != "-" ? FSSH_O_CREAT : 0));
}


static fssh_status_t
write_stream(int fd, char letter, fssh_off_t pos, fssh_size_t size)
{
	std::vector<char> data(size, letter);
	fssh_ssize_t written = FSShell::_kern_write(fd, pos, data.data(), size);
	if (written < 0)
		return written;
	return written == (fssh_ssize_t)size ? FSSH_B_OK : FSSH_B_IO_ERROR;
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_set_size(void* cacheRef, fssh_off_t size)
{
	if (sPlaying && cacheRef != NULL) {
		const fssh_off_t oldSize
			= ((FSShell::file_cache_ref*)cacheRef)->virtual_size;
		if (cacheRef == sCutCache && sWaiting && size > oldSize)
			sGrewTooEarly = true;
		if (size < oldSize && sCutCache == NULL) {
			sCutCache = cacheRef;
			sCutNode = ((FSShell::file_cache_ref*)cacheRef)->node;
			FSShell::vfs_acquire_vnode(sCutNode);
			run_or_stop(read_other_page, "it makes the file cache smaller with "
				"a lock held that reading a page needs");
			sOldPages = (size + kPageSize - 1) / kPageSize * kPageSize;
			sOldPagesEnd = oldSize;
		}
	}
	return __real_fssh_file_cache_set_size(cacheRef, size);
}


extern "C" void
__wrap_fssh_file_cache_wait_for_removed_pages(void* cacheRef)
{
	if (!sPlaying || cacheRef != sCutCache)
		return;
	if (sWaiting) {
		// The old pages are for everyone who waits.
		sPagesWrittenFuture.wait();
		return;
	}

	sPagesWritten = std::promise<void>();
	sPagesWrittenFuture = sPagesWritten.get_future().share();
	sWaiting = true;
	// (with "behind" there is such a thread already, and another one would write
	// again what that one lost)
	if (!sOtherWriter.joinable()) {
		sGrower = std::thread([] {
			int fd = open_or_create();
			sGrowerStatus = fd < 0 ? fd : write_stream(fd, 'N', 0, kFileSize);
			if (fd >= 0)
				FSShell::_kern_close(fd);
		});
	}
	// time for the other thread to get where it has to wait
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	run_or_stop(write_old_pages,
		"it waits with a lock held that writing a page needs");
	sWaiting = false;
	forget_old_pages();
	sPagesWritten.set_value();
}


static void
write_while_cut(void* cacheRef)
{
	if (sSyncNode != NULL && cacheRef != NULL
		&& ((FSShell::file_cache_ref*)cacheRef)->node == sSyncNode) {
		FSShell::vnode* node = sSyncNode;
		sSyncNode = NULL;
		sSyncCutter = std::thread([] {
			struct fssh_stat stat;
			memset(&stat, 0, sizeof(stat));
			sSyncCutterStatus = FSShell::_kern_write_stat(sSyncFD, NULL, false,
				&stat, sizeof(stat), FSSH_B_STAT_SIZE);
		});
		// time for the other thread to get where it has to wait
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		run_or_stop([node] {
			std::vector<char> page(kPageSize, 'O');
			fssh_iovec vec = { page.data(), kPageSize };
			fssh_size_t bytes = kPageSize;
			// The file can be empty by now, and then this may fail.
			FSShell::vfs_write_pages(node, NULL, 0, &vec, 1, &bytes);
		}, "it writes a file with a lock held that writing a page needs, or "
			"that a thread needs which cuts the file");
	}
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_sync(void* cacheRef)
{
	write_while_cut(cacheRef);
	return __real_fssh_file_cache_sync(cacheRef);
}


//!	BFS uses this one for a file whose size is not on the disk yet.
extern "C" fssh_status_t
__wrap_fssh_file_cache_write_back(void* cacheRef,
	struct PageWriteFailures* failures)
{
	write_while_cut(cacheRef);
	return __real_fssh_file_cache_write_back(cacheRef, failures);
}


struct lowntfs_context;
struct SECURITY_CONTEXT;
struct _ntfs_inode;
// only in the shell of NTFS
extern "C" int __real_ntfs_fuse_getstat(lowntfs_context* context,
	SECURITY_CONTEXT* security, _ntfs_inode* inode, struct fssh_stat* stat)
	__attribute__((weak));

extern "C" int
__wrap_ntfs_fuse_getstat(lowntfs_context* context, SECURITY_CONTEXT* security,
	_ntfs_inode* inode, struct fssh_stat* stat)
{
	int status = __real_ntfs_fuse_getstat(context, security, inode, stat);
	if (status == 0 && sIsLink)
		stat->fssh_st_mode = FSSH_S_IFLNK | 0777;
	return status;
}


extern "C" fssh_uid_t
__wrap_fssh_geteuid(void)
{
	return sUser;
}


/*!	NTFS lets everyone write to every file. For "denied" this says no. */
extern "C" fssh_status_t
__wrap_fssh_check_access_permissions(int accessMode, fssh_mode_t mode,
	fssh_gid_t nodeGroupID, fssh_uid_t nodeUserID)
{
	if (sFailAfterAccess && (accessMode & FSSH_W_OK) != 0)
		sFailBlocks = true;
	if (sUser != 0 && (accessMode & FSSH_W_OK) != 0)
		return FSSH_B_NOT_ALLOWED;
	return __real_fssh_check_access_permissions(accessMode, mode, nodeGroupID,
		nodeUserID);
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_write(void* cacheRef, fssh_off_t offset,
	const void* buffer, fssh_size_t* _size)
{
	if (buffer == NULL && sDuringZeros) {
		std::function<void()> function;
		function.swap(sDuringZeros);
		sOtherWriter = std::thread(function);
		// It ends in this time, or it waits until the zeros are there.
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
	}
	if (sForgetDuringWrite) {
		sForgetDuringWrite = false;
		run_or_stop(forget_old_pages, "the old inode cannot go while there is "
			"a transaction");
	}
	if (sWritePages) {
		FSShell::vnode* node = ((FSShell::file_cache_ref*)cacheRef)->node;
		run_or_stop([node] {
			std::vector<char> page(kPageSize, 'X');
			fssh_iovec vec = { page.data(), kPageSize };
			for (void* other : sOtherNodes) {
				fssh_size_t bytes = kPageSize;
				FSShell::vfs_write_pages(other, NULL, 0, &vec, 1, &bytes);
			}
			fssh_size_t bytes = kPageSize;
			FSShell::vfs_write_pages(node, NULL, 0, &vec, 1, &bytes);
		}, "it copies data with a lock held that writing a page needs");
		sPagesWrittenMeanwhile++;
	}
	if (sFailBlocksAfterWrite && buffer != NULL) {
		// The page writer gets these pages.
		sFailBlocksAfterWrite = false;
		sFailBlocks = true;
		sCutCache = cacheRef;
		sCutNode = ((FSShell::file_cache_ref*)cacheRef)->node;
		FSShell::vfs_acquire_vnode(sCutNode);
		sOldPages = 0;
		sOldPagesEnd = kFileSize;
	}
	if (sFailZeros && buffer == NULL) {
		return FSSH_B_IO_ERROR;
	}
	if (sWriteHalf && buffer != NULL)
		*_size /= 2;
	if (sFailWrite && buffer != NULL) {
		if (sOtherWrite) {
			sOtherWrite = false;
			sOtherWriter = std::thread([] {
				int fd = open_stream(FSSH_O_WRONLY);
				if (fd >= 0) {
					write_stream(fd, 'N', sOtherWriteStart,
						kFileSize - sOtherWriteStart);
					FSShell::_kern_close(fd);
				}
			});
			// It ends in this time, or it waits for the write that fails.
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
		}
		// The real file cache leaves the length alone when it fails.
		if (sWriteError == FSSH_B_OK)
			*_size = 0;
		return sWriteError;
	}
	// No buffer means zeros. The file cache of the shell does not know that.
	std::vector<char> zeros;
	if (buffer == NULL) {
		zeros.resize(*_size);
		buffer = zeros.data();
	}
	return __real_fssh_file_cache_write(cacheRef, offset, buffer, _size);
}


extern "C" fssh_status_t __real_fssh_new_vnode(fssh_fs_volume* volume,
	fssh_vnode_id id, void* node, fssh_fs_vnode_ops* ops);

extern "C" fssh_status_t
__wrap_fssh_new_vnode(fssh_fs_volume* volume, fssh_vnode_id id, void* node,
	fssh_fs_vnode_ops* ops)
{
	sNewNode = id;
	return __real_fssh_new_vnode(volume, id, node, ops);
}


extern "C" fssh_status_t __real_fssh_put_vnode(fssh_fs_volume* volume,
	fssh_vnode_id id);
extern "C" void* __real_fssh_file_cache_create(fssh_mount_id mountID,
	fssh_vnode_id vnodeID, fssh_off_t size);
extern "C" fssh_status_t __real_fssh_entry_cache_add(fssh_dev_t mountID,
	fssh_ino_t folder, const char* name, fssh_ino_t node);

/*!	The VFS of R5 panics when there is no such node. (This shell lets BFS put
	the root folder too late when it unmounts, which is not about this.)
*/
extern "C" fssh_status_t
__wrap_fssh_put_vnode(fssh_fs_volume* volume, fssh_vnode_id id)
{
	fssh_status_t status = __real_fssh_put_vnode(volume, id);
	if (status != FSSH_B_OK && sInCommand)
		printf("r5cut: a node that is gone was put\n");
	return status;
}


/*	In the shell for ext2, ext2-sync.cpp has its own of the three that are weak.
	What they do here is only for the cases of BFS.
*/
extern "C" __attribute__((weak)) void*
__wrap_fssh_file_cache_create(fssh_mount_id mountID, fssh_vnode_id vnodeID,
	fssh_off_t size)
{
	if (sNoFileCache)
		return NULL;
	return __real_fssh_file_cache_create(mountID, vnodeID, size);
}


extern "C" __attribute__((weak)) fssh_status_t
__wrap_fssh_entry_cache_add(fssh_dev_t mountID, fssh_ino_t folder,
	const char* name, fssh_ino_t node)
{
	// The file system that holds the mount points adds names, too.
	const std::string end = "-new";
	const std::string whole = name;
	if (whole.size() > end.size()
		&& whole.compare(whole.size() - end.size(), end.size(), end) == 0) {
		sNamesAdded++;
		if (sWhenNameIsKnown) {
			sWhenNameIsKnown();
			sWhenNameIsKnown = nullptr;
		}
	}
	return __real_fssh_entry_cache_add(mountID, folder, name, node);
}


/*!	Journal::Unlock() of BFS, which ends a transaction. Only the shell for BFS
	has it.
*/
extern "C" fssh_status_t __real__ZN7Journal6UnlockEP11Transactionb(
	void* journal, void* owner, bool success) __attribute__((weak));

extern "C" fssh_status_t
__wrap__ZN7Journal6UnlockEP11Transactionb(void* journal, void* owner,
	bool success)
{
	if (sFailEndOfTransaction && owner != NULL && success) {
		// as when there is no memory to write the log
		sFailEndOfTransaction = false;
		return FSSH_B_NO_MEMORY;
	}
	return __real__ZN7Journal6UnlockEP11Transactionb(journal, owner, success);
}


extern "C" fssh_status_t __real_fssh_publish_vnode(fssh_fs_volume* volume,
	fssh_vnode_id id, void* node, fssh_fs_vnode_ops* ops, int type,
	uint32_t flags);

extern "C" __attribute__((weak)) fssh_status_t
__wrap_fssh_publish_vnode(fssh_fs_volume* volume, fssh_vnode_id id, void* node,
	fssh_fs_vnode_ops* ops, int type, uint32_t flags)
{
	sNewVolume = volume;
	sNewVnode.private_node = node;
	sNewVnode.ops = ops;
	if (sFailPublish) {
		if (sRemoveUnpublished)
			fssh_remove_vnode(volume, id);
		return FSSH_B_NO_MEMORY;
	}
	return __real_fssh_publish_vnode(volume, id, node, ops, type, flags);
}


extern "C" fssh_status_t __real_fssh_block_cache_get_writable_etc(void* cache,
	fssh_off_t blockNumber, int32_t transaction, void** _block);
extern "C" void* __real_fssh_block_cache_get_writable(void* cache,
	fssh_off_t blockNumber, int32_t transaction);
extern "C" void* __real_fssh_block_cache_get_empty(void* cache,
	fssh_off_t blockNumber, int32_t transaction);
extern "C" void __real_fssh_block_cache_discard(void* cache,
	fssh_off_t blockNumber, fssh_size_t numBlocks);
extern "C" fssh_status_t __real_fssh_cache_end_transaction(void* cache,
	int32_t id, fssh_transaction_notification_hook hook, void* data);
extern "C" fssh_status_t __real_fssh_cache_start_sub_transaction(void* cache,
	int32_t id);
extern "C" fssh_status_t __real_fssh_cache_next_block_in_transaction(
	void* cache, int32_t id, bool mainOnly, long* _cookie,
	fssh_off_t* _blockNumber, void** _data, void** _unchangedData);

extern "C" fssh_status_t __real_fssh_cache_remove_transaction_listener(
	void* cache, int32_t id, fssh_transaction_notification_hook hook,
	void* data);

static fssh_transaction_notification_hook sWrittenHook;
	// a driver has only one


static void
call_written_hook(int32_t id, int32_t event, void* data)
{
	sInHook = true;
	sWrittenHook(id, event, data);
	sInHook = false;
}


static std::set<fssh_off_t> sDiscarded;
	// Blocks that left the block cache in this transaction because they get the
	// data of a file. Only ext2 needs it, and it has the lock of its journal
	// for all of these calls.

/*!	BFS uses this one. */
extern "C" fssh_status_t
__wrap_fssh_block_cache_get_writable_etc(void* cache, fssh_off_t blockNumber,
	int32_t transaction, void** _block)
{
	if (sFailBlocks)
		return FSSH_B_IO_ERROR;
	sBlocksChanged++;
	return __real_fssh_block_cache_get_writable_etc(cache, blockNumber,
		transaction, _block);
}


extern "C" void*
__wrap_fssh_block_cache_get_writable(void* cache, fssh_off_t blockNumber,
	int32_t transaction)
{
	if (sFailBlocks)
		return NULL;
	if (gBeforeBlockChange)
		gBeforeBlockChange();
	sDiscarded.erase(blockNumber);
	return __real_fssh_block_cache_get_writable(cache, blockNumber,
		transaction);
}


extern "C" void*
__wrap_fssh_block_cache_get_empty(void* cache, fssh_off_t blockNumber,
	int32_t transaction)
{
	sDiscarded.erase(blockNumber);
	return __real_fssh_block_cache_get_empty(cache, blockNumber, transaction);
}


extern "C" void
__wrap_fssh_block_cache_discard(void* cache, fssh_off_t blockNumber,
	fssh_size_t numBlocks)
{
	for (fssh_size_t i = 0; i < numBlocks; i++)
		sDiscarded.insert(blockNumber + i);
	__real_fssh_block_cache_discard(cache, blockNumber, numBlocks);
}


extern "C" fssh_status_t
__wrap_fssh_cache_end_transaction(void* cache, int32_t id,
	fssh_transaction_notification_hook hook, void* data)
{
	sDiscarded.clear();
	if (hook != NULL) {
		sWrittenHook = hook;
		hook = call_written_hook;
	}
	return __real_fssh_cache_end_transaction(cache, id, hook, data);
}


extern "C" fssh_status_t
__wrap_fssh_cache_remove_transaction_listener(void* cache, int32_t id,
	fssh_transaction_notification_hook hook, void* data)
{
	return __real_fssh_cache_remove_transaction_listener(cache, id,
		hook == sWrittenHook ? call_written_hook : hook, data);
}


extern "C" fssh_status_t
__wrap_fssh_cache_start_sub_transaction(void* cache, int32_t id)
{
	sDiscarded.clear();
	return __real_fssh_cache_start_sub_transaction(cache, id);
}


/*!	The driver calls this for what it writes to the log. */
extern "C" fssh_status_t
__wrap_fssh_cache_next_block_in_transaction(void* cache, int32_t id,
	bool mainOnly, long* _cookie, fssh_off_t* _blockNumber, void** _data,
	void** _unchangedData)
{
	fssh_status_t status = __real_fssh_cache_next_block_in_transaction(cache,
		id, mainOnly, _cookie, _blockNumber, _data, _unchangedData);
	if (status == FSSH_B_OK && !mainOnly && _blockNumber != NULL
		&& sDiscarded.count(*_blockNumber) != 0) {
		printf("r5ext2: the log gets the old contents of block %lld, which has "
			"data now\n", (long long)*_blockNumber);
	}
	return status;
}


static fssh_status_t
set_size(int fd, fssh_off_t size)
{
	struct fssh_stat stat;
	memset(&stat, 0, sizeof(stat));
	stat.fssh_st_size = size;
	return FSShell::_kern_write_stat(fd, NULL, false, &stat, sizeof(stat),
		FSSH_B_STAT_SIZE);
}


static fssh_status_t
cut(const std::string& how, fssh_off_t newSize)
{
	int openMode = FSSH_O_RDWR;
	if (how == "first" || how == "error")
		openMode |= FSSH_O_CREAT;
	else if (how == "open")
		openMode |= FSSH_O_TRUNC;
	else if (how == "create")
		openMode |= FSSH_O_CREAT | FSSH_O_TRUNC;

	int fd = open_stream(openMode);
	if (fd < 0)
		return fd;

	fssh_status_t status = FSSH_B_OK;
	if (how == "size") {
		struct fssh_stat stat;
		memset(&stat, 0, sizeof(stat));
		stat.fssh_st_size = newSize;
		status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
			sizeof(stat), FSSH_B_STAT_SIZE);
	} else if (how != "open" && how != "create") {
		sFailWrite = true;
		sWriteError = how == "error" ? FSSH_B_IO_ERROR : FSSH_B_OK;
		sOtherWrite = how == "behind" || how == "after";
		sOtherWriteStart = how == "after" ? kFileSize - kPageSize : 0;
		// (one page less than the other write)
		write_stream(fd, 'O', newSize, kFileSize - kPageSize - newSize);
		sFailWrite = false;
	}
	FSShell::_kern_close(fd);
	return status;
}


/*!	Makes a file with one page of X, and gives it to the page writer. */
static fssh_status_t
add_other_file(const std::string& path)
{
	int fd = FSShell::_kern_open(-1, path.c_str(), FSSH_O_RDWR | FSSH_O_CREAT,
		0644);
	if (fd < 0)
		return fd;
	fssh_status_t status = write_stream(fd, 'X', 0, kPageSize);
	void* node;
	if (status == FSSH_B_OK)
		status = FSShell::vfs_get_vnode_from_fd(fd, true, &node);
	if (status == FSSH_B_OK)
		sOtherNodes.push_back(node);
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
check_content(int fd, char letter, fssh_size_t size, const char* what)
{
	std::vector<char> data(size + 1);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, data.data(), data.size());
	fssh_size_t wrong = 0;
	for (fssh_ssize_t i = 0; i < bytes; i++)
		wrong += data[i] != letter;
	if (bytes == (fssh_ssize_t)size && wrong == 0)
		return FSSH_B_OK;
	printf("r5cut: %lld bytes in the %s, %lld of them wrong\n",
		(long long)bytes, what, (long long)wrong);
	return FSSH_B_BAD_DATA;
}


static fssh_status_t
check_denied()
{
	int fd = open_stream(FSSH_O_RDONLY);
	if (fd < 0)
		return fd;
	struct fssh_stat stat;
	memset(&stat, 0, sizeof(stat));
	sUser = 1000;
	fssh_status_t status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
		sizeof(stat), FSSH_B_STAT_SIZE);
	sUser = 0;
	if (status == FSSH_B_OK) {
		printf("r5cut: a person who may only read the file cut it\n");
		status = FSSH_B_BAD_DATA;
	} else
		status = check_content(fd, 'O', kFileSize, "file");
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
check_after(int fd, fssh_off_t newSize)
{
	std::vector<char> data(kFileSize);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, data.data(), kFileSize);
	fssh_size_t wrong = 0;
	for (fssh_ssize_t i = 0; i < bytes; i++) {
		wrong += data[i] != (i < newSize ? 'O'
			: i < (fssh_ssize_t)(kFileSize - kPageSize) ? '\0' : 'N');
	}
	if (bytes == (fssh_ssize_t)kFileSize && wrong == 0)
		return FSSH_B_OK;
	printf("r5cut: %lld bytes in the file, %lld of them wrong\n",
		(long long)bytes, (long long)wrong);
	return FSSH_B_BAD_DATA;
}


static fssh_status_t
check_times(int fd, fssh_off_t newSize)
{
	const time_t kOld = 1000000000, kNotSet = 1100000000;
	struct fssh_stat stat;
	memset(&stat, 0, sizeof(stat));
	stat.fssh_st_mtim.tv_sec = stat.fssh_st_ctim.tv_sec = kOld;
	fssh_status_t status = FSShell::_kern_write_stat(fd, NULL, false, &stat,
		sizeof(stat), FSSH_B_STAT_MODIFICATION_TIME | FSSH_B_STAT_CHANGE_TIME);
	if (status != FSSH_B_OK)
		return status;

	stat.fssh_st_mtim.tv_sec = stat.fssh_st_ctim.tv_sec = kNotSet;
	stat.fssh_st_size = newSize;
	const time_t before = time(NULL);
	status = FSShell::_kern_write_stat(fd, NULL, false, &stat, sizeof(stat),
		FSSH_B_STAT_SIZE);
	if (status == FSSH_B_OK) {
		status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
			sizeof(stat));
	}
	if (status != FSSH_B_OK)
		return status;
	if (stat.fssh_st_mtim.tv_sec < before - 2) {
		printf("r5cut: the modification time is %lld\n",
			(long long)stat.fssh_st_mtim.tv_sec);
		status = FSSH_B_BAD_DATA;
	}
	if (stat.fssh_st_ctim.tv_sec < before - 2) {
		printf("r5cut: the change time is %lld\n",
			(long long)stat.fssh_st_ctim.tv_sec);
		status = FSSH_B_BAD_DATA;
	}
	return status;
}


static fssh_status_t
check_link(fssh_off_t newSize)
{
	fssh_status_t status = FSShell::_kern_create_symlink(-1, sPath.c_str(),
		"target", 0777);
	if (status != FSSH_B_OK) {
		// NTFS can't make one.
		sIsLink = true;
		int fd = FSShell::_kern_open(-1, sPath.c_str(),
			FSSH_O_RDWR | FSSH_O_CREAT, 0644);
		if (fd < 0)
			return fd;
		FSShell::_kern_close(fd);
	}
	struct fssh_stat stat;
	status = FSShell::_kern_read_stat(-1, sPath.c_str(), false, &stat,
		sizeof(stat));
	if (status != FSSH_B_OK || !FSSH_S_ISLNK(stat.fssh_st_mode)) {
		printf("r5cut: there is no symbolic link\n");
		return FSSH_B_ERROR;
	}
	stat.fssh_st_size = newSize;
	if (FSShell::_kern_write_stat(-1, sPath.c_str(), false, &stat,
			sizeof(stat), FSSH_B_STAT_SIZE) == FSSH_B_OK) {
		printf("r5cut: a symbolic link got another size\n");
		return FSSH_B_BAD_DATA;
	}
	return FSSH_B_OK;
}


static fssh_status_t
check_sync(int fd, const std::string& how)
{
	void* node;
	fssh_status_t status = FSShell::vfs_get_vnode_from_fd(fd, true, &node);
	if (status != FSSH_B_OK)
		return status;
	sSyncFD = fd;
	sSyncNode = (FSShell::vnode*)node;
	status = how == "fsync"
		? FSShell::_kern_fsync(fd) : FSShell::_kern_sync();
	if (sSyncCutter.joinable()) {
		run_or_stop([] { sSyncCutter.join(); },
			"the thread that cuts the file did not end");
		if (status == FSSH_B_OK)
			status = sSyncCutterStatus;
	} else {
		printf("r5cut: the file was not written\n");
		status = FSSH_B_ERROR;
	}
	sSyncNode = NULL;
	FSShell::vfs_put_vnode(node);
	return status != FSSH_B_OK ? status : check_content(fd, 'O', 0, "file");
}


static fssh_status_t
check_gap(int fd, const std::string& how, fssh_off_t oldSize)
{
	fssh_status_t otherStatus = FSSH_B_OK;
	sDuringZeros = [&] {
		int other = open_stream(how == "gap" ? FSSH_O_WRONLY
			: FSSH_O_RDWR | FSSH_O_TRUNC);
		otherStatus = other < 0 ? other : FSSH_B_OK;
		if (otherStatus == FSSH_B_OK && how == "gap") {
			otherStatus = write_stream(other, 'N', kFileSize - kPageSize,
				kPageSize);
		}
		if (other >= 0)
			FSShell::_kern_close(other);
	};
	fssh_status_t status = FSSH_B_OK;
	run_or_stop([&] { status = set_size(fd, kFileSize); },
		"setting a larger size did not end");
	if (!sOtherWriter.joinable()) {
		sDuringZeros = nullptr;
		printf("r5cut: no zeros were written\n");
		return FSSH_B_ERROR;
	}
	run_or_stop([] { sOtherWriter.join(); }, "the other thread did not end");
	if (status == FSSH_B_OK)
		status = otherStatus;
	if (status != FSSH_B_OK)
		return status;
	return how == "gap" ? check_after(fd, oldSize)
		: check_content(fd, 'O', 0, "file");
}


/*!	The size that the file system has, and that of the file cache. */
static fssh_status_t
check_sizes(int fd, fssh_size_t size)
{
	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(fd, NULL, false, &stat,
		sizeof(stat));
	if (status == FSSH_B_OK && stat.fssh_st_size != (fssh_off_t)size) {
		printf("r5cut: the size is %lld, not %lld\n",
			(long long)stat.fssh_st_size, (long long)size);
		status = FSSH_B_BAD_DATA;
	}
	return status != FSSH_B_OK ? status
		: check_content(fd, 'O', size, "file");
}


static fssh_status_t
check_append(int fd, const std::string& how, fssh_off_t oldSize)
{
	const fssh_size_t kMore = 100, kLater = 1000;
	const bool isHalf = how == "half";
	sFailWrite = how == "append";
	sFailZeros = how == "zeros" || how == "zeroswrite";
	sWriteHalf = isHalf;
	sWriteError = FSSH_B_BAD_ADDRESS;
	fssh_status_t status = how == "zeros" ? set_size(fd, kMore)
		: write_stream(fd, 'N', how == "zeroswrite" ? kMore : oldSize, kMore);
	sFailWrite = sFailZeros = sWriteHalf = false;
	if (status == FSSH_B_OK) {
		printf("r5cut: no error for a write that failed\n");
		return FSSH_B_BAD_DATA;
	}

	const fssh_off_t newSize = isHalf ? oldSize + kMore / 2 : oldSize;
	struct fssh_stat stat;
	status = FSShell::_kern_read_stat(fd, NULL, false, &stat, sizeof(stat));
	if (status == FSSH_B_OK && stat.fssh_st_size != newSize) {
		printf("r5cut: the size is %lld, not %lld\n",
			(long long)stat.fssh_st_size, (long long)newSize);
		return FSSH_B_BAD_DATA;
	}
	if (status == FSSH_B_OK && !isHalf)
		status = check_sizes(fd, oldSize);
	if (status == FSSH_B_OK)
		status = set_size(fd, kLater);
	if (status != FSSH_B_OK)
		return status;

	std::vector<char> data(kLater);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, data.data(), kLater);
	fssh_size_t wrong = 0;
	for (fssh_ssize_t i = 0; i < bytes; i++)
		wrong += data[i] != (i < oldSize ? 'O' : i < newSize ? 'N' : '\0');
	if (bytes == (fssh_ssize_t)kLater && wrong == 0)
		return FSSH_B_OK;
	printf("r5cut: %lld bytes in the longer file, %lld of them wrong\n",
		(long long)bytes, (long long)wrong);
	return FSSH_B_BAD_DATA;
}


static fssh_status_t
check_both(int fd, fssh_off_t oldSize)
{
	const int kThreads = 4, kPieces = 60;
	auto length = [](int thread, int piece) {
		return (fssh_size_t)(1 + (piece * 137 + thread * 61) % 700);
	};
	std::atomic<fssh_status_t> threadStatus(FSSH_B_OK);
	run_or_stop([&] {
		std::vector<std::thread> threads;
		for (int thread = 0; thread < kThreads; thread++) {
			threads.emplace_back([&, thread] {
				int end = open_stream(FSSH_O_WRONLY | FSSH_O_APPEND);
				fssh_status_t status = end < 0 ? end : FSSH_B_OK;
				for (int i = 0; status == FSSH_B_OK && i < kPieces; i++) {
					status = write_stream(end, 'a' + thread, 0,
						length(thread, i));
				}
				if (end >= 0)
					FSShell::_kern_close(end);
				if (status != FSSH_B_OK)
					threadStatus = status;
			});
		}
		for (std::thread& thread : threads)
			thread.join();
	}, "the threads that append did not end");
	if (threadStatus != FSSH_B_OK)
		return threadStatus;

	fssh_size_t total = oldSize;
	for (int thread = 0; thread < kThreads; thread++) {
		for (int i = 0; i < kPieces; i++)
			total += length(thread, i);
	}
	std::vector<char> data(total + 1);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, data.data(), data.size());
	if (bytes != (fssh_ssize_t)total) {
		printf("r5cut: %lld bytes in the file, not %lld\n", (long long)bytes,
			(long long)total);
		return FSSH_B_BAD_DATA;
	}
	for (fssh_off_t i = 0; i < oldSize; i++) {
		if (data[i] != 'O') {
			printf("r5cut: what was in the file has changed\n");
			return FSSH_B_BAD_DATA;
		}
	}
	// A thread writes its pieces in order, so the next one is known.
	int next[kThreads] = {};
	for (fssh_size_t at = oldSize; at < total;) {
		const int thread = data[at] - 'a';
		if (thread < 0 || thread >= kThreads || next[thread] == kPieces) {
			printf("r5cut: no piece starts at %lld\n", (long long)at);
			return FSSH_B_BAD_DATA;
		}
		const fssh_size_t end = at + length(thread, next[thread]++);
		for (; at < end; at++) {
			if (at >= total || data[at] != 'a' + thread) {
				printf("r5cut: a piece is cut at %lld\n", (long long)at);
				return FSSH_B_BAD_DATA;
			}
		}
	}
	return FSSH_B_OK;
}


static fssh_status_t
check_disk(int fd, const std::string& how, fssh_off_t size)
{
	const bool isKept = how == "diskkept" || how == "disksizekept";
	const bool isOpen = how == "disk" || how == "diskkept";
	sFailAfterAccess = isOpen;
	sFailBlocks = !sFailAfterAccess;
	fssh_status_t status;
	int cutFD = -1;
	if (isOpen)
		status = cutFD = open_stream(FSSH_O_RDWR | FSSH_O_TRUNC);
	else if (how != "diskgrow")
		status = set_size(fd, size);
	else
		status = write_stream(fd, 'N', size, 10);
	sFailBlocks = false;
	sFailAfterAccess = false;
	if (cutFD >= 0)
		FSShell::_kern_close(cutFD);
	if (status >= 0) {
		printf("r5cut: no error for a disk that cannot be written\n");
		return FSSH_B_BAD_DATA;
	}
	return check_sizes(fd, isKept ? kFileSize : size);
}


static fssh_status_t
cut_and_check(int fd, const std::string& how, fssh_off_t newSize)
{
	sPlaying = true;
	sGrewTooEarly = false;
	fssh_status_t status = cut(how, newSize);

	bool shorter = sCutCache != NULL || sGrower.joinable();
	if (sOtherWriter.joinable())
		run_or_stop([] { sOtherWriter.join(); }, "the other write did not end");
	else if (status == FSSH_B_OK && !shorter) {
		printf("r5cut: the file did not get shorter\n");
		status = FSSH_B_ERROR;
	}

	// (with "error", the attribute is gone)
	int newFD = -1;
	const bool otherWrite = how == "behind" || how == "after";
	if (status == FSSH_B_OK && !otherWrite) {
		newFD = open_or_create();
		status = newFD < 0 ? newFD : write_stream(newFD, 'N', 0, kFileSize);
	}
	if (sGrower.joinable()) {
		run_or_stop([] { sGrower.join(); }, "the other thread did not end");
		if (status == FSSH_B_OK)
			status = sGrowerStatus;
	}
	if (sCutCache != NULL) {
		run_or_stop(write_old_pages, "the old pages could not be written");
		forget_old_pages();
	}
	sPlaying = false;

	if (status == FSSH_B_OK)
		status = how == "after" ? check_after(fd, newSize)
			: check_content(newFD >= 0 ? newFD : fd, 'N', kFileSize, "file");
	if (newFD >= 0)
		FSShell::_kern_close(newFD);
	if (sGrewTooEarly) {
		printf("r5cut: the file grew before the wait was over\n");
		status = FSSH_B_BAD_DATA;
	}
	return status;
}


/*!	Whether the block bitmap on the disk has a block of BFS as used. */
static bool
is_block_used(fssh_vnode_id block)
{
	FSShell::_kern_sync();
	unsigned char bits = 0;
	FILE* image = fopen("volume.img", "rb");
	if (image != NULL) {
		// The bitmap starts in the second block, which has 2048 bytes
		// (make_volume() in removed_pages.py).
		fseek(image, 2048 + (long)(block / 8), SEEK_SET);
		if (fread(&bits, 1, 1, image) != 1)
			bits = 0;
		fclose(image);
	}
	return (bits & (1 << (block % 8))) != 0;
}


/*!	See "aborted", "late" and "link" above. */
static fssh_status_t
check_aborted(const std::string& how, const std::string& lowerPath)
{
	sPlaying = true;
	fssh_status_t status;
	if (how == "link") {
		sFailWrite = true;
		sWriteError = FSSH_B_IO_ERROR;
		std::string target;
		while (target.size() < 500)
			target += "folder/";
		status = FSShell::_kern_create_symlink(-1, (sPath + "-link").c_str(),
			target.c_str(), 0777);
	} else {
		int fd = open_stream(FSSH_O_RDWR | FSSH_O_CREAT);
		if (fd < 0)
			return fd;
		sFailWrite = how == "aborted";
		sWriteError = FSSH_B_IO_ERROR;
		sFailBlocksAfterWrite = how == "late";
		status = write_stream(fd, 'O', 0, kFileSize);
		FSShell::_kern_close(fd);
	}
	sFailWrite = sFailBlocks = sFailBlocksAfterWrite = false;
	if (status == FSSH_B_OK || sCutNode == NULL) {
		printf("r5cut: nothing was aborted: %s\n", fssh_strerror(status));
		return FSSH_B_ERROR;
	}
	const fssh_vnode_id abortedNode = sNewNode;

	// BFS takes the first block of the largest free range, which it remembers.
	// It forgets that when the block before it gets free, and then it starts
	// at the lowest block that was freed. A freed block can only be used once
	// the log is past it, so there is a sync() first.
	std::vector<int> files;
	bool isReused = false;
	auto addFile = [&](const std::string& name) {
		int fd = FSShell::_kern_open(-1, (sPath + name).c_str(),
			FSSH_O_RDWR | FSSH_O_CREAT, 0644);
		if (fd < 0)
			return (fssh_status_t)fd;
		isReused |= sNewNode == abortedNode;
		files.push_back(fd);
		return FSSH_B_OK;
	};
	status = addFile("-last");
	if (status == FSSH_B_OK) {
		FSShell::_kern_close(files.back());
		files.clear();
		status = FSShell::_kern_unlink(-1, (sPath + "-last").c_str());
	}
	if (status == FSSH_B_OK)
		status = FSShell::_kern_unlink(-1, lowerPath.c_str());
	if (status == FSSH_B_OK)
		status = FSShell::_kern_sync();
	for (int i = 0; i < 20 && status == FSSH_B_OK; i++)
		status = addFile("-new" + std::to_string(i));
	for (int fd : files) {
		if (status == FSSH_B_OK)
			status = write_stream(fd, 'N', 0, kPageSize);
	}
	run_or_stop(write_old_pages, "the old pages could not be written");
	if (status == FSSH_B_OK && sOldPageWrites != 0) {
		printf("r5cut: pages of an inode that is gone were written\n");
		status = FSSH_B_BAD_DATA;
	}
	if (status == FSSH_B_OK && isReused) {
		printf("r5cut: a file got the inode that the page writer still has\n");
		status = FSSH_B_BAD_DATA;
	}

	// The page writer lets go while another transaction has the journal, and
	// that one could be waiting for the old inode to go.
	if (status == FSSH_B_OK)
		status = addFile("-holder");
	if (status == FSSH_B_OK) {
		int fd = FSShell::_kern_create_attr(files.back(), "R5:holder",
			FSSH_B_RAW_TYPE, FSSH_O_RDWR | FSSH_O_CREAT);
		sForgetDuringWrite = true;
		status = fd < 0 ? fd : write_stream(fd, 'N', 0, kFileSize);
		sForgetDuringWrite = false;
		if (fd >= 0)
			FSShell::_kern_close(fd);
		FSShell::_kern_close(files.back());
		files.pop_back();
	}
	if (status == FSSH_B_OK && (isReused || sCutNode != NULL)) {
		printf("r5cut: the page writer did not let go during the write\n");
		status = FSSH_B_ERROR;
	}
	forget_old_pages();
	sPlaying = false;

	// Now the block of the old inode can be used. BFS has to look for it again,
	// see above. Other free blocks can come first: that depends on what the
	// cases before this one left.
	if (status == FSSH_B_OK)
		status = addFile("-last");
	if (status == FSSH_B_OK) {
		FSShell::_kern_close(files.back());
		files.pop_back();
		status = FSShell::_kern_unlink(-1, (sPath + "-last").c_str());
	}
	if (status == FSSH_B_OK)
		status = FSShell::_kern_unlink(-1, (lowerPath + "2").c_str());
	if (status == FSSH_B_OK)
		status = FSShell::_kern_sync();
	int reuseFiles = 0;
	while (status == FSSH_B_OK && !isReused && reuseFiles < 50) {
		status = addFile("-reuse" + std::to_string(reuseFiles++));
		if (status == FSSH_B_OK)
			status = write_stream(files.back(), 'N', 0, kPageSize);
	}
	// (the folder or an attribute can have got it as well)
	if (status == FSSH_B_OK && !isReused && !is_block_used(abortedNode)) {
		printf("r5cut: the block of the old inode was not used again\n");
		status = FSSH_B_BAD_DATA;
	}
	for (int fd : files) {
		if (status == FSSH_B_OK)
			status = check_content(fd, 'N', kPageSize, "new file");
		FSShell::_kern_close(fd);
	}
	return status;
}


/*!	See "writer" and "rename" above. */
static fssh_status_t
check_writer(const std::string& how)
{
	fssh_status_t status = FSSH_B_OK;
	const std::string longPath = sPath + std::string(200, 'l');
	if (how == "rename") {
		status = add_other_file(longPath);
		if (status != FSSH_B_OK)
			return status;
		// Fill what is left behind the inode, with several attributes.
		int file = FSShell::_kern_open(-1, sPath.c_str(), FSSH_O_RDWR, 0);
		if (file < 0)
			return file;
		for (int i = 0; i < 4 && status == FSSH_B_OK; i++) {
			int fd = FSShell::_kern_create_attr(file,
				("small" + std::to_string(i)).c_str(), FSSH_B_RAW_TYPE,
				FSSH_O_RDWR | FSSH_O_CREAT);
			status = fd < 0 ? fd : write_stream(fd, 's', 0, 400);
			if (fd >= 0)
				FSShell::_kern_close(fd);
		}
		FSShell::_kern_close(file);
		if (status != FSSH_B_OK)
			return status;
		sWritePages = true;
		status = FSShell::_kern_rename(-1, sPath.c_str(), -1,
			longPath.c_str());
		sWritePages = false;
		if (status == FSSH_B_OK) {
			status = FSShell::_kern_rename(-1, longPath.c_str(), -1,
				sPath.c_str());
		}
	} else {
		int fd = open_stream(FSSH_O_RDWR | FSSH_O_CREAT);
		if (fd < 0)
			return fd;
		sWritePages = true;
		status = write_stream(fd, 'N', kPageSize, kFileSize - kPageSize);
		sWritePages = false;
		if (status == FSSH_B_OK)
			status = write_stream(fd, 'N', 0, kPageSize);
		if (status == FSSH_B_OK)
			status = check_content(fd, 'N', kFileSize, "attribute");
		FSShell::_kern_close(fd);
	}
	if (status == FSSH_B_OK && sPagesWrittenMeanwhile == 0) {
		printf("r5cut: nothing was written to the file cache\n");
		status = FSSH_B_ERROR;
	}
	sPagesWrittenMeanwhile = 0;
	return status;
}


/*!	See "publish" above. */
static fssh_status_t
check_publish()
{
	const std::string path = sPath + "-new";
	for (int i = 0; i < 4; i++) {
		sFailPublish = i < 2;
		sRemoveUnpublished = i == 0;
		sNamesAdded = 0;
		int fd = FSShell::_kern_open(-1, path.c_str(),
			FSSH_O_RDWR | FSSH_O_CREAT | (i < 3 ? FSSH_O_EXCL : 0), 0644);
		sFailPublish = false;
		if (fd >= 0)
			FSShell::_kern_close(fd);
		if ((fd >= 0) != (i > 1)) {
			printf("r5cut: making a file, try %d: %s\n", i + 1,
				fssh_strerror(fd < 0 ? fd : FSSH_B_OK));
			return FSSH_B_ERROR;
		}
		if (fd < 0 && sNamesAdded != 0) {
			printf("r5cut: the entry cache got a file that is not there\n");
			return FSSH_B_ERROR;
		}
	}

	// A folder has a tree that holds the node as well.
	const std::string folder = sPath + "-folder";
	for (int i = 0; i < 3; i++) {
		sFailPublish = i < 2;
		sRemoveUnpublished = i == 0;
		fssh_status_t status = FSShell::_kern_create_dir(-1, folder.c_str(),
			0755);
		sFailPublish = false;
		if ((status == FSSH_B_OK) != (i == 2)) {
			printf("r5cut: making a folder, try %d: %s\n", i + 1,
				fssh_strerror(status));
			return FSSH_B_ERROR;
		}
	}
	return FSSH_B_OK;
}


/*!	See "nocache" above. */
static fssh_status_t
check_no_file_cache()
{
	const std::string path = sPath + "-link";
	std::string target;
	while (target.size() < 500)
		target += "folder/";
	for (bool fails : { true, false }) {
		sNoFileCache = fails;
		fssh_status_t status = FSShell::_kern_create_symlink(-1, path.c_str(),
			target.c_str(), 0777);
		sNoFileCache = false;
		if (status != (fails ? FSSH_B_NO_MEMORY : FSSH_B_OK)) {
			printf("r5cut: making the link %s: %s\n",
				fails ? "without memory" : "again", fssh_strerror(status));
			return FSSH_B_ERROR;
		}
	}
	return FSSH_B_OK;
}


/*!	See "second" above. */
static fssh_status_t
check_second()
{
	const std::string path = sPath + "-new";
	fssh_fs_volume* volume = NULL;
	fssh_fs_vnode node = {};
	void* cookie = NULL;
	fssh_status_t status = FSSH_B_ERROR;
	sWhenNameIsKnown = [&] {
		// The shell has no entry cache, so this goes past its VFS.
		volume = sNewVolume;
		node = sNewVnode;
		void* privateNode;
		status = fssh_get_vnode(volume, sNewNode, &privateNode);
		if (status == FSSH_B_OK)
			status = (node.ops->open)(volume, &node, FSSH_O_RDWR, &cookie);
				// (open and close are macros)
		sFailEndOfTransaction = true;
	};
	int fd = FSShell::_kern_open(-1, path.c_str(),
		FSSH_O_RDWR | FSSH_O_CREAT | FSSH_O_EXCL, 0644);
	const fssh_vnode_id id = sNewNode;
	if (fd != FSSH_B_NO_MEMORY || status != FSSH_B_OK) {
		printf("r5cut: a file whose transaction fails: %s, opened: %s\n",
			fssh_strerror(fd < 0 ? fd : FSSH_B_OK), fssh_strerror(status));
		return FSSH_B_ERROR;
	}

	sBlocksChanged = 0;
	std::vector<char> old(kFileSize, 'O');
	for (const char* what : { "first", "second" }) {
		fssh_size_t length = kFileSize;
		if (node.ops->write(volume, &node, cookie, 0, old.data(), &length)
				== FSSH_B_OK || length != 0) {
			printf("r5cut: the %s write to a file that does not exist\n", what);
			status = FSSH_B_BAD_DATA;
		}
	}
	struct fssh_stat stat = {};
	stat.fssh_st_size = 2 * kFileSize;
	if (node.ops->write_stat(volume, &node, &stat, FSSH_B_STAT_SIZE)
			== FSSH_B_OK) {
		printf("r5cut: a file that does not exist got a size\n");
		status = FSSH_B_BAD_DATA;
	}

	void* attribute;
	if (node.ops->open_attr(volume, &node, "R5:none", FSSH_O_RDONLY,
			&attribute) == FSSH_B_OK) {
		printf("r5cut: a file that does not exist has an attribute\n");
		status = FSSH_B_BAD_DATA;
	}
	run_or_stop([&] {
		void* other;
		node.ops->open_attr(volume, &node, "R5:none", FSSH_O_RDONLY, &other);
	}, "a failed look for an attribute keeps a lock");
	if (sBlocksChanged != 0) {
		printf("r5cut: %d blocks were changed for a file that does not exist\n",
			sBlocksChanged);
		status = FSSH_B_BAD_DATA;
	}

	// This one gets the blocks.
	const std::string nextPath = sPath + "-next";
	fd = FSShell::_kern_open(-1, nextPath.c_str(), FSSH_O_RDWR | FSSH_O_CREAT,
		0644);
	fssh_status_t nextStatus = fd < 0 ? fd
		: write_stream(fd, 'N', 0, kFileSize);
	if (nextStatus == FSSH_B_OK)
		nextStatus = FSShell::_kern_fsync(fd);

	sBlocksChanged = 0;
	(node.ops->close)(volume, &node, cookie);
	node.ops->free_cookie(volume, &node, cookie);
	fssh_put_vnode(volume, id);
	if (sBlocksChanged != 0) {
		printf("r5cut: closing a file that does not exist changed %d blocks\n",
			sBlocksChanged);
		status = FSSH_B_BAD_DATA;
	}
	if (nextStatus == FSSH_B_OK)
		nextStatus = check_content(fd, 'N', kFileSize, "next file");
	if (fd >= 0)
		FSShell::_kern_close(fd);
	return status != FSSH_B_OK ? status : nextStatus;
}


static fssh_status_t
command_cut(int argc, const char* const* argv)
{
	if (argc != 5)
		return FSSH_B_BAD_VALUE;

	sInCommand = true;
	sPath = argv[1];
	sAttribute = argv[2];
	const std::string how = argv[3];
	const fssh_off_t newSize = atoll(argv[4]);

	const std::string otherPath = sPath + "-other";
	const std::string lowerPath = sPath + "-lower";
	const bool isAborted = how == "aborted" || how == "late"
		|| (how == "link" && newSize == 0);
	const bool isWriter = how == "writer" || how == "rename";
	fssh_status_t status = FSSH_B_OK;
	for (const char* end : { "", "2" }) {
		if (!isAborted || status != FSSH_B_OK)
			break;
		int lower = FSShell::_kern_open(-1, (lowerPath + end).c_str(),
			FSSH_O_RDWR | FSSH_O_CREAT, 0644);
		status = lower < 0 ? lower : FSSH_B_OK;
		if (lower >= 0)
			FSShell::_kern_close(lower);
	}
	if (status == FSSH_B_OK)
		status = add_other_file(otherPath);
	if (status == FSSH_B_OK && sAttribute != "-")
		status = add_other_file(sPath);

	int fd = -1;
	if (status == FSSH_B_OK && how != "first" && how != "error"
		&& how != "link" && !isAborted && !isWriter) {
		fd = open_stream(FSSH_O_RDWR | FSSH_O_CREAT);
		status = fd < 0 ? fd : write_stream(fd, 'O', 0,
			how == "undo" || how == "behind" || how == "after"
				|| how == "gap" || how == "gapcut" || how == "append"
				|| how == "half" || how == "zeros" || how == "zeroswrite"
				|| how == "both" || how == "diskgrow" ? newSize : (fssh_off_t)kFileSize);
	}
	if (status == FSSH_B_OK) {
		if (isAborted)
			status = check_aborted(how, lowerPath);
		else if (isWriter)
			status = check_writer(how);
		else if (how == "publish")
			status = check_publish();
		else if (how == "nocache")
			status = check_no_file_cache();
		else if (how == "second")
			status = check_second();
		else if (how == "denied")
			status = check_denied();
		else if (how == "times")
			status = check_times(fd, newSize);
		else if (how == "link")
			status = check_link(newSize);
		else if (how == "fsync" || how == "sync")
			status = check_sync(fd, how);
		else if (how == "gap" || how == "gapcut")
			status = check_gap(fd, how, newSize);
		else if (how == "append" || how == "half" || how == "zeros"
			|| how == "zeroswrite")
			status = check_append(fd, how, newSize);
		else if (how == "both")
			status = check_both(fd, newSize);
		else if (how.compare(0, 4, "disk") == 0)
			status = check_disk(fd, how, newSize);
		else
			status = cut_and_check(fd, how, newSize);
	}
	if (fd >= 0)
		FSShell::_kern_close(fd);

	for (void* node : sOtherNodes)
		FSShell::vfs_put_vnode(node);
	sOtherNodes.clear();
	for (const std::string& path : { otherPath, sPath }) {
		if (status != FSSH_B_OK || (path == sPath && sAttribute == "-"))
			break;
		fd = FSShell::_kern_open(-1, path.c_str(), FSSH_O_RDONLY, 0);
		status = fd < 0 ? fd : check_content(fd, 'X', kPageSize, "other file");
		if (fd >= 0)
			FSShell::_kern_close(fd);
	}
	sInCommand = false;
	return status;
}


/*!	Reads the target of a file on NTFS that only seems to be a link. The driver
	finds out without a call that sets errno, and still has to give an error.
*/
static fssh_status_t
command_no_link(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;

	sIsLink = true;
	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(-1, argv[1], false, &stat,
		sizeof(stat));
	char buffer[FSSH_B_PATH_NAME_LENGTH];
	fssh_size_t size = sizeof(buffer);
	errno = 0;
	if (status == FSSH_B_OK)
		status = FSShell::_kern_read_link(-1, argv[1], buffer, &size);
	sIsLink = false;
	return status;
}


static struct RegisterCutCommand {
	RegisterCutCommand()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_cut, "r5cut", "cut a file with old pages on their way",
			command_no_link, "r5nolink", "read the target of a file",
			NULL);
	}
} sRegisterCutCommand;
