/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The parts of the layer that only amdgpu asks for: rows of bytes, the bus on a
 * card, tables of the firmware, and small names. No file of Linux is needed.
 */


#include <linux/acpi.h>
#include <linux/dma-fence.h>
#include <linux/dma-fence-unwrap.h>
#include <linux/i2c.h>
#include <linux/kfifo.h>

#include "test.h"


/* #pragma mark - rows of bytes */


static void
check_fifo(void)
{
	DECLARE_KFIFO(numbers, u32, 4);
	struct kfifo fifo;
	DEFINE_SPINLOCK(lock);
	u8 in[16], out[16];
	u32 number;
	int i, round;

	for (i = 0; i < 16; i++)
		in[i] = i + 1;
	CHECK(kfifo_alloc(&fifo, 0, GFP_KERNEL) == -EINVAL);
	/* 9 becomes 16 */
	CHECK(kfifo_alloc(&fifo, 9, GFP_KERNEL) == 0);
	CHECK(kfifo_len(&fifo) == 0 && kfifo_out(&fifo, out, 1) == 0);
	/* every place to begin, and over the end */
	for (round = 0; round < 40; round++) {
		CHECK(kfifo_in(&fifo, in, 11) == 11);
		CHECK(kfifo_in_spinlocked(&fifo, in + 11, 9, &lock) == 5);
		CHECK(kfifo_len(&fifo) == 16 && kfifo_in(&fifo, in, 1) == 0);
		memset(out, 0, sizeof(out));
		CHECK(kfifo_out_peek(&fifo, out, 7) == 7);
		CHECK(memcmp(in, out, 7) == 0 && kfifo_len(&fifo) == 16);
		CHECK(kfifo_out(&fifo, out, 13) == 13);
		CHECK(kfifo_out_spinlocked(&fifo, out + 13, 9, &lock) == 3);
		CHECK(memcmp(in, out, 16) == 0 && kfifo_len(&fifo) == 0);
		CHECK(kfifo_in(&fifo, in, 3) == 3 && kfifo_out(&fifo, out, 3) == 3);
	}
	/* the counters pass the highest number */
	fifo.lx_in = fifo.lx_out = -5;
	CHECK(kfifo_in(&fifo, in, 16) == 16 && kfifo_len(&fifo) == 16);
	CHECK(kfifo_out(&fifo, out, 16) == 16 && memcmp(in, out, 16) == 0);
	kfifo_free(&fifo);

	INIT_KFIFO(numbers);
	number = 77;
	for (i = 0; i < 4; i++)
		CHECK(kfifo_in(&numbers.lx_fifo, &number, 4) == 4);
	CHECK(kfifo_in(&numbers.lx_fifo, &number, 4) == 0);
}


/* #pragma mark - the bus on a card */

static int sTransfers, sBusy, sLocked;


static int
transfer(struct i2c_adapter* bus, struct i2c_msg* messages, int count)
{
	CHECK(bus->lock_ops == NULL ? mutex_is_locked(&bus->lx_lock)
		: sLocked == 1);
	sTransfers++;
	return sBusy-- > 0 ? -EAGAIN : count;
}


static void
lock_bus(struct i2c_adapter* bus, unsigned int flags)
{
	sLocked++;
}


static void
unlock_bus(struct i2c_adapter* bus, unsigned int flags)
{
	sLocked--;
}


static void
check_bus(void)
{
	static const struct i2c_algorithm algorithm = { .master_xfer = transfer };
	static const struct i2c_lock_operations locks = { .lock_bus = lock_bus,
		.unlock_bus = unlock_bus };
	struct i2c_adapter_quirks quirks = { .flags = I2C_AQ_COMB
			| I2C_AQ_COMB_WRITE_FIRST | I2C_AQ_COMB_READ_SECOND
			| I2C_AQ_COMB_SAME_ADDR | I2C_AQ_NO_ZERO_LEN,
		.max_write_len = 8, .max_read_len = 4, .max_comb_1st_msg_len = 2,
		.max_comb_2nd_msg_len = 6 };
	struct i2c_adapter* bus = kzalloc_obj(*bus);
	struct i2c_msg messages[3] = { { .addr = 0x50, .len = 2 },
		{ .addr = 0x50, .len = 6, .flags = I2C_M_RD }, { .len = 1 } };

	BUG_ON(bus == NULL);
	CHECK(i2c_add_adapter(bus) == -EINVAL);
	bus->algo = &algorithm;
	CHECK(i2c_add_adapter(bus) == 0);

	sTransfers = sBusy = 0;
	CHECK(i2c_transfer(bus, messages, 3) == 3 && sTransfers == 1);
	CHECK(i2c_transfer(bus, messages, 0) < 0 && sTransfers == 1);
	/* somebody else has the bus */
	bus->retries = 2;
	sBusy = 2;
	CHECK(i2c_transfer(bus, messages, 1) == 1 && sTransfers == 4);
	sBusy = 3;
	CHECK(i2c_transfer(bus, messages, 1) == -EAGAIN && sTransfers == 7);
	sBusy = 0;

	/* what the bus cannot do does not reach it */
	bus->quirks = &quirks;
	bus->lock_ops = &locks;
	CHECK(i2c_transfer(bus, messages, 2) == 2 && sTransfers == 8);
	messages[1].len = 1;
	CHECK(i2c_transfer(bus, messages, 3) == -EOPNOTSUPP);
	messages[1].len = 6;
	messages[0].len = 3;
	CHECK(i2c_transfer(bus, messages, 2) == -EOPNOTSUPP);
	/* alone it may be longer */
	CHECK(i2c_transfer(bus, messages, 1) == 1 && sTransfers == 9);
	messages[0].len = 9;
	CHECK(i2c_transfer(bus, messages, 1) == -EOPNOTSUPP);
	messages[0].len = 0;
	CHECK(i2c_transfer(bus, messages, 1) == -EOPNOTSUPP);
	messages[0].len = 2;
	messages[1].addr = 0x51;
	CHECK(i2c_transfer(bus, messages, 2) == -EOPNOTSUPP);
	messages[1].addr = 0x50;
	/* and this one alone is too long */
	CHECK(i2c_transfer(bus, &messages[1], 1) == -EOPNOTSUPP);
	messages[1].flags = 0;
	CHECK(i2c_transfer(bus, messages, 2) == -EOPNOTSUPP);
	messages[0].flags = messages[1].flags = I2C_M_RD;
	CHECK(i2c_transfer(bus, messages, 2) == -EOPNOTSUPP);
	CHECK(sTransfers == 9 && sLocked == 0);
	i2c_del_adapter(bus);
	kfree(bus);
}


/* #pragma mark - names */


static void
check_words(void)
{
	char small[4];
	unsigned long number = 5;
	long negative = 5;

	CHECK(strscpy(small, "abcdef") == -E2BIG && strcmp(small, "abc") == 0);
	CHECK(strscpy(small, "ab") == 2 && strscpy(small, "abcdef", 2) == -E2BIG);
	// cppcheck-suppress staticStringCompare ; the layer's own function is tested
	CHECK(strncasecmp("SPX", "spx\n", 3) == 0 && strncasecmp("a", "b", 1) < 0);
	CHECK(strnstr("113-D673-X", "D673", 20) != NULL);
	CHECK(strnstr("113-D673-X", "D673", 8) != NULL);
	CHECK(strnstr("113-D673-X", "D673", 7) == NULL);
	CHECK(strnstr("D6", "D673", 20) == NULL);
	CHECK(strends("a.bin", ".bin") && !strends("a.bi", ".bin"));
	CHECK(!strends("in", ".bin") && strends("x", ""));
	CHECK(sysfs_streq("on\n", "on") && sysfs_streq("on", "on\n"));
	CHECK(!sysfs_streq("on\nx", "on") && !sysfs_streq("on", "one"));
	CHECK(!sysfs_streq("on\n\n", "on") && sysfs_streq("", "\n"));
	CHECK(!sysfs_streq("\nx", "x") && !sysfs_streq("x", "\nx"));
	CHECK(kstrtoul("0xffffffffffffffff", 0, &number) == 0 && number == ~0ul);
	CHECK(kstrtol("-12", 10, &negative) == 0 && negative == -12);
	CHECK(kstrtoul("-1", 10, &number) == -EINVAL && number == ~0ul);

	CHECK(cpu_to_be16(0x1234) == 0x3412 && be32_to_cpu(0x11223344) == 0x44332211);
	CHECK(get_unaligned_le32("\0\1\2\3\4" + 1) == 0x04030201);
	CHECK(umin(3u, 1ull << 40) == 3 && min_not_zero(0, 4) == 4);
	CHECK(min_not_zero(3, 0) == 3 && min_not_zero(7, 4) == 4);
	CHECK(min_not_zero(0, 0) == 0 && abs(-4) == 4 && abs(4) == 4);
	CHECK(wrapping_sub(u8, 1, 3) == 254 && div64_s64(-9, 2) == -4);
	CHECK(DIV_ROUND_DOWN_ULL(9, 2) == 4);
}


static void
check_calendar(void)
{
	static const struct {
		s64 seconds;
		int offset, year, month, day, hour, minute, second, weekday, yearday;
	} kTimes[] = {
		{ 0, 0, 1970, 0, 1, 0, 0, 0, 4, 0 },
		{ -1, 0, 1969, 11, 31, 23, 59, 59, 3, 364 },
		{ 951782400, 0, 2000, 1, 29, 0, 0, 0, 2, 59 },
		{ 951868800, 0, 2000, 2, 1, 0, 0, 0, 3, 60 },
		{ 978307199, 0, 2000, 11, 31, 23, 59, 59, 0, 365 },
		{ 1798556645, 3600, 2026, 11, 29, 16, 4, 5, 2, 362 },
		{ 4107542400, 0, 2100, 2, 1, 0, 0, 0, 1, 59 }
	};
	struct tm now;
	int i;

	for (i = 0; i < ARRAY_SIZE(kTimes); i++) {
		time64_to_tm(kTimes[i].seconds, kTimes[i].offset, &now);
		CHECK(now.tm_year == kTimes[i].year - 1900);
		CHECK(now.tm_mon == kTimes[i].month && now.tm_mday == kTimes[i].day);
		CHECK(now.tm_hour == kTimes[i].hour && now.tm_min == kTimes[i].minute);
		CHECK(now.tm_sec == kTimes[i].second);
		CHECK(now.tm_wday == kTimes[i].weekday);
		CHECK(now.tm_yday == kTimes[i].yearday);
	}
}


static void
check_bits(void)
{
	unsigned long map[3], other[3];
	u32 words[4];
	int start, bits, i;

	for (bits = 1; bits <= 64; bits++) {
		for (start = 0; start < 100; start++) {
			unsigned long mask = ~0ul >> (64 - bits);
			unsigned long value = 0x9e3779b97f4a7c15ul & mask;

			memset(map, 0xff, sizeof(map));
			bitmap_write(map, 0x9e3779b97f4a7c15ul, start, bits);
			for (i = 0; i < 192; i++) {
				bool expected = i < start || i >= start + bits
					|| (value >> (i - start) & 1) != 0;

				if (test_bit(i, map) != expected)
					host_fail("bitmap_write()");
			}
			if (bitmap_read(map, start, bits) != value)
				host_fail("bitmap_read()");

			memset(map, 0, sizeof(map));
			bitmap_write(map, 0x9e3779b97f4a7c15ul, start, bits);
			if (bitmap_weight(map, 192) != hweight64(value))
				host_fail("bitmap_write() next to it");
		}
	}

	map[0] = 0x0123456789abcdeful;
	map[1] = ~0ul;
	words[3] = 7;
	bitmap_to_arr32(words, map, 70);
	CHECK(words[0] == 0x89abcdef && words[1] == 0x01234567);
	CHECK(words[2] == 0x3f && words[3] == 7);
	map[1] = 0;
	bitmap_complement(other, map, 70);
	CHECK(other[0] == ~map[0] && other[1] == 0x3f);
	map[0] = 1ul << 5;
	CHECK(test_bit_acquire(5, map) && !test_bit_acquire(6, map));
}


struct number {
	struct list_head link;
	struct rb_node node;
	struct hlist_node row;
	int value;
};


static bool
is_less(struct rb_node* a, const struct rb_node* b)
{
	return rb_entry(a, struct number, node)->value
		< rb_entry(b, struct number, node)->value;
}


static void
check_order(void)
{
	static const int kValues[] = { 5, 2, 9, 2, 1, 7, 1, 8 };
	enum { COUNT = ARRAY_SIZE(kValues) };
	struct rb_root_cached root = RB_ROOT_CACHED;
	struct number numbers[COUNT];
	struct number* at;
	struct number* other;
	struct rb_node* node;
	HLIST_HEAD(row);
	HLIST_HEAD(second);
	LIST_HEAD(list);
	LIST_HEAD(first);
	int i, lowest = INT_MAX, last = 0;

	for (i = 0; i < COUNT; i++) {
		bool isFirst = kValues[i] < lowest;

		numbers[i].value = kValues[i];
		lowest = min(lowest, kValues[i]);
		list_add_tail(&numbers[i].link, &list);
		hlist_add_head(&numbers[i].row, &row);
		CHECK((rb_add_cached(&numbers[i].node, &root, is_less) != NULL)
			== isFirst);
		CHECK(rb_entry(rb_first_cached(&root), struct number, node)->value
			== lowest);
	}
	/* the same value: who came first is first */
	CHECK(rb_first_cached(&root) == &numbers[4].node);
	for (node = rb_first_cached(&root); node != NULL; node = rb_next(node)) {
		CHECK(rb_entry(node, struct number, node)->value >= last);
		last = rb_entry(node, struct number, node)->value;
	}

	hlist_move_list(&row, &second);
	CHECK(hlist_empty(&row) && !hlist_empty(&second));
	hlist_del_init(second.first);
	CHECK(second.first == &numbers[COUNT - 2].row);
	hlist_move_list(&row, &second);
	CHECK(hlist_empty(&second));

	/* 5 2 9 | 2 1 7 1 8 */
	list_cut_before(&first, &list, &numbers[3].link);
	i = 0;
	list_for_each_entry(at, &first, link)
		CHECK(at == &numbers[i++]);
	CHECK(i == 3);
	CHECK(list.next == &numbers[3].link && numbers[3].link.prev == &list);
	/* nothing in front of it */
	list_cut_before(&first, &list, &numbers[3].link);
	CHECK(list_empty(&first) && list.next == &numbers[3].link);
	/* all of it */
	list_cut_before(&first, &list, &list);
	CHECK(list_empty(&list) && first.prev == &numbers[7].link);

	list_rotate_to_front(&numbers[6].link, &first);
	CHECK(first.next == &numbers[6].link && first.prev == &numbers[5].link);
	/* 1 8 2 1 7 */
	at = &numbers[3];
	i = 0;
	list_for_each_entry_continue_reverse(at, &first, link)
		i = i * 10 + at->value;
	CHECK(i == 81);
	at = &numbers[3];
	i = 0;
	list_for_each_entry_safe_from(at, other, &first, link) {
		i = i * 10 + at->value;
		list_del(&at->link);
	}
	CHECK(i == 217 && first.prev == &numbers[7].link);
}


static void
check_tables(void)
{
	DEFINE_XARRAY(table);
	struct radix_tree_root tree;
	int values[6];
	void* found[6];
	int i;

	for (i = 0; i < 6; i++) {
		CHECK(xa_insert_irq(&table, i < 3 ? i : i + 2, &values[i], GFP_KERNEL)
			== 0);
	}
	{
		XA_STATE(place, &table, 1);

		/* 0 1 2 _ _ 5 6 7 */
		xas_find_marked(&place, 100, XA_FREE_MARK);
		CHECK(place.xa_index == 3);
		place.xa_index = 5;
		xas_find_marked(&place, 100, XA_FREE_MARK);
		CHECK(place.xa_index == 8);
		place.xa_index = 5;
		xas_find_marked(&place, 7, XA_FREE_MARK);
		CHECK(place.xa_index == 7);
	}
	CHECK(xa_extract(&table, found, 1, 100, 3, XA_PRESENT) == 3);
	CHECK(found[0] == &values[1] && found[2] == &values[3]);
	CHECK(xa_extract(&table, found, 0, 6, 6, XA_PRESENT) == 5);
	xa_destroy(&table);

	INIT_RADIX_TREE(&tree, GFP_KERNEL);
	for (i = 0; i < 6; i++)
		CHECK(radix_tree_insert(&tree, i * 100, &values[i]) == 0);
	radix_tree_tag_set(&tree, 200, 0);
	radix_tree_tag_set(&tree, 500, 0);
	CHECK(radix_tree_gang_lookup_tag(&tree, found, 0, 6, 0) == 2);
	CHECK(found[0] == &values[2] && found[1] == &values[5]);
	radix_tree_tag_clear(&tree, 200, 0);
	CHECK(radix_tree_gang_lookup_tag(&tree, found, 0, 6, 0) == 1);
	for (i = 0; i < 6; i++)
		CHECK(radix_tree_delete(&tree, i * 100) == &values[i]);
}


static void
check_blocks(void)
{
	mempool_t* pool = mempool_create_kmalloc_pool(3, 100);
	void* blocks[3];
	int i;

	BUG_ON(pool == NULL);
	for (i = 0; i < 3; i++) {
		blocks[i] = mempool_alloc_preallocated(pool);
		CHECK(blocks[i] != NULL);
		memset(blocks[i], i, 100);
	}
	CHECK(mempool_alloc_preallocated(pool) == NULL);
	mempool_free(blocks[1], pool);
	CHECK(mempool_alloc_preallocated(pool) == blocks[1]);
	for (i = 0; i < 3; i++)
		mempool_free(blocks[i], pool);
	mempool_free(NULL, pool);
	mempool_destroy(pool);
	/* the heap asks twice */
	host_refuse_me(2);
	CHECK(mempool_create_kmalloc_pool(3, 100) == NULL);
	host_refuse_me(0);
}


/* #pragma mark - the computer */


static void
check_computer(void)
{
	const struct x86_cpu_id any[] = {
		{ boot_cpu_data.x86_vendor, X86_FAMILY_ANY, X86_MODEL_ANY, 1 }, { } };
	const struct x86_cpu_id exact[] = {
		{ 99, X86_FAMILY_ANY, X86_MODEL_ANY, 1 },
		{ boot_cpu_data.x86_vendor, boot_cpu_data.x86 + 1, X86_MODEL_ANY, 2 },
		{ boot_cpu_data.x86_vendor, boot_cpu_data.x86,
			boot_cpu_data.x86_model + 1, 3 },
		{ boot_cpu_data.x86_vendor, boot_cpu_data.x86,
			boot_cpu_data.x86_model, 4 }, { } };
	const struct x86_cpu_id other[] = {
		X86_MATCH_VENDOR_FAM(INTEL, 99, NULL),
		X86_MATCH_VENDOR_FAM(AMD, 99, NULL), { } };
	struct acpi_table_header* table;

	if (boot_cpu_data.x86_vendor != 0) {
		CHECK(x86_match_cpu(any) == any);
		CHECK(x86_match_cpu(exact) == &exact[3]);
	}
	CHECK(x86_match_cpu(other) == NULL);
	CHECK(topology_num_cores_per_package() >= 1);

	CHECK(acpi_get_table("none", 1, &table) == AE_NOT_FOUND && table == NULL);
	CHECK(acpi_get_table("none", 0, &table) == AE_NOT_FOUND && table == NULL);
#ifndef TEST_IN_KERNEL
	/* host.c has only the second one with this name */
	CHECK(acpi_get_table("R5TT", 1, &table) == AE_NOT_FOUND);
	CHECK(acpi_get_table("R5TT", 2, &table) == AE_OK && table->length == 36);
	CHECK(acpi_get_table("R5TT", 0, &table) == AE_NOT_FOUND);
#endif
}


/* #pragma mark - fences */


static const char*
fence_name(struct dma_fence* fence)
{
	return "amd";
}


static struct dma_fence*
make_fence(u64 context, u64 number, bool wide)
{
	static const struct dma_fence_ops kFence = { .get_driver_name = fence_name,
		.get_timeline_name = fence_name };
	static DEFINE_SPINLOCK(sLock);
	struct dma_fence* fence = kzalloc_obj(*fence);

	BUG_ON(fence == NULL);
	CHECK(!dma_fence_was_initialized(fence));
	if (wide)
		dma_fence_init64(fence, &kFence, &sLock, context, number);
	else
		dma_fence_init(fence, &kFence, &sLock, context, number);
	CHECK(dma_fence_was_initialized(fence));
	return fence;
}


static void
check_fences(void)
{
	struct dma_fence* a = make_fence(1, 0x100000001ull, true);
	struct dma_fence* b = make_fence(1, 0xffffffffull, true);
	struct dma_fence* c = make_fence(2, 1, false);
	struct dma_fence* d = make_fence(2, 0xffffffffull, false);
	struct dma_fence* all[6] = { b, d, dma_fence_get(a), c, a,
		dma_fence_get(c) };

	CHECK(dma_fence_is_later(a, b) && !dma_fence_is_later(b, a));
	CHECK(dma_fence_is_later(c, d) && !dma_fence_is_later(d, c));
	/* the difference does not fit in 32 bits */
	b->seqno = 0x200000001ull;
	CHECK(dma_fence_is_later(b, a) && !dma_fence_is_later(a, b));
	b->seqno = 5;

	CHECK(!dma_fence_was_initialized(NULL));
	CHECK(dma_fence_dedup_array(all, 0) == 0);
	CHECK(dma_fence_dedup_array(all, 6) == 2);
	CHECK(all[0] == a && all[1] == c);
	CHECK(kref_read(&a->refcount) == 1 && kref_read(&c->refcount) == 1);
	dma_fence_put(a);
	dma_fence_put(c);
	rcu_barrier();
}


void
test_amd_names(void)
{
	check_fifo();
	check_bus();
	check_words();
	check_calendar();
	check_bits();
	check_order();
	check_tables();
	check_blocks();
	check_computer();
	check_fences();
}
