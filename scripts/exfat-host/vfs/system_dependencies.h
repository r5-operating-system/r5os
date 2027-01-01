/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stand-ins for the kernel declarations that the whole exFAT driver needs.
 * Only for scripts/exfat-write-test.sh; vfs_test.cpp has the code.
 */
#ifndef EXFAT_VFS_SYSTEM_DEPENDENCIES_H
#define EXFAT_VFS_SYSTEM_DEPENDENCIES_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <new>
#include <vector>

typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int32_t int32;
typedef int64_t int64;
typedef int32 status_t;
typedef int32 thread_id;
typedef int64 bigtime_t;
typedef uint64 fsblock_t;

// Haiku's are signed, and its struct stat and struct dirent differ.
#define ino_t int64
#define dev_t int32
#define stat r5_stat
#define dirent r5_dirent
#define strlcpy r5_strlcpy
#undef st_atime
#undef st_mtime
#undef st_ctime

struct r5_stat {
	dev_t		st_dev;
	ino_t		st_ino;
	mode_t		st_mode;
	int32		st_nlink;
	uid_t		st_uid;
	gid_t		st_gid;
	off_t		st_size;
	int32		st_blksize;
	timespec	st_atim;
	timespec	st_mtim;
	timespec	st_ctim;
	timespec	st_crtim;
	uint32		st_type;
	int64		st_blocks;
};

struct r5_dirent {
	dev_t		d_dev;
	ino_t		d_ino;
	uint16		d_reclen;
	char		d_name[1];
};

#define _PACKED __attribute__((packed))
#define B_PRId32 "d"
#define B_PRIu32 "u"
#define B_PRId64 "ld"
#define B_PRIu64 "lu"
#define B_PRIdOFF "ld"
#define B_PRIdINO "ld"
#define B_COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#define B_PAGE_SIZE 4096
#define B_FILE_NAME_LENGTH 256
#define DEV_BSIZE 512
#define OFF_MAX INT64_MAX
#define O_RWMASK O_ACCMODE
#undef O_NOCACHE
#define O_NOCACHE O_DIRECT

enum {
	B_OK = 0,
	B_NO_MEMORY = -1000,
	B_IO_ERROR,
	B_BAD_VALUE,
	B_BAD_DATA,
	B_BAD_ADDRESS,
	B_ENTRY_NOT_FOUND,
	B_NAME_NOT_FOUND,
	B_NAME_TOO_LONG,
	B_BUFFER_OVERFLOW,
	B_NOT_ALLOWED,
	B_FILE_EXISTS,
	B_NOT_A_DIRECTORY,
	B_IS_A_DIRECTORY,
	B_DIRECTORY_NOT_EMPTY,
	B_DEVICE_FULL,
	B_READ_ONLY_DEVICE,
	B_ERROR,
	B_NO_INIT,
	B_BUSY,
	B_FILE_ERROR,
	B_UNSUPPORTED,
	B_NOT_SUPPORTED,
	B_DEV_INVALID_IOCTL,
	B_DEV_NO_MEDIA,
	B_DEV_NOT_READY,
	B_DEV_MEDIA_CHANGED,
	B_DEV_WRITE_ERROR,
	B_DEV_READ_ERROR,
	B_INTERRUPTED,
	B_TIMED_OUT
};

enum {
	B_STAT_MODE = 1, B_STAT_UID = 2, B_STAT_GID = 4, B_STAT_SIZE = 8,
	B_STAT_ACCESS_TIME = 16, B_STAT_MODIFICATION_TIME = 32,
	B_STAT_CREATION_TIME = 64, B_STAT_CHANGE_TIME = 128
};

// Haiku's node types that Utility.h names.
enum {
	S_STR_INDEX = 1 << 20, S_INT_INDEX = 1 << 21, S_UINT_INDEX = 1 << 22,
	S_LONG_LONG_INDEX = 1 << 23, S_ULONG_LONG_INDEX = 1 << 24,
	S_FLOAT_INDEX = 1 << 25, S_DOUBLE_INDEX = 1 << 26, S_ATTR_DIR = 1 << 27,
	S_ATTR = 1 << 28, S_INDEX_DIR = 1 << 29
};

#define B_MOUNT_READ_ONLY 1
#define B_FS_IS_PERSISTENT 2
#define B_FS_IS_READONLY 1
#define B_FLUSH_DRIVE_CACHE 77
#define B_PARTITION_VALID 0
#define B_PARTITION_FILE_SYSTEM 1
#define B_CURRENT_FS_API_VERSION "/v1"

#define B_LENDIAN_TO_HOST_INT16(x) (x)
#define B_LENDIAN_TO_HOST_INT32(x) (x)
#define B_LENDIAN_TO_HOST_INT64(x) (x)
#define B_HOST_TO_LENDIAN_INT16(x) (x)
#define B_HOST_TO_LENDIAN_INT32(x) (x)
#define B_HOST_TO_LENDIAN_INT64(x) (x)


//	#pragma mark - locks
// There is one real thread. While it waits for the page writer, vfs_test.cpp
// does the page writer's work, as thread 8. A lock that cannot be had then is
// a deadlock, and aborts.


[[noreturn]] void test_panic(const char* what);

thread_id find_thread(const char* name);
void* test_malloc(size_t size);
#define malloc(size) test_malloc(size)

void test_unlocked(const char* name);
	// the mutex of that name was given back: others can run now
	// ("rw_lock read": nobody reads any more; "get_vnode" and
	// "block_cache_get": before those look)

struct mutex { bool held; const char* name; };
struct rw_lock { int readers; int writers; thread_id writer; };

inline void mutex_init(mutex* lock, const char* name)
{
	lock->held = false;
	lock->name = name;
}
inline void mutex_destroy(mutex* lock) { lock->held = false; }
inline void mutex_lock(mutex* lock)
{
	if (lock->held)
		test_panic("mutex: deadlock");
	lock->held = true;
}
inline status_t mutex_trylock(mutex* lock)
{
	if (lock->held)
		return EWOULDBLOCK;
	lock->held = true;
	return B_OK;
}
inline void mutex_unlock(mutex* lock)
{
	if (!lock->held)
		test_panic("mutex: not held");
	lock->held = false;
	test_unlocked(lock->name);
}

inline void rw_lock_init(rw_lock* lock, const char*)
{
	lock->readers = lock->writers = 0;
}
inline void rw_lock_destroy(rw_lock* lock)
{
	if (lock->readers != 0 || lock->writers != 0)
		test_panic("rw_lock: destroyed while held");
}
inline void rw_lock_read_lock(rw_lock* lock)
{
	if (lock->writers > 0 && lock->writer != find_thread(NULL))
		test_panic("rw_lock: another thread has it");
	lock->readers++;
}
inline void rw_lock_read_unlock(rw_lock* lock)
{
	if (lock->readers-- == 0)
		test_panic("rw_lock: not read locked");
	if (lock->readers == 0)
		test_unlocked("rw_lock read");
}
inline void rw_lock_write_lock(rw_lock* lock)
{
	if (lock->readers > 0 && lock->writers == 0)
		test_panic("rw_lock: deadlock");
	if (lock->writers > 0 && lock->writer != find_thread(NULL))
		test_panic("rw_lock: another thread has it");
	lock->writer = find_thread(NULL);
	lock->writers++;
}
inline void rw_lock_write_unlock(rw_lock* lock)
{
	if (lock->writers-- == 0)
		test_panic("rw_lock: not write locked");
}

class MutexLocker {
public:
	MutexLocker(mutex& lock) : fLock(&lock), fLocked(false) { Lock(); }
	MutexLocker(mutex* lock) : fLock(lock), fLocked(false) { Lock(); }
	~MutexLocker() { Unlock(); }
	void Lock() { if (!fLocked) mutex_lock(fLock); fLocked = true; }
	void Unlock() { if (fLocked) mutex_unlock(fLock); fLocked = false; }
	bool IsLocked() const { return fLocked; }
protected:
	MutexLocker(mutex* lock, bool locked) : fLock(lock), fLocked(locked) {}
	mutex*	fLock;
	bool	fLocked;
};

class MutexTryLocker : public MutexLocker {
public:
	MutexTryLocker(mutex* lock) : MutexLocker(lock, mutex_trylock(lock) == B_OK) {}
};

template<typename T> class ObjectDeleter {
public:
	ObjectDeleter(T* object) : fObject(object) {}
	~ObjectDeleter() { delete fObject; }
	void Detach() { fObject = NULL; }
private:
	T*	fObject;
};

inline int32 atomic_add(int32* value, int32 add)
{
	int32 old = *value;
	*value += add;
	return old;
}
inline int32 atomic_or(int32* value, int32 bits)
{
	int32 old = *value;
	*value |= bits;
	return old;
}
inline int32 atomic_get(int32* value) { return *value; }
inline void atomic_set(int32* value, int32 to) { *value = to; }
inline int64 atomic_add64(int64* value, int64 add)
{
	int64 old = *value;
	*value += add;
	return old;
}
inline int64 atomic_get64(int64* value) { return *value; }
inline void atomic_set64(int64* value, int64 to) { *value = to; }


//	#pragma mark - trees, as a sorted vector


template<typename Node> struct SplayTreeLink { Node* left; Node* right; };

template<typename Definition> class SplayTree {
public:
	typedef typename Definition::KeyType Key;
	typedef typename Definition::NodeType Node;

	Node* Lookup(const Key& key) const
	{
		for (Node* node : fNodes) {
			if (Definition::Compare(key, node) == 0)
				return node;
		}
		return NULL;
	}
	bool Insert(Node* node)
	{
		Key key = Definition::GetKey(node);
		size_t at = 0;
		while (at < fNodes.size() && Definition::Compare(key, fNodes[at]) > 0)
			at++;
		if (at < fNodes.size() && Definition::Compare(key, fNodes[at]) == 0)
			return false;
		fNodes.insert(fNodes.begin() + at, node);
		return true;
	}
	bool Remove(Node* node)
	{
		auto found = std::find(fNodes.begin(), fNodes.end(), node);
		if (found == fNodes.end())
			return false;
		fNodes.erase(found);
		return true;
	}
	Node* FindMin() const { return fNodes.empty() ? NULL : fNodes[0]; }

protected:
	std::vector<Node*> fNodes;
};

template<typename Definition>
class IteratableSplayTree : public SplayTree<Definition> {
public:
	typedef typename Definition::KeyType Key;
	typedef typename Definition::NodeType Node;

	class Iterator {
	public:
		Iterator(std::vector<Node*>* nodes, size_t at)
			: fNodes(nodes), fAt(at) {}
		Node* Next()
			{ return fAt < fNodes->size() ? (*fNodes)[fAt++] : NULL; }
	private:
		std::vector<Node*>*	fNodes;
		size_t				fAt;
	};

	Iterator GetIterator() { return Iterator(&this->fNodes, 0); }
	Iterator GetIterator(const Key& key, bool greater, bool orEqual)
	{
		if (!greater)
			test_panic("only the greater iterator is here");
		size_t at = 0;
		while (at < this->fNodes.size()) {
			int compare = Definition::Compare(key, this->fNodes[at]);
			if (compare < 0 || (compare == 0 && orEqual))
				break;
			at++;
		}
		return Iterator(&this->fNodes, at);
	}
};


//	#pragma mark - files and volumes


struct file_io_vec { off_t offset; off_t length; };
struct io_request;
struct fs_vnode_ops;
struct fs_volume_ops;
struct fs_volume {
	dev_t			id;
	void*			private_volume;
	fs_volume_ops*	ops;
};
struct fs_vnode { void* private_node; fs_vnode_ops* ops; };
struct fs_info {
	uint32	flags;
	off_t	block_size;
	off_t	io_size;
	off_t	total_blocks;
	off_t	free_blocks;
	char	volume_name[B_FILE_NAME_LENGTH];
	char	fsh_name[64];
};
struct partition_data {
	int32	status;
	uint32	flags;
	off_t	content_size;
	uint32	block_size;
	char*	content_name;
};

struct fs_volume_ops {
	status_t (*unmount)(fs_volume*);
	status_t (*read_fs_info)(fs_volume*, fs_info*);
	void* write_fs_info;
	status_t (*sync)(fs_volume*);
	status_t (*get_vnode)(fs_volume*, ino_t, fs_vnode*, int*, uint32*, bool);
};

struct fs_vnode_ops {
	status_t (*lookup)(fs_volume*, fs_vnode*, const char*, ino_t*);
	void* get_vnode_name;
	status_t (*put_vnode)(fs_volume*, fs_vnode*, bool);
	status_t (*remove_vnode)(fs_volume*, fs_vnode*, bool);
	bool (*can_page)(fs_volume*, fs_vnode*, void*);
	status_t (*read_pages)(fs_volume*, fs_vnode*, void*, off_t, const iovec*,
		size_t, size_t*);
	status_t (*write_pages)(fs_volume*, fs_vnode*, void*, off_t, const iovec*,
		size_t, size_t*);
	void* io;
	void* cancel_io;
	status_t (*get_file_map)(fs_volume*, fs_vnode*, off_t, size_t,
		file_io_vec*, size_t*);
	status_t (*ioctl)(fs_volume*, fs_vnode*, void*, uint32, void*, size_t);
	void* set_flags;
	void* select;
	void* deselect;
	status_t (*fsync)(fs_volume*, fs_vnode*, bool);
	status_t (*read_symlink)(fs_volume*, fs_vnode*, char*, size_t*);
	void* create_symlink;
	void* link;
	status_t (*unlink)(fs_volume*, fs_vnode*, const char*);
	status_t (*rename)(fs_volume*, fs_vnode*, const char*, fs_vnode*,
		const char*);
	status_t (*access)(fs_volume*, fs_vnode*, int);
	status_t (*read_stat)(fs_volume*, fs_vnode*, struct stat*);
	status_t (*write_stat)(fs_volume*, fs_vnode*, const struct stat*, uint32);
	void* preallocate;
	status_t (*create)(fs_volume*, fs_vnode*, const char*, int, int, void**,
		ino_t*);
	status_t (*open)(fs_volume*, fs_vnode*, int, void**);
	status_t (*close)(fs_volume*, fs_vnode*, void*);
	status_t (*free_cookie)(fs_volume*, fs_vnode*, void*);
	status_t (*read)(fs_volume*, fs_vnode*, void*, off_t, void*, size_t*);
	status_t (*write)(fs_volume*, fs_vnode*, void*, off_t, const void*,
		size_t*);
	status_t (*create_dir)(fs_volume*, fs_vnode*, const char*, int);
	status_t (*remove_dir)(fs_volume*, fs_vnode*, const char*);
	status_t (*open_dir)(fs_volume*, fs_vnode*, void**);
	status_t (*close_dir)(fs_volume*, fs_vnode*, void*);
	status_t (*free_dir_cookie)(fs_volume*, fs_vnode*, void*);
	status_t (*read_dir)(fs_volume*, fs_vnode*, void*, struct dirent*, size_t,
		uint32*);
	status_t (*rewind_dir)(fs_volume*, fs_vnode*, void*);
	void* attributes[15];
};

struct module_info { const char* name; uint32 flags; void* std_ops; };
struct file_system_module_info {
	module_info	info;
	const char*	short_name;
	const char*	pretty_name;
	uint32		flags;
	float (*identify_partition)(int, partition_data*, void**);
	status_t (*scan_partition)(int, partition_data*, void*);
	void (*free_identify_partition_cookie)(partition_data*, void*);
	void* free_partition_content_cookie;
	status_t (*mount)(fs_volume*, const char*, uint32, const char*, ino_t*);
	void* capabilities;
};


//	#pragma mark - calls, in vfs_test.cpp


#define geteuid test_euid
#define getegid test_egid
#define ioctl test_ioctl
#define read_pos test_read_pos
#define close test_close
#define dprintf test_dprintf

uid_t test_euid();
gid_t test_egid();
int test_ioctl(int fd, uint32 op);
ssize_t test_read_pos(int fd, off_t pos, void* buffer, size_t length);
int test_close(int fd);
void test_dprintf(const char* format, ...);
size_t r5_strlcpy(char* to, const char* from, size_t size);

bool is_user_address(const void* address);
#define IS_USER_ADDRESS(x) is_user_address((const void*)(x))
status_t user_memcpy(void* to, const void* from, size_t size);

status_t read_file_io_vec_pages(int fd, const file_io_vec* fileVecs,
	size_t fileVecCount, const iovec* vecs, size_t vecCount, uint32* _vecIndex,
	size_t* _vecOffset, size_t* _bytes);
status_t write_file_io_vec_pages(int fd, const file_io_vec* fileVecs,
	size_t fileVecCount, const iovec* vecs, size_t vecCount, uint32* _vecIndex,
	size_t* _vecOffset, size_t* _bytes);

status_t block_cache_get_etc(void* cache, off_t block, const void** _data);
status_t block_cache_get_writable_etc(void* cache, off_t block,
	int32 transaction, void** _data);
status_t block_cache_set_dirty(void* cache, off_t block, bool dirty,
	int32 transaction);
void block_cache_put(void* cache, off_t block);
void block_cache_discard(void* cache, off_t block, size_t count);
status_t block_cache_sync(void* cache);
status_t block_cache_sync_etc(void* cache, off_t block, size_t count);
void block_cache_delete(void* cache, bool allowWrites);

void* file_cache_create(dev_t device, ino_t node, off_t size);
void file_cache_delete(void* cache);
void file_cache_enable(void* cache);
status_t file_cache_disable(void* cache);
status_t file_cache_set_size(void* cache, off_t size);
status_t file_cache_sync(void* cache);
status_t file_cache_read(void* cache, off_t pos, void* buffer, size_t* size);
status_t file_cache_write(void* cache, off_t pos, const void* buffer,
	size_t* size);
inline void* file_map_create(dev_t, ino_t, off_t) { return malloc(1); }
inline void file_map_delete(void* map) { free(map); }
inline void file_map_set_size(void*, off_t) {}
inline void file_map_invalidate(void*, off_t, off_t) {}
inline status_t file_map_translate(void*, off_t, size_t, file_io_vec*, size_t*,
	size_t) { return B_ERROR; }

status_t get_vnode(fs_volume* volume, ino_t id, void** node);
status_t put_vnode(fs_volume* volume, ino_t id);
status_t acquire_vnode(fs_volume* volume, ino_t id);
status_t remove_vnode(fs_volume* volume, ino_t id);
status_t publish_vnode(fs_volume* volume, ino_t id, void* node,
	fs_vnode_ops* ops, int type, uint32 flags);

status_t check_access_permissions(int accessMode, mode_t mode, gid_t gid,
	uid_t uid);
status_t check_write_stat_permissions(gid_t gid, uid_t uid, mode_t mode,
	uint32 mask, const struct stat* stat);

ssize_t utf16le_to_utf8(const uint16* source, size_t units, char* target,
	size_t targetLength);
time_t real_time_clock();
inline int32 get_timezone_offset() { return 0; }
bigtime_t system_time();

inline bool io_request_is_write(io_request*) { return false; }
inline void notify_io_request(io_request*, status_t) {}
template<typename A, typename B>
status_t do_iterative_fd_io(int, io_request*, A, B, void*) { return B_ERROR; }

inline void notify_stat_changed(dev_t, ino_t, ino_t, uint32) {}
inline void notify_entry_created(dev_t, ino_t, const char*, ino_t) {}
inline void notify_entry_removed(dev_t, ino_t, const char*, ino_t) {}
inline void notify_entry_moved(dev_t, ino_t, const char*, ino_t, const char*,
	ino_t) {}

#endif	// EXFAT_VFS_SYSTEM_DEPENDENCIES_H
