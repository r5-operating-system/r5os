/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * The one table of GPUs the Intel render backend knows, and its register
 * access. A device joins the table only after a trace of Linux on that
 * device (docs/design/INTEL-GPU-PLAN.md, step T).
 */


#include "intel_gpu.h"

#include "driver.h"
#include "r5_gpu.h"
#include "r5_gpu_checks.h"
#include "r5_gpu_maker.h"

#include <driver_settings.h>


static const intel_gpu_device kIntelGpuDevices[] = {
	// Comet Lake GT2, graphics version 9 (i915 pciids.h INTEL_CML_GT2_IDS).
	// Traced under Linux on 11 Dec 2026.
	// I2b: Comet Lake has an LLC (i915 GEN9_FEATURES .has_llc). Not
	// release-supported: every GPU switch stays opt-in. The CS timestamp
	// runs from the 24 MHz crystal of a non-LP Gen 9
	// (gt/intel_gt_clock_utils.c gen9_read_clock_frequency()); with the
	// X1's CTC_MODE 0x4 that is 12 MHz, as i915_engine_info said.
	{ 0x9b41, 9, "Comet Lake GT2",
		INTEL_GPU_ENGINE_RCS | INTEL_GPU_ENGINE_BCS | INTEL_GPU_ENGINE_VCS0
			| INTEL_GPU_ENGINE_VECS0,
		R5_GPU_INTEL_PLATFORM_COMETLAKE, true, R5_GPU_LEVEL_BOOTABLE,
		24000000 },
};


/* One GPU switch of the intel_extreme settings, by the rule of
 * r5_gpu_checks.h that radeon_hd follows too: "gpu false" turns it off, a
 * named value wins, otherwise it is on only when this device's row is
 * R5_GPU_LEVEL_RELEASE ("From opt-in to default",
 * docs/GPU-ARCHITECTURE.md). No Intel row is release-supported, so every
 * switch stays opt-in. On a card that Intel's own driver is the default for,
 * every switch is off, whatever the settings say (r5_gpu_maker.h): never both,
 * and no step back to this one. settings may be NULL (no file). Usable before
 * r5_gpu_set_level(), from the accelerant's device setup too. */
int
intel_gpu_switch(void* settings, uint16 deviceID, const char* name)
{
	if (r5_gpu_maker_is_default(0x8086, deviceID))
		return 0;
	const intel_gpu_device* device = intel_gpu_find_device(deviceID);
	uint32 level = device != NULL ? device->r5_level : R5_GPU_LEVEL_NONE;
	int optOut = settings != NULL
		&& !get_driver_boolean_parameter(settings, "gpu", true, true);
	int named = -1;
	if (settings != NULL) {
		// Named when the two possible defaults give different answers.
		bool ifOff = get_driver_boolean_parameter(settings, name, false,
			true);
		bool ifOn = get_driver_boolean_parameter(settings, name, true, true);
		if (ifOff == ifOn)
			named = ifOn ? 1 : 0;
	}
	return r5_gpu_switch(level, optOut, named);
}


const intel_gpu_device*
intel_gpu_find_device(uint16 deviceID)
{
	for (size_t i = 0; i < B_COUNT_OF(kIntelGpuDevices); i++) {
		if (kIntelGpuDevices[i].device_id == deviceID)
			return &kIntelGpuDevices[i];
	}
	return NULL;
}


uint32
intel_gpu_read(intel_gpu& gpu, uint32 reg)
{
	return read32(*gpu.info, reg);
}


void
intel_gpu_write(intel_gpu& gpu, uint32 reg, uint32 value)
{
	write32(*gpu.info, reg, value);
}


bool
intel_gpu_wait(intel_gpu& gpu, uint32 reg, uint32 mask, uint32 value,
	bigtime_t timeout, uint32* _last)
{
	bigtime_t end = system_time() + timeout;
	uint32 current;
	while (true) {
		current = intel_gpu_read(gpu, reg);
		if ((current & mask) == value)
			break;
		if (system_time() > end) {
			// one last read, as Linux's __wait_for() does
			current = intel_gpu_read(gpu, reg);
			if ((current & mask) == value)
				break;
			if (_last != NULL)
				*_last = current;
			return false;
		}
		spin(2);
	}
	if (_last != NULL)
		*_last = current;
	return true;
}
