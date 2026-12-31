/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The cards that a maker's own driver is on for (docs/design/GPU-LINUX-CORE.md,
 * section 16), and how a start of such a driver ended. The add-ons with a
 * maker's core, the drivers that have the screen, and Settings use this.
 */
#ifndef R5_GPU_MAKER_H
#define R5_GPU_MAKER_H


#include <SupportDefs.h>

#include "r5_gpu_cards.h"


/*	On a card that amdgpu or i915 of Linux knows (r5_gpu_cards.h) that driver is on
	without a setting, except on the families below. R5's own driver never takes such a
	card, also when the maker's does not start or "gpu false" turns it off: then the
	processor renders, and an AMD card shows the picture of the computer's firmware.
	Whether a card works is looked at in each start
	(docs/design/gpu-linux-core/START-CHECKS.md). Only two cards have run on a real
	computer: 8086:9b41 and 1002:15e7.
*/
static inline bool
r5_gpu_maker_family_is_off(uint8 family)
{
	switch (family) {
		// amdgpu leaves these to radeon, which R5 does not take over
		case R5_GPU_AMD_BEFORE_GCN:
		// no row in amdgpu
		case R5_GPU_AMD_ONLY_RADEON_HD:
		// its file cyan_skillfish_gpu_info.bin is not published
		case R5_GPU_AMD_CYAN_SKILLFISH:
		// compute cards: no screen, and nothing to render with
		case R5_GPU_AMD_ALDEBARAN:
		case R5_GPU_AMD_ARCTURUS:

		// Before Broadwell programs would share one address space, and R5 does not
		// build the Mesa drivers.
		case R5_GPU_INTEL_I830:
		case R5_GPU_INTEL_I845G:
		case R5_GPU_INTEL_I85X:
		case R5_GPU_INTEL_I865G:
		case R5_GPU_INTEL_I915G:
		case R5_GPU_INTEL_I915GM:
		case R5_GPU_INTEL_I945G:
		case R5_GPU_INTEL_I945GM:
		case R5_GPU_INTEL_I965G:
		case R5_GPU_INTEL_G33:
		case R5_GPU_INTEL_I965GM:
		case R5_GPU_INTEL_GM45:
		case R5_GPU_INTEL_G45:
		case R5_GPU_INTEL_PNV:
		case R5_GPU_INTEL_ILK:
		case R5_GPU_INTEL_SNB:
		case R5_GPU_INTEL_IVB:
		case R5_GPU_INTEL_HSW:
		case R5_GPU_INTEL_VLV:
		// Broadwell and Cherryview need Mesa's hasvk, which R5 does not build, and
		// intel_extreme cannot share a Cherryview.
		case R5_GPU_INTEL_BDW:
		case R5_GPU_INTEL_CHV:
		// Ice Lake: intel_extreme drives it as an older chip and would not see the
		// interrupts of the engines
		case R5_GPU_INTEL_ICL:
		// no driver of R5 can show the picture: no rows in intel_extreme
		case R5_GPU_INTEL_EHL:
		case R5_GPU_INTEL_RKL:
		case R5_GPU_INTEL_ADL_S:
		case R5_GPU_INTEL_MTL:
		// DG1: memory of its own, which R5's part of i915 does not give out
		case R5_GPU_INTEL_DG1:
		// Arc A is for xe, and intel_xe is in no image. So are Lunar Lake, Arc B,
		// Panther Lake and Nova Lake, which i915 does not know. Lunar Lake and Arc B
		// also have a fault in the chip whose repair has run on no real card.
		case R5_GPU_INTEL_DG2:
		case R5_GPU_INTEL_ATS:
			return true;
	}
	return false;
}


static inline const r5_gpu_card*
r5_gpu_maker_find(uint16 vendor, uint16 device)
{
	for (size_t i = 0; i < B_COUNT_OF(kR5GpuCards); i++) {
		if (kR5GpuCards[i].vendor == vendor && kR5GpuCards[i].device == device)
			return kR5GpuCards + i;
	}
	return NULL;
}


static inline uint8
r5_gpu_maker_family(uint16 vendor, uint16 device)
{
	const r5_gpu_card* card = r5_gpu_maker_find(vendor, device);
	if (card != NULL)
		return card->family;
	// amdgpu takes every other graphics card of AMD, and reads on the card itself what
	// it is. That is how it knows RDNA 3 and newer.
	return vendor == 0x1002 ? R5_GPU_AMD_DISCOVERY : R5_GPU_FAMILY_UNKNOWN;
}


/*!	Whether the maker's driver is on without a setting, for a card that is known to be
	a graphics card.
*/
static inline bool
r5_gpu_maker_is_default(uint16 vendor, uint16 device)
{
	const r5_gpu_card* card = r5_gpu_maker_find(vendor, device);
	const uint8 family = r5_gpu_maker_family(vendor, device);
	return family != R5_GPU_FAMILY_UNKNOWN && !r5_gpu_maker_family_is_off(family)
		&& (card == NULL || card->has_screen);
}


/*!	The same for a card as it is on the bus. "classBase" and "classSub" are those of
	its pci_info. A card without a number in the tables has to be a VGA card or
	"other display", as amdgpu asks for.
*/
static inline bool
r5_gpu_maker_takes(uint16 vendor, uint16 device, uint8 classBase, uint8 classSub)
{
	const uint8 kDisplay = 0x03;
	const uint8 kVga = 0x00;
	const uint8 kOther = 0x80;
	if (classBase != kDisplay || !r5_gpu_maker_is_default(vendor, device))
		return false;
	return classSub == kVga || classSub == kOther
		|| r5_gpu_maker_find(vendor, device) != NULL;
}


/*!	Whether the engines for video are on when the maker's driver is. On AMD they are on
	where R5 can check a job: VCN 2 and newer. Which films a card then plays is what the
	driver says of it.
*/
static inline bool
r5_gpu_maker_has_video(uint16 vendor, uint16 device)
{
	if (!r5_gpu_maker_is_default(vendor, device))
		return false;
	switch (r5_gpu_maker_family(vendor, device)) {
		case R5_GPU_AMD_TAHITI:
		case R5_GPU_AMD_PITCAIRN:
		case R5_GPU_AMD_VERDE:
		case R5_GPU_AMD_OLAND:
		case R5_GPU_AMD_HAINAN:
		case R5_GPU_AMD_BONAIRE:
		case R5_GPU_AMD_HAWAII:
		case R5_GPU_AMD_KAVERI:
		case R5_GPU_AMD_KABINI:
		case R5_GPU_AMD_MULLINS:
		case R5_GPU_AMD_TOPAZ:
		case R5_GPU_AMD_TONGA:
		case R5_GPU_AMD_FIJI:
		case R5_GPU_AMD_CARRIZO:
		case R5_GPU_AMD_STONEY:
		case R5_GPU_AMD_POLARIS10:
		case R5_GPU_AMD_POLARIS11:
		case R5_GPU_AMD_POLARIS12:
		case R5_GPU_AMD_VEGAM:
		case R5_GPU_AMD_VEGA10:
		case R5_GPU_AMD_VEGA12:
		case R5_GPU_AMD_VEGA20:
		// VCN 1
		case R5_GPU_AMD_RAVEN:
			return false;
	}
	return true;
}


/*	The driver that has the screen, "intel_extreme" or "radeon_hd", goes in the
	name. The file is there only when the maker's driver did not start. It has one
	line: the vendor of the card, the name of the maker's driver, and the error.
*/
#define R5_GPU_MAKER_FAILED_FILE	"/boot/system/var/log/%s-maker-failed"
#define R5_GPU_MAKER_FAILED_WRITE	"%04x %s %" B_PRId32 "\n"
#define R5_GPU_MAKER_FAILED_READ	"%x %31s %" B_SCNd32


#endif	/* R5_GPU_MAKER_H */
