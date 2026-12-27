/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	A file cache that keeps the contents of files, for bfs_sizes.py.

	The file cache of bfs_shell writes everything at once. The one of R5 has it
	in memory for a while, and the log can be on the disk long before it. After
	"r5contents hold" the functions here do that, too (--wrap): the contents of
	files stay here until something asks to write them.

		r5contents hold				from now on
		r5contents page <file> <n>	the page writer writes this page
		r5contents fail <file>		the pages of this file cannot be written
		r5contents fail				all of them can be written again
		r5contents peek <file>		while a write makes a file longer, another
									program reads this one all the time, and
									every page is written and thrown out
		r5contents peeked <old>		how often, and fails when it ever read one of
									these letters, or less than was written
		r5contents late <file> <letter> <pos> <length> [cut]	another program
									writes this (and cuts the file first), while
									somebody waits for the contents
		r5contents during <file> <command...>	runs this command of the shell
									while somebody waits for the contents
		r5contents open <file> <other> [create]	cuts the file with O_TRUNC, and
									then comes fsync() of another one, before
									the close
		r5contents once <file>		adds 100 bytes with fsync(), and fails when
									that writes the contents more than once
		r5contents many <folder> <count>	makes so many files, saves the
									sizes, and makes one more each time that a
									file is written; tells how long it took
		r5contents trail <file> <letter> [other]	adds 100 bytes, with fsync()
									and then close(), as the kernel does while
									it shuts down. With another file, that one
									gets longer and gets the fsync().
		r5contents date <file>		the date of the file
		r5contents stop <file>		adds 100 bytes with fsync(), and then the
									power is gone
		r5contents told <file>		makes the file longer, with fsync() before
									the close, and fails when a program that
									watches it does not hear of it at the close

	A sync writes the contents before BFS is called, as in the kernel.
*/


#include "compatibility.h"

#include "fssh_errno.h"
#include "fssh_fcntl.h"
#include "fssh_fs_cache.h"
#include "fssh_fs_interface.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "fssh_string.h"

#include "fssh.h"
#include "syscalls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <vector>


namespace FSShell {
	// (syscalls.h has it with another argument)
	fssh_status_t	_kern_fsync(int fd);
}


static const fssh_off_t kPage = 4096;

typedef std::vector<char> page_data;

struct held_file {
	fssh_off_t						size;
	fssh_ino_t						id;
	bool							fails;
	std::map<fssh_off_t, page_data>	pages;
};

static std::map<void*, held_file> sFiles;
static bool sHold;
static std::string sPeekFile;
static int sPeeked;
static std::string sSeen;
static bool sPeekedShort;
static bool sPeeking;
static std::string sLateFile;
static char sLateLetter;
static fssh_off_t sLatePos;
static fssh_size_t sLateLength;
static bool sLateCut;
static std::vector<std::pair<fssh_ino_t, std::vector<std::string> > > sDuring;
static int sWritten;
static std::string sManyFolder;
static int sManyLeft;
static uint32_t sTold;
static bool sPowerCut;


extern "C" {
void* __real_fssh_file_cache_create(fssh_mount_id mountID,
	fssh_vnode_id vnodeID, fssh_off_t size);
void __real_fssh_file_cache_delete(void* ref);
fssh_status_t __real_fssh_file_cache_set_size(void* ref, fssh_off_t size);
fssh_status_t __real_fssh_file_cache_sync(void* ref);
fssh_status_t __real_fssh_file_cache_write_back(void* ref,
	struct PageWriteFailures* failures);
fssh_status_t __real_fssh_file_cache_read(void* ref, fssh_off_t offset,
	void* buffer, fssh_size_t* _size);
fssh_status_t __real_fssh_file_cache_write(void* ref, fssh_off_t offset,
	const void* buffer, fssh_size_t* _size);
}


extern "C" void*
__wrap_fssh_file_cache_create(fssh_mount_id mountID, fssh_vnode_id vnodeID,
	fssh_off_t size)
{
	void* ref = __real_fssh_file_cache_create(mountID, vnodeID, size);
	if (ref != NULL) {
		held_file& file = sFiles[ref];
		file.size = size;
		file.id = vnodeID;
		file.fails = false;
	}
	return ref;
}


extern "C" void
__wrap_fssh_file_cache_delete(void* ref)
{
	sFiles.erase(ref);
	__real_fssh_file_cache_delete(ref);
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_set_size(void* ref, fssh_off_t size)
{
	if (sFiles.count(ref) != 0) {
		held_file& file = sFiles[ref];
		file.size = size;
		std::map<fssh_off_t, page_data>::iterator page
			= file.pages.lower_bound(size - size % kPage);
		if (page != file.pages.end() && page->first < size) {
			memset(&page->second[size - page->first], 0,
				kPage - (size - page->first));
			++page;
		}
		file.pages.erase(page, file.pages.end());
	}
	return __real_fssh_file_cache_set_size(ref, size);
}


static fssh_status_t
write_page(void* ref, fssh_off_t offset)
{
	if (sFiles.count(ref) == 0 || sFiles[ref].pages.count(offset) == 0)
		return FSSH_B_OK;
	if (sFiles[ref].fails)
		return FSSH_B_IO_ERROR;

	page_data data = sFiles[ref].pages[offset];
	fssh_size_t size = data.size();
	fssh_status_t status = __real_fssh_file_cache_write(ref, offset,
		&data[0], &size);
	if (status == FSSH_B_OK)
		sFiles[ref].pages.erase(offset);
	return status;
}


static fssh_status_t
write_pages(void* ref)
{
	if (sFiles.count(ref) == 0)
		return FSSH_B_OK;

	fssh_status_t firstError = FSSH_B_OK;
	std::vector<fssh_off_t> offsets;
	const std::map<fssh_off_t, page_data>& pages = sFiles[ref].pages;
	for (std::map<fssh_off_t, page_data>::const_iterator page = pages.begin();
			page != pages.end(); ++page)
		offsets.push_back(page->first);
	for (size_t i = 0; i < offsets.size(); i++) {
		fssh_status_t status = write_page(ref, offsets[i]);
		if (firstError == FSSH_B_OK)
			firstError = status;
	}
	return firstError;
}


static fssh_status_t
write_all_pages()
{
	std::vector<void*> refs;
	for (std::map<void*, held_file>::iterator file = sFiles.begin();
			file != sFiles.end(); ++file)
		refs.push_back(file->first);
	fssh_status_t firstError = FSSH_B_OK;
	for (size_t i = 0; i < refs.size(); i++) {
		fssh_status_t status = write_pages(refs[i]);
		if (firstError == FSSH_B_OK)
			firstError = status;
	}
	return firstError;
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_sync(void* ref)
{
	fssh_status_t status = write_pages(ref);
	return status != FSSH_B_OK ? status : __real_fssh_file_cache_sync(ref);
}


static fssh_status_t
make_file(const std::string& folder, int number)
{
	const std::string path = folder + "/" + std::to_string(number);
	int fd = FSShell::_kern_open(-1, path.c_str(),
		FSSH_O_WRONLY | FSSH_O_CREAT | FSSH_O_TRUNC, 0644);
	if (fd < 0)
		return fd;
	const std::vector<char> data(100 + number % 100, 'm');
	fssh_ssize_t written = FSShell::_kern_write(fd, 0, &data[0], data.size());
	fssh_status_t closed = FSShell::_kern_close(fd);
	return written != (fssh_ssize_t)data.size() ? FSSH_B_ERROR : closed;
}


extern "C" fssh_status_t
__wrap_fssh_file_cache_write_back(void* ref,
	struct PageWriteFailures* failures)
{
	fssh_status_t status = write_pages(ref);
	sWritten++;
	static bool sMaking;
	if (sManyLeft > 0 && !sMaking) {
		// (this can write an older file that leaves the memory)
		sMaking = true;
		make_file(sManyFolder, sManyLeft--);
		sMaking = false;
	}
	for (size_t i = 0; sFiles.count(ref) != 0 && i < sDuring.size(); i++) {
		if (sDuring[i].first != sFiles[ref].id)
			continue;
		const std::vector<std::string> words = sDuring[i].second;
		sDuring.erase(sDuring.begin() + i);
		std::vector<const char*> argv;
		for (size_t j = 0; j < words.size(); j++)
			argv.push_back(words[j].c_str());
		FSShell::Command* command
			= FSShell::CommandManager::Default()->FindCommand(argv[0]);
		const fssh_status_t done = command != NULL
			? command->Do(argv.size(), &argv[0]) : FSSH_B_BAD_VALUE;
		printf("r5contents: %s during a write: %d\n", argv[0], (int)done);
		break;
	}
	if (!sLateFile.empty()) {
		// another program is faster than the caller
		std::string file;
		file.swap(sLateFile);
		int fd = FSShell::_kern_open(-1, file.c_str(),
			FSSH_O_RDWR | (sLateCut ? FSSH_O_TRUNC : 0), 0);
		if (fd >= 0) {
			std::vector<char> data(sLateLength, sLateLetter);
			FSShell::_kern_write(fd, sLatePos, &data[0], data.size());
			FSShell::_kern_close(fd);
			printf("r5contents: written late\n");
		}
	}
	return status != FSSH_B_OK ? status
		: __real_fssh_file_cache_write_back(ref, failures);
}


/*!	bfs-no-block.cpp calls this, like held_file_cache_write(). */
fssh_status_t
held_file_cache_read(void* ref, fssh_off_t offset,
	void* buffer, fssh_size_t* _size)
{
	fssh_status_t status = __real_fssh_file_cache_read(ref, offset,
		buffer, _size);
	if (status != FSSH_B_OK || sFiles.count(ref) == 0)
		return status;

	const fssh_off_t end = offset + *_size;
	const std::map<fssh_off_t, page_data>& pages = sFiles[ref].pages;
	for (std::map<fssh_off_t, page_data>::const_iterator page
				= pages.lower_bound(offset - offset % kPage);
			page != pages.end() && page->first < end; ++page) {
		const fssh_off_t from = std::max(page->first, offset);
		const fssh_off_t to = std::min(page->first + kPage, end);
		if (from < to) {
			memcpy((char*)buffer + (from - offset),
				&page->second[from - page->first], to - from);
		}
	}
	return status;
}


/*!	Another program reads the file that is written now. */
static void
peek()
{
	if (sPeekFile.empty() || sPeeking)
		return;

	sPeeking = true;
	int fd = FSShell::_kern_open(-1, sPeekFile.c_str(), FSSH_O_RDONLY, 0);
	if (fd >= 0) {
		std::vector<char> data(65536);
		fssh_off_t pos = 0;
		fssh_ssize_t bytes;
		while ((bytes = FSShell::_kern_read(fd, pos, &data[0], data.size()))
				> 0) {
			for (fssh_ssize_t i = 0; i < bytes; i++) {
				const char letter = data[i] == 0 ? '0' : data[i];
				if (sSeen.find(letter) == std::string::npos)
					sSeen += letter;
			}
			pos += bytes;
		}
		FSShell::_kern_close(fd);
		sPeeked++;
	}
	sPeeking = false;
}


/*!	Reads back what was just written, when it is only on the disk. */
static void
check_written(void* ref, fssh_off_t offset, const char* buffer,
	fssh_size_t size)
{
	std::vector<char> data(size);
	fssh_size_t length = size;
	if (held_file_cache_read(ref, offset, &data[0], &length)
			!= FSSH_B_OK || length != size
		|| memcmp(&data[0], buffer, size) != 0)
		sPeekedShort = true;
}


fssh_status_t
held_file_cache_write(void* ref, fssh_off_t offset,
	const void* _buffer, fssh_size_t* _size)
{
	if (!sHold || sFiles.count(ref) == 0)
		return __real_fssh_file_cache_write(ref, offset, _buffer, _size);

	const char* buffer = (const char*)_buffer;
	const fssh_off_t size = std::min((fssh_off_t)*_size,
		sFiles[ref].size - offset);
	if (offset < 0 || size <= 0) {
		*_size = 0;
		return FSSH_B_OK;
	}
	*_size = size;

	peek();
	for (fssh_off_t done = 0; done < size;) {
		const fssh_off_t pos = offset + done;
		const fssh_off_t start = pos - pos % kPage;
		const fssh_off_t length = std::min(start + kPage - pos, size - done);
		if (sFiles[ref].pages.count(start) == 0) {
			page_data page(kPage);
			if (length < kPage) {
				// the page is read first
				fssh_size_t bytes = kPage;
				fssh_status_t status = __real_fssh_file_cache_read(ref,
					start, &page[0], &bytes);
				if (status != FSSH_B_OK)
					return status;
			}
			sFiles[ref].pages[start] = page;
		}
		memcpy(&sFiles[ref].pages[start][pos - start], buffer + done, length);
		done += length;

		if (!sPeekFile.empty() && !sPeeking) {
			write_page(ref, start);
			check_written(ref, pos, buffer + done - length, length);
			if (done < size && (done / kPage) % 16 == 0)
				peek();
		}
	}
	return FSSH_B_OK;
}


extern "C" fssh_status_t __real_fssh_notify_stat_changed(fssh_mount_id device,
	fssh_vnode_id folder, fssh_vnode_id node, uint32_t fields);


extern "C" fssh_status_t
__wrap_fssh_notify_stat_changed(fssh_mount_id device, fssh_vnode_id folder,
	fssh_vnode_id node, uint32_t fields)
{
	if ((fields & FSSH_B_STAT_INTERIM_UPDATE) == 0)
		sTold |= fields;
	return __real_fssh_notify_stat_changed(device, folder, node, fields);
}


static fssh_status_t
print_date(const char* path)
{
	struct fssh_stat stat;
	fssh_status_t status = FSShell::_kern_read_stat(-1, path, false, &stat,
		sizeof(stat));
	if (status == FSSH_B_OK) {
		printf("r5contents: date %lld.%09ld\n",
			(long long)stat.fssh_st_mtim.tv_sec,
			(long)stat.fssh_st_mtim.tv_nsec);
	}
	return status;
}


/*!	Adds 100 bytes to the file. */
static fssh_status_t
add_and_sync(const char* path, char letter, const char* other = NULL)
{
	int fd = FSShell::_kern_open(-1, path,
		FSSH_O_WRONLY | FSSH_O_CREAT | FSSH_O_APPEND, 0644);
	if (fd < 0)
		return fd;
	const std::vector<char> data(100, letter);
	fssh_ssize_t written = FSShell::_kern_write(fd, -1, &data[0], data.size());
	fssh_status_t status = other != NULL ? add_and_sync(other, letter)
		: FSShell::_kern_fsync(fd);
	sTold = 0;
	if (sPowerCut) {
		print_date(path);
		fflush(NULL);
		_exit(0);
	}
	fssh_status_t closed = FSShell::_kern_close(fd);
	if (written != (fssh_ssize_t)data.size())
		return FSSH_B_ERROR;
	return status != FSSH_B_OK ? status : closed;
}


//	#pragma mark - commands


extern fssh_fs_volume_ops gBFSVolumeOps;
static fssh_status_t (*sSync)(fssh_fs_volume* volume);


static fssh_status_t
sync_contents_first(fssh_fs_volume* volume)
{
	fssh_status_t written = sHold ? write_all_pages() : FSSH_B_OK;
	fssh_status_t status = sSync(volume);
	return status != FSSH_B_OK ? status : written;
}


static struct ReplaceSync {
	ReplaceSync()
	{
		sSync = gBFSVolumeOps.sync;
		gBFSVolumeOps.sync = &sync_contents_first;
	}
} sReplaceSync;


/*!	Returns the file cache of the \a path. */
static void*
cache_of(const char* path)
{
	struct fssh_stat stat;
	if (FSShell::_kern_read_stat(-1, path, false, &stat, sizeof(stat))
			!= FSSH_B_OK)
		return NULL;
	for (std::map<void*, held_file>::iterator file = sFiles.begin();
			file != sFiles.end(); ++file) {
		if (file->second.id == stat.fssh_st_ino)
			return file->first;
	}
	return NULL;
}


static fssh_status_t
open_and_sync(const char* path, const char* other, bool create)
{
	int fd = FSShell::_kern_open(-1, path, FSSH_O_WRONLY | FSSH_O_TRUNC
		| (create ? FSSH_O_CREAT : 0), 0644);
	if (fd < 0)
		return fd;
	fssh_status_t status = add_and_sync(other, 'y');
	fssh_status_t closed = FSShell::_kern_close(fd);
	return status != FSSH_B_OK ? status : closed;
}


static fssh_status_t
make_many(const char* folder, int count)
{
	const char* argv[] = { "r5saver", folder };
	FSShell::Command* saver
		= FSShell::CommandManager::Default()->FindCommand(argv[0]);
	fssh_status_t status = FSSH_B_OK;
	for (int i = 0; i < count && status == FSSH_B_OK; i++)
		status = make_file(folder, 2 * count - i);
	if (status != FSSH_B_OK || saver == NULL)
		return FSSH_B_ERROR;
	sManyFolder = folder;
	sManyLeft = count;
	const auto start = std::chrono::steady_clock::now();
	status = saver->Do(2, argv);
	const std::chrono::duration<double> time
		= std::chrono::steady_clock::now() - start;
	printf("r5contents: %d files saved in %.3f s, %d made meanwhile\n", count,
		time.count(), count - sManyLeft);
	const bool all = sManyLeft == 0;
	sManyLeft = 0;
	return status != FSSH_B_OK ? status : all ? FSSH_B_OK : FSSH_B_ERROR;
}


static fssh_status_t
command_contents(int argc, const char* const* argv)
{
	const std::string what = argc > 1 ? argv[1] : "";
	if (what == "hold") {
		sHold = true;
		return FSSH_B_OK;
	}
	if (what == "page" && argc == 4) {
		void* ref = cache_of(argv[2]);
		return ref != NULL ? write_page(ref, atoll(argv[3]) * kPage)
			: FSSH_B_ENTRY_NOT_FOUND;
	}
	if (what == "fail" && argc == 3) {
		void* ref = cache_of(argv[2]);
		if (ref == NULL)
			return FSSH_B_ENTRY_NOT_FOUND;
		sFiles[ref].fails = true;
		return FSSH_B_OK;
	}
	if (what == "fail") {
		for (std::map<void*, held_file>::iterator file = sFiles.begin();
				file != sFiles.end(); ++file)
			file->second.fails = false;
		return FSSH_B_OK;
	}
	if (what == "trail" && (argc == 4 || argc == 5))
		return add_and_sync(argv[2], argv[3][0], argc == 5 ? argv[4] : NULL);
	if (what == "date" && argc == 3)
		return print_date(argv[2]);
	if (what == "stop" && argc == 3) {
		sPowerCut = true;
		return add_and_sync(argv[2], 's');
	}
	if (what == "told" && argc == 3) {
		fssh_status_t status = add_and_sync(argv[2], 't');
		const uint32_t wanted = FSSH_B_STAT_SIZE | FSSH_B_STAT_MODIFICATION_TIME;
		printf("r5contents: the close told of 0x%x\n", (unsigned)sTold);
		return status != FSSH_B_OK ? status
			: (sTold & wanted) == wanted ? FSSH_B_OK : FSSH_B_ERROR;
	}
	if (what == "during" && argc > 3) {
		void* ref = cache_of(argv[2]);
		if (ref == NULL)
			return FSSH_B_ENTRY_NOT_FOUND;
		sDuring.push_back(std::make_pair(sFiles[ref].id,
			std::vector<std::string>(argv + 3, argv + argc)));
		return FSSH_B_OK;
	}
	if (what == "open" && (argc == 4 || argc == 5))
		return open_and_sync(argv[2], argv[3], argc == 5);
	if (what == "many" && argc == 4)
		return make_many(argv[2], atoi(argv[3]));
	if (what == "once" && argc == 3) {
		sWritten = 0;
		fssh_status_t status = add_and_sync(argv[2], 'x');
		printf("r5contents: written %d times\n", sWritten);
		return status != FSSH_B_OK ? status
			: sWritten == 1 ? FSSH_B_OK : FSSH_B_ERROR;
	}
	if (what == "peek" && argc == 3) {
		sPeekFile = argv[2];
		sPeeked = 0;
		sSeen.clear();
		sPeekedShort = false;
		return FSSH_B_OK;
	}
	if (what == "peeked" && argc == 3) {
		sPeekFile.clear();
		printf("r5contents: read %d times, and saw %s%s\n", sPeeked,
			sSeen.c_str(), sPeekedShort ? ", new contents were gone" : "");
		return sPeeked < 2 || sPeekedShort
			|| sSeen.find_first_of(argv[2]) != std::string::npos
				? FSSH_B_ERROR : FSSH_B_OK;
	}
	if (what == "late" && (argc == 6 || argc == 7)) {
		sLateFile = argv[2];
		sLateLetter = argv[3][0];
		sLatePos = atoll(argv[4]);
		sLateLength = atoll(argv[5]);
		sLateCut = argc == 7;
		return FSSH_B_OK;
	}
	return FSSH_B_BAD_VALUE;
}


static struct RegisterCommands {
	RegisterCommands()
	{
		FSShell::CommandManager::Default()->AddCommands(
			command_contents, "r5contents", "keep the contents of files", NULL);
	}
} sRegisterCommands;
