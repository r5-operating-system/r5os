/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The choices that Intel's driver xe leaves to who builds it. Included before
 * everything else in every file of it. What is not named here is off: its screen
 * code, its own tests, its checks for developers, guests in a virtual machine, the
 * memory of a program as a buffer of the card, the report after a hang, and its
 * settings and counters as files of Linux.
 */
#ifndef R5_XE_CONFIG_H
#define R5_XE_CONFIG_H


#include <r5_kunit.h>
#include <r5_xe_names.h>


/* no card is tried that the driver itself calls unfinished */
#define CONFIG_DRM_XE_FORCE_PROBE	""

/*	How long, in milliseconds, a job may run, and the most that a program may ask
	for; then in microseconds how long an engine may take to let another job go
	first, and the turn of each job. The first two are the time of R5's own drivers
	(r5_i915_config.h). */
#define CONFIG_DRM_XE_JOB_TIMEOUT_MAX	10000
#define CONFIG_DRM_XE_JOB_TIMEOUT_MIN	1
#define CONFIG_DRM_XE_TIMESLICE_MAX		10000000
#define CONFIG_DRM_XE_TIMESLICE_MIN		1
#define CONFIG_DRM_XE_PREEMPT_TIMEOUT	640000
#define CONFIG_DRM_XE_PREEMPT_TIMEOUT_MAX	10000000
#define CONFIG_DRM_XE_PREEMPT_TIMEOUT_MIN	1


struct xe_device;
struct xe_gt;
struct xe_hw_engine;

/* a fault of which no free file says which chips have it (xe/xe_wa_oob.rules) */
static inline bool
r5_xe_not_known(const struct xe_device* xe, const struct xe_gt* gt,
	const struct xe_hw_engine* engine)
{
	return false;
}


/* a fault that does not matter for the chips that R5 takes, or for what R5 does with
	them (xe/xe_wa_oob.rules) */
static inline bool
r5_xe_not_needed(const struct xe_device* xe, const struct xe_gt* gt,
	const struct xe_hw_engine* engine)
{
	return false;
}


#endif	/* R5_XE_CONFIG_H */
