/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The nodes of the tree, for r5_xarray.c and r5_idr.c.
 */
#ifndef R5_XARRAY_PRIVATE_H
#define R5_XARRAY_PRIVATE_H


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


/* r5_xarray.c */
struct lx_xa_node* leaf_of(struct xarray* xa, unsigned long index);
int insert(struct xarray* xa, unsigned long index, void* entry,
	struct supply* supply);
void* replace(struct xarray* xa, unsigned long index, void* entry,
	struct supply* supply);
int give_number(struct xarray* xa, u32* index, void* entry, struct xa_limit limit,
	struct supply* supply);
void* find_entry(struct xarray* xa, unsigned long* _index, unsigned long max,
	xa_mark_t filter, void*** _slot);


#endif	/* R5_XARRAY_PRIVATE_H */
