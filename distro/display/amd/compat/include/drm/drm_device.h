/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 stand-in for <drm/drm_device.h>. Display Core only keeps a pointer to
 * the device for its log; R5 has no DRM device.
 */
#ifndef R5_COMPAT_DRM_DEVICE_H
#define R5_COMPAT_DRM_DEVICE_H
#include "r5_linux_compat.h"
struct drm_device { int unused; };
#endif
