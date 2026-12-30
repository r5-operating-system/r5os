// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// What the NTFS driver needs of R5's kernel, for scripts/test-ntfs.sh. Every
// kernel header it includes is this file.
#ifndef NTFS_HOST_H
#define NTFS_HOST_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

typedef int32_t status_t, int32, partition_id, disk_job_id;
typedef uint32_t uint32;
typedef uint8_t uint8;
typedef uint64_t uint64;
typedef int64_t int64, bigtime_t;

enum {
	B_OK = 0,
	B_ERROR = -1,
	B_GENERAL_ERROR_BASE = -100000,
	B_NO_INIT, B_BAD_TYPE, B_UNSUPPORTED, B_NOT_SUPPORTED, B_BUFFER_OVERFLOW,
	B_DEV_INVALID_IOCTL, B_READ_ONLY_DEVICE,
	B_BAD_VALUE = -EINVAL,
	B_NO_MEMORY = -ENOMEM,
	B_IO_ERROR = -EIO,
	B_BUSY = -EBUSY,
	B_INTERRUPTED = -EINTR,
	B_ENTRY_NOT_FOUND = -ENOENT,
	B_NOT_ALLOWED = -EPERM,
	B_BAD_ADDRESS = -EFAULT,
	B_IS_A_DIRECTORY = -EISDIR,
	B_NOT_A_DIRECTORY = -ENOTDIR
};

#define B_PAGE_SIZE 4096
#define B_PATH_NAME_LENGTH 1024
#define B_FILE_NAME_LENGTH 256
#define B_GET_PATH_FOR_DEVICE 0x1001
#define B_FLUSH_DRIVE_CACHE 0x1002
#define B_GET_GEOMETRY 0x1003
#define B_GET_PARTITION_INFO 0x1004
#define O_NOCACHE 0x40000000
#define O_RWMASK O_ACCMODE
#define ACCESSPERMS 0777
#define B_COUNT_OF(a) (sizeof(a) / sizeof(a[0]))
#define min_c(a, b) ((a) > (b) ? (b) : (a))

typedef struct {
	uint32_t bytes_per_sector, sectors_per_track, cylinder_count, head_count;
} device_geometry;
typedef struct {
	off_t offset, size;
} partition_info;

#ifdef __cplusplus
extern "C" {
#endif

void panic(const char* format, ...);
void dprintf_kernel(const char* format, ...);
#define dprintf dprintf_kernel

#ifdef __cplusplus
}

#define read_pos(fd, offset, buffer, size) pread(fd, buffer, size, offset)

#define B_PRId32 "d"
#define B_PRIu32 "u"
#define B_PRIu64 "lu"
#define B_PRIdINO "ld"
#define B_PRIdOFF "ld"
#define B_PRIuSIZE "zu"

enum {
	B_STAT_MODE = 1, B_STAT_UID = 2, B_STAT_GID = 4, B_STAT_SIZE = 8,
	B_STAT_ACCESS_TIME = 16, B_STAT_MODIFICATION_TIME = 32,
	B_STAT_CREATION_TIME = 64, B_STAT_CHANGE_TIME = 128,
	B_STAT_INTERIM_UPDATE = 4096
};
enum { B_FS_IS_PERSISTENT = 1, B_FS_IS_READONLY = 2, FS_WRITE_FSINFO_NAME = 1 };
enum { B_MOUNT_READ_ONLY = 1 };
enum {
	B_PARTITION_VALID = 0, B_PARTITION_FILE_SYSTEM = 1,
	B_DISK_SYSTEM_IS_FILE_SYSTEM = 1, B_DISK_SYSTEM_SUPPORTS_INITIALIZING = 2,
	B_DISK_SYSTEM_SUPPORTS_CONTENT_NAME = 4, B_DISK_SYSTEM_SUPPORTS_WRITING = 8
};
#define B_CURRENT_FS_API_VERSION "/v1"

struct fs_info {
	uint32 flags;
	off_t block_size, io_size, total_blocks, free_blocks;
	char volume_name[B_FILE_NAME_LENGTH], fsh_name[64];
};
struct partition_data {
	int32 status, flags;
	off_t content_size;
	uint32 block_size;
	char* content_name;
};

struct dirent {
	dev_t d_dev;
	ino_t d_ino;
	unsigned short d_reclen;
	char d_name[1];
};
struct dirent* next_dirent(struct dirent*, size_t, size_t&);

struct fs_volume_ops;
struct fs_vnode_ops;
struct fs_volume {
	dev_t id;
	void* private_volume;
	fs_volume_ops* ops;
};
struct fs_vnode {
	void* private_node;
	fs_vnode_ops* ops;
};
struct io_request;
struct selectsync;

struct fs_volume_ops {
	status_t (*unmount)(fs_volume*);
	status_t (*read_fs_info)(fs_volume*, fs_info*);
	status_t (*write_fs_info)(fs_volume*, const fs_info*, uint32);
	status_t (*sync)(fs_volume*);
	status_t (*get_vnode)(fs_volume*, ino_t, fs_vnode*, int*, uint32*, bool);
};
struct fs_vnode_ops {
	status_t (*lookup)(fs_volume*, fs_vnode*, const char*, ino_t*);
	status_t (*get_vnode_name)(fs_volume*, fs_vnode*, char*, size_t);
	status_t (*put_vnode)(fs_volume*, fs_vnode*, bool);
	status_t (*remove_vnode)(fs_volume*, fs_vnode*, bool);
	bool (*can_page)(fs_volume*, fs_vnode*, void*);
	status_t (*read_pages)(fs_volume*, fs_vnode*, void*, off_t, const iovec*,
		size_t, size_t*);
	status_t (*write_pages)(fs_volume*, fs_vnode*, void*, off_t, const iovec*,
		size_t, size_t*);
	void* io;
	void* cancel_io;
	void* get_file_map;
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

struct module_info {
	const char* name;
	uint32 flags;
	void* std_ops;
};
struct file_system_module_info {
	module_info info;
	const char* short_name;
	const char* pretty_name;
	uint32 flags;
	float (*identify_partition)(int, partition_data*, void**);
	status_t (*scan_partition)(int, partition_data*, void*);
	void (*free_identify_partition_cookie)(partition_data*, void*);
	void* free_partition_content_cookie;
	status_t (*mount)(fs_volume*, const char*, uint32, const char*, ino_t*);
	void* others[13];
	status_t (*initialize)(int, partition_id, const char*, const char*, off_t,
		disk_job_id);
	void* uninitialize;
};

// the kernel's mutex: who holds it may not take it again
struct mutex {
	pthread_mutex_t lock;
	pthread_t holder;
	bool locked;
};
void mutex_init(mutex* lock, const char* name);
void mutex_destroy(mutex* lock);
void mutex_lock(mutex* lock);
void mutex_unlock(mutex* lock);
bool mutex_is_mine(mutex* lock);
#define ASSERT(x) do { if (!(x)) panic("ASSERT %s", #x); } while (0)
#define ASSERT_LOCKED_MUTEX(lock) ASSERT(mutex_is_mine(lock))

class MutexLocker {
public:
	MutexLocker(mutex& lock) : fLock(&lock), fLocked(false) { Lock(); }
	MutexLocker(mutex* lock) : fLock(lock), fLocked(false) { Lock(); }
	~MutexLocker() { Unlock(); }
	void Lock()
	{
		if (fLock != NULL && !fLocked) {
			mutex_lock(fLock);
			fLocked = true;
		}
	}
	void Unlock()
	{
		if (fLocked) {
			mutex_unlock(fLock);
			fLocked = false;
		}
	}
private:
	mutex*	fLock;
	bool	fLocked;
};

static inline int32 atomic_add(int32* value, int32 add)
	{ return __atomic_fetch_add(value, add, __ATOMIC_SEQ_CST); }
static inline int32 atomic_get(int32* value)
	{ return __atomic_load_n(value, __ATOMIC_SEQ_CST); }
static inline void atomic_set(int32* value, int32 to)
	{ __atomic_store_n(value, to, __ATOMIC_SEQ_CST); }

bool is_user_address(const void* address);
#define IS_USER_ADDRESS(x) is_user_address((const void*)(x))
status_t user_memcpy(void* to, const void* from, size_t size);
bigtime_t system_time();
status_t snooze(bigtime_t time);

typedef int32 thread_id;
thread_id find_thread(const char* name);
status_t get_vnode(fs_volume* volume, ino_t id, void** _node);
status_t put_vnode(fs_volume* volume, ino_t id);
status_t remove_vnode(fs_volume* volume, ino_t id);
status_t unremove_vnode(fs_volume* volume, ino_t id);
status_t get_vnode_removed(fs_volume* volume, ino_t id, bool* _removed);
struct vnode;
status_t vfs_get_vnode(dev_t mount, ino_t id, bool canWait,
	struct vnode** _vnode);
void vfs_put_vnode(struct vnode* vnode);

// what the driver looks at to know whether a file is mapped
struct VMCache {
	struct List {
		bool used = false;
		bool IsEmpty() const { return !used; }
	};
	List	areas;
	List	consumers;
	void Lock() {}
	void ReleaseRefAndUnlock() {}
};
status_t vfs_get_vnode_cache(struct vnode* vnode, VMCache** _cache,
	bool allocate);
status_t publish_vnode(fs_volume* volume, ino_t id, void* node,
	fs_vnode_ops* ops, int type, uint32 flags);

void* file_cache_create(dev_t mount, ino_t vnode, off_t size);
void file_cache_delete(void* cache);
status_t file_cache_set_size(void* cache, off_t size);
status_t file_cache_sync(void* cache);
void file_cache_wait_for_removed_pages(void* cache);
status_t file_cache_read(void* cache, off_t offset, void* buffer, size_t* size);
status_t file_cache_write(void* cache, off_t offset, const void* buffer,
	size_t* size);

status_t entry_cache_add(dev_t mount, ino_t dir, const char* name, ino_t id);
status_t entry_cache_remove(dev_t mount, ino_t dir, const char* name);
void notify_entry_created(dev_t, ino_t, const char*, ino_t);
void notify_entry_removed(dev_t, ino_t dir, const char* name, ino_t);
void notify_entry_moved(dev_t, ino_t, const char*, ino_t, const char*, ino_t);
void notify_stat_changed(dev_t, ino_t, ino_t, uint32);

status_t vfs_get_mount_point(dev_t, dev_t*, ino_t*);
status_t vfs_entry_ref_to_path(dev_t, ino_t, const char*, bool, char*, size_t);
void update_disk_device_job_progress(disk_job_id, float);
status_t scan_partition(partition_id);
status_t check_access_permissions(int, mode_t, gid_t, uid_t);
int open_mode_to_access(int openMode);

class DeviceOpener {
public:
	DeviceOpener(const char*, int) {}
	bool IsReadOnly() const { return false; }
};
#endif	// __cplusplus

#endif	// NTFS_HOST_H
