/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * For amdgpu_device.c. When the screens did not start, amdgpu has thrown its Display
 * Core away, and the way out then turns the screens off through it. In Linux that
 * ends one process; in R5 it would stop the computer, behind a black screen.
 */
#ifndef R5_AMDGPU_DEVICE_H
#define R5_AMDGPU_DEVICE_H


#include "amdgpu.h"
#include <drm/drm_atomic_helper.h>


#define drm_atomic_helper_shutdown(device) \
	do { \
		if (drm_to_adev(device)->dm.dc != NULL) \
			drm_atomic_helper_shutdown(device); \
	} while (0)


#endif	/* R5_AMDGPU_DEVICE_H */
