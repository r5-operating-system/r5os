/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Inside the R5 DRM library: what the common part (r5_translate.c) and a
 * vendor front end (r5_translate_i915.c, r5_translate_xe.c) give each other. Not exported:
 * libdrm builds with hidden visibility, and none of these is drm_public.
 */
#ifndef R5_TRANSLATE_PRIVATE_H
#define R5_TRANSLATE_PRIVATE_H

#include <stddef.h>
#include <stdint.h>

/* One R5 GPU interface call: 0, or -1 with errno set. */
int r5_drm_call(int fd, unsigned long op, void *buf, size_t bytes);

/* errno, return -1. */
int r5_drm_fail(int err);

/* The name the error and trace lines print for the call in progress. */
void r5_drm_ioctl_named(const char *name);

/* The calls every vendor shares: VERSION, GET_CAP, GEM_CLOSE, SYNCOBJ_*,
 * PRIME_*. A front end passes those here after its own part. */
int r5_drm_ioctl_common(int fd, unsigned long request, void *arg, size_t size);

/* Step I3d: the failure of this call is the answer Linux gives on this
 * hardware (a probe): printed only with gpu_trace, not on every start. */
void r5_drm_quiet(void);

/* Step I3d: sync files (r5_translate.c). A new one, done when the ring of
 * fd's device retires sequence (0: done now), into *out; or a CPU wait
 * until the sync file syncFd is done (EINVAL when it is none, ETIME after
 * five seconds). */
int r5_drm_sync_file_new(int fd, uint64_t sequence, int32_t *out);
int r5_drm_sync_file_wait(int32_t syncFd);
/* I915_EXEC_FENCE_OUT: a sync file taken before the submit (a signalled
 * one until fill), its sequence after it, or given back when the submit
 * failed (review of boot i7d). */
int r5_drm_sync_file_reserve(int fd, int32_t *out);
void r5_drm_sync_file_fill(int32_t syncFd, int fd, uint64_t sequence);
void r5_drm_sync_file_drop(int32_t syncFd);
/* 0 when syncFd is a sync file, else EINVAL (no wait). */
int r5_drm_sync_file_check(int32_t syncFd);

/* The fence block of fd (docs/GPU-ARCHITECTURE.md, "Fence page"): 0 when
 * it says this file is not lost (no ioctl), -1 when it says GONE, there is
 * no block, or it cannot be read now: then ask the kernel. */
int r5_drm_fence_gone(int fd);

/* 1 when fd's retired jobs passed sequence (no ioctl), else 0. Only for a
 * number of one of fd's own jobs: another file's job can still be queued
 * below fd's retired (K14). */
int r5_drm_fence_done(int fd, uint64_t sequence);

/* The last sequence CS_SUBMIT returned on fd, for the sync files of
 * DMA_BUF_IOCTL_EXPORT_SYNC_FILE. Recorded by every front end. */
void r5_drm_note_submit(int fd, uint64_t sequence);

/* The real size of a buffer that PRIME_FD_TO_HANDLE imported on fd as
 * handle (BO_IMPORT's bytes). 0, or -1 when that handle is no import. */
int r5_drm_import_handle_bytes(int fd, uint32_t handle, uint64_t *bytes);

/* Which open file fd names now (its fence block and generation), so a
 * front end can tell a reused fd number from the file it knew. 0 when the
 * kernel has no fence page. One ioctl. */
uint64_t r5_drm_file_key(int fd);

/* The Intel front end (r5_translate_i915.c). R5_DRM_PASS for a call it
 * leaves to r5_drm_ioctl_common. Every driver-private number
 * (DRM_COMMAND_BASE to DRM_COMMAND_END, 0x40 to 0x9f) is answered here, so
 * no AMDGPU translation ever sees an Intel file. */
int r5_i915_ioctl(int fd, unsigned long request, void *arg, size_t size);

/* The name DRM_IOCTL_VERSION gives for an Intel file, and the version. */
#define R5_I915_DRIVER_NAME "i915"
#define R5_I915_DRIVER_DESC "R5 Intel"
#define R5_I915_VERSION_MAJOR 1
#define R5_I915_VERSION_MINOR 6

/* The front end for the cards of Intel's driver xe (r5_translate_xe.c), by the
 * same rules. r5_translate.c sends a file here whose vendor block is
 * r5_gpu_intel_xe_info. */
int r5_xe_ioctl(int fd, unsigned long request, void *arg, size_t size);

/* What Linux's xe answers to DRM_IOCTL_VERSION. */
#define R5_XE_DRIVER_NAME "xe"
#define R5_XE_DRIVER_DESC "R5 Intel xe"
#define R5_XE_VERSION_MAJOR 1
#define R5_XE_VERSION_MINOR 1

#endif
