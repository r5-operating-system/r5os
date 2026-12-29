/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a Linux graphics file expects to find in the small headers of
 * include/linux: types, bits, lists, errors. Written for R5 from what the
 * MIT files of i915, the shared DRM files and the layer call; no GPL header
 * was opened for it. Included before every Linux file (-include), so the
 * Linux header names themselves are empty files.
 *
 * AMD64 only. Nothing outside the driver includes this.
 */
#ifndef R5_LINUX_H
#define R5_LINUX_H


#include <stdarg.h>
#include <stddef.h>


/* a header that programs use, too, such as drm.h, asks for it */
#define __KERNEL__


#include "r5_compiler.h"


/* #pragma mark - types */

typedef signed char __s8, s8, int8_t;
typedef unsigned char __u8, u8, uint8_t, u_char;
typedef short __s16, s16, int16_t;
typedef unsigned short __u16, u16, uint16_t;
typedef int __s32, s32, int32_t;
typedef unsigned int __u32, u32, uint32_t, uint, u_int;
/* long long, as Linux has it, so that its "%lld" fits */
typedef long long __s64, s64;
typedef unsigned long long __u64, u64;
typedef s64 int64_t;
typedef u64 uint64_t;
typedef long ssize_t, intptr_t, off_t;
typedef unsigned long uintptr_t, ulong;
typedef long long loff_t;
/* the number of a page in a file or a buffer */
typedef unsigned long pgoff_t;
typedef __u16 __le16, __be16;
typedef __u32 __le32, __be32;
typedef __u64 __le64, __be64;
typedef _Bool bool;
typedef unsigned int gfp_t;
typedef u64 phys_addr_t, dma_addr_t, resource_size_t;
typedef s64 ktime_t, time64_t;
typedef struct { unsigned long pgprot; } pgprot_t;
typedef unsigned short umode_t;
typedef u32 dev_t;
typedef int pid_t;
typedef unsigned long __kernel_size_t;
/* a saved call stack, for finding faults; nothing here saves one */
typedef u32 depot_stack_handle_t;

enum { false = 0, true = 1 };

typedef struct { int counter; } atomic_t;
typedef struct { s64 counter; } atomic64_t;

struct rcu_head {
	struct rcu_head* next;
	void (*func)(struct rcu_head* head);
};
#define callback_head	rcu_head

#define CHAR_BIT	8
#define S8_MAX		0x7f
#define U8_MAX		0xff
#define S16_MAX		0x7fff
#define U16_MAX		0xffff
#define USHRT_MAX	U16_MAX
#define FALSE		0
#define TRUE		1
#define INT_MAX		0x7fffffff
#define LLONG_MAX	0x7fffffffffffffffll
#define INT_MIN		(-INT_MAX - 1)
#define UINT_MAX	0xffffffffu
#define S32_MAX		INT_MAX
#define U32_MAX		UINT_MAX
#define LONG_MAX	0x7fffffffffffffffl
#define LONG_MIN	(-LONG_MAX - 1)
#define ULONG_MAX	0xfffffffffffffffful
#define S64_MAX		0x7fffffffffffffffll
#define U64_MAX		0xffffffffffffffffull
#define SIZE_MAX	ULONG_MAX

#define CONFIG_HZ	1000
/*	What the layer is for. Without these a file of Linux still builds, but it
	leaves out what only this processor needs, such as emptying its caches. */
#define CONFIG_X86		1
#define CONFIG_X86_64	1
#define CONFIG_64BIT	1
#define BITS_PER_LONG	64
#define BITS_PER_LONG_LONG	64
#define BITS_PER_BYTE	8


#include "r5_math.h"


/* #pragma mark - errors */

/* Linux's numbers; the shell turns them into Haiku's */
#define EPERM		1
#define ENOENT		2
#define ESRCH		3
#define EINTR		4
#define EIO		5
#define ENXIO		6
#define E2BIG		7
#define ENOEXEC		8
#define EBADF		9
#define EAGAIN		11
#define EWOULDBLOCK	EAGAIN
#define ENOMEM		12
#define EACCES		13
#define EFAULT		14
#define EBUSY		16
#define EEXIST		17
#define ENODEV		19
#define EINVAL		22
#define ENOTTY		25
#define EFBIG		27
#define ENOSPC		28
#define EROFS		30
#define EPIPE		32
#define ERANGE		34
#define EDEADLK		35
#define ENOSYS		38
#define ELOOP		40
#define EBADSLT		57
#define ENODATA		61
#define ETIME		62
#define ENONET		64
#define ENOPKG		65
#define ENOLINK		67
#define EPROTO		71
#define EMULTIHOP	72
#define EBADMSG		74
#define EOVERFLOW	75
#define ESTRPIPE	86
#define EMSGSIZE	90
#define EOPNOTSUPP	95
#define EADDRINUSE	98
#define ENOBUFS		105
#define ENOTCONN	107
#define ETIMEDOUT	110
#define EALREADY	114
#define ESTALE		116
#define EREMOTEIO	121
#define ECANCELED	125
#define ENOKEY		126
#define EHWPOISON	133
#define ERESTARTSYS	512
#define EPROBE_DEFER	517
#define ENOPARAM	519
#define ENOTSUPP	524

/* an error number can travel in a pointer: the last 4095 addresses */
#define MAX_ERRNO	4095
#define IS_ERR_VALUE(x)	unlikely((unsigned long)(x) >= (unsigned long)-MAX_ERRNO)


static inline void* __must_check
ERR_PTR(long error)
{
	return (void*)error;
}


static inline long __must_check
PTR_ERR(const void* pointer)
{
	return (long)pointer;
}


static inline bool __must_check
IS_ERR(const void* pointer)
{
	return IS_ERR_VALUE(pointer);
}


static inline bool __must_check
IS_ERR_OR_NULL(const void* pointer)
{
	return pointer == NULL || IS_ERR_VALUE(pointer);
}


#define ERR_CAST(pointer)		((void*)(pointer))
#define PTR_ERR_OR_ZERO(pointer) \
	(IS_ERR(pointer) ? (int)PTR_ERR(pointer) : 0)


/* #pragma mark - messages */

/* the level, which _printk() skips */
#define KERN_EMERG	"\0010"
#define KERN_ALERT	"\0011"
#define KERN_CRIT	"\0012"
#define KERN_ERR	"\0013"
#define KERN_WARNING	"\0014"
#define KERN_NOTICE	"\0015"
#define KERN_INFO	"\0016"
#define KERN_DEBUG	"\0017"

int _printk(const char* format, ...) __printf(1, 2);
void lx_panic(const char* format, ...) __printf(1, 2) __noreturn;
void lx_warn(const char* file, int line, const char* function,
	const char* condition);

#define printk(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_notice(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_info(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_warn(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_err(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_crit(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_debug(format, ...) \
	do { if (0) _printk(format, ##__VA_ARGS__); } while (0)

#define pr_warn_once		printk_once
#define printk_once(format, ...) \
	do { \
		static bool __said; \
		if (!__atomic_exchange_n(&__said, true, __ATOMIC_RELAXED)) \
			_printk(format, ##__VA_ARGS__); \
	} while (0)

/* the compiler forgets what it knows about the value */
#define OPTIMIZER_HIDE_VAR(variable) \
	__asm__("" : "=r"(variable) : "0"(variable))

#define BUG()		lx_panic("BUG at %s:%d", __FILE__, __LINE__)
#define BUG_ON(c)	do { if (unlikely(c)) BUG(); } while (0)
#define WARN_ON(c) ({ \
	bool __warn = !!(c); \
	if (unlikely(__warn)) \
		lx_warn(__FILE__, __LINE__, __func__, #c); \
	unlikely(__warn); \
})
#define WARN_ON_ONCE(c) ({ \
	static bool __warned; \
	bool __warn = !!(c); \
	if (unlikely(__warn && !__atomic_exchange_n(&__warned, true, \
			__ATOMIC_RELAXED))) { \
		lx_warn(__FILE__, __LINE__, __func__, #c); \
	} \
	unlikely(__warn); \
})
/* with a message of its own */
#define WARN(c, format, ...) ({ \
	bool __told = WARN_ON(c); \
	if (__told) \
		_printk(format, ##__VA_ARGS__); \
	__told; \
})
#define WARN_ONCE(c, format, ...) ({ \
	static bool __once; \
	bool __told = !!(c); \
	if (__told && !__atomic_exchange_n(&__once, true, __ATOMIC_RELAXED)) \
		WARN(1, format, ##__VA_ARGS__); \
	__told; \
})
#define might_sleep()		do { } while (0)
#define might_sleep_if(c)	((void)(c))
#define might_alloc(flags)	((void)(flags))
#define might_lock(lock)	((void)(lock))
#define cant_sleep()		do { } while (0)


/* #pragma mark - the C library of Haiku's kernel */

void* memcpy(void* to, const void* from, size_t size);
void* memset(void* to, int value, size_t size);
int memcmp(const void* a, const void* b, size_t size);
size_t strlen(const char* string);
int strcmp(const char* a, const char* b);
char* strstr(const char* text, const char* part);
void qsort(void* base, size_t count, size_t size,
	int (*compare)(const void*, const void*));
#define sort(base, count, size, compare, swap) \
	((void)(swap), qsort(base, count, size, compare))
int snprintf(char* buffer, size_t size, const char* format, ...) __printf(3, 4);
int vsnprintf(char* buffer, size_t size, const char* format, va_list args)
	__printf(3, 0);

/* these also know what only Linux writes: src/r5_format.c */
int lx_snprintf(char* buffer, size_t size, const char* format, ...)
	__printf(3, 4);
int lx_vsnprintf(char* buffer, size_t size, const char* format, va_list args)
	__printf(3, 0);
#define snprintf	lx_snprintf
#define vsnprintf	lx_vsnprintf
/* only for text of which the caller knows that it is short */
#define sprintf(buffer, format, ...) \
	lx_snprintf(buffer, PAGE_SIZE, format, ##__VA_ARGS__)

/* a message with its values, for %pV */
struct va_format {
	const char* fmt;
	va_list* va;
};

ssize_t lx_strscpy(char* to, const char* from, size_t size);
/* the size may be left out when "to" is an array */
#define __r5_strscpy(to, from, size, ...)	lx_strscpy(to, from, size)
#define strscpy(to, from, ...) \
	__r5_strscpy(to, from, ##__VA_ARGS__, ARRAY_SIZE(to))
/* these two give the number of characters that fitted */
int vscnprintf(char* buffer, size_t size, const char* format, va_list args)
	__printf(3, 0);
int scnprintf(char* buffer, size_t size, const char* format, ...)
	__printf(3, 4);
/* in new memory */
char* kvasprintf(gfp_t gfp, const char* format, va_list args) __printf(2, 0);
char* kasprintf(gfp_t gfp, const char* format, ...) __printf(2, 3);


#include "r5_list.h"


/* #pragma mark - scoped locks */

/*	DEFINE_GUARD(name, type, lock, unlock) makes guard(name)(object) take the
	lock until the end of the block. _T is the object in both expressions. */

#define DEFINE_GUARD(name, type, lock, unlock) \
	typedef type class_##name##_t; \
	static inline class_##name##_t \
	class_##name##_constructor(type _T) { lock; return _T; } \
	static inline void \
	class_##name##_destructor(class_##name##_t* p) \
	{ class_##name##_t _T = *p; if (_T) { unlock; } }
#define DEFINE_GUARD_COND(...)	/* no caller yet */
#define DEFINE_LOCK_GUARD_1(name, type, _lock, _unlock, ...) \
	typedef struct { type* lock; __VA_ARGS__; } class_##name##_t; \
	static inline class_##name##_t \
	class_##name##_constructor(type* object) \
	{ class_##name##_t t = { .lock = object }, *_T = &t; _lock; return t; } \
	static inline void \
	class_##name##_destructor(class_##name##_t* _T) \
	{ if (_T->lock) { _unlock; } }
#define DEFINE_LOCK_GUARD_0(name, _lock, _unlock, ...) \
	typedef struct { void* lock; __VA_ARGS__; } class_##name##_t; \
	static inline class_##name##_t \
	class_##name##_constructor(void) \
	{ class_##name##_t t = { .lock = (void*)1 }, *_T = &t; (void)_T; _lock; \
		return t; } \
	static inline void \
	class_##name##_destructor(class_##name##_t* _T) \
	{ if (_T->lock) { _unlock; } }
/*	CLASS(name, variable)(arguments) is a variable that is given back by itself;
	_T is the variable in "leave" */
#define DEFINE_CLASS(name, type, leave, enter, arguments...) \
	typedef type class_##name##_t; \
	static inline class_##name##_t \
	class_##name##_constructor(arguments) { type t = enter; return t; } \
	static inline void \
	class_##name##_destructor(class_##name##_t* p) \
	{ class_##name##_t _T = *p; (void)_T; leave; }
#define CLASS(name, variable) \
	class_##name##_t variable __cleanup(class_##name##_destructor) \
		= class_##name##_constructor
/*	"type name __free(how) = value;" gives the value back at the end of the
	block, unless no_free_ptr() took it out */
#define DEFINE_FREE(name, type, leave) \
	static inline void \
	__free_##name(void* place) { type _T = *(type*)place; (void)_T; leave; }
#define __free(name)	__cleanup(__free_##name)
#define no_free_ptr(variable) ({ \
	__auto_type __pointer = (variable); \
	(variable) = NULL; \
	__pointer; \
})
#define return_ptr(variable)	return no_free_ptr(variable)
/* holds it during the one statement that follows */
#define scoped_guard(name, arguments...) \
	for (class_##name##_t __scope __cleanup(class_##name##_destructor) \
			= class_##name##_constructor(arguments), *__done = NULL; \
		__done == NULL; __done = (class_##name##_t*)1)
#define guard(name) \
	class_##name##_t __UNIQUE_ID(guard) \
		__cleanup(class_##name##_destructor) = class_##name##_constructor


/* #pragma mark - the layer */

#define HZ_PER_KHZ		1000ul
#define HZ_PER_MHZ		1000000ul
#define MILLIWATT_PER_WATT	1000l
#define MILLIDEGREE_PER_DEGREE	1000

#define NSEC_PER_SEC	1000000000l
#define NSEC_PER_MSEC	1000000l
#define NSEC_PER_USEC	1000l
#define USEC_PER_SEC	1000000l

struct timespec64 {
	time64_t tv_sec;
	long tv_nsec;
};


static inline struct timespec64
ns_to_timespec64(s64 ns)
{
	struct timespec64 result = { ns / NSEC_PER_SEC, ns % NSEC_PER_SEC };
	if (result.tv_nsec < 0) {
		result.tv_sec--;
		result.tv_nsec += NSEC_PER_SEC;
	}
	return result;
}


#include <lx/barrier.h>
#include <lx/atomic.h>


struct kref {
	refcount_t refcount;
};


static inline void
kref_init(struct kref* kref)
{
	refcount_set(&kref->refcount, 1);
}


static inline unsigned int
kref_read(const struct kref* kref)
{
	return refcount_read(&kref->refcount);
}


static inline void
kref_get(struct kref* kref)
{
	refcount_inc(&kref->refcount);
}


static inline bool __must_check
kref_get_unless_zero(struct kref* kref)
{
	return refcount_inc_not_zero(&kref->refcount);
}


static inline int
kref_put(struct kref* kref, void (*release)(struct kref* kref))
{
	if (!refcount_dec_and_test(&kref->refcount))
		return 0;
	release(kref);
	return 1;
}


#include <lx/lock.h>
#include <lx/time.h>
#include <r5_bits.h>
#include <lx/sched.h>
#include <r5_memory.h>
#include <r5_tree.h>
#include <r5_rcu_list.h>
#include <r5_xarray.h>
#include <r5_io.h>

struct vm_area_struct;

#include <lx/device.h>
#include <r5_dma.h>
#include <r5_irq.h>
#include <lx/pci.h>


/* one per team that calls the driver; lx/sched.h only names it */
struct mm_struct {
	struct list_head lx_link;
	int lx_team;
	atomic_t mm_users;
	atomic_t mm_count;
	struct rw_semaphore mmap_lock;
};

void mmdrop(struct mm_struct* mm);

#include <r5_system.h>
#include <r5_user.h>
#include <r5_text.h>
#include <r5_file.h>
#include <r5_mmap.h>
#include <r5_machine.h>
#include <r5_trace.h>
#include <r5_fifo.h>
#include <r5_i2c.h>
#include <r5_acpi.h>
#include <r5_absent.h>


#endif	/* R5_LINUX_H */
