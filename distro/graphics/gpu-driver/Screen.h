/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The screens of a card whose core runs them: the node in /dev/graphics that
 * app_server finds, with the calls of r5_screen_calls.h. For the drivers whose
 * core has its screen code; the others are built without it.
 */
#ifndef GPU_DRIVER_SCREEN_H
#define GPU_DRIVER_SCREEN_H


#include "Driver.h"


extern const gpu_driver_screen kScreen;

#ifdef R5_SCREEN_TEST
struct r5_drm_screen;
/*!	Runs the function in the thread of the screens, and gives its answer. B_NO_INIT:
	nobody uses the screens.
*/
status_t gpu_screen_run(status_t (*function)(r5_drm_screen* screen, void* data),
	void* data);
#endif


#endif	// GPU_DRIVER_SCREEN_H
