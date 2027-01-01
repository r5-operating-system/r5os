/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Waiting for a picture before it is shown. Written from the comments of the MIT
 * files that name it (drm_plane.h, drm_atomic_uapi.c). r5_drm_picture.c has it.
 */
#ifndef R5_DRM_GEM_ATOMIC_HELPER_H
#define R5_DRM_GEM_ATOMIC_HELPER_H


struct drm_plane;
struct drm_plane_state;


int drm_gem_plane_helper_prepare_fb(struct drm_plane* plane,
	struct drm_plane_state* state);


#endif	/* R5_DRM_GEM_ATOMIC_HELPER_H */
