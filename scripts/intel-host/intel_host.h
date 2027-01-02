/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What intel_extreme takes from the kernel, for scripts/test-intel-share.cpp:
 * real threads and locks, and a model of the interrupt registers. The PCI,
 * AGP and EDID headers are Haiku's own.
 *
 * The model: an identity register (IIR) is cleared by writing ones, an event
 * is latched only when its mask (IMR) lets it through, and the master
 * register shows a bank while it has a latched, enabled (IER) event. The
 * global page table is an array of its own.
 */
#ifndef INTEL_HOST_H
#define INTEL_HOST_H

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stddef.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef volatile uint32 vuint32;
typedef unsigned char uchar;
typedef int32 status_t;
typedef int64 bigtime_t;
typedef int32 area_id;
typedef int32 sem_id;
typedef int32 thread_id;
typedef int32 team_id;
typedef uintptr_t addr_t;
typedef uint64 phys_addr_t;
typedef uint64 phys_size_t;

// for the headers of the kernel
#define _PRINTFLIKE(format, arguments)

#define B_PRId32 "d"
#define B_PRIu32 "u"
#define B_PRIx32 "x"
#define B_PRIu64 "lu"
#define B_PRIxADDR "lx"
#define B_PRIxPHYSADDR "lx"
#define B_PRIuSIZE "lu"
#define B_PRIxSIZE "lx"
#define B_PRId64 "ld"
#define B_PRIdSSIZE "ld"

enum {
	B_OK = 0,
	B_ERROR = -1,
	B_IO_ERROR = -2000,
	B_NO_MEMORY = -1000,
	B_BAD_VALUE,
	B_BAD_INDEX,
	B_BAD_ADDRESS,
	B_NOT_ALLOWED,
	B_NOT_SUPPORTED,
	B_BUSY,
	B_NO_INIT,
	B_ENTRY_NOT_FOUND,
	B_NAME_IN_USE,
	B_BAD_SEM_ID,
	B_DEV_INVALID_IOCTL
};

#define B_UNHANDLED_INTERRUPT 0
#define B_HANDLED_INTERRUPT 1
#define B_INVOKE_SCHEDULER 2

#define B_PAGE_SIZE 4096
#define B_OS_NAME_LENGTH 32
#define B_DO_NOT_RESCHEDULE 0x2
#define B_ANY_KERNEL_ADDRESS 4
#define B_FULL_LOCK 2
#define B_KERNEL_READ_AREA 16
#define B_KERNEL_WRITE_AREA 32
#define B_CLONEABLE_AREA 256
#define B_WRITE_BACK_MEMORY 0x10000000
#define B_CUR_DRIVER_API_VERSION 2
#define B_GET_ACCELERANT_SIGNATURE 8000
#define B_DEVICE_OP_CODES_END 9999
#define ASSERT(x) \
	do { \
		if (!(x)) { \
			fprintf(stderr, "ASSERT %s:%d %s\n", __FILE__, __LINE__, #x); \
			abort(); \
		} \
	} while (0)
#define B_COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

/* the C library has a dprintf() of its own */
#define dprintf host_dprintf
#define _PACKED __attribute__((packed))
extern "C" void dprintf(const char* format, ...);
#define kprintf dprintf
#define panic(x...) do { dprintf(x); abort(); } while (0)


static inline int32
atomic_add(int32* value, int32 add)
{
	return __atomic_fetch_add(value, add, __ATOMIC_SEQ_CST);
}


/* A thread that lingers here now and then lets a race show itself: between
 * what it read and what it does with it, others run. */
static bool sLinger = false;


static inline int32
atomic_get(int32* value)
{
	int32 read = __atomic_load_n(value, __ATOMIC_SEQ_CST);
	static thread_local unsigned turn = 0;
	if (sLinger && ++turn % 8 == 0)
		usleep(20);
	return read;
}


static inline void
atomic_set(int32* value, int32 to)
{
	__atomic_store_n(value, to, __ATOMIC_SEQ_CST);
}


static inline int32
atomic_get_and_set(int32* value, int32 to)
{
	return __atomic_exchange_n(value, to, __ATOMIC_SEQ_CST);
}


static inline bigtime_t
system_time()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000ll + now.tv_nsec / 1000;
}


static inline void snooze(bigtime_t time) { usleep(time); }

struct mutex {
	pthread_mutex_t	lock;
};
#define MUTEX_INITIALIZER(name) { PTHREAD_MUTEX_INITIALIZER }
static inline void mutex_init(mutex* m, const char*) { pthread_mutex_init(&m->lock, NULL); }
static inline void mutex_destroy(mutex* m) { pthread_mutex_destroy(&m->lock); }
static inline void mutex_lock(mutex* m) { pthread_mutex_lock(&m->lock); }
static inline void mutex_unlock(mutex* m) { pthread_mutex_unlock(&m->lock); }

struct MutexLocker {
	MutexLocker(mutex& m) : fMutex(m) { mutex_lock(&m); }
	~MutexLocker() { mutex_unlock(&fMutex); }
	mutex&	fMutex;
};

/* No interrupts here to keep off: a "CPU" of the test is a thread. */
typedef pthread_spinlock_t spinlock;
#define B_INITIALIZE_SPINLOCK(lock) pthread_spin_init(lock, PTHREAD_PROCESS_PRIVATE)

struct InterruptsSpinLocker {
	InterruptsSpinLocker(spinlock& lock) : fLock(&lock)
	{
		/* its owner may not have a CPU here */
		while (pthread_spin_trylock(fLock) != 0)
			sched_yield();
	}
	~InterruptsSpinLocker() { Unlock(); }
	void Unlock() { if (fLock != NULL) pthread_spin_unlock(fLock); fLock = NULL; }
	spinlock*	fLock;
};

struct thread_info {
	team_id	team;
};

typedef struct module_info {
	const char*	name;
	uint32		flags;
	status_t	(*std_ops)(int32, ...);
} module_info;
#define B_MODULE_INIT 1
#define B_MODULE_UNINIT 2
extern "C" status_t get_module(const char* name, module_info** _info);
extern "C" status_t put_module(const char* name);

typedef status_t (*device_open_hook)(const char*, uint32, void**);
typedef status_t (*device_close_hook)(void*);
typedef status_t (*device_free_hook)(void*);
typedef status_t (*device_control_hook)(void*, uint32, void*, size_t);
typedef status_t (*device_read_hook)(void*, off_t, void*, size_t*);
typedef status_t (*device_write_hook)(void*, off_t, const void*, size_t*);
struct device_hooks {
	device_open_hook	open;
	device_close_hook	close;
	device_free_hook	free;
	device_control_hook	control;
	device_read_hook	read;
	device_write_hook	write;
	void*				select;
	void*				deselect;
	void*				readv;
	void*				writev;
};

area_id create_area(const char*, void** _address, uint32, size_t size, uint32, uint32);
area_id map_physical_memory(const char*, phys_addr_t, size_t, uint32, uint32, void** _address);
status_t delete_area(area_id area);
sem_id create_sem(int32 count, const char*);
status_t delete_sem(sem_id sem);
status_t acquire_sem(sem_id);
status_t release_sem(sem_id);
status_t get_sem_count(sem_id sem, int32* _count);
status_t release_sem_etc(sem_id sem, int32 count, uint32);
status_t set_sem_owner(sem_id, team_id);
static inline thread_id find_thread(const char*) { return 1; }
static inline status_t get_thread_info(thread_id, thread_info* info) { info->team = 1; return B_OK; }

typedef int32 (*interrupt_handler)(void* data);
status_t install_io_interrupt_handler(int32 vector, interrupt_handler, void* data, uint32);
status_t remove_io_interrupt_handler(int32 vector, interrupt_handler, void* data);

void* load_driver_settings(const char*);
static inline status_t unload_driver_settings(void*) { return B_OK; }
static inline bool get_driver_boolean_parameter(void*, const char*, bool unknown, bool) { return unknown; }

// for intel_maker_screen.h: no safe mode, and no other driver in the kernel
#define B_SAFEMODE_SAFE_MODE "safemode"
#define B_SAFEMODE_FAIL_SAFE_VIDEO_MODE "fail_safe_video_mode"
#define B_SAFEMODE_DISABLE_USER_ADD_ONS "disable_user_addons"
#ifndef B_SYSTEM_TEAM
#	define B_SYSTEM_TEAM 1
#endif
struct image_info { char name[1024]; };
extern const char* gRevision;
static inline const char* get_haiku_revision() { return gRevision; }
static inline bool get_safemode_boolean(const char*, bool byDefault) { return byDefault; }
static inline status_t get_next_image_info(int32, int32*, image_info*) { return B_BAD_VALUE; }
// one semaphore of the kernel, or none
#ifndef B_OS_NAME_LENGTH
#	define B_OS_NAME_LENGTH 32
#endif
struct sem_info { char name[B_OS_NAME_LENGTH]; };
extern const char* gSemaphore;
static inline status_t
get_next_sem_info(int32, int32* cookie, sem_info* info)
{
	if (gSemaphore == NULL || (*cookie)++ != 0)
		return B_BAD_VALUE;
	snprintf(info->name, sizeof(info->name), "%s", gSemaphore);
	return B_OK;
}
static inline void* get_boot_item(const char*, size_t*) { return NULL; }
static inline uint64 parse_expression(const char*) { return 0; }
static inline int add_debugger_command(const char*, int (*)(int, char**), const char*) { return 0; }
static inline int remove_debugger_command(const char*, int (*)(int, char**)) { return 0; }
static inline status_t user_memset(void* to, char c, size_t n) { memset(to, c, n); return B_OK; }
// which program calls; the model's own addresses are all those of a program
inline team_id gHostTeam = 1;
inline uid_t gHostUser = 1000;
#define geteuid() gHostUser
static inline team_id team_get_current_team_id() { return gHostTeam; }
static inline bool
is_user_address_range(const void* address, size_t size)
{
	return (addr_t)address < ((addr_t)1 << 47) && size < ((size_t)1 << 47);
}


static inline status_t user_memcpy(void* to, const void* from, size_t n) { memcpy(to, from, n); return B_OK; }


static inline ssize_t
user_strlcpy(char* to, const char* from, size_t size)
{
	return snprintf(to, size, "%s", from);
}

#endif
