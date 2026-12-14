/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Which GPU a program uses, for every vendor (docs/GPU-ARCHITECTURE.md,
 * "Finding the render node"). Every driver of the R5 GPU interface
 * publishes its render nodes as /dev/gpu/<driver>/<n> and reads its
 * switches from the driver settings file of the same name. This header is
 * the one rule for picking that driver:
 *
 *   radeon_hd first, when /dev/gpu/radeon_hd/0 exists, then every other
 *   driver under /dev/gpu that has a node 0, in directory order.
 *
 * Plain C and header-only, so the same rule builds into app_server, the
 * Settings pages, the tools, the R5 DRM library and Mesa (the Vulkan WSI is
 * linked into Lavapipe, which does not load the R5 DRM library). The R5 DRM
 * library also exports it as r5_drm_render_node() for applications.
 *
 * The calls return 0, or ENOENT when there is no such GPU, ERANGE when a
 * buffer is too small, or EINVAL. On R5 these are status_t values (ENOENT
 * is B_ENTRY_NOT_FOUND). Buffers of 64 bytes for a driver name and
 * B_PATH_NAME_LENGTH for a path always fit.
 *
 * Additive: a call that shipped does not change.
 */
#ifndef _R5_GPU_NODE_H
#define _R5_GPU_NODE_H


#include <dirent.h>
#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>


/* A host test may point R5_GPU_NODE_DIR at a folder of its own. */
#ifndef R5_GPU_NODE_DIR
#define R5_GPU_NODE_DIR			"/dev/gpu"
#endif
#define R5_GPU_FIRST_DRIVER		"radeon_hd"
/* The computer's driver settings (home layout, 9 Dec 2026), and the place
 * a file had before it, read when the first is missing until R5 2027.1. */
#define R5_GPU_SETTINGS_DIR		"/boot/system/settings/kernel/drivers"
#define R5_GPU_OLD_SETTINGS_DIR	"/boot/home/config/settings/kernel/drivers"


#ifdef __cplusplus
extern "C" {
#endif


/* Copies a name into a buffer of size bytes; 0, or ERANGE when it does not
 * fit. */
static inline int
r5_gpu_copy_name(char* buffer, size_t size, const char* name)
{
	size_t length = strlen(name);
	if (length >= size)
		return ERANGE;
	memcpy(buffer, name, length + 1);
	return 0;
}


/* The index-th GPU driver in the order above (0 is the one programs use).
 * Its name goes to driver. */
static inline int
r5_gpu_driver_at(int index, char* driver, size_t driverSize)
{
	struct stat st;
	struct dirent* entry;
	DIR* dir;
	int seen = 0;
	int result = ENOENT;

	if (index < 0 || driver == NULL || driverSize == 0)
		return EINVAL;
	if (stat(R5_GPU_NODE_DIR "/" R5_GPU_FIRST_DRIVER "/0", &st) == 0) {
		if (index == 0)
			return r5_gpu_copy_name(driver, driverSize, R5_GPU_FIRST_DRIVER);
		seen = 1;
	}
	dir = opendir(R5_GPU_NODE_DIR);
	if (dir == NULL)
		return ENOENT;
	while ((entry = readdir(dir)) != NULL) {
		/* the directory, "/", a name under 64, "/0" and the end; a host
		 * test may set a longer R5_GPU_NODE_DIR (review of boot i7d) */
		char node[sizeof(R5_GPU_NODE_DIR) + 64 + 3];
		size_t length = strlen(entry->d_name);
		/* A driver name is short ("radeon_hd", "intel_extreme"); a
		 * longer entry is not a GPU driver of R5. */
		if (entry->d_name[0] == '.' || length >= 64
			|| strcmp(entry->d_name, R5_GPU_FIRST_DRIVER) == 0)
			continue;
		memcpy(node, R5_GPU_NODE_DIR "/", sizeof(R5_GPU_NODE_DIR));
		memcpy(node + sizeof(R5_GPU_NODE_DIR), entry->d_name, length);
		memcpy(node + sizeof(R5_GPU_NODE_DIR) + length, "/0", 3);
		if (stat(node, &st) != 0)
			continue;
		if (seen == index) {
			result = r5_gpu_copy_name(driver, driverSize, entry->d_name);
			break;
		}
		seen++;
	}
	closedir(dir);
	return result;
}


/* The render node programs use: its path ("/dev/gpu/<driver>/0") goes to
 * path, its driver's name to driver. driver may be NULL. ERANGE when a
 * buffer is too small. */
static inline int
r5_gpu_render_node(char* path, size_t pathSize, char* driver,
	size_t driverSize)
{
	char name[64];
	size_t length;
	int status;

	if (path == NULL || pathSize == 0)
		return EINVAL;
	status = r5_gpu_driver_at(0, name, sizeof(name));
	if (status != 0)
		return status;
	length = strlen(name);
	if (sizeof(R5_GPU_NODE_DIR) + length + 3 > pathSize)
		return ERANGE;
	if (driver != NULL && driverSize != 0) {
		status = r5_gpu_copy_name(driver, driverSize, name);
		if (status != 0)
			return status;
	}
	memcpy(path, R5_GPU_NODE_DIR "/", sizeof(R5_GPU_NODE_DIR));
	memcpy(path + sizeof(R5_GPU_NODE_DIR), name, length);
	memcpy(path + sizeof(R5_GPU_NODE_DIR) + length, "/0", 3);
	return 0;
}


/* The driver whose settings hold the GPU switches: the render node's, or
 * radeon_hd when there is no render node (what every program read before
 * the second vendor). Never fails; driverSize is at least 64. */
static inline void
r5_gpu_settings_driver(char* driver, size_t driverSize)
{
	if (driver == NULL || driverSize == 0)
		return;
	if (r5_gpu_driver_at(0, driver, driverSize) != 0)
		r5_gpu_copy_name(driver, driverSize, R5_GPU_FIRST_DRIVER);
}


#ifdef __cplusplus
}
#endif


#endif	/* _R5_GPU_NODE_H */
