/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory for a Linux driver: kmalloc(), caches, pages and shrinkers.
 *
 * Every frame of RAM has a struct page in one long table, so the pages of
 * neighbouring frames are neighbours too, as drivers expect. The table is
 * reserved address space; a part of it gets memory when a frame in it is
 * first used. An allocation of several pages is one object: get_page() and
 * put_page() of any of its pages count on the first one.
 */
#ifndef R5_MEMORY_H
#define R5_MEMORY_H


/* #pragma mark - flags */

#define __GFP_ZERO		0x0001u
#define __GFP_DMA32		0x0002u
#define __GFP_IO		0x0004u
#define __GFP_FS		0x0008u
#define __GFP_DIRECT_RECLAIM	0x0010u
#define __GFP_KSWAPD_RECLAIM	0x0020u
#define __GFP_NOWARN		0x0040u
#define __GFP_NORETRY		0x0080u
#define __GFP_RETRY_MAYFAIL	0x0100u
#define __GFP_NOFAIL		0x0200u
/* the layer's own, for the task of a thread: wait at once, ask no driver */
#define __GFP_R5_WAIT		0x0400u
/* these say nothing to Haiku */
#define __GFP_HIGHMEM		0u
#define __GFP_MOVABLE		0u
#define __GFP_RECLAIMABLE	0u
#define __GFP_COMP		0u
#define __GFP_ACCOUNT		0u
#define __GFP_NOMEMALLOC	0u
#define __GFP_HIGH		0u
#define __GFP_THISNODE		0u

#define __GFP_RECLAIM	(__GFP_DIRECT_RECLAIM | __GFP_KSWAPD_RECLAIM)
#define GFP_KERNEL	(__GFP_RECLAIM | __GFP_IO | __GFP_FS)
#define GFP_USER	GFP_KERNEL
#define GFP_KERNEL_ACCOUNT	GFP_KERNEL
#define GFP_HIGHUSER	GFP_KERNEL
#define GFP_NOFS	(__GFP_RECLAIM | __GFP_IO)
#define GFP_NOIO	__GFP_RECLAIM
#define GFP_ATOMIC	__GFP_KSWAPD_RECLAIM
#define GFP_NOWAIT	(__GFP_KSWAPD_RECLAIM | __GFP_NOWARN)
#define GFP_DMA32	__GFP_DMA32

#define gfpflags_allow_blocking(flags)	(((flags) & __GFP_DIRECT_RECLAIM) != 0)


/* #pragma mark - small memory */

/* what an allocation of no bytes gives; kfree() takes it */
#define ZERO_SIZE_PTR		((void*)16)
#define ZERO_OR_NULL_PTR(p)	((unsigned long)(p) <= 16)

void* kmalloc(size_t size, gfp_t flags);
void* krealloc(const void* pointer, size_t size, gfp_t flags);
void kfree(const void* pointer);
DEFINE_FREE(kfree, void*, if (!IS_ERR_OR_NULL(_T)) kfree(_T))
size_t ksize(const void* pointer);
void* __vmalloc(size_t size, gfp_t flags);
void vfree(const void* pointer);
void kvfree(const void* pointer);

/* blocks of one size that are there before somebody needs them */
typedef struct mempool mempool_t;
mempool_t* mempool_create_kmalloc_pool(int count, size_t size);
void mempool_destroy(mempool_t* pool);
/* one that is ready, or NULL; does not wait */
void* mempool_alloc_preallocated(mempool_t* pool);
void mempool_free(void* block, mempool_t* pool);
bool is_vmalloc_addr(const void* pointer);

/* what kmalloc() gives is at least at a multiple of this */
#define ARCH_KMALLOC_MINALIGN	8
#define kzalloc(size, flags)	kmalloc(size, (flags) | __GFP_ZERO)
void* kmemdup(const void* from, size_t size, gfp_t flags);
#define kmalloc_array(count, size, flags)	kmalloc(size_mul(count, size), flags)
#define kcalloc(count, size, flags) \
	kmalloc(size_mul(count, size), (flags) | __GFP_ZERO)
#define krealloc_array(p, count, size, flags) \
	krealloc(p, size_mul(count, size), flags)
#define kvmalloc(size, flags)	kmalloc(size, flags)
#define kvrealloc(p, size, flags)	krealloc(p, size, flags)
#define kvzalloc(size, flags)	kzalloc(size, flags)
#define kvmalloc_array(count, size, flags)	kmalloc_array(count, size, flags)
#define kvcalloc(count, size, flags)	kcalloc(count, size, flags)
#define vmalloc(size)		__vmalloc(size, GFP_KERNEL)
#define vzalloc(size)		__vmalloc(size, GFP_KERNEL | __GFP_ZERO)
#define kmalloc_size_roundup(size)	(size)

/* 7.x allocates by type; the flags may be left out */
#define __r5_gfp(unused, flags, ...)	(flags)
#define r5_gfp(...)	__r5_gfp(, ##__VA_ARGS__, GFP_KERNEL)
#define kmalloc_obj(o, ...) \
	((__typeof__(o)*)kmalloc(sizeof(__typeof__(o)), r5_gfp(__VA_ARGS__)))
#define kzalloc_obj(o, ...) \
	((__typeof__(o)*)kzalloc(sizeof(__typeof__(o)), r5_gfp(__VA_ARGS__)))
#define kmalloc_objs(o, count, ...) \
	((__typeof__(o)*)kmalloc_array(count, sizeof(__typeof__(o)), \
		r5_gfp(__VA_ARGS__)))
#define kzalloc_objs(o, count, ...) \
	((__typeof__(o)*)kcalloc(count, sizeof(__typeof__(o)), \
		r5_gfp(__VA_ARGS__)))
#define kvmalloc_objs(o, count, ...)	kmalloc_objs(o, count, ##__VA_ARGS__)
#define kvzalloc_objs(o, count, ...)	kzalloc_objs(o, count, ##__VA_ARGS__)
#define kmalloc_flex(o, member, count, ...) \
	((__typeof__(o)*)kmalloc(struct_size((__typeof__(o)*)NULL, member, count), \
		r5_gfp(__VA_ARGS__)))
#define kvzalloc_flex		kzalloc_flex
#define kvzalloc_obj		kzalloc_obj
#define kvmalloc_obj		kmalloc_obj
#define kzalloc_flex(o, member, count, ...) \
	((__typeof__(o)*)kzalloc(struct_size((__typeof__(o)*)NULL, member, count), \
		r5_gfp(__VA_ARGS__)))


/* objects of one size */
struct kmem_cache {
	size_t size;
	size_t align;
	unsigned int flags;
	void (*construct)(void* object);
	long live;
};

#define SLAB_HWCACHE_ALIGN	0x01u
#define SLAB_TYPESAFE_BY_RCU	0x02u
#define SLAB_RECLAIM_ACCOUNT	0u
#define SLAB_PANIC		0u

struct kmem_cache* kmem_cache_create(const char* name, unsigned int size,
	unsigned int align, unsigned int flags, void (*construct)(void*));
void kmem_cache_destroy(struct kmem_cache* cache);
void* kmem_cache_alloc(struct kmem_cache* cache, gfp_t flags);
void kmem_cache_free(struct kmem_cache* cache, void* object);

#define kmem_cache_zalloc(cache, flags) \
	kmem_cache_alloc(cache, (flags) | __GFP_ZERO)
#define KMEM_CACHE(type, flags) \
	kmem_cache_create(#type, sizeof(struct type), \
		__alignof__(struct type), flags, NULL)


/* #pragma mark - pages */

#define PAGE_SHIFT	12
#define PAGE_SIZE	(1ul << PAGE_SHIFT)
#define PAGE_MASK	(~(PAGE_SIZE - 1))
#define PAGE_ALIGN(x)	ALIGN(x, PAGE_SIZE)
#define PAGE_ALIGNED(x)	IS_ALIGNED((unsigned long)(x), PAGE_SIZE)
#define PFN_UP(x)	(((x) + PAGE_SIZE - 1) >> PAGE_SHIFT)
#define PFN_DOWN(x)	((x) >> PAGE_SHIFT)
#define PFN_PHYS(x)	((phys_addr_t)(x) << PAGE_SHIFT)
#define PHYS_PFN(x)	((unsigned long)((x) >> PAGE_SHIFT))
#define offset_in_page(x)	((unsigned long)(x) & ~PAGE_MASK)
#define MAX_PAGE_ORDER	10
#define NR_PAGE_ORDERS	(MAX_PAGE_ORDER + 1)
/* Haiku has one kind of memory, near to every processor */
#define NUMA_NO_NODE	(-1)
#define MAX_NUMNODES	1
#define numa_node_id()		0
#define page_to_nid(page)	((void)(page), 0)
#define pfn_to_nid(number)	((void)(number), 0)
#define num_online_nodes()	1
#define num_possible_nodes()	1
/* only asked with more than one node */
#define page_is_ram(number)	((void)(number), false)
#define page_to_virt(page)	page_address(page)
#define for_each_node(node)	for ((node) = 0; (node) < MAX_NUMNODES; (node)++)
#define MAX_NR_ZONES	1
struct zone {
	int lx_unused;
};
typedef struct {
	struct zone node_zones[MAX_NR_ZONES];
} pg_data_t;
extern pg_data_t lx_node;
#define NODE_DATA(node)			((void)(node), &lx_node)
#define zone_managed_pages(zone)	((void)(zone), totalram_pages())

struct address_space;

struct page {
	unsigned long flags;
	unsigned long private;
	struct address_space* mapping;
	unsigned long index;
	struct list_head lru;
	atomic_t _refcount;
	/* how many pages after the first one of its allocation */
	u32 lx_distance;
	/* of the allocation, in its first page */
	u8 lx_order;
};

/* a folio is an allocation, seen through its first page */
struct folio {
	struct page page;
};

extern struct page* lx_page_table;
extern char* lx_physical_map;

int lx_memory_init(void);
void lx_memory_exit(void);

struct page* alloc_pages(gfp_t flags, unsigned int order);
/* the same for more than Linux gives at once */
struct page* lx_alloc_run(gfp_t flags, unsigned int order);
void __free_pages(struct page* page, unsigned int order);
void put_page(struct page* page);
void split_page(struct page* page, unsigned int order);
struct page* pfn_to_page(unsigned long pfn);
void* vmap(struct page** pages, unsigned int count, unsigned long flags,
	pgprot_t protection);
void* vmap_pfn(unsigned long* pfns, unsigned int count, pgprot_t protection);
void vunmap(const void* address);
unsigned long totalram_pages(void);

struct sysinfo {
	unsigned long totalram;
	unsigned long freeram;
	unsigned long totalhigh;
	unsigned long freehigh;
	unsigned int mem_unit;
};


static inline void
si_meminfo(struct sysinfo* info)
{
	info->totalram = totalram_pages();
	/* only for a limit on memory of programs, which counts itself */
	info->freeram = totalram_pages();
	info->totalhigh = 0;
	info->freehigh = 0;
	info->mem_unit = PAGE_SIZE;
}


/* the numbers that Linux keeps of its memory, and shows */
#define NR_GPU_ACTIVE		0
#define NR_GPU_RECLAIM		1
#define mod_lruvec_page_state(page, which, change) \
	((void)(page), (void)(which), (void)(change))
/* Haiku's thread for low memory does not call a driver by itself; the layer
 * does, and then this is an ordinary thread */
#define current_is_kswapd()	false
#define want_init_on_free()	false
/* the pages of a "shmem" file stay in memory */
#define get_nr_swap_pages()	0l

/*	How the kernel's own view of these pages is kept. A driver asks before it
	maps them in the same way, and takes it back before it frees them. */
int set_pages_array_wc(struct page** pages, int count);
int set_pages_array_uc(struct page** pages, int count);
int set_pages_array_wb(struct page** pages, int count);
int set_pages_wb(struct page* page, int count);


static inline unsigned long
page_to_pfn(const struct page* page)
{
	return page - lx_page_table;
}


static inline phys_addr_t
page_to_phys(const struct page* page)
{
	return PFN_PHYS(page_to_pfn(page));
}


static inline void*
page_address(const struct page* page)
{
	return lx_physical_map + page_to_phys(page);
}


static inline struct page*
compound_head(struct page* page)
{
	return page - READ_ONCE(page->lx_distance);
}


static inline void
get_page(struct page* page)
{
	atomic_inc(&compound_head(page)->_refcount);
}


static inline int
page_count(struct page* page)
{
	return atomic_read(&compound_head(page)->_refcount);
}


#define alloc_page(flags)	alloc_pages(flags, 0)
#define alloc_pages_node(node, flags, order)	alloc_pages(flags, order)
#define __free_page(page)	__free_pages(page, 0)
#define compound_order(page)	((page)->lx_order)
#define phys_to_page(address)	pfn_to_page(PHYS_PFN(address))
#define phys_to_virt(address)	((void*)(lx_physical_map + (address)))
#define nth_page(page, n)	((page) + (n))
#define page_private(page)	((page)->private)
#define set_page_private(page, value)	((page)->private = (value))
#define clear_page(address)	memset(address, 0, PAGE_SIZE)
#define clear_highpage(page)	clear_page(page_address(page))
#define copy_highpage(to, from) \
	memcpy(page_address(to), page_address(from), PAGE_SIZE)

#define page_folio(page)	((struct folio*)compound_head(page))
#define folio_page(folio, n)	(&(folio)->page + (n))
#define folio_pfn(folio)	page_to_pfn(&(folio)->page)
#define folio_order(folio)	((unsigned int)(folio)->page.lx_order)
#define folio_nr_pages(folio)	(1l << folio_order(folio))
#define folio_size(folio)	(PAGE_SIZE << folio_order(folio))
#define folio_get(folio)	get_page(&(folio)->page)
#define folio_put(folio)	put_page(&(folio)->page)

/* all RAM has an address in the kernel, so nothing has to be mapped */
#define kmap(page)		page_address(page)
#define kunmap(page)		((void)(page))
#define kmap_atomic(page)	page_address(page)
#define kunmap_atomic(address)	((void)(address))
#define kmap_local_page(page)	page_address(page)
#define kmap_local_page_prot(page, protection)	page_address(page)
#define kmap_local_page_try_from_panic(page)	page_address(page)
#define PageHighMem(page)	((void)(page), false)
#define memcpy_from_page(to, page, offset, size) \
	((void)memcpy(to, (char*)page_address(page) + (offset), size))
#define memcpy_to_page(page, offset, from, size) \
	((void)memcpy((char*)page_address(page) + (offset), from, size))
#define kunmap_local(address)	((void)(address))

/* how a mapping is cached; the numbers are the layer's own */
#define __pgprot(x)		((pgprot_t) { (x) })
#define pgprot_val(x)		((x).pgprot)
#define PAGE_KERNEL		__pgprot(0)
#define PAGE_KERNEL_IO		PAGE_KERNEL
#define pgprot_writecombine(x)	__pgprot(1)
#define pgprot_noncached(x)	__pgprot(2)

#define VM_MAP			0x1ul
/* vfree() of the mapping also puts the pages and frees the array */
#define VM_MAP_PUT_PAGES	0x2ul


static inline int
get_order(unsigned long size)
{
	return size <= PAGE_SIZE ? 0 : ilog2((size - 1) >> PAGE_SHIFT) + 1;
}


static inline unsigned long
__get_free_pages(gfp_t flags, unsigned int order)
{
	struct page* page = alloc_pages(flags, order);
	return page != NULL ? (unsigned long)page_address(page) : 0;
}


#define __get_free_page(flags)	__get_free_pages(flags, 0)


/* only for what page_address() gave; for other memory a warning and NULL */
static inline struct page*
virt_to_page(const void* address)
{
	return pfn_to_page(PHYS_PFN((const char*)address - lx_physical_map));
}


/* asked about memory of dma_alloc_attrs(), which page_address() knows here */
#define vmalloc_to_page(address)	virt_to_page(address)


/*	Only for memory that a card may use: alloc_pages() and dma_alloc_coherent().
	Memory of kmalloc() is somewhere else here, and gives an address that no card
	has. */
static inline phys_addr_t
virt_to_phys(const void* address)
{
	struct page* page = virt_to_page(address);

	if (page == NULL)
		return ~(phys_addr_t)0;
	return page_to_phys(page) + offset_in_page(address);
}


static inline void
free_pages(unsigned long address, unsigned int order)
{
	if (address != 0)
		__free_pages(virt_to_page((void*)address), order);
}


#define free_page(address)	free_pages(address, 0)


/* #pragma mark - shrinkers */

/*	A driver that holds memory it can miss says how much, and gives some back
	when asked. The layer asks when Haiku runs low, and when an allocation
	that may wait fails. */

struct shrink_control {
	gfp_t gfp_mask;
	int nid;
	unsigned long nr_to_scan;
	unsigned long nr_scanned;
};

struct shrinker {
	unsigned long (*count_objects)(struct shrinker* shrinker,
		struct shrink_control* control);
	unsigned long (*scan_objects)(struct shrinker* shrinker,
		struct shrink_control* control);
	long batch;
	int seeks;
	void* private_data;
	struct list_head lx_link;
};

#define SHRINKER_NUMA_AWARE	0x1u
#define SHRINK_STOP	(~0ul)
#define SHRINK_EMPTY	(~0ul - 1)
#define DEFAULT_SEEKS	2

struct shrinker* shrinker_alloc(unsigned int flags, const char* name, ...)
	__printf(2, 3);
void shrinker_register(struct shrinker* shrinker);
void shrinker_free(struct shrinker* shrinker);


/* #pragma mark - lists of what may be given back (linux/list_lru.h) */

/* one list; Linux has one per memory node */
struct list_lru_one {
	struct list_head list;
	long nr_items;
};

struct list_lru {
	spinlock_t lx_lock;
	struct list_lru_one lx_one;
};

enum lru_status {
	LRU_REMOVED,		/* the caller took it off */
	LRU_REMOVED_RETRY,	/* that, and it let go of the lock */
	LRU_ROTATE,		/* used again: to the end */
	LRU_SKIP,
	LRU_RETRY,		/* it let go of the lock */
	LRU_STOP
};

struct mem_cgroup;
typedef enum lru_status (*list_lru_walk_cb)(struct list_head* item,
	struct list_lru_one* list, void* data);

int list_lru_init(struct list_lru* lru);
void list_lru_destroy(struct list_lru* lru);
/* false when it was on a list already, or was on none */
bool list_lru_add(struct list_lru* lru, struct list_head* item, int node,
	struct mem_cgroup* group);
bool list_lru_del(struct list_lru* lru, struct list_head* item, int node,
	struct mem_cgroup* group);
/* for the function that a walk calls */
void list_lru_isolate(struct list_lru_one* list, struct list_head* item);
void list_lru_isolate_move(struct list_lru_one* list, struct list_head* item,
	struct list_head* to);
/* how many were removed; at most *_count are looked at */
unsigned long list_lru_walk_node(struct list_lru* lru, int node,
	list_lru_walk_cb function, void* data, unsigned long* _count);
unsigned long list_lru_count_node(struct list_lru* lru, int node);

#define list_lru_count(lru)	list_lru_count_node(lru, 0)


static inline unsigned long
list_lru_walk(struct list_lru* lru, list_lru_walk_cb function, void* data,
	unsigned long count)
{
	return list_lru_walk_node(lru, 0, function, data, &count);
}


#endif	/* R5_MEMORY_H */
