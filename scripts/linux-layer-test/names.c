/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The many small names: bits and maps of bits, text and numbers, lists, and
 * what a driver asks of the system. Maps are compared with a plain array.
 */


#include "test.h"


#define BITS	200

static u32 sSeed = 12345;


static u32
chance(u32 end)
{
	sSeed = sSeed * 1664525 + 1013904223;
	return (sSeed >> 8) % end;
}


/* #pragma mark - bits */


struct map {
	unsigned long words[BITS_TO_LONGS(BITS) + 1];
	u8 plain[BITS + BITS_PER_LONG];
};


/* with some of them close together, and dirt after the end */
static void
fill(struct map* map, unsigned int bits)
{
	int how = chance(4);
	unsigned int i;

	memset(map, 0, sizeof(*map));
	for (i = 0; i < ARRAY_SIZE(map->plain); i++) {
		map->plain[i] = how == 0 ? 0 : how == 1 ? 1 : chance(how == 2 ? 40 : 2);
		map->plain[i] = map->plain[i] == 1;
		if (i >= bits)
			map->plain[i] = 1;
		if (map->plain[i])
			__set_bit(i, map->words);
	}
}


static bool
same(const unsigned long* words, const u8* plain, unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < bits; i++) {
		if (test_bit(i, words) != plain[i])
			return false;
	}
	/* and nothing after it */
	for (; i % BITS_PER_LONG != 0; i++) {
		if (test_bit(i, words))
			return false;
	}
	return true;
}


static void
check_maps(void)
{
	static const u32 kHalves[] = { 0x11111111, 0x22222222, 0x33333333 };
	static struct map a, b;
	unsigned long out[BITS_TO_LONGS(BITS) + 1];
	u8 plain[BITS];
	int round;

	for (round = 0; round < 4000; round++) {
		unsigned int bits = 1 + chance(BITS);
		unsigned int from = chance(bits + 2);
		unsigned int count = 0;
		unsigned int i, last = bits;
		bool common = false;

		fill(&a, bits);
		fill(&b, bits);

		for (i = from; i < bits && !a.plain[i]; i++)
			;
		CHECK(find_next_bit(a.words, bits, from) == max(min(i, bits), min(from,
			bits)));
		for (i = from; i < bits && a.plain[i]; i++)
			;
		CHECK(find_next_zero_bit(a.words, bits, from) == min(i, bits));

		for (i = 0; i < bits; i++) {
			count += a.plain[i];
			if (a.plain[i])
				last = i;
			common |= a.plain[i] && b.plain[i];
		}
		CHECK(find_last_bit(a.words, bits) == last);
		CHECK(bitmap_weight(a.words, bits) == count);
		CHECK(bitmap_empty(a.words, bits) == (count == 0));
		CHECK(bitmap_full(a.words, bits) == (count == bits));
		CHECK(bitmap_intersects(a.words, b.words, bits) == common);

		for_each_set_bit(i, a.words, bits)
			count -= a.plain[i];
		CHECK(count == 0);

		for (i = 0; i < bits; i++)
			plain[i] = a.plain[i] || b.plain[i];
		bitmap_or(out, a.words, b.words, bits);
		CHECK(same(out, plain, bits));
		for (i = 0; i < bits; i++)
			plain[i] = a.plain[i] && b.plain[i];
		CHECK(bitmap_and(out, a.words, b.words, bits) == common);
		CHECK(same(out, plain, bits));
		for (i = 0; i < bits; i++)
			plain[i] = i + from < bits && a.plain[i + from];
		bitmap_shift_right(out, a.words, from, bits);
		CHECK(same(out, plain, bits));
		/* in place, as i915 does it */
		bitmap_shift_right(a.words, a.words, from, bits);
		CHECK(same(a.words, plain, bits));
	}

	bitmap_from_arr32(out, kHalves, 96);
	CHECK(out[0] == 0x2222222211111111ul && out[1] == 0x33333333ul);
	bitmap_from_arr32(out, kHalves, 34);
	CHECK(out[0] == 0x211111111ul);
	bitmap_fill(out, 70);
	CHECK(out[0] == ~0ul && out[1] == 0x3f);

	/* pieces of a map */
	bitmap_zero(out, 60);
	CHECK(bitmap_find_free_region(out, 60, 0) == 0);
	CHECK(bitmap_find_free_region(out, 60, 2) == 4);
	CHECK(bitmap_find_free_region(out, 60, 5) == -ENOMEM);
	CHECK(bitmap_find_free_region(out, 60, 4) == 16);
	bitmap_release_region(out, 4, 2);
	CHECK(bitmap_find_free_region(out, 60, 1) == 2);
	CHECK(out[0] == 0xffff000dul);
}


/* the field of a register, as a driver's header writes it */
#define FIELD		GENMASK(11, 4)
static const u32 kInitial = FIELD_PREP(FIELD, 0x5a);
static_assert(FIELD_MAX(FIELD) == 0xff);
/* one that goes up to the last bit */
static_assert(FIELD_MAX(GENMASK(63, 1)) == ~0ul >> 1);
static_assert(BIT_U32(31) == 0x80000000 && GENMASK_U32(31, 28) == 0xf0000000);
static_assert(__same_type(BIT_U8(7), u8) && GENMASK_U64(63, 0) == U64_MAX);

DECLARE_EWMA(test, 6, 4)


static void
check_bits(void)
{
	u32 value = 0x12345678;
	u64 top = 1ull << 63;
	struct ewma_test average;
	int size = 3;
	int i;

	CHECK(ffs(0) == 0 && ffs(1) == 1 && ffs(0x80) == 8);
	CHECK(fls(0) == 0 && fls(1) == 1 && fls(0x80000000) == 32);
	CHECK(fls64(0) == 0 && fls64(top) == 64);
	CHECK(__ffs(0x80) == 7 && __fls(0x81) == 7);
	CHECK(hweight8(0x1ff) == 8 && hweight16(0x1ffff) == 16);
	CHECK(hweight32(-1) == 32 && hweight64(-1ll) == 64);
	CHECK(rounddown_pow_of_two(5) == 4 && rounddown_pow_of_two(8) == 8);
	CHECK(order_base_2(1) == 0 && order_base_2(4) == 2 && order_base_2(5) == 3);
	CHECK(sign_extend64(0xff, 7) == -1 && sign_extend64(0x7f, 7) == 127);
	CHECK(sign_extend32(0x8, 3) == -8);

	CHECK(kInitial == 0x5a0);
	CHECK(FIELD_GET(FIELD, value) == 0x67);
	CHECK(FIELD_PREP(FIELD, value) == 0x780);
	CHECK(FIELD_FIT(FIELD, 0xff) && !FIELD_FIT(FIELD, 0x100));
	/* also where it would fall off the end */
	CHECK(FIELD_FIT(GENMASK(31, 24), 0xff));
	CHECK(!FIELD_FIT(GENMASK(31, 24), 0x100));
	CHECK(!FIELD_FIT(0xff000000u, 1ull << 40));
	CHECK(FIELD_FIT(GENMASK_ULL(63, 60), 0xf));
	CHECK(!FIELD_FIT(GENMASK_ULL(63, 60), 0x10));

	ewma_test_init(&average);
	CHECK(ewma_test_read(&average) == 0);
	ewma_test_add(&average, 100);
	CHECK(ewma_test_read(&average) == 100);
	ewma_test_add(&average, 200);
	CHECK(ewma_test_read(&average) == 125);
	ewma_test_add(&average, 0);
	CHECK(ewma_test_read(&average) == 93);

	for (i = 0; i < 1000; i++) {
		u64 bits = (u64)chance(1u << 24) << chance(41);
		int count = 0, at;

		for (at = 0; at < 64; at++)
			count += bits >> at & 1;
		CHECK(hweight64(bits) == count);
	}

	CHECK(array_index_nospec(size, 4) == 3);
	size = 4;
	CHECK(array_index_nospec(size, 4) == 0);
}


/* #pragma mark - numbers */


struct one {
	int x;
};


static void
check_numbers(void)
{
	int values[] = { 1, 2 };
	const int* fixed = values;
	unsigned long long number = 7;
	long long signedNumber = 7;
	u64 sum = 1000;
	u32 rest;
	const u32 none = 0, three = 3, four = 4, five = 5;
	u16 half;
	u8 byte = 9;
	int whole = 7;
	int size = 5;

	CHECK(DIV_ROUND_CLOSEST(7, 2) == 4 && DIV_ROUND_CLOSEST(-7, 2) == -4);
	CHECK(DIV_ROUND_CLOSEST(6, 4) == 2 && DIV_ROUND_CLOSEST(5, 4) == 1);
	CHECK(DIV_ROUND_CLOSEST(-1, 3) == 0 && DIV_ROUND_CLOSEST(-2, 3) == -1);
	CHECK(DIV_ROUND_CLOSEST(1, 3) == 0 && DIV_ROUND_CLOSEST(2, 3) == 1);
	CHECK(DIV_ROUND_CLOSEST(2, -3) == -1 && DIV_ROUND_CLOSEST(-2, -3) == 1);
	CHECK(DIV_ROUND_CLOSEST(0, 3) == 0 && DIV_ROUND_CLOSEST(0, -3) == 0);
	/* without negative numbers */
	CHECK(DIV_ROUND_CLOSEST(none, 3) == 0 && DIV_ROUND_CLOSEST(none, 50) == 0);
	CHECK(DIV_ROUND_CLOSEST(0, three) == 0 && DIV_ROUND_CLOSEST(four, 3) == 1);
	CHECK(DIV_ROUND_CLOSEST(five, three) == 2);
	CHECK(DIV_ROUND_CLOSEST((u64)none, 3) == 0);
	CHECK(mul_u32_u32(0xffffffff, 0xffffffff) == 0xfffffffe00000001ull);
	CHECK(mul_u64_u32_div(1ull << 55, 1000000000, 19200000)
		== 1876499844737706666ull);
	CHECK(mul_u64_u32_div(U64_MAX, U32_MAX, U32_MAX) == U64_MAX);
	/* only the lower half of an answer that is too long */
	CHECK(mul_u64_u32_div(1ull << 63, 6, 2) == 1ull << 63);
	CHECK(mult_frac(0xffffffffu, 3u, 4u) == 0xbfffffffu);
	CHECK(do_div(sum, 7) == 6 && sum == 142);
	CHECK(div_u64_rem(1000, 7, &rest) == 142 && rest == 6);

	CHECK(!overflows_type(0xffff, u16) && overflows_type(0x10000, u16));
	CHECK(overflows_type(-1, u32) && !overflows_type(-1, s8));
	CHECK(overflows_type(size - 6, unsigned long));
	CHECK(type_max(u8) == 255 && type_max(s8) == 127 && type_max(u64) == U64_MAX);
	CHECK(type_min(s8) == -128 && type_min(u32) == 0 && type_min(int) == INT_MIN);
	CHECK(castable_to_type(5, u8) && !castable_to_type(500, u8));
	CHECK(castable_to_type(size, int) && !castable_to_type(size, long));
	CHECK(!range_overflows(0ul, 10ul, 10ul) && range_overflows(1ul, 10ul, 10ul));
	CHECK(range_overflows(10ul, 0ul, 10ul));
	CHECK(!range_end_overflows(10ul, 0ul, 10ul));
	CHECK(range_overflows_t(u64, 5, U64_MAX, 10));

	CHECK(__is_constexpr(5) == 1 && __is_constexpr(size) == 0);
	CHECK(__same_type(size, int) && typecheck(int, size) == 1);
	CHECK(__same_type(container_of_const(fixed, struct one, x),
		const struct one*));
	CHECK(__same_type(container_of_const(&values[0], struct one, x),
		struct one*));
	CHECK(is_signed_type(long) && is_unsigned_type(size_t));

	CHECK(kstrtoull("18446744073709551615\n", 0, &number) == 0
		&& number == U64_MAX);
	CHECK(kstrtoull("18446744073709551616", 0, &number) == -ERANGE
		&& number == U64_MAX);
	CHECK(kstrtoull("0xFf", 0, &number) == 0 && number == 255);
	CHECK(kstrtoull("fF", 16, &number) == 0 && number == 255);
	CHECK(kstrtoull("0x10", 16, &number) == 0 && number == 16);
	CHECK(kstrtoull("010", 0, &number) == 0 && number == 8);
	CHECK(kstrtoull("010", 10, &number) == 0 && number == 10);
	CHECK(kstrtoull("0", 0, &number) == 0 && number == 0);
	CHECK(kstrtoull("", 0, &number) == -EINVAL);
	CHECK(kstrtoull("0x", 0, &number) == -EINVAL);
	CHECK(kstrtoull("12 ", 0, &number) == -EINVAL);
	CHECK(kstrtoull("12\n\n", 0, &number) == -EINVAL);
	CHECK(kstrtoull("-1", 0, &number) == -EINVAL);
	CHECK(kstrtoull("08", 0, &number) == -EINVAL);
	CHECK(kstrtoll("-9223372036854775808", 0, &signedNumber) == 0
		&& signedNumber == -LLONG_MAX - 1);
	CHECK(kstrtoll("9223372036854775808", 0, &signedNumber) == -ERANGE);
	CHECK(kstrtoll("-+1", 0, &signedNumber) == -EINVAL);
	CHECK(kstrtoint("-2147483648", 0, &whole) == 0 && whole == INT_MIN);
	CHECK(kstrtoint("2147483648", 0, &whole) == -ERANGE && whole == INT_MIN);
	CHECK(kstrtou32("4294967296", 0, &rest) == -ERANGE);
	CHECK(kstrtou16("9a49", 16, &half) == 0 && half == 0x9a49);
	CHECK(kstrtou8("256", 10, &byte) == -ERANGE && byte == 9);
}


/* #pragma mark - text */


static void
check_text(void)
{
	char text[] = " a,bc,,d \n";
	char line[40];
	u32 words[5];
	u64 longs[3] = { 1, 1, 1 };
	u8 bytes[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
	char* at = text;
	char* copy;
	int i, high = 0;

	CHECK(strcmp(strsep(&at, ","), " a") == 0);
	CHECK(strcmp(strsep(&at, ","), "bc") == 0);
	CHECK(strcmp(strsep(&at, ","), "") == 0);
	CHECK(strcmp(strim(strsep(&at, ",")), "d") == 0);
	CHECK(at == NULL && strsep(&at, ",") == NULL);
	strscpy(line, "  \n", sizeof(line));
	CHECK(*strim(line) == 0);
	CHECK(*strchrnul("ab", 'b') == 'b' && *strchrnul("ab", 'c') == 0);
	copy = kstrdup("a name", GFP_KERNEL);
	CHECK(strcmp(copy, "a name") == 0);
	kfree(copy);
	CHECK(kstrdup(NULL, GFP_KERNEL) == NULL);
	CHECK(isgraph('~') && !isgraph(' ') && !isgraph(0x7f) && !isgraph((char)0xe9));
	CHECK(isascii('a') && !isascii((char)0xe9));

	memset32(words, 0x5a5a5a5a, 4);
	words[4] = 0;
	CHECK(memchr_inv(words, 0x5a, sizeof(words)) == &words[4]);
	CHECK(memchr_inv(words, 0x5a, 16) == NULL);
	memset64(longs, U64_MAX, 2);
	CHECK(longs[1] == U64_MAX && longs[2] == 1);

	CHECK(hex_dump_to_buffer(bytes, 9, 16, 1, line, sizeof(line), false) == 26);
	CHECK(strcmp(line, "01 02 03 04 05 06 07 08 09") == 0);
	CHECK(hex_dump_to_buffer(bytes, 8, 16, 4, line, sizeof(line), false) == 17);
	CHECK(strcmp(line, "04030201 08070605") == 0);
	/* the length is that of the whole line, and the text ends with 0 */
	CHECK(hex_dump_to_buffer(bytes, 8, 16, 4, line, 5, false) == 17);
	CHECK(strcmp(line, "0403") == 0);
	CHECK(hex_dump_to_buffer(bytes, 8, 16, 4, NULL, 0, false) == 17);

	for (i = 0; i < 1000; i++) {
		CHECK(get_random_u32_below(3) < 3);
		high += get_random_u32() >> 31;
	}
	CHECK(high > 350 && high < 650);
}


/* #pragma mark - lists */


struct entry {
	struct list_head link;
	int key;
	int order;
};


static int
compare(void* data, const struct list_head* a, const struct list_head* b)
{
	(*(int*)data)++;
	return list_entry(a, struct entry, link)->key
		- list_entry(b, struct entry, link)->key;
}


/* the keys in both directions */
static bool
is_list(struct list_head* head, const char* wanted)
{
	struct entry* at;
	size_t i = 0;

	list_for_each_entry(at, head, link) {
		if (wanted[i] == 0 || at->key != wanted[i++])
			return false;
	}
	if (wanted[i] != 0 || list_count_nodes(head) != i)
		return false;
	list_for_each_entry_reverse(at, head, link) {
		if (at->key != wanted[--i])
			return false;
	}
	return true;
}


static void
check_lists(void)
{
	static struct entry entries[100];
	struct entry* at;
	struct entry* next;
	struct list_head* place;
	struct list_head* after;
	LIST_HEAD(a);
	LIST_HEAD(b);
	int size, i, calls;

	for (size = 0; size <= 100; size = size * 2 + 1) {
		for (i = 0; i < size; i++) {
			entries[i].key = chance(20);
			entries[i].order = i;
			list_add_tail(&entries[i].link, &a);
		}
		calls = 0;
		list_sort(&calls, &a, compare);
		CHECK(list_count_nodes(&a) == size && calls < 700);
		i = 0;
		at = NULL;
		list_for_each_entry(next, &a, link) {
			CHECK(at == NULL || at->key < next->key
				|| (at->key == next->key && at->order < next->order));
			CHECK(next->link.prev == (at == NULL ? &a : &at->link));
			at = next;
		}
		CHECK(a.prev == (at == NULL ? &a : &at->link));
		INIT_LIST_HEAD(&a);
	}

	for (i = 0; i < 6; i++) {
		entries[i].key = 'a' + i;
		list_add_tail_rcu(&entries[i].link, i < 3 ? &a : &b);
	}
	CHECK(is_list(&a, "abc") && is_list(&b, "def"));
	list_splice_tail_init(&b, &a);
	CHECK(is_list(&a, "abcdef") && list_empty(&b));
	list_splice_tail(&b, &a);
	list_splice(&b, &a);
	CHECK(is_list(&a, "abcdef"));
	list_bulk_move_tail(&a, &entries[1].link, &entries[2].link);
	CHECK(is_list(&a, "adefbc"));
	/* what is last already stays */
	list_bulk_move_tail(&a, &entries[1].link, &entries[2].link);
	CHECK(is_list(&a, "adefbc"));
	list_bulk_move_tail(&b, &entries[0].link, &entries[4].link);
	CHECK(is_list(&a, "fbc") && is_list(&b, "ade"));
	list_splice(&b, &a);
	CHECK(is_list(&a, "adefbc"));
	INIT_LIST_HEAD(&b);

	CHECK(list_is_first(&entries[0].link, &a));
	CHECK(list_is_last(&entries[2].link, &a));
	CHECK(!list_is_last(&entries[1].link, &a));
	CHECK(list_last_entry_or_null(&a, struct entry, link) == &entries[2]);
	CHECK(list_last_entry_or_null(&b, struct entry, link) == NULL);

	at = &entries[5];
	i = 0;
	list_for_each_entry_continue(at, &a, link)
		i = i * 10 + at->key - 'a';
	CHECK(i == 12);
	at = &entries[4];
	i = 0;
	list_for_each_entry_from_reverse(at, &a, link)
		i = i * 10 + at->key - 'a' + 1;
	CHECK(i == 541);

	/* a reader goes on from an entry that was taken away meanwhile */
	i = 0;
	list_for_each_entry_rcu(at, &a, link) {
		i++;
		if (at == &entries[3])
			list_del_rcu(&at->link);
	}
	CHECK(i == 6 && is_list(&a, "aefbc"));
	list_add_rcu(&entries[3].link, &a);
	CHECK(is_list(&a, "daefbc"));

	list_for_each_entry_safe_reverse(at, next, &a, link) {
		if (at->key != 'a' && at->key != 'f')
			list_del(&at->link);
	}
	CHECK(is_list(&a, "af"));
	i = 0;
	list_for_each_safe(place, after, &a)
		i++;
	CHECK(i == 2);
}


/* #pragma mark - the end of a reference */


struct shared {
	atomic_t count;
	atomic_t ready;
	spinlock_t lock;
	int ends;
};


static int
let_go(void* data)
{
	struct shared* shared = data;
	unsigned long flags;
	int i;

	for (i = 0; i < 20000; i++) {
		if (atomic_dec_and_lock_irqsave(&shared->count, &shared->lock, flags)) {
			shared->ends++;
			spin_unlock_irqrestore(&shared->lock, flags);
		}
	}
	atomic_inc(&shared->ready);
	return 0;
}


static void
check_last(void)
{
	struct shared shared = { ATOMIC_INIT(4 * 20000) };
	struct task_struct* tasks[4];
	int i;

	spin_lock_init(&shared.lock);
	for (i = 0; i < ARRAY_SIZE(tasks); i++) {
		tasks[i] = kthread_run(let_go, &shared, "last %d", i);
		CHECK(!IS_ERR(tasks[i]));
		get_task_struct(tasks[i]);
	}
	/* a thread that is stopped before it began does nothing */
	while (atomic_read(&shared.ready) < ARRAY_SIZE(tasks))
		msleep(1);
	for (i = 0; i < ARRAY_SIZE(tasks); i++) {
		kthread_stop(tasks[i]);
		put_task_struct(tasks[i]);
	}
	CHECK(shared.ends == 1 && atomic_read(&shared.count) == 0);
	CHECK(spin_trylock(&shared.lock));
	spin_unlock(&shared.lock);
}


/* #pragma mark - variables that end by themselves */


static int sLeft;


static inline void
leave(int* value)
{
	if (value != NULL)
		sLeft = sLeft * 10 + *value;
}


DEFINE_FREE(leave, int*, leave(_T))
DEFINE_CLASS(number, int*, leave(_T), value, int* value)


static int*
keep(int* value)
{
	int* mine __free(leave) = value;
	return_ptr(mine);
}


static void
check_scopes(void)
{
	int values[] = { 1, 2, 3 };
	int i, rounds = 0;

	sLeft = 0;
	{
		int* first __free(leave) = &values[0];
		int* second __free(leave) = &values[1];
		CHECK(sLeft == 0 && first != second);
	}
	CHECK(sLeft == 21);
	sLeft = 0;
	CHECK(keep(&values[2]) == &values[2] && sLeft == 0);

	/* once, and given back after the loop inside it */
	scoped_guard(number, &values[1]) {
		for (i = 0; i < 5; i++) {
			rounds++;
			CHECK(sLeft == 0);
			if (i == 2)
				break;
		}
	}
	CHECK(rounds == 3 && sLeft == 2);
}


/* #pragma mark - the system */


static int sTold;


static int
told(struct notifier_block* block, unsigned long what, void* data)
{
	sTold = sTold * 10 + block->priority;
	return what == 7 && block->priority == 2 ? NOTIFY_STOP : NOTIFY_OK;
}


static void
check_system(void)
{
	struct notifier_block blocks[] = {
		{ told, NULL, 1 }, { told, NULL, 3 }, { told, NULL, 2 }
	};
	struct atomic_notifier_head chain;
	struct ratelimit_state rate;
	struct inode inode = { .i_rdev = MKDEV(226, 128) };
	struct sysinfo info;
	int i, allowed = 0;

	CHECK(capable(CAP_SYS_ADMIN));
	host_not_root(true);
	CHECK(!capable(CAP_SYS_ADMIN) && !perfmon_capable());
	host_not_root(false);

	/* as a program knows these: DRM_IOCTL_VERSION and DRM_IOCTL_SET_MASTER */
	CHECK(_IOWR('d', 0, char[64]) == 0xc0406400);
	CHECK(_IO('d', 0x1e) == 0x641e);
	CHECK(_IOC_SIZE(0xc0406400) == 64 && _IOC_TYPE(0xc0406400) == 'd');
	CHECK(_IOC_NR(0x641e) == 0x1e && (0x80086400 & IOC_OUT) != 0);
	CHECK((_IOW('d', 1, int) & IOC_OUT) == 0 && _IOC_DIR(IOC_IN) == _IOC_WRITE);
	CHECK(iminor(&inode) == 128);

	ratelimit_state_init(&rate, HZ / 5, 3);
	ratelimit_set_flags(&rate, RATELIMIT_MSG_ON_RELEASE);
	for (i = 0; i < 10; i++)
		allowed += __ratelimit(&rate);
	CHECK(allowed == 3 && ratelimit_state_get_miss(&rate) == 7);
	CHECK(ratelimit_state_get_miss(&rate) == 0);
	msleep(250);
	CHECK(__ratelimit(&rate));

	sTold = 0;
	ATOMIC_INIT_NOTIFIER_HEAD(&chain);
	CHECK(atomic_notifier_call_chain(&chain, 0, NULL) == NOTIFY_DONE);
	for (i = 0; i < ARRAY_SIZE(blocks); i++)
		CHECK(atomic_notifier_chain_register(&chain, &blocks[i]) == 0);
	CHECK(atomic_notifier_chain_register(&chain, &blocks[0]) == -EEXIST);
	CHECK(atomic_notifier_call_chain(&chain, 0, NULL) == NOTIFY_OK);
	CHECK(sTold == 321);
	sTold = 0;
	CHECK(atomic_notifier_call_chain(&chain, 7, NULL) == NOTIFY_STOP);
	CHECK(sTold == 32);
	sTold = 0;
	CHECK(atomic_notifier_chain_unregister(&chain, &blocks[1]) == 0);
	CHECK(atomic_notifier_chain_unregister(&chain, &blocks[1]) == -ENOENT);
	atomic_notifier_call_chain(&chain, 0, NULL);
	CHECK(sTold == 21);

	si_meminfo(&info);
	CHECK(info.totalram == totalram_pages() && info.mem_unit == PAGE_SIZE);
	CHECK(iomem_resource.child->end + 1 >= PFN_PHYS(info.totalram));
}


/* #pragma mark - the processors */


static atomic_t sCalls;


static void
count_call(void* data)
{
	atomic_add(*(int*)data, &sCalls);
}


static int
stopped(void* data)
{
	return ++*(int*)data;
}


static void
calculating_settings(u32* _mxcsr, u16* _control)
{
	asm volatile("stmxcsr %0" : "=m" (*_mxcsr));
	asm volatile("fnstcw %0" : "=m" (*_control));
}


static void
check_calculating(void)
{
	/* rounds down and tells about a division by zero, as a program might */
	const u32 odd = 0x3d80;
	const u16 oddControl = 0x067f;
	u32 before, mxcsr;
	u16 beforeControl, control;

	calculating_settings(&before, &beforeControl);
	asm volatile("ldmxcsr %0" : : "m" (odd));
	asm volatile("fldcw %0" : : "m" (oddControl));
	kernel_fpu_begin();
	calculating_settings(&mxcsr, &control);
	CHECK(mxcsr == 0x1f80 && control == 0x037f);
	/* leaves a mark of an error behind */
	asm volatile("xorps %%xmm0, %%xmm0\n\tdivss %%xmm0, %%xmm0" ::: "xmm0");
	kernel_fpu_end();
	calculating_settings(&mxcsr, &control);
	CHECK(mxcsr == odd && control == oddControl);
	/* and the next one can begin */
	kernel_fpu_begin();
	kernel_fpu_end();
	asm volatile("ldmxcsr %0" : : "m" (before));
	asm volatile("fldcw %0" : : "m" (beforeControl));
}


static void
check_processors(void)
{
	static const struct x86_cpu_id none[] = { X86_MATCH_VFM(1, NULL), { } };
	DEFINE_STATIC_KEY_FALSE(key) = { };
	char line[256];
	int step = 3, stops = 5;
	u32 a, b, c, d;
	u64 ticks, time;

	CHECK(boot_cpu_has(X86_FEATURE_CLFLUSH));
	CHECK(is_power_of_2(boot_cpu_data.x86_clflush_size)
		&& boot_cpu_data.x86_clflush_size >= 16);
	/* what the compiler's own question says */
	asm volatile("cpuid" : "=a" (a), "=b" (b), "=c" (c), "=d" (d)
		: "a" (1), "c" (0));
	CHECK(cpu_feature_enabled(X86_FEATURE_XMM4_1) == ((c >> 19 & 1) != 0));
	CHECK(hypervisor_is_type(X86_HYPER_NATIVE) == ((c >> 31) == 0));
	CHECK(x86_match_cpu(none) == NULL);

	memset(line, 0x5a, sizeof(line));
	for (a = 0; a < sizeof(line); a += boot_cpu_data.x86_clflush_size)
		clflushopt(line + a);
	mb();
	CHECK(memchr_inv(line, 0x5a, sizeof(line)) == NULL);

	CHECK(!static_branch_unlikely(&key));
	static_branch_enable(&key);
	CHECK(static_branch_likely(&key));

	/* the rated speed, against a longer look at both clocks */
	time = ktime_get();
	asm volatile("rdtsc" : "=a" (a), "=d" (d));
	ticks = (u64)d << 32 | a;
	msleep(100);
	time = ktime_get() - time;
	asm volatile("rdtsc" : "=a" (a), "=d" (d));
	ticks = ((u64)d << 32 | a) - ticks;
	ticks = ticks * NSEC_PER_MSEC / time;
	CHECK(tsc_khz > ticks - ticks / 50 && tsc_khz < ticks + ticks / 50);
	CHECK(cpufreq_cpu_get(0) == NULL);

	CHECK(smp_processor_id() >= 0);
	atomic_set(&sCalls, 0);
	on_each_cpu(&count_call, &step, 1);
	CHECK(atomic_read(&sCalls) == 3 * host_cpus());
	wbinvd_on_all_cpus();
	CHECK(stop_machine(&stopped, &stops, NULL) == 6 && stops == 6);

	check_calculating();
}


/* #pragma mark - what the layer does not have, and small things */


#define KNOWN(text)	uuid_is_valid(text)


static int
compare_ints(const void* a, const void* b)
{
	return *(const int*)a - *(const int*)b;
}


static void
check_finding(void)
{
	int sorted[] = { 2, 3, 5, 7, 11, 13, 17 };
	int count, i, wanted;

	/* every length, and everything that is in it, between and outside */
	for (count = 0; count <= ARRAY_SIZE(sorted); count++) {
		for (wanted = 0; wanted < 20; wanted++) {
			int* found = bsearch(&wanted, sorted, count, sizeof(int),
				compare_ints);

			for (i = 0; i < count && sorted[i] != wanted; i++)
				;
			CHECK(found == (i < count ? &sorted[i] : NULL));
		}
	}
}


static DECLARE_WAIT_QUEUE_HEAD(sEarly);


static void
check_early(void)
{
	DEFINE_WAIT_FUNC(wait, woken_wake_function);
	DEFINE_SPINLOCK(lock);
	refcount_t count = REFCOUNT_INIT(2);
	unsigned long flags;

	CHECK(!refcount_dec_and_lock_irqsave(&count, &lock, &flags));
	CHECK(refcount_read(&count) == 1 && spin_trylock(&lock));
	spin_unlock(&lock);
	CHECK(refcount_dec_and_lock_irqsave(&count, &lock, &flags));
	CHECK(refcount_read(&count) == 0);
	spin_unlock_irqrestore(&lock, flags);

	/* a wake-up before the sleep is not lost */
	add_wait_queue(&sEarly, &wait);
	CHECK((wait.flags & WQ_FLAG_WOKEN) == 0);
	wake_up_all(&sEarly);
	CHECK((wait.flags & WQ_FLAG_WOKEN) != 0);
	remove_wait_queue(&sEarly, &wait);
}


static void
check_the_rest(void)
{
	struct resource all = DEFINE_RES_MEM(0x1000, 0x1000);
	struct resource part = DEFINE_RES_MEM(0x1800, 0x800);
	struct mm_struct* mm = NULL;
	struct vm_area_struct* area = (struct vm_area_struct*)&all;
	struct auxiliary_device other = { };
	char* pointer = (char*)0x1001;
	VMA_ITERATOR(places, mm, 0);
	int i = 0;

	CHECK(KNOWN("01234567-89ab-cdef-ABCD-EF0123456789"));
	CHECK(KNOWN("01234567-89ab-cdef-ABCD-EF0123456789 and more"));
	CHECK(!KNOWN("01234567-89ab-cdef-ABCD-EF012345678"));
	CHECK(!KNOWN("0123456-789ab-cdef-ABCD-EF0123456789"));
	CHECK(!KNOWN("01234567-89ab-cdef-ABCD-EF012345678g") && !KNOWN(""));

	CHECK(resource_contains(&all, &part) && !resource_contains(&part, &all));
	CHECK(resource_contains(&all, &all));
	part.end++;
	CHECK(!resource_contains(&all, &part));
	part.end--;
	part.flags = IORESOURCE_IO;
	CHECK(!resource_contains(&all, &part));

	CHECK(CIRC_CNT(3, 6, 8) == 5 && CIRC_SPACE(3, 6, 8) == 2);
	CHECK(CIRC_CNT(4, 4, 8) == 0 && CIRC_SPACE(4, 4, 8) == 7);
	CHECK(PTR_ALIGN(pointer, 16) == (char*)0x1010);
	CHECK(PCI_DEVID(3, PCI_DEVFN(2, 1)) == 0x311);
	CHECK(time_after32(5, 0xfffffff0u) && !time_after32(0xfffffff0u, 5));

	for_each_vma_range(places, area, 0x1000)
		i++;
	CHECK(i == 0 && area == NULL);
	CHECK(auxiliary_device_init(&other) == -ENODEV && irq_alloc_desc(0) < 0);
	CHECK(register_oom_notifier(NULL) == 0);
}


/* what only the code of a screen asks for */
static void
check_screen_names(void)
{
	char text[8];
	char* end;
	guid_t name, other;
	u8 bytes[UUID_SIZE] = {};
	__le16 little = cpu_to_le16(0x01ff);
	DECLARE_SEQ_BUF(words, 8);

	CHECK(simple_strtol("-12:3", &end, 10) == -12 && *end == ':');
	CHECK(simple_strtol("1fG", &end, 16) == 0x1f && *end == 'G');
	CHECK(str_has_prefix("card0-eDP", "card") == 4);
	CHECK(str_has_prefix("car", "card") == 0);
	CHECK(strnchr("abc", 2, 'c') == NULL && *strnchr("abc", 3, 'c') == 'c');

	memset(text, 'x', sizeof(text));
	CHECK(strscpy_pad(text, "abc") == 3);
	CHECK(mem_is_zero(text + 3, 5) && !mem_is_zero(text, 8));
	CHECK(strscpy_pad(text, "abcdefgh") == -E2BIG && text[7] == 0);
	strtomem_pad(text, "ab", ' ');
	CHECK(memcmp(text, "ab      ", 8) == 0);

	import_guid(&name, bytes);
	CHECK(guid_is_null(&name));
	guid_gen(&name);
	CHECK(!guid_is_null(&name) && name.b[7] >> 4 == 4 && name.b[8] >> 6 == 2);
	guid_copy(&other, &name);
	export_guid(bytes, &other);
	CHECK(guid_equal(&name, &other) && memcmp(bytes, &name, 16) == 0);

	le16_add_cpu(&little, 1);
	CHECK(le16_to_cpu(little) == 0x0200);
	CHECK(be16_to_cpu(cpu_to_be16(0x1234)) == 0x1234);
	CHECK(div_s64(-7, 2) == -3 && DIV64_U64_ROUND_UP(7, 2) == 4);
	CHECK(MAX_T(int, -1, 1) == 1 && clamp_val(9, 1, 5) == 5);

	seq_buf_printf(&words, "%s", "1234");
	CHECK(!seq_buf_has_overflowed(&words));
	seq_buf_printf(&words, "%s", "5678");
	CHECK(seq_buf_has_overflowed(&words));
	CHECK(strcmp(seq_buf_str(&words), "1234567") == 0);
}


void
test_names(void)
{
	check_screen_names();
	check_bits();
	check_maps();
	check_numbers();
	check_text();
	check_lists();
	check_last();
	check_scopes();
	check_system();
	check_processors();
	check_finding();
	check_early();
	check_the_rest();
}
