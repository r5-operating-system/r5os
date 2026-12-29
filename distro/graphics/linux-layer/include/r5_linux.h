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
/* bytes, not a text that ends with 0 */
#define __nonstring	__attribute__((nonstring))
#define __deprecated
#define __r5_pragma(...)	_Pragma(#__VA_ARGS__)
#define __diag_push()	__r5_pragma(GCC diagnostic push)
#define __diag_pop()	__r5_pragma(GCC diagnostic pop)
#define __diag_ignore_all(warning, why)	__r5_pragma(GCC diagnostic ignored warning)
/* an array without a size where the language has no place for one */
#define DECLARE_FLEX_ARRAY(type, name) \
	struct { \
		struct { } __before_##name; \
		type name[]; \
	}
#define __init
#define __exit
#define __read_mostly
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_FIRMWARE(x)
#define MODULE_IMPORT_NS(x)
#define MODULE_DEVICE_TABLE(bus, table)
#define MODULE_PARM_DESC(name, text)
/* a setting keeps the value that the driver gives it */
#define module_param(name, type, perm)
#define module_param_named(name, variable, type, perm)
#define module_param_named_unsafe(name, variable, type, perm)
#define module_param_string(name, variable, size, perm)
#define module_param_cb(name, operations, variable, perm)
#define module_param_cb_unsafe(name, operations, variable, perm)
/*	What a file does first and last. Nobody calls it by itself: R5's shell calls
	lx_module_<function>(), in the order that it needs. */
#define module_init(function) \
	int lx_module_##function(void); \
	int lx_module_##function(void) { return function(); }
#define module_exit(function) \
	void lx_module_##function(void); \
	void lx_module_##function(void) { function(); }
#define subsys_initcall(function)	module_init(function)
#define THIS_MODULE	((struct module*)NULL)
/* the build of a driver says its name */
#ifndef KBUILD_MODNAME
#	define KBUILD_MODNAME	"driver"
#endif

/*	1 when the option is defined as 1, and 0 when it is not defined: an option
	that is 1 makes two arguments of the one, and moves the 1 to second place */
#define IS_ENABLED(option)	__r5_enabled(option)
/* there is one add-on, so what is enabled can be reached */
#define IS_REACHABLE(option)	IS_ENABLED(option)
/* nothing is a module of its own */
#define IS_BUILTIN(option)	IS_ENABLED(option)
#define IS_MODULE(option)	0
/* the pointer, or NULL when the option is off */
#define PTR_IF(condition, pointer)	((condition) ? (pointer) : NULL)
#define __r5_enabled(value)	__r5_enabled_value(__r5_shift_##value)
#define __r5_enabled_value(shift)	__r5_second(shift 1, 0)
#define __r5_second(first, second, ...)	second
#define __r5_shift_1	0,

/* the address of the code that called this function, for a message */
#define _RET_IP_	((unsigned long)__builtin_return_address(0))
/* the address of the code that asks */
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

/* also for what is only known after the compiler simplified it */
#define __r5_build_bug(name, condition, text) \
	do { \
		extern void name(void) __attribute__((error(text))); \
		if (condition) \
			name(); \
	} while (0)
#define BUILD_BUG_ON_MSG(condition, text) \
	__r5_build_bug(__UNIQUE_ID(build_bug), condition, text)
#define BUILD_BUG_ON(condition) \
	BUILD_BUG_ON_MSG(condition, "not true: " #condition)
#define __r5_static_assert(condition, text, ...) \
	_Static_assert(condition, text)
#define static_assert(condition, ...) \
	__r5_static_assert(condition, ##__VA_ARGS__, #condition)
#define BUILD_BUG_ON_NOT_POWER_OF_2(n) \
	BUILD_BUG_ON((n) == 0 || ((n) & ((n) - 1)) != 0)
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


/* #pragma mark - arithmetic */

#define __same_type(a, b) \
	__builtin_types_compatible_p(__typeof__(a), __typeof__(b))
#define __must_be_array(a)	BUILD_BUG_ON_ZERO(__same_type(a, &(a)[0]))
#define ARRAY_SIZE(a)	(sizeof(a) / sizeof((a)[0]) + __must_be_array(a))
/* 1, or it does not compile */
#define typecheck(type, x) \
	({ _Static_assert(__same_type(type, x), "another type"); 1; })
#define is_signed_type(type)	((type)-1 < (type)1)
#define is_unsigned_type(type)	(!is_signed_type(type))
/*	Whether the language itself calls it a constant. Then the product is a null
	pointer constant, which takes the type of the other side (C11, 6.5.15). */
#define __is_constexpr(x) \
	_Generic((1 ? (void*)((long)(x) * 0l) : (int*)0), int*: 1, void*: 0)

#define typeof_member(type, member)	__typeof__(((type*)0)->member)
#define offsetofend(type, member) \
	(offsetof(type, member) + sizeof(((type*)0)->member))

#define container_of(pointer, type, member) ({ \
	void* __member = (void*)(pointer); \
	_Static_assert(__builtin_types_compatible_p(__typeof__(*(pointer)), \
			__typeof__(((type*)0)->member)) \
		|| __builtin_types_compatible_p(__typeof__(*(pointer)), void), \
		"the pointer is not of this member"); \
	(type*)((char*)__member - offsetof(type, member)); \
})

/* const in, const out */
#define container_of_const(pointer, type, member) \
	_Generic(pointer, \
		const __typeof__(*(pointer))*: \
			(const type*)container_of(pointer, type, member), \
		default: container_of(pointer, type, member))

#define __R5_PICK(a, b, op, x, y) \
	({ __auto_type x = (a); __auto_type y = (b); x op y ? x : y; })
#define min(a, b)	__R5_PICK(a, b, <, __UNIQUE_ID(left), \
	__UNIQUE_ID(right))
/* of two without a sign, also when their types differ */
#define umin(a, b)	min((u64)(a), (u64)(b))
/* 0 stands for "no limit" */
#define min_not_zero(a, b) ({ \
	__typeof__(a) __a = (a); \
	__typeof__(b) __b = (b); \
	__a == 0 ? __b : (__b == 0 ? __a : min(__a, __b)); \
})
/* for a constant, so plain; the arguments are used twice */
#define MIN(a, b)	((a) < (b) ? (a) : (b))
#define MAX(a, b)	((a) > (b) ? (a) : (b))
#define abs(x) ({ \
	__typeof__(x) __abs = (x); \
	__abs < 0 ? -__abs : __abs; \
})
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
#define DIV_ROUND_DOWN_ULL(n, d)	((u64)(n) / (d))
#define DIV_ROUND_UP_ULL(n, d)	((u64)DIV_ROUND_UP((u64)(n), (d)))
#define __r5_is_unsigned(x)	((__typeof__(x))-1 > (__typeof__(x))1)
/*	A half goes away from 0. A type without negative numbers has nothing to take
	off: 0u - 1 is the largest number there is. */
#define DIV_ROUND_CLOSEST(n, d) ({ \
	__auto_type __n = (n); \
	__auto_type __d = (d); \
	__r5_is_unsigned(__n) || __r5_is_unsigned(__d) || (__n > 0) == (__d > 0) \
		? (__n + __d / 2) / __d : (__n - __d / 2) / __d; \
})
#define __KERNEL_DIV_ROUND_CLOSEST(n, d)	DIV_ROUND_CLOSEST(n, d)
#define DIV_ROUND_CLOSEST_ULL(n, d)	(((u64)(n) + (d) / 2) / (d))
#define ALIGN(x, a)	(((x) + ((__typeof__(x))(a) - 1)) & ~((__typeof__(x))(a) - 1))
#define PTR_ALIGN(pointer, a) \
	((__typeof__(pointer))ALIGN((unsigned long)(pointer), a))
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
#define div64_s64(n, d)		((s64)(n) / (s64)(d))
#define div64_ul(n, d)		div64_u64(n, d)
#define mul_u32_u32(a, b)	((u64)(u32)(a) * (u32)(b))
/* n becomes the answer, and the rest is the value */
#define do_div(n, d) ({ \
	u32 __d = (d); \
	u32 __rest = (u64)(n) % __d; \
	(n) = (u64)(n) / __d; \
	__rest; \
})
/* x * n / d, where x * n may be too much */
#define mult_frac(x, n, d) ({ \
	__typeof__(x) __x = (x); \
	__typeof__(n) __n = (n); \
	__typeof__(d) __d = (d); \
	__x / __d * __n + __x % __d * __n / __d; \
})

#define check_add_overflow(a, b, d)	__builtin_add_overflow(a, b, d)
#define check_sub_overflow(a, b, d)	__builtin_sub_overflow(a, b, d)
#define check_mul_overflow(a, b, d)	__builtin_mul_overflow(a, b, d)


static inline u64
div64_u64_rem(u64 number, u64 divisor, u64* _rest)
{
	*_rest = number % divisor;
	return number / divisor;
}


static inline u64
div_u64_rem(u64 number, u32 divisor, u32* _rest)
{
	*_rest = number % divisor;
	return number / divisor;
}


static inline u64
mul_u64_u32_div(u64 a, u32 b, u32 divisor)
{
	/*	The product can take more than 64 bits. Dividing 128 bits in C calls a
		function of the compiler that Haiku's kernel does not have, and the
		processor does it in one step. The rest of the upper half goes first, so
		the answer always fits: only its lower 64 bits count. */
	u64 low;
	u64 high;
	u64 answer;

	asm("mulq %3" : "=a"(low), "=d"(high) : "a"(a), "rm"((u64)b) : "cc");
	asm("divq %4" : "=a"(answer), "=d"(high)
		: "a"(low), "d"(high % divisor), "rm"((u64)divisor) : "cc");
	return answer;
}


/* Linux's own file for this may come after these */
#define __LINUX_OVERFLOW_H
#define type_max(type) \
	((__typeof__(type))(is_signed_type(__typeof__(type)) \
		? ~0ull >> (65 - sizeof(type) * 8) : ~0ull >> (64 - sizeof(type) * 8)))
#define type_min(type)	((__typeof__(type))(is_signed_type(__typeof__(type)) \
	? -type_max(type) - 1 : 0))
/* whether that type cannot hold the number */
#define overflows_type(number, type) \
	__builtin_add_overflow_p(number, 0, (__typeof__(type))0)
#define castable_to_type(number, type) \
	__builtin_choose_expr(__is_constexpr(number), \
		!overflows_type(number, type), __same_type(number, type))
/* whether a range goes past "end"; the second one lets it start there */
#define range_overflows(start, size, end) ({ \
	__auto_type __start = (start); \
	__auto_type __size = (size); \
	__auto_type __end = (end); \
	__start >= __end || __size > __end - __start; \
})
#define range_end_overflows(start, size, end) ({ \
	__auto_type __start = (start); \
	__auto_type __size = (size); \
	__auto_type __end = (end); \
	__start > __end || __size > __end - __start; \
})
#define range_overflows_t(type, start, size, end) \
	range_overflows((type)(start), (type)(size), (type)(end))
#define range_end_overflows_t(type, start, size, end) \
	range_end_overflows((type)(start), (type)(size), (type)(end))


#define SZ_1		0x1
#define SZ_4		0x4
#define SZ_256		0x100
#define SZ_1K		0x400
#define SZ_2K		0x800
#define SZ_4K		0x1000
#define SZ_8K		0x2000
#define SZ_16K		0x4000
#define SZ_32K		0x8000
#define SZ_64K		0x10000
#define SZ_128K		0x20000
#define SZ_256K		0x40000
#define SZ_512K		0x80000
#define SZ_1M		0x100000
#define SZ_2M		0x200000
#define SZ_4M		0x400000
#define SZ_8M		0x800000
#define SZ_16M		0x1000000
#define SZ_256M		0x10000000
#define SZ_512M		0x20000000
#define SZ_1G		0x40000000
#define SZ_4G		0x100000000ull
#define SZ_8G		0x200000000ull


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
/* of one type, and only where the bit is in it */
#define __R5_BIT(type, n) \
	((type)(((type)1 << (n)) + BUILD_BUG_ON_ZERO( \
		__builtin_choose_expr(__is_constexpr(n), \
			(n) >= sizeof(type) * BITS_PER_BYTE, 0))))
#define BIT_U8(n)	__R5_BIT(u8, n)
#define BIT_U16(n)	__R5_BIT(u16, n)
#define BIT_U32(n)	__R5_BIT(u32, n)
#define BIT_U64(n)	__R5_BIT(u64, n)
#define __R5_GENMASK(type, high, low) \
	((type)((type)GENMASK_ULL(high, low) + BUILD_BUG_ON_ZERO( \
		__builtin_choose_expr(__is_constexpr((low) > (high)), \
			(low) > (high) || (high) >= sizeof(type) * BITS_PER_BYTE, 0))))
#define GENMASK_U8(high, low)	__R5_GENMASK(u8, high, low)
#define GENMASK_U16(high, low)	__R5_GENMASK(u16, high, low)
#define GENMASK_U32(high, low)	__R5_GENMASK(u32, high, low)
#define GENMASK_U64(high, low)	__R5_GENMASK(u64, high, low)
#define DECLARE_BITMAP(name, bits)	unsigned long name[BITS_TO_LONGS(bits)]


static __always_inline bool
test_bit(long bit, const volatile unsigned long* words)
{
	return (READ_ONCE(words[BIT_WORD(bit)]) & BIT_MASK(bit)) != 0;
}


/* what the other processor wrote before it set the bit is visible after this */
static inline bool
test_bit_acquire(long bit, const volatile unsigned long* words)
{
	return (__atomic_load_n(&words[bit / 64], __ATOMIC_ACQUIRE) >> (bit % 64)
		& 1) != 0;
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


/*	i915 looks at both sides of an entry without the lock that its writer has. */
static inline void
__r5_list_link(struct list_head* entry, struct list_head* before,
	struct list_head* after)
{
	WRITE_ONCE(after->prev, entry);
	WRITE_ONCE(entry->next, after);
	WRITE_ONCE(entry->prev, before);
	WRITE_ONCE(before->next, entry);
}


static inline void
__r5_list_unlink(struct list_head* entry)
{
	WRITE_ONCE(entry->next->prev, entry->prev);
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
	WRITE_ONCE(entry->next, LIST_POISON1);
	WRITE_ONCE(entry->prev, LIST_POISON2);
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
	WRITE_ONCE(head->next, old->next);
	WRITE_ONCE(head->next->prev, head);
	/* in this order an empty list gives an empty list */
	WRITE_ONCE(head->prev, old->prev);
	WRITE_ONCE(head->prev->next, head);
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
	WRITE_ONCE(list->next->prev, head);
	WRITE_ONCE(list->prev->next, head->next);
	WRITE_ONCE(head->next->prev, list->prev);
	WRITE_ONCE(head->next, list->next);
	INIT_LIST_HEAD(list);
}


/* puts them behind "head", or before it; the list itself is then of no use */
static inline void
list_splice(struct list_head* list, struct list_head* head)
{
	struct list_head copy = LIST_HEAD_INIT(copy);

	if (list_empty(list))
		return;
	list_replace(list, &copy);
	list_splice_init(&copy, head);
}


#define list_splice_tail(list, head)	list_splice(list, (head)->prev)
/* makes it the first; the head goes in front of it */
#define list_rotate_to_front(entry, head)	list_move_tail(head, entry)


/* to "first" goes what comes before "entry", which stays in "head" */
static inline void
list_cut_before(struct list_head* first, struct list_head* head,
	struct list_head* entry)
{
	INIT_LIST_HEAD(first);
	if (head->next == entry)
		return;
	WRITE_ONCE(first->next, head->next);
	WRITE_ONCE(first->next->prev, first);
	WRITE_ONCE(first->prev, entry->prev);
	WRITE_ONCE(first->prev->next, first);
	WRITE_ONCE(head->next, entry);
	WRITE_ONCE(entry->prev, head);
}


#define list_splice_tail_init(list, head)	list_splice_init(list, (head)->prev)


/* "first" up to and including "last", which are in one list, before "head" */
static inline void
list_bulk_move_tail(struct list_head* head, struct list_head* first,
	struct list_head* last)
{
	WRITE_ONCE(first->prev->next, last->next);
	WRITE_ONCE(last->next->prev, first->prev);

	WRITE_ONCE(head->prev->next, first);
	WRITE_ONCE(first->prev, head->prev);
	WRITE_ONCE(last->next, head);
	WRITE_ONCE(head->prev, last);
}


#define list_is_first(entry, head)	((entry)->prev == (head))
#define list_is_last(entry, head)	((entry)->next == (head))
#define list_is_head(entry, head)	((entry) == (head))
#define list_is_singular(head) \
	(!list_empty(head) && (head)->next == (head)->prev)
#define list_for_each(at, head) \
	for (at = (head)->next; at != (head); at = at->next)
#define list_for_each_prev(at, head) \
	for (at = (head)->prev; at != (head); at = at->prev)
#define list_for_each_prev_safe(at, before, head) \
	for (at = (head)->prev, before = at->prev; at != (head); \
		at = before, before = at->prev)
#define list_for_each_safe(at, after, head) \
	for (at = (head)->next, after = at->next; at != (head); \
		at = after, after = at->next)


static inline size_t
list_count_nodes(struct list_head* head)
{
	struct list_head* at;
	size_t count = 0;

	list_for_each(at, head)
		count++;
	return count;
}


/* more than 0 when a comes after b; the same ones stay in their order */
void list_sort(void* data, struct list_head* head,
	int (*compare)(void* data, const struct list_head* a,
		const struct list_head* b));

/* a loop that leaves some out, and may have an "else" after it */
#define for_each_if(condition)	if (!(condition)) { } else

#define list_entry(pointer, type, member)	container_of(pointer, type, member)
#define list_first_entry(head, type, member) \
	list_entry((head)->next, type, member)
#define list_first_entry_or_null(head, type, member) \
	(list_empty(head) ? NULL : list_first_entry(head, type, member))
#define list_last_entry(head, type, member) \
	list_entry((head)->prev, type, member)
#define list_last_entry_or_null(head, type, member) \
	(list_empty(head) ? NULL : list_last_entry(head, type, member))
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
#define list_for_each_entry_safe_reverse(at, before, head, member) \
	for (at = list_last_entry(head, __typeof__(*at), member), \
			before = list_prev_entry(at, member); \
		&at->member != (head); \
		at = before, before = list_prev_entry(before, member))
/* after "at", or from it on */
/* the difference in that type, also when it went past the highest number */
#define wrapping_sub(type, a, b)	((type)((type)(a) - (type)(b)))
#define list_for_each_entry_continue(at, head, member) \
	for (at = list_next_entry(at, member); &at->member != (head); \
		at = list_next_entry(at, member))
#define list_for_each_entry_continue_reverse(at, head, member) \
	for (at = list_prev_entry(at, member); &at->member != (head); \
		at = list_prev_entry(at, member))
#define list_for_each_entry_safe_from(at, after, head, member) \
	for (after = list_next_entry(at, member); &at->member != (head); \
		at = after, after = list_next_entry(after, member))
#define list_for_each_entry_from(at, head, member) \
	for (; &at->member != (head); at = list_next_entry(at, member))
#define list_for_each_entry_from_reverse(at, head, member) \
	for (; &at->member != (head); at = list_prev_entry(at, member))
/* in a safe loop, after the lock was let go */
#define list_safe_reset_next(at, after, member) \
	((void)((after) = list_next_entry(at, member)))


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
