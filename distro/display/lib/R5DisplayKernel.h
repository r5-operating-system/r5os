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
 * the driver's number of the picture. Its size and the length of its rows may
 * differ from one commit to the next, as long as it fits in the memory.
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

/* The driver's name of a connector, as Linux has it: "HDMI-A-1". "" before
 * r5_display_detect(). */
const char* r5_display_kernel_name(struct r5_display* display,
	uint32_t connector);

/* Whether the driver can send HDR to that screen, as r5_display_detect() found it. */
bool r5_display_kernel_can_hdr(struct r5_display* display, uint32_t connector);

/* How many bits for a colour the last commit sends there; 0: nobody knows. */
uint32_t r5_display_kernel_depth(struct r5_display* display, uint32_t connector);

/* The number of the picture that R5_GPU_SCANOUT_MAIN gives, from the next commit
 * on, whether a screen shows it or not. */
void r5_display_kernel_set_main(struct r5_display* display, uint32_t number);

/* Waits for the start of the next blank of that screen, which the card's interrupt
 * tells. 0, or -1: it shows nothing, or the driver is going to stop. */
int r5_display_kernel_wait_blank(int node, uint32_t connector);

/* The light behind a panel, 0 to 1. 0 is the lowest that it can have, not off.
 * 0, or -1: this screen has none, or the driver refused. */
int r5_display_kernel_get_brightness(int node, uint32_t connector,
	float* brightness);
int r5_display_kernel_set_brightness(int node, uint32_t connector,
	float brightness);

/* The PCI numbers of the card, 0 when nothing is open. */
void r5_display_kernel_card(struct r5_display* display, uint16_t* _vendor,
	uint16_t* _device);

#ifdef __cplusplus
}
#endif

#endif /* R5_DISPLAY_KERNEL_H */
