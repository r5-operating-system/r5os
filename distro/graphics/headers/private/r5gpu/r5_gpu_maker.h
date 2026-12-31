/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The cards that a maker's own driver draws on (docs/design/GPU-LINUX-CORE.md,
 * section 16), and how a start of such a driver ended. The add-ons with a
 * maker's core, the drivers that have the screen, and Settings use this.
 */
#ifndef R5_GPU_MAKER_H
#define R5_GPU_MAKER_H


#include <SupportDefs.h>


/*	A card on which a maker's driver was tried. When "is_default" is true it is on
	there without a setting, and R5's own driver never takes that card, also when the
	maker's does not start or "gpu false" turns it off: then the processor renders, and
	an AMD card shows the picture of the computer's firmware. "has_video" says
	whether the engine for video is on when the maker's driver is. The owner decides
	both for each card after a test stick.
*/
struct r5_gpu_tested_card {
	uint16		vendor;
	uint16		device;
	bool		is_default;
	bool		has_video;
};

static const r5_gpu_tested_card kR5TestedCards[] = {
	// Comet Lake GT2: the desktop, 3D and films, 29 Dec 2026 (CHANGELOG.md)
	{ 0x8086, 0x9b41, true, true },
	// Barcelo, with the screens: the desktop with flips, and films, 30 Dec 2026
	{ 0x1002, 0x15e7, true, true },
};


static inline const r5_gpu_tested_card*
r5_gpu_maker_find(uint16 vendor, uint16 device)
{
	for (size_t i = 0; i < B_COUNT_OF(kR5TestedCards); i++) {
		if (kR5TestedCards[i].vendor == vendor
			&& kR5TestedCards[i].device == device) {
			return kR5TestedCards + i;
		}
	}
	return NULL;
}


static inline bool
r5_gpu_maker_is_default(uint16 vendor, uint16 device)
{
	const r5_gpu_tested_card* card = r5_gpu_maker_find(vendor, device);
	return card != NULL && card->is_default;
}


static inline bool
r5_gpu_maker_has_video(uint16 vendor, uint16 device)
{
	const r5_gpu_tested_card* card = r5_gpu_maker_find(vendor, device);
	return card != NULL && card->has_video;
}


/*	The driver that has the screen, "intel_extreme" or "radeon_hd", goes in the
	name. The file is there only when the maker's driver did not start. It has one
	line: the vendor of the card, the name of the maker's driver, and the error.
*/
#define R5_GPU_MAKER_FAILED_FILE	"/boot/system/var/log/%s-maker-failed"
#define R5_GPU_MAKER_FAILED_WRITE	"%04x %s %" B_PRId32 "\n"
#define R5_GPU_MAKER_FAILED_READ	"%x %31s %" B_SCNd32


#endif	/* R5_GPU_MAKER_H */
