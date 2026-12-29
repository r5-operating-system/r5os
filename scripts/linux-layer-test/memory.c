/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tests of the layer's memory, trees and tables. Trees and tables do
 * thousands of random steps next to a plain array that does the same.
 */


#include <linux/scatterlist.h>

#include <r5_layer_haiku.h>

#include "test.h"

static u64 sRandom = 1;


static u32
random_below(u32 limit)
{
	sRandom = sRandom * 6364136223846793005ull + 1442695040888963407ull;
	return (u32)(sRandom >> 33) % limit;
}


/* #pragma mark - memory */


struct cached {
	long value;
	char rest[53];
};

static int sBuilt;


static void
build_cached(void* object)
{
	((struct cached*)object)->value = 42;
	sBuilt++;
}


static void
test_small(void)
{
	struct kmem_cache* cache;
	struct cached* cached;
	size_t size;
	char* block;
	int i;

	for (size = 32; size <= PAGE_SIZE; size *= 2) {
		block = kmalloc(size, GFP_KERNEL);
		CHECK(IS_ALIGNED((unsigned long)block, size) && ksize(block) == size);
		kfree(block);
	}
	CHECK(kmalloc(0, GFP_KERNEL) == ZERO_SIZE_PTR);
	kfree(ZERO_SIZE_PTR);
	kfree(NULL);

	block = kmalloc(5, GFP_KERNEL);
	memcpy(block, "abcd", 5);
	block = krealloc(block, 100, GFP_KERNEL | __GFP_ZERO);
	CHECK(!strcmp(block, "abcd"));
	for (i = 5; i < 100; i++)
		CHECK(block[i] == 0);
	block = krealloc(block, 3, GFP_KERNEL);
	CHECK(ksize(block) == 3 && block[2] == 'c');
	CHECK(krealloc(block, 0, GFP_KERNEL) == ZERO_SIZE_PTR);
	cached = kzalloc_obj(*cached);
	CHECK(cached->value == 0);
	kfree(cached);

	block = vzalloc(10000);
	CHECK(is_vmalloc_addr(block) && block[9999] == 0);
	kvfree(block);
	block = kvmalloc(PAGE_SIZE, GFP_KERNEL);
	CHECK(!is_vmalloc_addr(block));
	kvfree(block);

	sBuilt = 0;
	cache = kmem_cache_create("test", sizeof(struct cached), 0,
		SLAB_HWCACHE_ALIGN | SLAB_TYPESAFE_BY_RCU, build_cached);
	cached = kmem_cache_alloc(cache, GFP_KERNEL);
	CHECK(IS_ALIGNED((unsigned long)cached, 64));
	CHECK(cached->value == 42 && sBuilt == 1);
	memset(cached->rest, 1, sizeof(cached->rest));
	rcu_read_lock();
	kmem_cache_free(cache, cached);
	/* i915 gives an object of a cache back this way */
	cached = kmem_cache_zalloc(cache, GFP_KERNEL);
	CHECK(ksize(cached) >= sizeof(struct cached));
	kfree(cached);
	/* freed, but still there while somebody reads */
	msleep(20);
	CHECK(READ_ONCE(cached->value) == 42);
	rcu_read_unlock();
	kmem_cache_destroy(cache);
}


static void
test_pages(void)
{
	static bool told;
	struct page* run = alloc_pages(GFP_KERNEL | __GFP_ZERO, 3);
	struct page* other;
	struct page* few[3];
	struct page** array;
	char* mapped;
	char* again;
	char* refused;
	int i;

	CHECK(run != NULL && host_frames_used() == 8);
	CHECK(IS_ALIGNED(page_to_phys(run), PAGE_SIZE));
	CHECK(page_to_pfn(run + 7) == page_to_pfn(run) + 7);
	CHECK(pfn_to_page(page_to_pfn(run) + 5) == run + 5);
	CHECK(virt_to_page((char*)page_address(run) + 3 * PAGE_SIZE + 9) == run + 3);
	CHECK(((char*)page_address(run))[8 * PAGE_SIZE - 1] == 0);
	CHECK(folio_nr_pages(page_folio(run + 6)) == 8);
	CHECK(page_folio(run + 6) == page_folio(run));
	/* any page of the run holds the run */
	get_page(run + 4);
	__free_pages(run, 3);
	CHECK(host_frames_used() == 8 && page_count(run) == 1);
	put_page(run + 4);
	CHECK(host_frames_used() == 0);

	run = alloc_pages(GFP_KERNEL, 2);
	split_page(run, 2);
	__free_page(run + 1);
	CHECK(host_frames_used() == 3 && page_count(run + 2) == 1);
	few[0] = run + 3;
	few[1] = run;
	few[2] = run + 2;
	mapped = vmap(few, 3, VM_MAP, PAGE_KERNEL);
	mapped[0] = 'x';
	mapped[2 * PAGE_SIZE + 1] = 'y';
	CHECK(((char*)page_address(run + 3))[0] == 'x');
	CHECK(((char*)page_address(run + 2))[1] == 'y');
	vunmap(mapped);

	/* this mapping owns its pages and the array */
	array = kmalloc_objs(*array, 3);
	for (i = 0; i < 3; i++)
		array[i] = few[i];
	mapped = vmap(array, 3, VM_MAP | VM_MAP_PUT_PAGES, PAGE_KERNEL);
	vfree(mapped);
	CHECK(host_frames_used() == 0);

	/* kvfree() knows such a mapping, too */
	array = kmalloc_objs(*array, 1);
	array[0] = alloc_page(GFP_KERNEL);
	mapped = vmap(array, 1, VM_MAP | VM_MAP_PUT_PAGES, PAGE_KERNEL);
	CHECK(is_vmalloc_addr(mapped) && is_vmalloc_addr(mapped + 100));
	kvfree(mapped);
	CHECK(host_frames_used() == 0);

	/*	A page can have two mappings of one special type. A third type for it is
		refused in R5's kernel, and the first two stay as they are. The refusal
		writes "no mapping" with "busy" in the log once; that belongs here. */
	few[0] = alloc_page(GFP_KERNEL);
	mapped = vmap(few, 1, VM_MAP, pgprot_writecombine(PAGE_KERNEL));
	again = vmap(few, 1, VM_MAP, pgprot_writecombine(PAGE_KERNEL));
	refused = vmap(few, 1, VM_MAP, pgprot_noncached(PAGE_KERNEL));
	CHECK(mapped != NULL && again != NULL);
	if (refused != NULL)
		vunmap(refused);
	WRITE_ONCE(mapped[5], 'z');
	CHECK(READ_ONCE(again[5]) == 'z');
	vunmap(mapped);
	WRITE_ONCE(again[6], 'q');
	vunmap(again);
	CHECK(((char*)page_address(few[0]))[5] == 'z'
		&& ((char*)page_address(few[0]))[6] == 'q');
	mapped = vmap(few, 1, VM_MAP, pgprot_noncached(PAGE_KERNEL));
	CHECK(mapped != NULL && READ_ONCE(mapped[5]) == 'z');
	vunmap(mapped);
	__free_page(few[0]);

	run = alloc_page(GFP_KERNEL | __GFP_DMA32);
	CHECK((run != NULL) == host_has_low_memory());
	if (run != NULL) {
		CHECK(page_to_phys(run) + PAGE_SIZE <= 1ull << 32);
		__free_page(run);
	}
	CHECK(get_order(1) == 0 && get_order(PAGE_SIZE) == 0
		&& get_order(PAGE_SIZE + 1) == 1 && get_order(3 * PAGE_SIZE) == 2
		&& get_order(4 * PAGE_SIZE) == 2 && get_order(4 * PAGE_SIZE + 1) == 3);

	/* wrong use is said and does no harm */
	other = alloc_pages(GFP_KERNEL, 1);
	host_expect_warnings(2);
	__free_pages(other, 0);
	__free_pages(other + 1, 0);
	host_expect_warnings(0);
	CHECK(host_frames_used() == 2);
	__free_pages(other, 1);
	/* it says so once, not in each round */
	host_expect_warnings(told ? 0 : 1);
	told = true;
	CHECK(pfn_to_page(1ul << 40) == NULL);
	host_expect_warnings(0);
}


/* a driver that keeps pages it can miss */
static LIST_HEAD(sKept);
static DEFINE_MUTEX(sKeptLock);
static unsigned long sKeptCount;
static int sNested;


static unsigned long
count_kept(struct shrinker* shrinker, struct shrink_control* control)
{
	unsigned long count = READ_ONCE(sKeptCount);
	return count != 0 ? count : SHRINK_EMPTY;
}


static unsigned long
scan_kept(struct shrinker* shrinker, struct shrink_control* control)
{
	unsigned long freed = 0;
	struct page* page;

	/* an allocation in here fails instead of coming back here */
	CHECK(sNested == 0);
	if (sNested++ == 0 && host_frames_used() >= 100)
		CHECK(alloc_page(GFP_KERNEL) == NULL);
	sNested--;
	CHECK(control->nr_to_scan <= 16);
	if (!mutex_trylock(&sKeptLock))
		return SHRINK_STOP;
	while (freed < control->nr_to_scan && !list_empty(&sKept)) {
		page = list_first_entry(&sKept, struct page, lru);
		list_del(&page->lru);
		__free_page(page);
		freed++;
	}
	WRITE_ONCE(sKeptCount, sKeptCount - freed);
	mutex_unlock(&sKeptLock);
	return freed;
}


static void
test_shrinking(void)
{
	struct shrinker* shrinker = shrinker_alloc(0, "test %d", 1);
	struct page* page;
	void* memory;
	int i;

	shrinker->count_objects = count_kept;
	shrinker->scan_objects = scan_kept;
	shrinker->batch = 16;
	shrinker_register(shrinker);
	for (i = 0; i < 100; i++) {
		page = alloc_page(GFP_KERNEL);
		list_add(&page->lru, &sKept);
		sKeptCount++;
	}
	host_allow_frames(100);
	CHECK(alloc_page(GFP_NOWAIT) == NULL && sKeptCount == 100);
	CHECK(alloc_page(GFP_KERNEL | __GFP_NORETRY) == NULL && sKeptCount == 100);
	/* who holds the lock of the shrinker gets no page, but no deadlock */
	mutex_lock(&sKeptLock);
	CHECK(alloc_page(GFP_KERNEL) == NULL && sKeptCount == 100);
	mutex_unlock(&sKeptLock);
	page = alloc_page(GFP_KERNEL);
	CHECK(page != NULL && sKeptCount == 0);
	__free_page(page);

	/* nothing to give back, but others do */
	host_allow_frames(host_frames_used());
	host_frames_come();
	CHECK(alloc_page(GFP_NOWAIT) == NULL);
	CHECK(alloc_page(GFP_KERNEL | __GFP_NORETRY) == NULL);
	page = alloc_page(GFP_KERNEL);
	CHECK(page != NULL);
	if (page != NULL)
		__free_page(page);

	/* who is being killed does not wait for them */
	{
		unsigned long start = jiffies;

		host_allow_frames(host_frames_used());
		host_kill(true);
		CHECK(lx_haiku_pages_wait(totalram_pages() - 1) == 0);
		CHECK(alloc_page(GFP_KERNEL) == NULL);
		host_kill(false);
		CHECK(jiffies - start < HZ);
	}
	host_allow_frames(~0ul);

	/* small memory asks the drivers as well, unless its caller cannot wait */
	page = alloc_page(GFP_KERNEL);
	list_add(&page->lru, &sKept);
	sKeptCount++;
	host_refuse_memory(1000000);
	CHECK(kmalloc(100, GFP_NOWAIT) == NULL && sKeptCount == 1);
	CHECK(__vmalloc(100, GFP_ATOMIC) == NULL && sKeptCount == 1);
	CHECK(kmalloc(100, GFP_KERNEL | __GFP_NORETRY) == NULL && sKeptCount == 0);
	memory = kmalloc(100, GFP_KERNEL);
	CHECK(memory != NULL);
	kfree(memory);
	memory = vmalloc(100);
	CHECK(memory != NULL && is_vmalloc_addr(memory));
	vfree(memory);
	host_refuse_memory(4);
	memory = kmalloc(100, GFP_NOWAIT | __GFP_NOFAIL);
	CHECK(memory != NULL);
	kfree(memory);
	host_refuse_memory(0);

	for (i = 0; i < 64; i++) {
		page = alloc_page(GFP_KERNEL);
		mutex_lock(&sKeptLock);
		list_add(&page->lru, &sKept);
		sKeptCount++;
		mutex_unlock(&sKeptLock);
	}
	/* a little when Haiku notes it, all of it when it is critical */
	host_low_memory(1);
	flush_workqueue(system_wq);
	CHECK(READ_ONCE(sKeptCount) == 48);
	host_low_memory(3);
	flush_workqueue(system_wq);
	CHECK(READ_ONCE(sKeptCount) == 0);
	shrinker_free(shrinker);
}


/* a driver that needs its table to give memory back */
static DEFINE_XARRAY_ALLOC(sTable);
static int sAsked;
static unsigned long sFill;


static unsigned long
count_table(struct shrinker* shrinker, struct shrink_control* control)
{
	return 1;
}


static unsigned long
scan_table(struct shrinker* shrinker, struct shrink_control* control)
{
	sAsked++;
	if (HOLDS(spin_trylock(&sTable.xa_lock)))
		spin_unlock(&sTable.xa_lock);
	/* another thread makes the same levels meanwhile */
	if (sFill != 0) {
		host_refuse_memory(0);
		CHECK(xa_store(&sTable, sFill, &sAsked, GFP_NOWAIT) == NULL);
		sFill = 0;
	}
	return SHRINK_STOP;
}


/*	Without memory a table asks the drivers for some, and not with its lock. Who
	cannot wait hears it, and the table is as it was. */
static void
test_table_without_memory(void)
{
	struct shrinker* shrinker = shrinker_alloc(0, "table");
	const unsigned long kFar = 1ul << 40;
	struct ida ida = IDA_INIT(ida);
	u32 next = 1u << 20;
	u32 id;

	shrinker->count_objects = count_table;
	shrinker->scan_objects = scan_table;
	shrinker_register(shrinker);
	host_refuse_memory(1000000);
	CHECK(xa_err(xa_store(&sTable, kFar, &ida, GFP_NOWAIT)) == -ENOMEM);
	CHECK(xa_empty(&sTable) && sAsked == 0);

	CHECK(xa_store(&sTable, 5, &ida, GFP_KERNEL) == NULL && sAsked == 1);
	CHECK(xa_insert(&sTable, kFar, &ida, GFP_NOWAIT) == -ENOMEM);
	CHECK(xa_load(&sTable, kFar) == NULL && xa_load(&sTable, 5) == &ida);
	/* six levels above the first, and six below the highest */
	CHECK(xa_insert(&sTable, kFar, &ida, GFP_KERNEL) == 0 && sAsked >= 13);
	CHECK(xa_load(&sTable, kFar) == &ida && xa_load(&sTable, 5) == &ida);
	sAsked = 0;
	CHECK(xa_cmpxchg(&sTable, kFar + 64, NULL, &ida, GFP_KERNEL) == NULL);
	CHECK(sAsked == 1 && xa_load(&sTable, kFar + 64) == &ida);
	/* there is room, so this asks for nothing */
	CHECK(xa_alloc(&sTable, &id, &ida, xa_limit_32b, GFP_NOWAIT) == 0);
	CHECK(id == 0 && sAsked == 1);
	CHECK(xa_alloc(&sTable, &id, &ida, XA_LIMIT(4096, 5000), GFP_KERNEL) == 0);
	CHECK(id == 4096 && sAsked > 1);
	sAsked = 0;
	CHECK(xa_alloc_cyclic(&sTable, &id, &ida, xa_limit_32b, &next, GFP_KERNEL)
		== 0);
	CHECK(id == 1u << 20 && next == id + 1 && sAsked > 0);
	/* this one gives the lock back meanwhile, as Linux says */
	xa_lock(&sTable);
	CHECK(__xa_insert(&sTable, 2ul << 40, &ida, GFP_KERNEL) == 0);
	xa_unlock(&sTable);
	CHECK(ida_alloc(&ida, GFP_KERNEL) == 0);
	ida_destroy(&ida);
	/* what it asked for and does not need any more goes back */
	sFill = (3ul << 40) + 1;
	CHECK(xa_store(&sTable, 3ul << 40, &ida, GFP_KERNEL) == NULL && sFill == 0);
	CHECK(xa_load(&sTable, 3ul << 40) == &ida
		&& xa_load(&sTable, (3ul << 40) + 1) == &sAsked);
	host_refuse_memory(0);
	xa_destroy(&sTable);
	shrinker_free(shrinker);
	sAsked = 0;
}


#ifndef TEST_IN_KERNEL
/*	The table of pages needs memory for its own part about a page. */
static void
test_page_table_without_memory(void)
{
	static bool sDone;
	struct page* runs[4];
	int count = 0;

	/* each part gets its memory once */
	if (sDone)
		return;
	sDone = true;
	host_refuse_backing(1000000);
	while (count < 4) {
		runs[count] = alloc_pages(GFP_NOWAIT, MAX_PAGE_ORDER);
		if (runs[count] == NULL)
			break;
		count++;
	}
	if (HOLDS(count < 4)) {
		CHECK(host_frames_used() == (unsigned long)count << MAX_PAGE_ORDER);
		host_refuse_backing(2);
		runs[count] = alloc_pages(GFP_KERNEL, MAX_PAGE_ORDER);
		CHECK(runs[count] != NULL && host_refuse_backing(0) == 0);
		__free_pages(runs[count], MAX_PAGE_ORDER);
	}
	host_refuse_backing(0);
	while (count > 0)
		__free_pages(runs[--count], MAX_PAGE_ORDER);
}
#endif


void
test_memory(void)
{
	test_small();
	test_pages();
	test_shrinking();
	test_table_without_memory();
#ifndef TEST_IN_KERNEL
	test_page_table_without_memory();
#endif
	CHECK(host_frames_used() == 0);
}


/* #pragma mark - scatter lists */


void
test_scatterlist(void)
{
	struct page* run = alloc_pages(GFP_KERNEL, 3);
	struct page* pages[8];
	struct sg_table table;
	struct sg_page_iter page_at;
	struct sg_dma_page_iter dma_at;
	struct scatterlist* sg;
	unsigned int i, count;

	/* longer than one chunk, so with chain entries in between */
	CHECK(sg_alloc_table(&table, 1000, GFP_KERNEL) == 0);
	CHECK(table.nents == 1000 && sg_nents(table.sgl) == 1000);
	for_each_sgtable_sg(&table, sg, i) {
		sg_set_page(sg, run + i % 8, PAGE_SIZE, 0);
		CHECK(sg_page(sg) == run + i % 8 && sg_is_last(sg) == (i == 999) * 2ul);
	}
	sg_free_table(&table);
	CHECK(table.sgl == NULL);

	/* 0 1 2 | 5 | 3 4 | 6 7: neighbours in RAM are one entry */
	for (i = 0; i < 8; i++)
		pages[i] = run + (const int[]){ 0, 1, 2, 5, 3, 4, 6, 7 }[i];
	CHECK(sg_alloc_table_from_pages(&table, pages, 8, 100,
		8 * PAGE_SIZE - 100 - 50, GFP_KERNEL) == 0);
	CHECK(table.nents == 4);
	CHECK(table.sgl->offset == 100 && table.sgl->length == 3 * PAGE_SIZE - 100);
	count = 0;
	for_each_sgtable_sg(&table, sg, i) {
		count += sg->length;
		/* a device may see longer entries than there are in RAM */
		sg_dma_address(sg) = 0x10000000ull + ((u64)i << 20);
		sg_dma_len(sg) = sg->length;
	}
	CHECK(count == 8 * PAGE_SIZE - 150);
	count = 0;
	for_each_sgtable_page(&table, &page_at, 0)
		CHECK(sg_page_iter_page(&page_at) == pages[count++]);
	CHECK(count == 8);
	count = 0;
	for_each_sgtable_page(&table, &page_at, 5)
		CHECK(sg_page_iter_page(&page_at) == pages[5 + count++]);
	CHECK(count == 3);
	count = 0;
	for_each_sgtable_dma_page(&table, &dma_at, 4) {
		if (count++ == 0) {
			CHECK(sg_page_iter_dma_address(&dma_at) == 0x10200000ull);
		}
	}
	CHECK(count == 4);
	/* an IOMMU made two entries of the four */
	table.nents = 2;
	count = 0;
	for_each_sgtable_dma_page(&table, &dma_at, 0)
		count++;
	CHECK(count == 4);
	sg_free_table(&table);

	CHECK(sg_alloc_table_from_pages_segment(&table, pages, 8, 0,
		8 * PAGE_SIZE, PAGE_SIZE, GFP_KERNEL) == 0);
	CHECK(table.nents == 8);
	sg_free_table(&table);
	__free_pages(run, 3);
}


/* #pragma mark - trees */

#define RANGES	512

struct range {
	struct rb_node node;
	u64 start;
	u64 last;
	u64 above;
	bool used;
};

#define START(range)	((range)->start)
#define LAST(range)	((range)->last)
INTERVAL_TREE_DEFINE(struct range, node, u64, above, START, LAST, static, range)


/* the black nodes on a way down; checks every rule of the tree */
static int
check_range(struct rb_node* at, struct rb_node* parent, int* _count)
{
	struct range* range;
	bool black;
	u64 above;
	int left, right;

	if (at == NULL)
		return 0;
	range = rb_entry(at, struct range, node);
	black = (at->lx_parent & 1) != 0;
	above = range->last;
	CHECK(rb_parent(at) == parent && range->used);
	CHECK(black || (parent != NULL && (parent->lx_parent & 1) != 0));
	left = check_range(at->rb_left, at, _count);
	right = check_range(at->rb_right, at, _count);
	CHECK(left == right);
	if (at->rb_left != NULL)
		above = max(above, rb_entry(at->rb_left, struct range, node)->above);
	if (at->rb_right != NULL)
		above = max(above, rb_entry(at->rb_right, struct range, node)->above);
	CHECK(range->above == above);
	(*_count)++;
	return left + black;
}


void
test_tree(void)
{
	struct range* ranges = kcalloc(RANGES, sizeof(*ranges), GFP_KERNEL);
	struct rb_root_cached root = RB_ROOT_CACHED;
	DEFINE_HASHTABLE(table, 4);
	struct hlist_node nodes[40];
	struct hlist_node* node;
	struct llist_node links[3];
	LLIST_HEAD(links_head);
	struct range* range;
	struct range* after;
	struct rb_node* at;
	int step, i, used = 0, count;
	u64 before;

	for (step = 0; step < 20000; step++) {
		u64 start, last;
		/* fills, then empties, and so on */
		bool filling = step / 1500 % 2 == 0;

		range = &ranges[random_below(RANGES)];
		if (!range->used && (filling || random_below(4) == 0)) {
			range->start = random_below(10000);
			range->last = range->start + random_below(300);
			range->used = true;
			used++;
			range_insert(range, &root);
		} else if (range->used && (!filling || random_below(4) == 0)) {
			range_remove(range, &root);
			range->used = false;
			used--;
		}
		if (step % 16 != 0)
			continue;
		count = 0;
		check_range(root.rb_root.rb_node, NULL, &count);
		CHECK(count == used);
		CHECK(rb_first_cached(&root) == rb_first(&root.rb_root));

		/* the same ranges as looking at every one of them */
		start = random_below(10000);
		last = start + random_below(500);
		count = 0;
		before = 0;
		for (range = range_iter_first(&root, start, last); range != NULL;
				range = range_iter_next(range, start, last)) {
			CHECK(range->start <= last && range->last >= start);
			CHECK(range->start >= before);
			before = range->start;
			count++;
		}
		for (i = 0; i < RANGES; i++) {
			count -= ranges[i].used && ranges[i].start <= last
				&& ranges[i].last >= start;
		}
		CHECK(count == 0);
	}

	/* forward, backward, and children first */
	CHECK(used > 0);
	count = 0;
	for (at = rb_first(&root.rb_root); at != NULL; at = rb_next(at))
		count++;
	for (at = rb_last(&root.rb_root); at != NULL; at = rb_prev(at))
		count--;
	CHECK(count == 0);
	at = rb_first(&root.rb_root);
	after = kzalloc_obj(*after);
	*after = *rb_entry(at, struct range, node);
	rb_replace_node(at, &after->node, &root.rb_root);
	CHECK(rb_first(&root.rb_root) == &after->node
		&& rb_prev(rb_next(&after->node)) == &after->node);
	rb_replace_node(&after->node, at, &root.rb_root);
	kfree(after);
	rbtree_postorder_for_each_entry_safe(range, after, &root.rb_root, node) {
		CHECK(range->used);
		memset(range, 0xcc, sizeof(*range));
		range->used = false;
		used--;
	}
	CHECK(used == 0);
	kfree(ranges);

	for (i = 0; i < 40; i++)
		hash_add(table, &nodes[i], i);
	hash_del(&nodes[7]);
	hash_del(&nodes[7]);
	count = 0;
	for (i = 0; i < 16; i++) {
		for (node = table[i].first; node != NULL; node = node->next)
			count++;
	}
	CHECK(count == 39 && hlist_unhashed(&nodes[7]));

	CHECK(llist_add(&links[0], &links_head));
	CHECK(!llist_add(&links[1], &links_head));
	CHECK(llist_del_all(&links_head) == &links[1] && llist_empty(&links_head));
	CHECK(links[1].next == &links[0] && links[0].next == NULL);
}


/* #pragma mark - tables */

#define PLACES	3000

/* close together, and some far away, so that the tree gets every height */
static unsigned long
index_of(int place)
{
	if (place < PLACES - 100)
		return place;
	return ~0ul >> ((place - (PLACES - 100)) % 50) & ~(place & 1ul);
}


static int
model_find(void** model, unsigned long from, unsigned long max, u8* marks,
	int mark)
{
	int best = -1;
	int i;

	for (i = 0; i < PLACES; i++) {
		unsigned long index = index_of(i);
		if (model[i] != NULL && index >= from && index <= max
				&& (mark < 0 || (marks[i] & (1 << mark)) != 0)
				&& (best < 0 || index < index_of(best))) {
			best = i;
		}
	}
	return best;
}


static void
test_random_steps(void)
{
	void** model = kcalloc(PLACES, sizeof(void*), GFP_KERNEL);
	u8* marks = kzalloc(PLACES, GFP_KERNEL);
	DEFINE_XARRAY(xa);
	unsigned long index;
	void* entry;
	int step, i, count;

	/* far places can be the same number: use the first one only */
	for (i = PLACES - 100; i < PLACES; i++) {
		for (count = 0; count < i && index_of(count) != index_of(i); count++)
			;
		marks[i] = count < i ? 0x80 : 0;
	}
	for (step = 0; step < 60000; step++) {
		bool filling = step / 10000 % 2 == 0;
		int place = random_below(8) == 0
			? PLACES - 1 - (int)random_below(100) : (int)random_below(PLACES);

		if (marks[place] == 0x80)
			continue;
		index = index_of(place);
		entry = xa_mk_value(step);
		switch (random_below(8)) {
			case 0:
			case 1:
			case 2:
				if (!filling)
					entry = NULL;
				/* and on */
			case 3:
				CHECK(xa_store(&xa, index, entry, GFP_KERNEL) == model[place]);
				model[place] = entry;
				if (entry == NULL)
					marks[place] = 0;
				break;
			case 4:
				CHECK(xa_insert(&xa, index, entry, GFP_KERNEL)
					== (model[place] != NULL ? -EBUSY : 0));
				if (model[place] == NULL)
					model[place] = entry;
				break;
			case 5:
				i = random_below(XA_MARKS);
				CHECK(xa_get_mark(&xa, index, i)
					== ((marks[place] & (1 << i)) != 0));
				if (random_below(2) == 0) {
					xa_set_mark(&xa, index, i);
					if (model[place] != NULL)
						marks[place] |= 1 << i;
				} else {
					xa_clear_mark(&xa, index, i);
					marks[place] &= ~(1 << i);
				}
				break;
			case 6:
				CHECK(xa_load(&xa, index) == model[place]);
				CHECK(xa_cmpxchg(&xa, index, model[place], NULL, 0)
					== model[place]);
				model[place] = NULL;
				marks[place] = 0;
				break;
			default:
				if (step % 8 != 0)
					break;
				i = (int)random_below(XA_MARKS + 1) - 1;
				count = model_find(model, index, ULONG_MAX, marks, i);
				entry = xa_find(&xa, &index, ULONG_MAX,
					i < 0 ? XA_PRESENT : (xa_mark_t)i);
				CHECK(entry == (count < 0 ? NULL : model[count]));
				CHECK(entry == NULL || index == index_of(count));
		}
	}
	count = 0;
	xa_for_each(&xa, index, entry)
		count++;
	for (i = 0; i < PLACES; i++)
		count -= model[i] != NULL;
	CHECK(count == 0 && !xa_empty(&xa));
	/* empty again by itself, and by xa_destroy() */
	for (i = 0; i < PLACES; i += 2) {
		if (marks[i] != 0x80)
			xa_erase(&xa, index_of(i));
	}
	xa_destroy(&xa);
	CHECK(xa_empty(&xa));
	xa_store(&xa, 1ul << 40, &xa, GFP_KERNEL);
	xa_erase(&xa, 1ul << 40);
	CHECK(xa_empty(&xa));
	kfree(marks);
	kfree(model);
}


static int
add_ids(int id, void* pointer, void* data)
{
	*(int*)data += id;
	return 0;
}


static void
test_numbers(void)
{
	DEFINE_XARRAY_ALLOC1(from_one);
	DEFINE_XARRAY_ALLOC(cyclic);
	DEFINE_IDA(ida);
	struct idr idr;
	struct radix_tree_root radix;
	struct radix_tree_iter at;
	void** slot;
	void* entry;
	u32 id, next = 0;
	int i, sum = 0;

	/* the lowest one that is free, also after 64 and 4096 */
	for (i = 1; i <= 5000; i++)
		CHECK(xa_alloc(&from_one, &id, &ida, xa_limit_32b, GFP_KERNEL) == 0
			&& id == i);
	xa_erase(&from_one, 4097);
	xa_erase(&from_one, 130);
	CHECK(xa_alloc(&from_one, &id, NULL, xa_limit_32b, GFP_KERNEL) == 0
		&& id == 130);
	/* taken, but nothing is there */
	CHECK(xa_load(&from_one, 130) == NULL);
	CHECK(xa_insert(&from_one, 130, &ida, GFP_KERNEL) == -EBUSY);
	CHECK(xa_alloc(&from_one, &id, &ida, XA_LIMIT(1, 5000), GFP_KERNEL) == 0
		&& id == 4097);
	CHECK(xa_alloc(&from_one, &id, &ida, XA_LIMIT(1, 5000), GFP_KERNEL)
		== -EBUSY);
	CHECK(xa_store(&from_one, 9, NULL, GFP_KERNEL) == &ida);
	CHECK(xa_alloc(&from_one, &id, &ida, XA_LIMIT(1, 5000), GFP_KERNEL)
		== -EBUSY);
	xa_release(&from_one, 9);
	CHECK(xa_alloc(&from_one, &id, &ida, XA_LIMIT(1, 5000), GFP_KERNEL) == 0
		&& id == 9);
	xa_destroy(&from_one);

	for (i = 0; i < 10; i++) {
		CHECK(xa_alloc_cyclic(&cyclic, &id, &ida, XA_LIMIT(0, 3), &next,
			GFP_KERNEL) == (i == 4 || i == 8) && id == i % 4);
		xa_erase(&cyclic, id);
	}
	next = UINT_MAX;
	CHECK(xa_alloc_cyclic(&cyclic, &id, &ida, xa_limit_32b, &next, GFP_KERNEL)
		== 0 && id == UINT_MAX && next == 0);
	xa_destroy(&cyclic);

	idr_init_base(&idr, 1);
	CHECK(idr_alloc(&idr, &ida, 0, 0, GFP_KERNEL) == 1);
	CHECK(idr_alloc(&idr, &idr, 7, 8, GFP_KERNEL) == 7);
	CHECK(idr_alloc(&idr, &idr, 7, 8, GFP_KERNEL) == -ENOSPC);
	CHECK(idr_alloc(&idr, NULL, 0, 0, GFP_KERNEL) == 2);
	CHECK(idr_find(&idr, 0) == NULL && idr_find(&idr, 2) == NULL
		&& idr_find(&idr, 7) == &idr);
	CHECK(idr_replace(&idr, &idr, 2) == NULL && idr_find(&idr, 2) == &idr);
	CHECK(PTR_ERR(idr_replace(&idr, &idr, 3)) == -ENOENT);
	idr_for_each(&idr, add_ids, &sum);
	CHECK(sum == 10);
	idr_for_each_entry(&idr, entry, i)
		CHECK(idr_remove(&idr, i) == entry);
	CHECK(idr_is_empty(&idr));
	CHECK(idr_alloc_cyclic(&idr, &ida, 1, 3, GFP_KERNEL) == 1);
	idr_remove(&idr, 1);
	CHECK(idr_alloc_cyclic(&idr, &ida, 1, 3, GFP_KERNEL) == 2);
	CHECK(idr_alloc_cyclic(&idr, &ida, 1, 3, GFP_KERNEL) == 1);
	idr_destroy(&idr);

	for (i = 0; i < 100; i++)
		CHECK(ida_alloc(&ida, GFP_KERNEL) == i);
	ida_free(&ida, 63);
	CHECK(ida_alloc_range(&ida, 60, 200, GFP_KERNEL) == 63);
	CHECK(ida_alloc_max(&ida, 99, GFP_KERNEL) == -ENOSPC);
	ida_destroy(&ida);

	INIT_RADIX_TREE(&radix, GFP_KERNEL);
	for (i = 0; i < 300; i += 3)
		CHECK(radix_tree_insert(&radix, i, &ida) == 0);
	CHECK(radix_tree_insert(&radix, 3, &ida) == -EEXIST);
	i = 0;
	rcu_read_lock();
	radix_tree_for_each_slot(slot, &radix, &at, 0) {
		CHECK(at.index == i && radix_tree_deref_slot(slot) == &ida);
		radix_tree_iter_delete(&radix, &at, slot);
		i += 3;
	}
	rcu_read_unlock();
	CHECK(i == 300 && radix_tree_empty(&radix));
}


void
test_xarray(void)
{
	test_random_steps();
	test_numbers();
}


/*	Readers look things up while a writer lets the tree grow and shrink. What
	they find must be alive and at its own place. */

struct thing {
	unsigned long index;
	struct rcu_head rcu;
};

struct reader {
	struct task_struct* task;
	struct completion started;
	/* seen by both ways to look something up */
	unsigned long loaded;
	unsigned long found;
	/* of these, what was not at its own place, and the last such place */
	unsigned long wrong;
	unsigned long wrong_index;
};

static DEFINE_XARRAY(sThings);
static int sWriterDone;


static void
look_at(struct reader* reader, unsigned long* count, struct thing* thing,
	unsigned long index)
{
	if (thing == NULL)
		return;
	WRITE_ONCE(*count, *count + 1);
	if (READ_ONCE(thing->index) != index) {
		reader->wrong++;
		reader->wrong_index = index;
	}
}


static int
read_things(void* _reader)
{
	struct reader* reader = _reader;
	unsigned long random = (unsigned long)reader;

	complete(&reader->started);
	while (!READ_ONCE(sWriterDone)) {
		unsigned long index;
		struct thing* thing;

		random = random * 6364136223846793005ul + 1442695040888963407ul;
		index = (random >> 33) % 5000;
		rcu_read_lock();
		look_at(reader, &reader->loaded, xa_load(&sThings, index), index);
		thing = xa_find(&sThings, &index, ULONG_MAX, XA_PRESENT);
		look_at(reader, &reader->found, thing, index);
		rcu_read_unlock();
	}
	return 0;
}


/* whether each of them has found enough while the table changed */
static bool
have_read(struct reader readers[4], const unsigned long before[4])
{
	int i;

	for (i = 0; i < 4; i++) {
		if (READ_ONCE(readers[i].loaded) < before[i] + 1000)
			return false;
	}
	return true;
}


void
test_xarray_readers(void)
{
	struct reader readers[4] = { };
	unsigned long before[4];
	unsigned long index;
	struct thing* thing;
	ktime_t end;
	int i, step;

	sWriterDone = 0;
	for (index = 0; index < 5000; index += 2) {
		thing = kzalloc_obj(*thing);
		thing->index = index;
		xa_store(&sThings, index, thing, GFP_KERNEL);
	}
	for (i = 0; i < 4; i++) {
		init_completion(&readers[i].started);
		readers[i].task = kthread_run(read_things, &readers[i], "reader");
		BUG_ON(IS_ERR(readers[i].task));
	}
	/* a thread that is stopped before it began never runs */
	for (i = 0; i < 4; i++) {
		wait_for_completion(&readers[i].started);
		before[i] = READ_ONCE(readers[i].loaded);
	}
	/*	How many steps that takes is up to the scheduler: a reader can wait for a
		processor while all of the first 30000 are done. */
	end = ktime_add_ms(ktime_get(), 10000);
	for (step = 0; step < 30000 || (!have_read(readers, before)
			&& ktime_before(ktime_get(), end)); step++) {
		index = step % 100 == 0 ? 1ul << (13 + step / 100 % 50)
			: random_below(5000);
		thing = xa_erase(&sThings, index);
		if (thing != NULL)
			kfree_rcu(thing, rcu);
		else {
			thing = kzalloc_obj(*thing);
			thing->index = index;
			xa_store(&sThings, index, thing, GFP_KERNEL);
		}
	}
	CHECK(have_read(readers, before));
	WRITE_ONCE(sWriterDone, 1);
	for (i = 0; i < 4; i++) {
		CHECK(kthread_stop(readers[i].task) == 0);
		pr_info("reader %d: %lu loaded, %lu before the writer, %lu found, "
			"%lu wrong, the last at %lu; %d steps\n", i, readers[i].loaded,
			before[i], readers[i].found, readers[i].wrong,
			readers[i].wrong_index, step);
		CHECK(readers[i].wrong == 0);
		CHECK(readers[i].loaded > 0 && readers[i].found > 0);
	}
	xa_for_each(&sThings, index, thing) {
		xa_erase(&sThings, index);
		kfree_rcu(thing, rcu);
	}
	CHECK(xa_empty(&sThings));
}
