// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// What usb.cpp of the FreeBSD network layer needs of the kernel and of the rest
// of that layer (endpoint_test.cpp, #6229).
#ifndef FBSD_STUBS_H
#define FBSD_STUBS_H

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/uio.h>

typedef int8_t int8;
typedef uint8_t uint8;
typedef uint8_t uchar;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int64_t bigtime_t;
typedef uint64_t phys_addr_t;
typedef uint64_t generic_addr_t;
typedef int32 status_t;
typedef int32 area_id;
typedef char* caddr_t;
typedef struct { phys_addr_t address; size_t size; } physical_entry;

#define _KERNEL 1
#define _PACKED __attribute__((packed))
#undef __packed
#define __packed __attribute__((packed))
#undef __aligned
#define __aligned(x) __attribute__((aligned(x)))
#define MALLOC_DECLARE(type)

#define B_OK 0
#define B_ERROR (-1)
#define B_NO_MEMORY (-2)
#define B_BAD_VALUE (-3)
#define B_TIMED_OUT (-4)
#define B_CANCELED (-5)
#define B_NO_INIT (-6)
#define B_NOT_SUPPORTED (-7)
#define B_DEV_STALLED (-8)
#define B_DEV_INVALID_PIPE (-9)

typedef struct { const char* name; uint32 flags; void* ops; } module_info;
typedef struct { module_info minfo; void* rescan; } bus_manager_info;

struct mtx { int locks; };
struct cv { int signals; };
struct task { void (*function)(void*, int); void* argument; };
struct callout { int unused; };
struct taskqueue;
struct mbuf;
struct device {
	struct device* parent;
	struct device* root;
	void* softc;
	void* ivars;
};
typedef struct device* device_t;
typedef struct driver { const char* name; } driver_t;

#define MTX_DEF 0
#define MA_OWNED 0
#define PZERO 0
#define KASSERT(condition, message) do { if (!(condition)) abort(); } while (0)
#define TASK_INIT(task, priority, function_, argument_) \
	((task)->function = (function_), (task)->argument = (argument_))

#ifdef __cplusplus
extern "C" {
#endif
extern struct mtx Giant;
void mtx_init(struct mtx*, const char*, const char*, int);
void mtx_destroy(struct mtx*);
void mtx_lock(struct mtx*);
void mtx_unlock(struct mtx*);
void mtx_assert(struct mtx*, int);
void cv_init(struct cv*, const char*);
void cv_destroy(struct cv*);
void cv_signal(struct cv*);
void cv_wait(struct cv*, struct mtx*);
struct taskqueue* taskqueue_create(const char*, int, void*, void*);
int taskqueue_start_threads(struct taskqueue**, int, int, const char*, ...);
void taskqueue_free(struct taskqueue*);
void taskqueue_thread_enqueue(void*);
int taskqueue_enqueue(struct taskqueue*, struct task*);
void m_copydata(const struct mbuf*, int, int, caddr_t);
void panic(const char*, ...);
void dprintf_(const char*, ...);
status_t get_module(const char*, module_info**);
status_t put_module(const char*);
void device_set_ivars(device_t, void*);
int device_delete_child(device_t, device_t);
#ifdef __cplusplus
}
#endif
#define dprintf dprintf_

#ifdef __cplusplus
struct root_device_softc {
	enum { BUS_uhub = 1 };
	void* usb_dev;
};
extern "C" status_t init_root_device(device_t*, int);
extern "C" driver_t* __haiku_probe_drivers(device_t, driver_t**);
extern "C" void report_probed_device(int, void*, driver_t*,
	void (*)(void*, device_t), void (*)(void*));
#endif

#endif
