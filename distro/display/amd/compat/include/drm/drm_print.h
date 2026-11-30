/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 stand-in for <drm/drm_print.h>: the DRM log macros Display Core uses,
 * routed to the R5 display log.
 */
#ifndef R5_COMPAT_DRM_PRINT_H
#define R5_COMPAT_DRM_PRINT_H
#include "r5_linux_compat.h"
struct drm_device;
#define DRM_ERROR(fmt, ...) r5_dc_log(R5_LOG_ERROR, fmt, ##__VA_ARGS__)
#define DRM_WARN(fmt, ...) r5_dc_log(R5_LOG_WARN, fmt, ##__VA_ARGS__)
#define DRM_INFO(fmt, ...) r5_dc_log(R5_LOG_INFO, fmt, ##__VA_ARGS__)
#define DRM_DEBUG(fmt, ...) r5_dc_log(R5_LOG_DEBUG, fmt, ##__VA_ARGS__)
#define DRM_DEBUG_KMS DRM_DEBUG
#define DRM_DEBUG_DRIVER DRM_DEBUG
#define DRM_DEBUG_DP DRM_DEBUG
#define DRM_DEBUG_ATOMIC DRM_DEBUG
#define DRM_ERROR_RATELIMITED DRM_ERROR
#define DRM_INFO_ONCE DRM_INFO
#define drm_err(d, fmt, ...) ((void)(d), DRM_ERROR(fmt, ##__VA_ARGS__))
#define drm_warn(d, fmt, ...) ((void)(d), DRM_WARN(fmt, ##__VA_ARGS__))
#define drm_info(d, fmt, ...) ((void)(d), DRM_INFO(fmt, ##__VA_ARGS__))
#define drm_dbg(d, fmt, ...) ((void)(d), DRM_DEBUG(fmt, ##__VA_ARGS__))
#define drm_dbg_kms drm_dbg
#define drm_dbg_driver drm_dbg
#define drm_dbg_dp drm_dbg
#define drm_dbg_atomic drm_dbg
#define drm_err_once drm_err
#define drm_warn_once drm_warn
#define drm_info_once drm_info
#define drm_WARN_ON(d, c) ((void)(d), WARN_ON(c))
#define drm_WARN_ON_ONCE drm_WARN_ON
#endif
