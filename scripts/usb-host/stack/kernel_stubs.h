/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for the kernel headers in the host test of the USB bus manager:
 * only what its files use. Semaphores and mutexes are real ones, on pthreads
 * (stack_test.cpp).
 */
#ifndef USB_HOST_KERNEL_STUBS_H
#define USB_HOST_KERNEL_STUBS_H


#include <fcntl.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>

#include <new>


typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int64_t bigtime_t;
typedef int32 status_t;
typedef int32 area_id;
typedef int32 sem_id;
typedef int32 thread_id;
typedef int32 team_id;
typedef uint32 type_code;
typedef unsigned char uchar;
typedef uintptr_t addr_t;
typedef uint64_t phys_addr_t;
typedef uint64_t phys_size_t;
typedef uint64_t generic_addr_t;
typedef uint64_t generic_size_t;

#define B_PRId8 PRId8
#define B_PRIu8 PRIu8
#define B_PRIu16 PRIu16
#define B_PRIx16 PRIx16
#define B_PRId32 PRId32
#define B_PRIu32 PRIu32
#define B_PRIx32 PRIx32
#define B_PRIx64 PRIx64
#define B_PRIdBIGTIME PRId64
#define B_PRIuSIZE "zu"
#define B_PRIxPHYSADDR PRIx64
#define _PACKED __attribute__((packed))
#define _EXPORT
#define B_HOST_IS_LENDIAN 1
#define B_COUNT_OF(a) (sizeof(a) / sizeof(a[0]))
#define min_c(a, b) ((a) > (b) ? (b) : (a))
#define max_c(a, b) ((a) > (b) ? (a) : (b))

enum {
	B_OK = 0, B_ERROR = -1, B_NO_MEMORY = -1000, B_IO_ERROR, B_BAD_VALUE,
	B_BAD_DATA, B_TIMED_OUT, B_CANCELED, B_UNSUPPORTED, B_NOT_SUPPORTED,
	B_NO_INIT, B_BUSY, B_ENTRY_NOT_FOUND, B_BAD_SEM_ID, B_NO_MORE_SEMS,
	B_BAD_ADDRESS, B_BAD_INDEX, B_DEV_INVALID_PIPE, B_DEV_INVALID_IOCTL,
	B_DEV_PENDING, B_DEV_NOT_READY, B_NAME_NOT_FOUND, B_DEV_STALLED,
	B_INTERRUPTED, B_BUFFER_OVERFLOW
};
#define B_GET_DEVICE_NAME 1
#define B_INFINITE_TIMEOUT INT64_MAX
#ifndef ENODEV
#	define ENODEV -2000
#	define EINVAL -2001
#endif
enum {
	B_CAN_INTERRUPT = 1, B_SYSTEM_TIMEBASE = 0, B_JOYSTICK_DRIVER_BASE = 8000,
	B_RELATIVE_TIMEOUT = 8, B_DO_NOT_RESCHEDULE = 2,
	B_RELEASE_IF_WAITING_ONLY = 16, B_LOW_PRIORITY = 5, B_PAGE_SIZE = 4096,
	B_ANY_KERNEL_ADDRESS = 1, B_ANY_ADDRESS = 0, B_32_BIT_CONTIGUOUS = 2,
	B_KERNEL_READ_AREA = 1, B_KERNEL_WRITE_AREA = 2,
	B_MODULE_INIT = 1, B_MODULE_UNINIT, B_KEEP_LOADED = 1,
	B_STRING_TYPE = 1, B_UINT8_TYPE, B_UINT16_TYPE, B_UINT32_TYPE,
	B_FIND_MULTIPLE_CHILDREN = 1
};

#define dprintf(x...) printf(x)
#define set_dprintf_enabled(x)
#define ASSERT(x) do { if (!(x)) panic("ASSERT: " #x); } while (0)
#define ASSERT_PRINT(x, y...) ASSERT(x)
#define IS_USER_ADDRESS(x) false
#define KDEBUG 1

void panic(const char* format, ...);
#define debugger(message) panic("%s", message)

static inline int32 atomic_add(int32* value, int32 add)
	{ return __atomic_fetch_add(value, add, __ATOMIC_SEQ_CST); }
static inline int32 atomic_or(int32* value, int32 bits)
	{ return __atomic_fetch_or(value, bits, __ATOMIC_SEQ_CST); }
static inline int32 atomic_get(int32* value)
	{ return __atomic_load_n(value, __ATOMIC_ACQUIRE); }
static inline void atomic_set(int32* value, int32 to)
	{ __atomic_store_n(value, to, __ATOMIC_RELEASE); }

void snooze(bigtime_t time);
status_t snooze_etc(bigtime_t time, int timebase, uint32 flags);
bigtime_t system_time();

sem_id create_sem(int32 count, const char* name);
status_t delete_sem(sem_id id);
status_t acquire_sem(sem_id id);
status_t acquire_sem_etc(sem_id id, int32 count, uint32 flags, bigtime_t time);
status_t release_sem(sem_id id);
status_t release_sem_etc(sem_id id, int32 count, uint32 flags);
status_t get_sem_count(sem_id id, int32* count);

// Haiku hands a mutex to the thread that waited longest.
struct mutex { uint32 next, serving; };
void mutex_init(mutex* lock, const char* name);
void mutex_destroy(mutex* lock);
status_t mutex_lock(mutex* lock);
void mutex_unlock(mutex* lock);
static inline status_t mutex_lock_with_timeout(mutex* lock, uint32, bigtime_t)
	{ return mutex_lock(lock); }

class MutexLocker {
public:
	MutexLocker(mutex& lock, bool locked = false)
		: fLock(&lock) { if (!locked) mutex_lock(fLock); }
	~MutexLocker() { Unlock(); }
	bool IsLocked() const { return fLock != NULL; }
	void Unlock() { if (fLock != NULL) mutex_unlock(fLock); fLock = NULL; }
private:
	mutex* fLock;
};

typedef mutex spinlock;
#define B_SPINLOCK_INITIALIZER {}
#define B_INITIALIZE_SPINLOCK(lock) mutex_init(lock, NULL)
typedef MutexLocker InterruptsSpinLocker;
static inline int32 atomic_get_and_set(int32* value, int32 to)
	{ return __atomic_exchange_n(value, to, __ATOMIC_SEQ_CST); }
static inline int32 atomic_test_and_set(int32* value, int32 to, int32 from)
{
	__atomic_compare_exchange_n(value, &from, to, false, __ATOMIC_SEQ_CST,
		__ATOMIC_SEQ_CST);
	return from;
}
struct device_hooks {
	status_t (*open)(const char*, uint32, void**);
	status_t (*close)(void*);
	status_t (*free)(void*);
	status_t (*control)(void*, uint32, void*, size_t);
	status_t (*read)(void*, off_t, void*, size_t*);
	status_t (*write)(void*, off_t, const void*, size_t*);
	void* select;
	void* deselect;
};
#define B_CUR_DRIVER_API_VERSION 2
#define B_DEV_NAME_LENGTH 128
static inline status_t user_memcpy(void* to, const void* from, size_t size)
	{ memcpy(to, from, size); return B_OK; }
// usb_hid keeps a copy of the report descriptor in a file
#define open(name...) -1

struct ConditionVariable;
struct ConditionVariableEntry {
	status_t Wait(uint32 flags = 0, bigtime_t timeout = 0);
	ConditionVariable* variable;
	uint32 round;
};
struct ConditionVariable {
	void Init(const void*, const char*) {}
	void Add(ConditionVariableEntry* entry);
	int32 NotifyAll(status_t result = B_OK);
	uint32 round = 0;
};

struct recursive_lock {};
struct RecursiveLocker { RecursiveLocker(recursive_lock*) {} void Unlock() {} };
static inline recursive_lock* device_manager_get_lock() { return NULL; }
static inline int32 recursive_lock_get_recursion(recursive_lock*) { return 0; }

// Only the thread of a joystick runs. The test does the work of the others.
thread_id spawn_kernel_thread(int32 (*function)(void*), const char* name,
	int32, void* data);
status_t resume_thread(thread_id id);
status_t wait_for_thread_etc(thread_id id, uint32, bigtime_t timeout, int32*);
static inline status_t wait_for_thread(thread_id, int32*) { return B_OK; }
thread_id find_thread(const char*);
#define B_NORMAL_PRIORITY 10

struct physical_entry { phys_addr_t address; phys_size_t size; };
struct generic_io_vec { generic_addr_t base; generic_size_t length; };
struct area_info { void* address; size_t size; };
static inline area_id create_area(const char*, void**, uint32, size_t, uint32,
	uint32) { return B_ERROR; }
static inline area_id clone_area(const char*, void**, uint32, uint32, area_id)
	{ return B_ERROR; }
static inline status_t delete_area(area_id) { return B_OK; }
static inline area_id area_for(void*) { return B_ERROR; }
static inline status_t get_area_info(area_id, area_info*) { return B_ERROR; }
static inline status_t get_memory_map(const void*, size_t, physical_entry*,
	int32) { return B_ERROR; }

static inline status_t devfs_rescan_driver(const char*) { return B_OK; }
static int32 gBootDevice __attribute__((unused)) = 1;

static inline bool debug_debugger_running() { return true; }
static inline bool is_debug_variable_defined(const char*) { return false; }
static inline uint64 get_debug_variable(const char*, uint64 value)
	{ return value; }
static inline bool set_debug_variable(const char*, uint64) { return false; }
static inline int add_debugger_command(const char*, int (*)(int, char**),
	const char*) { return 0; }
static inline int remove_debugger_command(const char*, int (*)(int, char**))
	{ return 0; }


// #pragma mark - modules and the device manager


struct module_info {
	const char* name;
	uint32 flags;
	status_t (*std_ops)(int32, ...);
};
struct bus_manager_info { module_info minfo; status_t (*rescan)(); };
struct module_dependency { const char* name; module_info** info; };
struct device_node;
struct device_attr {
	const char* name;
	type_code type;
	union { uint8 ui8; uint16 ui16; uint32 ui32; const char* string; } value;
};
struct driver_module_info {
	module_info info;
	float (*supports_device)(device_node*);
	status_t (*register_device)(device_node*);
	status_t (*init_driver)(device_node*, void**);
	void (*uninit_driver)(void*);
	status_t (*register_child_devices)(void*);
	status_t (*rescan_child_devices)(void*);
	void (*device_removed)(void*);
};
struct device_manager_info {
	status_t (*register_node)(device_node*, const char*, const device_attr*,
		const void*, device_node**);
	status_t (*unregister_node)(device_node*);
};
#define B_DEVICE_MANAGER_MODULE_NAME "device manager"
static inline status_t get_module(const char*, module_info**)
	{ return B_ERROR; }
static inline status_t put_module(const char*) { return B_OK; }
#define B_DEVICE_BUS "device/bus"
#define B_DEVICE_FLAGS "device/flags"
#define B_DEVICE_PRETTY_NAME "device/pretty name"
#define B_DEVICE_VENDOR_ID "device/vendor"
#define B_DEVICE_ID "device/id"


#endif	// USB_HOST_KERNEL_STUBS_H
