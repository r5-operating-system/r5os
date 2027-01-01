/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and was not opened.
 * There it tells Linux's log of events what the screen code does; R5 has no such
 * log. Written from the calls in the files of i915 that are MIT.
 */
#ifndef R5_INTEL_DISPLAY_TRACE_H
#define R5_INTEL_DISPLAY_TRACE_H


/* files of i915 get these through it */
#include "intel_crtc.h"
#include "intel_display_core.h"
#include "intel_display_types.h"
#include "intel_fbc.h"


#define TRACE_1(a)			((void)(a))
#define TRACE_2(a, b)		((void)(a), (void)(b))
#define TRACE_3(a, b, c)	((void)(a), (void)(b), (void)(c))
#define TRACE_4(a, b, c, d)	((void)(a), (void)(b), (void)(c), (void)(d))

/* a pipe goes on and off, and changes its picture */
#define trace_intel_pipe_enable		TRACE_1
#define trace_intel_pipe_disable	TRACE_1
#define trace_intel_crtc_flip_done	TRACE_1
#define trace_intel_crtc_vblank_work_start	TRACE_1
#define trace_intel_crtc_vblank_work_end	TRACE_1
#define trace_intel_pipe_crc		TRACE_2
#define trace_intel_pipe_update_start	TRACE_1
#define trace_intel_pipe_update_vblank_evaded	TRACE_1
#define trace_intel_pipe_update_end	TRACE_3
#define trace_intel_pipe_scaler_update_arm(crtc, scaler, x, y, width, height) \
	(TRACE_4(crtc, scaler, x, y), TRACE_2(width, height))
#define trace_intel_plane_scaler_update_arm(plane, scaler, x, y, width, height) \
	(TRACE_4(plane, scaler, x, y), TRACE_2(width, height))
#define trace_intel_scaler_disable_arm	TRACE_2

/* planes */
#define trace_intel_plane_async_flip	TRACE_3
#define trace_intel_plane_update_noarm	TRACE_2
#define trace_intel_plane_update_arm	TRACE_2
#define trace_intel_plane_disable_arm	TRACE_2

/* a pipe that did not get its picture in time */
#define trace_intel_cpu_fifo_underrun	TRACE_2
#define trace_intel_pch_fifo_underrun	TRACE_2

/* how early a pipe reads ahead */
#define trace_intel_memory_cxsr		TRACE_3
#define trace_g4x_wm				TRACE_2
#define trace_vlv_wm				TRACE_2
#define trace_vlv_fifo_size			TRACE_4

/* the picture in a small memory of the card, and what is drawn in it */
#define trace_intel_fbc_activate	TRACE_1
#define trace_intel_fbc_deactivate	TRACE_1
#define trace_intel_fbc_nuke		TRACE_1
#define trace_intel_frontbuffer_invalidate	TRACE_3
#define trace_intel_frontbuffer_flush	TRACE_3


#endif	/* R5_INTEL_DISPLAY_TRACE_H */
