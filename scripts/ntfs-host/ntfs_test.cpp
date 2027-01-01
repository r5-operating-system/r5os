// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Runs R5's NTFS driver on a small volume in a file, with a made-up VFS around
// it (scripts/test-ntfs.sh). What the kernel would panic about ends the test:
// an inode that is open twice, a lock taken twice, and memory of a program that
// is used without user_memcpy() or while the volume is locked.

#include "host.h"

#include <atomic>
#include <map>
#include <set>
#include <signal.h>
#include <stdarg.h>
#include <string>
#include <sys/mman.h>
#include <thread>
#include <time.h>
#include <vector>

extern "C" int mkntfs_main(const char* device, const char* label);
extern module_info* modules[];

static const char* sTest = "start";
static int sFailures = 0;

#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAIL %s, line %d: %s\n", sTest, __LINE__, #x); \
			sFailures++; \
		} \
	} while (0)


//	#pragma mark - kernel


extern "C" void
panic(const char* format, ...)
{
	printf("PANIC in \"%s\": ", sTest);
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	printf("\n");
	fflush(stdout);
	_exit(1);
}


extern "C" void
debugger(const char* message)
{
	panic("%s", message);
}


extern "C" void
dprintf_kernel(const char* format, ...)
{
	if (getenv("VERBOSE") == NULL)
		return;
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
}


void
mutex_init(mutex* lock, const char*)
{
	pthread_mutex_init(&lock->lock, NULL);
	lock->locked = false;
}


void
mutex_destroy(mutex* lock)
{
	pthread_mutex_destroy(&lock->lock);
}


bool
mutex_is_mine(mutex* lock)
{
	return __atomic_load_n(&lock->locked, __ATOMIC_SEQ_CST)
		&& pthread_equal(lock->holder, pthread_self());
}


static __thread int sLocksHeld = 0;


void
mutex_lock(mutex* lock)
{
	if (mutex_is_mine(lock))
		panic("_mutex_lock(): double lock");
	pthread_mutex_lock(&lock->lock);
	lock->holder = pthread_self();
	__atomic_store_n(&lock->locked, true, __ATOMIC_SEQ_CST);
	sLocksHeld++;
}


void
mutex_unlock(mutex* lock)
{
	if (!mutex_is_mine(lock))
		panic("mutex_unlock(): not the holder");
	__atomic_store_n(&lock->locked, false, __ATOMIC_SEQ_CST);
	sLocksHeld--;
	pthread_mutex_unlock(&lock->lock);
}


bigtime_t
system_time()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}


status_t
snooze(bigtime_t time)
{
	usleep(time);
	return B_OK;
}


// The memory of a program. As with SMAP, only user_memcpy() can use it.
static const size_t kUserSize = 1024 * 1024;
static char* sUser;
static bool sUserIsBad = false;
static int sUserCopies = 0;


bool
is_user_address(const void* address)
{
	return address >= sUser && address < sUser + kUserSize;
}


status_t
user_memcpy(void* to, const void* from, size_t size)
{
	if (sLocksHeld != 0)
		panic("user_memcpy() with a lock held");
	if (sUserIsBad)
		return B_BAD_ADDRESS;
	sUserCopies++;
	mprotect(sUser, kUserSize, PROT_READ | PROT_WRITE);
	memcpy(to, from, size);
	mprotect(sUser, kUserSize, PROT_NONE);
	return B_OK;
}


static void
segment_violation(int)
{
	panic("SMAP violation");
}


//	#pragma mark - VFS


struct Vnode : fs_vnode {
	int		refs = 0;
	bool	busy = false;
	bool	removed = false;
};

static pthread_mutex_t sVnodeLock = PTHREAD_MUTEX_INITIALIZER;
static std::map<ino_t, Vnode*> sVnodes;
static fs_volume sVolume;
static std::vector<std::string> sRemovedNames;
static const int kBusyTries = 2000;
static bool sUnmounting = false;
static std::map<std::pair<ino_t, std::string>, ino_t> sEntries;
static std::map<ino_t, VMCache> sCaches;


struct VnodeLocker {
	VnodeLocker() { pthread_mutex_lock(&sVnodeLock); }
	~VnodeLocker() { pthread_mutex_unlock(&sVnodeLock); }
};


static Vnode*
find_vnode(ino_t id)
{
	std::map<ino_t, Vnode*>::iterator found = sVnodes.find(id);
	return found == sVnodes.end() ? NULL : found->second;
}


static std::map<Vnode*, ino_t>
vnode_ids()
{
	VnodeLocker locker;
	std::map<Vnode*, ino_t> ids;
	for (std::pair<const ino_t, Vnode*>& entry : sVnodes)
		ids[entry.second] = entry.first;
	return ids;
}


static status_t
get_vnode_etc(ino_t id, Vnode** _vnode, bool reenter, bool canWait = true)
{
	Vnode* vnode;
	for (int tries = 0;; tries++) {
		VnodeLocker locker;
		vnode = find_vnode(id);
		if (vnode == NULL) {
			vnode = new Vnode;
			vnode->busy = true;
			vnode->refs = 1;
			sVnodes[id] = vnode;
			break;
		}
		if (!vnode->busy) {
			vnode->refs++;
			*_vnode = vnode;
			return B_OK;
		}
		if (vnode->removed || !canWait || tries >= kBusyTries)
			return B_BUSY;
		pthread_mutex_unlock(&sVnodeLock);
		usleep(1000);
		pthread_mutex_lock(&sVnodeLock);
	}

	int type;
	uint32 flags;
	status_t status = sVolume.ops->get_vnode(&sVolume, id, vnode, &type, &flags,
		reenter);
	VnodeLocker locker;
	if (status != B_OK) {
		sVnodes.erase(id);
		delete vnode;
		return status;
	}
	vnode->busy = false;
	*_vnode = vnode;
	return B_OK;
}


status_t
get_vnode(fs_volume*, ino_t id, void** _node)
{
	Vnode* vnode;
	status_t status = get_vnode_etc(id, &vnode, true);
	if (status == B_OK && _node != NULL)
		*_node = vnode->private_node;
	return status;
}


// As in the VFS: while the volume is being unmounted, the last reference writes
// back what is unsaved and frees the vnode, in the thread that gives it back.
static void
put_vnode_etc(ino_t id, bool reenter)
{
	bool removed;
	Vnode* vnode;
	{
		VnodeLocker locker;
		vnode = find_vnode(id);
		if (vnode == NULL || vnode->refs <= 0 || vnode->busy) {
			panic("put_vnode(%ld): no reference", (long)id);
			return;
		}
		if (--vnode->refs > 0 || (!vnode->removed && !sUnmounting))
			return;
		vnode->busy = true;
		removed = vnode->removed;
	}
	if (removed)
		vnode->ops->remove_vnode(&sVolume, vnode, reenter);
	else {
		vnode->ops->fsync(&sVolume, vnode, true);
		vnode->ops->put_vnode(&sVolume, vnode, reenter);
	}
	VnodeLocker locker;
	sVnodes.erase(id);
	delete vnode;
}


status_t
put_vnode(fs_volume*, ino_t id)
{
	put_vnode_etc(id, true);
	return B_OK;
}


status_t
remove_vnode(fs_volume*, ino_t id)
{
	VnodeLocker locker;
	Vnode* vnode = find_vnode(id);
	if (vnode == NULL)
		return B_ENTRY_NOT_FOUND;
	vnode->removed = true;
	return B_OK;
}


status_t
unremove_vnode(fs_volume*, ino_t id)
{
	VnodeLocker locker;
	Vnode* vnode = find_vnode(id);
	if (vnode != NULL)
		vnode->removed = false;
	return B_OK;
}


status_t
vfs_get_vnode(dev_t, ino_t id, bool canWait, struct vnode** _vnode)
{
	// Waiting can load a vnode, while the one who has the lock of the volume makes
	// a file with the same number.
	if (canWait)
		panic("vfs_get_vnode() that waits");
	return get_vnode_etc(id, (Vnode**)_vnode, false, canWait);
}


void
vfs_put_vnode(struct vnode* vnode)
{
	put_vnode_etc(vnode_ids()[(Vnode*)vnode], false);
}


status_t
vfs_get_vnode_cache(struct vnode* vnode, VMCache** _cache, bool)
{
	*_cache = &sCaches[vnode_ids()[(Vnode*)vnode]];
	return B_OK;
}


thread_id
find_thread(const char*)
{
	return gettid();
}


status_t
get_vnode_removed(fs_volume*, ino_t id, bool* _removed)
{
	VnodeLocker locker;
	Vnode* vnode = find_vnode(id);
	if (vnode == NULL)
		return B_BAD_VALUE;
	if (_removed != NULL)
		*_removed = vnode->removed;
	return B_OK;
}


status_t
publish_vnode(fs_volume*, ino_t id, void* node, fs_vnode_ops* ops, int, uint32)
{
	VnodeLocker locker;
	if (find_vnode(id) != NULL)
		return B_BAD_VALUE;
	Vnode* vnode = new Vnode;
	vnode->private_node = node;
	vnode->ops = ops;
	vnode->refs = 1;
	sVnodes[id] = vnode;
	return B_OK;
}


// Throws a vnode out of memory, as the VFS does: it writes back what is unsaved,
// which it does not do for a removed one (put_vnode_etc()). The vnode is busy
// for \a delay microseconds before the driver is asked.
static void
evict(ino_t id, bigtime_t delay = 0)
{
	Vnode* vnode;
	{
		VnodeLocker locker;
		vnode = find_vnode(id);
		if (vnode == NULL || vnode->refs != 0 || vnode->busy)
			return;
		vnode->busy = true;
	}
	if (delay > 0)
		usleep(delay);
	vnode->ops->fsync(&sVolume, vnode, true);
	vnode->ops->put_vnode(&sVolume, vnode, false);
	VnodeLocker locker;
	sVnodes.erase(id);
	delete vnode;
}


static void
evict_all()
{
	std::vector<ino_t> ids;
	for (std::pair<const ino_t, Vnode*>& entry : sVnodes)
		ids.push_back(entry.first);
	for (ino_t id : ids)
		evict(id);
}


status_t
entry_cache_add(dev_t, ino_t dir, const char* name, ino_t id)
{
	sEntries[{dir, name}] = id;
	return B_OK;
}


status_t
entry_cache_remove(dev_t, ino_t dir, const char* name)
{
	sEntries.erase({dir, name});
	return B_OK;
}


void notify_entry_created(dev_t, ino_t, const char*, ino_t) {}
void notify_entry_moved(dev_t, ino_t, const char*, ino_t, const char*, ino_t) {}
void notify_stat_changed(dev_t, ino_t, ino_t, uint32) {}


void
notify_entry_removed(dev_t, ino_t dir, const char* name, ino_t)
{
	sRemovedNames.push_back(std::to_string(dir) + "/" + name);
}


status_t vfs_get_mount_point(dev_t, dev_t*, ino_t*) { return B_ERROR; }
status_t vfs_entry_ref_to_path(dev_t, ino_t, const char*, bool, char*, size_t)
	{ return B_ERROR; }
void update_disk_device_job_progress(disk_job_id, float) {}
status_t scan_partition(partition_id) { return B_OK; }
status_t check_access_permissions(int, mode_t, gid_t, uid_t) { return B_OK; }
int open_mode_to_access(int) { return 0; }


struct dirent*
next_dirent(struct dirent* entry, size_t nameLength, size_t& bufferRemaining)
{
	const size_t length = (offsetof(struct dirent, d_name) + nameLength + 1 + 7)
		& ~(size_t)7;
	entry->d_reclen = length;
	bufferRemaining -= length;
	return (struct dirent*)((char*)entry + length);
}


//	#pragma mark - file cache


// A file cache without any memory: all goes to read_pages() and write_pages(),
// with the buffer of the program. With sKeepUnsaved, it keeps what is written
// until file_cache_sync(), as the real one does.
struct FileCache {
	ino_t	id;
	off_t	size;
	std::vector<std::pair<off_t, std::string> > unsaved;
};

static bool sKeepUnsaved = false;


void*
file_cache_create(dev_t, ino_t vnode, off_t size)
{
	return new FileCache{vnode, size, {}};
}


void
file_cache_delete(void* cache)
{
	delete (FileCache*)cache;
}


status_t
file_cache_set_size(void* cache, off_t size)
{
	((FileCache*)cache)->size = size;
	return B_OK;
}


void file_cache_wait_for_removed_pages(void*) {}


static Vnode*
cache_vnode(FileCache* cache)
{
	VnodeLocker locker;
	return find_vnode(cache->id);
}


// two vecs, to have the second one start in the middle of something
static size_t
split(iovec* vecs, const void* buffer, size_t size)
{
	const size_t first = size > 5000 ? 5000 : size;
	vecs[0].iov_base = (void*)buffer;
	vecs[0].iov_len = first;
	vecs[1].iov_base = (char*)buffer + first;
	vecs[1].iov_len = size - first;
	return first < size ? 2 : 1;
}


status_t
file_cache_sync(void* _cache)
{
	FileCache* cache = (FileCache*)_cache;
	if (cache == NULL)
		return B_OK;
	Vnode* vnode = cache_vnode(cache);
	for (std::pair<off_t, std::string>& write : cache->unsaved) {
		iovec vec = {&write.second[0], write.second.size()};
		size_t size = vec.iov_len;
		CHECK(vnode->ops->write_pages(&sVolume, vnode, NULL, write.first, &vec,
			1, &size) == B_OK && size == vec.iov_len);
	}
	cache->unsaved.clear();
	return B_OK;
}


status_t
file_cache_read(void* _cache, off_t offset, void* buffer, size_t* size)
{
	FileCache* cache = (FileCache*)_cache;
	if (offset >= cache->size) {
		*size = 0;
		return B_OK;
	}
	if ((off_t)*size > cache->size - offset)
		*size = cache->size - offset;
	file_cache_sync(cache);
	Vnode* vnode = cache_vnode(cache);
	iovec vecs[2];
	const size_t count = split(vecs, buffer, *size);
	return vnode->ops->read_pages(&sVolume, vnode, NULL, offset, vecs, count,
		size);
}


status_t
file_cache_write(void* _cache, off_t offset, const void* buffer, size_t* size)
{
	FileCache* cache = (FileCache*)_cache;
	if (sKeepUnsaved) {
		cache->unsaved.push_back({offset, std::string((const char*)buffer, *size)});
		return B_OK;
	}
	Vnode* vnode = cache_vnode(cache);
	iovec vecs[2];
	const size_t count = split(vecs, buffer, *size);
	return vnode->ops->write_pages(&sVolume, vnode, NULL, offset, vecs, count,
		size);
}


//	#pragma mark - what a program does


static const ino_t kRoot = 5;
static const char* sImage;


static void
mount_volume()
{
	file_system_module_info* module = (file_system_module_info*)modules[0];
	sVolume.id = 7;
	ino_t root;
	status_t status = module->mount(&sVolume, sImage, 0, NULL, &root);
	if (status != B_OK) {
		printf("mount: %d\n", (int)status);
		exit(2);
	}
}


static void
unmount_volume()
{
	evict_all();
	for (std::pair<const ino_t, Vnode*>& entry : sVnodes) {
		if (entry.first != kRoot)
			panic("vnode %ld is still in use", (long)entry.first);
	}
	CHECK(sVolume.ops->unmount(&sVolume) == B_OK);
	sVnodes.clear();
}


static ino_t
lookup(ino_t dir, const char* name, status_t* _status = NULL)
{
	Vnode* directory;
	status_t status = get_vnode_etc(dir, &directory, false);
	ino_t id = -1;
	if (status == B_OK) {
		status = directory->ops->lookup(&sVolume, directory, name, &id);
		put_vnode_etc(dir, false);
	}
	if (_status != NULL)
		*_status = status;
	if (status != B_OK)
		return -1;
	put_vnode_etc(id, false);
	return id;
}


struct File {
	Vnode*	vnode;
	ino_t	id;
	void*	cookie;
};


static File
open_file(ino_t dir, const char* name)
{
	File file = {NULL, lookup(dir, name), NULL};
	if (file.id < 0 || get_vnode_etc(file.id, &file.vnode, false) != B_OK)
		return file;
	CHECK(file.vnode->ops->open(&sVolume, file.vnode, O_RDWR, &file.cookie)
		== B_OK);
	return file;
}


static void
close_file(File& file)
{
	file.vnode->ops->close(&sVolume, file.vnode, file.cookie);
	file.vnode->ops->free_cookie(&sVolume, file.vnode, file.cookie);
	put_vnode_etc(file.id, false);
}


static std::string
read_file(File& file)
{
	std::string data;
	char buffer[8192];
	while (true) {
		size_t size = sizeof(buffer);
		if (file.vnode->ops->read(&sVolume, file.vnode, file.cookie,
				data.size(), buffer, &size) != B_OK) {
			return "error";
		}
		if (size == 0)
			return data;
		data.append(buffer, size);
	}
}


static std::string
contents(ino_t dir, const char* name)
{
	File file = open_file(dir, name);
	if (file.vnode == NULL)
		return "not there";
	std::string data = read_file(file);
	close_file(file);
	return data;
}


static ino_t
make_file(ino_t dir, const char* name, const std::string& data)
{
	Vnode* directory;
	get_vnode_etc(dir, &directory, false);
	void* cookie;
	ino_t id;
	status_t status = directory->ops->create(&sVolume, directory, name, O_RDWR,
		0644, &cookie, &id);
	put_vnode_etc(dir, false);
	CHECK(status == B_OK);
	if (status != B_OK)
		return -1;
	File file = {find_vnode(id), id, cookie};
	size_t size = data.size();
	CHECK(file.vnode->ops->write(&sVolume, file.vnode, cookie, 0, data.data(),
		&size) == B_OK && size == data.size());
	close_file(file);
	return id;
}


static ino_t
make_dir(ino_t dir, const char* name)
{
	Vnode* directory;
	get_vnode_etc(dir, &directory, false);
	CHECK(directory->ops->create_dir(&sVolume, directory, name, 0755) == B_OK);
	put_vnode_etc(dir, false);
	return lookup(dir, name);
}


static status_t
remove_entry(ino_t dir, const char* name, bool isDirectory = false)
{
	Vnode* directory;
	get_vnode_etc(dir, &directory, false);
	status_t status = isDirectory
		? directory->ops->remove_dir(&sVolume, directory, name)
		: directory->ops->unlink(&sVolume, directory, name);
	put_vnode_etc(dir, false);
	return status;
}


static status_t
rename_entry(ino_t dir, const char* name, ino_t newDir, const char* newName)
{
	Vnode* from;
	Vnode* to;
	get_vnode_etc(dir, &from, false);
	get_vnode_etc(newDir, &to, false);
	status_t status = from->ops->rename(&sVolume, from, name, to, newName);
	put_vnode_etc(newDir, false);
	put_vnode_etc(dir, false);
	return status;
}


static std::set<std::string>
list(ino_t dir)
{
	std::set<std::string> names;
	Vnode* directory;
	get_vnode_etc(dir, &directory, false);
	void* cookie;
	directory->ops->open_dir(&sVolume, directory, &cookie);
	char buffer[4096];
	while (true) {
		uint32 count = 1;
		if (directory->ops->read_dir(&sVolume, directory, cookie,
				(struct dirent*)buffer, sizeof(buffer), &count) != B_OK
			|| count == 0) {
			break;
		}
		std::string name = ((struct dirent*)buffer)->d_name;
		if (name != "." && name != "..")
			names.insert(name);
	}
	directory->ops->free_dir_cookie(&sVolume, directory, cookie);
	put_vnode_etc(dir, false);
	return names;
}


typedef std::set<std::string> Names;


//	#pragma mark - tests


static void
test_not_in_memory()
{
	sTest = "replace a file that is not in memory";
	ino_t dir = make_dir(kRoot, "a");
	make_file(dir, "old", "old data");
	make_file(dir, "new", "new data");
	evict_all();
	sRemovedNames.clear();
	CHECK(rename_entry(dir, "new", dir, "old") == B_OK);
	CHECK(contents(dir, "old") == "new data");
	CHECK(list(dir) == Names({"old"}));
	CHECK(sRemovedNames == std::vector<std::string>(
		{std::to_string(dir) + "/old"}));

	sTest = "replace a file that is in memory";
	make_file(dir, "new", "newer data");
	lookup(dir, "old");
	CHECK(rename_entry(dir, "new", dir, "old") == B_OK);
	CHECK(contents(dir, "old") == "newer data");

	sTest = "replace a file in another folder";
	ino_t other = make_dir(dir, "other");
	make_file(other, "new", "from the other folder");
	evict_all();
	CHECK(rename_entry(other, "new", dir, "old") == B_OK);
	CHECK(contents(dir, "old") == "from the other folder");
	CHECK(list(other).empty());

	sTest = "remove what is not in memory";
	evict_all();
	CHECK(remove_entry(dir, "old") == B_OK);
	evict_all();
	CHECK(remove_entry(dir, "other", true) == B_OK);
	CHECK(list(dir).empty());
	CHECK(remove_entry(dir, "old") != B_OK);

	sTest = "300 times over the same file";
	for (int i = 0; i < 300; i++) {
		make_file(dir, "new", std::to_string(i));
		if (i % 3 == 0)
			evict_all();
		CHECK(rename_entry(dir, "new", dir, "same") == B_OK);
	}
	CHECK(contents(dir, "same") == "299");
	CHECK(list(dir) == Names({"same"}));
}


static void
test_folders()
{
	sTest = "folders over folders";
	ino_t dir = make_dir(kRoot, "b");
	ino_t full = make_dir(dir, "full");
	make_dir(dir, "empty");
	make_file(full, "file", "in the folder");
	evict_all();
	CHECK(rename_entry(dir, "empty", dir, "full") != B_OK);
	CHECK(remove_entry(dir, "full", true) != B_OK);
	CHECK(list(dir) == Names({"empty", "full"}));
	evict_all();
	CHECK(rename_entry(dir, "full", dir, "empty") == B_OK);
	CHECK(list(dir) == Names({"empty"}));
	CHECK(contents(full, "file") == "in the folder");
	CHECK(lookup(full, "..") == dir);

	sTest = "a folder into itself";
	ino_t below = make_dir(full, "below");
	evict_all();
	CHECK(rename_entry(dir, "empty", below, "x") != B_OK);
	CHECK(list(dir) == Names({"empty"}));
}


static void
test_open()
{
	sTest = "replace an open file";
	ino_t dir = make_dir(kRoot, "c");
	make_file(dir, "old", "old data");
	make_file(dir, "new", "new data");
	File file = open_file(dir, "old");
	CHECK(rename_entry(dir, "new", dir, "old") == B_OK);
	CHECK(read_file(file) == "old data");
	CHECK(contents(dir, "old") == "new data");
	CHECK(list(dir).size() == 2);
	close_file(file);
	CHECK(list(dir) == Names({"old"}));

	sTest = "remove an open file";
	file = open_file(dir, "old");
	CHECK(remove_entry(dir, "old") == B_OK);
	CHECK(read_file(file) == "new data");
	close_file(file);
	CHECK(list(dir).empty());

	sTest = "move an open file";
	ino_t other = make_dir(dir, "other");
	make_file(dir, "file", "moved");
	file = open_file(dir, "file");
	CHECK(rename_entry(dir, "file", other, "file") == B_OK);
	CHECK(remove_entry(other, "file") == B_OK);
	CHECK(read_file(file) == "moved");
	close_file(file);
	CHECK(list(other).empty());
	CHECK(list(dir) == Names({"other"}));

	sTest = "hidden names that a crash left";
	char name[64];
	unmount_volume();
	mount_volume();
	for (int i = 1; i <= 3; i++) {
		snprintf(name, sizeof(name), ".ghost-ntfs-3g-%020d", i);
		make_file(dir, name, "left behind");
	}
	make_file(dir, "old", "old data");
	file = open_file(dir, "old");
	CHECK(remove_entry(dir, "old") == B_OK);
	close_file(file);
	CHECK(list(dir).size() == 4);
	CHECK(contents(dir, name) == "left behind");
	evict_all();
	for (int i = 1; i <= 3; i++) {
		snprintf(name, sizeof(name), ".ghost-ntfs-3g-%020d", i);
		CHECK(remove_entry(dir, name) == B_OK);
	}
	CHECK(list(dir) == Names({"other"}));
}


extern "C" int test_link(void* privateVolume, ino_t file, ino_t dir,
	const char* name);


static void
test_two_names()
{
	sTest = "a file with two names";
	ino_t dir = make_dir(kRoot, "d");
	ino_t other = make_dir(dir, "other");
	ino_t id = make_file(dir, "one", "both");
	CHECK(test_link(sVolume.private_volume, id, other, "two") == 0);
	evict_all();
	CHECK(lookup(other, "two") == id);
	CHECK(rename_entry(dir, "one", other, "two") == B_OK);
	CHECK(lookup(dir, "one") == id);
	CHECK(lookup(other, "two") == id);

	File file = open_file(dir, "one");
	sRemovedNames.clear();
	CHECK(remove_entry(other, "two") == B_OK);
	CHECK(sRemovedNames == std::vector<std::string>(
		{std::to_string(other) + "/two"}));
	close_file(file);
	CHECK(list(other).empty());
	CHECK(contents(dir, "one") == "both");
	CHECK(list(dir) == Names({"one", "other"}));

	sTest = "both names of an open file";
	CHECK(test_link(sVolume.private_volume, id, other, "two") == 0);
	file = open_file(dir, "one");
	CHECK(remove_entry(dir, "one") == B_OK);
	CHECK(remove_entry(other, "two") == B_OK);
	CHECK(read_file(file) == "both");
	close_file(file);
	CHECK(list(other).empty());
	CHECK(list(dir) == Names({"other"}));
}


extern "C" int test_short_name(void* privateVolume, ino_t file, ino_t dir,
	const char* name);
extern int gFailDelete;
extern int gFailLink;
extern int gFailLookup;
extern int gFailAfterDelete;
extern int gFailIndexRemove;
extern int gLinkError;


// Writes to a file that has a name less at the end, or nearly: what is not on
// the disk yet may only be lost with the last name.
static void
test_unsaved()
{
	sKeepUnsaved = true;

	sTest = "unsaved data and two names";
	ino_t dir = make_dir(kRoot, "g");
	ino_t other = make_dir(dir, "other");
	ino_t id = make_file(dir, "one", "unsaved");
	CHECK(test_link(sVolume.private_volume, id, other, "two") == 0);
	CHECK(remove_entry(dir, "one") == B_OK);
	evict_all();
	CHECK(contents(other, "two") == "unsaved");
	CHECK(list(dir) == Names({"other"}));

	sTest = "unsaved data, two names, and the file is open";
	id = make_file(dir, "one", "still unsaved");
	CHECK(test_link(sVolume.private_volume, id, dir, "two") == 0);
	File file = open_file(dir, "one");
	CHECK(remove_entry(dir, "one") == B_OK);
	bool removed = true;
	CHECK(get_vnode_removed(&sVolume, id, &removed) == B_OK && !removed);
	CHECK(list(dir) == Names({"other", "two"}));
	close_file(file);
	evict_all();
	CHECK(contents(dir, "two") == "still unsaved");
	file = open_file(dir, "two");
	CHECK(remove_entry(dir, "two") == B_OK);
	CHECK(get_vnode_removed(&sVolume, id, &removed) == B_OK && removed);
	close_file(file);
	CHECK(list(dir) == Names({"other"}));

	sTest = "replace one of two names";
	id = make_file(dir, "one", "for the other name");
	CHECK(test_link(sVolume.private_volume, id, other, "keeps") == 0);
	make_file(dir, "new", "new data");
	CHECK(rename_entry(dir, "new", dir, "one") == B_OK);
	evict_all();
	CHECK(contents(other, "keeps") == "for the other name");
	CHECK(contents(dir, "one") == "new data");
	CHECK(list(dir) == Names({"one", "other"}));

	sTest = "a short name is not a second one";
	id = make_file(dir, "A long name.text", "short");
	CHECK(test_short_name(sVolume.private_volume, id, dir, "ALONGN~1.TEX") == 0);
	evict_all();
	file = open_file(dir, "A long name.text");
	CHECK(remove_entry(dir, "A long name.text") == B_OK);
	CHECK(get_vnode_removed(&sVolume, id, &removed) == B_OK && removed);
	CHECK(read_file(file) == "short");
	close_file(file);
	CHECK(list(dir) == Names({"one", "other"}));

	sTest = "a removal that fails";
	id = make_file(dir, "file", "not removed");
	gFailDelete = 1;
	CHECK(remove_entry(dir, "file") != B_OK);
	CHECK(gFailDelete == 0);
	CHECK(list(dir) == Names({"file", "one", "other"}));
	evict_all();
	CHECK(contents(dir, "file") == "not removed");
	CHECK(lookup(dir, "file") == id);

	// the calls: the name that is replaced, the old name
	for (int call = 1; call <= 2; call++) {
		sTest = "a replacement that fails while removing";
		make_file(dir, "new", "new unsaved");
		id = make_file(dir, "target", "old unsaved");
		sRemovedNames.clear();
		gFailDelete = call;
		CHECK(rename_entry(dir, "new", dir, "target") != B_OK);
		CHECK(gFailDelete == 0);
		CHECK(sRemovedNames.empty());
		CHECK(list(dir) == Names({"file", "new", "one", "other", "target"}));
		evict_all();
		CHECK(contents(dir, "target") == "old unsaved");
		CHECK(contents(dir, "new") == "new unsaved");
		CHECK(lookup(dir, "target") == id);
		CHECK(remove_entry(dir, "new") == B_OK);
		CHECK(remove_entry(dir, "target") == B_OK);
	}

	// the calls: the name for the time, the new name
	for (int call = 1; call <= 2; call++) {
		sTest = "a replacement that fails while adding";
		make_file(dir, "new", "new unsaved");
		id = make_file(dir, "target", "old unsaved");
		gFailLink = call;
		CHECK(rename_entry(dir, "new", dir, "target") != B_OK);
		CHECK(gFailLink == 0);
		CHECK(list(dir) == Names({"file", "new", "one", "other", "target"}));
		evict_all();
		CHECK(contents(dir, "target") == "old unsaved");
		CHECK(contents(dir, "new") == "new unsaved");
		CHECK(remove_entry(dir, "new") == B_OK);
		CHECK(remove_entry(dir, "target") == B_OK);
	}

	sTest = "a move that fails";
	gFailDelete = 1;
	CHECK(rename_entry(dir, "file", other, "file") != B_OK);
	CHECK(list(other) == Names({"keeps", "two"}));
	CHECK(contents(dir, "file") == "not removed");

	sTest = "a removed file gets a name again";
	id = make_file(dir, "back", "unsaved again");
	file = open_file(dir, "back");
	CHECK(remove_entry(dir, "back") == B_OK);
	std::string hidden;
	for (const std::string& name : list(dir)) {
		if (name[0] == '.')
			hidden = name;
	}
	CHECK(rename_entry(dir, hidden.c_str(), dir, "back") == B_OK);
	close_file(file);
	evict_all();
	CHECK(contents(dir, "back") == "unsaved again");
	CHECK(list(dir) == Names({"back", "file", "one", "other"}));

	sTest = "remove the hidden name";
	file = open_file(dir, "back");
	CHECK(remove_entry(dir, "back") == B_OK);
	for (const std::string& name : list(dir)) {
		if (name[0] == '.')
			CHECK(remove_entry(dir, name.c_str()) == B_OK);
	}
	CHECK(read_file(file) == "unsaved again");
	close_file(file);
	CHECK(list(dir) == Names({"file", "one", "other"}));

	evict_all();
	sKeepUnsaved = false;
}


struct Eviction {
	ino_t		id;
	bigtime_t	delay;
};


static void*
evict_thread(void* _eviction)
{
	Eviction* eviction = (Eviction*)_eviction;
	evict(eviction->id, eviction->delay);
	return NULL;
}


// Does something while a vnode is on its way out, and needs the volume for that.
template<typename Do>
static void
while_evicting(ino_t id, Do something)
{
	Eviction eviction = {id, 60000};
	pthread_t thread;
	pthread_create(&thread, NULL, &evict_thread, &eviction);
	usleep(10000);
	something();
	pthread_join(thread, NULL);
}


static void
test_busy()
{
	sTest = "remove a file that is being evicted";
	ino_t dir = make_dir(kRoot, "e");
	ino_t id = make_file(dir, "file", "1");
	make_file(dir, "stays", "2");
	sRemovedNames.clear();
	while_evicting(id, [&] { CHECK(remove_entry(dir, "file") == B_OK); });
	CHECK(list(dir) == Names({"stays"}));
	CHECK(sRemovedNames.size() == 1);

	sTest = "replace a file that is being evicted";
	id = make_file(dir, "old", "old data");
	make_file(dir, "new", "new data");
	while_evicting(id,
		[&] { CHECK(rename_entry(dir, "new", dir, "old") == B_OK); });
	CHECK(contents(dir, "old") == "new data");
	CHECK(list(dir) == Names({"old", "stays"}));

	sTest = "rename a file that is being evicted";
	id = lookup(dir, "old");
	while_evicting(id,
		[&] { CHECK(rename_entry(dir, "old", dir, "renamed") == B_OK); });
	CHECK(list(dir) == Names({"renamed", "stays"}));

	sTest = "move below a folder that is being evicted";
	ino_t above = make_dir(dir, "above");
	ino_t below = make_dir(above, "below");
	while_evicting(above,
		[&] { CHECK(rename_entry(kRoot, "e", below, "e") == B_BAD_VALUE); });

	sTest = "three vnodes on their way out, one after the other";
	ino_t source = make_file(dir, "source", "moved");
	ino_t target = make_file(below, "target", "replaced");
	pthread_t threads[3];
	Eviction evictions[3] = {{above, 60000}, {source, 120000}, {target, 180000}};
	for (int i = 0; i < 3; i++)
		pthread_create(&threads[i], NULL, &evict_thread, &evictions[i]);
	usleep(10000);
	CHECK(rename_entry(dir, "source", below, "target") == B_OK);
	for (int i = 0; i < 3; i++)
		pthread_join(threads[i], NULL);
	CHECK(contents(below, "target") == "moved");
	CHECK(remove_entry(below, "target") == B_OK);
	CHECK(remove_entry(above, "below", true) == B_OK);
	CHECK(remove_entry(dir, "above", true) == B_OK);

	sTest = "others go on while a removal waits";
	ino_t slow = make_file(dir, "slow", "3");
	Eviction eviction = {slow, 400000};
	pthread_t evicting, removing;
	pthread_create(&evicting, NULL, &evict_thread, &eviction);
	usleep(20000);
	pthread_create(&removing, NULL, [](void* _dir) -> void* {
			CHECK(remove_entry(*(ino_t*)_dir, "slow") == B_OK);
			return NULL;
		}, &dir);
	usleep(50000);
	const bigtime_t start = system_time();
	CHECK(contents(dir, "stays") == "2");
	CHECK(system_time() - start < 200000);
	pthread_join(removing, NULL);
	pthread_join(evicting, NULL);
	CHECK(list(dir) == Names({"renamed", "stays"}));

	sTest = "look up a file that is being evicted";
	while_evicting(id, [&] { CHECK(lookup(dir, "renamed") == id); });
}


static void
test_user_memory()
{
	sTest = "memory of a program";
	ino_t dir = make_dir(kRoot, "f");
	make_file(dir, "file", "");
	File file = open_file(dir, "file");

	std::string data;
	for (size_t i = 0; data.size() < 300001; i++)
		data += std::to_string(i) + " ";
	data.resize(300001);
	user_memcpy(sUser + 3, data.data(), data.size());
	sUserCopies = 0;
	size_t size = data.size();
	CHECK(file.vnode->ops->write(&sVolume, file.vnode, file.cookie, 77,
		sUser + 3, &size) == B_OK && size == data.size());
	CHECK(sUserCopies >= 5);

	std::string zeros(kUserSize, '\0');
	user_memcpy(sUser, zeros.data(), zeros.size());
	size = 400000;
	CHECK(file.vnode->ops->read(&sVolume, file.vnode, file.cookie, 77,
		sUser + 9, &size) == B_OK && size == data.size());
	std::string back(size, '\0');
	user_memcpy(&back[0], sUser + 9, size);
	CHECK(back == data);

	std::string whole = read_file(file);
	CHECK(whole.size() == data.size() + 77);
	CHECK(whole.substr(77) == data);

	// what the file cache asks for can be longer than the file
	iovec vec = {sUser, 200000};
	size = 200000;
	CHECK(file.vnode->ops->read_pages(&sVolume, file.vnode, NULL, 200000, &vec,
		1, &size) == B_OK && size == whole.size() - 200000);
	size = 4096;
	CHECK(file.vnode->ops->read_pages(&sVolume, file.vnode, NULL, 1000000, &vec,
		1, &size) == B_BAD_VALUE && size == 0);
	CHECK(file.vnode->ops->read_pages(&sVolume, file.vnode, NULL, -1, &vec,
		1, &size) == B_OK || size == 0);

	sTest = "a bad address";
	sUserIsBad = true;
	size = 100;
	CHECK(file.vnode->ops->write(&sVolume, file.vnode, file.cookie, 0, sUser,
		&size) == B_BAD_ADDRESS);
	size = 100;
	CHECK(file.vnode->ops->read(&sVolume, file.vnode, file.cookie, 0, sUser,
		&size) == B_BAD_ADDRESS);
	sUserIsBad = false;
	CHECK(read_file(file) == whole);
	close_file(file);
}


static void
test_unmounting()
{
	sKeepUnsaved = true;
	sTest = "a forced unmount during an operation";
	ino_t dir = make_dir(kRoot, "h");
	ino_t other = make_dir(dir, "other");

	// Each needs a vnode that nobody else uses, with data that is not saved.
	make_file(dir, "one", "one unsaved");
	sUnmounting = true;
	CHECK(rename_entry(dir, "one", dir, "moved") == B_OK);
	sUnmounting = false;
	CHECK(contents(dir, "moved") == "one unsaved");

	make_file(dir, "new", "new unsaved");
	ino_t id = make_file(dir, "two", "two unsaved");
	CHECK(test_link(sVolume.private_volume, id, other, "keeps") == 0);
	sUnmounting = true;
	CHECK(rename_entry(dir, "new", dir, "two") == B_OK);
	sUnmounting = false;
	CHECK(contents(dir, "two") == "new unsaved");
	CHECK(contents(other, "keeps") == "two unsaved");

	id = make_file(dir, "three", "three unsaved");
	CHECK(test_link(sVolume.private_volume, id, other, "three") == 0);
	sUnmounting = true;
	CHECK(remove_entry(dir, "three") == B_OK);
	sUnmounting = false;
	CHECK(contents(other, "three") == "three unsaved");

	for (int call = 1; call <= 2; call++) {
		make_file(dir, "new", "new unsaved");
		make_file(dir, "target", "old unsaved");
		sUnmounting = true;
		gFailDelete = call;
		CHECK(rename_entry(dir, "new", dir, "target") != B_OK);
		sUnmounting = false;
		CHECK(contents(dir, "new") == "new unsaved");
		CHECK(contents(dir, "target") == "old unsaved");
		sUnmounting = true;
		CHECK(rename_entry(dir, "new", dir, "target") == B_OK);
		sUnmounting = false;
		CHECK(contents(dir, "target") == "new unsaved");
		sUnmounting = true;
		CHECK(remove_entry(dir, "target") == B_OK);
		sUnmounting = false;
	}

	make_file(dir, "file", "not a folder");
	sUnmounting = true;
	CHECK(remove_entry(dir, "file", true) == B_NOT_A_DIRECTORY);
	CHECK(rename_entry(dir, "other", dir, "file") == B_NOT_A_DIRECTORY);
	CHECK(make_dir(dir, "made") != (ino_t)-1);
	CHECK(remove_entry(dir, "made", true) == B_OK);
	sUnmounting = false;
	CHECK(contents(dir, "file") == "not a folder");
	CHECK(list(dir) == Names({"file", "moved", "other", "two"}));
	evict_all();
	sKeepUnsaved = false;
}


static void
test_paths()
{
	const std::string longName(200, 'n');
	for (int kind = 0; kind < 2; kind++) {
		sTest = kind == 0 ? "a path of 25 levels" : "a path of 1000 bytes";
		ino_t top = make_dir(kRoot, kind == 0 ? "i" : "j");
		ino_t dir = top;
		for (int level = 0; level < (kind == 0 ? 25 : 5); level++)
			dir = make_dir(dir, kind == 0 ? "x" : longName.c_str());
		make_file(dir, "one", "1");
		make_file(dir, "two", "2");
		make_file(dir, "three", "3");
		make_dir(dir, "folder");
		evict_all();
		CHECK(contents(dir, "one") == "1");
		evict_all();
		CHECK(remove_entry(dir, "one") == B_OK);
		evict_all();
		CHECK(rename_entry(dir, "two", dir, "three") == B_OK);
		evict_all();
		CHECK(rename_entry(dir, "three", top, "up") == B_OK);
		CHECK(contents(top, "up") == "2");
		CHECK(rename_entry(kRoot, kind == 0 ? "i" : "j", dir, "loop")
			== B_BAD_VALUE);
		CHECK(remove_entry(dir, "folder", true) == B_OK);
		CHECK(list(dir).empty());
	}

	sTest = "the name of a vnode";
	char name[64];
	ino_t id = lookup(lookup(kRoot, "i"), "up");
	Vnode* vnode;
	CHECK(get_vnode_etc(id, &vnode, false) == B_OK);
	CHECK(vnode->ops->get_vnode_name(&sVolume, vnode, name, sizeof(name)) == B_OK
		&& strcmp(name, "up") == 0);
	put_vnode_etc(id, false);

	sTest = "replace a file with a name of 255 characters";
	ino_t dir = lookup(kRoot, "j");
	const std::string longest(255, 'l');
	make_file(dir, longest.c_str(), "old");
	CHECK(rename_entry(dir, "up", dir, longest.c_str()) == B_OK);
	CHECK(contents(dir, longest.c_str()) == "2");
}


static void
test_rules()
{
	sTest = "files are not folders";
	ino_t dir = make_dir(kRoot, "k");
	make_file(dir, "file", "a file");
	make_dir(dir, "folder");
	for (int loaded = 0; loaded < 2; loaded++) {
		if (loaded == 0)
			evict_all();
		CHECK(remove_entry(dir, "file", true) == B_NOT_A_DIRECTORY);
		CHECK(remove_entry(dir, "folder") == B_IS_A_DIRECTORY);
		CHECK(rename_entry(dir, "folder", dir, "file") == B_NOT_A_DIRECTORY);
		CHECK(rename_entry(dir, "file", dir, "folder") == B_IS_A_DIRECTORY);
	}
	CHECK(contents(dir, "file") == "a file");
	CHECK(list(dir) == Names({"file", "folder"}));

	sTest = "the files of the volume itself";
	const char* const names[] = {"$MFT", "$Bitmap", "$Extend", "."};
	for (const char* name : names) {
		CHECK(rename_entry(kRoot, name, dir, "taken") != B_OK);
		CHECK(rename_entry(dir, "file", kRoot, name) != B_OK);
		CHECK(remove_entry(kRoot, name) != B_OK);
		CHECK(remove_entry(kRoot, name, true) != B_OK);
	}
	CHECK(rename_entry(dir, "file", 11, "file") == B_NOT_ALLOWED);
	CHECK(rename_entry(11, "$Reparse", dir, "taken") != B_OK);
	CHECK(list(dir) == Names({"file", "folder"}));
	CHECK(remove_entry(dir, "folder", true) == B_OK);

	sTest = "the answer after a failure is not known";
	make_file(dir, "new", "new data");
	make_file(dir, "target", "old data");
	gFailDelete = 2;
	gFailLookup = 1;
	CHECK(rename_entry(dir, "new", dir, "target") != B_OK);
	CHECK(gFailDelete == 0 && gFailLookup == 0);
	evict_all();
	CHECK(contents(dir, "new") == "new data");
	bool found = false;
	for (const std::string& name : list(dir))
		found |= contents(dir, name.c_str()) == "old data";
	CHECK(found);
	for (const std::string& name : list(dir))
		CHECK(remove_entry(dir, name.c_str()) == B_OK);
	CHECK(list(dir).empty());
}


static void
test_short_names()
{
	ino_t dir = make_dir(kRoot, "l");
	const char* const names[] = {"A long name.text", "ALONGN~1.TEX"};
	for (int used = 0; used < 2; used++) {
		for (int action = 0; action < 3; action++) {
			sTest = action == 0 ? "remove a file with a short name"
				: action == 1 ? "move a file with a short name"
				: "replace a file with a short name";
			ino_t id = make_file(dir, names[0], "data");
			CHECK(test_short_name(sVolume.private_volume, id, dir, names[1])
				== 0);
			CHECK(lookup(dir, names[0]) == id);
			CHECK(lookup(dir, names[1]) == id);
			if (action == 0)
				CHECK(remove_entry(dir, names[used]) == B_OK);
			else if (action == 1)
				CHECK(rename_entry(dir, names[used], dir, "moved") == B_OK);
			else {
				make_file(dir, "new", "new data");
				CHECK(rename_entry(dir, "new", dir, names[used]) == B_OK);
			}
			// what the VFS remembers must be what is on the disk
			for (const char* name : names) {
				std::map<std::pair<ino_t, std::string>, ino_t>::iterator entry
					= sEntries.find({dir, name});
				const ino_t remembered = entry == sEntries.end() ? (ino_t)-1
					: entry->second;
				const ino_t real = lookup(dir, name);
				CHECK(remembered == (ino_t)-1 || remembered == real);
				CHECK((real != (ino_t)-1) == (action == 2 && name == names[used]));
			}
			for (const std::string& name : list(dir))
				CHECK(remove_entry(dir, name.c_str()) == B_OK);
		}
	}
}


static void
test_full()
{
	sTest = "no space for a hidden name";
	ino_t dir = make_dir(kRoot, "m");
	gLinkError = ENOSPC;
	make_file(dir, "file", "data");
	gFailLink = 1;
	CHECK(remove_entry(dir, "file") == B_OK);
	CHECK(gFailLink == 0);
	evict_all();
	CHECK(list(dir).empty());

	ino_t id = make_file(dir, "file", "data");
	File file = open_file(dir, "file");
	gFailLink = 1;
	CHECK(remove_entry(dir, "file") == -ENOSPC);
	CHECK(read_file(file) == "data");
	close_file(file);
	sCaches[id].consumers.used = true;
	gFailLink = 1;
	CHECK(remove_entry(dir, "file") == -ENOSPC);
	sCaches[id].consumers.used = false;
	CHECK(contents(dir, "file") == "data");

	// the replaced file has its hidden name by then
	make_file(dir, "new", "new data");
	file = open_file(dir, "file");
	gFailLink = 3;
	CHECK(rename_entry(dir, "new", dir, "file") == B_OK);
	CHECK(gFailLink == 1);
	gFailLink = 0;
	gLinkError = EIO;
	CHECK(read_file(file) == "data");
	close_file(file);
	CHECK(contents(dir, "file") == "new data");
	CHECK(list(dir) == Names({"file"}));

	sTest = "a full disk";
	file = open_file(dir, "file");
	std::string chunk(4 * 1024 * 1024, 'x');
	off_t offset = 0;
	while (chunk.size() >= 4096) {
		size_t size = chunk.size();
		if (file.vnode->ops->write(&sVolume, file.vnode, file.cookie, offset,
				chunk.data(), &size) == B_OK) {
			offset += size;
		} else
			chunk.resize(chunk.size() / 2);
	}
	CHECK(offset > 30 * 1024 * 1024);
	close_file(file);

	Vnode* directory;
	get_vnode_etc(dir, &directory, false);
	std::vector<std::string> names;
	status_t status = B_OK;
	while (names.size() < 100000) {
		const std::string name = std::to_string(names.size())
			+ std::string(100, 'f');
		void* cookie;
		status = directory->ops->create(&sVolume, directory, name.c_str(), O_RDWR,
			0644, &cookie, &id);
		if (status != B_OK)
			break;
		File made = {find_vnode(id), id, cookie};
		close_file(made);
		names.push_back(name);
	}
	put_vnode_etc(dir, false);
	CHECK(status == -ENOSPC);
	printf("full with %zu small files\n", names.size());
	evict_all();
	int refused = 0;
	for (const std::string& name : names)
		refused += remove_entry(dir, name.c_str()) != B_OK;
	CHECK(refused == 0);
	CHECK(remove_entry(dir, "file") == B_OK);
	CHECK(list(dir).empty());
}


// What is written later must fit as well, and the program must hear when it does not.
static void
test_reserved()
{
	sTest = "space for what is written later";
	ino_t dir = make_dir(kRoot, "q");
	make_file(dir, "file", "data");
	struct fs_info before, after;
	CHECK(sVolume.ops->read_fs_info(&sVolume, &before) == B_OK);
	File file = open_file(dir, "file");
	sKeepUnsaved = true;
	const std::string chunk(1024 * 1024, 'x');
	status_t status;
	off_t offset = 0;
	do {
		size_t size = chunk.size();
		status = file.vnode->ops->write(&sVolume, file.vnode, file.cookie, offset,
			chunk.data(), &size);
		if (status == B_OK)
			offset += size;
	} while (status == B_OK && offset < 1024 * 1024 * 1024);
	CHECK(status == -ENOSPC);
	CHECK(offset <= before.free_blocks * before.block_size);
	CHECK(offset > (before.free_blocks - 1024) * before.block_size);

	// a write behind the end that does not fit leaves the size as it was
	struct stat st;
	size_t size = chunk.size();
	CHECK(file.vnode->ops->write(&sVolume, file.vnode, file.cookie,
		offset + 5000000, chunk.data(), &size) == -ENOSPC);
	CHECK(file.vnode->ops->read_stat(&sVolume, file.vnode, &st) == B_OK);
	CHECK(st.st_size == offset);

	// all of it goes to the disk
	sKeepUnsaved = false;
	CHECK(file.vnode->ops->fsync(&sVolume, file.vnode, false) == B_OK);
	char text[16];
	size = sizeof(text);
	CHECK(file.vnode->ops->read(&sVolume, file.vnode, file.cookie, offset - 16,
		text, &size) == B_OK && size == 16 && text[15] == 'x');
	close_file(file);
	evict_all();
	CHECK(remove_entry(dir, "file") == B_OK);
	evict_all();

	// the same for a file that has a hole already
	make_file(dir, "file", "data");
	file = open_file(dir, "file");
	sKeepUnsaved = true;
	offset = 20 * 1024 * 1024;
	CHECK(sVolume.ops->read_fs_info(&sVolume, &before) == B_OK);
	do {
		size = chunk.size();
		status = file.vnode->ops->write(&sVolume, file.vnode, file.cookie, offset,
			chunk.data(), &size);
		if (status == B_OK)
			offset += size;
	} while (status == B_OK && offset < 1024 * 1024 * 1024);
	CHECK(status == -ENOSPC);
	CHECK(offset - 20 * 1024 * 1024 <= before.free_blocks * before.block_size);
	sKeepUnsaved = false;
	CHECK(file.vnode->ops->fsync(&sVolume, file.vnode, false) == B_OK);
	size = sizeof(text);
	CHECK(file.vnode->ops->read(&sVolume, file.vnode, file.cookie, offset - 16,
		text, &size) == B_OK && size == 16 && text[15] == 'x');
	size = sizeof(text);
	CHECK(file.vnode->ops->read(&sVolume, file.vnode, file.cookie,
		10 * 1024 * 1024, text, &size) == B_OK && size == 16 && text[0] == 0);
	close_file(file);
	evict_all();
	CHECK(remove_entry(dir, "file") == B_OK);
	evict_all();
	CHECK(sVolume.ops->read_fs_info(&sVolume, &before) == B_OK);

	// a hole stays a hole, and is empty
	make_file(dir, "file", "data");
	file = open_file(dir, "file");
	size = 4;
	CHECK(file.vnode->ops->write(&sVolume, file.vnode, file.cookie,
		20 * 1024 * 1024 + 7, "tail", &size) == B_OK);
	char around[16];
	size = sizeof(around);
	CHECK(file.vnode->ops->read(&sVolume, file.vnode, file.cookie,
		20 * 1024 * 1024 - 5, around, &size) == B_OK && size == 16);
	CHECK(memcmp(around, "\0\0\0\0\0\0\0\0\0\0\0\0tail", 16) == 0);
	CHECK(sVolume.ops->read_fs_info(&sVolume, &after) == B_OK);
	CHECK((before.free_blocks - after.free_blocks) * before.block_size < 65536);
	close_file(file);
	evict_all();
	CHECK(remove_entry(dir, "file") == B_OK);
	CHECK(remove_entry(kRoot, "q", true) == B_OK);
}


// The pages of a deleted file that the page writer still has.
static void
test_deleted_pages()
{
	sTest = "the pages of a deleted file";
	ino_t dir = make_dir(kRoot, "p");
	ino_t id = make_file(dir, "file", "data");
	File file = open_file(dir, "file");
	// the reference of the page writer
	Vnode* vnode;
	CHECK(get_vnode_etc(id, &vnode, false) == B_OK);
	CHECK(remove_entry(dir, "file") == B_OK);

	char text[] = "more";
	const iovec vec = {text, 4};
	size_t size = 4;
	CHECK(vnode->ops->write_pages(&sVolume, vnode, NULL, 0, &vec, 1, &size)
		== B_OK && size == 4);
	char read[5] = "";
	const iovec readVec = {read, 4};
	CHECK(vnode->ops->read_pages(&sVolume, vnode, NULL, 0, &readVec, 1, &size)
		== B_OK);
	// a program still had it open
	CHECK(strcmp(read, "more") == 0);
	close_file(file);

	sCaches[id].areas.used = true;
	strcpy(text, "maps");
	CHECK(vnode->ops->write_pages(&sVolume, vnode, NULL, 0, &vec, 1, &size)
		== B_OK);
	CHECK(vnode->ops->read_pages(&sVolume, vnode, NULL, 0, &readVec, 1, &size)
		== B_OK);
	CHECK(strcmp(read, "maps") == 0);
	sCaches[id].areas.used = false;

	strcpy(text, "gone");
	size = 4;
	CHECK(vnode->ops->write_pages(&sVolume, vnode, NULL, 0, &vec, 1, &size)
		== B_OK && size == 4);
	CHECK(vnode->ops->read_pages(&sVolume, vnode, NULL, 0, &readVec, 1, &size)
		== B_OK);
	CHECK(strcmp(read, "maps") == 0);
	void* cookie;
	CHECK(vnode->ops->open(&sVolume, vnode, O_RDONLY, &cookie)
		== B_ENTRY_NOT_FOUND);
	const Names hidden = list(dir);
	CHECK(hidden.size() == 1);
	CHECK(rename_entry(dir, hidden.begin()->c_str(), dir, "back")
		== B_ENTRY_NOT_FOUND);
	put_vnode_etc(id, false);
	CHECK(list(dir).empty());
	CHECK(remove_entry(kRoot, "p", true) == B_OK);
}


static void
test_last_review()
{
	sTest = "a hidden name that somebody looked up";
	ino_t dir = make_dir(kRoot, "n");
	ino_t id = make_file(dir, "file", "data");
	File file = open_file(dir, "file");
	CHECK(remove_entry(dir, "file") == B_OK);
	Names names = list(dir);
	CHECK(names.size() == 1);
	const std::string ghost = names.empty() ? "" : *names.begin();
	CHECK(lookup(dir, ghost.c_str()) == id);
	CHECK(sEntries.count({dir, ghost}) == 1);
	close_file(file);
	CHECK(list(dir).empty());
	CHECK(sEntries.count({dir, ghost}) == 0);

	sTest = "a file with the name that means no hidden name";
	const char* const last = ".ghost-ntfs-3g-18446744073709551615";
	make_file(dir, last, "last");
	file = open_file(dir, last);
	CHECK(remove_entry(dir, last) == B_OK);
	CHECK(lookup(dir, last) == (ino_t)-1);
	CHECK(read_file(file) == "last");
	close_file(file);
	CHECK(list(dir).empty());

	sTest = "removed, and an error all the same";
	gLinkError = ENOSPC;
	id = make_file(dir, "file", "data");
	gFailLink = 1;
	gFailAfterDelete = 1;
	CHECK(remove_entry(dir, "file") != B_OK);
	CHECK(gFailLink == 0 && gFailAfterDelete == 0);
	CHECK(find_vnode(id) == NULL);
	CHECK(list(dir).empty());
	id = make_dir(dir, "folder");
	gFailAfterDelete = 1;
	CHECK(remove_entry(dir, "folder", true) != B_OK);
	CHECK(find_vnode(id) == NULL);
	CHECK(list(dir).empty());
	make_file(dir, "again", "again");
	CHECK(contents(dir, "again") == "again");
	CHECK(remove_entry(dir, "again") == B_OK);

	// the short name goes first, and then the long one cannot be removed
	sTest = "half removed";
	sKeepUnsaved = true;
	id = make_file(dir, "A long name.text", "unsaved");
	CHECK(test_short_name(sVolume.private_volume, id, dir, "ALONGN~1.TEX") == 0);
	gFailLink = 1;
	gFailIndexRemove = 2;
	CHECK(remove_entry(dir, "ALONGN~1.TEX") != B_OK);
	CHECK(gFailLink == 0 && gFailIndexRemove == 0);
	gLinkError = EIO;
	evict_all();
	sKeepUnsaved = false;
	// It stays: the library cannot remove a long name that lost its short one.
	CHECK(find_vnode(id) == NULL);
	CHECK(contents(dir, "A long name.text") == "unsaved");

	sTest = "ask for a name during renames";
	id = make_file(dir, "first", "data");
	Vnode* vnode;
	CHECK(get_vnode_etc(id, &vnode, false) == B_OK);
	std::atomic<bool> done(false);
	std::atomic<int> wrong(0);
	std::thread reader([&]() {
		while (!done) {
			char name[64];
			if (vnode->ops->get_vnode_name(&sVolume, vnode, name, sizeof(name))
					!= B_OK
				|| (strcmp(name, "first") != 0 && strcmp(name, "second") != 0))
				wrong++;
		}
	});
	for (int i = 0; i < 300; i++) {
		CHECK(rename_entry(dir, i % 2 == 0 ? "first" : "second", dir,
			i % 2 == 0 ? "second" : "first") == B_OK);
	}
	done = true;
	reader.join();
	CHECK(wrong == 0);
	put_vnode_etc(id, false);
	CHECK(remove_entry(dir, "first") == B_OK);
}


int
main(int, char** args)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	sUser = (char*)mmap(NULL, kUserSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS,
		-1, 0);
	signal(SIGSEGV, &segment_violation);

	sImage = args[1];
	if (mkntfs_main(sImage, "test") != 0) {
		printf("mkntfs failed\n");
		return 2;
	}
	mount_volume();

	struct {
		const char*	name;
		void		(*run)();
	} tests[] = {
		{"memory", &test_not_in_memory},
		{"folders", &test_folders},
		{"open", &test_open},
		{"names", &test_two_names},
		{"unsaved", &test_unsaved},
		{"busy", &test_busy},
		{"user", &test_user_memory},
		{"unmount", &test_unmounting},
		{"paths", &test_paths},
		{"rules", &test_rules},
		{"short", &test_short_names},
		{"full", &test_full},
		{"deleted", &test_deleted_pages},
		{"space", &test_reserved},
		{"last", &test_last_review},
	};
	int ran = 0;
	for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
		if (args[2] != NULL && strcmp(args[2], tests[i].name) != 0)
			continue;
		tests[i].run();
		ran++;
	}

	if (args[2] == NULL) {
		sTest = "after mounting again";
		unmount_volume();
		mount_volume();
		CHECK(list(kRoot) == Names({"a", "b", "c", "d", "e", "f", "g", "h", "i",
			"j", "k", "l", "m", "n"}));
		CHECK(contents(lookup(kRoot, "a"), "same") == "299");
		CHECK(contents(lookup(kRoot, "e"), "renamed") == "new data");
		CHECK(contents(lookup(kRoot, "e"), "stays") == "2");
		CHECK(contents(lookup(kRoot, "f"), "file").size() == 300078);
		CHECK(contents(lookup(kRoot, "g"), "file") == "not removed");
		CHECK(contents(lookup(kRoot, "n"), "A long name.text") == "unsaved");
	}
	unmount_volume();

	if (ran == 0) {
		printf("no such test\n");
		return 2;
	}
	printf("%d parts, %d failures\n", ran, sFailures);
	return sFailures == 0 ? 0 : 1;
}
