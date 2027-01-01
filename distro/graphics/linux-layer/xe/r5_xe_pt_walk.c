/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Going through a program's page tables, for xe. In the place of Linux's
 * xe_pt_walk.c, which is GPL-2.0-only and was not opened; xe_pt_walk.h says what
 * this was written from.
 */
#include "xe_pt_walk.h"

#include <linux/bug.h>
#include <linux/minmax.h>


/*	One table. It goes at most max_level + 1 deep, and that is five levels. */
int
xe_pt_walk_range(struct xe_ptw* parent, unsigned int level, u64 addr, u64 end,
	struct xe_pt_walk* walk)
{
	struct xe_ptw** tables = walk->staging ? parent->staging : parent->children;
	const struct xe_pt_walk_ops* ops = walk->ops;
	pgoff_t offset = xe_pt_offset(addr, level, walk);
	u64 next;

	for (; addr < end; addr = next, offset++) {
		enum page_walk_action action = ACTION_SUBTREE;
		struct xe_ptw* child;
		u64 size;
		int error;

		/* a callback can have changed the shifts for the tables that come next */
		size = 1ull << walk->shifts[level];
		next = min_t(u64, end, (addr & ~(size - 1)) + size);
		/* nobody else has something in an entry that is all in the range */
		if (walk->shared_pt_mode && xe_pt_covers(addr, next, level, walk))
			continue;

		child = tables != NULL ? tables[offset] : NULL;
		error = ops->pt_entry(parent, offset, level, addr, next, &child, &action,
			walk);
		if (error != 0)
			return error;
		if (level == 0 || child == NULL)
			continue;

		if (action == ACTION_SUBTREE) {
			error = xe_pt_walk_range(child, level - 1, addr, next, walk);
			if (error != 0)
				return error;
		}
		if (ops->pt_post_descend != NULL) {
			error = ops->pt_post_descend(parent, offset, level, addr, next,
				&child, &action, walk);
			if (error != 0)
				return error;
		}
	}
	return 0;
}


/*	The tables that hold entries of the range and of others too. The highest table
	is always one of those. It is in no entry, so the callbacks get it as if it was
	below itself: that is how they know it. */
int
xe_pt_walk_shared(struct xe_ptw* parent, unsigned int level, u64 addr, u64 end,
	struct xe_pt_walk* walk)
{
	enum page_walk_action action = ACTION_SUBTREE;
	struct xe_ptw* child = parent;
	int error;

	walk->shared_pt_mode = true;
	error = walk->ops->pt_entry(parent, 0, level + 1, addr, end, &child, &action,
		walk);
	if (error == 0 && action == ACTION_SUBTREE)
		error = xe_pt_walk_range(parent, level, addr, end, walk);
	if (error != 0 || walk->ops->pt_post_descend == NULL)
		return error;
	/*	Also when the first callback wanted no more: a range that is the only one in
		the tree ends there, and the entries of the highest table still have to go. */
	return walk->ops->pt_post_descend(parent, 0, level + 1, addr, end, &child,
		&action, walk);
}
