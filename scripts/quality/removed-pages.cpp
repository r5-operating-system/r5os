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
	  still has every page behind the new end.
	- fssh_file_cache_wait_for_removed_pages(): the page writer writes them now,
	  in a thread of its own. If that does not end, the caller holds a lock that
	  the write needs. Another thread tries to make the file longer, which must
	  not work before the wait is over.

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
		undo	a write that grows the file and then fails
*/


#include "compatibility.h"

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
#include <future>
#include <mutex>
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

}


extern "C" fssh_status_t __real_fssh_file_cache_set_size(void* cacheRef,
	fssh_off_t size);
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


static const fssh_size_t kPageSize = 4096;
static const fssh_size_t kPages = 5;
static const fssh_size_t kFileSize = kPages * kPageSize;

static bool sPlaying;
	// between the first write of r5cut and its end
static thread_local bool sFailWrite;
	// writes to the file cache write nothing
static void* sCutCache;
	// the cache whose pages the page writer still has
static fssh_off_t sOldPages, sOldPagesEnd;
static std::thread::id sWaiter;
static std::atomic<bool> sWaiting, sGrewTooEarly;
static std::string sPath, sAttribute;
static std::thread sGrower;
static fssh_status_t sGrowerStatus;


// #pragma mark - threads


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
	return __real_fssh_delete_sem(id);
}


extern "C" fssh_status_t
__wrap_fssh_acquire_sem_etc(fssh_sem_id id, int32_t count, uint32_t flags,
	fssh_bigtime_t timeout)
{
	std::unique_lock<std::mutex> locker(sem_lock());
	if (flags != 0)
		return __real_fssh_acquire_sem_etc(id, count, flags, timeout);

	while (true) {
		fssh_status_t status = __real_fssh_acquire_sem_etc(id, count,
			FSSH_B_RELATIVE_TIMEOUT, 0);
		if (status != FSSH_B_WOULD_BLOCK)
			return status;
		sem_released().wait(locker);
	}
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


// #pragma mark - the page writer


static void
write_old_pages()
{
	std::vector<char> page(kPageSize, 'O');
	for (fssh_off_t offset = sOldPages; offset < sOldPagesEnd;
			offset += kPageSize) {
		fssh_iovec vec = { page.data(), kPageSize };
		fssh_size_t bytes = kPageSize;
		// Behind the end of the file this can fail, and that is fine.
		FSShell::vfs_write_pages(((FSShell::file_cache_ref*)sCutCache)->node,
			NULL, offset, &vec, 1, &bytes);
	}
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
			sOldPages = (size + kPageSize - 1) / kPageSize * kPageSize;
			sOldPagesEnd = oldSize;
		}
	}
	return __real_fssh_file_cache_set_size(cacheRef, size);
}


extern "C" void
__wrap_fssh_file_cache_wait_for_removed_pages(void* cacheRef)
{
	if (!sPlaying || cacheRef != sCutCache || sWaiting
			|| std::this_thread::get_id() != sWaiter) {
		return;
	}

	sWaiting = true;
	sGrower = std::thread([] {
		int fd = open_stream(FSSH_O_WRONLY);
		sGrowerStatus = fd < 0 ? fd : write_stream(fd, 'N', 0, kFileSize);
		if (fd >= 0)
			FSShell::_kern_close(fd);
	});
	// time for the other thread to get where it has to wait
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	run_or_stop(write_old_pages,
		"it waits with a lock held that writing a page needs");
	sWaiting = false;
	sCutCache = NULL;
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_write(void* cacheRef, fssh_off_t offset,
	const void* buffer, fssh_size_t* _size)
{
	if (sFailWrite && buffer != NULL) {
		*_size = 0;
		return FSSH_B_OK;
	}
	// No buffer means zeros. The file cache of the shell does not know that.
	std::vector<char> zeros;
	if (buffer == NULL) {
		zeros.resize(*_size);
		buffer = zeros.data();
	}
	return __real_fssh_file_cache_write(cacheRef, offset, buffer, _size);
}


static fssh_status_t
cut(const std::string& how, fssh_off_t newSize)
{
	int openMode = FSSH_O_RDWR;
	if (how == "open")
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
	} else if (how == "undo") {
		sFailWrite = true;
		write_stream(fd, 'O', newSize, kFileSize - newSize);
		sFailWrite = false;
	}
	FSShell::_kern_close(fd);
	return status;
}


static fssh_status_t
command_cut(int argc, const char* const* argv)
{
	if (argc != 5)
		return FSSH_B_BAD_VALUE;

	sPath = argv[1];
	sAttribute = argv[2];
	const std::string how = argv[3];
	const fssh_off_t newSize = atoll(argv[4]);

	int fd = open_stream(FSSH_O_RDWR | FSSH_O_CREAT);
	if (fd < 0)
		return fd;
	fssh_status_t status = write_stream(fd, 'O', 0,
		how == "undo" ? newSize : (fssh_off_t)kFileSize);
	if (status != FSSH_B_OK) {
		FSShell::_kern_close(fd);
		return status;
	}

	sPlaying = true;
	sCutCache = NULL;
	sWaiter = std::this_thread::get_id();
	sGrewTooEarly = false;
	status = cut(how, newSize);

	const bool waited = sGrower.joinable();
	if (waited) {
		run_or_stop([] { sGrower.join(); }, "the other thread did not end");
		if (status == FSSH_B_OK)
			status = sGrowerStatus;
	}
	const bool late = sCutCache != NULL;
	if (status == FSSH_B_OK && !waited && !late) {
		printf("r5cut: the file did not get shorter\n");
		status = FSSH_B_ERROR;
	}

	if (status == FSSH_B_OK)
		status = write_stream(fd, 'N', 0, kFileSize);
	if (late)
		run_or_stop(write_old_pages, "the old pages could not be written");
	sPlaying = false;
	sCutCache = NULL;

	std::vector<char> data(kFileSize + 1);
	fssh_ssize_t bytes = FSShell::_kern_read(fd, 0, data.data(), data.size());
	FSShell::_kern_close(fd);
	if (status != FSSH_B_OK)
		return status;

	fssh_size_t old = 0;
	for (fssh_ssize_t i = 0; i < bytes; i++)
		old += data[i] != 'N';
	if (bytes != (fssh_ssize_t)kFileSize || old != 0) {
		printf("r5cut: %lld bytes in the file, %lld of them old\n",
			(long long)bytes, (long long)old);
		status = FSSH_B_BAD_DATA;
	}
	if (sGrewTooEarly) {
		printf("r5cut: the file grew before the wait was over\n");
		status = FSSH_B_BAD_DATA;
	}
	return status;
}


static struct RegisterCutCommand {
	RegisterCutCommand()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_cut, "r5cut", "cut a file with old pages on their way",
			NULL);
	}
} sRegisterCutCommand;
