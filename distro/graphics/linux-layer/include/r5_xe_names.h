/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What only Intel's driver xe expects of the layer. Only its files and the shared
 * files that it alone uses see this (r5_xe_config.h), so that i915 and amdgpu are
 * built as before. Written from the MIT files that use the names.
 */
#ifndef R5_XE_NAMES_H
#define R5_XE_NAMES_H


/* #pragma mark - arguments of a macro */

/* how many there are, 0 to 15 */
#define COUNT_ARGS(...) \
	__r5_sixteenth(, ##__VA_ARGS__, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, \
		2, 1, 0)
#define __r5_sixteenth(none, a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, \
	number, ...)	number
#define CONCATENATE(a, b)	R5_PASTE(a, b)


/* #pragma mark - numbers */

#define ENOMSG			42
#define ECONNREFUSED	111
#define EPFNOSUPPORT	96
#define EUSERS			87
#define EINPROGRESS		115
#define EDQUOT			122
#define ENOTRECOVERABLE	131
#define EREMCHG			78
#define EBADRQC			56
#define PATH_MAX		4096
#define SZ_16			0x10
#define SZ_64			0x40
#define SZ_512			0x200
#define SZ_64M			0x4000000
#define SZ_128M			0x8000000
#define SZ_2G			0x80000000
#define MSEC_PER_SEC	1000l
#define MAX_UDELAY_MS	5
#define PAGE_ALLOC_COSTLY_ORDER	3
#define sizeof_field(type, member)	sizeof(((type*)0)->member)

/* so that two processors do not write in one line of the cache */
#define ____cacheline_aligned	__aligned(64)

/* one that can be the size of an array; ilog2() is one already */
#define const_ilog2(n)	ilog2(n)
#define FIELD_PREP_CONST(mask, value) \
	(((__typeof__(mask))(value) << __bf_shf(mask)) & (mask))
#define DIV_U64_ROUND_UP(n, d)	DIV_ROUND_UP_ULL(n, d)
#define in_range(value, start, size) \
	((u64)(value) - (u64)(start) < (u64)(size))


/* #pragma mark - maps of bits */

/* bits that are in one of two maps */
#define for_each_or_bit(bit, a, b, size) \
	for ((bit) = 0; (bit) < (size); (bit)++) \
		if (!test_bit(bit, a) && !test_bit(bit, b)) \
			continue; \
		else

/* every run of bits that are 1, or 0: from "first" up to, not with, "end" */
#define for_each_set_bitrange(first, end, map, size) \
	for ((first) = find_first_bit(map, size), \
			(end) = find_next_zero_bit(map, size, first); \
		(first) < (size); \
		(first) = find_next_bit(map, size, end), \
			(end) = find_next_zero_bit(map, size, first))
#define for_each_clear_bitrange(first, end, map, size) \
	for ((first) = find_first_zero_bit(map, size), \
			(end) = find_next_bit(map, size, first); \
		(first) < (size); \
		(first) = find_next_zero_bit(map, size, end), \
			(end) = find_next_bit(map, size, first))


static inline unsigned int
bitmap_weighted_or(unsigned long* to, const unsigned long* a,
	const unsigned long* b, unsigned int bits)
{
	bitmap_or(to, a, b, bits);
	return bitmap_weight(to, bits);
}


/*	The first "count" bits in a row that are 0, from "start" on and at a multiple of
	mask + 1. Past the end when there is no such place. */
static inline unsigned long
bitmap_find_next_zero_area(const unsigned long* map, unsigned long size,
	unsigned long start, unsigned int count, unsigned long mask)
{
	for (;;) {
		unsigned long used;

		start = find_next_zero_bit(map, size, start);
		start = (start + mask) & ~mask;
		if (start + count > size)
			return size + 1;
		used = find_next_bit(map, start + count, start);
		if (used >= start + count)
			return start;
		start = used + 1;
	}
}


static inline void
bitmap_shift_left(unsigned long* to, const unsigned long* from,
	unsigned int shift, unsigned int bits)
{
	unsigned int bit = bits;

	/* from the end, so that "to" may be "from" */
	while (bit-- > 0)
		__assign_bit(bit, to, bit >= shift && test_bit(bit - shift, from));
}


/* eight bits, at a multiple of eight */
static inline void
bitmap_set_value8(unsigned long* map, unsigned long value, unsigned long start)
{
	unsigned long* word = &map[BIT_WORD(start)];
	unsigned int shift = start % BITS_PER_LONG;

	*word = (*word & ~(0xfful << shift)) | (value & 0xff) << shift;
}


/* #pragma mark - text */

#define HW_ERR			"[Hardware Error]: "
#define ASCII85_BUFSZ	6
#define STRING_UNITS_2	1

static inline const char*
str_plural(size_t count)
{
	return count == 1 ? "" : "s";
}


static inline const char*
str_up_down(bool up)
{
	return up ? "up" : "down";
}


/*	Four bytes as five letters of base 85, from '!' on; nothing but zeros is one
	letter. */
static inline const char*
ascii85_encode(u32 number, char* text)
{
	int i;

	if (number == 0)
		return "z";
	text[5] = '\0';
	for (i = 4; i >= 0; i--) {
		text[i] = '!' + number % 85;
		number /= 85;
	}
	return text;
}


/* only STRING_UNITS_2 is asked for: "16.0 MiB" */
static inline int
string_get_size(u64 count, u64 blockSize, int units, char* text, int size)
{
	static const char* const kUnits[] = { "B", "KiB", "MiB", "GiB", "TiB", "PiB",
		"EiB" };
	u64 bytes = count * blockSize;
	unsigned int unit = 0;
	unsigned int rest = 0;

	while (bytes >= 1024) {
		rest = bytes % 1024;
		bytes /= 1024;
		unit++;
	}
	return snprintf(text, size, "%llu.%u %s", bytes, rest * 10 / 1024,
		kUnits[unit]);
}


/* the place of a text in a table, also when a line end follows it */
static inline int
__r5_match_string(const char* const* table, size_t count, const char* text)
{
	size_t i;

	for (i = 0; i < count; i++) {
		size_t length = strlen(table[i]);

		if (memcmp(table[i], text, min(length, strlen(text))) == 0
			&& (text[length] == '\0' || text[length] == '\n'))
			return i;
	}
	return -EINVAL;
}


#define sysfs_match_string(table, text) \
	__r5_match_string(table, ARRAY_SIZE(table), text)

/* the version of the system, for a log of the card's firmware */
struct new_utsname {
	char release[8];
};
#define init_utsname()	(&(struct new_utsname) { "R5" })


/* #pragma mark - locks, lists and waiting */

#define __init_rwsem(lock, name, key)	do { (void)(key); init_rwsem(lock); } while (0)
#define kref_put_mutex(kref, free, lock) \
	(refcount_dec_and_mutex_lock(&(kref)->refcount, lock) \
		? ((free)(kref), 1) : 0)
/* a link that is in no list points at itself */
#define init_llist_node(link)	((void)((link)->next = (link)))
/* zeroes, or another byte, in what comes after one member */
#define memset_after(object, value, member) \
	memset((char*)(object) + offsetofend(__typeof__(*(object)), member), value, \
		sizeof(*(object)) - offsetofend(__typeof__(*(object)), member))

/*	A guard whose lock can fail. ACQUIRE(name, variable)(object) takes it until the
	end of the block, and ACQUIRE_ERR(name, &variable) says 0 or what went wrong.
	In "lock" _T is the object; in "taken" _RET is what "lock" answered. */
#undef DEFINE_GUARD_COND
#define DEFINE_GUARD_COND(name, kind, lock, taken) \
	typedef struct { \
		class_##name##_t object; \
		int error; \
	} class_##name##kind##_t; \
	static inline class_##name##kind##_t \
	class_##name##kind##_constructor(class_##name##_t _T) \
	{ \
		int _RET = lock; \
		bool __taken = taken; \
		return (class_##name##kind##_t) { __taken ? _T : NULL, \
			__taken ? 0 : (_RET < 0 ? _RET : -EBUSY) }; \
	} \
	static inline void \
	class_##name##kind##_destructor(class_##name##kind##_t* place) \
	{ \
		if (place->object != NULL) \
			class_##name##_destructor(&place->object); \
	}
#define ACQUIRE(name, variable)		CLASS(name, variable)
#define ACQUIRE_ERR(name, variable)	((variable)->error)


/*	For an entry with woken_wake_function(): a wake-up between two of these calls
	is remembered in the entry. */
static inline long
wait_woken(struct wait_queue_entry* entry, unsigned int state, long timeout)
{
	set_current_state(state);
	if ((READ_ONCE(entry->flags) & WQ_FLAG_WOKEN) == 0)
		timeout = schedule_timeout(timeout);
	__set_current_state(TASK_RUNNING);
	__atomic_fetch_and(&entry->flags, ~WQ_FLAG_WOKEN, __ATOMIC_SEQ_CST);
	return timeout;
}


/*	True when it was done before. The caller has the lock of the fence. */
#define dma_fence_check_and_signal_locked(fence) \
	(dma_fence_signal_locked(fence) != 0)

/* xe wants the address of these */
#undef ktime_get_ns
static inline u64 ktime_get_ns(void) { return ktime_get(); }
#undef ktime_get_raw_ns
static inline u64 ktime_get_raw_ns(void) { return ktime_get(); }
#undef ktime_get_real_ns
static inline u64 ktime_get_real_ns(void) { return lx_real_time_ns(); }
#undef ktime_get_boottime_ns
static inline u64 ktime_get_boottime_ns(void) { return ktime_get(); }
/* Haiku has no clock without leap seconds of its own */
#define ktime_get_clocktai_ns		ktime_get_real_ns
#define clockid_t					clockid_t_lx
#define CLOCK_MONOTONIC_RAW			4
#define CLOCK_TAI					11


/* #pragma mark - the card */

#define ioread64(address)			readq(address)
/*	The whole of a part of the card, and memory of a card written in bursts, until
	the driver lets go of the device. NULL when it cannot. r5_xe_support.c */
void __iomem* pcim_iomap(struct pci_dev* card, int bar, unsigned long bytes);
void __iomem* devm_ioremap_wc(struct device* device, resource_size_t start,
	resource_size_t bytes);

/*	The card has one interrupt, as i915's: that is what xe takes when there are no
	more. */
#define pci_msix_vec_count(card)	((void)(card), -EINVAL)
#define PCI_ERR_UNCOR_MASK			0x08
#define PCI_ERR_UNCOR_SEVER			0x0c
#define PCI_ERR_UNC_INTN			0x00400000u
#define pci_clear_and_set_config_dword(card, place, clear, set) \
	do { \
		u32 __word; \
		pci_read_config_dword(card, place, &__word); \
		pci_write_config_dword(card, place, (__word & ~(clear)) | (set)); \
	} while (0)

/* a set of sizes, of 64 bits */
#undef pci_rebar_get_possible_sizes
#define pci_rebar_get_possible_sizes(card, bar)	((void)(card), 0ull)

/*	The card stays on (lx/device.h), so it cannot wake the computer. The numbers of
	the messages about sleep are only for a function that nobody calls. */
#define pci_pme_capable(card, state)		((void)(card), false)
#define pm_runtime_set_active(device)		((void)(device))
#define device_set_pm_not_required(device)	((void)(device))
#define dev_pm_smart_suspend(device)		((void)(device), false)
#define PM_SUSPEND_PREPARE					3
#define PM_POST_SUSPEND						4

struct drm_device;
struct workqueue_struct* drmm_alloc_ordered_workqueue(struct drm_device* device,
	const char* name, unsigned int flags, ...);
void __drmm_workqueue_release(struct drm_device* device, void* queue);


/* #pragma mark - what R5 does not have */

#define TAINT_TEST			18
#define VM_MAYEXEC			0
#define VM_NORESERVE		0
/* counters for a program that measures */
#define perf_allow_cpu()	(-EACCES)
/* a picture that a program writes with the processor, through Linux's calls */
#define drm_gem_ttm_dumb_map_offset	NULL
#define DEFINE_DEBUGFS_ATTRIBUTE(variable, get, set, format) \
	DEFINE_SIMPLE_ATTRIBUTE(variable, get, set, format)

/* a device that is not on a bus (drm_module.h); xe has none */
struct platform_driver;
#define platform_driver_register(driver)	((void)(driver), -ENODEV)
#define platform_driver_unregister(driver)	((void)(driver))

/*	Guests in a virtual machine, each with a part of the card, and their host.
	IS_SRIOV() is never true, so nothing below is reached. */
#define pci_sriov_set_totalvfs(card, count)	((void)(card), -ENOSYS)
#define pci_iov_get_pf_drvdata(card, driver)	ERR_PTR(-EINVAL)
struct ptr_ring {
	int lx_unused;
};
struct lx_no_pool {
	int min_nr;
};
#define mempool_t							struct lx_no_pool
#define mempool_initialized(pool)			((void)(pool), false)
#define mempool_init_kmalloc_pool(pool, count, size) \
	((void)(pool), (void)(count), -ENODEV)
#define mempool_exit(pool)					((void)(pool))
#define mempool_alloc(pool, flags)			((void)(pool), NULL)
#define mempool_free(block, pool)			((void)(block), (void)(pool))

/*	Memory of a program that the card uses as it is, and that Linux tells about
	when the program changes it. CONFIG_DRM_GPUSVM is off, so xe refuses it; only
	the types are asked for. */
struct mmu_notifier_range;
struct mmu_interval_notifier {
	struct mm_struct* mm;
};
struct mmu_interval_notifier_finish {
	int lx_unused;
};
struct dma_iova_state {
	int lx_unused;
};
struct interval_tree_node {
	struct rb_node rb;
	unsigned long start;
	unsigned long last;
	unsigned long __subtree_last;
};
#define mmu_interval_check_retry(notifier, number) \
	((void)(notifier), (void)(number), false)

/*	Whether a program is still there, to write in its memory from another thread:
	for fences in memory and for the report after a hang. R5 has its own fences and
	no such report. */
#define mmget_not_zero(program)		((void)(program), false)
#define mmput(program)				((void)(program))


#endif	/* R5_XE_NAMES_H */
