/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Linux's own TTM, unchanged, with a made-up driver: buffers go between the
 * card's memory and that of the computer, make room for each other, are written
 * to files, and a program sees them all that time. The card's memory is made of
 * ordinary pages here. The card copies by itself: the fence of a move comes
 * when the copy is really done.
 */


#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_gem_ttm_helper.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_mm.h>
#include <drm/ttm/ttm_bo.h>
#include <drm/ttm/ttm_device.h>
#include <drm/ttm/ttm_placement.h>
#include <drm/ttm/ttm_range_manager.h>
#include <drm/ttm/ttm_resource.h>
#include <drm/ttm/ttm_tt.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "drm_test.h"
#include "test.h"

/* in pages: the card's memory, and what it reaches of the computer's */
#define CARD_ORDER		6
#define CARD_PAGES		(1 << CARD_ORDER)
#define REACH_PAGES		48
#define BUFFER_PAGES	16
#define SMALL_PAGES		4
#define WORDS			(PAGE_SIZE / 4)

struct buffer {
	struct ttm_buffer_object base;
	enum ttm_caching caching;	/* in the computer's memory */
};

/* one kind of memory, and who has which part of it */
struct memory {
	struct ttm_resource_manager base;
	struct mutex lock;
	struct drm_mm parts;
};

struct part {
	struct ttm_resource base;
	struct drm_mm_node node;
};

/* one copy by the card */
struct copy {
	struct work_struct work;
	struct dma_fence fence;
	int count;
	void* to[BUFFER_PAGES];
	void* from[BUFFER_PAGES];
};

static struct {
	struct drm_device* drm;
	struct ttm_device ttm;
	struct memory own;			/* the card's */
	struct memory reach;		/* the computer's, as far as the card sees it */
	struct page* memory;
	struct workqueue_struct* engine;	/* does one copy at a time, in order */
	spinlock_t lock;
	u64 context;
	atomic64_t copies;
	bool copiesItself;
	bool slow;
	bool held;					/* the engine stands still */
} sCard;

static atomic_t sObjects, sTables, sNotices;


/* #pragma mark - the card */


static const char*
copy_name(struct dma_fence* fence)
{
	return "r5ttm";
}


static void
copy_work(struct work_struct* work)
{
	struct copy* copy = container_of(work, struct copy, work);
	int i;

	while (READ_ONCE(sCard.held))
		msleep(1);
	if (READ_ONCE(sCard.slow))
		msleep(20);
	for (i = 0; i < copy->count; i++)
		memcpy(copy->to[i], copy->from[i], PAGE_SIZE);
	/* a card's memory may be written in another order */
	wmb();
	dma_fence_signal(&copy->fence);
	dma_fence_put(&copy->fence);
}


static void
copy_free(struct dma_fence* fence)
{
	kfree_rcu(container_of(fence, struct copy, fence), fence.rcu);
}


static const struct dma_fence_ops kCopyFence = {
	.get_driver_name = copy_name,
	.get_timeline_name = copy_name,
	.release = copy_free,
};


/* where the processor finds a page of the buffer */
static void*
page_place(struct ttm_buffer_object* object, struct ttm_resource* where, int page)
{
	if (where->mem_type == TTM_PL_VRAM) {
		return (char*)page_address(sCard.memory)
			+ (where->start + page) * PAGE_SIZE;
	}
	return page_address(object->ttm->pages[page]);
}


/* #pragma mark - giving out memory */


static int
part_alloc(struct ttm_resource_manager* manager,
	struct ttm_buffer_object* object, const struct ttm_place* place,
	struct ttm_resource** _part)
{
	struct memory* memory = container_of(manager, struct memory, base);
	struct part* part = kzalloc_obj(*part);
	int status;

	if (part == NULL)
		return -ENOMEM;
	ttm_resource_init(object, place, &part->base);
	mutex_lock(&memory->lock);
	status = drm_mm_insert_node(&memory->parts, &part->node,
		PFN_UP(object->base.size));
	mutex_unlock(&memory->lock);
	if (status != 0) {
		ttm_resource_fini(manager, &part->base);
		kfree(part);
		return status;
	}
	part->base.start = part->node.start;
	*_part = &part->base;
	return 0;
}


static void
part_free(struct ttm_resource_manager* manager, struct ttm_resource* resource)
{
	struct memory* memory = container_of(manager, struct memory, base);
	struct part* part = container_of(resource, struct part, base);

	mutex_lock(&memory->lock);
	drm_mm_remove_node(&part->node);
	mutex_unlock(&memory->lock);
	ttm_resource_fini(manager, resource);
	kfree(part);
}


static const struct ttm_resource_manager_func kMemoryCalls = {
	.alloc = part_alloc,
	.free = part_free,
};


static void
memory_start(struct memory* memory, int type, bool pages, int size)
{
	memset(memory, 0, sizeof(*memory));
	memory->base.use_tt = pages;
	memory->base.func = &kMemoryCalls;
	mutex_init(&memory->lock);
	drm_mm_init(&memory->parts, 0, size);
	ttm_resource_manager_init(&memory->base, &sCard.ttm, size * PAGE_SIZE);
	ttm_set_driver_manager(&sCard.ttm, type, &memory->base);
	ttm_resource_manager_set_used(&memory->base, true);
}


static void
memory_end(struct memory* memory, int type)
{
	CHECK(ttm_resource_manager_evict_all(&sCard.ttm, &memory->base) == 0);
	ttm_resource_manager_set_used(&memory->base, false);
	CHECK(ttm_resource_manager_usage(&memory->base) == 0);
	CHECK(drm_mm_clean(&memory->parts));
	drm_mm_takedown(&memory->parts);
	ttm_resource_manager_cleanup(&memory->base);
	ttm_set_driver_manager(&sCard.ttm, type, NULL);
	mutex_destroy(&memory->lock);
}


/* #pragma mark - what TTM asks a driver */


static struct ttm_tt*
table_create(struct ttm_buffer_object* object, uint32_t flags)
{
	struct ttm_tt* table = kzalloc_obj(*table);

	if (table == NULL)
		return NULL;
	if (ttm_tt_init(table, object, flags,
			container_of(object, struct buffer, base)->caching, 0) != 0) {
		kfree(table);
		return NULL;
	}
	atomic_inc(&sTables);
	return table;
}


static void
table_destroy(struct ttm_device* device, struct ttm_tt* table)
{
	ttm_tt_fini(table);
	kfree(table);
	atomic_dec(&sTables);
}


static void
evict_places(struct ttm_buffer_object* object, struct ttm_placement* placement)
{
	static const struct ttm_place kPlaces[] = {
		{ .mem_type = TTM_PL_TT },
		{ .mem_type = TTM_PL_SYSTEM },
	};

	/* what does not fit in the reach goes to ordinary memory */
	placement->num_placement = 2;
	placement->placement = kPlaces;
	if (object->resource->mem_type != TTM_PL_VRAM) {
		placement->num_placement = 1;
		placement->placement = &kPlaces[1];
	}
}


static int
copy_by_card(struct ttm_buffer_object* object, bool evict,
	struct ttm_operation_ctx* context, struct ttm_resource* to)
{
	struct ttm_resource* from = object->resource;
	struct copy* copy;
	int status = 0;
	int i;

	if (to->mem_type != TTM_PL_VRAM)
		status = ttm_bo_populate(object, context);
	if (status != 0)
		return status;
	copy = kzalloc_obj(*copy);
	if (copy == NULL)
		return -ENOMEM;
	copy->count = PFN_UP(object->base.size);
	for (i = 0; i < copy->count; i++) {
		copy->to[i] = page_place(object, to, i);
		copy->from[i] = page_place(object, from, i);
	}
	INIT_WORK(&copy->work, copy_work);

	/* The number and the place in the row belong together. The engine does one
	   after another, so what was in these places before is out of them. */
	spin_lock(&sCard.lock);
	dma_fence_init(&copy->fence, &kCopyFence, &sCard.lock, sCard.context,
		atomic64_inc_return(&sCard.copies));
	dma_fence_get(&copy->fence);
	queue_work(sCard.engine, &copy->work);
	spin_unlock(&sCard.lock);

	status = ttm_bo_move_accel_cleanup(object, &copy->fence, evict, true, to);
	dma_fence_put(&copy->fence);
	return status;
}


static int
move_buffer(struct ttm_buffer_object* object, bool evict,
	struct ttm_operation_ctx* context, struct ttm_resource* to,
	struct ttm_place* hop)
{
	struct ttm_resource* from = object->resource;
	int status;

	/* nothing in it yet, or it stays in the same pages */
	if (from == NULL || (from->mem_type == TTM_PL_SYSTEM && object->ttm == NULL)
		|| (from->mem_type == TTM_PL_SYSTEM && to->mem_type == TTM_PL_TT)) {
		ttm_bo_move_null(object, to);
		return 0;
	}
	if (from->mem_type != TTM_PL_VRAM && to->mem_type != TTM_PL_VRAM) {
		status = ttm_bo_wait_ctx(object, context);
		if (status == 0)
			ttm_bo_move_null(object, to);
		return status;
	}
	if (sCard.copiesItself && (from->mem_type == TTM_PL_VRAM
			|| ttm_tt_is_populated(object->ttm)))
		return copy_by_card(object, evict, context, to);
	status = ttm_bo_wait_ctx(object, context);
	if (status != 0)
		return status;
	return ttm_bo_move_memcpy(object, context, to);
}


static int
reserve_memory(struct ttm_device* device, struct ttm_resource* where)
{
	if (where->mem_type == TTM_PL_VRAM) {
		where->bus.addr = page_place(where->bo, where, 0);
		where->bus.is_iomem = true;
		where->bus.caching = ttm_write_combined;
	}
	return 0;
}


static unsigned long
memory_frame(struct ttm_buffer_object* object, unsigned long page)
{
	return page_to_pfn(sCard.memory) + object->resource->start + page;
}


static void
swap_notice(struct ttm_buffer_object* object)
{
	atomic_inc(&sNotices);
}


static struct ttm_device_funcs sCalls = {
	.ttm_tt_create = table_create,
	.ttm_tt_destroy = table_destroy,
	.eviction_valuable = ttm_bo_eviction_valuable,
	.evict_flags = evict_places,
	.move = move_buffer,
	.swap_notify = swap_notice,
	.io_mem_reserve = reserve_memory,
	.io_mem_pfn = memory_frame,
};


/* #pragma mark - the buffers */


static void
object_free(struct drm_gem_object* object)
{
	ttm_bo_fini(container_of(object, struct ttm_buffer_object, base));
}


static const struct drm_gem_object_funcs kObjectCalls = {
	.free = object_free,
	.mmap = drm_gem_ttm_mmap,
};


/* TTM needs it no longer, which can be long after object_free() */
static void
object_gone(struct ttm_buffer_object* object)
{
	drm_gem_object_release(&object->base);
	kfree(container_of(object, struct buffer, base));
	atomic_dec(&sObjects);
}


static struct ttm_placement
only(int type)
{
	static const struct ttm_place kPlaces[] = {
		[TTM_PL_SYSTEM] = { .mem_type = TTM_PL_SYSTEM },
		[TTM_PL_TT] = { .mem_type = TTM_PL_TT },
		[TTM_PL_VRAM] = { .mem_type = TTM_PL_VRAM },
	};

	return (struct ttm_placement){ .num_placement = 1,
		.placement = &kPlaces[type] };
}


static struct ttm_buffer_object*
create(int pages, int type, enum ttm_caching caching)
{
	struct buffer* buffer = kzalloc_obj(*buffer);
	struct ttm_placement where = only(type);
	int status;

	if (buffer == NULL)
		return ERR_PTR(-ENOMEM);
	buffer->caching = caching;
	buffer->base.base.funcs = &kObjectCalls;
	drm_gem_private_object_init(sCard.drm, &buffer->base.base,
		pages * PAGE_SIZE);
	atomic_inc(&sObjects);
	/* when this fails, object_gone() was called */
	status = ttm_bo_init_validate(&sCard.ttm, &buffer->base,
		ttm_bo_type_device, &where, 0, false, NULL, NULL, object_gone);
	return status == 0 ? &buffer->base : ERR_PTR(status);
}


static void
put(struct ttm_buffer_object* object)
{
	drm_gem_object_put(&object->base);
}


static int
move_to(struct ttm_buffer_object* object, int type)
{
	struct ttm_operation_ctx context = { };
	struct ttm_placement where = only(type);
	int status;

	CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);
	status = ttm_bo_validate(object, &where, &context);
	CHECK(status != 0 || object->resource->mem_type == type);
	ttm_bo_unreserve(object);
	return status;
}


/* writes words that count up from the seed, or answers how many are not that */
static int
words(struct ttm_buffer_object* object, u32 seed, bool write)
{
	struct ttm_operation_ctx context = { };
	struct ttm_bo_kmap_obj map;
	int count = object->base.size / 4;
	int wrong = 0;
	bool isCard;
	u32* memory;
	int i;

	CHECK(ttm_bo_wait_ctx(object, &context) == 0);
	if (!HOLDS(ttm_bo_kmap(object, 0, PFN_UP(object->base.size), &map) == 0))
		return -1;
	memory = ttm_kmap_obj_virtual(&map, &isCard);
	CHECK(isCard == (object->resource->mem_type == TTM_PL_VRAM));
	for (i = 0; i < count; i++) {
		if (write)
			memory[i] = seed + i;
		else if (memory[i] != seed + i)
			wrong++;
	}
	/* what was combined goes to memory before another way there reads it */
	wmb();
	ttm_bo_kunmap(&map);
	return wrong;
}


static int
words_locked(struct ttm_buffer_object* object, u32 seed, bool write)
{
	int wrong;

	CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);
	wrong = words(object, seed, write);
	ttm_bo_unreserve(object);
	return wrong;
}

#define FILL(object, seed)		words_locked(object, seed, true)
#define WRONG(object, seed)		words_locked(object, seed, false)


/* writes the first buffer that may go to a file; how many pages that were */
static int
swap_one(void)
{
	struct ttm_operation_ctx context = { };

	return ttm_device_swapout(&sCard.ttm, &context, GFP_KERNEL);
}


/* #pragma mark - the tests */


static const struct file_operations kFile = {
	.open = drm_open,
	.release = drm_release,
	.unlocked_ioctl = drm_ioctl,
	.mmap = drm_gem_mmap,
	.fop_flags = FOP_UNSIGNED_OFFSET,
};

static const struct drm_driver kDriver = {
	.driver_features = DRIVER_GEM | DRIVER_RENDER,
	.release = card_gone,
	.fops = &kFile,
	.name = "r5ttm",
	.desc = "a card with memory of its own",
};


/* the type of the card's own memory: written in bursts, or as any other */
static void
set_memory_type(bool combined)
{
	struct page* pages[8];
	int i, j;

	for (i = 0; i < CARD_PAGES; i += ARRAY_SIZE(pages)) {
		for (j = 0; j < ARRAY_SIZE(pages); j++)
			pages[j] = sCard.memory + i + j;
		if (combined)
			CHECK(set_pages_array_wc(pages, ARRAY_SIZE(pages)) == 0);
		else
			CHECK(set_pages_array_wb(pages, ARRAY_SIZE(pages)) == 0);
	}
}


/* what the card is made of, without TTM */
static void
card_free(void)
{
	if (sCard.engine != NULL)
		destroy_workqueue(sCard.engine);
	if (sCard.memory != NULL) {
		set_memory_type(false);
		__free_pages(sCard.memory, CARD_ORDER);
	}
	drm_dev_put(sCard.drm);
}


static bool
card_start(bool copiesItself)
{
	sCard.drm = plug_card(&kDriver);
	if (IS_ERR(sCard.drm))
		return false;
	sCard.copiesItself = copiesItself;
	sCard.slow = sCard.held = false;
	sCard.context = dma_fence_context_alloc(1);
	atomic64_set(&sCard.copies, 0);
	spin_lock_init(&sCard.lock);
	sCard.engine = alloc_ordered_workqueue("copies", WQ_MEM_RECLAIM);
	sCard.memory = alloc_pages(GFP_KERNEL, CARD_ORDER);
	if (!HOLDS(sCard.engine != NULL && sCard.memory != NULL)) {
		card_free();
		return false;
	}
	set_memory_type(true);
	if (!HOLDS(ttm_device_init(&sCard.ttm, &sCalls, sCard.drm->dev,
			sCard.drm->anon_inode->i_mapping, sCard.drm->vma_offset_manager, 0)
			== 0)) {
		card_free();
		return false;
	}
	memory_start(&sCard.reach, TTM_PL_TT, true, REACH_PAGES);
	memory_start(&sCard.own, TTM_PL_VRAM, false, CARD_PAGES);
	CHECK(drm_dev_register(sCard.drm, 0) == 0);
	return true;
}


static void
card_end(void)
{
	/* a buffer goes when its last copy is done, on TTM's own thread */
	flush_delayed_fput();
	memory_end(&sCard.own, TTM_PL_VRAM);
	memory_end(&sCard.reach, TTM_PL_TT);
	ttm_device_fini(&sCard.ttm);
	CHECK(atomic_read(&sObjects) == 0 && atomic_read(&sTables) == 0);
	card_free();
}


/* one buffer goes everywhere, and what is in it stays */
static void
test_places(enum ttm_caching caching)
{
	static const int kWay[] = { TTM_PL_TT, TTM_PL_VRAM, TTM_PL_SYSTEM,
		TTM_PL_VRAM, TTM_PL_TT, TTM_PL_SYSTEM, TTM_PL_TT };
	struct ttm_buffer_object* object = create(BUFFER_PAGES, TTM_PL_VRAM,
		caching);
	int i;

	if (!HOLDS(!IS_ERR(object)))
		return;
	FILL(object, 100);
	for (i = 0; i < ARRAY_SIZE(kWay); i++) {
		CHECK(move_to(object, kWay[i]) == 0);
		CHECK(WRONG(object, 100 + i) == 0);
		FILL(object, 101 + i);
	}
	put(object);

	/* nobody finds what another one left in memory */
	object = create(BUFFER_PAGES, TTM_PL_TT, caching);
	if (!HOLDS(!IS_ERR(object)))
		return;
	{
		struct ttm_bo_kmap_obj map;
		bool isCard;
		u32* memory;
		int wrong = 0;

		CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);
		if (HOLDS(ttm_bo_kmap(object, 0, BUFFER_PAGES, &map) == 0)) {
			memory = ttm_kmap_obj_virtual(&map, &isCard);
			for (i = 0; i < BUFFER_PAGES * WORDS; i++)
				wrong += memory[i] != 0;
			CHECK(wrong == 0 && !isCard);
			ttm_bo_kunmap(&map);
		}
		ttm_bo_unreserve(object);
	}
	put(object);
}


/* to a file and back */
static void
test_swap(void)
{
	struct ttm_buffer_object* object;
	const int notices = atomic_read(&sNotices);
	int i;

	/*	TTM keeps a buffer until its own thread has cleaned up after the last copy.
		One of the test before this would go to a file first. */
	for (i = 0; i < 5000 && atomic_read(&sObjects) != 0; i++)
		msleep(1);
	CHECK(atomic_read(&sObjects) == 0);
	object = create(BUFFER_PAGES, TTM_PL_TT, ttm_cached);
	if (!HOLDS(!IS_ERR(object)))
		return;
	FILL(object, 5);
	/* one that is held in place stays */
	CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);
	ttm_bo_pin(object);
	ttm_bo_unreserve(object);
	CHECK(swap_one() <= 0 && !ttm_tt_is_swapped(object->ttm));
	CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);
	ttm_bo_unpin(object);
	ttm_bo_unreserve(object);

	CHECK(swap_one() == BUFFER_PAGES);
	CHECK(ttm_tt_is_swapped(object->ttm) && !ttm_tt_is_populated(object->ttm));
	CHECK(object->resource->mem_type == TTM_PL_SYSTEM);
	CHECK(atomic_read(&sNotices) == notices + 1);
	/* there is no second one */
	CHECK(swap_one() <= 0);
	CHECK(WRONG(object, 5) == 0 && !ttm_tt_is_swapped(object->ttm));

	/* from the file to the card at once */
	CHECK(swap_one() == BUFFER_PAGES);
	CHECK(move_to(object, TTM_PL_VRAM) == 0);
	CHECK(WRONG(object, 5) == 0);

	/* and one that goes while it is in a file */
	CHECK(move_to(object, TTM_PL_SYSTEM) == 0);
	CHECK(swap_one() == BUFFER_PAGES);
	put(object);
}


/* more buffers than the card has memory for */
static void
test_room(void)
{
	enum { COUNT = 9 };
	struct ttm_buffer_object* objects[COUNT];
	int inPlace[3] = { };
	int i;

	for (i = 0; i < COUNT; i++) {
		objects[i] = create(BUFFER_PAGES, TTM_PL_VRAM,
			i % 2 != 0 ? ttm_write_combined : ttm_cached);
		if (!HOLDS(!IS_ERR(objects[i]))) {
			while (--i >= 0)
				put(objects[i]);
			return;
		}
		FILL(objects[i], i * 0x100000);
	}
	for (i = 0; i < COUNT; i++)
		inPlace[objects[i]->resource->mem_type]++;
	CHECK(inPlace[TTM_PL_VRAM] == CARD_PAGES / BUFFER_PAGES);
	CHECK(inPlace[TTM_PL_TT] == REACH_PAGES / BUFFER_PAGES);
	/* the last ones that came are the last to go */
	CHECK(objects[COUNT - 1]->resource->mem_type == TTM_PL_VRAM);
	for (i = 0; i < COUNT; i++)
		CHECK(WRONG(objects[i], i * 0x100000) == 0);

	/* all that is there is held in place */
	for (i = 0; i < CARD_PAGES / BUFFER_PAGES; i++) {
		CHECK(move_to(objects[i], TTM_PL_VRAM) == 0);
		CHECK(ttm_bo_reserve(objects[i], false, false, NULL) == 0);
		ttm_bo_pin(objects[i]);
		ttm_bo_unreserve(objects[i]);
	}
	CHECK(move_to(objects[COUNT - 1], TTM_PL_VRAM) == -ENOMEM);
	CHECK(create(SMALL_PAGES, TTM_PL_VRAM, ttm_cached) == ERR_PTR(-ENOMEM));
	CHECK(move_to(objects[0], TTM_PL_TT) == -EINVAL);
	for (i = 0; i < CARD_PAGES / BUFFER_PAGES; i++) {
		CHECK(ttm_bo_reserve(objects[i], false, false, NULL) == 0);
		ttm_bo_unpin(objects[i]);
		ttm_bo_unreserve(objects[i]);
	}
	CHECK(move_to(objects[COUNT - 1], TTM_PL_VRAM) == 0);
	for (i = 0; i < COUNT; i++) {
		CHECK(WRONG(objects[i], i * 0x100000) == 0);
		put(objects[i]);
	}
}


/* What was used with another type of memory is kept for the next buffer, and is
   given back when the computer needs it. */
static void
test_pool(void)
{
	struct ttm_buffer_object* object;
	unsigned long before, frame;

	/* what the tests before this one left */
	host_low_memory(3);
	flush_workqueue(system_wq);
	before = host_frames_used();
	object = create(BUFFER_PAGES, TTM_PL_TT, ttm_write_combined);
	if (!HOLDS(!IS_ERR(object)))
		return;
	FILL(object, 1);
	frame = page_to_pfn(object->ttm->pages[0]);
	CHECK(host_frame_has_type(frame));
	put(object);
	CHECK(host_frames_used() >= before + BUFFER_PAGES);
	host_low_memory(3);
	flush_workqueue(system_wq);
	CHECK(host_frames_used() == before);
	CHECK(!host_frame_has_type(frame));
}


/* the card is still copying when the next thing happens */
static void
test_late(void)
{
	struct ttm_buffer_object* object = create(BUFFER_PAGES, TTM_PL_VRAM,
		ttm_cached);
	struct ttm_operation_ctx noWait = { .no_wait_gpu = true };
	struct ttm_buffer_object* others[4];
	int i, count;

	if (!HOLDS(!IS_ERR(object)))
		return;
	FILL(object, 60);
	WRITE_ONCE(sCard.slow, true);
	WRITE_ONCE(sCard.held, true);
	CHECK(move_to(object, TTM_PL_TT) == 0);
	CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);
	CHECK(ttm_bo_wait_ctx(object, &noWait) == -EBUSY);
	ttm_bo_unreserve(object);
	WRITE_ONCE(sCard.held, false);
	/* back before it has arrived, and gone before that has */
	CHECK(move_to(object, TTM_PL_VRAM) == 0);
	CHECK(move_to(object, TTM_PL_TT) == 0);
	CHECK(WRONG(object, 60) == 0);
	CHECK(move_to(object, TTM_PL_VRAM) == 0);
	put(object);

	/* these get the place of buffers that are still being copied out of it */
	for (i = 0; i < ARRAY_SIZE(others); i++) {
		others[i] = create(BUFFER_PAGES, TTM_PL_VRAM, ttm_cached);
		if (!HOLDS(!IS_ERR(others[i])))
			break;
		FILL(others[i], i * 0x100000);
	}
	count = i;
	object = create(BUFFER_PAGES, TTM_PL_VRAM, ttm_cached);
	if (HOLDS(!IS_ERR(object)))
		FILL(object, 61);
	for (i = 0; i < count; i++) {
		CHECK(WRONG(others[i], i * 0x100000) == 0);
		put(others[i]);
	}
	if (!IS_ERR(object)) {
		CHECK(WRONG(object, 61) == 0);
		put(object);
	}
	WRITE_ONCE(sCard.slow, false);
}


/* false when one of them is not there, and then the other one goes too */
static bool
has_both(struct ttm_buffer_object* object, struct file* file)
{
	if (HOLDS(!IS_ERR(object) && !IS_ERR(file)))
		return true;
	if (!IS_ERR(file))
		fput(file);
	if (!IS_ERR(object))
		put(object);
	return false;
}


/* a program has the buffer open while it goes from one place to another */
static void
test_program(enum ttm_caching caching)
{
	const size_t size = BUFFER_PAGES * PAGE_SIZE;
	const int type = caching == ttm_cached ? LX_HAIKU_MAP_WB : LX_HAIKU_MAP_WC;
	struct ttm_buffer_object* object = create(BUFFER_PAGES, TTM_PL_VRAM,
		caching);
	struct file* file = open_card(sCard.drm->render);
	void* address = NULL;
	u32 handle = 0;
	int area = -1;
	int i;

	if (!has_both(object, file))
		return;
	FILL(object, 0);
	/* not a buffer of this program yet */
	CHECK(lx_haiku_mmap(file, drm_vma_node_offset_addr(&object->base.vma_node),
		size, 1, &address, &area) == -EACCES);
	CHECK(drm_gem_handle_create(file->private_data, &object->base, &handle)
		== 0);
	if (!HOLDS(lx_haiku_mmap(file,
			drm_vma_node_offset_addr(&object->base.vma_node), size, 1, &address,
			&area) == 0)) {
		fput(file);
		put(object);
		return;
	}

	CHECK(host_program(PROGRAM_CHECK, address, size, 0) == 0);
	CHECK(host_page_type(address) == LX_HAIKU_MAP_WC);
	for (i = 1; i < 7; i++) {
		CHECK(host_program(PROGRAM_FILL, address, size, i) == 0);
		CHECK(move_to(object, i % 2 != 0 ? TTM_PL_TT : TTM_PL_VRAM) == 0);
		CHECK(host_page_type(address) == -1);
		CHECK(host_program(PROGRAM_CHECK, address, size, i) == 0);
		CHECK(host_page_type(address)
			== (i % 2 != 0 ? type : LX_HAIKU_MAP_WC));
	}
	/* the program reads it back from the file */
	CHECK(move_to(object, TTM_PL_TT) == 0);
	CHECK(swap_one() == BUFFER_PAGES);
	CHECK(host_program(PROGRAM_CHECK, address, size, 6) == 0);

	/* the program lets go of all but what it sees */
	fput(file);
	flush_delayed_fput();
	put(object);
	CHECK(atomic_read(&sObjects) == 1);
	CHECK(host_program(PROGRAM_CHECK, address, size, 6) == 0);
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
}


/* the card is pulled out, and the program goes on with empty pages */
static void
test_pulled(void)
{
	const size_t size = BUFFER_PAGES * PAGE_SIZE;
	struct ttm_buffer_object* object = create(BUFFER_PAGES, TTM_PL_VRAM,
		ttm_cached);
	struct file* file = open_card(sCard.drm->render);
	void* address = NULL;
	u32 handle = 0;
	int area = -1;
	bool seen;

	if (!has_both(object, file)) {
		drm_dev_unplug(sCard.drm);
		return;
	}
	CHECK(drm_gem_handle_create(file->private_data, &object->base, &handle)
		== 0);
	seen = HOLDS(lx_haiku_mmap(file,
		drm_vma_node_offset_addr(&object->base.vma_node), size, 1, &address,
		&area) == 0);
	if (seen)
		CHECK(host_program(PROGRAM_FILL, address, size, 1) == 0);
	drm_dev_unplug(sCard.drm);
	if (seen) {
		CHECK(host_program(PROGRAM_CHECK_ZERO, address, size, 0) == 0);
		CHECK(host_program(PROGRAM_FILL, address, 4, 1) == 0);
		CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	}
	fput(file);
	put(object);
}


/* everybody wants the card's memory */
static int
crowd(void* unused)
{
	static atomic_t sSeeds;
	struct ttm_buffer_object* objects[3];
	u32 seeds[ARRAY_SIZE(objects)];
	bool all = true;
	int i;

	for (i = 0; i < ARRAY_SIZE(objects); i++) {
		objects[i] = create(SMALL_PAGES, TTM_PL_SYSTEM,
			i == 0 ? ttm_cached : ttm_write_combined);
		seeds[i] = atomic_inc_return(&sSeeds) * 0x10000;
		if (HOLDS(!IS_ERR(objects[i])))
			FILL(objects[i], seeds[i]);
		else
			all = false;
	}
	for (i = 0; all && i < 100; i++) {
		const int which = i % ARRAY_SIZE(objects);
		int status = move_to(objects[which],
			i % 5 < 3 ? TTM_PL_VRAM : i % 5 == 3 ? TTM_PL_TT : TTM_PL_SYSTEM);

		/* others may hold all of it at this moment */
		CHECK(status == 0 || status == -ENOMEM);
		CHECK(WRONG(objects[which], seeds[which]) == 0);
		seeds[which] = atomic_inc_return(&sSeeds) * 0x10000;
		FILL(objects[which], seeds[which]);
		if (i % 20 == 19)
			swap_one();
		if (i % 25 == 24) {
			put(objects[which]);
			objects[which] = create(SMALL_PAGES, TTM_PL_SYSTEM, ttm_cached);
			if (HOLDS(!IS_ERR(objects[which])))
				FILL(objects[which], seeds[which]);
			else
				all = false;
		}
	}
	for (i = 0; i < ARRAY_SIZE(objects); i++) {
		if (IS_ERR(objects[i]))
			continue;
		CHECK(WRONG(objects[i], seeds[i]) == 0);
		put(objects[i]);
	}
	return 0;
}


/* r5_ttm_range.c: 64 pages of a kind that only amdgpu has */
static void
test_ranges(void)
{
	enum { PAGES = 64, TYPE = TTM_PL_PRIV };
	struct ttm_place place = { .mem_type = TYPE };
	struct ttm_placement where = { .num_placement = 1, .placement = &place };
	struct ttm_buffer_object* object = create(BUFFER_PAGES, TTM_PL_SYSTEM,
		ttm_cached);
	struct ttm_resource* parts[5] = { };
	struct ttm_resource_manager* manager;
	int i;

	if (!HOLDS(!IS_ERR(object)))
		return;
	CHECK(ttm_range_man_fini(&sCard.ttm, TYPE) == 0);
	if (!HOLDS(ttm_range_man_init(&sCard.ttm, TYPE, false, PAGES) == 0)) {
		put(object);
		return;
	}
	manager = ttm_manager_type(&sCard.ttm, TYPE);
	CHECK(ttm_resource_manager_used(manager) && !manager->use_tt);
	CHECK(ttm_bo_reserve(object, false, false, NULL) == 0);

	for (i = 0; i < 4; i++) {
		if (!HOLDS(ttm_resource_alloc(object, &place, &parts[i], NULL) == 0))
			goto out;
		CHECK(parts[i]->start == i * BUFFER_PAGES);
	}
	CHECK(ttm_resource_alloc(object, &place, &parts[4], NULL) == -ENOSPC);
	CHECK(ttm_resource_manager_usage(manager) == PAGES * PAGE_SIZE);

	/* the second one is at 16 to 32 */
	place.fpfn = 32;
	CHECK(!ttm_resource_intersects(&sCard.ttm, parts[1], &place, PAGE_SIZE));
	place.fpfn = 31;
	CHECK(ttm_resource_intersects(&sCard.ttm, parts[1], &place, PAGE_SIZE));
	place.fpfn = 0;
	place.lpfn = 16;
	CHECK(!ttm_resource_intersects(&sCard.ttm, parts[1], &place, PAGE_SIZE));
	place.lpfn = 17;
	CHECK(ttm_resource_intersects(&sCard.ttm, parts[1], &place, PAGE_SIZE));

	place.fpfn = 16;
	place.lpfn = 32;
	CHECK(ttm_resource_compatible(parts[1], &where, false));
	place.fpfn = 17;
	CHECK(!ttm_resource_compatible(parts[1], &where, false));
	place.fpfn = 16;
	place.lpfn = 31;
	CHECK(!ttm_resource_compatible(parts[1], &where, false));

	/* in a part of it, and from the top */
	for (i = 0; i < 4; i++)
		ttm_resource_free(object, &parts[i]);
	place.fpfn = 20;
	place.lpfn = 40;
	if (!HOLDS(ttm_resource_alloc(object, &place, &parts[0], NULL) == 0))
		goto out;
	CHECK(parts[0]->start >= 20 && parts[0]->start + BUFFER_PAGES <= 40);
	CHECK(ttm_resource_alloc(object, &place, &parts[1], NULL) == -ENOSPC);
	place.fpfn = place.lpfn = 0;
	place.flags = TTM_PL_FLAG_TOPDOWN;
	if (!HOLDS(ttm_resource_alloc(object, &place, &parts[1], NULL) == 0))
		goto out;
	CHECK(parts[1]->start == PAGES - BUFFER_PAGES);
	ttm_resource_free(object, &parts[0]);
	ttm_resource_free(object, &parts[1]);
	CHECK(ttm_resource_manager_usage(manager) == 0);

	/* the first multiple of eight in that part */
	object->page_alignment = 8;
	place.flags = 0;
	place.fpfn = 3;
	if (HOLDS(ttm_resource_alloc(object, &place, &parts[0], NULL) == 0))
		CHECK(parts[0]->start == 8);
	object->page_alignment = 0;

out:
	/* those that are not there, too */
	for (i = 0; i < ARRAY_SIZE(parts); i++)
		ttm_resource_free(object, &parts[i]);
	ttm_bo_unreserve(object);
	put(object);
	CHECK(ttm_range_man_fini(&sCard.ttm, TYPE) == 0);
	CHECK(ttm_manager_type(&sCard.ttm, TYPE) == NULL);
}


void
test_ttm(void)
{
	int round;

	CHECK(lx_module_drm_core_init() == 0);
	/* first the processor copies, then the card */
	for (round = 0; round < 2; round++) {
		if (!card_start(round == 1))
			break;
		test_places(ttm_cached);
		test_places(ttm_write_combined);
		test_places(ttm_uncached);
		test_swap();
		test_room();
		test_ranges();
		test_pool();
		if (round == 1)
			test_late();
		test_program(ttm_cached);
		test_program(ttm_write_combined);
		run_threads(8, crowd);
		test_pulled();
		card_end();
	}
	lx_module_drm_core_exit();
}


/* pages for a real card, with the addresses at which it finds them */
void
test_ttm_addresses(struct device* device, bool low,
	void (*look)(dma_addr_t, void*))
{
	static const enum ttm_caching kTypes[] = { ttm_cached, ttm_write_combined,
		ttm_uncached };
	struct ttm_operation_ctx context = { };
	struct ttm_buffer_object* object = kzalloc_obj(*object);
	struct ttm_pool* pool = kzalloc_obj(*pool);
	struct ttm_tt table;
	int i, j;

	if (!HOLDS(object != NULL && pool != NULL)
		|| !HOLDS(ttm_pool_mgr_init(1000) == 0)) {
		kfree(pool);
		kfree(object);
		return;
	}
	object->base.size = 37 * PAGE_SIZE;
	ttm_pool_init(pool, device, NUMA_NO_NODE,
		low ? TTM_ALLOCATION_POOL_USE_DMA32 : 0);
	for (i = 0; i < ARRAY_SIZE(kTypes); i++) {
		memset(&table, 0, sizeof(table));
		if (!HOLDS(ttm_sg_tt_init(&table, object, TTM_TT_FLAG_ZERO_ALLOC,
				kTypes[i]) == 0))
			break;
		/* TTM gives back what it has when it cannot get all of them */
		if (HOLDS(ttm_pool_alloc(pool, &table, &context) == 0)) {
			for (j = 0; j < table.num_pages; j++)
				look(table.dma_address[j], page_address(table.pages[j]));
			ttm_pool_free(pool, &table);
		}
		ttm_tt_fini(&table);
	}
	ttm_pool_fini(pool);
	ttm_pool_mgr_fini();
	kfree(pool);
	kfree(object);
}
