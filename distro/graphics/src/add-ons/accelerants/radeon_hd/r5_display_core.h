/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * radeon_hd: the display through AMD Display Core, opt-in
 * ("display_core true"). docs/DISPLAY-CORE.md.
 */
#ifndef R5_DISPLAY_CORE_H
#define R5_DISPLAY_CORE_H

#include <SupportDefs.h>

/* Called once at the end of the primary accelerant's start. Does nothing
 * unless the setting is on and the GPU has a DCN display engine. */
status_t r5_display_core_start();
void r5_display_core_uninit();

/* The hooks that Display Core has: the R5 display outputs
 * (r5_display_outputs.h) for app_server's further screens, the retrace
 * semaphore, the pointer, and B_SET_DPMS_MODE with B_DPMS_MODE. NULL when
 * Display Core does not run. */
void* r5_display_core_output_hook(uint32 feature);

/* Whether it shows the main screen. */
bool r5_display_core_runs();

#endif
