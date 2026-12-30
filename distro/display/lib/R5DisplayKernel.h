/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The engine of libr5display for a card whose driver runs the screens in the
 * kernel, with the code of the card's maker. It passes each call to that driver
 * (r5_screen_calls.h). Register it with
 * r5_display_register_engine(&r5_display_engine_kernel), and put the open node of
 * /dev/graphics in kernelNode of struct r5_display_device. Of the host it needs
 * only the log.
 *
 * A driver makes the pictures itself. gpuAddress of struct r5_display_buffer is
 * the driver's number of the picture.
 */
#ifndef R5_DISPLAY_KERNEL_H
#define R5_DISPLAY_KERNEL_H

#include <OS.h>

#include "R5Display.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const struct r5_display_engine r5_display_engine_kernel;

/* A black picture that a screen can show, in the memory of this program. 0 or
 * an error of Haiku. */
status_t r5_display_kernel_buffer_create(int node, uint32_t width,
	uint32_t height, struct r5_display_buffer* buffer, void** _address,
	area_id* _area);
/* A screen that shows it goes black. The area is the caller's to delete. */
void r5_display_kernel_buffer_delete(int node,
	const struct r5_display_buffer* buffer);

/* Every mode of the screen on this connector, the best one first, as
 * r5_display_detect() found them. The driver takes only these. Returns how many
 * were written to modes, at most max. */
uint32_t r5_display_kernel_modes(struct r5_display* display, uint32_t connector,
	struct r5_display_mode* modes, uint32_t max);

/* The PCI numbers of the card, 0 when nothing is open. */
void r5_display_kernel_card(struct r5_display* display, uint16_t* _vendor,
	uint16_t* _device);

#ifdef __cplusplus
}
#endif

#endif /* R5_DISPLAY_KERNEL_H */
