/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Between the Graphics Kit and the Vulkan of the host. It gives
 * VK_RFIVE_view_surface on top of a headless surface, with the behaviour of
 * distro/mesa/wsi/wsi_common_haiku.cpp, keeps the last picture of each view,
 * counts what is made and destroyed, and can make a device go wrong.
 */
#ifndef VULKAN_SHIM_H
#define VULKAN_SHIM_H

#include "GraphicsHostKit.h"

#include <vulkan/vulkan.h>


struct shim_picture {
	uint32				width = 0;
	uint32				height = 0;
	VkFormat			format = VK_FORMAT_UNDEFINED;
	int					presents = 0;
	std::vector<uint32>	pixels;
};

// What a test may change.
struct shim_settings {
	std::atomic<bool>	noVulkan{false};
	std::atomic<bool>	pretendGPU{false};
		// the first device says that it is a GPU
	std::atomic<bool>	gpuCannotPresent{false};
	std::atomic<bool>	gpuDecodes{false};
		// its queue says that it decodes video
	std::atomic<bool>	transparent{false};
	std::atomic<int>	loseAfter{-1};
		// submits until the device is lost
	std::atomic<int>	loseGPUAfter{-1};
		// the same, for each device of the pretended GPU
	std::atomic<int>	surfaceLost{0};
		// so many presents have lost their surface
	std::atomic<int>	outOfDate{0};
		// so many times there have to be new images, without a new size
};

extern shim_settings gShim;

// What went wrong in the use of Vulkan, and 0 when nothing did.
extern std::atomic<int> gShimErrors;

shim_picture shim_get_picture(BView* view);
// Prints what is still there, and returns how much.
int shim_count_objects();

extern "C" void* shim_dlopen(const char* name, int flags) noexcept;
extern "C" void* shim_dlsym(void* library, const char* name) noexcept;


#endif	// VULKAN_SHIM_H
