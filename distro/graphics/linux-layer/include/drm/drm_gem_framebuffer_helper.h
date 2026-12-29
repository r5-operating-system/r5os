/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A picture in memory whose parts are GEM buffers. Written from what amdgpu asks
 * for. r5_drm_picture.c has them.
 */
#ifndef R5_DRM_GEM_FRAMEBUFFER_HELPER_H
#define R5_DRM_GEM_FRAMEBUFFER_HELPER_H


struct drm_file;
struct drm_framebuffer;
struct drm_gem_object;


/* the buffer of one part, or NULL; no reference goes with it */
struct drm_gem_object* drm_gem_fb_get_obj(struct drm_framebuffer* picture,
	unsigned int part);
void drm_gem_fb_destroy(struct drm_framebuffer* picture);
int drm_gem_fb_create_handle(struct drm_framebuffer* picture,
	struct drm_file* file, unsigned int* _handle);


#endif	/* R5_DRM_GEM_FRAMEBUFFER_HELPER_H */
