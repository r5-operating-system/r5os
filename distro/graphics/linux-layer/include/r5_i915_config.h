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
	gets to stop. */
#define CONFIG_DRM_I915_HEARTBEAT_INTERVAL	2500
#define CONFIG_DRM_I915_PREEMPT_TIMEOUT		640
#define CONFIG_DRM_I915_PREEMPT_TIMEOUT_COMPUTE	7500
#define CONFIG_DRM_I915_TIMESLICE_DURATION	1
#define CONFIG_DRM_I915_STOP_TIMEOUT		100
/*	Off: i915 would also count the time that a job waits behind others.
	i915/r5_i915_jobs.c has R5's own limit. */
#define CONFIG_DRM_I915_REQUEST_TIMEOUT		0
#define CONFIG_DRM_I915_MAX_REQUEST_BUSYWAIT	8000
/*	How long a job waits for a fence that is not i915's own; 0 is without an end.
	R5's jobs wait for those of other programs with such fences
	(i915/r5_i915.c), and each of those jobs has an end. */
#define CONFIG_DRM_I915_FENCE_TIMEOUT		0
/* how long a separate card stays awake after a program touched its memory */
#define CONFIG_DRM_I915_USERFAULT_AUTOSUSPEND	250


/*	The layer counts who uses the card. Without this i915 takes some uses without
	counting them, and gives them all back. */
#define CONFIG_PM	1

/*	i915 asks the rest of Linux only one thing about sleep: whether the card loses
	its power (i915/r5_i915.c). The engines ask in the words of the kernel, and the
	screens in those of ACPI. */
#define CONFIG_SUSPEND	1
#define CONFIG_PM_SLEEP	1
extern int r5_i915_sleep_target;
#undef pm_suspend_target_state
#define pm_suspend_target_state	r5_i915_sleep_target
#define CONFIG_ACPI_SLEEP	1
#define ACPI_STATE_S0	0
#define ACPI_STATE_S3	3
#define acpi_target_system_state() \
	(r5_i915_sleep_target == PM_SUSPEND_MEM ? ACPI_STATE_S3 : ACPI_STATE_S0)

/*	A function of i915_utils.c that Haiku's kernel has too. An add-on would get
	the kernel's, without a word. */
#define cancel_timer	i915_cancel_timer


/*	With R5_I915_SCREEN the core has the screens and the whole card. Without it R5's
	driver of the screen keeps them, and the rest of this file is about that. */
#ifdef R5_I915_SCREEN
#	include "r5_i915_screen.h"
#else

/*	The interrupt of the card and the right to choose it belong to R5's driver of
	the screen. i915 only writes in the log that it did not get a message. */
#undef pci_enable_msi
#undef pci_disable_msi
#define pci_enable_msi(card)	({ (void)(card); -ENODEV; })
#define pci_disable_msi(card)	((void)(card))

/*	i915 wants the table of addresses combined for writing on some cards. R5's
	driver of the screen has the same registers and that table uncached, and the
	kernel gives a page only one kind. The windows on a card's own memory, which
	also ask for this, are not there on the cards that R5 starts. */
#include <linux/io.h>
#undef ioremap_wc
#define ioremap_wc(address, bytes)	ioremap(address, bytes)

/*	i915 asks here that no other driver uses the card's window on its memory,
	between looking at the card and starting it. The window stays with R5's driver
	of the screen, so here i915 is told that it has none
	(i915/r5_i915_place.c). */
#include <linux/aperture.h>

int r5_i915_leave_window(struct pci_dev* card);
#define aperture_remove_conflicting_pci_devices(card, name) \
	r5_i915_leave_window(card)

#endif	/* R5_I915_SCREEN */


#endif	/* R5_I915_CONFIG_H */
