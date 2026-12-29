/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Small memory and caches of r5_memory.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "r5_memory_private.h"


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
