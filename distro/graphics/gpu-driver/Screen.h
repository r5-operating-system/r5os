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


#endif	// GPU_DRIVER_SCREEN_H
