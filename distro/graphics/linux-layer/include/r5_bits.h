/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Counting and finding bits, fields of a register, and maps of bits
 * (linux/bitops.h, bitfield.h, bitmap.h, find.h).
 *
 * A map is an array of longs. Bits of the last long that are past its end have
 * no meaning: what reads a map leaves them out, what writes one makes them 0.
 */
#ifndef R5_BITS_H
#define R5_BITS_H


/* #pragma mark - one value */

/*	Haiku's kernel has nothing for the compiler to call, and not every processor
	has the instruction: pairs, then fours, then bytes, which a product adds. */
static __always_inline unsigned int
__r5_hweight(u64 value)
{
	value -= value >> 1 & 0x5555555555555555ull;
	value = (value & 0x3333333333333333ull)
		+ (value >> 2 & 0x3333333333333333ull);
	value = (value + (value >> 4)) & 0x0f0f0f0f0f0f0f0full;
	return value * 0x0101010101010101ull >> 56;
}


/* also in the value of a constant */
#define hweight64(value) \
	(__builtin_constant_p(value) \
		? (unsigned int)__builtin_popcountll((u64)(value)) \
		: __r5_hweight((u64)(value)))
#define hweight8(value)		hweight64((u8)(value))
#define hweight16(value)	hweight64((u16)(value))
#define hweight32(value)	hweight64((u32)(value))
#define hweight_long(value)	hweight64(value)

/* the first bit is 1 and "none" is 0 */
#define ffs(value)		__builtin_ffs((int)(value))


static __always_inline int
fls(unsigned int value)
{
	return value == 0 ? 0 : 32 - __builtin_clz(value);
}


static __always_inline int
fls64(u64 value)
{
	return value == 0 ? 0 : 64 - __builtin_clzll(value);
}


#define fls_long(value)		fls64(value)

/* the first bit is 0, and there has to be one */
#define __ffs(value)		((unsigned long)__builtin_ctzl(value))
#define __ffs64(value)		__ffs(value)
/* the last bit makes no difference, but for 0, which TTM asks for: 0 */
#define __fls(value)		((unsigned long)(63 - __builtin_clzl((value) | 1ul)))
#define ffz(value)		__ffs(~(unsigned long)(value))

#define rounddown_pow_of_two(n)	(1ul << ilog2(n))
/* the smallest order for which 1 << order is enough */
#define order_base_2(n)		((n) <= 1 ? 0 : ilog2((n) - 1) + 1)

#define BITS_PER_TYPE(type)	(sizeof(type) * BITS_PER_BYTE)


/* "bit" is the highest bit of a number with a sign */
static inline s64
sign_extend64(u64 value, int bit)
{
	return (s64)(value << (63 - bit)) >> (63 - bit);
}


static inline s32
sign_extend32(u32 value, int bit)
{
	return (s32)(value << (31 - bit)) >> (31 - bit);
}


/*	These two do not write when the bit is right already. i915 calls the first
	one on a word in which another thread may set another bit; writing the old
	word again would lose that one. */
static __always_inline bool
__test_and_set_bit(long bit, volatile unsigned long* words)
{
	if (test_bit(bit, words))
		return true;
	__set_bit(bit, words);
	return false;
}


static __always_inline bool
__test_and_clear_bit(long bit, volatile unsigned long* words)
{
	if (!test_bit(bit, words))
		return false;
	__clear_bit(bit, words);
	return true;
}


#define __assign_bit(bit, words, value) \
	((value) ? __set_bit(bit, words) : __clear_bit(bit, words))
#define assign_bit(bit, words, value) \
	((value) ? set_bit(bit, words) : clear_bit(bit, words))


/* #pragma mark - fields of a register */

/*	The mask says where the field is; it is a constant of one or more bits next
	to each other. A constant value that does not fit does not compile. */

#define __bf_shf(mask)		(__builtin_ffsll(mask) - 1)
#define __r5_field_max(mask) \
	((__typeof__(mask))((mask) >> __bf_shf(mask)))
/*	Adding the lowest bit carries through the whole field when it is in one piece.
	Without __bf_shf(): for a field up to bit 63 GCC 13 does not count that as a
	constant here. */
#define __r5_check_mask(mask) \
	BUILD_BUG_ON_ZERO((mask) == 0 || ((u64)(mask) \
		& ((u64)(mask) + ((u64)(mask) & (~(u64)(mask) + 1)))) != 0)
#define FIELD_MAX(mask)		(__r5_field_max(mask) + __r5_check_mask(mask))
#define FIELD_FIT(mask, value) \
	(((u64)(value) & ~(u64)__r5_field_max(mask)) == 0)
#define FIELD_PREP(mask, value) \
	(((__typeof__(mask))(((__typeof__(mask))(value) << __bf_shf(mask)) \
		& (mask))) + __r5_check_mask(mask) + BUILD_BUG_ON_ZERO( \
		__builtin_choose_expr(__is_constexpr(value), \
			~__r5_field_max(mask) & (value), 0)))
#define FIELD_GET(mask, value) \
	((__typeof__(mask))(((value) & (mask)) >> __bf_shf(mask)) \
		+ __r5_check_mask(mask))

/* what the headers for programs use */
#define __GENMASK(high, low)		GENMASK(high, low)
#define __GENMASK_ULL(high, low)	GENMASK_ULL(high, low)


/* #pragma mark - finding */

/* the first one from "from" on, or "size" */
unsigned long find_next_bit(const unsigned long* map, unsigned long size,
	unsigned long from);
unsigned long find_next_zero_bit(const unsigned long* map, unsigned long size,
	unsigned long from);
unsigned long find_last_bit(const unsigned long* map, unsigned long size);

#define find_first_bit(map, size)	find_next_bit(map, size, 0)
#define find_first_zero_bit(map, size)	find_next_zero_bit(map, size, 0)

#define for_each_set_bit(bit, map, size) \
	for ((bit) = find_first_bit(map, size); (bit) < (size); \
		(bit) = find_next_bit(map, size, (bit) + 1))
#define for_each_clear_bit(bit, map, size) \
	for ((bit) = find_first_zero_bit(map, size); (bit) < (size); \
		(bit) = find_next_zero_bit(map, size, (bit) + 1))


/* #pragma mark - maps */

#define bitmap_zalloc(bits, flags) \
	((unsigned long*)kcalloc(BITS_TO_LONGS(bits), sizeof(long), flags))
#define bitmap_free(map)	kfree(map)

void bitmap_zero(unsigned long* map, unsigned int bits);
void bitmap_fill(unsigned long* map, unsigned int bits);
void bitmap_copy(unsigned long* to, const unsigned long* from,
	unsigned int bits);
void bitmap_or(unsigned long* to, const unsigned long* a,
	const unsigned long* b, unsigned int bits);
/* whether anything is left */
bool bitmap_and(unsigned long* to, const unsigned long* a,
	const unsigned long* b, unsigned int bits);
bool bitmap_intersects(const unsigned long* a, const unsigned long* b,
	unsigned int bits);
unsigned int bitmap_weight(const unsigned long* map, unsigned int bits);
/* bit "shift" becomes bit 0; "to" may be "from" */
void bitmap_shift_right(unsigned long* to, const unsigned long* from,
	unsigned int shift, unsigned int bits);
void bitmap_from_arr32(unsigned long* to, const u32* from, unsigned int bits);
void bitmap_to_arr32(u32* to, const unsigned long* from, unsigned int bits);
/* every bit the other way round */
void bitmap_complement(unsigned long* to, const unsigned long* from,
	unsigned int bits);
/* a number of 1 to 64 bits that begins at bit "start" */
unsigned long bitmap_read(const unsigned long* map, unsigned long start,
	unsigned long bits);
void bitmap_write(unsigned long* map, unsigned long value, unsigned long start,
	unsigned long bits);
void bitmap_set(unsigned long* map, unsigned int start, unsigned int count);
void bitmap_clear(unsigned long* map, unsigned int start, unsigned int count);
/* 1 << order bits next to each other, at a multiple of that; -ENOMEM when
 * there is no such place */
int bitmap_find_free_region(unsigned long* map, unsigned int bits, int order);
void bitmap_release_region(unsigned long* map, unsigned int start, int order);

#define bitmap_empty(map, bits)	(find_first_bit(map, bits) >= (bits))
#define bitmap_full(map, bits)	(find_first_zero_bit(map, bits) >= (bits))


/*	The same index; past the end it is 0, also while the processor only guesses
	that a check before it passed. */
#define array_index_nospec(index, size) ({ \
	__typeof__(index) __index = (index); \
	(__typeof__(index))(__index & array_index_mask_nospec(__index, size)); \
})


/* #pragma mark - an average that forgets */

/*	Each new value counts for 1 / weight. The average has "precision" bits behind
	the point; the first value is taken as it is. */
#define DECLARE_EWMA(name, precision, weight) \
	struct ewma_##name { \
		unsigned long internal; \
	}; \
	static inline void \
	ewma_##name##_init(struct ewma_##name* average) \
	{ average->internal = 0; } \
	static inline unsigned long \
	ewma_##name##_read(const struct ewma_##name* average) \
	{ return READ_ONCE(average->internal) >> (precision); } \
	static inline void \
	ewma_##name##_add(struct ewma_##name* average, unsigned long value) \
	{ \
		unsigned long old = READ_ONCE(average->internal); \
		value <<= (precision); \
		WRITE_ONCE(average->internal, old == 0 ? value \
			: (old * ((weight) - 1) + value) / (weight)); \
	}


#endif	/* R5_BITS_H */
