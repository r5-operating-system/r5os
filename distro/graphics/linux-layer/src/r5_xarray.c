/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tree of r5_xarray.h.
 */


#define NODE_BITS	6
#define NODE_SLOTS	(1u << NODE_BITS)
#define NODE_MASK	(NODE_SLOTS - 1)

/*	A place at level "shift" stands for 1 << shift numbers. The lowest level
	has the entries. The root has as many levels as the highest number needs. */
struct lx_xa_node {
	struct lx_xa_node* parent;
	unsigned char shift;
	unsigned char place;		/* in the parent */
	unsigned char count;		/* places in use */
	u64 full;			/* places without a free number under them */
	u64 marks[XA_MARKS];		/* places with that mark under them */
	struct rcu_head rcu;
	void* slots[NODE_SLOTS];
};


/*	Where a change gets its nodes: the row, and when that is empty the
	allocator. "missing" is not 0 when both had none: so many it needs. */
struct supply {
	gfp_t gfp;
	struct lx_xa_node* nodes;	/* through "parent" */
	unsigned int missing;
};


static inline unsigned int
place_of(const struct lx_xa_node* node, unsigned long index)
{
	return (index >> node->shift) & NODE_MASK;
}


/* the highest number under a node that starts at 0 */
static inline unsigned long
last_of(const struct lx_xa_node* node)
{
	return node->shift + NODE_BITS >= BITS_PER_LONG
		? ULONG_MAX : (1ul << (node->shift + NODE_BITS)) - 1;
}


static inline void*
visible(void* entry)
{
	return entry == XA_ZERO_ENTRY ? NULL : entry;
}


static inline void*
slot_of(const struct lx_xa_node* node, unsigned int place)
{
	return __atomic_load_n(&node->slots[place], __ATOMIC_ACQUIRE);
}


/* the lowest node that has the number, with the lock or under RCU */
static struct lx_xa_node*
leaf_of(struct xarray* xa, unsigned long index)
{
	struct lx_xa_node* node = __atomic_load_n(&xa->lx_root, __ATOMIC_ACQUIRE);

	if (node == NULL || index > last_of(node))
		return NULL;
	while (node != NULL && node->shift != 0)
		node = slot_of(node, place_of(node, index));
	return node;
}


/* #pragma mark - changing it, with the lock held */


/* 1 when a place of the node became full, 0 when it is not any more */
static void
set_full(struct lx_xa_node* node, unsigned int place, bool full)
{
	for (; node != NULL; place = node->place, node = node->parent) {
		bool before = node->full == ~0ull;
		u64 bits = full ? node->full | BIT_ULL(place)
			: node->full & ~BIT_ULL(place);

		if (bits == node->full)
			return;
		node->full = bits;
		full = bits == ~0ull;
		if (full == before)
			return;
	}
}


static void
set_mark(struct lx_xa_node* node, unsigned int place, unsigned int mark)
{
	for (; node != NULL; place = node->place, node = node->parent)
		WRITE_ONCE(node->marks[mark], node->marks[mark] | BIT_ULL(place));
}


static void
clear_mark(struct lx_xa_node* node, unsigned int place, unsigned int mark)
{
	for (; node != NULL; place = node->place, node = node->parent) {
		WRITE_ONCE(node->marks[mark], node->marks[mark] & ~BIT_ULL(place));
		if (node->marks[mark] != 0)
			return;
	}
}


/* takes out a node without places in use, and what is empty above it */
static void
remove_empty(struct xarray* xa, struct lx_xa_node* node)
{
	while (node != NULL && node->count == 0) {
		struct lx_xa_node* parent = node->parent;

		if (parent == NULL)
			__atomic_store_n(&xa->lx_root, NULL, __ATOMIC_RELEASE);
		else {
			__atomic_store_n(&parent->slots[node->place], NULL,
				__ATOMIC_RELEASE);
			parent->count--;
		}
		kfree_rcu(node, rcu);
		node = parent;
	}
}


static struct lx_xa_node*
new_node(struct lx_xa_node* parent, unsigned int place, unsigned int shift,
	struct supply* supply)
{
	struct lx_xa_node* node = supply->nodes;

	if (node != NULL)
		supply->nodes = node->parent;
	else
		node = kzalloc(sizeof(*node), supply->gfp & ~__GFP_ZERO);
	if (node != NULL) {
		node->parent = parent;
		node->place = place;
		node->shift = shift;
	}
	return node;
}


/* how many nodes make_leaf() makes */
static unsigned int
count_missing(struct xarray* xa, unsigned long index)
{
	struct lx_xa_node* node = xa->lx_root;
	unsigned int shift = node != NULL ? node->shift : 0;
	unsigned int count = node != NULL ? 0 : 1;

	while (shift + NODE_BITS < BITS_PER_LONG
			&& index >> (shift + NODE_BITS) != 0) {
		shift += NODE_BITS;
		/* without a root there is only one at the top */
		if (node != NULL)
			count++;
	}
	/* under a new node there is nothing yet for this number */
	while (count == 0 && node->shift != 0) {
		shift = node->shift;
		node = node->slots[place_of(node, index)];
		if (node == NULL)
			break;
		shift = 0;
	}
	return count + shift / NODE_BITS;
}


/* leaf_of(), with the nodes that are missing; NULL without memory */
static struct lx_xa_node*
make_leaf(struct xarray* xa, unsigned long index, struct supply* supply)
{
	struct lx_xa_node* node = xa->lx_root;

	if (node == NULL) {
		unsigned int shift = 0;

		while (shift + NODE_BITS < BITS_PER_LONG
				&& index >> (shift + NODE_BITS) != 0) {
			shift += NODE_BITS;
		}
		node = new_node(NULL, 0, shift, supply);
		if (node == NULL)
			return NULL;
		__atomic_store_n(&xa->lx_root, node, __ATOMIC_RELEASE);
	}
	while (index > last_of(node)) {
		struct lx_xa_node* above = new_node(NULL, 0,
			node->shift + NODE_BITS, supply);
		unsigned int mark;

		if (above == NULL)
			return NULL;
		above->slots[0] = node;
		above->count = 1;
		above->full = node->full == ~0ull;
		for (mark = 0; mark < XA_MARKS; mark++)
			above->marks[mark] = node->marks[mark] != 0;
		node->parent = above;
		__atomic_store_n(&xa->lx_root, above, __ATOMIC_RELEASE);
		node = above;
	}
	while (node->shift != 0) {
		unsigned int place = place_of(node, index);
		struct lx_xa_node* below = node->slots[place];

		if (below == NULL) {
			below = new_node(node, place, node->shift - NODE_BITS, supply);
			if (below == NULL) {
				remove_empty(xa, node);
				return NULL;
			}
			__atomic_store_n(&node->slots[place], below, __ATOMIC_RELEASE);
			node->count++;
		}
		node = below;
	}
	return node;
}


/* puts the entry there, NULL for none, and gives what was there */
static void*
replace(struct xarray* xa, unsigned long index, void* entry,
	struct supply* supply)
{
	struct lx_xa_node* node = entry != NULL ? make_leaf(xa, index, supply)
		: leaf_of(xa, index);
	unsigned int place = index & NODE_MASK;
	void* old;

	if (node == NULL) {
		if (entry == NULL)
			return NULL;
		supply->missing = count_missing(xa, index);
		return XA_ERROR(-ENOMEM);
	}
	old = node->slots[place];
	if (old == entry)
		return old;
	__atomic_store_n(&node->slots[place], entry, __ATOMIC_RELEASE);
	if (old == NULL) {
		node->count++;
		set_full(node, place, true);
	} else if (entry == NULL) {
		unsigned int mark;

		node->count--;
		for (mark = 0; mark < XA_MARKS; mark++) {
			if ((node->marks[mark] & BIT_ULL(place)) != 0)
				clear_mark(node, place, mark);
		}
		set_full(node, place, false);
		remove_empty(xa, node);
	}
	return old;
}


/* the lowest number from "index" to "max" without an entry */
static bool
find_free(struct xarray* xa, unsigned long index, unsigned long max,
	unsigned long* _index)
{
	while (index <= max) {
		struct lx_xa_node* node = xa->lx_root;

		if (node == NULL || index > last_of(node))
			break;
		for (;;) {
			unsigned int place = place_of(node, index);
			u64 free = ~node->full & (~0ull << place);
			unsigned int found;

			if (free == 0) {
				/* on with the first number after this node */
				unsigned long after = index | last_of(node);

				if (after >= max)
					return false;
				index = after + 1;
				break;
			}
			found = __builtin_ctzll(free);
			if (found != place) {
				index = (index & ~last_of(node))
					| (unsigned long)found << node->shift;
			}
			if (node->shift == 0 || node->slots[found] == NULL)
				goto out;
			node = node->slots[found];
		}
	}
out:
	*_index = index;
	return index <= max;
}


/* #pragma mark - xarray */


void
xa_init_flags(struct xarray* xa, gfp_t flags)
{
	spin_lock_init(&xa->xa_lock);
	xa->xa_flags = flags;
	xa->lx_root = NULL;
}


void
xa_destroy(struct xarray* xa)
{
	struct lx_xa_node* node;

	xa_lock(xa);
	node = xa->lx_root;
	__atomic_store_n(&xa->lx_root, NULL, __ATOMIC_RELEASE);
	if (node != NULL)
		node->full = 0;
	while (node != NULL) {
		struct lx_xa_node* below = NULL;
		struct lx_xa_node* parent = node->parent;

		/*	down first; a reader may still be here, so nothing changes but
			"full", which only we look at: the places that are done */
		if (node->shift != 0) {
			unsigned int place = node->full == ~0ull ? NODE_SLOTS
				: __builtin_ctzll(~node->full);
			while (place < NODE_SLOTS && node->slots[place] == NULL)
				place++;
			if (place < NODE_SLOTS) {
				below = node->slots[place];
				below->full = 0;
				node->full |= ~0ull >> (63 - place);
			}
		}
		if (below != NULL) {
			node = below;
			continue;
		}
		kfree_rcu(node, rcu);
		node = parent;
	}
	xa_unlock(xa);
}


void*
xa_load(struct xarray* xa, unsigned long index)
{
	struct lx_xa_node* node;
	void* entry = NULL;

	rcu_read_lock();
	node = leaf_of(xa, index);
	if (node != NULL)
		entry = visible(slot_of(node, index & NODE_MASK));
	rcu_read_unlock();
	return entry;
}


/* #pragma mark - changing an entry */

/*	A change may need nodes, and to get memory can mean that a driver gives some
	back. That must not happen with the lock: the driver may come back here for
	it. So a change first asks for what is there at once. When that is not
	enough and the caller can wait, the lock goes, the nodes are made, and all of
	it is done again, because something else can be in the table by then. Linux
	promises the same for the calls with the two underscores. */


/* whether to try again */
static bool
make_nodes(struct xarray* xa, struct supply* supply, gfp_t gfp)
{
	unsigned int count = supply->missing;

	if (count == 0 || !gfpflags_allow_blocking(gfp))
		return false;
	xa_unlock(xa);
	for (; count > 0; count--) {
		struct lx_xa_node* node = kzalloc(sizeof(*node), gfp & ~__GFP_ZERO);

		if (node == NULL)
			break;
		node->parent = supply->nodes;
		supply->nodes = node;
	}
	xa_lock(xa);
	return count == 0;
}


static void
free_nodes(struct supply* supply)
{
	while (supply->nodes != NULL) {
		struct lx_xa_node* node = supply->nodes;

		supply->nodes = node->parent;
		kfree(node);
	}
}


#define SUPPLIED(xa, _gfp, call) \
	({ \
		struct supply supply = { .gfp = (_gfp) & ~__GFP_DIRECT_RECLAIM }; \
		__typeof__(call) __result; \
		do { \
			supply.missing = 0; \
			__result = call; \
		} while (make_nodes(xa, &supply, _gfp)); \
		free_nodes(&supply); \
		__result; \
	})
#define LOCKED(xa, type, call) \
	({ type __result; xa_lock(xa); __result = call; xa_unlock(xa); __result; })


void*
__xa_store(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp)
{
	/* in a table that gives out numbers, NULL keeps the number taken */
	if (entry == NULL && (xa->xa_flags & (XA_FLAGS_ALLOC | XA_FLAGS_ALLOC1)) != 0)
		entry = XA_ZERO_ENTRY;
	return visible(SUPPLIED(xa, gfp, replace(xa, index, entry, &supply)));
}


void*
__xa_erase(struct xarray* xa, unsigned long index)
{
	/* this needs no nodes */
	return visible(replace(xa, index, NULL, NULL));
}


/* a place that is only kept free counts as empty */
static void*
exchange(struct xarray* xa, unsigned long index, void* old, void* entry,
	struct supply* supply)
{
	void* now = xa_load(xa, index);

	if (now != old)
		return now;
	entry = replace(xa, index, entry, supply);
	return xa_is_err(entry) ? entry : now;
}


void*
__xa_cmpxchg(struct xarray* xa, unsigned long index, void* old, void* entry,
	gfp_t gfp)
{
	return SUPPLIED(xa, gfp, exchange(xa, index, old, entry, &supply));
}


/* -EBUSY also for a place that is kept free */
static int
insert(struct xarray* xa, unsigned long index, void* entry,
	struct supply* supply)
{
	struct lx_xa_node* node = leaf_of(xa, index);

	if (node != NULL && node->slots[index & NODE_MASK] != NULL)
		return -EBUSY;
	return xa_err(replace(xa, index, entry != NULL ? entry : XA_ZERO_ENTRY,
		supply));
}


int
__xa_insert(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp)
{
	return SUPPLIED(xa, gfp, insert(xa, index, entry, &supply));
}


static int
give_number(struct xarray* xa, u32* index, void* entry, struct xa_limit limit,
	struct supply* supply)
{
	unsigned long found;
	unsigned long min = limit.min;
	void* old;

	if ((xa->xa_flags & XA_FLAGS_ALLOC1) != 0 && min == 0)
		min = 1;
	if (!find_free(xa, min, limit.max, &found))
		return -EBUSY;
	/*	first: "index" can be in what the entry points at, and a reader sees the
		entry at once */
	WRITE_ONCE(*index, found);
	old = replace(xa, found, entry != NULL ? entry : XA_ZERO_ENTRY, supply);
	return xa_err(old);
}


int
__xa_alloc(struct xarray* xa, u32* index, void* entry, struct xa_limit limit,
	gfp_t gfp)
{
	return SUPPLIED(xa, gfp, give_number(xa, index, entry, limit, &supply));
}


static int
give_next_number(struct xarray* xa, u32* index, void* entry,
	struct xa_limit limit, u32* next, struct supply* supply)
{
	struct xa_limit rest = limit;
	int wrapped = 0;
	int error;

	rest.min = max(limit.min, *next);
	error = give_number(xa, index, entry, rest, supply);
	if (error == -EBUSY && rest.min > limit.min) {
		wrapped = 1;
		error = give_number(xa, index, entry, limit, supply);
	}
	if (error != 0)
		return error;
	/* after the highest number this is 0, and the lowest one is next */
	*next = *index + 1;
	return wrapped;
}


int
__xa_alloc_cyclic(struct xarray* xa, u32* index, void* entry,
	struct xa_limit limit, u32* next, gfp_t gfp)
{
	return SUPPLIED(xa, gfp,
		give_next_number(xa, index, entry, limit, next, &supply));
}


void*
xa_store(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp)
{
	return LOCKED(xa, void*, __xa_store(xa, index, entry, gfp));
}


void*
xa_erase(struct xarray* xa, unsigned long index)
{
	return LOCKED(xa, void*, __xa_erase(xa, index));
}


void*
xa_cmpxchg(struct xarray* xa, unsigned long index, void* old, void* entry,
	gfp_t gfp)
{
	return LOCKED(xa, void*, __xa_cmpxchg(xa, index, old, entry, gfp));
}


int
xa_insert(struct xarray* xa, unsigned long index, void* entry, gfp_t gfp)
{
	return LOCKED(xa, int, __xa_insert(xa, index, entry, gfp));
}


int
xa_reserve(struct xarray* xa, unsigned long index, gfp_t gfp)
{
	int error = xa_insert(xa, index, NULL, gfp);
	return error == -EBUSY ? 0 : error;
}


int
xa_alloc(struct xarray* xa, u32* index, void* entry, struct xa_limit limit,
	gfp_t gfp)
{
	return LOCKED(xa, int, __xa_alloc(xa, index, entry, limit, gfp));
}


int
xa_alloc_cyclic(struct xarray* xa, u32* index, void* entry,
	struct xa_limit limit, u32* next, gfp_t gfp)
{
	return LOCKED(xa, int,
		__xa_alloc_cyclic(xa, index, entry, limit, next, gfp));
}


/*	The first entry from "index" on, under RCU: the caller has the lock or is
	a reader. Its place in *_slot, for the radix tree. */
static void*
find_entry(struct xarray* xa, unsigned long* _index, unsigned long max,
	xa_mark_t filter, void*** _slot)
{
	unsigned long index = *_index;

	while (index <= max) {
		struct lx_xa_node* node
			= __atomic_load_n(&xa->lx_root, __ATOMIC_ACQUIRE);

		if (node == NULL || index > last_of(node))
			return NULL;
		for (;;) {
			unsigned int place = place_of(node, index);
			unsigned int found = place;
			void* entry = NULL;

			if (filter != XA_PRESENT) {
				u64 marked = READ_ONCE(node->marks[filter]) & (~0ull << place);
				found = marked != 0 ? __builtin_ctzll(marked) : NODE_SLOTS;
				if (marked != 0)
					entry = slot_of(node, found);
			} else {
				while (found < NODE_SLOTS
						&& (entry = slot_of(node, found)) == NULL) {
					found++;
				}
			}
			if (found == NODE_SLOTS) {
				/* on with the first number after this node */
				index |= last_of(node);
				if (index >= max)
					return NULL;
				index++;
				break;
			}
			if (found != place) {
				index = (index & ~last_of(node))
					| (unsigned long)found << node->shift;
				if (index > max)
					return NULL;
			}
			if (node->shift != 0 && entry != NULL) {
				node = entry;
				continue;
			}
			if (visible(entry) != NULL) {
				*_index = index;
				if (_slot != NULL)
					*_slot = &node->slots[found];
				return entry;
			}
			/* kept free, or taken out a moment ago */
			index |= (1ul << node->shift) - 1;
			if (index >= max)
				return NULL;
			index++;
			break;
		}
	}
	return NULL;
}


void*
xa_find(struct xarray* xa, unsigned long* index, unsigned long max,
	xa_mark_t filter)
{
	void* entry;

	rcu_read_lock();
	entry = find_entry(xa, index, max, filter, NULL);
	rcu_read_unlock();
	return entry;
}


void*
xa_find_after(struct xarray* xa, unsigned long* index, unsigned long max,
	xa_mark_t filter)
{
	unsigned long next = *index + 1;
	void* entry;

	if (next == 0)
		return NULL;
	entry = xa_find(xa, &next, max, filter);
	if (entry != NULL)
		*index = next;
	return entry;
}


void*
lx_xas_find_free(struct xa_state* state, unsigned long max)
{
	while (state->xa_index < max && xa_load(state->xa, state->xa_index) != NULL)
		state->xa_index++;
	return NULL;
}


unsigned int
xa_extract(struct xarray* xa, void** entries, unsigned long start,
	unsigned long max, unsigned int count, xa_mark_t filter)
{
	unsigned int done = 0;
	void* entry;

	if (count == 0)
		return 0;
	for (entry = xa_find(xa, &start, max, filter); entry != NULL;
			entry = xa_find_after(xa, &start, max, filter)) {
		entries[done++] = entry;
		if (done == count)
			break;
	}
	return done;
}


bool
xa_get_mark(struct xarray* xa, unsigned long index, xa_mark_t mark)
{
	struct lx_xa_node* node;
	bool marked;

	rcu_read_lock();
	node = leaf_of(xa, index);
	marked = node != NULL
		&& (READ_ONCE(node->marks[mark]) & BIT_ULL(index & NODE_MASK)) != 0;
	rcu_read_unlock();
	return marked;
}


void
__xa_set_mark(struct xarray* xa, unsigned long index, xa_mark_t mark)
{
	struct lx_xa_node* node = leaf_of(xa, index);

	if (node != NULL && visible(node->slots[index & NODE_MASK]) != NULL)
		set_mark(node, index & NODE_MASK, mark);
}


void
__xa_clear_mark(struct xarray* xa, unsigned long index, xa_mark_t mark)
{
	struct lx_xa_node* node = leaf_of(xa, index);

	if (node != NULL
			&& (node->marks[mark] & BIT_ULL(index & NODE_MASK)) != 0) {
		clear_mark(node, index & NODE_MASK, mark);
	}
}


void
xa_set_mark(struct xarray* xa, unsigned long index, xa_mark_t mark)
{
	xa_lock(xa);
	__xa_set_mark(xa, index, mark);
	xa_unlock(xa);
}


void
xa_clear_mark(struct xarray* xa, unsigned long index, xa_mark_t mark)
{
	xa_lock(xa);
	__xa_clear_mark(xa, index, mark);
	xa_unlock(xa);
}


/* #pragma mark - IDR and IDA */


void
idr_init_base(struct idr* idr, int base)
{
	xa_init(&idr->idr_rt);
	idr->idr_base = base;
	idr->idr_next = 0;
}


void
idr_destroy(struct idr* idr)
{
	xa_destroy(&idr->idr_rt);
}


int
idr_alloc(struct idr* idr, void* pointer, int start, int end, gfp_t gfp)
{
	int last = end > 0 ? end - 1 : INT_MAX;
	int base = idr->idr_base;
	/* the lock is the caller's, who knows whether it may wait with it */
	struct supply supply = { .gfp = gfp };
	u32 id;
	int error;

	if (WARN_ON_ONCE(start < 0))
		return -EINVAL;
	start = max(start, base);
	if (last < start)
		return -ENOSPC;
	error = give_number(&idr->idr_rt, &id, pointer,
		XA_LIMIT(start - base, last - base), &supply);
	if (error != 0)
		return error == -EBUSY ? -ENOSPC : error;
	return id + base;
}


int
idr_alloc_cyclic(struct idr* idr, void* pointer, int start, int end, gfp_t gfp)
{
	int next = max_t(int, idr->idr_next, start);
	int id = idr_alloc(idr, pointer, next, end, gfp);

	if (id == -ENOSPC && next > start)
		id = idr_alloc(idr, pointer, start, end, gfp);
	if (id >= 0)
		idr->idr_next = id == INT_MAX ? 0 : id + 1;
	return id;
}


void*
idr_find(struct idr* idr, unsigned long id)
{
	return id < idr->idr_base ? NULL
		: xa_load(&idr->idr_rt, id - idr->idr_base);
}


void*
idr_remove(struct idr* idr, unsigned long id)
{
	return id < idr->idr_base ? NULL
		: __xa_erase(&idr->idr_rt, id - idr->idr_base);
}


/* the number stays taken when the new pointer is NULL */
void*
idr_replace(struct idr* idr, void* pointer, unsigned long id)
{
	struct lx_xa_node* node = id < idr->idr_base ? NULL
		: leaf_of(&idr->idr_rt, id - idr->idr_base);

	if (node == NULL || node->slots[(id - idr->idr_base) & NODE_MASK] == NULL)
		return ERR_PTR(-ENOENT);
	/* its node is there */
	return visible(replace(&idr->idr_rt, id - idr->idr_base,
		pointer != NULL ? pointer : XA_ZERO_ENTRY, NULL));
}


void*
idr_get_next(struct idr* idr, int* id)
{
	unsigned long index = *id < (int)idr->idr_base ? 0 : *id - idr->idr_base;
	/* a loop that went past the highest number is done */
	void* entry = *id < 0 ? NULL
		: xa_find(&idr->idr_rt, &index, INT_MAX - idr->idr_base, XA_PRESENT);

	if (entry != NULL)
		*id = index + idr->idr_base;
	return entry;
}


int
idr_for_each(struct idr* idr, int (*function)(int, void*, void*), void* data)
{
	void* entry;
	int id;

	idr_for_each_entry(idr, entry, id) {
		int result = function(id, entry, data);
		if (result != 0)
			return result;
	}
	return 0;
}


int
ida_alloc_range(struct ida* ida, unsigned int min, unsigned int max, gfp_t gfp)
{
	u32 id;
	int error;

	if (min > INT_MAX)
		return -ENOSPC;
	error = xa_alloc(&ida->xa, &id, xa_mk_value(1),
		XA_LIMIT(min, min_t(unsigned int, max, INT_MAX)), gfp);
	if (error != 0)
		return error == -EBUSY ? -ENOSPC : error;
	return id;
}


void
ida_free(struct ida* ida, unsigned int id)
{
	WARN_ON(xa_erase(&ida->xa, id) == NULL);
}


/* #pragma mark - radix tree */


int
radix_tree_insert(struct radix_tree_root* root, unsigned long index,
	void* entry)
{
	/* the lock is the caller's here, too */
	struct supply supply = { .gfp = GFP_KERNEL };
	int error = insert(root, index, entry, &supply);

	return error == -EBUSY ? -EEXIST : error;
}


void**
lx_radix_tree_next(struct radix_tree_root* root,
	struct radix_tree_iter* iterator)
{
	void** slot = NULL;

	iterator->index = iterator->next_index;
	if (find_entry(root, &iterator->index, ULONG_MAX - 1, XA_PRESENT, &slot)
			== NULL) {
		return NULL;
	}
	iterator->next_index = iterator->index + 1;
	return slot;
}
