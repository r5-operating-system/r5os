/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The radeon_hd settings file, read the way the kernel driver reads it.
 *
 * Userland must not use load_driver_settings("radeon_hd"): that looks in
 * B_USER_SETTINGS_DIRECTORY, which is the person's own home when the
 * program runs as a standard account, and not the file the driver reads.
 * The file in the administrator's home comes first; when it does not exist,
 * the one in /boot/system is read. Mesa's EGL and Zink code and
 * r5-gl-test choose the file the same way.
 *
 * Read the values with get_driver_boolean_parameter() and
 * get_driver_parameter(), and close the handle with unload_driver_settings().
 */

#ifndef R5_GPU_SETTINGS_H
#define R5_GPU_SETTINGS_H

#include <driver_settings.h>
#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>


#define R5_GPU_SETTINGS_HOME \
	"/boot/home/config/settings/kernel/drivers/radeon_hd"
#define R5_GPU_SETTINGS_SYSTEM \
	"/boot/system/settings/kernel/drivers/radeon_hd"


/* The file to read; NULL when neither exists. */
static inline const char*
r5_gpu_settings_path(void)
{
	static const char* const kPaths[] = {
		R5_GPU_SETTINGS_HOME,
		R5_GPU_SETTINGS_SYSTEM
	};
	size_t i;
	for (i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); i++) {
		struct stat st;
		if (stat(kPaths[i], &st) == 0 || errno != ENOENT)
			return kPaths[i];
	}
	return NULL;
}


/* NULL when neither file exists or the file cannot be read. */
static inline void*
r5_gpu_settings_load(void)
{
	const char* path = r5_gpu_settings_path();
	return path != NULL ? load_driver_settings(path) : NULL;
}


#endif /* R5_GPU_SETTINGS_H */
