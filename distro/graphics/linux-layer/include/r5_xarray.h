/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A table from a number to a pointer (Linux's xarray, IDR, IDA and radix
 * tree, which are one thing here): a tree of nodes with 64 places each, so
 * that a lookup is a few steps and a change moves nothing else.
 *
 * Changing it needs xa_lock; the plain names take it, the names with two
 * underscores expect it to be held. An IDR and a radix tree leave that to
 * their caller, as Linux does. Looking something up needs no lock: a node
 * that is taken out is freed after the readers of that moment are done.
 */
#ifndef R5_XARRAY_H
#define R5_XARRAY_H


typedef unsigned int xa_mark_t;

#define XA_MARK_0	0u
#define XA_MARK_1	1u
#define XA_MARK_2	2u
#define XA_PRESENT	8u
#define XA_MARKS	3

#define XA_FLAGS_LOCK_IRQ	1u
#define XA_FLAGS_ALLOC		4u
/* never gives out 0 */
#define XA_FLAGS_ALLOC1		8u

struct xarray {
	spinlock_t xa_lock;
	gfp_t xa_flags;
	struct lx_xa_node* lx_root;
};

struct xa_limit {
	u32 max;
	u32 min;
};

#define XA_LIMIT(low, high)	((struct xa_limit) { .min = (low), .max = (high) })
#define xa_limit_32b		XA_LIMIT(0, UINT_MAX)
#define xa_limit_31b		XA_LIMIT(0, INT_MAX)
#define xa_limit_16b		XA_LIMIT(0, U16_MAX)

#define XARRAY_INIT(name, flags) \
	{ .xa_lock = __SPIN_LOCK_UNLOCKED((name).xa_lock), .xa_flags = (flags) }
#define DEFINE_XARRAY_FLAGS(name, flags) \
	struct xarray name = XARRAY_INIT(name, flags)
#define DEFINE_XARRAY(name)		DEFINE_XARRAY_FLAGS(name, 0)
#define DEFINE_XARRAY_ALLOC(name)	DEFINE_XARRAY_FLAGS(name, XA_FLAGS_ALLOC)
#define DEFINE_XARRAY_ALLOC1(name)	DEFINE_XARRAY_FLAGS(name, XA_FLAGS_ALLOC1)

/*	An entry is a pointer, or a number with bit 0 set. With 2 in the lowest
	two bits it is the layer's: an error, or a place that is kept free. */
#define xa_mk_value(value)	((void*)(((unsigned long)(value) << 1) | 1))
#define xa_to_value(entry)	((unsigned long)(entry) >> 1)
#define xa_is_value(entry)	(((unsigned long)(entry) & 1) != 0)
#define XA_ERROR(error)		((void*)(((unsigned long)(long)(error) << 2) | 2))
#define XA_ZERO_ENTRY		((void*)(257ul << 2 | 2))
#define xa_is_err(entry) \
	(((unsigned long)(entry) & 3) == 2 \
		&& (long)(entry) >= -4l * MAX_ERRNO && (long)(entry) < 0)
#define xa_err(entry)		(xa_is_err(entry) ? (int)((long)(entry) >> 2) : 0)

void xa_init_flags(struct xarray* xa, gfp_t flags);
void xa_destroy(struct xarray* xa);
void* xa_load(struct xarray* xa, unsigned long index);
void* __xa_store(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp);
void* xa_store(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp);
void* __xa_erase(struct xarray* xa, unsigned long index);
void* xa_erase(struct xarray* xa, unsigned long index);
void* __xa_cmpxchg(struct xarray* xa, unsigned long index, void* old,
	void* entry, gfp_t gfp);
void* xa_cmpxchg(struct xarray* xa, unsigned long index, void* old,
	void* entry, gfp_t gfp);
int __xa_insert(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp);
int xa_insert(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp);
int xa_reserve(struct xarray* xa, unsigned long index, gfp_t gfp);
int __xa_alloc(struct xarray* xa, u32* index, void* entry,
	struct xa_limit limit, gfp_t gfp);
int xa_alloc(struct xarray* xa, u32* index, void* entry, struct xa_limit limit,
	gfp_t gfp);
/* 1 when it started again from the lowest number */
int __xa_alloc_cyclic(struct xarray* xa, u32* index, void* entry,
	struct xa_limit limit, u32* next, gfp_t gfp);
int xa_alloc_cyclic(struct xarray* xa, u32* index, void* entry,
	struct xa_limit limit, u32* next, gfp_t gfp);
void* xa_find(struct xarray* xa, unsigned long* index, unsigned long max,
	xa_mark_t filter);
void* xa_find_after(struct xarray* xa, unsigned long* index, unsigned long max,
	xa_mark_t filter);
bool xa_get_mark(struct xarray* xa, unsigned long index, xa_mark_t mark);
void __xa_set_mark(struct xarray* xa, unsigned long index, xa_mark_t mark);
void __xa_clear_mark(struct xarray* xa, unsigned long index, xa_mark_t mark);
void xa_set_mark(struct xarray* xa, unsigned long index, xa_mark_t mark);
void xa_clear_mark(struct xarray* xa, unsigned long index, xa_mark_t mark);

#define xa_init(xa)		xa_init_flags(xa, 0)
#define xa_empty(xa)		(READ_ONCE((xa)->lx_root) == NULL)
#define xa_release(xa, index)	xa_cmpxchg(xa, index, NULL, NULL, 0)
#define xa_lock(xa)		spin_lock(&(xa)->xa_lock)
#define xa_unlock(xa)		spin_unlock(&(xa)->xa_lock)
#define xa_lock_irq(xa)		spin_lock_irq(&(xa)->xa_lock)
#define xa_unlock_irq(xa)	spin_unlock_irq(&(xa)->xa_lock)
#define xa_lock_irqsave(xa, flags) \
	spin_lock_irqsave(&(xa)->xa_lock, flags)
#define xa_unlock_irqrestore(xa, flags) \
	spin_unlock_irqrestore(&(xa)->xa_lock, flags)
#define xa_store_irq		xa_store
#define xa_erase_irq		xa_erase
#define xa_insert_irq		xa_insert
#define xa_alloc_irq		xa_alloc
#define xa_alloc_cyclic_irq	xa_alloc_cyclic

#define xa_for_each_marked(xa, index, entry, filter) \
	for (index = 0, entry = xa_find(xa, &index, ULONG_MAX, filter); \
		entry != NULL; \
		entry = xa_find_after(xa, &index, ULONG_MAX, filter))
#define xa_for_each_range(xa, index, entry, start, last) \
	for (index = (start), entry = xa_find(xa, &index, last, XA_PRESENT); \
		entry != NULL; \
		entry = xa_find_after(xa, &index, last, XA_PRESENT))
#define xa_for_each_start(xa, index, entry, start) \
	xa_for_each_range(xa, index, entry, start, ULONG_MAX)
#define xa_for_each(xa, index, entry) \
	xa_for_each_start(xa, index, entry, 0)


/* a place in one; only for looking for the first number that nobody has */
struct xa_state {
	struct xarray* xa;
	unsigned long xa_index;
};
#define XA_STATE(name, array, index) \
	struct xa_state name = { .xa = (array), .xa_index = (index) }
#define XA_FREE_MARK		XA_MARK_0
#define xas_find_marked(state, max, mark) \
	({ BUILD_BUG_ON((mark) != XA_FREE_MARK); lx_xas_find_free(state, max); })
#define xas_retry(state, entry)	((void)(state), (void)(entry), false)
void* lx_xas_find_free(struct xa_state* state, unsigned long max);
/* at most "count" of what it holds, in order; how many it gave */
unsigned int xa_extract(struct xarray* xa, void** entries, unsigned long start,
	unsigned long max, unsigned int count, xa_mark_t filter);


/* #pragma mark - IDR and IDA */

struct idr {
	struct xarray idr_rt;
	unsigned int idr_base;
	unsigned int idr_next;
};

#define IDR_INIT(name)	{ .idr_rt = XARRAY_INIT((name).idr_rt, 0) }
#define DEFINE_IDR(name)	struct idr name = IDR_INIT(name)

void idr_init_base(struct idr* idr, int base);
void idr_destroy(struct idr* idr);
/* [start, end), without an end when it is 0 */
int idr_alloc(struct idr* idr, void* pointer, int start, int end, gfp_t gfp);
int idr_alloc_cyclic(struct idr* idr, void* pointer, int start, int end,
	gfp_t gfp);
void* idr_find(struct idr* idr, unsigned long id);
void* idr_remove(struct idr* idr, unsigned long id);
void* idr_replace(struct idr* idr, void* pointer, unsigned long id);
void* idr_get_next(struct idr* idr, int* id);
int idr_for_each(struct idr* idr,
	int (*function)(int id, void* pointer, void* data), void* data);

#define idr_init(idr)		idr_init_base(idr, 0)
#define idr_is_empty(idr)	xa_empty(&(idr)->idr_rt)
#define idr_preload(gfp)	rcu_read_lock()
#define idr_preload_end()	rcu_read_unlock()
#define idr_for_each_entry(idr, entry, id) \
	for (id = 0; (entry = idr_get_next(idr, &(id))) != NULL; id++)

struct ida {
	struct xarray xa;
};

#define IDA_INIT(name)	{ .xa = XARRAY_INIT((name).xa, 0) }
#define DEFINE_IDA(name)	struct ida name = IDA_INIT(name)

int ida_alloc_range(struct ida* ida, unsigned int min, unsigned int max,
	gfp_t gfp);
void ida_free(struct ida* ida, unsigned int id);

#define ida_init(ida)		xa_init(&(ida)->xa)
#define ida_destroy(ida)	xa_destroy(&(ida)->xa)
#define ida_alloc(ida, gfp)	ida_alloc_range(ida, 0, INT_MAX, gfp)
#define ida_alloc_max(ida, max, gfp)	ida_alloc_range(ida, 0, max, gfp)
#define ida_alloc_min(ida, min, gfp)	ida_alloc_range(ida, min, INT_MAX, gfp)


/* #pragma mark - radix tree */

#define radix_tree_root	xarray

struct radix_tree_iter {
	unsigned long index;
	unsigned long next_index;
};

int radix_tree_insert(struct radix_tree_root* root, unsigned long index,
	void* entry);
void** lx_radix_tree_next(struct radix_tree_root* root,
	struct radix_tree_iter* iterator);


static inline void
lx_radix_tree_start(struct radix_tree_iter* iterator, unsigned long start)
{
	iterator->next_index = start;
}


#define INIT_RADIX_TREE(root, gfp)	xa_init_flags(root, 0)
#define radix_tree_empty(root)		xa_empty(root)
#define radix_tree_lookup(root, index)	xa_load(root, index)
#define radix_tree_delete(root, index)	__xa_erase(root, index)
#define radix_tree_tag_set(root, index, tag)	__xa_set_mark(root, index, tag)
#define radix_tree_tag_clear(root, index, tag)	__xa_clear_mark(root, index, tag)
#define radix_tree_gang_lookup_tag(root, entries, start, count, tag) \
	xa_extract(root, entries, start, ULONG_MAX, count, tag)
#define radix_tree_deref_slot(slot)	rcu_dereference(*(slot))
#define radix_tree_iter_delete(root, iterator, slot) \
	((void)(slot), (void)__xa_erase(root, (iterator)->index))
#define radix_tree_for_each_slot(slot, root, iterator, start) \
	for (lx_radix_tree_start(iterator, start); \
		(slot = lx_radix_tree_next(root, iterator)) != NULL;)


#endif	/* R5_XARRAY_H */
