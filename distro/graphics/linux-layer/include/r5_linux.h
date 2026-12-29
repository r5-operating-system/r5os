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


/* #pragma mark - compiler */

#define __always_inline	inline __attribute__((__always_inline__))
#define noinline	__attribute__((__noinline__))
#define __must_check	__attribute__((__warn_unused_result__))
#define __printf(a, b)	__attribute__((__format__(__printf__, a, b)))
#define __scanf(a, b)	__attribute__((__format__(__scanf__, a, b)))
#define __packed	__attribute__((__packed__))
#define __aligned(x)	__attribute__((__aligned__(x)))
#define __maybe_unused	__attribute__((__unused__))
#define __always_unused	__maybe_unused
#define __used		__attribute__((__used__))
#define __noreturn	__attribute__((__noreturn__))
#define __pure		__attribute__((__pure__))
#define __malloc	__attribute__((__malloc__))
#define __section(s)	__attribute__((__section__(s)))
#define __cleanup(f)	__attribute__((__cleanup__(f)))
#define fallthrough	__attribute__((__fallthrough__))
#define __counted_by(m)
#define __user
#define __kernel
#define __iomem
#define __percpu
#define __rcu
#define __force
#define __bitwise
#define __acquires(x)
#define __releases(x)
#define __must_hold(x)
#define __init
#define __exit
#define __read_mostly
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define MODULE_LICENSE(x)
#define module_param(name, type, perm)
#define THIS_MODULE	((struct module*)NULL)
/* the build of a driver says its name */
#ifndef KBUILD_MODNAME
#	define KBUILD_MODNAME	"driver"
#endif

/*	1 when the option is defined as 1, and 0 when it is not defined: an option
	that is 1 makes two arguments of the one, and moves the 1 to second place */
#define IS_ENABLED(option)	__r5_enabled(option)
#define __r5_enabled(value)	__r5_enabled_value(__r5_shift_##value)
#define __r5_enabled_value(shift)	__r5_second(shift 1, 0)
#define __r5_second(first, second, ...)	second
#define __r5_shift_1	0,

/* the address of the code that asks, for a message */
#define _THIS_IP_	({ __label__ here; here: (unsigned long)&&here; })

#define likely(x)	__builtin_expect(!!(x), 1)
#define unlikely(x)	__builtin_expect(!!(x), 0)
#define barrier()	__asm__ volatile("" ::: "memory")

#ifdef __SANITIZE_THREAD__
/* the race checker of the tests does not know volatile */
#define READ_ONCE(x)	__atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define WRITE_ONCE(x, value)	__atomic_store_n(&(x), (value), __ATOMIC_RELEASE)
#else
#define READ_ONCE(x)	(*(const volatile __typeof__(x)*)&(x))
#define WRITE_ONCE(x, value) \
	do { *(volatile __typeof__(x)*)&(x) = (value); } while (0)
#endif
/* the type of an expression without const and volatile */
#define __unqual_scalar_typeof(x)	__typeof__(((void)0, (x)))

#define __stringify_1(x...)	#x
#define __stringify(x...)	__stringify_1(x)
#define R5_PASTE_1(a, b)	a##b
#define R5_PASTE(a, b)		R5_PASTE_1(a, b)
#define __UNIQUE_ID(prefix)	R5_PASTE(__unique_##prefix, __COUNTER__)

#define BUILD_BUG_ON(condition) \
	_Static_assert(!(condition), "not true: " #condition)
/* checks that it is C, and does nothing */
#define BUILD_BUG_ON_INVALID(e)	((void)(sizeof((long)(e))))
#define BUILD_BUG_ON_ZERO(e)	((int)sizeof(struct { int : -!!(e); }))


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
#define BITS_PER_LONG	64
#define BITS_PER_LONG_LONG	64
#define BITS_PER_BYTE	8


/* #pragma mark - arithmetic */

#define ARRAY_SIZE(a) \
	(sizeof(a) / sizeof((a)[0]) + BUILD_BUG_ON_ZERO( \
		__builtin_types_compatible_p(__typeof__(a), __typeof__(&(a)[0]))))

#define container_of(pointer, type, member) ({ \
	void* __member = (void*)(pointer); \
	_Static_assert(__builtin_types_compatible_p(__typeof__(*(pointer)), \
			__typeof__(((type*)0)->member)) \
		|| __builtin_types_compatible_p(__typeof__(*(pointer)), void), \
		"the pointer is not of this member"); \
	(type*)((char*)__member - offsetof(type, member)); \
})

#define __R5_PICK(a, b, op, x, y) \
	({ __auto_type x = (a); __auto_type y = (b); x op y ? x : y; })
#define min(a, b)	__R5_PICK(a, b, <, __UNIQUE_ID(left), \
	__UNIQUE_ID(right))
#define max(a, b)	__R5_PICK(a, b, >, __UNIQUE_ID(left), \
	__UNIQUE_ID(right))
#define min_t(type, a, b)	min((type)(a), (type)(b))
#define max_t(type, a, b)	max((type)(a), (type)(b))
#define min3(a, b, c)		min(min(a, b), c)
#define max3(a, b, c)		max(max(a, b), c)
#define clamp(value, low, high)	min(max(value, low), high)
#define clamp_t(type, value, low, high) \
	clamp((type)(value), (type)(low), (type)(high))
#define swap(a, b) \
	do { __typeof__(a) __swap = (a); (a) = (b); (b) = __swap; } while (0)

#define DIV_ROUND_UP(n, d)	(((n) + (d) - 1) / (d))
#define DIV_ROUND_UP_ULL(n, d)	((u64)DIV_ROUND_UP((u64)(n), (d)))
#define DIV_ROUND_CLOSEST_ULL(n, d)	(((u64)(n) + (d) / 2) / (d))
#define ALIGN(x, a)	(((x) + ((__typeof__(x))(a) - 1)) & ~((__typeof__(x))(a) - 1))
#define ALIGN_DOWN(x, a)	((x) & ~((__typeof__(x))(a) - 1))
#define IS_ALIGNED(x, a)	(((x) & ((__typeof__(x))(a) - 1)) == 0)
#define round_up(x, a)		ALIGN(x, a)
#define round_down(x, a)	ALIGN_DOWN(x, a)
/* to a multiple of any number, not only of a power of two */
#define roundup(x, a)	({ __typeof__(a) __to = (a); (((x) + __to - 1) / __to) * __to; })
#define rounddown(x, a)	({ __typeof__(x) __x = (x); __x - __x % (a); })
#define lower_32_bits(n)	((u32)((n) & 0xffffffffu))
#define upper_32_bits(n)	((u32)(((u64)(n)) >> 32))
#define div_u64(n, d)		((u64)(n) / (u32)(d))
#define div64_u64(n, d)		((u64)(n) / (u64)(d))

#define check_add_overflow(a, b, d)	__builtin_add_overflow(a, b, d)
#define check_sub_overflow(a, b, d)	__builtin_sub_overflow(a, b, d)
#define check_mul_overflow(a, b, d)	__builtin_mul_overflow(a, b, d)


static inline u64
div64_u64_rem(u64 number, u64 divisor, u64* _rest)
{
	*_rest = number % divisor;
	return number / divisor;
}


#define SZ_4K		0x1000
#define SZ_64K		0x10000
#define SZ_1M		0x100000
#define SZ_2M		0x200000
#define SZ_1G		0x40000000
#define SZ_4G		0x100000000ull


/* a size that no allocation can satisfy, instead of one that wrapped */
static inline size_t
size_add(size_t a, size_t b)
{
	size_t sum;
	return __builtin_add_overflow(a, b, &sum) ? SIZE_MAX : sum;
}


static inline size_t
size_mul(size_t a, size_t b)
{
	size_t product;
	return __builtin_mul_overflow(a, b, &product) ? SIZE_MAX : product;
}


#define array_size(a, b)	size_mul(a, b)
#define struct_size(pointer, member, count) \
	size_add(sizeof(*(pointer)), size_mul(count, sizeof((pointer)->member[0])))


/* #pragma mark - bits */

#define BIT(n)			(1ul << (n))
#define BIT_ULL(n)		(1ull << (n))
#define BIT_WORD(n)		((n) / BITS_PER_LONG)
#define BIT_MASK(n)		(1ul << ((n) % BITS_PER_LONG))
#define BITS_TO_LONGS(n)	DIV_ROUND_UP(n, BITS_PER_LONG)
#define GENMASK(high, low)	((~0ul << (low)) & (~0ul >> (63 - (high))))
#define GENMASK_ULL(high, low)	((~0ull << (low)) & (~0ull >> (63 - (high))))
#define DECLARE_BITMAP(name, bits)	unsigned long name[BITS_TO_LONGS(bits)]


static __always_inline bool
test_bit(long bit, const volatile unsigned long* words)
{
	return (READ_ONCE(words[BIT_WORD(bit)]) & BIT_MASK(bit)) != 0;
}


static __always_inline void
set_bit(long bit, volatile unsigned long* words)
{
	__atomic_fetch_or(&words[BIT_WORD(bit)], BIT_MASK(bit), __ATOMIC_SEQ_CST);
}


static __always_inline void
clear_bit(long bit, volatile unsigned long* words)
{
	__atomic_fetch_and(&words[BIT_WORD(bit)], ~BIT_MASK(bit), __ATOMIC_SEQ_CST);
}


static __always_inline bool
test_and_set_bit(long bit, volatile unsigned long* words)
{
	return (__atomic_fetch_or(&words[BIT_WORD(bit)], BIT_MASK(bit),
		__ATOMIC_SEQ_CST) & BIT_MASK(bit)) != 0;
}


static __always_inline bool
test_and_clear_bit(long bit, volatile unsigned long* words)
{
	return (__atomic_fetch_and(&words[BIT_WORD(bit)], ~BIT_MASK(bit),
		__ATOMIC_SEQ_CST) & BIT_MASK(bit)) != 0;
}


/* for who gives a lock back with a bit */
#define clear_bit_unlock(bit, words)	clear_bit(bit, words)


/* these two only for words that nobody else changes at the same time */
static __always_inline void
__set_bit(long bit, volatile unsigned long* words)
{
	WRITE_ONCE(words[BIT_WORD(bit)], words[BIT_WORD(bit)] | BIT_MASK(bit));
}


static __always_inline void
__clear_bit(long bit, volatile unsigned long* words)
{
	WRITE_ONCE(words[BIT_WORD(bit)], words[BIT_WORD(bit)] & ~BIT_MASK(bit));
}


/* the index of the highest set bit; the value may not be 0 */
#define ilog2(n)		(63 - __builtin_clzll((u64)(n)))
#define roundup_pow_of_two(n)	((n) <= 1 ? 1ul : 2ul << ilog2((n) - 1))
#define is_power_of_2(n)	((n) != 0 && ((n) & ((n) - 1)) == 0)


/* spread a pointer over a table of 1 << bits entries (Knuth, by 2^64/phi) */
static inline u32
hash_ptr(const void* pointer, unsigned int bits)
{
	return (u32)(((u64)(uintptr_t)pointer * 0x9e3779b97f4a7c15ull)
		>> (64 - bits));
}


/* #pragma mark - errors */

/* Linux's numbers; the shell turns them into Haiku's */
#define EPERM		1
#define ENOENT		2
#define EINTR		4
#define EIO		5
#define E2BIG		7
#define EBADF		9
#define EAGAIN		11
#define ENOMEM		12
#define EACCES		13
#define EFAULT		14
#define EBUSY		16
#define EEXIST		17
#define ENODEV		19
#define EINVAL		22
#define EFBIG		27
#define ENOSPC		28
#define EROFS		30
#define EDEADLK		35
#define ENOSYS		38
#define ETIME		62
#define EALREADY	114
#define EOPNOTSUPP	95
#define ETIMEDOUT	110
#define ECANCELED	125
#define ERESTARTSYS	512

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

#define pr_info(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_warn(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_err(format, ...)	_printk(format, ##__VA_ARGS__)
#define pr_debug(format, ...) \
	do { if (0) _printk(format, ##__VA_ARGS__); } while (0)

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

/* a message with its values, for %pV */
struct va_format {
	const char* fmt;
	va_list* va;
};

ssize_t strscpy(char* to, const char* from, size_t size);
/* these two give the number of characters that fitted */
int vscnprintf(char* buffer, size_t size, const char* format, va_list args)
	__printf(3, 0);
int scnprintf(char* buffer, size_t size, const char* format, ...)
	__printf(3, 4);
/* in new memory */
char* kvasprintf(gfp_t gfp, const char* format, va_list args) __printf(2, 0);
char* kasprintf(gfp_t gfp, const char* format, ...) __printf(2, 3);


/* #pragma mark - lists */

/*	A ring through the members themselves. The head is a member that belongs
	to no entry; an empty ring points at itself. */

struct list_head {
	struct list_head* next;
	struct list_head* prev;
};

#define LIST_HEAD_INIT(name)	{ &(name), &(name) }
#define LIST_HEAD(name)		struct list_head name = LIST_HEAD_INIT(name)
/* where a removed entry points: a use of it faults at once (not canonical) */
#define LIST_POISON1		((struct list_head*)0xdead000000000100ul)
#define LIST_POISON2		((struct list_head*)0xdead000000000122ul)


static inline void
INIT_LIST_HEAD(struct list_head* head)
{
	WRITE_ONCE(head->next, head);
	WRITE_ONCE(head->prev, head);
}


static inline void
__r5_list_link(struct list_head* entry, struct list_head* before,
	struct list_head* after)
{
	after->prev = entry;
	entry->next = after;
	entry->prev = before;
	WRITE_ONCE(before->next, entry);
}


static inline void
__r5_list_unlink(struct list_head* entry)
{
	entry->next->prev = entry->prev;
	WRITE_ONCE(entry->prev->next, entry->next);
}


static inline void
list_add(struct list_head* entry, struct list_head* head)
{
	__r5_list_link(entry, head, head->next);
}


static inline void
list_add_tail(struct list_head* entry, struct list_head* head)
{
	__r5_list_link(entry, head->prev, head);
}


static inline void
list_del(struct list_head* entry)
{
	__r5_list_unlink(entry);
	entry->next = LIST_POISON1;
	entry->prev = LIST_POISON2;
}


/* the entry still points at its neighbours, for who puts it back */
#define __list_del_entry(entry)	__r5_list_unlink(entry)


static inline void
list_del_init(struct list_head* entry)
{
	__r5_list_unlink(entry);
	INIT_LIST_HEAD(entry);
}


/*	The pair for a reader without the lock: when list_empty_careful() says
	true, everything the remover did before is visible to the reader, and the
	remover does not touch the entry any more. So next is written last. */
static inline void
list_del_init_careful(struct list_head* entry)
{
	__r5_list_unlink(entry);
	WRITE_ONCE(entry->prev, entry);
	__atomic_store_n(&entry->next, entry, __ATOMIC_RELEASE);
}


static inline bool
list_empty(const struct list_head* head)
{
	return READ_ONCE(head->next) == head;
}


static inline bool
list_empty_careful(const struct list_head* head)
{
	struct list_head* next = __atomic_load_n(&head->next, __ATOMIC_ACQUIRE);
	return next == head && next == READ_ONCE(head->prev);
}


/* the new head takes the place of the old one */
static inline void
list_replace(struct list_head* old, struct list_head* head)
{
	head->next = old->next;
	head->next->prev = head;
	head->prev = old->prev;
	head->prev->next = head;
}


static inline void
list_replace_init(struct list_head* old, struct list_head* head)
{
	list_replace(old, head);
	INIT_LIST_HEAD(old);
}


static inline void
list_move(struct list_head* entry, struct list_head* head)
{
	__r5_list_unlink(entry);
	list_add(entry, head);
}


static inline void
list_move_tail(struct list_head* entry, struct list_head* head)
{
	__r5_list_unlink(entry);
	list_add_tail(entry, head);
}


static inline void
list_splice_init(struct list_head* list, struct list_head* head)
{
	if (list_empty(list))
		return;
	list->next->prev = head;
	list->prev->next = head->next;
	head->next->prev = list->prev;
	WRITE_ONCE(head->next, list->next);
	INIT_LIST_HEAD(list);
}


#define list_entry(pointer, type, member)	container_of(pointer, type, member)
#define list_first_entry(head, type, member) \
	list_entry((head)->next, type, member)
#define list_first_entry_or_null(head, type, member) \
	(list_empty(head) ? NULL : list_first_entry(head, type, member))
#define list_last_entry(head, type, member) \
	list_entry((head)->prev, type, member)
#define list_next_entry(at, member) \
	list_entry((at)->member.next, __typeof__(*(at)), member)
#define list_prev_entry(at, member) \
	list_entry((at)->member.prev, __typeof__(*(at)), member)
#define list_for_each_entry_reverse(at, head, member) \
	for (at = list_last_entry(head, __typeof__(*at), member); \
		&at->member != (head); at = list_prev_entry(at, member))
#define list_for_each_entry(at, head, member) \
	for (at = list_first_entry(head, __typeof__(*at), member); \
		&at->member != (head); at = list_next_entry(at, member))
/* the loop may remove "at" itself, not the one after it */
#define list_for_each_entry_safe(at, after, head, member) \
	for (at = list_first_entry(head, __typeof__(*at), member), \
			after = list_next_entry(at, member); \
		&at->member != (head); \
		at = after, after = list_next_entry(after, member))


/* a list with one link; the rest is in r5_tree.h */
struct llist_node {
	struct llist_node* next;
};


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
	{ class_##name##_t _T = *p; leave; }
#define CLASS(name, variable) \
	class_##name##_t variable __cleanup(class_##name##_destructor) \
		= class_##name##_constructor
#define DEFINE_FREE(...)	/* no caller yet */
#define guard(name) \
	class_##name##_t __UNIQUE_ID(guard) \
		__cleanup(class_##name##_destructor) = class_##name##_constructor


/* #pragma mark - the layer */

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
#include <lx/sched.h>
#include <r5_memory.h>
#include <r5_tree.h>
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

#include <r5_user.h>
#include <r5_file.h>
#include <r5_mmap.h>


#endif	/* R5_LINUX_H */
