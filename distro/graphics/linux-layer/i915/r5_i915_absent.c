/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * i915's answers for the files of it that R5 leaves out, with its screen code and
 * without. What the i915 without a screen lacks besides is in
 * no_screen/r5_i915_no_screen.c.
 */


#include "gt/intel_ggtt_gmch.h"
#include "i915_drv.h"
#include "i915_sysfs.h"
#include "i915_vgpu.h"


/*	gt/intel_ggtt_gmch.c: memory for cards from before 2010, through Linux's AGP
	code. i915 does not start such a card then. */

int
intel_ggtt_gmch_probe(struct i915_ggtt* table)
{
	return -ENODEV;
}


int
intel_ggtt_gmch_enable_hw(struct drm_i915_private* card)
{
	return -ENODEV;
}


void
intel_ggtt_gmch_flush(void)
{
}


/* i915_sysfs.c: Linux's files about a card */


void
i915_setup_sysfs(struct drm_i915_private* card)
{
}


void
i915_teardown_sysfs(struct drm_i915_private* card)
{
}


struct drm_i915_private*
kdev_minor_to_i915(struct device* entry)
{
	struct drm_minor* minor = dev_get_drvdata(entry);

	return to_i915(minor->dev);
}


/*	i915_vgpu.c: a card that is shared out to guests of a virtual machine. The rest
	of it is in i915/r5_i915_place.c. */


void
intel_vgpu_detect(struct drm_i915_private* card)
{
}


bool
intel_vgpu_active(struct drm_i915_private* card)
{
	return false;
}


void
intel_vgpu_register(struct drm_i915_private* card)
{
}


bool
intel_vgpu_has_full_ppgtt(struct drm_i915_private* card)
{
	return false;
}


bool
intel_vgpu_has_hwsp_emulation(struct drm_i915_private* card)
{
	return false;
}


bool
intel_vgpu_has_huge_gtt(struct drm_i915_private* card)
{
	return false;
}
