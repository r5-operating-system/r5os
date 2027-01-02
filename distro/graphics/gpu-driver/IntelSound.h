/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef GPU_DRIVER_INTEL_SOUND_H
#define GPU_DRIVER_INTEL_SOUND_H


#include "Driver.h"


/*!	Lets the HD Audio driver send sound to the screens of the card, which runs. Without
	it the screens work as well.
*/
void intel_sound_start(const gpu_driver_card& card);
//! Before the core stops.
void intel_sound_stop();
/*!	Around the core's sleep. When the first returns, the HD Audio driver uses the card
	no more.
*/
void intel_sound_sleep();
void intel_sound_wake();


#endif	// GPU_DRIVER_INTEL_SOUND_H
