/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A lease gives one program a part of the screens. R5 has none: Linux's file
 * for it has no free licence, and app_server owns every screen. So a "master"
 * never has another one above it, and asking for a lease is an error.
 * Written from what the MIT files use; Linux's header was not opened.
 */
#ifndef R5_DRM_LEASE_H
#define R5_DRM_LEASE_H


struct drm_device;
struct drm_file;
struct drm_master;

#define drm_lease_owner(master)		(master)
#define drm_lease_destroy(master)	((void)(master))
#define drm_lease_revoke(master)	((void)(master))
#define drm_lease_held(file, id)	((void)(file), (void)(id), true)
#define _drm_lease_held(file, id)	((void)(file), (void)(id), true)
#define drm_lease_filter_crtcs(file, crtcs)	((void)(file), (crtcs))


static inline int
drm_mode_no_lease_ioctl(struct drm_device* device, void* data,
	struct drm_file* file)
{
	return -EOPNOTSUPP;
}


#define drm_mode_create_lease_ioctl	drm_mode_no_lease_ioctl
#define drm_mode_list_lessees_ioctl	drm_mode_no_lease_ioctl
#define drm_mode_get_lease_ioctl	drm_mode_no_lease_ioctl
#define drm_mode_revoke_lease_ioctl	drm_mode_no_lease_ioctl


#endif	/* R5_DRM_LEASE_H */
