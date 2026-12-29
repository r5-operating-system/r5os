/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Maps of bits; see r5_bits.h.
 */


#include <r5_linux.h>


/* the bits of word "i" that belong to a map of so many bits */
static unsigned long
part_of(unsigned int i, unsigned int bits)
{
	unsigned int left = bits - i * BITS_PER_LONG;
	return left >= BITS_PER_LONG ? ~0ul : BIT(left) - 1;
}


/* "flip" is ~0 to look for zeroes */
static unsigned long
find_next(const unsigned long* map, unsigned long size, unsigned long from,
	unsigned long flip)
{
	unsigned long i, word;

	if (from >= size)
		return size;
	i = BIT_WORD(from);
	word = (READ_ONCE(map[i]) ^ flip) & (~0ul << (from % BITS_PER_LONG));
	while (word == 0) {
		if (++i >= BITS_TO_LONGS(size))
			return size;
		word = READ_ONCE(map[i]) ^ flip;
	}
	return min(i * BITS_PER_LONG + __ffs(word), size);
}


unsigned long
find_next_bit(const unsigned long* map, unsigned long size, unsigned long from)
{
	return find_next(map, size, from, 0);
}


unsigned long
find_next_zero_bit(const unsigned long* map, unsigned long size,
	unsigned long from)
{
	return find_next(map, size, from, ~0ul);
}


unsigned long
find_last_bit(const unsigned long* map, unsigned long size)
{
	unsigned long i = BITS_TO_LONGS(size);

	while (i-- > 0) {
		unsigned long word = map[i] & part_of(i, size);
		if (word != 0)
			return i * BITS_PER_LONG + __fls(word);
	}
	return size;
}


void
bitmap_zero(unsigned long* map, unsigned int bits)
{
	memset(map, 0, BITS_TO_LONGS(bits) * sizeof(long));
}


void
bitmap_fill(unsigned long* map, unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < BITS_TO_LONGS(bits); i++)
		map[i] = part_of(i, bits);
}


void
bitmap_copy(unsigned long* to, const unsigned long* from, unsigned int bits)
{
	bitmap_or(to, from, from, bits);
}


void
bitmap_or(unsigned long* to, const unsigned long* a, const unsigned long* b,
	unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < BITS_TO_LONGS(bits); i++)
		to[i] = (a[i] | b[i]) & part_of(i, bits);
}


bool
bitmap_and(unsigned long* to, const unsigned long* a, const unsigned long* b,
	unsigned int bits)
{
	unsigned long any = 0;
	unsigned int i;

	for (i = 0; i < BITS_TO_LONGS(bits); i++) {
		to[i] = a[i] & b[i] & part_of(i, bits);
		any |= to[i];
	}
	return any != 0;
}


bool
bitmap_intersects(const unsigned long* a, const unsigned long* b,
	unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < BITS_TO_LONGS(bits); i++) {
		if ((a[i] & b[i] & part_of(i, bits)) != 0)
			return true;
	}
	return false;
}


unsigned int
bitmap_weight(const unsigned long* map, unsigned int bits)
{
	unsigned int count = 0;
	unsigned int i;

	for (i = 0; i < BITS_TO_LONGS(bits); i++)
		count += hweight_long(map[i] & part_of(i, bits));
	return count;
}


void
bitmap_shift_right(unsigned long* to, const unsigned long* from,
	unsigned int shift, unsigned int bits)
{
	unsigned int count = BITS_TO_LONGS(bits);
	unsigned int words = shift / BITS_PER_LONG;
	unsigned int rest = shift % BITS_PER_LONG;
	unsigned int i;

	/* upwards, so that a word is read before it is written */
	for (i = 0; i < count; i++) {
		unsigned long low = 0, high = 0;

		if (i + words < count)
			low = from[i + words] & part_of(i + words, bits);
		if (rest != 0 && i + words + 1 < count)
			high = from[i + words + 1] & part_of(i + words + 1, bits);
		to[i] = low >> rest | (rest != 0 ? high << (BITS_PER_LONG - rest) : 0);
	}
}


void
bitmap_from_arr32(unsigned long* to, const u32* from, unsigned int bits)
{
	unsigned int i;

	bitmap_zero(to, bits);
	for (i = 0; i < DIV_ROUND_UP(bits, 32); i++)
		to[i / 2] |= (unsigned long)from[i] << (i % 2 * 32);
	if (bits > 0)
		to[BIT_WORD(bits - 1)] &= part_of(BIT_WORD(bits - 1), bits);
}


void
bitmap_to_arr32(u32* to, const unsigned long* from, unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < DIV_ROUND_UP(bits, 32); i++)
		to[i] = from[i / 2] >> (i % 2 * 32);
	if (bits % 32 != 0)
		to[bits / 32] &= (1u << (bits % 32)) - 1;
}


void
bitmap_complement(unsigned long* to, const unsigned long* from,
	unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < BITS_TO_LONGS(bits); i++)
		to[i] = ~from[i] & part_of(i, bits);
}


unsigned long
bitmap_read(const unsigned long* map, unsigned long start, unsigned long bits)
{
	unsigned long value;
	unsigned int shift = start % 64;

	if (bits == 0 || bits > 64)
		return 0;
	value = map[start / 64] >> shift;
	if (shift + bits > 64)
		value |= map[start / 64 + 1] << (64 - shift);
	return value & (~0ul >> (64 - bits));
}


void
bitmap_write(unsigned long* map, unsigned long value, unsigned long start,
	unsigned long bits)
{
	unsigned long mask;
	unsigned int shift = start % 64;

	if (bits == 0 || bits > 64)
		return;
	mask = ~0ul >> (64 - bits);
	value &= mask;
	map += start / 64;
	map[0] = (map[0] & ~(mask << shift)) | value << shift;
	if (shift + bits > 64) {
		map[1] = (map[1] & ~(mask >> (64 - shift)))
			| value >> (64 - shift);
	}
}


void
bitmap_set(unsigned long* map, unsigned int start, unsigned int count)
{
	for (; count > 0; count--)
		__set_bit(start++, map);
}


void
bitmap_clear(unsigned long* map, unsigned int start, unsigned int count)
{
	for (; count > 0; count--)
		__clear_bit(start++, map);
}


int
bitmap_find_free_region(unsigned long* map, unsigned int bits, int order)
{
	unsigned long size = 1ul << order;
	unsigned long start;

	for (start = 0; start + size <= bits; start += size) {
		if (find_next_bit(map, start + size, start) == start + size) {
			bitmap_set(map, start, size);
			return start;
		}
	}
	return -ENOMEM;
}


void
bitmap_release_region(unsigned long* map, unsigned int start, int order)
{
	bitmap_clear(map, start, 1u << order);
}
