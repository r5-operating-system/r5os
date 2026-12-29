/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The memory of r5_memory.h, on lx/haiku.h and r5_layer_haiku.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>


/* #pragma mark - small memory */

/*	In front of every block: where Haiku's block starts, and the size. An object
	of a cache has no base but its cache. */
struct block {
	void* base;
	union {
		size_t size;
		struct kmem_cache* cache;
	};
};


static bool shrink(gfp_t flags, int shift);


/*	First without waiting. If there is none, the drivers give some back, and only
	then this waits for others. What the caller forbids is left out. */
static void*
get_memory(size_t size, gfp_t flags, void* (*get)(unsigned long size, int wait))
{
	bool last = (flags & __GFP_NOFAIL) != 0;
	void* memory;

	if ((flags & __GFP_R5_WAIT) != 0)
		return get(size, 1);
	memory = get(size, 0);
	if (memory != NULL)
		return memory;
	if (gfpflags_allow_blocking(flags)) {
		/* nobody waits for memory while giving some back */
		bool wait = (current->flags & PF_MEMALLOC) == 0
			&& (flags & __GFP_NORETRY) == 0;

		shrink(flags, 0);
		memory = get(size, wait);
	}
	while (memory == NULL && last) {
		msleep(1);
		memory = get(size, 0);
	}
	return memory;
}


void*
kmalloc(size_t size, gfp_t flags)
{
	struct block* block;
	size_t align = 16;
	char* base;

	if (size == 0)
		return ZERO_SIZE_PTR;
	/* also what size_mul() gives for a product that does not fit */
	if (size > LONG_MAX - 2 * PAGE_SIZE)
		return NULL;
	/* Linux promises this */
	if (size > align && size <= PAGE_SIZE && is_power_of_2(size))
		align = size;
	base = get_memory(size + sizeof(*block) + align, flags, lx_haiku_malloc);
	if (base == NULL)
		return NULL;
	block = (struct block*)ALIGN((unsigned long)base + sizeof(*block), align) - 1;
	block->base = base;
	block->size = size;
	if ((flags & __GFP_ZERO) != 0)
		memset(block + 1, 0, size);
	return block + 1;
}


void
kfree(const void* pointer)
{
	const struct block* block;

	if (ZERO_OR_NULL_PTR(pointer) || IS_ERR(pointer))
		return;
	block = (const struct block*)pointer - 1;
	/* Linux takes the objects of a cache here too */
	if (block->base == NULL)
		kmem_cache_free(block->cache, (void*)pointer);
	else
		lx_haiku_free(block->base);
}


size_t
ksize(const void* pointer)
{
	const struct block* block;

	if (ZERO_OR_NULL_PTR(pointer))
		return 0;
	block = (const struct block*)pointer - 1;
	return block->base == NULL ? block->cache->size : block->size;
}


void*
krealloc(const void* pointer, size_t size, gfp_t flags)
{
	size_t old = ksize(pointer);
	void* result;

	if (size == 0) {
		kfree(pointer);
		return ZERO_SIZE_PTR;
	}
	result = kmalloc(size, flags & ~__GFP_ZERO);
	if (result == NULL)
		return NULL;
	if (old != 0)
		memcpy(result, pointer, min(old, size));
	if ((flags & __GFP_ZERO) != 0 && size > old)
		memset((char*)result + old, 0, size - old);
	kfree(pointer);
	return result;
}


void*
__vmalloc(size_t size, gfp_t flags)
{
	if (size == 0 || size > LONG_MAX)
		return NULL;
	/* it is always cleared */
	return get_memory(size, flags, lx_haiku_area_alloc);
}


bool
is_vmalloc_addr(const void* pointer)
{
	return lx_haiku_is_area_alloc(pointer) != 0;
}


void
kvfree(const void* pointer)
{
	/* a block of kmalloc() can start at a page, too */
	if (PAGE_ALIGNED(pointer) && is_vmalloc_addr(pointer))
		vfree(pointer);
	else
		kfree(pointer);
}


void*
kmemdup(const void* from, size_t size, gfp_t flags)
{
	void* to = kmalloc(size, flags);

	if (to != NULL)
		memcpy(to, from, size);
	return to;
}


struct mempool {
	spinlock_t lock;
	int free;
	int count;
	void* blocks[];
};


mempool_t*
mempool_create_kmalloc_pool(int count, size_t size)
{
	mempool_t* pool = kzalloc(struct_size(pool, blocks, count), GFP_KERNEL);

	if (pool == NULL)
		return NULL;
	spin_lock_init(&pool->lock);
	pool->count = count;
	for (; pool->free < count; pool->free++) {
		pool->blocks[pool->free] = kmalloc(size, GFP_KERNEL);
		if (pool->blocks[pool->free] == NULL) {
			mempool_destroy(pool);
			return NULL;
		}
	}
	return pool;
}


void
mempool_destroy(mempool_t* pool)
{
	if (pool == NULL)
		return;
	while (pool->free > 0)
		kfree(pool->blocks[--pool->free]);
	kfree(pool);
}


void*
mempool_alloc_preallocated(mempool_t* pool)
{
	void* block = NULL;
	unsigned long flags;

	spin_lock_irqsave(&pool->lock, flags);
	if (pool->free > 0)
		block = pool->blocks[--pool->free];
	spin_unlock_irqrestore(&pool->lock, flags);
	return block;
}


void
mempool_free(void* block, mempool_t* pool)
{
	unsigned long flags;

	if (block == NULL)
		return;
	spin_lock_irqsave(&pool->lock, flags);
	if (!WARN_ON_ONCE(pool->free == pool->count))
		pool->blocks[pool->free++] = block;
	spin_unlock_irqrestore(&pool->lock, flags);
}


struct kmem_cache*
kmem_cache_create(const char* name, unsigned int size, unsigned int align,
	unsigned int flags, void (*construct)(void*))
{
	struct kmem_cache* cache = kzalloc(sizeof(struct kmem_cache), GFP_KERNEL);

	if (cache == NULL)
		return NULL;
	if ((flags & SLAB_HWCACHE_ALIGN) != 0)
		align = max(align, 64u);
	/* struct block goes before the object */
	cache->align = max_t(size_t, align, sizeof(struct block));
	/* struct cache_tail goes behind the object */
	cache->size = ALIGN(size, sizeof(void*));
	cache->flags = flags;
	cache->construct = construct;
	return cache;
}


void
kmem_cache_destroy(struct kmem_cache* cache)
{
	if (cache == NULL)
		return;
	/* objects on their way through call_rcu() come back first */
	if ((cache->flags & SLAB_TYPESAFE_BY_RCU) != 0)
		rcu_barrier();
	WARN_ON(__atomic_load_n(&cache->live, __ATOMIC_SEQ_CST) != 0);
	kfree(cache);
}


struct cache_tail {
	void* block;
	struct rcu_head rcu;
};


static void
free_cache_block(struct rcu_head* head)
{
	kfree(container_of(head, struct cache_tail, rcu)->block);
}


void*
kmem_cache_alloc(struct kmem_cache* cache, gfp_t flags)
{
	struct cache_tail* tail;
	char* block = kmalloc(sizeof(struct block) + cache->align + cache->size
		+ sizeof(*tail), flags & ~__GFP_ZERO);
	void* object;

	if (block == NULL)
		return NULL;
	object = (void*)ALIGN((unsigned long)block + sizeof(struct block),
		cache->align);
	((struct block*)object - 1)->base = NULL;
	((struct block*)object - 1)->cache = cache;
	tail = (struct cache_tail*)((char*)object + cache->size);
	tail->block = block;
	if ((flags & __GFP_ZERO) != 0)
		memset(object, 0, cache->size);
	if (cache->construct != NULL)
		cache->construct(object);
	__atomic_add_fetch(&cache->live, 1, __ATOMIC_SEQ_CST);
	return object;
}


void
kmem_cache_free(struct kmem_cache* cache, void* object)
{
	struct cache_tail* tail;

	if (object == NULL)
		return;
	tail = (struct cache_tail*)((char*)object + cache->size);
	__atomic_sub_fetch(&cache->live, 1, __ATOMIC_SEQ_CST);
	/* a reader under RCU may still look at the object */
	if ((cache->flags & SLAB_TYPESAFE_BY_RCU) != 0)
		call_rcu(&tail->rcu, free_cache_block);
	else
		kfree(tail->block);
}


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
static LIST_HEAD(sShrinkers);
static void shrink_work(struct work_struct* work);
static DECLARE_WORK(sShrinkWork, shrink_work);
static int sLowLevel;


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


static void
low_memory(int level)
{
	/* Haiku's thread that says so must not wait for a GPU */
	WRITE_ONCE(sLowLevel, level);
	schedule_work(&sShrinkWork);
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


/* #pragma mark - mappings */

struct mapping {
	struct list_head link;
	void* address;
	struct page** pages;
	unsigned int count;
};

static LIST_HEAD(sMappings);
static DEFINE_MUTEX(sMappingsLock);


static void*
map_frames(unsigned long long* physical, unsigned int count,
	pgprot_t protection)
{
	static const int kTypes[] = { LX_HAIKU_MAP_WB, LX_HAIKU_MAP_WC,
		LX_HAIKU_MAP_UC };
	return lx_haiku_vmap(physical, count, kTypes[pgprot_val(protection)]);
}


void*
vmap(struct page** pages, unsigned int count, unsigned long flags,
	pgprot_t protection)
{
	unsigned long long* physical = kmalloc_array(count, sizeof(*physical),
		GFP_KERNEL);
	struct mapping* mapping = NULL;
	void* address = NULL;
	unsigned int i;

	if (count == 0 || physical == NULL)
		goto out;
	if ((flags & VM_MAP_PUT_PAGES) != 0) {
		mapping = kmalloc_obj(*mapping);
		if (mapping == NULL)
			goto out;
	}
	for (i = 0; i < count; i++)
		physical[i] = page_to_phys(pages[i]);
	address = map_frames(physical, count, protection);
	if (address == NULL) {
		kfree(mapping);
	} else if (mapping != NULL) {
		mapping->address = address;
		mapping->pages = pages;
		mapping->count = count;
		mutex_lock(&sMappingsLock);
		list_add(&mapping->link, &sMappings);
		mutex_unlock(&sMappingsLock);
	}
out:
	kfree(physical);
	return address;
}


/* the numbers may be of a card's memory */
void*
vmap_pfn(unsigned long* pfns, unsigned int count, pgprot_t protection)
{
	unsigned long long* physical = kmalloc_array(count, sizeof(*physical),
		GFP_KERNEL);
	void* address = NULL;
	unsigned int i;

	if (count != 0 && physical != NULL) {
		for (i = 0; i < count; i++)
			physical[i] = PFN_PHYS(pfns[i]);
		address = map_frames(physical, count, protection);
	}
	kfree(physical);
	return address;
}


/*	The kernel's heap does not wait for what it has to write down, so it can
	refuse while there is memory enough. A driver that fills a buffer while a
	program touches it (ttm_bo_vm_fault_reserved()) would end that program for it.
	To give a type back needs no memory. */
static int
hold_pages_type(const unsigned long long* physical, int count, int type)
{
	const unsigned long end = jiffies + 2 * HZ;
	/* nobody waits for memory while giving some back */
	const bool wait = type != LX_HAIKU_MAP_WB
		&& (current->flags & PF_MEMALLOC) == 0;

	for (;;) {
		int error = lx_haiku_frames_type(physical, count, type);

		if (error != -ENOMEM || !wait)
			return error;
		if (fatal_signal_pending(current))
			return -EINTR;
		if (time_after(jiffies, end) || !lx_haiku_pages_wait(count))
			return fatal_signal_pending(current) ? -EINTR : -ENOMEM;
		msleep(10);
	}
}


/*	A driver gives pages back in other groups than it asked for them, so this
	keeps nothing: Haiku's kernel counts for every page. The pages are the ones
	in the list, or a run from "first" on. */
static int
set_pages_type(struct page** pages, struct page* first, int count, int type)
{
	unsigned long long physical[32];
	int done = 0;

	while (done < count) {
		int part = min(count - done, (int)ARRAY_SIZE(physical));
		int error, i;

		for (i = 0; i < part; i++) {
			physical[i] = page_to_phys(pages != NULL ? pages[done + i]
				: first + done + i);
		}
		error = hold_pages_type(physical, part, type);
		if (error != 0) {
			if (type != LX_HAIKU_MAP_WB)
				set_pages_type(pages, first, done, LX_HAIKU_MAP_WB);
			return error;
		}
		done += part;
	}
	return 0;
}


int
set_pages_array_wc(struct page** pages, int count)
{
	return set_pages_type(pages, NULL, count, LX_HAIKU_MAP_WC);
}


int
set_pages_array_uc(struct page** pages, int count)
{
	return set_pages_type(pages, NULL, count, LX_HAIKU_MAP_UC);
}


int
set_pages_array_wb(struct page** pages, int count)
{
	return set_pages_type(pages, NULL, count, LX_HAIKU_MAP_WB);
}


int
set_pages_wb(struct page* page, int count)
{
	return set_pages_type(NULL, page, count, LX_HAIKU_MAP_WB);
}


void
vunmap(const void* address)
{
	if (address != NULL)
		lx_haiku_vunmap((void*)address);
}


void
vfree(const void* pointer)
{
	struct mapping* mapping;
	struct mapping* found = NULL;
	unsigned int i;

	if (pointer == NULL || lx_haiku_area_free((void*)pointer) == 0)
		return;
	mutex_lock(&sMappingsLock);
	list_for_each_entry(mapping, &sMappings, link) {
		// cppcheck-suppress uninitvar ; the loop sets "mapping"
		if (mapping->address == pointer) {
			found = mapping;
			list_del(&found->link);
			break;
		}
	}
	mutex_unlock(&sMappingsLock);
	if (WARN_ON(found == NULL))
		return;
	vunmap(pointer);
	for (i = 0; i < found->count; i++)
		put_page(found->pages[i]);
	kvfree(found->pages);
	kfree(found);
}


/* #pragma mark - shrinkers */

static DECLARE_RWSEM(sShrinkersLock);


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
static bool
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
