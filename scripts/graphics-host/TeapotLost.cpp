/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * VulkanTeapot on a device that goes away. TEAPOT_LOSE names the Vulkan
 * function that says VK_ERROR_DEVICE_LOST the first time that VulkanTeapot
 * calls it. "submit" loses the third frame, and "size" the first framebuffer
 * that is made for new images while the teapot turns. The test script gives
 * the calls of VulkanWindow.cpp the names below; the kit keeps its own.
 */

#include "VulkanShim.h"

#include <stdlib.h>
#include <string.h>


static const char* sLose = getenv("TEAPOT_LOSE");
static std::atomic<int> sFrames(0);


/*!	The kit goes to a new device after a lost GPU, and gives up when
	Lavapipe itself is lost.
*/
static const bool kPretend = [] {
	gShim.pretendGPU = true;
	if (sLose != NULL && strcmp(sLose, "submit") == 0)
		gShim.loseAfter = 2;
	return true;
}();


static bool
lose(const char* name)
{
	if (sLose == NULL || strcmp(sLose, name) != 0)
		return false;
	sLose = NULL;
	printf("lost in %s after %d frames\n", name, sFrames.load());
	return true;
}


#define LOSE(call, parameters, ...) \
	extern "C" VkResult lose_##call parameters \
	{ \
		return lose(#call) ? VK_ERROR_DEVICE_LOST : call(__VA_ARGS__); \
	}

LOSE(vkAllocateMemory, (VkDevice device, const VkMemoryAllocateInfo* info,
	const VkAllocationCallbacks* allocator, VkDeviceMemory* _memory),
	device, info, allocator, _memory)
LOSE(vkBindBufferMemory, (VkDevice device, VkBuffer buffer,
	VkDeviceMemory memory, VkDeviceSize offset),
	device, buffer, memory, offset)
LOSE(vkBindImageMemory, (VkDevice device, VkImage image,
	VkDeviceMemory memory, VkDeviceSize offset),
	device, image, memory, offset)
LOSE(vkCreateBuffer, (VkDevice device, const VkBufferCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkBuffer* _buffer),
	device, info, allocator, _buffer)
LOSE(vkCreateGraphicsPipelines, (VkDevice device, VkPipelineCache cache,
	uint32_t count, const VkGraphicsPipelineCreateInfo* infos,
	const VkAllocationCallbacks* allocator, VkPipeline* _pipelines),
	device, cache, count, infos, allocator, _pipelines)
LOSE(vkCreateImage, (VkDevice device, const VkImageCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkImage* _image),
	device, info, allocator, _image)
LOSE(vkCreateImageView, (VkDevice device, const VkImageViewCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkImageView* _view),
	device, info, allocator, _view)
LOSE(vkCreatePipelineLayout, (VkDevice device,
	const VkPipelineLayoutCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkPipelineLayout* _layout),
	device, info, allocator, _layout)
LOSE(vkCreateRenderPass, (VkDevice device, const VkRenderPassCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkRenderPass* _pass),
	device, info, allocator, _pass)
LOSE(vkCreateShaderModule, (VkDevice device,
	const VkShaderModuleCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkShaderModule* _module),
	device, info, allocator, _module)
LOSE(vkMapMemory, (VkDevice device, VkDeviceMemory memory,
	VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags,
	void** _data),
	device, memory, offset, size, flags, _data)


extern "C" VkResult
lose_vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkFramebuffer* _framebuffer)
{
	if (lose("vkCreateFramebuffer") || (sFrames > 0 && lose("size")))
		return VK_ERROR_DEVICE_LOST;
	return vkCreateFramebuffer(device, info, allocator, _framebuffer);
}


extern "C" void
lose_vkCmdDrawIndexed(VkCommandBuffer commands, uint32_t indices,
	uint32_t instances, uint32_t firstIndex, int32_t vertexOffset,
	uint32_t firstInstance)
{
	if (++sFrames == 3 && sLose != NULL && strcmp(sLose, "size") == 0)
		gShim.outOfDate = 1;
	vkCmdDrawIndexed(commands, indices, instances, firstIndex, vertexOffset,
		firstInstance);
}
