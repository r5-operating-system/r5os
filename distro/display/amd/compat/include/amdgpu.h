/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 stand-in for amdgpu.h. Display Core reaches only two things through the
 * amdgpu device: the AtomBIOS interpreter (bios/command_table*.c) and the DRM
 * device for its log (core/dc.c). R5's display layer passes a struct
 * amdgpu_device of this shape as Display Core's driver context; the AtomBIOS
 * calls go to the R5 host (r5_dm_atom.c).
 */
#ifndef R5_COMPAT_AMDGPU_H
#define R5_COMPAT_AMDGPU_H
#include "r5_linux_compat.h"
#include <drm/drm_device.h>

struct atom_context;

struct amdgpu_mode_info {
	struct atom_context *atom_context;
};

struct amdgpu_device {
	struct drm_device ddev;
	struct amdgpu_mode_info mode_info;
};

static inline struct drm_device *adev_to_drm(struct amdgpu_device *adev)
{
	return &adev->ddev;
}

int amdgpu_atom_execute_table(struct atom_context *ctx, int index,
	uint32_t *params, int params_size);
bool amdgpu_atom_parse_cmd_header(struct atom_context *ctx, int index,
	uint8_t *frev, uint8_t *crev);
#endif
