/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The memory of r5_memory.h, on lx/haiku.h and r5_layer_haiku.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "r5_memory_private.h"


/* #pragma mark - the page table */

/* gets memory in parts of this many bytes */
#define PART_SIZE	(16 * PAGE_SIZE)

struct page* lx_page_table;
char* lx_physical_map;

static unsigned long sFrames;
static struct resource sRamResource = {
	.name = "System RAM",
	.flags = IORESOURCE_MEM,
	.parent = &iomem_resource
};
struct resource iomem_resource = {
	.end = ~(resource_size_t)0,
	.name = "PCI mem",
	.flags = IORESOURCE_MEM,
	.child = &sRamResource
};
pg_data_t lx_node;
static unsigned long* sParts;
static DEFINE_MUTEX(sPartsLock);


/*	The entries of these frames can be used after this. It does not wait for
	memory: who gives some back comes here too, and needs sPartsLock. */
static int
back_frames(unsigned long pfn, unsigned long count)
{
	unsigned long part = pfn * sizeof(struct page) / PART_SIZE;
	unsigned long last = ((pfn + count) * sizeof(struct page) - 1) / PART_SIZE;

	for (; part <= last; part++) {
		int error = 0;

		if ((__atomic_load_n(&sParts[BIT_WORD(part)], __ATOMIC_ACQUIRE)
				& BIT_MASK(part)) != 0) {
			continue;
		}
		mutex_lock(&sPartsLock);
		if (!test_bit(part, sParts)) {
			error = lx_haiku_reserve_back(lx_page_table, part * PART_SIZE,
				PART_SIZE);
			if (error == 0)
				set_bit(part, sParts);
		}
		mutex_unlock(&sPartsLock);
		if (error != 0)
			return error;
	}
	return 0;
}


/*	The same for a caller that may wait. A frame without its entry is of no use,
	so it is worth it to wait two seconds for the little that this needs. */
static int
back_frames_waiting(unsigned long pfn, unsigned long count)
{
	const unsigned long end = jiffies + 2 * HZ;

	for (;;) {
		int error = back_frames(pfn, count);

		if (error != -ENOMEM || time_after(jiffies, end)
				|| !lx_haiku_pages_wait(PART_SIZE / PAGE_SIZE)) {
			return error;
		}
		msleep(10);
	}
}


int
lx_memory_init(void)
{
	unsigned long parts;

	lx_machine_init();
	sFrames = lx_haiku_ram_frames();
	sRamResource.end = PFN_PHYS(sFrames) - 1;
	parts = DIV_ROUND_UP(sFrames * sizeof(struct page), PART_SIZE);
	sParts = kcalloc(BITS_TO_LONGS(parts), sizeof(long), GFP_KERNEL);
	lx_page_table = lx_haiku_reserve(parts * PART_SIZE);
	lx_physical_map = lx_haiku_physical_map();
	if (sParts == NULL || lx_page_table == NULL) {
		if (lx_page_table != NULL)
			lx_haiku_reserve_free(lx_page_table);
		lx_page_table = NULL;
		kfree(sParts);
		return -ENOMEM;
	}
	if (lx_haiku_low_memory_hook(low_memory) != 0) {
		lx_haiku_reserve_free(lx_page_table);
		lx_page_table = NULL;
		kfree(sParts);
		return -ENOMEM;
	}
	return 0;
}


/* after the last page is freed, before the work queues stop */
void
lx_memory_exit(void)
{
	lx_haiku_low_memory_hook(NULL);
	cancel_work_sync(&sShrinkWork);
	WARN_ON(!list_empty(&sShrinkers));
	lx_haiku_reserve_free(lx_page_table);
	kfree(sParts);
	lx_page_table = NULL;
}


struct page*
pfn_to_page(unsigned long pfn)
{
	/*	The memory of a card is not RAM and has no struct page. RAM that did not
		come from here can also have none, when there is no memory for its entry.
		What this layer gave out has one. */
	if (WARN_ON_ONCE(pfn >= sFrames) || back_frames(pfn, 1) != 0)
		return NULL;
	return lx_page_table + pfn;
}


/* #pragma mark - pages */


static void
describe(struct page* page, unsigned int order)
{
	unsigned long i;

	for (i = 0; i < 1ul << order; i++) {
		memset(&page[i], 0, sizeof(*page));
		page[i].lx_distance = i;
		INIT_LIST_HEAD(&page[i].lru);
	}
	page->lx_order = order;
	atomic_set(&page->_refcount, 1);
}


struct page*
lx_alloc_run(gfp_t flags, unsigned int order)
{
	unsigned long long physical;
	unsigned long count = 1ul << order;
	bool again = gfpflags_allow_blocking(flags) && (flags & __GFP_NORETRY) == 0;
	/* nobody waits for memory while giving some back */
	const bool may_wait = again && (current->flags & PF_MEMALLOC) == 0;
	bool wait = may_wait;
	int error;

	while (lx_haiku_pages_alloc(count,
			(flags & __GFP_DMA32) != 0 ? 1ull << 32 : 0,
			(flags & __GFP_ZERO) != 0, &physical) == NULL) {
		bool freed = again && shrink(flags, 0);

		if ((flags & __GFP_NOFAIL) != 0) {
			msleep(1);
			continue;
		}
		again = false;
		if (freed)
			continue;
		if (!wait || !lx_haiku_pages_wait(count))
			return NULL;
		wait = false;
	}
	do {
		error = may_wait ? back_frames_waiting(PHYS_PFN(physical), count)
			: back_frames(PHYS_PFN(physical), count);
		if (error == 0 || (flags & __GFP_NOFAIL) == 0)
			break;
		msleep(1);
	} while (true);
	if (error != 0) {
		lx_haiku_frames_free(PHYS_PFN(physical), count);
		return NULL;
	}
	describe(lx_page_table + PHYS_PFN(physical), order);
	return lx_page_table + PHYS_PFN(physical);
}


struct page*
alloc_pages(gfp_t flags, unsigned int order)
{
	return WARN_ON_ONCE(order > MAX_PAGE_ORDER) ? NULL
		: lx_alloc_run(flags, order);
}


void
put_page(struct page* page)
{
	page = compound_head(page);
	if (WARN_ON(atomic_read(&page->_refcount) <= 0))
		return;
	if (atomic_dec_and_test(&page->_refcount))
		lx_haiku_frames_free(page_to_pfn(page), 1ul << page->lx_order);
}


void
__free_pages(struct page* page, unsigned int order)
{
	if (page == NULL || WARN_ON(page->lx_distance != 0
			|| page->lx_order != order)) {
		return;
	}
	put_page(page);
}


/* every page becomes an allocation of its own */
void
split_page(struct page* page, unsigned int order)
{
	unsigned long i;

	if (WARN_ON(page->lx_order != order || page_count(page) != 1))
		return;
	for (i = 0; i < 1ul << order; i++)
		describe(page + i, 0);
}


unsigned long
totalram_pages(void)
{
	return lx_haiku_total_pages();
}
