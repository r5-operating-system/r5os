/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SKIA_START_CHECK_H
#define SKIA_START_CHECK_H


#include <SupportDefs.h>

class SkiaGpu;


/*!	Has the card render a small picture that nobody sees, compares it with what it has
	to be, and tells the driver (docs/design/gpu-linux-core/START-CHECKS.md). False
	when the card must not render the desktop. A card without a maker's driver is not
	checked. The device's draw thread runs. "vendor"
	and "device" say which card it is, as Vulkan does.
*/
bool start_check_card(SkiaGpu* gpu, uint32 vendor, uint32 device);

/*!	The first picture of a desktop is on the screen. */
void start_check_desktop(bool onCard, uint32 vendor, uint32 device, uid_t user);


#endif	// SKIA_START_CHECK_H
