/*
 * Copyright 2004-2008, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _KERNEL_DEVICE_MANAGER_H
#define _KERNEL_DEVICE_MANAGER_H


#include <device_manager.h>
#include <lock.h>

struct kernel_args;


#ifdef __cplusplus
extern "C" {
#endif

void legacy_driver_add_preloaded(struct kernel_args *args);

status_t device_manager_probe(const char *path, uint32 updateCycle);
status_t device_manager_init(struct kernel_args *args);
status_t device_manager_init_post_modules(struct kernel_args *args);

recursive_lock* device_manager_get_lock();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The device tree's part of a sleep (r5_sleep.cpp). An entry keeps its driver
// initialized until it is released.
struct driver_module_info;

typedef struct r5_sleep_driver {
	struct device_node*			node;
	const char*					name;
	struct driver_module_info*	module;
	void*						data;
	bool						asleep;
	bool						stuck;
		// a call into it never returned: it stays initialized for good
} r5_sleep_driver;

status_t r5_sleep_lock_drivers(char* reason, size_t size);
	// The device tree's lock, for the sleep checks that look at it: taken
	// here with a limit, they do not wait for it.
void r5_sleep_unlock_drivers(void);
status_t r5_sleep_check_drivers(char* reason, size_t size);
	// can every driver in the tree sleep? The first that cannot is the reason.
status_t r5_sleep_collect_drivers(r5_sleep_driver** _drivers, int32* _count,
	uint32* _generation, char* reason, size_t size);
	// the drivers with something to do, children before their parents
void r5_sleep_release_drivers(r5_sleep_driver* drivers, int32 count);
uint32 r5_sleep_driver_generation(void);
	// counts every driver that was initialized since the start
// SPDX-SnippetEnd

#ifdef __cplusplus
}
#endif

#endif	/* _KERNEL_DEVICE_MANAGER_H */
