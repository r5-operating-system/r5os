/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * IDR, IDA and the radix tree of r5_xarray.h, on the tree of r5_xarray.c.
 */


#include "r5_xarray_private.h"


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
