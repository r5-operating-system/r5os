/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * TTM's memory behind the functions of a GEM object. Written from the MIT files
 * that use it and that it calls: amdgpu_gem.c, drm_gem.c and TTM's own.
 */
#ifndef R5_DRM_GEM_TTM_HELPER_H
#define R5_DRM_GEM_TTM_HELPER_H


#include <linux/container_of.h>

#include <drm/drm_gem.h>
#include <drm/ttm/ttm_bo.h>


#define drm_gem_ttm_of_gem(object) \
	container_of(object, struct ttm_buffer_object, base)


static inline int
drm_gem_ttm_vmap(struct drm_gem_object* object, struct iosys_map* map)
{
	return ttm_bo_vmap(drm_gem_ttm_of_gem(object), map);
}


static inline void
drm_gem_ttm_vunmap(struct drm_gem_object* object, struct iosys_map* map)
{
	ttm_bo_vunmap(drm_gem_ttm_of_gem(object), map);
}


/*	drm_gem_mmap_obj() and ttm_bo_mmap_obj() both take a reference for the
	mapping, and ttm_bo_vm_close() gives one back. So one goes here. */
static inline int
drm_gem_ttm_mmap(struct drm_gem_object* object, struct vm_area_struct* area)
{
	int status = ttm_bo_mmap_obj(area, drm_gem_ttm_of_gem(object));

	if (status == 0)
		drm_gem_object_put(object);
	return status;
}


#endif	/* R5_DRM_GEM_TTM_HELPER_H */
