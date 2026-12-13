/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 */

#include "GPUNode.h"

#include <dirent.h>
#include <driver_settings.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>


static pthread_once_t sOnce = PTHREAD_ONCE_INIT;
static char sDriver[B_FILE_NAME_LENGTH] = "radeon_hd";
static char sPath[B_PATH_NAME_LENGTH] = "/dev/gpu/radeon_hd/0";


static void
find_node()
{
	struct stat st;
	if (stat("/dev/gpu/radeon_hd/0", &st) == 0)
		return;
	DIR* gpu = opendir("/dev/gpu");
	if (gpu == NULL)
		return;
	struct dirent* entry;
	while ((entry = readdir(gpu)) != NULL) {
		if (entry->d_name[0] == '.')
			continue;
		char node[B_PATH_NAME_LENGTH];
		snprintf(node, sizeof(node), "/dev/gpu/%s/0", entry->d_name);
		if (stat(node, &st) == 0) {
			strlcpy(sDriver, entry->d_name, sizeof(sDriver));
			strlcpy(sPath, node, sizeof(sPath));
			break;
		}
	}
	closedir(gpu);
}


/*static*/ const char*
GPUNode::Driver()
{
	pthread_once(&sOnce, find_node);
	return sDriver;
}


/*static*/ const char*
GPUNode::Path()
{
	pthread_once(&sOnce, find_node);
	return sPath;
}


/*static*/ bool
GPUNode::IsAmd()
{
	return strcmp(Driver(), "radeon_hd") == 0;
}


/*static*/ const char*
GPUNode::VulkanName()
{
	if (IsAmd())
		return "radv";
	if (strcmp(Driver(), "intel_extreme") == 0)
		return "anv";
	return "gpu";
}


/*static*/ bool
GPUNode::NamedTrue(const char* name)
{
	void* handle = load_driver_settings(Driver());
	if (handle == NULL)
		return false;
	bool named = get_driver_parameter(handle, name, NULL, "") != NULL;
	bool value = named
		&& get_driver_boolean_parameter(handle, name, false, true);
	unload_driver_settings(handle);
	return value;
}
