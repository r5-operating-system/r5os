/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Linux has a second kind of device file, for cards that only calculate. No
 * card of these drivers is one. Written from what the MIT files use; Linux's
 * header was not opened.
 */
#ifndef R5_DRM_ACCEL_H
#define R5_DRM_ACCEL_H


struct drm_device;

/* how many of them have a number */
#define ACCEL_MAX_MINORS	256

/* in r5_drm_managed.c; it stays empty */
extern struct xarray accel_minors_xa;

#define accel_core_init()		0
#define accel_core_exit()		((void)0)
#define accel_debugfs_register(device)	((void)(device))
#define accel_set_device_instance_params(device, index) \
	((void)(device), (void)(index))


#endif	/* R5_DRM_ACCEL_H */
