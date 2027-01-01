/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One kind of a card's memory, given out in runs of pages, in the place of
 * Linux's ttm_range_manager.c. amdgpu has four small ones of it, and doorbells.
 * Written from the MIT files around it: ttm_range_manager.h, ttm_resource.h and
 * amdgpu_gtt_mgr.c.
 */


#include <drm/drm_mm.h>
#include <drm/ttm/ttm_bo.h>
#include <drm/ttm/ttm_device.h>
#include <drm/ttm/ttm_placement.h>
#include <drm/ttm/ttm_range_manager.h>
#include <drm/ttm/ttm_resource.h>


struct range_manager {
	struct ttm_resource_manager base;
	spinlock_t lock;
	struct drm_mm pages;
};


static struct range_manager*
manager_of(struct ttm_resource_manager* base)
{
	return container_of(base, struct range_manager, base);
}


static int
range_alloc(struct ttm_resource_manager* base, struct ttm_buffer_object* buffer,
	const struct ttm_place* place, struct ttm_resource** _resource)
{
	struct range_manager* manager = manager_of(base);
	struct ttm_range_mgr_node* range = kzalloc_flex(*range, mm_nodes, 1);
	int status;

	if (range == NULL)
		return -ENOMEM;

	ttm_resource_init(buffer, place, &range->base);
	spin_lock(&manager->lock);
	status = drm_mm_insert_node_in_range(&manager->pages, &range->mm_nodes[0],
		PFN_UP(range->base.size), buffer->page_alignment, 0, place->fpfn,
		place->lpfn != 0 ? place->lpfn : base->size,
		(place->flags & TTM_PL_FLAG_TOPDOWN) != 0
			? DRM_MM_INSERT_HIGH : DRM_MM_INSERT_BEST);
	spin_unlock(&manager->lock);
	if (status != 0) {
		ttm_resource_fini(base, &range->base);
		kfree(range);
		return status;
	}

	range->base.start = range->mm_nodes[0].start;
	*_resource = &range->base;
	return 0;
}


static void
range_free(struct ttm_resource_manager* base, struct ttm_resource* resource)
{
	struct range_manager* manager = manager_of(base);
	struct ttm_range_mgr_node* range = to_ttm_range_mgr_node(resource);

	spin_lock(&manager->lock);
	drm_mm_remove_node(&range->mm_nodes[0]);
	spin_unlock(&manager->lock);
	ttm_resource_fini(base, resource);
	kfree(range);
}


/* whether it is in the way of something that has to go to that place */
static bool
range_intersects(struct ttm_resource_manager* base,
	struct ttm_resource* resource, const struct ttm_place* place, size_t size)
{
	const struct drm_mm_node* node
		= &to_ttm_range_mgr_node(resource)->mm_nodes[0];

	return place->fpfn < node->start + node->size
		&& (place->lpfn == 0 || place->lpfn > node->start);
}


/* whether it can stay where it is */
static bool
range_compatible(struct ttm_resource_manager* base,
	struct ttm_resource* resource, const struct ttm_place* place, size_t size)
{
	const struct drm_mm_node* node
		= &to_ttm_range_mgr_node(resource)->mm_nodes[0];

	return node->start >= place->fpfn
		&& (place->lpfn == 0 || node->start + node->size <= place->lpfn);
}


static void
range_debug(struct ttm_resource_manager* base, struct drm_printer* printer)
{
	struct range_manager* manager = manager_of(base);

	spin_lock(&manager->lock);
	drm_mm_print(&manager->pages, printer);
	spin_unlock(&manager->lock);
}


static const struct ttm_resource_manager_func kRangeFunctions = {
	.alloc = range_alloc,
	.free = range_free,
	.intersects = range_intersects,
	.compatible = range_compatible,
	.debug = range_debug
};


int
ttm_range_man_init_nocheck(struct ttm_device* device, unsigned int type,
	bool use_tt, unsigned long pages)
{
	struct range_manager* manager = kzalloc_obj(*manager);

	if (manager == NULL)
		return -ENOMEM;

	manager->base.use_tt = use_tt;
	manager->base.func = &kRangeFunctions;
	ttm_resource_manager_init(&manager->base, device, pages);
	drm_mm_init(&manager->pages, 0, pages);
	spin_lock_init(&manager->lock);

	ttm_set_driver_manager(device, type, &manager->base);
	ttm_resource_manager_set_used(&manager->base, true);
	return 0;
}


/* When a buffer cannot leave, the manager stays, and the caller hears it. */
int
ttm_range_man_fini_nocheck(struct ttm_device* device, unsigned int type)
{
	struct ttm_resource_manager* base = ttm_manager_type(device, type);
	int status;

	if (base == NULL)
		return 0;

	ttm_resource_manager_set_used(base, false);
	status = ttm_resource_manager_evict_all(device, base);
	if (status != 0)
		return status;

	drm_mm_takedown(&manager_of(base)->pages);
	ttm_resource_manager_cleanup(base);
	ttm_set_driver_manager(device, type, NULL);
	kfree(manager_of(base));
	return 0;
}
