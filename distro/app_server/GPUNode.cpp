/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 */

#include "GPUNode.h"

#include <driver_settings.h>
#include <pthread.h>
#include <string.h>

#include <r5_gpu_node.h>


static pthread_once_t sOnce = PTHREAD_ONCE_INIT;
static char sDriver[64] = R5_GPU_FIRST_DRIVER;
static char sPath[B_PATH_NAME_LENGTH] = R5_GPU_NODE_DIR "/" R5_GPU_FIRST_DRIVER "/0";


// The one rule of r5_gpu_node.h, shared with Mesa, the R5 DRM library and
// the tools: radeon_hd first, then the first other driver with a node 0.
static void
find_node()
{
	char path[B_PATH_NAME_LENGTH];
	char driver[64];
	if (r5_gpu_render_node(path, sizeof(path), driver, sizeof(driver)) != 0)
		return;
	strlcpy(sDriver, driver, sizeof(sDriver));
	strlcpy(sPath, path, sizeof(sPath));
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
	return strcmp(Driver(), R5_GPU_FIRST_DRIVER) == 0;
}


/*static*/ bool
GPUNode::IsIntel()
{
	return strcmp(Driver(), "intel_extreme") == 0;
}


/*static*/ const char*
GPUNode::VulkanName()
{
	if (IsAmd())
		return "radv";
	if (IsIntel())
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
