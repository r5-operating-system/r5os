/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The choices that Intel's driver leaves to who builds it. Included before
 * everything else in every file of it. What is not named here is off: its own
 * tests, its checks for developers, virtual cards for guests (GVT), protected
 * films (PXP), the report after a hang, and the old way to the memory of cards
 * from before 2010 (AGP).
 */
#ifndef R5_I915_CONFIG_H
#define R5_I915_CONFIG_H


/* no card is tried that the driver itself calls unfinished */
#define CONFIG_DRM_I915_FORCE_PROBE	""

/*	Milliseconds, but the busy wait is in nanoseconds. How often the driver
	looks whether an engine still works; how long a program may keep an engine
	when another one waits, and one that calculates; its turn; how long an engine
	gets to stop; the longest that one job may take. */
#define CONFIG_DRM_I915_HEARTBEAT_INTERVAL	2500
#define CONFIG_DRM_I915_PREEMPT_TIMEOUT		640
#define CONFIG_DRM_I915_PREEMPT_TIMEOUT_COMPUTE	7500
#define CONFIG_DRM_I915_TIMESLICE_DURATION	1
#define CONFIG_DRM_I915_STOP_TIMEOUT		100
#define CONFIG_DRM_I915_REQUEST_TIMEOUT		20000
#define CONFIG_DRM_I915_MAX_REQUEST_BUSYWAIT	8000
/* how long a job waits for the fence of another driver */
#define CONFIG_DRM_I915_FENCE_TIMEOUT		10000
/* how long a separate card stays awake after a program touched its memory */
#define CONFIG_DRM_I915_USERFAULT_AUTOSUSPEND	250


/*	A function of i915_utils.c that Haiku's kernel has too. An add-on would get
	the kernel's, without a word. */
#define cancel_timer	i915_cancel_timer


#endif	/* R5_I915_CONFIG_H */
