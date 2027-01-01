/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Arithmetic and bits, for r5_linux.h.
 */
#ifndef R5_MATH_H
#define R5_MATH_H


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
#define MAX_T(type, a, b)	((type)(a) > (type)(b) ? (type)(a) : (type)(b))
/* true only when the compiler knows it */
#define const_true(x)	__builtin_choose_expr(__is_constexpr(x), x, false)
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
#define clamp_val(value, low, high) \
	clamp_t(__typeof__(value), value, low, high)
#define clamp_t(type, value, low, high) \
	clamp((type)(value), (type)(low), (type)(high))
#define swap(a, b) \
	do { __typeof__(a) __swap = (a); (a) = (b); (b) = __swap; } while (0)

#define DIV_ROUND_UP(n, d)	(((n) + (d) - 1) / (d))
#define DIV_ROUND_DOWN_ULL(n, d)	((u64)(n) / (d))
#define DIV64_U64_ROUND_UP(n, d)	DIV_ROUND_UP((u64)(n), (u64)(d))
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
#define div_s64(n, d)		((s64)(n) / (s32)(d))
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
#define SZ_8		0x8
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


#endif	/* R5_MATH_H */
