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
static bool sPulled = false;
static uint64 sBytesWritten = 0;
static uint32 sBlockSize = 512;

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


static status_t
disk_io(off_t at, void* buffer, size_t length, bool write)
{
	if (sPulled)
		return B_DEV_NOT_READY;
	if (at < 0 || at + length > sDisk.size())
		test_panic("I/O outside of the disk");
	auto bad = sBadSectors.lower_bound(at / 512);
	if (write && bad != sBadSectors.end()
		&& *bad < (off_t)(at + length + 511) / 512)
		return B_IO_ERROR;
	if (write) {
		memcpy(sDisk.data() + at, buffer, length);
		sBytesWritten += length;
	} else
		memcpy(buffer, sDisk.data() + at, length);
	return B_OK;
}


static status_t
vec_io(const file_io_vec* fileVec, const iovec* vecs, size_t count,
	uint32 index, size_t offset, size_t* _bytes, bool write)
{
	UserAccess access;
	off_t at = fileVec->offset;
	size_t left = std::min(*_bytes, (size_t)fileVec->length);
	if (at % sBlockSize != 0 || left % sBlockSize != 0)
		test_panic("I/O that is not whole sectors");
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
	if (!sPulled)
		return 0;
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


struct Block {
	std::vector<uint8>	data;
	bool				dirty = false;
};
static std::map<off_t, Block> sBlocks;


const void*
block_cache_get(void*, off_t block)
{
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


void*
block_cache_get_writable(void* cache, off_t block, int32)
{
	return (void*)block_cache_get(cache, block);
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


static void
free_vnode(ino_t id)
{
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
};

struct FileCache {
	ino_t					id;
	off_t					size;
	int						disabled = 0;
	std::map<off_t, Page>	pages;
};

static bool sLowMemory = false;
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


static status_t
get_page(FileCache* cache, off_t index, Page** _page)
{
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


static status_t
write_pages(FileCache* cache, off_t from, off_t to)
{
	status_t result = B_OK;
	std::vector<off_t> dirty;
	for (auto& entry : cache->pages) {
		if (entry.second.dirty && entry.first >= from && entry.first < to
			&& entry.first * B_PAGE_SIZE < cache->size)
			dirty.push_back(entry.first);
	}
	for (off_t index : dirty) {
		size_t size = B_PAGE_SIZE;
		status_t status = direct_io(cache, index * B_PAGE_SIZE,
			cache->pages[index].data, &size, true);
		if (status == B_OK)
			cache->pages[index].dirty = false;
		else if (result == B_OK)
			result = status;
	}
	return result;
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
	delete (FileCache*)cache;
}


status_t
file_cache_disable(void* _cache)
{
	FileCache* cache = (FileCache*)_cache;
	if (cache->disabled++ == 0) {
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


status_t
vm_page_write_modified_page_range(VMCache* cache, uint32 first, uint32 end)
{
	return write_pages((FileCache*)cache, first, end);
}


//	#pragma mark - the rest of the kernel


static uid_t sUser_ID = 0;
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


static status_t
sync_disk()
{
	for (auto& entry : sNodes) {
		FileCache* cache = (FileCache*)
			((Inode*)entry.second.node.private_node)->FileCache();
		if (cache != NULL)
			file_cache_sync(cache);
	}
	return sVolume.ops->sync(&sVolume);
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


class File {
public:
	File(const char* name, int mode = O_RDWR, int perms = 0644)
	{
		fs_vnode_ops* ops = root()->ops;
		fStatus = ops->lookup(&sVolume, root(), name, &fID);
		if (fStatus == B_OK) {
			fStatus = ops->open(&sVolume, Node(), mode, &fCookie);
			if (fStatus != B_OK)
				put_vnode(&sVolume, fID);
		} else if ((mode & O_CREAT) != 0) {
			fStatus = ops->create(&sVolume, root(), name, mode, perms,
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
		return status;
	}

	ssize_t Write(off_t pos, const void* buffer, size_t size)
	{
		status_t status = Node()->ops->write(&sVolume, Node(), fCookie, pos,
			buffer, &size);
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
		return Node()->ops->write_stat(&sVolume, Node(), &stat, mask);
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

	status_t SetMode(mode_t mode)
	{
		struct stat stat = GetStat();
		stat.st_mode = (stat.st_mode & ~07777) | mode;
		return SetStat(stat, B_STAT_MODE);
	}

	status_t Sync() { return Node()->ops->fsync(&sVolume, Node(), false); }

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
	{ "name", test_name },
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
	if (fread(sDisk.data(), 1, sDisk.size(), image) != sDisk.size())
		return 2;
	fclose(image);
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
