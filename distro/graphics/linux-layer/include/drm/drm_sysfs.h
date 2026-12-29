/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a program in Linux hears through sysfs: that a screen came or went.
 * Written from the calls in the MIT files of DRM. r5_drm_entry.c has them.
 */
#ifndef R5_DRM_SYSFS_H
#define R5_DRM_SYSFS_H


struct drm_connector;
struct drm_device;
struct drm_property;


void drm_sysfs_hotplug_event(struct drm_device* device);
void drm_sysfs_connector_hotplug_event(struct drm_connector* connector);
void drm_sysfs_connector_property_event(struct drm_connector* connector,
	struct drm_property* property);


#endif	/* R5_DRM_SYSFS_H */
