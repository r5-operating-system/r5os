/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs the whole exFAT driver on a disk in memory, below a small VFS with a
 * file cache that keeps pages, writes them later, and gets errors from the
 * disk. Every test starts from the same image, in a process of its own, and
 * leaves its disk in <directory>/<test>.img for fsck.exfat.
 *
 * usage: vfs_test <image from mkfs.exfat> <directory> [test]
 */

#include <stdarg.h>
#include <sys/mman.h>
#include <sys/wait.h>

#include <functional>
#include <map>
#include <set>
#include <string>

#include "DeviceOpener.h"
#include "Inode.h"
#include "vfs.h"
#include <vm/PageWriteFailures.h>

// the hook of that name
#undef close


extern module_info* modules[];

static int sFailures = 0;


static void
check(bool ok, const char* what)
{
	if (!ok) {
		printf("  fail: %s\n", what);
		sFailures++;
	}
}


void
test_panic(const char* what)
{
	printf("  panic: %s\n", what);
	fflush(stdout);
	_exit(3);
}


//	#pragma mark - the disk


static std::vector<uint8> sDisk;
static std::set<off_t> sBadSectors;
static std::set<off_t> sUnreadable;
static bool sPulled = false;
static uint64 sBytesWritten = 0;
static uint32 sBlockSize = 512;
static bigtime_t sTime = 0;
static bigtime_t sTimeToFail = 0;
	// what a write that fails takes
static bool sOldData = false;
	// The free clusters hold 'O's, and no file has a whole sector of them.

// The memory of a program. The kernel can only touch it in user_memcpy() (and
// the disk by DMA): anything else is a fault, as with SMAP.
static uint8* sUser;
static const size_t kUserSize = 1024 * 1024;


struct UserAccess {
	UserAccess() { mprotect(sUser, kUserSize, PROT_READ | PROT_WRITE); }
	~UserAccess() { mprotect(sUser, kUserSize, PROT_NONE); }
};


bool
is_user_address(const void* address)
{
	return address >= sUser && address < sUser + kUserSize;
}


status_t
user_memcpy(void* to, const void* from, size_t size)
{
	UserAccess access;
	memcpy(to, from, size);
	return B_OK;
}


static int sMallocs = INT_MAX;
	// so many times there is still memory


void*
test_malloc(size_t size)
{
	if (sMallocs <= 0)
		return NULL;
	if (sMallocs != INT_MAX)
		sMallocs--;
	return (malloc)(size);
}


void*
operator new(size_t size, const std::nothrow_t&) noexcept
{
	if (sMallocs <= 0)
		return NULL;
	if (sMallocs != INT_MAX)
		sMallocs--;
	return ::operator new(size);
}


static std::string sDiskCalls;
	// "w" for each write, "f" for each flush of the drive


static status_t
disk_io(off_t at, void* buffer, size_t length, bool write)
{
	if (sPulled)
		return B_DEV_NOT_READY;
	if (at < 0 || at + length > sDisk.size())
		test_panic("I/O outside of the disk");
	auto bad = sBadSectors.lower_bound(at / 512);
	if (write && bad != sBadSectors.end()
		&& *bad < (off_t)(at + length + 511) / 512) {
		sTime += sTimeToFail;
		return B_IO_ERROR;
	}
	bad = sUnreadable.lower_bound(at / 512);
	if (!write && bad != sUnreadable.end()
		&& *bad < (off_t)(at + length + 511) / 512)
		return B_IO_ERROR;
	if (write) {
		sDiskCalls += 'w';
		memcpy(sDisk.data() + at, buffer, length);
		sBytesWritten += length;
	} else
		memcpy(buffer, sDisk.data() + at, length);
	return B_OK;
}


// the block cache
struct Block {
	std::vector<uint8>	data;
	bool				dirty = false;
};
static std::map<off_t, Block> sBlocks;


static status_t
vec_io(const file_io_vec* fileVec, const iovec* vecs, size_t count,
	uint32 index, size_t offset, size_t* _bytes, bool write)
{
	UserAccess access;
	off_t at = fileVec->offset;
	size_t left = std::min(*_bytes, (size_t)fileVec->length);
	if (at % sBlockSize != 0 || left % sBlockSize != 0)
		test_panic("I/O that is not whole sectors");
	// The cache would write such a block over the data later.
	for (size_t sector = 0; write && sector < left / sBlockSize; sector++) {
		if (sBlocks.count(at / sBlockSize + sector) != 0)
			test_panic("file data written below a cached block");
	}
	size_t done = 0;
	while (left > 0 && index < count) {
		size_t piece = std::min(vecs[index].iov_len - offset, left);
		status_t status = disk_io(at + done,
			(uint8*)vecs[index].iov_base + offset, piece, write);
		if (status != B_OK)
			return status;
		done += piece;
		left -= piece;
		index++;
		offset = 0;
	}
	*_bytes = done;
	return B_OK;
}


status_t
read_file_io_vec_pages(int, const file_io_vec* fileVecs, size_t,
	const iovec* vecs, size_t count, uint32* index, size_t* offset,
	size_t* bytes)
{
	return vec_io(fileVecs, vecs, count, *index, *offset, bytes, false);
}


status_t
write_file_io_vec_pages(int, const file_io_vec* fileVecs, size_t,
	const iovec* vecs, size_t count, uint32* index, size_t* offset,
	size_t* bytes)
{
	return vec_io(fileVecs, vecs, count, *index, *offset, bytes, true);
}


ssize_t
test_read_pos(int, off_t pos, void* buffer, size_t length)
{
	return disk_io(pos, buffer, length, false) == B_OK ? (ssize_t)length : -1;
}


int
test_ioctl(int, uint32)
{
	if (!sPulled) {
		sDiskCalls += 'f';
		return 0;
	}
	errno = B_DEV_NOT_READY;
	return -1;
}


int
test_close(int)
{
	return 0;
}


void*
DeviceOpener::InitCache(off_t, uint32 blockSize)
{
	sBlockSize = blockSize;
	return this;
}


status_t
DeviceOpener::GetSize(off_t* _size)
{
	*_size = sDisk.size();
	return B_OK;
}


//	#pragma mark - the block cache


static int sDiscards = 0;
static int sBlockWrites = INT_MAX;
	// so many blocks can still be changed, the next ones fail
static bool sOnlyNewBlocksFail = false;
	// but one that was changed before can be changed again
static status_t sBlockStatus = B_IO_ERROR;
	// what they fail with
static std::set<off_t> sChangedBlocks;
	// since the mount. They are still in the cache, and need no memory.
static int sBlockReads = INT_MAX;
	// so many blocks can still be read, the next ones find no memory


static const void*
block_cache_get(void*, off_t block)
{
	test_unlocked("block_cache_get");
	auto found = sBlocks.find(block);
	if (found != sBlocks.end())
		return found->second.data.data();
	Block& entry = sBlocks[block];
	entry.data.resize(sBlockSize);
	if (disk_io(block * sBlockSize, entry.data.data(), sBlockSize, false)
			!= B_OK) {
		sBlocks.erase(block);
		return NULL;
	}
	return entry.data.data();
}


status_t
block_cache_get_etc(void* cache, off_t block, const void** _data)
{
	// (one that is in the cache needs none)
	if (sBlocks.count(block) == 0) {
		if (sBlockReads <= 0)
			return B_NO_MEMORY;
		if (sBlockReads != INT_MAX)
			sBlockReads--;
	}
	*_data = block_cache_get(cache, block);
	return *_data != NULL ? B_OK : B_DEV_NOT_READY;
		// the driver can give any error
}


static void*
block_cache_get_writable(void* cache, off_t block, int32)
{
	const auto found = sBlocks.find(block);
	const bool changed = sBlockStatus == B_NO_MEMORY
		? sChangedBlocks.count(block) != 0
		: found != sBlocks.end() && found->second.dirty;
	if (!sOnlyNewBlocksFail || !changed) {
		if (sBlockWrites <= 0)
			return NULL;
		sBlockWrites--;
	}
	sChangedBlocks.insert(block);
	return (void*)block_cache_get(cache, block);
}


status_t
block_cache_get_writable_etc(void* cache, off_t block, int32 transaction,
	void** _data)
{
	*_data = block_cache_get_writable(cache, block, transaction);
	return *_data != NULL ? (status_t)B_OK : sBlockStatus;
}


status_t
block_cache_set_dirty(void*, off_t block, bool dirty, int32)
{
	sBlocks[block].dirty = dirty;
	return B_OK;
}


void
block_cache_put(void*, off_t)
{
}


void
block_cache_discard(void*, off_t block, size_t count)
{
	sDiscards++;
	for (size_t i = 0; i < count; i++)
		sBlocks.erase(block + i);
}


status_t
block_cache_sync_etc(void*, off_t block, size_t count)
{
	status_t result = B_OK;
	for (auto& entry : sBlocks) {
		if (!entry.second.dirty || entry.first < block
			|| entry.first >= block + (off_t)count)
			continue;
		status_t status = disk_io(entry.first * sBlockSize,
			entry.second.data.data(), sBlockSize, true);
		if (status == B_OK)
			entry.second.dirty = false;
		else if (result == B_OK)
			result = status;
	}
	return result;
}


status_t
block_cache_sync(void* cache)
{
	return block_cache_sync_etc(cache, 0, (size_t)1 << 60);
}


void
block_cache_delete(void* cache, bool allowWrites)
{
	if (allowWrites)
		block_cache_sync(cache);
	sBlocks.clear();
	sChangedBlocks.clear();
}


//	#pragma mark - vnodes


struct vnode {
	fs_vnode	node;
	int			refs = 0;
	bool		removed = false;
	struct FileCache* cache = NULL;
};
static std::map<ino_t, vnode> sNodes;
static fs_volume sVolume;
static bool sUnmounting = false;


static void finish_page_writes();


static void
free_vnode(ino_t id)
{
	finish_page_writes();
		// (the page writer has references to the vnodes)
	vnode node = sNodes[id];
	if (!node.removed)
		node.node.ops->fsync(&sVolume, &node.node, false);
	node = sNodes[id];
	sNodes.erase(id);
	if (node.removed)
		node.node.ops->remove_vnode(&sVolume, &node.node, false);
	else
		node.node.ops->put_vnode(&sVolume, &node.node, false);
}


status_t
get_vnode(fs_volume* volume, ino_t id, void** _node)
{
	test_unlocked("get_vnode");
	if (sNodes.count(id) == 0) {
		fs_vnode node;
		int type;
		uint32 flags;
		status_t status = volume->ops->get_vnode(volume, id, &node, &type,
			&flags, false);
		if (status != B_OK)
			return status;
		sNodes[id].node = node;
	}
	sNodes[id].refs++;
	if (_node != NULL)
		*_node = sNodes[id].node.private_node;
	return B_OK;
}


status_t
acquire_vnode(fs_volume*, ino_t id)
{
	sNodes[id].refs++;
	return B_OK;
}


status_t
put_vnode(fs_volume*, ino_t id)
{
	vnode& node = sNodes[id];
	if (node.refs-- == 0)
		test_panic("put_vnode: no reference");
	if (node.refs == 0 && (node.removed || (sUnmounting && id == 1)))
		free_vnode(id);
	return B_OK;
}


status_t
remove_vnode(fs_volume*, ino_t id)
{
	sNodes[id].removed = true;
	return B_OK;
}


status_t
publish_vnode(fs_volume*, ino_t id, void* node, fs_vnode_ops* ops, int, uint32)
{
	if (sNodes.count(id) != 0)
		return B_BAD_VALUE;
	sNodes[id].node.private_node = node;
	sNodes[id].node.ops = ops;
	sNodes[id].refs = 1;
	return B_OK;
}


//	#pragma mark - the file cache


struct Page {
	uint8	data[B_PAGE_SIZE];
	bool	dirty = false;
	bool	busy = false;
		// the page writer has it, see sInFlight
	bool	reading = false;
		// busy, while another program reads it
	bool	failed = false;
};

struct FileCache {
	ino_t					id;
	off_t					size;
	int						disabled = 0;
	std::map<off_t, Page>	pages;
};

// What the page writer has taken, and not yet handed to the file system.
struct PageWrite {
	FileCache*	cache;
	off_t		index;
	uint8		data[B_PAGE_SIZE];
	bool		removed;
};
static std::vector<PageWrite> sInFlight;
static thread_id sThread = 7;

static bool sLowMemory = false;
static status_t sClearStatus = B_OK;
	// of the next write of zeros into a file cache
// The next write to a file stops after this much, as when it is interrupted
// while it waits for the disk; or it fails there.
static size_t sStopAfter = SIZE_MAX;
static status_t sStopStatus = B_OK;


static status_t
direct_io(FileCache* cache, off_t pos, const void* buffer, size_t* size,
	bool write)
{
	iovec vec;
	vec.iov_base = (void*)buffer;
	vec.iov_len = *size;
	fs_vnode* node = &sNodes[cache->id].node;
	return write ? node->ops->write_pages(&sVolume, node, NULL, pos, &vec, 1,
			size)
		: node->ops->read_pages(&sVolume, node, NULL, pos, &vec, 1, size);
}


//!	The page writer takes a page, and gets no further for now.
static void
start_page_write(FileCache* cache, off_t index)
{
	Page& page = cache->pages.at(index);
	if (!page.dirty || page.busy)
		test_panic("start_page_write: nothing to write");
	PageWrite write;
	write.cache = cache;
	write.index = index;
	write.removed = false;
	memcpy(write.data, page.data, B_PAGE_SIZE);
	page.dirty = false;
	page.busy = true;
	sInFlight.push_back(write);
}


/*!	The page writer goes on, in its own thread. This is also what happens
	while somebody waits for it.
*/
static void
finish_page_writes()
{
	const thread_id caller = sThread;
	sThread = 8;
	while (!sInFlight.empty()) {
		PageWrite write = sInFlight.front();
		sInFlight.erase(sInFlight.begin());
		size_t size = B_PAGE_SIZE;
		status_t status = direct_io(write.cache, write.index * B_PAGE_SIZE,
			write.data, &size, true);
		if (write.removed) {
			check(status == B_OK || status == VM_PAGE_WRITTEN_IN_PART,
				"a page that is gone is no error");
			check(size == B_PAGE_SIZE, "and all of it is done");
			continue;
		}
		Page& page = write.cache->pages.at(write.index);
		page.busy = false;
		page.dirty = status != B_OK;
		page.failed = status != B_OK && status != VM_PAGE_WRITTEN_IN_PART;
	}
	sThread = caller;
}


static status_t
get_page(FileCache* cache, off_t index, Page** _page)
{
	if (cache->pages.count(index) != 0 && cache->pages[index].busy)
		finish_page_writes();
	auto found = cache->pages.find(index);
	if (found == cache->pages.end()) {
		Page page;
		memset(page.data, 0xee, sizeof(page.data));
		off_t pos = index * B_PAGE_SIZE;
		size_t size = 0;
		if (pos < cache->size) {
			size = B_PAGE_SIZE;
			status_t status = direct_io(cache, pos, page.data, &size, false);
			if (status != B_OK)
				return status;
		}
		// what lies past the end of the file is cleared
		size_t valid = (size_t)std::max((off_t)0,
			std::min((off_t)size, cache->size - pos));
		memset(page.data + valid, 0, B_PAGE_SIZE - valid);
		cache->pages[index] = page;
	}
	*_page = &cache->pages[index];
	return B_OK;
}


/*!	As vm_page_write_modified_page_range(): busy pages are left out.
	\param once Do not go on with pages that were written only in part, as the
		page writer.
*/
static status_t
write_pages(FileCache* cache, off_t from, off_t to,
	PageWriteFailures* failures = NULL, bool once = false)
{
	status_t result = B_OK;
	std::vector<off_t> dirty;
	PageWriteFailures ownFailures;
	const bool limited = failures != NULL;
	if (failures == NULL)
		failures = &ownFailures;
	failures->BeginFile();
	if (failures->ShouldStop())
		return failures->Error();
	for (auto& entry : cache->pages) {
		if (entry.second.dirty && !entry.second.busy && !entry.second.reading
			&& !(entry.second.failed && failures->SkipsFailedPages())
			&& entry.first >= from && entry.first < to
			&& entry.first * B_PAGE_SIZE < cache->size)
			dirty.push_back(entry.first);
	}
	for (off_t index : dirty) {
		status_t status;
		const bigtime_t started = sTime;
		while (true) {
			size_t size = B_PAGE_SIZE;
			status = direct_io(cache, index * B_PAGE_SIZE,
				cache->pages[index].data, &size, true);
			if (status != VM_PAGE_WRITTEN_IN_PART || once)
				break;
			if (limited && !failures->MayGoOn())
				return B_TIMED_OUT;
			if (thread_is_interrupted(NULL, B_CAN_INTERRUPT))
				return B_INTERRUPTED;
		}
		if (status == VM_PAGE_WRITTEN_IN_PART)
			continue;
		cache->pages[index].dirty = status != B_OK;
		cache->pages[index].failed = status != B_OK;
		if (status == B_OK) {
			failures->Written();
			continue;
		}
		failures->Failed(status, started, sTime);
		if (result == B_OK)
			result = status;
		if (failures->ShouldStop())
			break;
	}
	return result;
}


//!	One run of the page writer over one file.
static void
run_page_writer(FileCache* cache)
{
	sThread = 8;
	write_pages(cache, 0, INT64_MAX, NULL, true);
	sThread = 7;
}


void*
file_cache_create(dev_t, ino_t id, off_t size)
{
	FileCache* cache = new FileCache;
	cache->id = id;
	cache->size = size;
	return cache;
}


void
file_cache_delete(void* cache)
{
	for (PageWrite& write : sInFlight) {
		if (write.cache == cache)
			test_panic("file_cache_delete: a page is being written");
	}
	delete (FileCache*)cache;
}


status_t
file_cache_disable(void* _cache)
{
	FileCache* cache = (FileCache*)_cache;
	if (cache->disabled++ == 0) {
		finish_page_writes();
		status_t status = file_cache_sync(cache);
		if (status != B_OK) {
			cache->disabled--;
			return status;
		}
		cache->pages.clear();
	}
	return B_OK;
}


void
file_cache_enable(void* cache)
{
	if (((FileCache*)cache)->disabled-- == 0)
		test_panic("file_cache_enable: not disabled");
}


status_t
file_cache_set_size(void* _cache, off_t size)
{
	FileCache* cache = (FileCache*)_cache;
	if (size < cache->size) {
		off_t pages = (size + B_PAGE_SIZE - 1) / B_PAGE_SIZE;
		for (PageWrite& write : sInFlight) {
			if (write.cache == cache && write.index >= pages)
				write.removed = true;
		}
		cache->pages.erase(cache->pages.lower_bound(pages),
			cache->pages.end());
		auto last = cache->pages.find(size / B_PAGE_SIZE);
		if (last != cache->pages.end()) {
			size_t used = size % B_PAGE_SIZE;
			memset(last->second.data + used, 0, B_PAGE_SIZE - used);
		}
	}
	cache->size = size;
	return B_OK;
}


status_t
file_cache_sync(void* cache)
{
	return write_pages((FileCache*)cache, 0, INT64_MAX);
}


static void
copy(void* to, const void* from, size_t size)
{
	if (is_user_address(to) || is_user_address(from))
		user_memcpy(to, from, size);
	else
		memcpy(to, from, size);
}


status_t
file_cache_read(void* _cache, off_t pos, void* buffer, size_t* _size)
{
	FileCache* cache = (FileCache*)_cache;
	if (pos >= cache->size) {
		*_size = 0;
		return B_OK;
	}
	size_t size = std::min((off_t)*_size, cache->size - pos);
	*_size = size;
	if (cache->disabled > 0 || (sLowMemory && size >= 65536))
		return direct_io(cache, pos, buffer, _size, false);
	for (size_t done = 0; done < size;) {
		size_t within = (pos + done) % B_PAGE_SIZE;
		size_t piece = std::min((size_t)B_PAGE_SIZE - within, size - done);
		Page* page;
		status_t status = get_page(cache, (pos + done) / B_PAGE_SIZE, &page);
		if (status != B_OK)
			return status;
		copy((uint8*)buffer + done, page->data + within, piece);
		done += piece;
	}
	return B_OK;
}


status_t
file_cache_write(void* _cache, off_t pos, const void* buffer, size_t* _size)
{
	FileCache* cache = (FileCache*)_cache;
	if (buffer == NULL && sClearStatus != B_OK) {
		status_t status = sClearStatus;
		sClearStatus = B_OK;
		return status;
	}
	size_t size = std::min((off_t)*_size, cache->size - pos);
	bool stop = buffer != NULL && size > sStopAfter;
	if (stop)
		size = sStopAfter;
	if (cache->disabled > 0 || (sLowMemory && size >= 65536)) {
		std::vector<uint8> zeros;
		if (buffer == NULL) {
			zeros.resize(size);
			buffer = zeros.data();
		}
		*_size = size;
		return direct_io(cache, pos, buffer, _size, true);
	}
	for (size_t done = 0; done < size;) {
		size_t within = (pos + done) % B_PAGE_SIZE;
		size_t piece = std::min((size_t)B_PAGE_SIZE - within, size - done);
		Page* page;
		status_t status = get_page(cache, (pos + done) / B_PAGE_SIZE, &page);
		if (status != B_OK)
			return status;
		if (buffer == NULL)
			memset(page->data + within, 0, piece);
		else
			copy(page->data + within, (const uint8*)buffer + done, piece);
		page->dirty = true;
		done += piece;
	}
	*_size = size;
	return stop ? sStopStatus : (status_t)B_OK;
}


status_t
vfs_lookup_vnode(dev_t, ino_t node, struct vnode** _vnode)
{
	if (sNodes.count(node) == 0)
		return B_ENTRY_NOT_FOUND;
	*_vnode = &sNodes[node];
	return B_OK;
}


status_t
vfs_get_vnode_cache(struct vnode* vnode, VMCache** _cache, bool)
{
	*_cache = (VMCache*)((Inode*)vnode->node.private_node)->FileCache();
	return B_OK;
}


VMCache*
file_cache_vm_cache(void* cache)
{
	return (VMCache*)cache;
}


void
file_cache_wait_for_removed_pages(void* cache)
{
	for (PageWrite& write : sInFlight) {
		if (write.cache == cache && write.removed) {
			finish_page_writes();
			return;
		}
	}
}


status_t
vm_page_write_modified_page_range(VMCache* cache, uint32 first, uint32 end,
	bool, PageWriteFailures* failures)
{
	return write_pages((FileCache*)cache, first, end, failures);
}


status_t
vm_page_write_back_range(VMCache* _cache, uint32 first, uint32 end,
	PageWriteFailures* failures)
{
	FileCache* cache = (FileCache*)_cache;
	status_t status = write_pages(cache, first, end, failures);
	for (auto& entry : cache->pages) {
		if (status != B_OK || entry.first >= end)
			break;
		if (entry.first < first)
			continue;
		if (entry.second.busy)
			finish_page_writes();
		entry.second.reading = false;
		if (entry.second.failed && failures != NULL
			&& failures->SkipsFailedPages())
			return B_IO_ERROR;
		status = write_pages(cache, entry.first, entry.first + 1, failures);
	}
	return status;
}


bool
vm_page_has_unwritten_pages(VMCache* cache, uint32 first, uint32 end)
{
	for (auto& entry : ((FileCache*)cache)->pages) {
		if (entry.first >= first && entry.first < end
			&& (entry.second.dirty || entry.second.busy))
			return true;
	}
	return false;
}


//	#pragma mark - other threads


static bool sInterrupted = false;
// What another thread does as soon as nobody has the WriteLock() of an inode,
// or the other lock that is named here.
static std::function<void()> sOther;
static const char* sOtherLock = "exfat writer";


thread_id find_thread(const char*) { return sThread; }
bigtime_t system_time() { return sTime; }
bool thread_is_interrupted(Thread*, uint32) { return sInterrupted; }


void
test_unlocked(const char* name)
{
	if (!sOther || strcmp(name, sOtherLock) != 0)
		return;
	std::function<void()> other = sOther;
	sOther = NULL;
	const thread_id caller = sThread;
	sThread = 9;
	other();
	sThread = caller;
}


//	#pragma mark - the rest of the kernel


static uid_t sUser_ID = 0;
static bool sFoldersRefuse = false;
	// nobody may write to a folder
static time_t sClock = 1766000000;


uid_t test_euid() { return sUser_ID; }
gid_t test_egid() { return 0; }
time_t real_time_clock() { return sClock; }


void
test_dprintf(const char* format, ...)
{
	if (getenv("EXFAT_TRACE") == NULL)
		return;
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
}


size_t
r5_strlcpy(char* to, const char* from, size_t size)
{
	snprintf(to, size, "%s", from);
	return strlen(from);
}


status_t
check_access_permissions(int accessMode, mode_t mode, gid_t, uid_t uid)
{
	if (sFoldersRefuse && S_ISDIR(mode) && (accessMode & W_OK) != 0)
		return B_NOT_ALLOWED;
	if (test_euid() == 0)
		return B_OK;
	int allowed = test_euid() == uid ? (mode >> 6) & 7 : mode & 7;
	return (accessMode & ~allowed) == 0 ? B_OK : B_NOT_ALLOWED;
}


// The rules of check_write_stat_permissions() in vfs.cpp; nobody here is in a
// second group.
status_t
check_write_stat_permissions(gid_t gid, uid_t uid, mode_t mode, uint32 mask,
	const struct stat* stat)
{
	uid_t caller = test_euid();
	if (caller == 0)
		return B_OK;
	bool write = check_access_permissions(W_OK, mode, gid, uid) == B_OK;
	bool owner = caller == uid;
	if ((mask & B_STAT_SIZE) != 0 && !write)
		return B_NOT_ALLOWED;
	if ((mask & B_STAT_UID) != 0 && (!owner || stat->st_uid != caller))
		return B_NOT_ALLOWED;
	if ((mask & B_STAT_GID) != 0 && (!owner || stat->st_gid != gid))
		return B_NOT_ALLOWED;
	if ((mask & B_STAT_MODE) != 0 && !owner)
		return B_NOT_ALLOWED;
	if ((mask & (B_STAT_CREATION_TIME | B_STAT_MODIFICATION_TIME
			| B_STAT_CHANGE_TIME)) != 0 && !write && !owner)
		return B_NOT_ALLOWED;
	return B_OK;
}


ssize_t
utf16le_to_utf8(const uint16* source, size_t units, char* target,
	size_t targetLength)
{
	std::string out;
	for (size_t i = 0; i < units; i++) {
		uint32 c = source[i];
		if (c >= 0xd800 && c <= 0xdfff) {
			if (c >= 0xdc00 || i + 1 == units || source[i + 1] < 0xdc00
				|| source[i + 1] > 0xdfff)
				return B_BAD_VALUE;
			c = 0x10000 + ((c - 0xd800) << 10) + (source[++i] - 0xdc00);
		}
		if (c < 0x80)
			out += (char)c;
		else if (c < 0x800) {
			out += (char)(0xc0 | (c >> 6));
			out += (char)(0x80 | (c & 0x3f));
		} else if (c < 0x10000) {
			out += (char)(0xe0 | (c >> 12));
			out += (char)(0x80 | ((c >> 6) & 0x3f));
			out += (char)(0x80 | (c & 0x3f));
		} else {
			out += (char)(0xf0 | (c >> 18));
			out += (char)(0x80 | ((c >> 12) & 0x3f));
			out += (char)(0x80 | ((c >> 6) & 0x3f));
			out += (char)(0x80 | (c & 0x3f));
		}
	}
	if (out.size() >= targetLength)
		return B_NAME_TOO_LONG;
	memcpy(target, out.c_str(), out.size() + 1);
	return out.size();
}


//	#pragma mark - what a program can do


static fs_vnode*
root()
{
	return &sNodes[1].node;
}


static void
mount_disk(const char* args = NULL)
{
	memset(&sVolume, 0, sizeof(sVolume));
	sVolume.id = 5;
	ino_t rootID;
	status_t status = ((file_system_module_info*)modules[0])->mount(&sVolume,
		"disk", 0, args, &rootID);
	if (status != B_OK || rootID != 1)
		test_panic("mount failed");
}


/*!	The valid length on the disk may only cover what was written: no file may
	show what was in its clusters before.
*/
static void
check_valid_lengths(const char* when)
{
	if (!sOldData || sPulled)
		return;
	for (auto& entry : sNodes) {
		Inode* inode = (Inode*)entry.second.node.private_node;
		if (!inode->IsFile() || inode->IsDeleted())
			continue;
		const off_t valid = inode->CommittedValid();
		for (off_t pos = 0; pos < valid; pos += 512) {
			off_t at;
			if (inode->FindBlock(pos, at) != B_OK) {
				check(false, "a block of the valid length");
				break;
			}
			const size_t length = std::min((off_t)512, valid - pos);
			if (std::count(&sDisk[at], &sDisk[at] + length, 'O')
					!= (ssize_t)length)
				continue;
			printf("  fail: %s: the disk says %ld bytes are valid, and at "
				"%ld is old data\n", when, (long)valid, (long)pos);
			sFailures++;
			break;
		}
	}
}


static status_t
sync_volume()
{
	status_t status = sVolume.ops->sync(&sVolume);
	check_valid_lengths("sync()");
	return status;
}


static status_t
sync_disk()
{
	for (auto& entry : sNodes) {
		FileCache* cache = (FileCache*)
			((Inode*)entry.second.node.private_node)->FileCache();
		if (cache != NULL)
			file_cache_sync(cache);
	}
	return sync_volume();
}


static status_t
unmount_disk()
{
	status_t status = sync_disk();
	std::vector<ino_t> nodes;
	for (auto& entry : sNodes) {
		if (entry.first != 1)
			nodes.push_back(entry.first);
	}
	for (ino_t id : nodes)
		free_vnode(id);
	sUnmounting = true;
	sVolume.ops->unmount(&sVolume);
	sUnmounting = false;
	sNodes.clear();
	return status;
}


static void
remount()
{
	check(unmount_disk() == B_OK, "unmount");
	mount_disk();
}


/*!	What a check of the disk does at its end: the driver only reads from a
	volume that was not unmounted.
*/
static void
mark_clean()
{
	sDisk[106] &= ~2;
}


/*!	The block cache writes its blocks after a few seconds. Then the power goes:
	what is on the disk now is all there is.
*/
static void
cut_power()
{
	block_cache_sync(NULL);
	std::vector<uint8> disk = sDisk;
	unmount_disk();
	sDisk = disk;
	mark_clean();
	mount_disk();
}


class File {
public:
	File(const char* name, int mode = O_RDWR, int perms = 0644,
		fs_vnode* folder = NULL)
	{
		if (folder == NULL)
			folder = root();
		fs_vnode_ops* ops = root()->ops;
		fStatus = ops->lookup(&sVolume, folder, name, &fID);
		if (fStatus == B_OK) {
			fStatus = ops->open(&sVolume, Node(), mode, &fCookie);
			if (fStatus != B_OK)
				put_vnode(&sVolume, fID);
		} else if ((mode & O_CREAT) != 0) {
			fStatus = ops->create(&sVolume, folder, name, mode, perms,
				&fCookie, &fID);
		}
	}

	~File()
	{
		if (fStatus == B_OK)
			Close();
	}

	status_t Status() const { return fStatus; }
	fs_vnode* Node() { return &sNodes[fID].node; }
	Inode* Private() { return (Inode*)Node()->private_node; }
	FileCache* Cache() { return (FileCache*)Private()->FileCache(); }

	status_t Close()
	{
		status_t status = Node()->ops->close(&sVolume, Node(), fCookie);
		Node()->ops->free_cookie(&sVolume, Node(), fCookie);
		put_vnode(&sVolume, fID);
		fStatus = B_NO_INIT;
		check_valid_lengths("close()");
		return status;
	}

	ssize_t Write(off_t pos, const void* buffer, size_t size)
	{
		status_t status = Node()->ops->write(&sVolume, Node(), fCookie, pos,
			buffer, &size);
		check_valid_lengths("write()");
		return status == B_OK ? (ssize_t)size : status;
	}

	ssize_t Write(off_t pos, const std::string& text)
	{
		return Write(pos, text.data(), text.size());
	}

	ssize_t Read(off_t pos, void* buffer, size_t size)
	{
		status_t status = Node()->ops->read(&sVolume, Node(), fCookie, pos,
			buffer, &size);
		return status == B_OK ? (ssize_t)size : status;
	}

	std::string ReadAll()
	{
		std::string text(GetStat().st_size, '?');
		if (!text.empty() && Read(0, &text[0], text.size())
				!= (ssize_t)text.size())
			return "read failed";
		return text;
	}

	struct stat GetStat()
	{
		struct stat stat;
		Node()->ops->read_stat(&sVolume, Node(), &stat);
		return stat;
	}

	status_t SetStat(const struct stat& stat, uint32 mask)
	{
		status_t status = Node()->ops->write_stat(&sVolume, Node(), &stat,
			mask);
		check_valid_lengths("ftruncate()");
		return status;
	}

	status_t SetSize(off_t size)
	{
		struct stat stat = GetStat();
		stat.st_size = size;
		return SetStat(stat, B_STAT_SIZE);
	}

	status_t SetTime(time_t time)
	{
		struct stat stat = GetStat();
		stat.st_mtim.tv_sec = time;
		stat.st_mtim.tv_nsec = 0;
		return SetStat(stat, B_STAT_MODIFICATION_TIME);
	}

	status_t SetAccessTime(time_t time)
	{
		struct stat stat = GetStat();
		stat.st_atim.tv_sec = time;
		stat.st_atim.tv_nsec = 0;
		return SetStat(stat, B_STAT_ACCESS_TIME);
	}

	status_t SetMode(mode_t mode)
	{
		struct stat stat = GetStat();
		stat.st_mode = (stat.st_mode & ~07777) | mode;
		return SetStat(stat, B_STAT_MODE);
	}

	status_t Sync()
	{
		status_t status = Node()->ops->fsync(&sVolume, Node(), false);
		check_valid_lengths("fsync()");
		return status;
	}

	// Writes through mmap(MAP_SHARED), which the file system does not see.
	void Map(off_t pos, const std::string& text)
	{
		for (size_t i = 0; i < text.size(); i++) {
			Page* page;
			if (get_page(Cache(), (pos + i) / B_PAGE_SIZE, &page) != B_OK)
				test_panic("mmap: SIGBUS");
			page->data[(pos + i) % B_PAGE_SIZE] = text[i];
			page->dirty = true;
		}
	}

	status_t MSync() { return file_cache_sync(Cache()); }

	off_t Sector(off_t pos)
	{
		file_io_vec vec;
		size_t count = 1;
		Node()->ops->get_file_map(&sVolume, Node(), pos, 512, &vec, &count);
		return vec.offset / 512;
	}

private:
	status_t	fStatus;
	ino_t		fID;
	void*		fCookie;
};


static std::string
read_file(const char* name)
{
	File file(name, O_RDONLY);
	return file.Status() == B_OK ? file.ReadAll() : "not there";
}


static std::vector<std::string>
list_root(status_t* _status)
{
	std::vector<std::string> names;
	void* cookie;
	fs_vnode* node = root();
	node->ops->open_dir(&sVolume, node, &cookie);
	while (true) {
		uint64 buffer[128];
		struct dirent* entry = (struct dirent*)buffer;
		uint32 count = 1;
		*_status = node->ops->read_dir(&sVolume, node, cookie, entry,
			sizeof(buffer), &count);
		if (*_status != B_OK || count == 0)
			break;
		names.push_back(entry->d_name);
	}
	node->ops->free_dir_cookie(&sVolume, node, cookie);
	std::sort(names.begin(), names.end());
	return names;
}


// Old data in all free clusters, so that a part which was not cleared shows.
static void
dirty_free_space()
{
	{
		File file("old", O_RDWR | O_CREAT);
		std::string old(1024 * 1024, 'O');
		off_t pos = 0;
		while (file.Write(pos, old) == (ssize_t)old.size())
			pos += old.size();
		check(pos >= (off_t)sDisk.size() / 2, "fill the disk");
	}
	check(sync_disk() == B_OK, "sync the old data");
	check(root()->ops->unlink(&sVolume, root(), "old") == B_OK, "unlink");
	remount();
	sOldData = true;
}


//	#pragma mark - tests


static const size_t kMiB = 1024 * 1024;


static void
test_mmap()
{
	dirty_free_space();
	std::string data(kMiB, 'm');
	{
		File file("map", O_RDWR | O_CREAT);
		check(file.SetSize(kMiB) == B_OK, "ftruncate");
		file.Map(0, data);
		check(file.MSync() == B_OK, "msync");
		check(file.Close() == B_OK, "close");
	}
	{
		// only one page, far from the start, and written by nobody but the
		// page writer
		File file("page", O_RDWR | O_CREAT);
		check(file.SetSize(kMiB) == B_OK, "ftruncate");
		file.Map(600000, "here");
		check(file.Close() == B_OK, "close");
	}
	{
		// in the wrong order
		File file("back", O_RDWR | O_CREAT);
		check(file.SetSize(100000) == B_OK, "ftruncate");
		file.Map(90000, "B");
		check(file.MSync() == B_OK, "msync");
		file.Map(5000, "A");
		check(file.MSync() == B_OK, "msync again");
	}
	remount();
	check(read_file("map") == data, "mmap() data after a remount");
	std::string page(kMiB, '\0');
	page.replace(600000, 4, "here");
	check(read_file("page") == page, "one mapped page after a remount");
	std::string back(100000, '\0');
	back[90000] = 'B';
	back[5000] = 'A';
	check(read_file("back") == back, "mapped pages in the wrong order");
}


static void
test_mmap_write()
{
	dirty_free_space();
	std::string expected(kMiB, '\0');
	{
		File file("map", O_RDWR | O_CREAT);
		check(file.SetSize(kMiB) == B_OK, "ftruncate");
		file.Map(100000, "mapped");
		check(file.Write(700000, "written") == 7, "write further on");
		check(file.ReadAll().substr(100000, 6) == "mapped",
			"mmap() data after a write further on");
	}
	expected.replace(100000, 6, "mapped");
	expected.replace(700000, 7, "written");
	remount();
	check(read_file("map") == expected, "both after a remount");
}


static void
test_sparse()
{
	dirty_free_space();
	std::string expected(500007, '\0');
	expected.replace(0, 5, "start");
	expected.replace(500000, 7, "written");
	{
		File file("sparse", O_RDWR | O_CREAT);
		file.Write(0, "start");
		check(file.Write(500000, "written") == 7, "write past the end");
		check(file.ReadAll() == expected, "zeros between, from the cache");
	}
	{
		File file("grown", O_RDWR | O_CREAT);
		file.Write(0, "start");
		check(file.SetSize(500007) == B_OK, "ftruncate");
	}
	remount();
	check(read_file("sparse") == expected, "zeros between, after a remount");
	expected.replace(500000, 7, 7, '\0');
	check(read_file("grown") == expected, "a file that only grew");
}


static void
test_grow_cost()
{
	File file("big", O_RDWR | O_CREAT);
	check(sync_disk() == B_OK, "sync");
	uint64 before = sBytesWritten;
	check(file.SetSize(20 * kMiB) == B_OK, "ftruncate");
	check(file.Close() == B_OK, "close");
	check(sync_disk() == B_OK, "sync");
	check(sBytesWritten - before < 256 * 1024,
		"ftruncate() does not write the file");
}


static void
test_page_end()
{
	{
		File file("end", O_RDWR | O_CREAT);
		file.Write(0, "0123456789");
		file.Map(20, "junk");
		check(file.SetSize(30) == B_OK, "ftruncate");
		file.Map(40, "junk");
		check(file.Write(50, "x") == 1, "write");
	}
	remount();
	std::string expected(51, '\0');
	expected.replace(0, 10, "0123456789");
	expected[50] = 'x';
	check(read_file("end") == expected,
		"what was mapped past the end is not in the file");
}


static void
test_bad_sector()
{
	std::string text(20000, 'g');
	File first("first", O_RDWR | O_CREAT);
	File bad("bad", O_RDWR | O_CREAT);
	File last("last", O_RDWR | O_CREAT);
	first.Write(0, text);
	bad.Write(0, text);
	last.Write(0, text);
	sBadSectors.insert(bad.Sector(8192));

	check(sync_disk() == B_IO_ERROR, "sync() reports the bad sector");
	check(!((Volume*)sVolume.private_volume)->IsReadOnly(),
		"the volume stays writable");
	check(first.Private()->CommittedValid() == text.size(), "first file kept");
	check(last.Private()->CommittedValid() == text.size(), "last file kept");
	check(bad.Private()->CommittedValid() == 0, "bad file not called good");
	check(bad.Sync() == B_IO_ERROR, "fsync() of the bad file");
	check(last.Sync() == B_OK, "fsync() of another file");
	check(bad.Close() == B_IO_ERROR, "close() of the bad file");
	{
		File next("next", O_RDWR | O_CREAT);
		check(next.Status() == B_OK && next.Write(0, text) == 20000,
			"a new file after that");
	}
	first.Close();
	last.Close();
	unmount_disk();
	sBadSectors.clear();
	mount_disk();
	check(read_file("first") == text, "first after a remount");
	check(read_file("last") == text, "last after a remount");
	check(read_file("next") == text, "next after a remount");
}


static void
test_pulled()
{
	File file("file", O_RDWR | O_CREAT);
	file.Write(0, "saved");
	check(sync_disk() == B_OK, "sync");
	file.Write(5, "lost");
	std::vector<uint8> before = sDisk;
	sPulled = true;
	check(sync_disk() != B_OK, "sync() without the disk");
	check(((Volume*)sVolume.private_volume)->IsReadOnly(), "read-only");
	check(sync_disk() != B_OK, "sync() again");
	check(file.Sync() != B_OK, "fsync()");
	check(file.Close() != B_OK, "close()");
	unmount_disk();
	check(sDisk == before, "nothing was written");
	sPulled = false;
}


static void
test_short_write()
{
	std::string text(30000, 's');
	{
		File file("short", O_RDWR | O_CREAT);
		file.Write(0, "0123456789");
		sStopAfter = 5000;
		check(file.Write(10, text) == 5000, "a short write says so");
		check(file.GetStat().st_size == 5010, "size after a short write");
		sStopStatus = B_IO_ERROR;
		check(file.Write(5010, text) == B_IO_ERROR, "a write that fails");
		check(file.GetStat().st_size == 5010, "size after a failed write");
		check(file.Write(9000, text) == B_IO_ERROR,
			"a write past the end that fails");
		check(file.GetStat().st_size == 5010, "size after that");
		check(file.Write(5000, text) == B_IO_ERROR,
			"a write over the end that fails");
		check(file.GetStat().st_size == 5010, "size after that one");
		sStopStatus = B_OK;
		sStopAfter = 3;
		check(file.Write(100, text) == 3, "a short write inside");
		check(file.GetStat().st_size == 5010, "size does not go down");
		sStopAfter = SIZE_MAX;
		check(file.Write(file.GetStat().st_size, "end") == 3, "append");
	}
	std::string expected = "0123456789" + std::string(5000, 's') + "end";
	remount();
	check(read_file("short") == expected, "contents after a remount");
}


static void
test_user_memory()
{
	dirty_free_space();
	std::string text;
	for (int i = 0; text.size() < 300000; i++)
		text += std::to_string(i) + " ";
	text.resize(300000);
	for (int round = 0; round < 3; round++) {
		sLowMemory = round == 1;
		int mode = O_RDWR | O_CREAT | (round != 1 ? O_NOCACHE : 0);
		std::string name = "user" + std::to_string(round);
		// from sector and from odd addresses, and past the valid length
		off_t pos = round == 2 ? 100001 : 0;
		{
			File file(name.c_str(), mode);
			if (round == 2)
				check(file.SetSize(500000) == B_OK, "ftruncate");
			user_memcpy(sUser + round, text.data(), text.size());
			check(file.Write(pos, sUser + round, text.size())
				== (ssize_t)text.size(), "write from a program");
			size_t size = file.GetStat().st_size;
			std::string expected(size, '\0');
			expected.replace(pos, text.size(), text);
			std::string got(size, '?');
			check(file.Read(0, sUser + 3, size) == (ssize_t)size,
				"read into a program");
			user_memcpy(&got[0], sUser + 3, size);
			check(got == expected, "what was read");
		}
		File again(name.c_str(), O_RDWR);
		check(again.Cache()->disabled == 0, "the cache is on again");
		again.Close();
		sLowMemory = false;
		remount();
		std::string got = read_file(name.c_str());
		check(got.substr(pos, text.size()) == text, "after a remount");
		check(got.substr(0, pos) == std::string(pos, '\0'), "zeros before it");
	}
}


static void
test_rights()
{
	{
		File file("locked", O_RDWR | O_CREAT);
		file.Write(0, "contents");
		check(file.SetMode(0444) == B_OK, "chmod by the administrator");
		File open("open", O_RDWR | O_CREAT);
		open.Write(0, "contents");
	}
	unmount_disk();
	mount_disk("uid 500; gid 0;");
	sUser_ID = 1000;
	{
		File file("locked", O_RDONLY);
		check(file.SetSize(0) == B_NOT_ALLOWED, "truncate a read-only file");
		check(file.SetTime(1) == B_NOT_ALLOWED, "times of a read-only file");
		check(file.SetMode(0644) == B_NOT_ALLOWED, "make it writable");
		check(file.SetMode(0400) == B_OK, "a mode that changes nothing");
		check(file.ReadAll() == "contents", "contents of a read-only file");
		File open("open");
		check(open.SetMode(0444) == B_NOT_ALLOWED, "make it read-only");
		check(open.SetMode(0755) == B_OK, "a mode that changes nothing, too");
		check(open.SetTime(1600000000) == B_OK, "times of a writable file");
		check(open.SetSize(3) == B_OK, "truncate a writable file");
		// cp and tar make a read-only file, and then write it
		File copy("copy", O_WRONLY | O_CREAT, 0444);
		check(copy.Write(0, "copied") == 6, "write a file made read-only");
	}
	sUser_ID = 500;
	{
		File file("locked", O_RDONLY);
		check(file.SetSize(0) == B_NOT_ALLOWED, "truncate, as the owner");
		check(file.SetMode(0644) == B_OK, "chmod, as the owner");
		check(file.SetSize(3) == B_OK, "truncate after that");
	}
	sUser_ID = 0;
	remount();
	check(read_file("locked") == "con" && read_file("open") == "con"
		&& read_file("copy") == "copied", "contents after a remount");
}


static void
test_times()
{
	const time_t kOld = 1500000000;
	{
		File file("copy", O_RDWR | O_CREAT);
		file.Write(0, "data");
		check(file.SetTime(kOld) == B_OK, "set the time, as cp -p does");
		check(file.Close() == B_OK, "close");
		File sparse("sparse", O_RDWR | O_CREAT);
		sparse.Write(9000, "data");
		sparse.SetTime(kOld);
		File later("later", O_RDWR | O_CREAT);
		later.SetTime(kOld);
		later.Write(0, "data");
	}
	remount();
	check(File("copy").GetStat().st_mtim.tv_sec == kOld,
		"the time that was set stays");
	check(File("sparse").GetStat().st_mtim.tv_sec == kOld,
		"also after the valid length moved");
	check(File("later").GetStat().st_mtim.tv_sec == sClock,
		"a write after that sets the current time");
}


// Only the access time is set, while the data still has to be written.
static void
test_access_time()
{
	const time_t kOld = 1500000000;
	sClock = 1766000000;
	{
		File file("read", O_RDWR | O_CREAT);
		file.Write(0, "text");
		file.Sync();
		sClock += 50;
		file.Write(0, "data");
		check(file.SetAccessTime(kOld) == B_OK, "set the access time");
		sClock += 100;
		check(file.Close() == B_OK, "close");
		File mapped("mapped", O_RDWR | O_CREAT);
		mapped.SetSize(2 * B_PAGE_SIZE);
		mapped.Sync();
		mapped.Map(0, "data");
		check(mapped.SetAccessTime(kOld) == B_OK, "set that of a mapping");
		File after("after", O_RDWR | O_CREAT);
		after.SetSize(2 * B_PAGE_SIZE);
		after.Sync();
		after.SetAccessTime(kOld);
		sClock += 50;
		after.Map(0, "data");
		File kept("kept", O_RDWR | O_CREAT);
		kept.Write(0, "data");
		kept.SetTime(kOld);
		check(kept.SetAccessTime(kOld + 10) == B_OK, "after the other one");
		File later("written", O_RDWR | O_CREAT);
		later.Write(0, "data");
		later.SetAccessTime(kOld);
		later.Write(4, "more");
	}
	sClock += 100;
	{
		File closed("read");
		check(closed.SetAccessTime(kOld + 20) == B_OK, "nothing to write");
	}
	remount();
	struct stat stat = File("read").GetStat();
	check(stat.st_atim.tv_sec == kOld + 20 && stat.st_mtim.tv_sec == 1766000150,
		"the access time that was set, and the time of the close");
	check(File("mapped").GetStat().st_atim.tv_sec == kOld, "of the mapping");
	stat = File("after").GetStat();
	check(stat.st_atim.tv_sec == kOld && stat.st_mtim.tv_sec == 1766000200,
		"a write through mmap() after that sets the modification time");
	stat = File("kept").GetStat();
	check(stat.st_atim.tv_sec == kOld + 10 && stat.st_mtim.tv_sec == kOld,
		"both times that were set");
	stat = File("written").GetStat();
	check(stat.st_atim.tv_sec == 1766000200
		&& stat.st_mtim.tv_sec == 1766000200, "a write sets both again");
}


// Gives the file "aXb" a name with half a surrogate pair, as Windows allows.
static void
break_name()
{
	const uint8 kName[] = { 0xc1, 0, 'a', 0, 'X', 0, 'b', 0 };
	for (size_t at = 64; at + 32 <= sDisk.size(); at += 32) {
		if (memcmp(&sDisk[at], kName, sizeof(kName)) != 0)
			continue;
		sDisk[at + 4] = 0x01;
		sDisk[at + 5] = 0xd8;
		uint16 hash = 0;
		const uint8 kUpper[] = { 'A', 0, 0x01, 0xd8, 'B', 0 };
		for (uint8 byte : kUpper)
			hash = (uint16)((hash << 15) | (hash >> 1)) + byte;
		uint8* set = &sDisk[at - 64];
		memcpy(set + 36, &hash, 2);
		uint16 sum = 0;
		for (int i = 0; i < 96; i++) {
			if (i != 2 && i != 3)
				sum = (uint16)((sum << 15) | (sum >> 1)) + set[i];
		}
		memcpy(set + 2, &sum, 2);
		return;
	}
	test_panic("name not found");
}


static void
test_name()
{
	{
		File first("before", O_RDWR | O_CREAT);
		File broken("aXb", O_RDWR | O_CREAT);
		broken.Write(0, "data");
		File last("last", O_RDWR | O_CREAT);
	}
	unmount_disk();
	break_name();
	mount_disk();
	const char* kListed = "a\xef\xbf\xbd" "b";
	status_t status;
	std::vector<std::string> names = list_root(&status);
	check(status == B_OK, "list the folder");
	check(names == std::vector<std::string>({ ".", "..", kListed, "before",
		"last" }), "all names are there");
	check(read_file(kListed) == "data", "open it by the listed name");
	check(root()->ops->rename(&sVolume, root(), kListed, root(), "good")
		== B_OK, "rename it");
	remount();
	check(read_file("good") == "data", "after the rename");
	{
		File broken("aXb", O_RDWR | O_CREAT);
	}
	unmount_disk();
	break_name();
	mount_disk();
	check(root()->ops->unlink(&sVolume, root(), kListed) == B_OK, "delete it");
	names = list_root(&status);
	check(names.size() == 5 && status == B_OK, "list after that");
}


// The page writer has a page of a file, and gets to write it only after the file
// was cut and written again.
static void
test_page_in_flight_cut()
{
	dirty_free_space();
	const std::string before(8 * B_PAGE_SIZE, 'a');
	const std::string after(8 * B_PAGE_SIZE, 'b');
	{
		File file("again", O_RDWR | O_CREAT);
		file.Write(0, before);
		start_page_write(file.Cache(), 2);
		check(file.SetSize(0) == B_OK, "cut it");
		check(file.Write(0, after) == (ssize_t)after.size(), "write again");
		check(file.Sync() == B_OK, "fsync");
		finish_page_writes();
		check(file.Close() == B_OK, "close");
	}
	{
		File file("grown", O_RDWR | O_CREAT);
		file.Write(0, before);
		start_page_write(file.Cache(), 5);
		check(file.SetSize(0) == B_OK, "cut it");
		check(file.SetSize(before.size()) == B_OK, "make it longer again");
		finish_page_writes();
		check(file.Close() == B_OK, "close");
	}
	{
		// A write() that fails takes its size back: that cuts the file, too.
		File file("undone", O_RDWR | O_CREAT);
		file.Write(0, "start");
		sStopAfter = 3 * B_PAGE_SIZE;
		sStopStatus = B_IO_ERROR;
		check(file.Write(5, before) == B_IO_ERROR, "a write that fails");
		sStopAfter = SIZE_MAX;
		sStopStatus = B_OK;
		check(file.Write(5, after) == (ssize_t)after.size(), "once more");
	}
	remount();
	check(read_file("again") == after, "the new data stays");
	check(read_file("grown") == std::string(before.size(), '\0'),
		"and no old data comes back");
	check(read_file("undone") == "start" + after, "after a failed write");
}


// A write that was on its way when the file was cut has nothing left to do.
static void
test_write_past_end()
{
	File file("cut", O_RDWR | O_CREAT);
	file.Write(0, std::string(100, 'c'));
	std::vector<uint8> data(3 * B_PAGE_SIZE, 'x');
	for (off_t pos : { 0, B_PAGE_SIZE, 100 * B_PAGE_SIZE }) {
		iovec vec = { data.data(), data.size() };
		size_t size = data.size();
		check(file.Node()->ops->write_pages(&sVolume, file.Node(), NULL, pos,
			&vec, 1, &size) == B_OK, "it is no error");
		check(size == data.size(), "all of it is done");
	}
}


// close(), fsync() and sync() while the page writer, or a program that reads,
// has a page.
static void
test_page_in_flight_commit()
{
	dirty_free_space();
	const std::string data(8 * B_PAGE_SIZE, 'd');
	for (int round = 0; round < 6; round++) {
		std::string name = "file" + std::to_string(round);
		File file(name.c_str(), O_RDWR | O_CREAT);
		file.Write(0, data);
		if (round < 3)
			start_page_write(file.Cache(), 3);
		else
			file.Cache()->pages[3].reading = true;
		status_t status = round % 3 == 0 ? file.Close()
			: round % 3 == 1 ? file.Sync() : sync_volume();
		check(status == B_OK, "commit");
		if (round % 3 == 0) {
			cut_power();
			check(read_file(name.c_str()) == data, "after a power cut");
		}
	}

	File file("bad", O_RDWR | O_CREAT);
	file.Write(0, data);
	sBadSectors.insert(file.Sector(3 * B_PAGE_SIZE));
	start_page_write(file.Cache(), 3);
	check(file.Sync() == B_IO_ERROR, "fsync() when that page fails");
	start_page_write(file.Cache(), 3);
	check(file.Close() == B_IO_ERROR, "close() when that page fails");
	File again("bad");
	start_page_write(again.Cache(), 3);
	check(sync_volume() == B_IO_ERROR, "sync() when that page fails");
	check(again.Private()->CommittedValid() == 0, "it is not called good");
	sBadSectors.clear();
	check(again.Close() == B_OK, "close() when the disk takes it");
	remount();
	check(read_file("bad") == data, "and then it is there");
}


static void
unlink_root(const char* name)
{
	check(root()->ops->unlink(&sVolume, root(), name) == B_OK, "unlink");
}


// write() far behind the end.
static void
test_gap_write()
{
	dirty_free_space();
	const off_t far = 20 * kMiB;
	{
		// another program deletes it
		File file("deleted", O_RDWR | O_CREAT);
		uint64 before = sBytesWritten;
		sOther = [] { unlink_root("deleted"); };
		check(file.Write(far, "end") == B_ENTRY_NOT_FOUND,
			"deleting the file ends the write()");
		check(sBytesWritten - before < 2 * kMiB, "at once");
		sOther = NULL;
	}
	{
		File file("signal", O_RDWR | O_CREAT);
		file.Write(0, "start");
		uint64 before = sBytesWritten;
		sInterrupted = true;
		check(file.Write(far, "end") == B_INTERRUPTED, "a signal ends it");
		sInterrupted = false;
		check(sBytesWritten - before < 2 * kMiB, "at once");
		check(file.GetStat().st_size == 5, "with the size it had");
		check(file.ReadAll() == "start", "and what was in it");
	}
	{
		// sync() does not wait for the end
		File file("synced", O_RDWR | O_CREAT);
		uint64 written = 0;
		uint64 before = sBytesWritten;
		sOther = [&] {
			check(sync_volume() == B_OK, "sync() meanwhile");
			written = sBytesWritten - before;
		};
		check(file.Write(far, "end") == 3, "write() behind the end");
		check(written > 0 && written < 2 * kMiB, "sync() did not wait");
		unlink_root("synced");
	}
	{
		// another program uses the file, and this one gets a signal
		File file("both", O_RDWR | O_CREAT);
		sOther = [&] {
			File other("both");
			check(other.Write(0, "other") == 5, "write meanwhile");
			sInterrupted = true;
		};
		check(file.Write(far, "end") == B_INTERRUPTED, "a signal ends it");
		sInterrupted = false;
		check(file.GetStat().st_size == far + 3,
			"what the other one has seen is not taken back");
		std::string start(5, '?');
		check(file.Read(0, &start[0], 5) == 5 && start == "other",
			"the other data stays");
		unlink_root("both");
	}
	{
		// another program cuts it
		File file("cut", O_RDWR | O_CREAT);
		sOther = [] { check(File("cut").SetSize(0) == B_OK, "cut meanwhile"); };
		check(file.Write(5 * kMiB, "end") == 3, "write() behind the end");
		check(file.GetStat().st_size == 5 * (off_t)kMiB + 3, "size after it");
	}
	{
		// a temporary file, deleted before it is used
		File file("temporary", O_RDWR | O_CREAT);
		unlink_root("temporary");
		check(file.Write(5 * kMiB, "end") == 3, "write() to a deleted file");
		std::string expected(5 * kMiB, '\0');
		check(file.ReadAll() == expected + "end", "what is in it");
	}
	remount();
	check(read_file("cut") == std::string(5 * kMiB, '\0') + "end",
		"after a remount");
	check(read_file("signal") == "start", "the interrupted one");
}


// The same through mmap(): the page writer fills the gap.
static void
test_gap_mmap()
{
	dirty_free_space();
	const off_t far = 20 * kMiB;
	{
		File file("deleted", O_RDWR | O_CREAT);
		check(file.SetSize(far + 100) == B_OK, "ftruncate");
		file.Map(far, "end");
		uint64 before = sBytesWritten;
		run_page_writer(file.Cache());
		check(sBytesWritten - before < 2 * kMiB,
			"the page writer goes on to other files after a part");
		check(file.Cache()->pages[far / B_PAGE_SIZE].dirty,
			"and the page stays modified");
		check(!file.Cache()->pages[far / B_PAGE_SIZE].failed,
			"which is no failure");
		unlink_root("deleted");
		before = sBytesWritten;
		check(file.Close() == B_OK, "close() of the deleted file");
		check(sBytesWritten - before < 2 * kMiB, "nothing more is written");
	}
	{
		File file("kept", O_RDWR | O_CREAT);
		file.Write(0, "start");
		check(file.SetSize(far + 3) == B_OK, "ftruncate");
		file.Map(far, "end");
		uint64 before = sBytesWritten;
		check(file.Close() == B_OK, "close() is not msync()");
		check(sBytesWritten - before < 2 * kMiB, "so it does not wait");
		File again("kept");
		check(again.Private()->CommittedValid() >= 5, "what was written is safe");
		sInterrupted = true;
		check(again.Sync() == B_INTERRUPTED, "a signal ends fsync()");
		sInterrupted = false;
		check(again.Sync() == B_OK, "fsync() goes on to the end");
	}
	cut_power();
	check(read_file("kept") == "start" + std::string(far - 5, '\0') + "end",
		"after a power cut");
}


// A bad sector in the gap: the data behind it cannot be written, and the rest
// of the file can.
static void
test_gap_bad_sector()
{
	dirty_free_space();
	File file("bad", O_RDWR | O_CREAT);
	file.Write(0, "start");
	check(file.SetSize(kMiB) == B_OK, "ftruncate");
	sBadSectors.insert(file.Sector(300000));
	file.Map(600000, "end");
	check(file.Close() == B_IO_ERROR, "close() says so");
	check(((Volume*)sVolume.private_volume)->IsReadOnly() == false,
		"the volume stays writable");
	cut_power();
	check(read_file("bad").substr(0, 5) == "start", "the start is there");
	sBadSectors.clear();
}


static void
test_mmap_close()
{
	dirty_free_space();
	{
		File file("map", O_RDWR | O_CREAT);
		check(file.SetSize(100000) == B_OK, "ftruncate");
		check(sync_disk() == B_OK, "sync");
		file.Map(50000, "mapped");
		check(file.Close() == B_OK, "close");
	}
	cut_power();
	check(read_file("map").substr(50000, 6) == "mapped",
		"written through mmap() only, after a power cut");
}


static void
test_grow_error()
{
	File file("page", O_RDWR | O_CREAT);
	file.Write(0, "0123456789");
	sClearStatus = B_IO_ERROR;
	check(file.SetSize(5000) == B_IO_ERROR, "an ftruncate() that fails");
	check(file.GetStat().st_size == 10, "leaves the size as it was");
	check(file.ReadAll() == "0123456789", "and the contents");

	File big("big", O_RDWR | O_CREAT);
	check(big.SetSize(20 * kMiB - 1) == B_OK, "ftruncate");
	uint64 before = sBytesWritten;
	check(big.SetSize(20 * kMiB) == B_OK, "ftruncate by one byte");
	check(sync_disk() == B_OK, "sync");
	check(sBytesWritten - before < 256 * 1024, "does not write the file");
}


static void
test_sync_ends()
{
	// Another program makes a file each time that sync() is done with one.
	std::vector<File*> files;
	std::function<void()> make = [&] {
		files.push_back(new File(("new" + std::to_string(files.size())).c_str(),
			O_RDWR | O_CREAT));
		files.back()->Write(0, "data");
		if (files.size() < 60)
			sOther = make;
	};
	File first("first", O_RDWR | O_CREAT);
	first.Write(0, "data");
	sOther = make;
	sync_volume();
	sOther = NULL;
	check(files.size() < 20, "sync() does not go on with the new files");
	check(sync_disk() == B_OK, "sync() after that");

	// The disk refuses everything, and takes its time.
	for (int i = 0; i < 20; i++) {
		files.push_back(new File(("slow" + std::to_string(i)).c_str(),
			O_RDWR | O_CREAT));
		files.back()->Write(0, "data");
		sBadSectors.insert(files.back()->Sector(0));
	}
	sTimeToFail = 8 * 1000 * 1000;
	const bigtime_t before = sTime;
	check(sync_volume() == B_IO_ERROR, "sync() of a disk that fails");
	check(sTime - before <= 50 * 1000 * 1000, "gives up for all files at once");
	sBadSectors.clear();
	check(sync_disk() == B_OK, "sync() when it works again");
	for (File* file : files)
		delete file;
}


static bool
is_marked_dirty()
{
	return (sDisk[106] & 2) != 0;
}


static void
test_forced_unmount()
{
	{
		File file("lost", O_RDWR | O_CREAT);
		file.Write(0, std::string(20000, 'l'));
		sBadSectors.insert(file.Sector(8192));
		check(file.Close() == B_IO_ERROR, "close()");
	}
	check(unmount_disk() == B_IO_ERROR, "unmount by force");
	check(is_marked_dirty(), "the volume is not called clean");
	sBadSectors.clear();
	mark_clean();
	mount_disk();
	{
		File file("more", O_RDWR | O_CREAT);
	}
	check(unmount_disk() == B_OK, "unmount");
	check(!is_marked_dirty(), "clean when nothing was lost");
	mount_disk();
}


/*!	Does \a operation, and what another thread does when the AllocLock(), or
	what \a lock names, is given back for the \a step-th time. The other one
	waits as long as \a waits says that a lock it needs is taken.
*/
static void
race(const std::function<bool()>& waits, int step,
	const std::function<void()>& operation, const std::function<void()>& other,
	const char* lock = "exfat allocation")
{
	bool done = false;
	std::function<void()> attempt = [&] {
		if (--step > 0 || waits()) {
			sOther = attempt;
			return;
		}
		done = true;
		other();
	};
	sOtherLock = lock;
	sOther = attempt;
	operation();
	sOther = NULL;
	sOtherLock = "exfat writer";
	if (!done)
		other();
}


static void
race(Inode* inode, int step, const std::function<void()>& operation,
	const std::function<void()>& other)
{
	race([inode] { return inode->Lock()->writers > 0; }, step, operation,
		other);
}


static const int kRaceSteps = 5;
	// more often than one operation gives the lock back


// A folder that is in use.
class Folder {
public:
	Folder() : fID(1) { acquire_vnode(&sVolume, 1); }
	Folder(const Folder& parent, const char* name)
	{
		if (Ops()->lookup(&sVolume, parent.Node(), name, &fID) != B_OK)
			test_panic("no such folder");
	}
	Folder(const Folder&) = delete;
	~Folder() { put_vnode(&sVolume, fID); }

	fs_vnode* Node() const { return &sNodes[fID].node; }
	Inode* Private() const { return (Inode*)Node()->private_node; }

	status_t MakeFolder(const char* name) const
		{ return Ops()->create_dir(&sVolume, Node(), name, 0755); }
	status_t RemoveFolder(const char* name) const
		{ return Ops()->remove_dir(&sVolume, Node(), name); }
	status_t Unlink(const char* name) const
		{ return Ops()->unlink(&sVolume, Node(), name); }
	status_t Rename(const char* name, const Folder& to, const char* newName)
		const
	{
		return Ops()->rename(&sVolume, Node(), name, to.Node(), newName);
	}

	status_t MakeFile(const std::string& name, const std::string& text = "")
		const
	{
		void* cookie;
		ino_t id;
		status_t status = Ops()->create(&sVolume, Node(), name.c_str(), O_RDWR,
			0644, &cookie, &id);
		if (status != B_OK)
			return status;
		size_t size = text.size();
		if (size > 0) {
			status = Ops()->write(&sVolume, &sNodes[id].node, cookie, 0,
				text.data(), &size);
		}
		_Close(id, cookie);
		return status;
	}

	std::string ReadFile(const std::string& name) const
	{
		ino_t id;
		void* cookie;
		if (Ops()->lookup(&sVolume, Node(), name.c_str(), &id) != B_OK)
			return "not there";
		fs_vnode* node = &sNodes[id].node;
		if (Ops()->open(&sVolume, node, O_RDONLY, &cookie) != B_OK)
			return "not opened";
		std::string text(((Inode*)node->private_node)->Size(), '?');
		size_t size = text.size();
		status_t status = size == 0 ? (status_t)B_OK
			: Ops()->read(&sVolume, node, cookie, 0, &text[0], &size);
		_Close(id, cookie);
		return status == B_OK ? text : "not read";
	}

	bool Has(const char* name) const
	{
		ino_t id;
		if (Ops()->lookup(&sVolume, Node(), name, &id) != B_OK)
			return false;
		put_vnode(&sVolume, id);
		return true;
	}

private:
	static fs_vnode_ops* Ops() { return root()->ops; }
	static void _Close(ino_t id, void* cookie)
	{
		Ops()->close(&sVolume, &sNodes[id].node, cookie);
		Ops()->free_cookie(&sVolume, &sNodes[id].node, cookie);
		put_vnode(&sVolume, id);
	}

	ino_t	fID;
};


static bool
is_renaming()
{
	return ((Volume*)sVolume.private_volume)->RenameLock().held;
}


//!	Makes files until the next one, of the same size, needs a new cluster.
static int
fill_folder(const Folder& folder)
{
	int files = 0;
	for (; files < 1000; files++) {
		const off_t before = folder.Private()->Size();
		const std::string name = "f" + std::to_string(1000 + files);
		check(folder.MakeFile(name) == B_OK, "fill the folder");
		if (files > 0 && folder.Private()->Size() > before) {
			// this one was the first that did not fit
			check(folder.Unlink(name.c_str()) == B_OK, "unlink it");
			// (the folder keeps the cluster: fill that one as well)
			break;
		}
	}
	const off_t size = folder.Private()->Size();
	int entries = size / 32;
	const uint8 kUsed = 0x80;
	// what is left, by looking at the disk
	int sets = 0;
	int free = 0;
	for (int i = 0; i < entries; i++) {
		off_t at;
		if (folder.Private()->FindBlock((off_t)i * 32, at) != B_OK)
			test_panic("a folder without blocks");
		const uint8* block = (const uint8*)block_cache_get(NULL,
			at / sBlockSize);
		if ((block[at % sBlockSize] & kUsed) != 0)
			free = 0;
		else if (free != 0 || (at + 32) % sBlockSize != 0)
			free++;
			// (no set starts with the last entry of a block)
		if (free == 3) {
			sets++;
			free = 0;
		}
	}
	for (; sets > 0; sets--, files++) {
		check(folder.MakeFile("g" + std::to_string(1000 + files)) == B_OK,
			"fill the rest");
	}
	check(folder.Private()->Size() == size, "the folder is full");
	return files;
}


// Another thread uses a file while it gets another name.
static void
test_rename_race()
{
	dirty_free_space();
	const std::string longText(8 * B_PAGE_SIZE, 'a');
	const std::string otherText(8 * B_PAGE_SIZE, 'z');
	// only the capitals change, a new name, and the name of another file
	for (const char* newName : { "FILE", "moved", "taken" }) {
		for (int step = 1; step <= kRaceSteps; step++) {
			auto rename = [&] {
				check(root()->ops->rename(&sVolume, root(), "file", root(),
					newName) == B_OK, "rename");
			};
			auto start = [&] {
				File taken("taken", O_RDWR | O_CREAT);
				taken.Write(0, "taken");
			};
			auto finish = [&](const std::string& expected, const char* what) {
				remount();
				check(read_file(newName) == expected, what);
				unlink_root(newName);
				if (strcmp(newName, "taken") != 0)
					unlink_root("taken");
			};

			start();
			{
				File file("file", O_RDWR | O_CREAT);
				file.Write(0, longText);
				check(file.Sync() == B_OK, "fsync");
				race(file.Private(), step, rename, [&] {
					check(file.SetSize(100) == B_OK, "cut it meanwhile");
				});
				check(file.GetStat().st_size == 100, "it stays cut");
				// This takes the clusters that are free now.
				File other("other", O_RDWR | O_CREAT);
				other.Write(0, otherText);
				check(other.Sync() == B_OK, "fsync of the other file");
				file.Write(5000, "tail");
			}
			check(read_file("other") == otherText, "the other file is whole");
			finish(longText.substr(0, 100) + std::string(4900, '\0') + "tail",
				"the file that was cut");
			unlink_root("other");

			start();
			{
				File file("file", O_RDWR | O_CREAT);
				file.Write(0, "start");
				check(file.Sync() == B_OK, "fsync");
				race(file.Private(), step, rename, [&] {
					check(file.Write(5, longText) == (ssize_t)longText.size(),
						"write meanwhile");
				});
				check(file.ReadAll() == "start" + longText, "all of it");
			}
			finish("start" + longText, "the file that grew");

			start();
			{
				File file("file", O_RDWR | O_CREAT);
				file.Write(0, longText);
				race(file.Private(), step, rename, [&] {
					check(file.Sync() == B_OK, "fsync meanwhile");
					check(file.SetTime(1700000000) == B_OK,
						"set the time meanwhile");
				});
				check(file.GetStat().st_mtim.tv_sec == 1700000000,
					"the time stays");
			}
			finish(longText, "the file that was saved");
		}
	}
}


// Another thread makes files in a folder while that gets another name.
static void
test_rename_folder_race()
{
	for (const char* newName : { "FOLDER", "moved" }) {
		for (int step = 1; step <= kRaceSteps; step++) {
			fs_vnode_ops* ops = root()->ops;
			check(ops->create_dir(&sVolume, root(), "folder", 0755) == B_OK,
				"make the folder");
			ino_t id;
			if (ops->lookup(&sVolume, root(), "folder", &id) != B_OK)
				test_panic("no folder");
			fs_vnode* node = &sNodes[id].node;
			// More than fit into one cluster.
			const int kFiles = 100;
			race((Inode*)node->private_node, step, [&] {
				check(ops->rename(&sVolume, root(), "folder", root(), newName)
					== B_OK, "rename");
			}, [&] {
				for (int i = 0; i < kFiles; i++) {
					void* cookie;
					ino_t file;
					status_t status = ops->create(&sVolume, node,
						("file" + std::to_string(i)).c_str(), O_RDWR, 0644,
						&cookie, &file);
					check(status == B_OK, "make a file meanwhile");
					if (status != B_OK)
						return;
					fs_vnode* created = &sNodes[file].node;
					ops->close(&sVolume, created, cookie);
					ops->free_cookie(&sVolume, created, cookie);
					put_vnode(&sVolume, file);
				}
			});
			put_vnode(&sVolume, id);
			remount();

			ops = root()->ops;
			if (ops->lookup(&sVolume, root(), newName, &id) != B_OK)
				test_panic("the folder is gone");
			node = &sNodes[id].node;
			for (int i = 0; i < kFiles; i++) {
				const std::string name = "file" + std::to_string(i);
				if (ops->unlink(&sVolume, node, name.c_str()) != B_OK) {
					check(false, "a file of the folder is there");
					break;
				}
			}
			put_vnode(&sVolume, id);
			check(ops->remove_dir(&sVolume, root(), newName) == B_OK,
				"remove the folder");
		}
	}
}


static void
test_unlink_race()
{
	const std::string text(8 * B_PAGE_SIZE, 'u');
	for (int step = 1; step <= kRaceSteps; step++) {
		File file("file", O_RDWR | O_CREAT);
		file.Write(0, "start");
		race(file.Private(), step, [] { unlink_root("file"); }, [&] {
			check(file.Write(5, text) == (ssize_t)text.size(),
				"write meanwhile");
		});
		check(file.ReadAll() == "start" + text, "a deleted file can be used");
		check(file.Close() == B_OK, "close");
	}
}


// A label with half a surrogate pair is only repaired for the person who reads
// it, not on the disk.
static void
test_label()
{
	unmount_disk();
	uint32 heap;
	uint32 rootCluster;
	memcpy(&heap, &sDisk[88], 4);
	memcpy(&rootCluster, &sDisk[96], 4);
	const size_t at = ((size_t)heap << sDisk[108])
		+ ((size_t)(rootCluster - 2) << (sDisk[108] + sDisk[109]));
	if ((sDisk[at] & 0x7f) != 3)
		test_panic("no label");
	const std::vector<uint8> before(&sDisk[at], &sDisk[at] + 32);
	const uint8 kLabel[32] = { 0x83, 3, 'a', 0, 0x01, 0xd8, 'b', 0 };
	memcpy(&sDisk[at], kLabel, sizeof(kLabel));
	mount_disk();
	fs_info info;
	sVolume.ops->read_fs_info(&sVolume, &info);
	check(strcmp(info.volume_name, "a\xef\xbf\xbd" "b") == 0,
		"the label can be read");
	{
		File file("file", O_RDWR | O_CREAT);
		file.Write(0, "data");
	}
	check(unmount_disk() == B_OK, "unmount");
	check(memcmp(&sDisk[at], kLabel, sizeof(kLabel)) == 0,
		"the label on the disk is as it was");
	std::copy(before.begin(), before.end(), sDisk.begin() + at);
}


// A damaged entry: the file claims more clusters than there are behind its
// first one.
static void
test_heap_end()
{
	File file("file", O_RDWR | O_CREAT);
	file.Write(0, "data");
	check(file.Sync() == B_OK, "fsync");
	Inode* inode = file.Private();
	Volume* volume = (Volume*)sVolume.private_volume;
	const uint32 cluster = volume->ClusterSize();
	const uint32 last = volume->Disk()->cluster_count + 1;
	const uint32 first = inode->StartCluster();
	const off_t size = inode->Size();
	const uint8 flags = inode->StreamFlags();
	auto set = [&](uint32 start, off_t length, uint8 streamFlags) {
		inode->AdoptStream(start, length, 0, streamFlags, inode->Attributes(),
			inode->ChunkCount(), inode->Cluster(), inode->Offset(),
			inode->NameHash(), true);
	};
	set(last - 1, 100 * (off_t)cluster, 3);
	off_t physical;
	off_t run = 0;
	check(inode->FindBlock(0, physical, &run, kMiB) == B_OK, "find it");
	check(run == 2 * (off_t)cluster, "the run ends with the last cluster");
	check(inode->FindBlock(cluster + 512, physical, &run, kMiB) == B_OK,
		"find the last cluster");
	check(run == (off_t)cluster - 512, "the rest of the last cluster");
	check(inode->FindBlock(2 * (off_t)cluster, physical, &run, kMiB)
		== B_BAD_DATA, "nothing behind it");
	set(first, size, flags);
}


// A file goes one folder up, and there is no room for its entry there.
static void
test_move_up()
{
	const std::string text(3 * B_PAGE_SIZE, 'm');
	check(Folder().MakeFolder("p") == B_OK, "make a folder");
	for (bool top : { true, false }) {
		{
			Folder root;
			Folder other(root, "p");
			const Folder& parent = top ? root : other;
			check(parent.MakeFolder("d") == B_OK, "make a folder in it");
			Folder folder(parent, "d");
			check(folder.MakeFile("moved", text) == B_OK, "make a file");
			fill_folder(parent);
			const off_t size = parent.Private()->Size();
			check(folder.Rename("moved", parent, "moved") == B_OK, "move it");
			check(parent.Private()->Size() > size, "the folder grew");
			check(parent.ReadFile("moved") == text, "the file is there");
			// These need a cluster more.
			for (int i = 0; i < 200; i++) {
				check(parent.MakeFile("after" + std::to_string(i)) == B_OK,
					"make files after that");
			}
			check(parent.ReadFile("moved") == text, "it is still there");
		}
		remount();
		Folder root;
		Folder other(root, "p");
		const Folder& parent = top ? root : other;
		check(parent.ReadFile("moved") == text, "after a remount");
		check(parent.ReadFile("after199") == "", "the others too");
	}
}


// An empty folder is replaced, and gets a file at that moment.
static void
test_replace_folder_race()
{
	for (int step = 1; step <= kRaceSteps; step++) {
		{
			Folder root;
			check(root.MakeFolder("source") == B_OK, "make a folder");
			check(root.MakeFolder("empty") == B_OK, "make another one");
			check(Folder(root, "source").MakeFile("inside", "text") == B_OK,
				"make a file");
			Folder empty(root, "empty");
			status_t made = B_ERROR;
			status_t renamed = B_ERROR;
			race(empty.Private(), step, [&] {
				renamed = root.Rename("source", root, "empty");
			}, [&] {
				made = empty.MakeFile("new", "data");
			});
			if (made == B_OK) {
				check(renamed == B_DIRECTORY_NOT_EMPTY,
					"a folder with a file is not replaced");
				check(empty.ReadFile("new") == "data", "the file is there");
				check(empty.Unlink("new") == B_OK, "unlink");
				check(root.RemoveFolder("empty") == B_OK, "remove the folder");
			} else {
				check(made == B_ENTRY_NOT_FOUND, "the folder is gone");
				check(renamed == B_OK, "it was replaced");
				check(root.Rename("empty", root, "source") == B_OK, "back");
			}
		}
		remount();
		Folder root;
		check(Folder(root, "source").ReadFile("inside") == "text",
			"the folder that was moved");
		check(Folder(root, "source").Unlink("inside") == B_OK, "unlink");
		check(root.RemoveFolder("source") == B_OK, "remove it");
	}
}


// Something is replaced while the folder one level up grows.
static void
test_replace_grow_race()
{
	for (int step = 1; step <= kRaceSteps; step++) {
		{
			Folder root;
			check(root.MakeFolder("p") == B_OK, "make a folder");
			Folder parent(root, "p");
			check(parent.MakeFolder("d") == B_OK, "make a folder in it");
			Folder folder(parent, "d");
			check(folder.MakeFile("a", "new") == B_OK, "make a file");
			check(folder.MakeFile("b", "old") == B_OK, "make another one");
			fill_folder(parent);
			race(parent.Private(), step, [&] {
				check(folder.Rename("a", folder, "b") == B_OK, "replace");
			}, [&] {
				check(parent.MakeFile("last", "last") == B_OK,
					"make a file meanwhile");
			});
			check(parent.ReadFile("last") == "last", "the file is there");
			check(folder.ReadFile("b") == "new", "the other was replaced");
		}
		remount();
		Folder root;
		{
			Folder parent(root, "p");
			check(parent.ReadFile("last") == "last", "after a remount");
		}
		const std::string name = "p" + std::to_string(step);
		check(root.Rename("p", root, name.c_str()) == B_OK, "put it aside");
	}
}


// A folder is removed, and somebody who still has it makes or moves something
// there.
static void
test_removed_folder()
{
	Folder root;
	check(root.MakeFile("file", "text") == B_OK, "make a file");
	check(root.MakeFolder("folder") == B_OK, "make a folder");
	for (int step = 1; step <= kRaceSteps + 1; step++) {
		check(root.MakeFolder("gone") == B_OK, "make the folder");
		Folder gone(root, "gone");
		auto remove = [&] {
			check(root.RemoveFolder("gone") == B_OK, "remove it");
		};
		if (step > kRaceSteps)
			remove();
		else {
			// While the folder is removed. This one can win.
			status_t made = B_ERROR;
			status_t removed = B_ERROR;
			race(root.Private(), step, [&] {
				made = gone.MakeFile("new");
			}, [&] {
				removed = root.RemoveFolder("gone");
			});
			check((made == B_OK) != (removed == B_OK), "one of them");
			if (removed != B_OK) {
				check(removed == B_DIRECTORY_NOT_EMPTY, "it is in use");
				check(gone.Unlink("new") == B_OK, "unlink");
				remove();
			}
		}
		check(gone.MakeFile("new") == B_ENTRY_NOT_FOUND, "no file there");
		check(gone.MakeFolder("new") == B_ENTRY_NOT_FOUND, "no folder there");
		check(root.Rename("file", gone, "file") == B_ENTRY_NOT_FOUND,
			"nor one that was somewhere else");
		check(root.Rename("folder", gone, "folder") == B_ENTRY_NOT_FOUND,
			"nor a folder");
	}
	check(root.ReadFile("file") == "text", "the file is where it was");
	check(root.Has("folder"), "and the folder");
}


// The folder above the removed one is gone as well.
static void
test_removed_folder_above()
{
	Folder root;
	check(root.MakeFile("file", "text") == B_OK, "make a file");
	check(root.MakeFolder("above") == B_OK, "make a folder");
	Folder* above = new Folder(root, "above");
	check(above->MakeFolder("gone") == B_OK, "make a folder in it");
	Folder gone(*above, "gone");
	check(above->RemoveFolder("gone") == B_OK, "remove that one");
	delete above;
	check(root.RemoveFolder("above") == B_OK, "and the one above it");
	check(gone.MakeFile("new") == B_ENTRY_NOT_FOUND, "no file there");
	check(gone.MakeFolder("new") == B_ENTRY_NOT_FOUND, "no folder there");
	check(gone.Unlink("file") == B_ENTRY_NOT_FOUND, "nothing to unlink");
	check(gone.RemoveFolder("file") == B_ENTRY_NOT_FOUND, "or to remove");
	check(root.Rename("file", gone, "file") == B_ENTRY_NOT_FOUND,
		"nothing goes there");
	check(gone.Rename("file", root, "other") == B_ENTRY_NOT_FOUND,
		"nothing comes from there");
	check(gone.Rename("file", gone, "other") == B_ENTRY_NOT_FOUND,
		"or is renamed there");
	check(root.ReadFile("file") == "text", "the file is where it was");
}


// A temporary file is used on after its folder is removed.
static void
test_deleted_in_removed_folder()
{
	const std::string text(5 * B_PAGE_SIZE, 't');
	Folder root;
	check(root.MakeFolder("tmp") == B_OK, "make a folder");
	void* cookie;
	ino_t id;
	fs_vnode_ops* ops = ::root()->ops;
	{
		Folder folder(root, "tmp");
		check(ops->create(&sVolume, folder.Node(), "file", O_RDWR, 0644,
			&cookie, &id) == B_OK, "make a file");
		check(folder.Unlink("file") == B_OK, "unlink it");
	}
	check(root.RemoveFolder("tmp") == B_OK, "remove the folder");
	// (the kernel can forget a folder that nobody uses at any time)
	fs_vnode* node = &sNodes[id].node;
	size_t size = text.size();
	check(ops->write(&sVolume, node, cookie, 0, text.data(), &size) == B_OK
		&& size == text.size(), "write");
	struct stat stat;
	ops->read_stat(&sVolume, node, &stat);
	stat.st_size = 100;
	check(ops->write_stat(&sVolume, node, &stat, B_STAT_SIZE) == B_OK, "cut");
	check(ops->write_stat(&sVolume, node, &stat, B_STAT_MODIFICATION_TIME)
		== B_OK, "set the time");
	check(ops->fsync(&sVolume, node, false) == B_OK, "fsync");
	check(ops->close(&sVolume, node, cookie) == B_OK, "close");
	ops->free_cookie(&sVolume, node, cookie);
	put_vnode(&sVolume, id);
}


// Two renames at once, that need each other's folders.
static void
test_two_renames()
{
	for (int step = 1; step <= kRaceSteps; step++) {
		{
			Folder root;
			for (const char* name : { "x", "y" })
				check(root.MakeFolder(name) == B_OK, "make a folder");
			Folder x(root, "x");
			Folder y(root, "y");
			check(x.MakeFolder("a") == B_OK && y.MakeFolder("b") == B_OK,
				"make folders in them");
			Folder a(x, "a");
			Folder b(y, "b");
			check(a.MakeFolder("d") == B_OK && b.MakeFolder("c") == B_OK,
				"and in those");
			Folder c(b, "c");
			Folder d(a, "d");
			check(a.MakeFile("inside", "a") == B_OK
				&& b.MakeFile("inside", "b") == B_OK, "make files");

			status_t first = B_ERROR;
			status_t second = B_ERROR;
			race([] { return is_renaming(); }, step,
				[&] { first = x.Rename("a", c, "a"); },
				[&] { second = y.Rename("b", d, "b"); });
			check((first == B_OK) != (second == B_OK),
				"no two folders inside each other");
			if (first == B_OK)
				check(c.Rename("a", x, "a") == B_OK, "back");
			if (second == B_OK)
				check(d.Rename("b", y, "b") == B_OK, "back");

			// The same two folders, the other way around.
			race([] { return is_renaming(); }, step,
				[&] { first = x.Rename("a", y, "a"); },
				[&] { second = y.Rename("b", x, "b"); });
			check(first == B_OK && second == B_OK, "both are done");

			// A folder, and something out of it into the folder above.
			race([] { return is_renaming(); }, step,
				[&] { first = y.Rename("a", y, "e"); },
				[&] { second = a.Rename("inside", y, "inside"); });
			check(first == B_OK && second == B_OK, "both are done here too");
		}
		remount();
		Folder root;
		{
			Folder x(root, "x");
			Folder y(root, "y");
			check(y.ReadFile("inside") == "a", "after a remount");
			check(Folder(x, "b").ReadFile("inside") == "b", "the other one");
			check(Folder(y, "e").Has("d"), "and the folder");
		}
		for (const char* name : { "x", "y" }) {
			const std::string aside = name + std::to_string(step);
			check(root.Rename(name, root, aside.c_str()) == B_OK,
				"put it aside");
		}
	}
}


// The time is set, or the file saved, while it is deleted.
static void
test_unlink_stat_race()
{
	for (int step = 1; step <= kRaceSteps; step++) {
		for (int first = 0; first < 2; first++) {
			File file("file", O_RDWR | O_CREAT);
			file.Write(0, "data");
			auto use = [&] {
				check(file.SetTime(1700000000) == B_OK, "set the time");
				check(file.SetMode(0444) == B_OK, "set the mode");
				check(file.Sync() == B_OK, "fsync");
			};
			auto remove = [] { unlink_root("file"); };
			if (first == 0)
				race(file.Private(), step, remove, use);
			else
				race([] { return false; }, step, use, remove);
			check(file.ReadAll() == "data", "it can still be read");
		}
	}
	// With data that is not written yet, and deleted while the folder is looked
	// up, before the locks. Or a file with a shorter name gets the place of the
	// entry then.
	const char* kName = "a-name-in-two-parts";
	for (int step = 1; step <= kRaceSteps; step++) {
		for (int kind = 0; kind < 4; kind++) {
			const bool replaced = kind >= 2;
			File file(kName, O_RDWR | O_CREAT);
			file.Write(0, "data");
			auto use = [&] {
				check(file.SetAccessTime(1700000000) == B_OK,
					"set the access time");
			};
			auto remove = [&] {
				unlink_root(kName);
				if (replaced)
					check(Folder().MakeFile("new", "new") == B_OK, "make a file");
			};
			if (kind % 2 == 0)
				race(file.Private(), step, remove, use);
			else
				race([] { return false; }, step, use, remove, "get_vnode");
			check(file.ReadAll() == "data", "it can still be read");
			if (((Volume*)sVolume.private_volume)->IsReadOnly()) {
				check(false, "the volume can still be written");
				return;
			}
			if (replaced) {
				check(read_file("new") == "new", "the new file");
				unlink_root("new");
			}
		}
	}
}


// The disk fails somewhere in a rename. Either nothing happened, or the volume
// is not written any more. The file is never gone.
static void
test_rename_error()
{
	const std::string longName(200, 'n');
		// more than one sector
	for (int kind = 0; kind < 3; kind++) {
		bool done = false;
		for (int writes = 0; !done; writes++) {
			if (writes > 200)
				test_panic("it does not end");
			{
				Folder root;
				check(root.MakeFolder("p") == B_OK, "make a folder");
				Folder parent(root, "p");
				check(parent.MakeFolder("d") == B_OK, "make a folder in it");
				Folder folder(parent, "d");
				check(folder.MakeFile("before") == B_OK, "make a file");
				check(folder.MakeFile(longName, "text") == B_OK, "another one");
				if (kind == 1)
					check(parent.MakeFile("new", "old") == B_OK, "a third one");
				if (kind == 2)
					fill_folder(parent);
			}
			check(sync_disk() == B_OK, "sync");
			const std::vector<uint8> disk = sDisk;
			Volume* volume = (Volume*)sVolume.private_volume;
			std::set<std::string> found;
			{
				Folder root;
				Folder parent(root, "p");
				Folder folder(parent, "d");
				sBlockWrites = writes;
				status_t status = folder.Rename(longName.c_str(), parent,
					"new");
				sBlockWrites = INT_MAX;
				done = status == B_OK;
				check(folder.ReadFile(longName) == "text"
					|| parent.ReadFile("new") == "text", "it can be read");
				if (!done && !volume->IsReadOnly()) {
					check(folder.ReadFile(longName) == "text",
						"it is where it was");
					check(parent.ReadFile("new")
						== (kind == 1 ? "old" : "not there"),
						"and nothing is changed");
					check(parent.MakeFile("next", "next") == B_OK,
						"make a file after that");
					for (int i = 0; i < 100; i++) {
						check(parent.MakeFile("m" + std::to_string(i)) == B_OK,
							"and many more");
					}
				}
			}
			const bool readOnly = volume->IsReadOnly();
			if (readOnly) {
				// what is in the block cache gets to the disk
				cut_power();
			} else
				remount();
			{
				Folder root;
				Folder parent(root, "p");
				Folder folder(parent, "d");
				const bool atOld = folder.ReadFile(longName) == "text";
				const bool atNew = parent.ReadFile("new") == "text";
				check(atOld || atNew, "it is on the disk");
				check(readOnly || atOld != atNew, "once");
				if (!readOnly && !done) {
					check(parent.ReadFile("next") == "next", "the next one");
					check(parent.ReadFile("m99") == "", "the last one");
				}
			}
			// The next round begins with the disk from before.
			unmount_disk();
			sDisk = disk;
			mark_clean();
			mount_disk();
			{
				Folder root;
				const std::string aside = "p" + std::to_string(kind) + "-"
					+ std::to_string(writes);
				check(root.Rename("p", root, aside.c_str()) == B_OK,
					"put it aside");
			}
		}
	}
}


/*!	Does \a operation on the disk as it is now, again and again: the first time
	no block can be changed, then one, and so on until nothing fails. \a now looks
	at the result, and \a later does that after the next mount.

	All of that twice. The second time the blocks that were changed before the
	error cannot be changed back either (sOnlyNewBlocksFail). What is on the disk
	then can be half of it, and the volume must be read-only.
*/
static void
each_write_fails(const std::function<status_t()>& operation,
	const std::function<void(bool done, bool readOnly)>& now,
	const std::function<void(bool done, bool readOnly)>& later)
{
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	sOnlyNewBlocksFail = true;
	for (int writes = 0;; writes++) {
		if (writes > 500)
			test_panic("it does not end");
		sDisk = disk;
		mount_disk();
		sBlockWrites = writes;
		const bool done = operation() == B_OK;
		const bool nothingFailed = done && sBlockWrites > 0;
		sBlockWrites = INT_MAX;
		const bool readOnly
			= ((Volume*)sVolume.private_volume)->IsReadOnly();
		now(done, readOnly);
		if (readOnly) {
			// what is in the block cache gets to the disk
			cut_power();
		} else
			remount();
		later(done, readOnly);
		if (nothingFailed) {
			if (!sOnlyNewBlocksFail)
				return;
			sOnlyNewBlocksFail = false;
			writes = -1;
		}
		unmount_disk();
	}
}


// The disk fails while an entry is changed that is in two sectors.
static void
test_entry_error()
{
	const std::string name(200, 'n');
	const std::string capitals(200, 'N');
	Folder* root = new Folder;
	check(root->MakeFile(name, "text") == B_OK, "make a file");
	delete root;
	for (int kind = 0; kind < 2; kind++) {
		each_write_fails([&] {
			if (kind == 0) {
				Folder folder;
				return folder.Rename(name.c_str(), folder, capitals.c_str());
			}
			return File(name.c_str()).SetTime(1700000000);
		}, [&](bool, bool readOnly) {
			check((readOnly && !sOnlyNewBlocksFail)
				|| read_file(name.c_str()) == "text", "it can be read");
		}, [&](bool done, bool readOnly) {
			if (readOnly && !sOnlyNewBlocksFail)
				return;
			check(read_file(name.c_str()) == "text", "it is on the disk");
			status_t status;
			const bool renamed = list_root(&status).back() == capitals;
			check(readOnly || renamed == (done || kind == 1),
				"under the name that rename() said");
		});
	}
}


// The disk fails while the old name is taken away, which is in two sectors. The
// new one is in the first of them, and can be taken back: that must not lose the
// file.
static void
test_rename_rollback()
{
	const std::string name(200, 'n');
	{
		Folder root;
		check(root.MakeFile("a") == B_OK, "make a file before it");
		check(root.MakeFile(name, "text") == B_OK, "make the file");
		check(root.Unlink("a") == B_OK, "room for the new name");
	}
	auto check_file = [&](const char* when) {
		Folder root;
		check(root.ReadFile(name) == "text" || root.ReadFile("moved") == "text",
			when);
	};
	each_write_fails([&] {
		Folder root;
		return root.Rename(name.c_str(), root, "moved");
	}, [&](bool, bool) {
		check_file("it has one of its names");
	}, [&](bool, bool) {
		check_file("also on the disk");
	});
}


// The disk fails while a file is made shorter. Its clusters must not go to
// another file while this one can still write to them.
static void
test_cut_error()
{
	const std::string name(200, 'n');
	const std::string text(12 * B_PAGE_SIZE, 't');
	const std::string otherText(20 * B_PAGE_SIZE, 'z');
	for (bool chained : { false, true }) {
		{
			File file(name.c_str(), O_RDWR | O_CREAT);
			File between("between", O_RDWR | O_CREAT);
			for (int i = 0; i < 4; i++) {
				const off_t size = 3 * B_PAGE_SIZE;
				check(file.Write(i * size, text.substr(0, size)) == size,
					"write a part");
				if (chained) {
					check(between.Write(i * size, text.substr(0, size))
						== size, "and one of another file");
				}
			}
			check(file.Private()->IsContiguous() != chained,
				"in one piece or not");
		}
		for (off_t size : { 0, 100, 6 * B_PAGE_SIZE }) {
			// each time with the whole file again
			std::vector<uint8> disk;
			check(sync_disk() == B_OK, "sync");
			disk = sDisk;
			each_write_fails([&] {
				return File(name.c_str()).SetSize(size);
			}, [&](bool done, bool readOnly) {
				if (readOnly || done)
					return;
				File file(name.c_str());
				check(file.Status() == B_OK, "open it");
				if (file.Status() != B_OK)
					return;
				check(file.ReadAll() == text, "nothing is cut");
				File other("other", O_RDWR | O_CREAT);
				check(other.Write(0, otherText) == (ssize_t)otherText.size(),
					"write another file");
				check(other.Sync() == B_OK, "fsync");
				check(file.Write(0, text) == (ssize_t)text.size(),
					"write to this one");
				check(file.Sync() == B_OK, "fsync of this one");
			}, [&](bool done, bool readOnly) {
				if (readOnly && !sOnlyNewBlocksFail)
					return;
				const std::string now = read_file(name.c_str());
				check(now == text || (off_t)now.size() == size,
					"the old size or the new one");
				check(now == text.substr(0, now.size()), "and the data");
				check(!done || (off_t)now.size() == size, "it is cut");
				if (!done && !readOnly) {
					check(now == text, "all of it");
					check(read_file("other") == otherText,
						"the other file is whole");
				}
			});
			unmount_disk();
			sDisk = disk;
			mark_clean();
			mount_disk();
		}
		check(root()->ops->unlink(&sVolume, root(), name.c_str()) == B_OK,
			"unlink");
	}
}


// The disk fails while a file or a folder is removed.
static void
test_unlink_error()
{
	const std::string file(200, 'f');
	const std::string folder(200, 'd');
	{
		Folder root;
		check(root.MakeFile(file, "text") == B_OK, "make a file");
		check(root.MakeFolder(folder.c_str()) == B_OK, "make a folder");
	}
	for (bool isFolder : { false, true }) {
		each_write_fails([&] {
			Folder root;
			return isFolder ? root.RemoveFolder(folder.c_str())
				: root.Unlink(file.c_str());
		}, [&](bool, bool) {
		}, [&](bool done, bool readOnly) {
			Folder root;
			const bool there = isFolder ? root.Has(folder.c_str())
				: root.ReadFile(file) == "text";
			check(readOnly || there != done, "it is there, or removed");
		});
	}
}


// A file moves to another folder, or its folder does, while it is used. The
// folder where it was is removed.
static void
test_move_in_use()
{
	const std::string text(5 * B_PAGE_SIZE, 't');
	for (int level = 0; level < 2; level++) {
		for (int use = 0; use < 4; use++) {
			for (int step = 1; step <= kRaceSteps; step++) {
				{
					Folder root;
					check(root.MakeFolder("old") == B_OK
						&& root.MakeFolder("new") == B_OK, "make folders");
					Folder old(root, "old");
					check(old.MakeFolder("dir") == B_OK, "one in it");
					check(Folder(old, "dir").MakeFile("file", "start") == B_OK,
						"make a file");
				}
				File* file;
				{
					Folder root;
					Folder old(root, "old");
					Folder dir(old, "dir");
					file = new File("file", O_RDWR, 0644, dir.Node());
				}
				Inode* inode = file->Private();
				race([inode] { return inode->Lock()->writers > 0; }, step, [&] {
					status_t status = B_OK;
					if (use == 0) {
						if (file->Write(5, text) != (ssize_t)text.size())
							status = B_ERROR;
					} else if (use == 1)
						status = file->SetSize(2);
					else if (use == 2)
						status = file->SetTime(1700000000);
					else {
						file->Map(0, "S");
						file->Write(0, "S");
						status = file->Sync();
					}
					check(status == B_OK, "use it");
				}, [&] {
					Folder root;
					{
						Folder old(root, "old");
						Folder target(root, "new");
						if (level == 0) {
							check(Folder(old, "dir").Rename("file", target,
								"file") == B_OK, "move the file");
						} else {
							check(old.Rename("dir", target, "dir") == B_OK,
								"move the folder");
						}
						if (level == 0) {
							check(old.RemoveFolder("dir") == B_OK,
								"remove the folder");
						}
					}
					if (level == 1) {
						check(root.RemoveFolder("old") == B_OK,
							"remove the one above");
					}
				}, "get_vnode");
				check(file->Close() == B_OK, "close");
				delete file;
				remount();
				Folder root;
				{
					Folder target(root, "new");
					std::string now;
					if (level == 0)
						now = target.ReadFile("file");
					else
						now = Folder(target, "dir").ReadFile("file");
					const std::string expected = use == 0 ? "start" + text
						: use == 1 ? "st" : use == 2 ? "start" : "Start";
					check(now == expected, "the file");
					if (level == 0)
						check(target.Unlink("file") == B_OK, "unlink");
					else {
						check(Folder(target, "dir").Unlink("file") == B_OK
							&& target.RemoveFolder("dir") == B_OK, "clean up");
					}
				}
				check(root.RemoveFolder("new") == B_OK, "remove the folder");
				if (level == 0)
					check(root.RemoveFolder("old") == B_OK, "and the other");
			}
		}
	}

	// It goes to and fro, each time the driver has found its folder.
	{
		Folder root;
		check(root.MakeFolder("x") == B_OK && root.MakeFolder("y") == B_OK,
			"make two folders");
		check(Folder(root, "x").MakeFile("file") == B_OK, "make a file");
	}
	Folder root;
	Folder x(root, "x");
	Folder y(root, "y");
	File file("file", O_RDWR, 0644, x.Node());
	int calls = 0;
	std::function<void()> move = [&] {
		// (every second call is for the folder above)
		if (++calls % 2 == 1) {
			const bool there = calls % 4 == 1;
			check((there ? x : y).Rename("file", there ? y : x, "file")
				== B_OK, "move it");
		}
		if (calls < 12)
			sOther = move;
	};
	sOtherLock = "get_vnode";
	sOther = move;
	const ssize_t written = file.Write(0, text);
	sOther = NULL;
	sOtherLock = "exfat writer";
	check(written == (ssize_t)text.size(), "write while it moves");
	check(calls >= 12, "it did move");
	check(file.ReadAll() == text, "all of it");
}


// A name that always exists is replaced while it is looked up.
static void
test_lookup_race()
{
	for (int step = 1; step <= 3; step++) {
		Folder root;
		check(root.MakeFile("name", "old") == B_OK
			&& root.MakeFile("next", "new") == B_OK, "make two files");
		bool found = false;
		race([] { return false; }, step, [&] { found = root.Has("name"); },
			[&] {
				check(root.Rename("next", root, "name") == B_OK, "replace it");
			}, "rw_lock read");
		check(found, "the name is always there");
		check(root.ReadFile("name") == "new", "the new file");
		check(root.Unlink("name") == B_OK, "unlink");
	}
}


static int count_used_entries(const Folder& folder, int* _end = NULL);


// The disk fails in the middle of a change, and the volume is unmounted before
// the block cache has written anything.
static void
test_error_unmount()
{
	const std::string name(200, 'n');
	const std::string capitals(200, 'N');
	{
		Folder root;
		for (int i = 0; count_used_entries(root) * 32 % sBlockSize
				<= sBlockSize - 16 * 32 && sBlockSize > 512; i++)
			root.MakeFile("p" + std::to_string(i));
		check(root.MakeFile(name, "text") == B_OK, "make a file");
		// so that the new file has an entry in another sector
		check(root.MakeFile(std::string(200, 'z')) == B_OK, "another one");
		for (int i = 0; sBlockSize > 512
				&& count_used_entries(root) * 32 <= 2 * sBlockSize; i++)
			root.MakeFile("q" + std::to_string(i));
	}
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	for (int kind = 0; kind < 3; kind++) {
		int stopped = 0;
		for (int writes = 0; writes < 8; writes++) {
			sDisk = disk;
			mount_disk();
			{
				Folder root;
				check(root.MakeFile("recent", "saved") == B_OK,
					"make the recent file");
				sOnlyNewBlocksFail = true;
				sBlockWrites = writes;
				if (kind == 0)
					root.Rename(name.c_str(), root, capitals.c_str());
				else if (kind == 1)
					File(name.c_str()).SetTime(1700000000);
				else
					root.Unlink(name.c_str());
				sBlockWrites = INT_MAX;
				sOnlyNewBlocksFail = false;
			}
			const bool readOnly
				= ((Volume*)sVolume.private_volume)->IsReadOnly();
			unmount_disk();
			mark_clean();
			mount_disk();
			if (readOnly) {
				stopped++;
				check(kind == 2 || read_file(name.c_str()) == "text",
					"the file is on the disk");
			}
			check(read_file("recent") == "saved", "the recent file as well");
			unmount_disk();
		}
		check(stopped > 0, "it failed in the middle");
	}
	mount_disk();
}


static int
count_used_entries(const Folder& folder, int* _end)
{
	int used = 0;
	int end = 0;
	for (off_t pos = 0; pos < folder.Private()->Size(); pos += 32) {
		off_t at;
		if (folder.Private()->FindBlock(pos, at) != B_OK)
			test_panic("a folder without blocks");
		const uint8* block = (const uint8*)block_cache_get(NULL,
			at / sBlockSize);
		if (block[at % sBlockSize] >= 0x80) {
			used++;
			end = (int)(pos / 32) + 1;
		}
	}
	if (_end != NULL)
		*_end = end;
	return used;
}


static uint8*
entry_at(const Folder& folder, int index)
{
	off_t at;
	if (folder.Private()->FindBlock((off_t)index * 32, at) != B_OK)
		test_panic("a folder without blocks");
	uint8* block = (uint8*)block_cache_get_writable(NULL, at / sBlockSize, -1);
	block_cache_set_dirty(NULL, at / sBlockSize, true, -1);
	return block + at % sBlockSize;
}


// A name is looked up while another thread changes the entry of the file.
static void
test_lookup_write_race()
{
	const std::string name(200, 'n');
	// The first entry of the file, with the checksum, is the last one of a
	// block. R5 does not make those, but other systems do.
	const int last = sBlockSize / 32 - 1;
	const int count = 2 + (name.length() + 14) / 15;
	{
		Folder root;
		int end;
		count_used_entries(root, &end);
		while (end < last) {
			// a short name takes three entries, a longer one four
			const bool longer = (last - end) % 3 != 0;
			check(root.MakeFile(std::string(longer ? 15 : 5, 'a')
				+ std::to_string(1000 + end)) == B_OK, "make a file before it");
			end += longer ? 4 : 3;
		}
		count_used_entries(root, &end);
		check(end == last, "one entry is left in the block");
		check(root.MakeFile(name) == B_OK, "make the file");
	}
	remount();
	Volume* volume = (Volume*)sVolume.private_volume;
	Folder root;
	check(entry_at(root, last)[0] == 0x05
		&& entry_at(root, last + 1)[0] == 0x85, "it begins in the next block");
	for (int i = last; i < last + count; i++)
		memcpy(entry_at(root, i), entry_at(root, i + 1), 32);
	entry_at(root, last + count)[0] = 0x05;
	File file(name.c_str(), O_RDWR | O_CREAT);
	for (int step = 1; step <= 60; step++) {
		bool found = false;
		root.Private()->LookupCacheClear();
		race([volume] { return volume->AllocLock()->held; }, step,
			[&] { found = root.Has(name.c_str()); }, [&] {
				check(file.Write(step, "more") == 4 && file.Sync() == B_OK,
					"write to it");
			}, "block_cache_get");
		check(found, "the name is there");
	}
}


// The disk fails while a new entry is written that is in two sectors.
static void
test_create_error()
{
	const std::string name(200, 'n');
	int before;
	{
		Folder root;
		before = count_used_entries(root);
	}
	each_write_fails([&] {
		return Folder().MakeFile(name);
	}, [&](bool done, bool readOnly) {
		if (done || readOnly || !sOnlyNewBlocksFail)
			return;
		Folder root;
		check(count_used_entries(root) == before, "no entry is left in use");
		check(root.MakeFile(name) == B_OK, "make it after all");
	}, [&](bool, bool) {
	});
}


// Without the right to write to a folder nothing in it can be changed.
static void
test_folder_rights()
{
	Folder root;
	check(root.MakeFile("file", "text") == B_OK
		&& root.MakeFolder("folder") == B_OK, "make a file and a folder");
	sFoldersRefuse = true;
	check(root.MakeFile("new") == B_NOT_ALLOWED, "no new file");
	check(root.MakeFolder("new") == B_NOT_ALLOWED, "no new folder");
	check(root.Unlink("file") == B_NOT_ALLOWED, "no unlink()");
	check(root.RemoveFolder("folder") == B_NOT_ALLOWED, "no rmdir()");
	check(root.Rename("file", root, "new") == B_NOT_ALLOWED, "no rename()");
	sFoldersRefuse = false;
	check(root.ReadFile("file") == "text" && root.Has("folder")
		&& !root.Has("new"), "nothing changed");
}


static void
test_made_while_listing()
{
	Folder root;
	void* cookie;
	fs_vnode* node = ::root();
	check(node->ops->open_dir(&sVolume, node, &cookie) == B_OK, "opendir()");
	auto next = [&]() -> std::string {
		uint64 buffer[128];
		struct dirent* entry = (struct dirent*)buffer;
		uint32 count = 1;
		const status_t status = node->ops->read_dir(&sVolume, node, cookie,
			entry, sizeof(buffer), &count);
		return status != B_OK ? "error" : count == 0 ? "" : entry->d_name;
	};
	std::string name;
	do {
		name = next();
	} while (!name.empty() && name != "error");
	check(name.empty(), "the end of the folder");
	// Enough for more clusters.
	for (int i = 0; i < 400; i++) {
		const std::string made = "made" + std::to_string(i)
			+ std::string(i % 60, 'x');
		check(root.MakeFile(made.c_str(), "x") == B_OK, "make a file");
		check(next() == made, "a file made while listing");
		check(next().empty(), "and then the end again");
	}
	node->ops->free_dir_cookie(&sVolume, node, cookie);
}


// The names in a folder without "." and "..", or "error".
static std::vector<std::string>
list_folder(const Folder& folder)
{
	std::vector<std::string> names;
	void* cookie;
	fs_vnode* node = folder.Node();
	node->ops->open_dir(&sVolume, node, &cookie);
	while (true) {
		uint64 buffer[128];
		struct dirent* entry = (struct dirent*)buffer;
		uint32 count = 1;
		if (node->ops->read_dir(&sVolume, node, cookie, entry, sizeof(buffer),
				&count) != B_OK) {
			names.push_back("error");
			break;
		}
		if (count == 0)
			break;
		const std::string name = entry->d_name;
		if (name != "." && name != "..")
			names.push_back(name);
	}
	node->ops->free_dir_cookie(&sVolume, node, cookie);
	return names;
}


static void
fill_folder(const Folder& folder, int entries)
{
	for (int at = 0, i = 0; at < entries; i++) {
		// 3 or 4 entries
		const bool isLong = (entries - at) % 3 != 0;
		check(folder.MakeFile(("s" + std::to_string(i)
			+ std::string(isLong ? 16 : 0, 'y')).c_str()) == B_OK, "fill");
		at += isLong ? 4 : 3;
	}
}


static off_t
folder_block(const Folder& folder, int entry)
{
	off_t at;
	if (folder.Private()->FindBlock((off_t)entry * 32, at) != B_OK)
		test_panic("folder_block");
	return at / sBlockSize;
}


// The power goes. Of all that was written since \a before, only these blocks
// are on the disk.
static void
cut_power(const std::vector<uint8>& before, const std::vector<off_t>& blocks)
{
	block_cache_sync(NULL);
	std::vector<uint8> disk = before;
	for (off_t block : blocks) {
		memcpy(&disk[block * sBlockSize], &sDisk[block * sBlockSize],
			sBlockSize);
	}
	unmount_disk();
	sDisk = disk;
	mark_clean();
	mount_disk();
}


// Only the first block of a new set is on the disk, in the middle of a folder
// and at its end.
static void
test_first_half()
{
	for (int atEnd = 0; atEnd < 2; atEnd++) {
		int entries = sBlockSize / 32;
		{
			Folder root;
			root.MakeFolder("d");
			Folder folder(root, "d");
			if (atEnd != 0)
				entries = folder.Private()->Size() / 32;
			fill_folder(folder, entries - 2);
		}
		check(sync_disk() == B_OK, "sync");
		const std::vector<uint8> before = sDisk;
		off_t block;
		{
			Folder root;
			Folder folder(root, "d");
			check(folder.MakeFile(std::string(40, 'L').c_str()) == B_OK,
				"make a file in two blocks");
			block = folder_block(folder, entries - 1);
		}
		cut_power(before, { block });
		Folder root;
		{
			Folder folder(root, "d");
			std::vector<std::string> names = list_folder(folder);
			check(folder.MakeFile("new", "text") == B_OK, "a new file");
			names.push_back("new");
			std::vector<std::string> now = list_folder(folder);
			std::sort(names.begin(), names.end());
			std::sort(now.begin(), now.end());
			check(now == names, "the new file is listed");
			check(folder.ReadFile("new") == "text", "read the new file");
			for (const std::string& name : names)
				check(folder.Unlink(name.c_str()) == B_OK, "unlink");
			check(list_folder(folder).empty(), "the folder is empty");
		}
		check(root.RemoveFolder("d") == B_OK, "remove the folder");
	}
}


// A folder that has only half of a set can be removed.
static void
test_only_half()
{
	{
		Folder root;
		root.MakeFolder("d");
		Folder folder(root, "d");
		fill_folder(folder, sBlockSize / 32 - 2);
	}
	check(sync_disk() == B_OK, "sync");
	const std::vector<uint8> before = sDisk;
	off_t block;
	{
		Folder root;
		Folder folder(root, "d");
		folder.MakeFile(std::string(40, 'L').c_str());
		block = folder_block(folder, 0);
	}
	cut_power(before, { block });
	Folder root;
	{
		Folder folder(root, "d");
		for (const std::string& name : list_folder(folder))
			check(folder.Unlink(name.c_str()) == B_OK, "unlink");
	}
	check(root.RemoveFolder("d") == B_OK, "remove the folder");
}


// The entries behind the end could not be cleared on the disk the first time.
static void
test_clear_error()
{
	const int perBlock = sBlockSize / 32;
	off_t first, second;
	{
		Folder root;
		root.MakeFolder("d");
		Folder folder(root, "d");
		fill_folder(folder, perBlock - 3);
		// into the second block, which can be another cluster
		folder.MakeFile("x1");
		folder.MakeFile("x2");
		first = folder_block(folder, 0);
		second = folder_block(folder, perBlock);
	}
	check(sync_disk() == B_OK, "sync");
	std::vector<uint8> before = sDisk;
	// as if they were never made
	memset(&before[(first + 1) * sBlockSize - 3 * 32], 0, 3 * 32);
	memset(&before[second * sBlockSize], 0, 3 * 32);
	cut_power(before, {});
	{
		Folder root;
		Folder folder(root, "d");
		folder.MakeFile("lost");
		folder.MakeFile("ghost");
	}
	cut_power(before, { second });
	{
		Folder root;
		Folder folder(root, "d");
		check(!folder.Has("ghost"), "behind the end");
		sBadSectors.insert(second * sBlockSize / 512);
		check(folder.MakeFile("new") != B_OK, "the disk has an error");
		sBadSectors.clear();
		check(folder.MakeFile("new") == B_OK, "and now it has not");
		before = sDisk;
	}
	cut_power(before, { first });
	Folder root;
	Folder folder(root, "d");
	check(folder.Has("new") && !folder.Has("ghost"), "no old file came back");
}


// One block cannot be read once. A program that goes on gets all the names, also
// when it asks for many at a time, as readdir() does.
static void
test_read_many()
{
	{
		Folder root;
		root.MakeFolder("d");
		Folder folder(root, "d");
		fill_folder(folder, 3 * sBlockSize / 32);
	}
	check(sync_disk() == B_OK, "sync");
	size_t expected;
	off_t bad;
	{
		Folder root;
		Folder folder(root, "d");
		expected = list_folder(folder).size() + 2;
		bad = folder_block(folder, sBlockSize / 32) * sBlockSize / 512;
	}
	cut_power(std::vector<uint8>(sDisk), {});
	Folder root;
	Folder folder(root, "d");
	sUnreadable.insert(bad);
	void* cookie;
	fs_vnode* node = folder.Node();
	node->ops->open_dir(&sVolume, node, &cookie);
	size_t names = 0;
	int errors = 0;
	while (errors < 3) {
		static uint64 buffer[8192];
		uint32 count = 65535;
		const status_t status = node->ops->read_dir(&sVolume, node, cookie,
			(struct dirent*)buffer, sizeof(buffer), &count);
		if (status != B_OK) {
			errors++;
			sUnreadable.clear();
			continue;
		}
		if (count == 0)
			break;
		names += count;
	}
	node->ops->free_dir_cookie(&sVolume, node, cookie);
	sUnreadable.clear();
	check(errors == 1, "one error");
	check(names == expected, "all the names");
}


// The count in the first entry of a file is wrong. The files behind it open.
static void
test_wrong_count()
{
	off_t block;
	{
		Folder root;
		root.MakeFolder("d");
		Folder folder(root, "d");
		folder.MakeFile("a");
		folder.MakeFile("b", "text");
		block = folder_block(folder, 0);
	}
	check(sync_disk() == B_OK, "sync");
	std::vector<uint8> disk = sDisk;
	disk[block * sBlockSize + 1] = 8;
	cut_power(disk, {});
	Folder root;
	{
		Folder folder(root, "d");
		check(list_folder(folder) == std::vector<std::string>(1, "b"),
			"the file behind it is listed");
		check(folder.ReadFile("b") == "text", "and opens");
		check(folder.MakeFile("c") == B_OK, "a new file");
		check(folder.Unlink("b") == B_OK && folder.Unlink("c") == B_OK,
			"unlink");
	}
	check(root.RemoveFolder("d") == B_DIRECTORY_NOT_EMPTY,
		"the damaged file is not thrown away");
}


// Files come and go, and the power goes with any of the blocks on the disk.
static void
test_random_cuts()
{
	const std::vector<uint8> start = sDisk;
	for (int seed = 0; seed < 40; seed++) {
		srand(seed);
		cut_power(start, {});
		std::set<std::string> files;
		auto newName = [&] {
			return std::to_string(rand() % 100000)
				+ std::string(rand() % 70, 'q');
		};
		auto compare = [&](const Folder& folder) {
			const std::vector<std::string> names = list_folder(folder);
			const std::set<std::string> listed(names.begin(), names.end());
			check(listed.size() == names.size(), "no name twice");
			for (const std::string& name : files) {
				check(listed.count(name) != 0 && folder.Has(name.c_str()),
					"a file is there and is listed");
			}
			for (const std::string& name : listed) {
				if (folder.Has(name.c_str()))
					files.insert(name);
			}
		};
		{
			Folder root;
			root.MakeFolder("d");
		}
		for (int round = 0; round < 4; round++) {
			{
				Folder root;
				Folder folder(root, "d");
				for (int i = rand() % 14; i > 0; i--) {
					const std::string name = newName();
					const status_t status = folder.MakeFile(name.c_str());
					check(status == B_OK || status == B_FILE_EXISTS, "make");
					if (status == B_OK)
						files.insert(name);
				}
				while (files.size() > 3 && rand() % 3 != 0) {
					const std::string name = *files.begin();
					check(folder.Unlink(name.c_str()) == B_OK, "unlink");
					files.erase(name);
				}
				compare(folder);
			}
			check(sync_disk() == B_OK, "sync");
			const std::vector<uint8> synced = sDisk;
			{
				Folder root;
				Folder folder(root, "d");
				for (int i = rand() % 8; i > 0; i--)
					folder.MakeFile(newName().c_str());
			}
			std::vector<off_t> blocks;
			for (const auto& entry : sBlocks) {
				if (entry.second.dirty && rand() % 2 != 0)
					blocks.push_back(entry.first);
			}
			cut_power(synced, blocks);
			Folder root;
			Folder folder(root, "d");
			compare(folder);
		}
	}
}


//	#pragma mark - damaged disks, low memory, bad clusters


static Volume*
volume()
{
	return (Volume*)sVolume.private_volume;
}


static uint32
disk32(size_t at)
{
	uint32 value;
	memcpy(&value, &sDisk[at], 4);
	return value;
}


// Where the FAT entry of a cluster is on the disk.
static size_t
fat_at(uint32 cluster)
{
	return ((size_t)disk32(80) << sDisk[108]) + (size_t)cluster * 4;
}


static void
set_disk32(size_t at, uint32 value)
{
	memcpy(&sDisk[at], &value, 4);
}


// Changes the length of a file on the disk. The name has one entry.
static void
set_length_on_disk(char name, uint64 length)
{
	const uint8 entry[] = { 0xc1, 0, (uint8)name, 0, 0, 0 };
	for (size_t at = 64; at + 32 <= sDisk.size(); at += 32) {
		uint8* set = &sDisk[at - 64];
		if (memcmp(&sDisk[at], entry, sizeof(entry)) != 0 || set[0] != 0x85)
			continue;
		memcpy(set + 40, &length, 8);
		memcpy(set + 56, &length, 8);
		uint16 sum = 0;
		for (int i = 0; i < 96; i++) {
			if (i != 2 && i != 3)
				sum = (uint16)((sum << 15) | (sum >> 1)) + set[i];
		}
		memcpy(set + 2, &sum, 2);
		return;
	}
	test_panic("file not found");
}


static std::vector<uint8>
bitmap_now()
{
	const exfat_disk* disk = volume()->Disk();
	return std::vector<uint8>(disk->bitmap, disk->bitmap + disk->bitmap_bytes);
}


// No cluster that a file is in may be free, and no chain may go on into free
// clusters: another file could get them.
static void
check_chain(const char* name)
{
	File file(name);
	if (file.Status() != B_OK)
		return;
	Inode* inode = file.Private();
	const uint32 size = volume()->ClusterSize();
	const uint32 count = (inode->Size() + size - 1) / size;
	cluster_t cluster = inode->StartCluster();
	const std::vector<uint8> bitmap = bitmap_now();
	for (uint32 i = 0; i < count; i++) {
		const bool taken = cluster >= 2
			&& (bitmap[(cluster - 2) / 8] & (1 << ((cluster - 2) % 8))) != 0;
		check(taken, "a cluster of the file is free");
		cluster_t next;
		if (inode->IsContiguous())
			next = cluster + 1;
		else if (volume()->NextCluster(cluster, next) != B_OK) {
			check(false, "the chain is broken");
			return;
		}
		if (i + 1 == count && !inode->IsContiguous()
			&& next != EXFAT_CLUSTER_END) {
			check((bitmap[(next - 2) / 8] & (1 << ((next - 2) % 8))) != 0,
				"the chain goes on into a free cluster");
		}
		cluster = next;
	}
}


// A length that is far beyond the volume, and gives a small number of clusters
// in 32 bits.
static void
test_damaged_length()
{
	const std::string text(3 * B_PAGE_SIZE, 't');
	const uint64 size = volume()->ClusterSize();
	uint32 first;
	{
		Folder root;
		root.MakeFile("k", text);
		root.MakeFile("a", text);
		root.MakeFile("z", text);
		first = File("a").Private()->StartCluster();
	}
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	const uint64 kWrap = (uint64)1 << 32;
	const uint64 lengths[] = { (kWrap + 1) * size, (kWrap - first + 5) * size,
		(kWrap - 1) * size, 100000 * size, (uint64)1 << 62, ~(uint64)0 };
	for (uint64 length : lengths) {
		for (int kind = 0; kind < 7; kind++) {
			sDisk = disk;
			set_length_on_disk('a', length);
			mount_disk();
			const std::vector<uint8> bitmap = bitmap_now();
			status_t status;
			if (kind == 0)
				status = Folder().Unlink("a");
			else if (kind == 1)
				status = Folder().Rename("z", Folder(), "a");
			else {
				// (with ~0 it cannot be opened to read, either)
				File file("a", kind < 5 ? O_RDONLY : O_RDWR);
				status = file.Status();
				if (kind < 5 && length >> 63 == 0) {
					check(status == B_OK, "it can be read");
					std::string now(text.size(), 0);
					check(file.Read(0, &now[0], now.size()) == (ssize_t)now.size()
						&& now == text, "the data");
					status = kind == 2 ? file.SetSize(100)
						: kind == 3 ? file.SetSize(0)
						: file.SetTime(1700000000);
				} else if (status == B_OK) {
					// in the clusters of "z"
					file.Write(text.size(), std::string(size, 'X'));
				}
			}
			check(status == B_BAD_DATA, "it is refused");
			check(bitmap_now() == bitmap, "nothing becomes free");
			check(!volume()->IsReadOnly(), "the others can be written");
			check(Folder().MakeFile("n", text) == B_OK, "make another file");
			remount();
			for (const char* name : { "k", "z", "n" })
				check(read_file(name) == text, "the other files");
			unmount_disk();
		}
	}
	sDisk = disk;
	mount_disk();
}


// The same for a folder.
static void
test_damaged_folder()
{
	const std::string text(3 * B_PAGE_SIZE, 't');
	{
		Folder root;
		root.MakeFolder("a");
		root.MakeFile("z", text);
		Folder folder(root, "a");
		folder.MakeFile("in", "text");
		folder.MakeFolder("sub");
	}
	check(unmount_disk() == B_OK, "unmount");
	set_length_on_disk('a', (uint64)100000 * 4096);
	mount_disk();
	{
		Folder root;
		Folder folder(root, "a");
		check(folder.Has("in"), "the names in it");
		check(folder.MakeFile("new") == B_BAD_DATA, "make a file");
		check(folder.MakeFolder("new") == B_BAD_DATA, "make a folder");
		check(folder.Unlink("in") == B_BAD_DATA, "remove a file");
		check(folder.RemoveFolder("sub") == B_BAD_DATA, "remove a folder");
		check(folder.ReadFile("in") == "text", "read a file in it");
		{
			File file("in", O_RDWR, 0644, folder.Node());
			check(file.Status() == B_BAD_DATA, "write a file in it");
		}
		check(Folder(folder, "sub").MakeFile("new") == B_BAD_DATA,
			"make a file in its folder");
		check(root.Rename("z", folder, "z") == B_BAD_DATA, "move into it");
		check(folder.Rename("in", root, "in") == B_BAD_DATA, "move out of it");
		check(root.RemoveFolder("a") == B_BAD_DATA, "remove it");
		check(root.MakeFile("new", text) == B_OK, "make a file next to it");
	}
	check(!volume()->IsReadOnly(), "the rest can be written");
	remount();
	check(read_file("z") == text && read_file("new") == text, "the files");
	set_length_on_disk('a', volume()->ClusterSize());
}


// A chain that loops is found while the volume can be written.
static void
test_loop_later()
{
	const uint32 size = volume()->ClusterSize();
	uint32 first;
	{
		File file("a", O_RDWR | O_CREAT);
		File between("b", O_RDWR | O_CREAT);
		for (int i = 0; i < 4; i++) {
			file.Write(i * size, std::string(size, 'a'));
			between.Write(i * size, std::string(size, 'b'));
		}
		first = file.Private()->StartCluster();
	}
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	set_disk32(fat_at(disk32(fat_at(first))), first);
	for (bool busy : { false, true }) {
		const std::vector<uint8> damaged = sDisk;
		mount_disk();
		check(Folder().MakeFile("n") == B_OK, "make a file");
		mutex* lock = volume()->AllocLock();
		{
			File file("a");
			// (another thread is in the middle of something)
			lock->held = busy;
			off_t at;
			check(file.Private()->FindBlock(3 * size, at) == B_BAD_DATA,
				"it is found");
			lock->held = false;
		}
		check(volume()->IsReadOnly(), "nothing more is written");
		std::vector<uint8> now = sDisk;
		unmount_disk();
		check(sDisk == now, "also not at the end");
		mark_clean();
		mount_disk();
		check(Folder().Has("n") != busy, "what was made before is there");
		unmount_disk();
		sDisk = damaged;
	}
	sDisk = disk;
	mount_disk();
}


// The FAT says that some clusters are bad, and the bitmap that they are free.
static void
test_bad_clusters()
{
	const std::vector<uint8> bitmap = bitmap_now();
	const uint32 size = volume()->ClusterSize();
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	std::set<uint32> bad;
	int free = 0;
	for (uint32 cluster = 2; bad.size() < 40; cluster++) {
		if ((bitmap[(cluster - 2) / 8] & (1 << ((cluster - 2) % 8))) == 0
			&& ++free % 7 == 0) {
			bad.insert(cluster);
			set_disk32(fat_at(cluster), EXFAT_CLUSTER_BAD);
		}
	}
	const uint32 beyond = *bad.rbegin() + 1;
	mount_disk();

	// small ones, one that grows, a large one and folders
	const std::string text(20 * size, 'x');
	{
		Folder root;
		for (int i = 0; i < 9; i++) {
			check(root.MakeFile("s" + std::to_string(i), text.substr(0, 3 * size))
				== B_OK, "make a file");
		}
		File grows("grows", O_RDWR | O_CREAT);
		for (int i = 0; i < 20; i++)
			check(grows.Write(i * size, text.substr(0, size)) == size, "grow");
		check(root.MakeFile("large", text) == B_OK, "a large file");
		check(root.MakeFolder("d") == B_OK, "a folder");
		Folder folder(root, "d");
		for (int i = 0; i < 300; i++)
			check(folder.MakeFile("f" + std::to_string(i)) == B_OK, "fill it");
	}
	check(sync_disk() == B_OK, "sync");
	remount();
	std::set<uint32> used;
	auto collect = [&](Inode* inode) {
		for (off_t pos = 0; pos < inode->Size(); pos += size) {
			off_t at;
			check(inode->FindBlock(pos, at) == B_OK, "find a cluster");
			used.insert((at / sBlockSize - volume()->Disk()->data_block)
				/ (size / sBlockSize) + 2);
		}
	};
	for (const char* name : { "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
			"s8", "grows", "large" }) {
		const std::string now = read_file(name);
		check(now == text.substr(0, now.size()) && now.size() >= 3 * size,
			"the data");
		collect(File(name).Private());
		check_chain(name);
	}
	{
		Folder root;
		collect(Folder(root, "d").Private());
	}
	for (uint32 cluster : used)
		check(bad.count(cluster) == 0, "a bad cluster is used");
	check(*used.begin() < beyond, "the clusters between them are used");
	for (uint32 cluster : bad)
		check(disk32(fat_at(cluster)) == EXFAT_CLUSTER_BAD, "it stays bad");

	// so that the image that is checked afterwards is a usual one
	unmount_disk();
	sDisk = disk;
	mount_disk();
}


// A part of the FAT cannot be read. There is room enough elsewhere.
static void
test_fat_unreadable()
{
	const uint32 perBlock = sBlockSize / 4;
	const uint32 hint = volume()->Disk()->hint;
	const uint32 free = volume()->Disk()->free_clusters;
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	const off_t at = fat_at((hint / perBlock + 1) * perBlock) / 512;
	for (uint32 blocks : { 1, 20 }) {
		sDisk = disk;
		mount_disk();
		const uint32 sectors = blocks * sBlockSize / 512;
		if ((uint64)(blocks + 4) * perBlock > free) {
			unmount_disk();
			continue;
		}
		for (uint32 i = 0; i < sectors; i++)
			sUnreadable.insert(at + i);
		int failed = 0;
		{
			Folder root;
			for (int i = 0; i < 300; i++) {
				failed += root.MakeFile("f" + std::to_string(i), "text")
					!= B_OK;
			}
			File first("first", O_RDWR | O_CREAT);
			File second("second", O_RDWR | O_CREAT);
			for (int i = 0; i < 100; i++) {
				const off_t pos = (off_t)i * volume()->ClusterSize();
				failed += first.Write(pos, "1") != 1;
				failed += second.Write(pos, "2") != 1;
			}
		}
		// Only a search that finds nothing else ends.
		check(failed <= (blocks > 16 ? 2 : 0), "there is room");
		check(!volume()->IsReadOnly(), "it can still be written");
		sUnreadable.clear();
		check_chain("first");
		check_chain("second");
		unmount_disk();
	}
	sDisk = disk;
	mount_disk();
}


// The part of the FAT with the last cluster of a file cannot be read. Each
// append fails, and must not take space.
static void
test_append_leak()
{
	const std::string text(volume()->ClusterSize(), 't');
	uint32 cluster;
	{
		Folder root;
		// so that the free clusters are in another part of the FAT
		root.MakeFile("p", std::string(3000 * text.size(), 'p'));
		root.MakeFile("a", text);
		root.MakeFile("b", text);
		cluster = File("a").Private()->StartCluster();
	}
	const uint32 perBlock = sBlockSize / 4;
	remount();
	const uint32 free = volume()->Disk()->free_clusters;
	{
		File file("a");
		sBlocks.clear();
		for (int i = 0; i < sBlockSize / 512; i++)
			sUnreadable.insert(fat_at(cluster / perBlock * perBlock) / 512 + i);
		for (int i = 0; i < 20; i++) {
			check(file.Write(text.size(), std::string(100 * text.size(), 'x'))
				< 0, "append");
		}
		sUnreadable.clear();
	}
	check(volume()->Disk()->free_clusters == free, "the space is still free");
	check(!volume()->IsReadOnly(), "it can still be written");
	check(File("a").Write(text.size(), text) == (ssize_t)text.size(),
		"and now it can grow");
	check_chain("a");
}


// A file gets longer, and its entry or the FAT cannot be written.
static void
grow_fails(status_t error)
{
	sBlockStatus = error;
	const uint32 size = volume()->ClusterSize();
	const std::string text(3 * size, 't');
	for (bool chained : { false, true }) {
		{
			// (a name in two sectors has more ways to fail)
			File file("a", O_RDWR | O_CREAT);
			File between("b", O_RDWR | O_CREAT);
			for (int i = 0; i < 3; i++) {
				file.Write(i * size, text.substr(0, size));
				if (chained || i == 2)
					between.Write(i * size, text.substr(0, size));
			}
			check(file.Private()->IsContiguous() != chained,
				"in one piece or not");
		}
		for (off_t more : { 1, 5, 60 }) {
			std::vector<uint8> disk;
			check(sync_disk() == B_OK, "sync");
			disk = sDisk;
			uint32 before = 0;
			each_write_fails([&] {
				before = volume()->Disk()->free_clusters;
				return File("a").SetSize((3 + more) * size);
			}, [&](bool done, bool readOnly) {
				check(error != B_NO_MEMORY || !readOnly,
					"no memory: it can still be written");
				if (readOnly)
					return;
				check(done || volume()->Disk()->free_clusters <= before,
					"not more is free than before");
				check_chain("a");
				check_chain("b");
				check(Folder().MakeFile("other", std::string(9 * size, 'o'))
					== B_OK, "write another file");
				check(read_file("a").substr(0, text.size()) == text,
					"the data");
			}, [&](bool, bool readOnly) {
				check_chain("a");
				check_chain("b");
				check(read_file("a").substr(0, text.size()) == text,
					"the data on the disk");
				if (!readOnly) {
					check(read_file("other") == std::string(9 * size, 'o'),
						"the other file");
				}
			});
			unmount_disk();
			sDisk = disk;
			mark_clean();
			mount_disk();
		}
		Folder().Unlink("a");
		Folder().Unlink("b");
	}
	sBlockStatus = B_IO_ERROR;
}


static void
test_grow_fails()
{
	grow_fails(B_IO_ERROR);
}


static void
test_grow_no_memory()
{
	grow_fails(B_NO_MEMORY);
}


// There is no memory for a block at some time. That is not the disk's fault.
static void
test_low_memory()
{
	const std::string text(6 * B_PAGE_SIZE, 't');
	{
		Folder root;
		root.MakeFolder("d");
		Folder folder(root, "d");
		folder.MakeFile("a", text);
		for (int i = 0; i < 60; i++)
			folder.MakeFile("f" + std::to_string(i));
	}
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	const std::function<status_t()> kOperations[] = {
		[] { ino_t id;
			status_t status = root()->ops->lookup(&sVolume, root(), "d", &id);
			if (status == B_OK)
				put_vnode(&sVolume, id);
			return status; },
		[] { status_t status;
			list_root(&status);
			return status; },
		[] { return Folder().MakeFile("new"); },
		[] { return Folder().MakeFolder("new"); },
		[] { return Folder().Rename("d", Folder(), "e"); },
	};
	int failed = 0;
	for (const auto& operation : kOperations) {
		for (int reads = 0;; reads++) {
			if (reads > 5000)
				test_panic("it does not end");
			sDisk = disk;
			mount_disk();
			sBlocks.clear();
			sBlockReads = reads;
			const status_t status = operation();
			const bool ended = sBlockReads > 0;
			sBlockReads = INT_MAX;
			check(status == B_OK || status == B_NO_MEMORY,
				"the error is that of the memory");
			if (status != B_OK)
				failed++;
			check(!volume()->IsReadOnly(), "it can still be written");
			{
				Folder root;
				Folder folder(root, root.Has("d") ? "d" : "e");
				check(folder.ReadFile("a") == text, "the file");
				check(folder.MakeFile("later") == B_OK, "make another one");
			}
			check(unmount_disk() == B_OK, "unmount");
			if (ended)
				break;
		}
	}
	check(failed > 3, "some did fail");

	// the mount itself
	for (int reads = 0;; reads++) {
		sDisk = disk;
		memset(&sVolume, 0, sizeof(sVolume));
		sVolume.id = 5;
		ino_t rootID;
		sBlockReads = reads;
		const status_t status = ((file_system_module_info*)modules[0])->mount(
			&sVolume, "disk", 0, NULL, &rootID);
		const bool ended = sBlockReads > 0;
		sBlockReads = INT_MAX;
		if (status == B_OK) {
			check(!volume()->IsReadOnly(), "it is not mounted read-only");
			unmount_disk();
		} else {
			check(!ended, "a mount with memory");
			sBlocks.clear();
			sNodes.clear();
		}
		if (ended)
			break;
	}
	sDisk = disk;
	mount_disk();
}


// The FAT has no end for the chain of the root folder.
static void
test_root_chain()
{
	const std::string text = "text";
	{
		Folder root;
		for (int i = 0; root.Private()->Size()
				< 3 * (off_t)volume()->ClusterSize(); i++) {
			check(root.MakeFile("f" + std::to_string(1000 + i), text) == B_OK,
				"fill the root folder");
		}
	}
	const uint32 first = volume()->Disk()->root_cluster;
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	const uint32 second = disk32(fat_at(first));
	for (int kind = 0; kind < 3; kind++) {
		sDisk = disk;
		if (kind == 0)
			set_disk32(fat_at(second), 0);
		else if (kind == 1)
			set_disk32(fat_at(second), first);
		else
			set_disk32(fat_at(second), 0xf0000000);
		const std::vector<uint8> damaged = sDisk;
		mount_disk();
		check(volume()->IsReadOnly(), "it is read-only");
		check(kind == 1 || read_file("f1000") == text, "the files are there");
		check(Folder().MakeFile("new") == B_READ_ONLY_DEVICE,
			"no new file cuts off the rest");
		unmount_disk();
		check(sDisk == damaged, "nothing is written");
	}
	sDisk = disk;
	mount_disk();
}


// The entry of the up-case table in the root folder.
static uint8*
upcase_entry()
{
	const size_t root = ((size_t)disk32(88)
		+ ((size_t)(disk32(96) - 2) << sDisk[109])) << sDisk[108];
	for (size_t at = root; sDisk[at] != 0; at += 32) {
		if (sDisk[at] == 0x82)
			return &sDisk[at];
	}
	test_panic("no up-case table");
	return NULL;
}


static void
test_names()
{
	const char* kName = "\xc3\xbc" "ber";
	check(unmount_disk() == B_OK, "unmount");
	uint64 tableSize;
	memcpy(&tableSize, upcase_entry() + 24, 8);
	if (tableSize == 65536 * 2) {
		// A table that is not packed can be one that only knows "a" to "z". The
		// packed one of exfatprogs has all letters.
		uint8* entry = upcase_entry();
		uint32 cluster;
		memcpy(&cluster, entry + 20, 4);
		uint8* table = &sDisk[((size_t)disk32(88)
			+ ((size_t)(cluster - 2) << sDisk[109])) << sDisk[108]];
		table[0xfc * 2] = 0xdc;
		uint32 sum = 0;
		for (int i = 0; i < 65536 * 2; i++)
			sum = (sum << 31) + (sum >> 1) + table[i];
		memcpy(entry + 4, &sum, 4);
	}
	mount_disk();
	check(!volume()->IsReadOnly(), "the table is right");
	{
		Folder root;
		ino_t id;
		for (const char* name : { "a*b", "a:b", "what?", "\xff\xfe" }) {
			check(root.Node()->ops->lookup(&sVolume, root.Node(), name, &id)
				== B_ENTRY_NOT_FOUND, "such a file is not there");
			check(root.MakeFile(name) == B_BAD_VALUE, "and cannot be made");
		}
		check(root.MakeFile(kName, "text") == B_OK, "a name with an umlaut");
		check(root.Rename(kName, root, "a|b") == B_BAD_VALUE, "rename");
		check(root.Rename("a|b", root, "ab") == B_ENTRY_NOT_FOUND, "rename");
	}
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	upcase_entry()[4] ^= 1;
		// its checksum
	mount_disk();
	check(volume()->IsReadOnly(), "without the table it is read-only");
	check(read_file(kName) == "text", "and the file opens");
	unmount_disk();
	sDisk = disk;
	mount_disk();
}


/*!	There is no memory from some time on, for the driver itself or for a block
	that is changed. A change that can be undone does not end the writing.
*/
static void
test_no_memory()
{
	const std::string other(200, 'o');
	const std::string name(200, 'n');
	const std::string capitals(200, 'N');
	const std::string text(6 * B_PAGE_SIZE, 't');
	{
		Folder root;
		root.MakeFile("a", text);
		root.MakeFile(name, text);
		root.MakeFolder("d");
		root.MakeFile("z", "replaced");
	}
	check(unmount_disk() == B_OK, "unmount");
	const std::vector<uint8> disk = sDisk;
	int limit = 0;
	int* counter = NULL;
	// the memory ends when the file is open
	auto opened = [&](const std::function<status_t(File&)>& change) {
		*counter = INT_MAX;
		File file(name.c_str());
		*counter = limit;
		return change(file);
	};
	const std::function<status_t()> kOperations[] = {
		[&] { return Folder().MakeFile("new"); },
		[&] { return Folder().MakeFolder("new"); },
		[&] { return Folder().Unlink("a"); },
		[&] { return Folder().Unlink(name.c_str()); },
		[&] { return Folder().Rename(name.c_str(), Folder(),
			capitals.c_str()); },
		[&] { return opened([](File& file) {
			return file.SetTime(1700000000); }); },
		[&] { return opened([](File& file) {
			return file.SetSize(20 * B_PAGE_SIZE); }); },
		[&] { return opened([](File& file) { return file.SetSize(100); }); },
		[&] { return Folder().Rename(name.c_str(), Folder(), other.c_str()); },
		[&] {
			*counter = INT_MAX;
			Folder root;
			Folder folder(root, "d");
			*counter = limit;
			return root.Rename(name.c_str(), folder, "moved");
		},
		[&] { return Folder().Rename(name.c_str(), Folder(), "z"); },
	};
	int stopped = 0;
	sBlockStatus = B_NO_MEMORY;
	sOnlyNewBlocksFail = true;
	for (int* what : { &sMallocs, &sBlockWrites }) {
		counter = what;
		int failed = 0;
		for (const auto& operation : kOperations) {
			for (limit = 0;; limit++) {
				if (limit > 500)
					test_panic("it does not end");
				sDisk = disk;
				mount_disk();
				*counter = limit;
				const status_t status = operation();
				const bool ended = *counter > 0;
				*counter = INT_MAX;
				check(status == B_OK || status == B_NO_MEMORY, "the error");
				failed += status != B_OK;
				const int number = (int)(&operation - kOperations);
				const bool readOnly = volume()->IsReadOnly();
				// The file that was replaced cannot come back.
				stopped += readOnly;
				check(!readOnly || (number == 10 && status == B_NO_MEMORY),
					"it can still be written");
				Folder().MakeFile("later", text);
				check(unmount_disk() == B_OK || readOnly, "unmount");
				if (readOnly)
					mark_clean();
				mount_disk();
				if (!readOnly)
					check(read_file("later") == text, "a file made later");
				check(Folder().Has("d"), "the folder");
				if (number >= 8 && !readOnly) {
					Folder root;
					Folder folder(root, "d");
					const bool done = status == B_OK;
					check(root.Has(name.c_str()) == !done, "the old name");
					if (number == 8)
						check(root.Has(other.c_str()) == done, "the new name");
					else if (number == 9)
						check(folder.Has("moved") == done, "in the folder");
					else {
						check(root.ReadFile("z") == (done ? text : "replaced"),
							"the file that is replaced");
					}
					if (done && number != 10) {
						check((number == 8 ? root.ReadFile(other.c_str())
							: folder.ReadFile("moved")) == text, "its contents");
					}
				}
				if (number >= 8) {
					// (either name, checked above)
				} else if (number == 3) {
					check(Folder().Has(name.c_str()) == (status != B_OK), "removed or not");
				} else {
					const std::string now = read_file(name.c_str());
					const size_t length = std::min(now.size(), text.size());
					check(length >= 100
						&& now.substr(0, length) == text.substr(0, length),
						"the file with the long name");
				}
				unmount_disk();
				if (ended)
					break;
			}
		}
		check(failed > 5, "some did fail");
	}
	check(stopped <= 4, "a rename over a file seldom ends the writing");
	sBlockStatus = B_IO_ERROR;
	sOnlyNewBlocksFail = false;
	sDisk = disk;
	mount_disk();
}


// The entry that says how long the data is comes after the data.
static void
test_fsync_order()
{
	{
		File file("a", O_RDWR | O_CREAT);
		file.Write(0, std::string(3 * B_PAGE_SIZE, 't'));
	}
	{
		// close() has changed the entry in the block cache.
		File file("a");
		sDiskCalls.clear();
		check(file.Sync() == B_OK, "fsync");
		check(sDiskCalls[0] == 'f' && sDiskCalls.find('w') != std::string::npos
			&& sDiskCalls.back() == 'f', "flush, write, flush");
	}
	check(sync_disk() == B_OK, "sync");
	File file("a");
	sDiskCalls.clear();
	check(file.Sync() == B_OK, "fsync");
	check(sDiskCalls.size() <= 2, "nothing to do");
}


// File data goes past the block cache. What a removed folder left there may not
// be written over it, and a write elsewhere does not ask the cache anything.
static void
test_reuse_folder()
{
	std::string text;
	while (text.size() < 1024 * 1024)
		text += std::to_string(text.size()) + ' ';
	std::vector<size_t> sizes;
	{
		Folder root;
		const int kFolders = 40;
		for (int i = 0; i < kFolders; i++) {
			const std::string name = "d" + std::to_string(i);
			check(root.MakeFolder(name.c_str()) == B_OK, "make a folder");
			Folder folder(root, name.c_str());
			check(folder.MakeFile("inside") == B_OK, "make a file in it");
		}
		sDiscards = 0;
		check(root.MakeFile("before", text) == B_OK,
			"write next to the folders");
		check(sync_disk() == B_OK, "sync");
		check(sDiscards == 0, "no discard where no folder was");

		for (int i = 0; i < kFolders; i++) {
			const std::string name = "d" + std::to_string(i);
			{
				Folder folder(root, name.c_str());
				check(folder.Unlink("inside") == B_OK, "remove the file");
			}
			check(root.RemoveFolder(name.c_str()) == B_OK,
				"remove the folder");
		}
		// until the disk is full: the clusters of the folders are used again
		for (size_t size = text.size(); size >= 4096; size /= 2) {
			for (;;) {
				const std::string name = "b" + std::to_string(sizes.size());
				if (root.MakeFile(name, text.substr(0, size)) != B_OK) {
					root.Unlink(name.c_str());
					break;
				}
				sizes.push_back(size);
			}
		}
		check(sizes.size() > 10, "fill the disk");
		check(sync_disk() == B_OK, "sync");
		check(sDiscards >= 1, "the cache was told about the folders");
	}
	cut_power(std::vector<uint8>(sDisk), {});
	Folder root;
	check(root.ReadFile("before") == text, "the first file");
	for (size_t i = 0; i < sizes.size(); i++) {
		check(root.ReadFile("b" + std::to_string(i))
				== text.substr(0, sizes[i]),
			"a file where the folders were");
	}
}


// The kernel calls fsync() for every file and folder that it forgets.
static void
test_fsync_read_only()
{
	const std::string text(3 * B_PAGE_SIZE, 't');
	{
		File file("a", O_RDWR | O_CREAT);
		file.Write(0, text);
		File other("b", O_RDWR | O_CREAT);
		other.Write(0, text);
	}
	remount();
	File file("a");
	File other("b");
	auto calls = [](File& file) {
		sDiskCalls.clear();
		check(file.Sync() == B_OK, "fsync");
		return sDiskCalls;
	};
	check(file.ReadAll() == text, "read it");
	check(calls(file) == "", "nothing was written since the mount");
	sDiskCalls.clear();
	check(root()->ops->fsync(&sVolume, root(), false) == B_OK, "a folder");
	check(sDiskCalls == "", "nor to a folder");

	// what was written has to get out of the cache of the drive
	other.Write(0, "new");
	check(calls(other).back() == 'f', "a file that was written");
	check(calls(other) == "" && calls(file) == "", "once is enough");
	other.Map(0, "map");
	check(other.MSync() == B_OK, "the page writer");
	check(calls(file).back() == 'f', "written by another one");
	other.Map(0, "MAP");
	check(calls(other).back() == 'f', "through mmap()");
	check(file.SetTime(1500000000) == B_OK, "set the time");
	const std::string entry = calls(file);
	check(entry.find('w') != std::string::npos && entry.back() == 'f',
		"an entry that is only in the block cache");
	check(calls(file) == "", "and nothing after that");

	// a flush that fails does not count
	other.Write(0, "end");
	check(other.MSync() == B_OK, "write it");
	sPulled = true;
	check(file.Sync() != B_OK, "the flush fails");
	sPulled = false;
	check(calls(file).back() == 'f', "it is tried again");
}


static const struct {
	const char*	name;
	void		(*function)();
} kTests[] = {
	{ "mmap", test_mmap },
	{ "mmap-write", test_mmap_write },
	{ "sparse", test_sparse },
	{ "grow-cost", test_grow_cost },
	{ "page-end", test_page_end },
	{ "bad-sector", test_bad_sector },
	{ "pulled", test_pulled },
	{ "short-write", test_short_write },
	{ "user-memory", test_user_memory },
	{ "rights", test_rights },
	{ "times", test_times },
	{ "access-time", test_access_time },
	{ "name", test_name },
	{ "page-in-flight-cut", test_page_in_flight_cut },
	{ "write-past-end", test_write_past_end },
	{ "page-in-flight-commit", test_page_in_flight_commit },
	{ "gap-write", test_gap_write },
	{ "gap-mmap", test_gap_mmap },
	{ "gap-bad-sector", test_gap_bad_sector },
	{ "mmap-close", test_mmap_close },
	{ "grow-error", test_grow_error },
	{ "sync-ends", test_sync_ends },
	{ "forced-unmount", test_forced_unmount },
	{ "rename-race", test_rename_race },
	{ "rename-folder-race", test_rename_folder_race },
	{ "unlink-race", test_unlink_race },
	{ "label", test_label },
	{ "heap-end", test_heap_end },
	{ "move-up", test_move_up },
	{ "replace-folder-race", test_replace_folder_race },
	{ "replace-grow-race", test_replace_grow_race },
	{ "removed-folder", test_removed_folder },
	{ "removed-folder-above", test_removed_folder_above },
	{ "deleted-in-removed-folder", test_deleted_in_removed_folder },
	{ "two-renames", test_two_renames },
	{ "unlink-stat-race", test_unlink_stat_race },
	{ "rename-error", test_rename_error },
	{ "rename-rollback", test_rename_rollback },
	{ "entry-error", test_entry_error },
	{ "cut-error", test_cut_error },
	{ "unlink-error", test_unlink_error },
	{ "move-in-use", test_move_in_use },
	{ "lookup-race", test_lookup_race },
	{ "folder-rights", test_folder_rights },
	{ "error-unmount", test_error_unmount },
	{ "lookup-write-race", test_lookup_write_race },
	{ "create-error", test_create_error },
	{ "made-while-listing", test_made_while_listing },
	{ "first-half", test_first_half },
	{ "only-half", test_only_half },
	{ "clear-error", test_clear_error },
	{ "read-many", test_read_many },
	{ "wrong-count", test_wrong_count },
	{ "random-cuts", test_random_cuts },
	{ "damaged-length", test_damaged_length },
	{ "damaged-folder", test_damaged_folder },
	{ "loop-later", test_loop_later },
	{ "bad-clusters", test_bad_clusters },
	{ "fat-unreadable", test_fat_unreadable },
	{ "append-leak", test_append_leak },
	{ "grow-fails", test_grow_fails },
	{ "grow-no-memory", test_grow_no_memory },
	{ "low-memory", test_low_memory },
	{ "root-chain", test_root_chain },
	{ "names", test_names },
	{ "no-memory", test_no_memory },
	{ "reuse-folder", test_reuse_folder },
	{ "fsync-order", test_fsync_order },
	{ "fsync-read-only", test_fsync_read_only },
};


int
main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	FILE* image = fopen(argv[1], "rb");
	if (image == NULL)
		return 2;
	fseek(image, 0, SEEK_END);
	sDisk.resize(ftell(image));
	rewind(image);
	const size_t bytesRead = fread(sDisk.data(), 1, sDisk.size(), image);
	fclose(image);
	if (bytesRead != sDisk.size())
		return 2;
	sUser = (uint8*)mmap(NULL, kUserSize, PROT_NONE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	int failed = 0;
	for (const auto& test : kTests) {
		if (argc > 3 && strcmp(argv[3], test.name) != 0)
			continue;
		printf("vfs %s\n", test.name);
		fflush(stdout);
		pid_t child = fork();
		if (child == 0) {
			mount_disk();
			test.function();
			if (sVolume.ops != NULL && !sNodes.empty())
				check(unmount_disk() == B_OK, "last unmount");
			std::string path = std::string(argv[2]) + "/" + test.name + ".img";
			FILE* out = fopen(path.c_str(), "wb");
			fwrite(sDisk.data(), 1, sDisk.size(), out);
			fclose(out);
			fflush(stdout);
			_exit(sFailures == 0 ? 0 : 1);
		}
		int status = 0;
		waitpid(child, &status, 0);
		if (WIFSIGNALED(status))
			printf("  fail: signal %d\n", WTERMSIG(status));
		if (status != 0)
			failed++;
	}
	printf("vfs: %d failed\n", failed);
	return failed == 0 ? 0 : 1;
}
