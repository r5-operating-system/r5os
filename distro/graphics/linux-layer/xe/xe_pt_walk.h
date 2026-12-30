/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL-2.0-only and was not
 * opened. xe keeps a program's page tables as a tree in memory, and goes through a
 * range of addresses in it with the functions here. Written from the files of xe
 * that are MIT: xe_pt.c, which has the callbacks and says what it expects of them,
 * and xe_pt_types.h.
 */
#ifndef R5_XE_PT_WALK_H
#define R5_XE_PT_WALK_H


#include <linux/pgtable.h>
#include <linux/types.h>


struct xe_ptw;
struct xe_pt_walk;

/*	One page table: xe_pt.c has it inside its own struct. A table of the lowest
	level has no tables below it, and both are NULL. "staging" is how the tree will
	be when changes that are being prepared are done. */
struct xe_ptw {
	struct xe_ptw**	children;
	struct xe_ptw**	staging;
};

#ifndef R5_PAGE_WALK_ACTION
#define R5_PAGE_WALK_ACTION
/*	What a callback wants next: go into the table below this entry, or go on with
	the next entry; linux/pagewalk.h has these names. */
enum page_walk_action {
	ACTION_SUBTREE = 0,
	ACTION_CONTINUE = 1,
	ACTION_AGAIN = 2
};
#endif

/*	"offset" is the entry in "parent", "level" the level of "parent", and
	[addr, next) the part of the range in that entry. "child" is the table below it
	or NULL; a callback may put another one there, and the walk then goes into that
	one. It is a copy: the tree itself does not change. */
typedef int (*xe_pt_entry_fn)(struct xe_ptw* parent, pgoff_t offset,
	unsigned int level, u64 addr, u64 next, struct xe_ptw** child,
	enum page_walk_action* action, struct xe_pt_walk* walk);

struct xe_pt_walk_ops {
	/* before the table below the entry */
	xe_pt_entry_fn	pt_entry;
	/* after it, also when the walk did not go in; may be NULL */
	xe_pt_entry_fn	pt_post_descend;
};

struct xe_pt_walk {
	const struct xe_pt_walk_ops*	ops;
	/*	For each level, how many bits of an address are below an entry. A callback
		may put others here for the table that comes next. */
	const u64*						shifts;
	/* the highest level that a tree has */
	unsigned int					max_level;
	/*	Only entries of which the range has a part, and not all: the tables that
		the range shares with others. xe_pt_walk_shared() sets it. */
	bool							shared_pt_mode;
	/* go through "staging" and not through "children" */
	bool							staging;
};


int xe_pt_walk_range(struct xe_ptw* parent, unsigned int level, u64 addr, u64 end,
	struct xe_pt_walk* walk);
int xe_pt_walk_shared(struct xe_ptw* parent, unsigned int level, u64 addr, u64 end,
	struct xe_pt_walk* walk);


/* whether [addr, end) is a whole entry of that level */
static inline bool
xe_pt_covers(u64 addr, u64 end, unsigned int level, const struct xe_pt_walk* walk)
{
	u64 size = 1ull << walk->shifts[level];

	return end - addr == size && (addr & (size - 1)) == 0;
}


/* how many entries of one table [addr, end) touches, also those at its edges */
static inline pgoff_t
xe_pt_num_entries(u64 addr, u64 end, unsigned int level,
	const struct xe_pt_walk* walk)
{
	u64 size = 1ull << walk->shifts[level];

	return ((end + size - 1) >> walk->shifts[level]) - (addr >> walk->shifts[level]);
}


/* which entry of its table an address is in */
static inline pgoff_t
xe_pt_offset(u64 addr, unsigned int level, const struct xe_pt_walk* walk)
{
	if (level < walk->max_level)
		addr &= (1ull << walk->shifts[level + 1]) - 1;
	return addr >> walk->shifts[level];
}


#endif	/* R5_XE_PT_WALK_H */
