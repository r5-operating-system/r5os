/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Who gives memory back when it runs short, of r5_memory.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "r5_memory_private.h"


/* #pragma mark - shrinkers */

static DECLARE_RWSEM(sShrinkersLock);
LIST_HEAD(sShrinkers);
static void shrink_work(struct work_struct* work);
DECLARE_WORK(sShrinkWork, shrink_work);
static int sLowLevel;


void
low_memory(int level)
{
	/* Haiku's thread that says so must not wait for a GPU */
	WRITE_ONCE(sLowLevel, level);
	schedule_work(&sShrinkWork);
}


struct shrinker*
shrinker_alloc(unsigned int flags, const char* name, ...)
{
	struct shrinker* shrinker = kzalloc(sizeof(struct shrinker), GFP_KERNEL);

	if (shrinker != NULL) {
		shrinker->seeks = DEFAULT_SEEKS;
		INIT_LIST_HEAD(&shrinker->lx_link);
	}
	return shrinker;
}


void
shrinker_register(struct shrinker* shrinker)
{
	down_write(&sShrinkersLock);
	list_add_tail(&shrinker->lx_link, &sShrinkers);
	up_write(&sShrinkersLock);
}


/* waits until nobody is inside its functions */
void
shrinker_free(struct shrinker* shrinker)
{
	if (shrinker == NULL)
		return;
	down_write(&sShrinkersLock);
	list_del(&shrinker->lx_link);
	up_write(&sShrinkersLock);
	kfree(shrinker);
}


/*	Asks every shrinker for its objects, all of them divided by 1 << shift.
	Returns whether anything came back. */
bool
shrink(gfp_t flags, int shift)
{
	struct shrinker* shrinker;
	unsigned long freed = 0;

	/*	An allocation of a shrinker does not shrink again. And this waits for
		nobody: the caller may hold what a shrinker elsewhere waits for. */
	if ((current->flags & PF_MEMALLOC) != 0
			|| !down_read_trylock(&sShrinkersLock)) {
		return false;
	}
	current->flags |= PF_MEMALLOC;
	list_for_each_entry(shrinker, &sShrinkers, lx_link) {
		struct shrink_control control = { .gfp_mask = flags };
		unsigned long batch = shrinker->batch != 0 ? shrinker->batch : 128;
		unsigned long total = shrinker->count_objects(shrinker, &control);

		if (total == SHRINK_EMPTY)
			continue;
		total = DIV_ROUND_UP(total, 1ul << shift);
		while (total != 0) {
			unsigned long result;

			control.nr_to_scan = min(batch, total);
			control.nr_scanned = control.nr_to_scan;
			result = shrinker->scan_objects(shrinker, &control);
			if (result == SHRINK_STOP)
				break;
			freed += result;
			/* a driver may look at more than it was asked to */
			total -= min(total, max(control.nr_scanned, 1ul));
		}
	}
	current->flags &= ~PF_MEMALLOC;
	up_read(&sShrinkersLock);
	return freed != 0;
}


static void
shrink_work(struct work_struct* work)
{
	/* Haiku's levels: 1 note, 2 warning, 3 critical */
	shrink(GFP_KERNEL, 3 - clamp(READ_ONCE(sLowLevel), 1, 3));
}


/* #pragma mark - lists of what may be given back */


int
list_lru_init(struct list_lru* lru)
{
	spin_lock_init(&lru->lx_lock);
	INIT_LIST_HEAD(&lru->lx_one.list);
	lru->lx_one.nr_items = 0;
	return 0;
}


void
list_lru_destroy(struct list_lru* lru)
{
	WARN_ON(lru->lx_one.nr_items != 0);
}


bool
list_lru_add(struct list_lru* lru, struct list_head* item, int node,
	struct mem_cgroup* group)
{
	bool added = false;

	spin_lock(&lru->lx_lock);
	if (list_empty(item)) {
		list_add_tail(item, &lru->lx_one.list);
		lru->lx_one.nr_items++;
		added = true;
	}
	spin_unlock(&lru->lx_lock);
	return added;
}


bool
list_lru_del(struct list_lru* lru, struct list_head* item, int node,
	struct mem_cgroup* group)
{
	bool removed = false;

	spin_lock(&lru->lx_lock);
	if (!list_empty(item)) {
		list_lru_isolate(&lru->lx_one, item);
		removed = true;
	}
	spin_unlock(&lru->lx_lock);
	return removed;
}


void
list_lru_isolate(struct list_lru_one* list, struct list_head* item)
{
	list_del_init(item);
	list->nr_items--;
}


void
list_lru_isolate_move(struct list_lru_one* list, struct list_head* item,
	struct list_head* to)
{
	list_move(item, to);
	list->nr_items--;
}


unsigned long
list_lru_walk_node(struct list_lru* lru, int node, list_lru_walk_cb function,
	void* data, unsigned long* _count)
{
	struct list_lru_one* list = &lru->lx_one;
	struct list_head* item;
	struct list_head* next;
	unsigned long removed = 0;

	spin_lock(&lru->lx_lock);
	for (item = list->list.next; item != &list->list && *_count > 0;
			item = next) {
		enum lru_status status;

		(*_count)--;
		next = item->next;
		status = function(item, list, data);
		if (status == LRU_STOP)
			break;
		if (status == LRU_REMOVED || status == LRU_REMOVED_RETRY)
			removed++;
		else if (status == LRU_ROTATE)
			list_move_tail(item, &list->list);

		/*	Without the lock, "next" may have gone. What was looked at counts,
			so this ends. */
		if (status == LRU_REMOVED_RETRY || status == LRU_RETRY) {
			spin_lock(&lru->lx_lock);
			next = list->list.next;
		}
	}
	spin_unlock(&lru->lx_lock);
	return removed;
}


unsigned long
list_lru_count_node(struct list_lru* lru, int node)
{
	return READ_ONCE(lru->lx_one.nr_items);
}
