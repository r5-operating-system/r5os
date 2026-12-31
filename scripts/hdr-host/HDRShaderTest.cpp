/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs the shader of a screen in HDR (distro/app_server/compositor/hdr.comp) on this
 * computer's Vulkan and compares each number with BT.2087 and SMPTE ST 2084 in double
 * precision. Run by scripts/test-hdr-shader.sh.
 */


#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>

#include "compositor_shaders.h"


#define CHECK(call) \
	do { \
		if ((call) != VK_SUCCESS) { \
			fprintf(stderr, "failed: %s\n", #call); \
			exit(1); \
		} \
	} while (false)

static const uint32_t kWidth = 259;		// not a whole number of groups
static const uint32_t kHeight = 256;
static const uint32_t kStride = 272;
static const uint32_t kUntouched = 0x12345678;

struct hdr_rect {
	uint32_t	x, y, width, height, sourceStride, targetStride;
	float		white;
};

struct host_buffer {
	VkBuffer		buffer;
	VkDeviceMemory	memory;
	uint32_t*		pixels;
};


static host_buffer
make_buffer(VkPhysicalDevice physical, VkDevice device)
{
	host_buffer made;
	VkBufferCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = kStride * kHeight * 4;
	info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	CHECK(vkCreateBuffer(device, &info, NULL, &made.buffer));
	VkMemoryRequirements needs;
	vkGetBufferMemoryRequirements(device, made.buffer, &needs);
	VkPhysicalDeviceMemoryProperties memory;
	vkGetPhysicalDeviceMemoryProperties(physical, &memory);
	const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
		| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VkMemoryAllocateInfo allocate = {};
	allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocate.allocationSize = needs.size;
	for (uint32_t i = 0; i < memory.memoryTypeCount; i++) {
		if ((needs.memoryTypeBits & (1u << i)) != 0
			&& (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
			allocate.memoryTypeIndex = i;
			break;
		}
	}
	CHECK(vkAllocateMemory(device, &allocate, NULL, &made.memory));
	CHECK(vkBindBufferMemory(device, made.buffer, made.memory, 0));
	CHECK(vkMapMemory(device, made.memory, 0, VK_WHOLE_SIZE, 0,
		(void**)&made.pixels));
	return made;
}


static double
srgb_to_light(uint32_t value)
{
	const double v = value / 255.0;
	return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}


static double
light_to_pq(double light)
{
	const double y = pow(light / 10000.0, 2610.0 / 16384.0);
	return pow((3424.0 / 4096.0 + 2413.0 / 128.0 * y)
		/ (1.0 + 2392.0 / 128.0 * y), 2523.0 / 32.0);
}


int
main()
{
	VkApplicationInfo app = {};
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.apiVersion = VK_API_VERSION_1_1;
	VkInstanceCreateInfo instanceInfo = {};
	instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceInfo.pApplicationInfo = &app;
	VkInstance instance;
	CHECK(vkCreateInstance(&instanceInfo, NULL, &instance));
	uint32_t count = 1;
	VkPhysicalDevice physical;
	if (vkEnumeratePhysicalDevices(instance, &count, &physical) < VK_SUCCESS
		|| count == 0) {
		fprintf(stderr, "no vulkan device\n");
		return 1;
	}
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(physical, &properties);

	const float priority = 1.0f;
	VkDeviceQueueCreateInfo queueInfo = {};
	queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queueInfo.queueCount = 1;
	queueInfo.pQueuePriorities = &priority;
	VkDeviceCreateInfo deviceInfo = {};
	deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceInfo.queueCreateInfoCount = 1;
	deviceInfo.pQueueCreateInfos = &queueInfo;
	VkDevice device;
	CHECK(vkCreateDevice(physical, &deviceInfo, NULL, &device));
	VkQueue queue;
	vkGetDeviceQueue(device, 0, 0, &queue);

	host_buffer source = make_buffer(physical, device);
	host_buffer target = make_buffer(physical, device);

	VkDescriptorSetLayoutBinding bindings[2] = {};
	for (uint32_t i = 0; i < 2; i++) {
		bindings[i].binding = i;
		bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	}
	VkDescriptorSetLayoutCreateInfo setInfo = {};
	setInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	setInfo.bindingCount = 2;
	setInfo.pBindings = bindings;
	VkDescriptorSetLayout setLayout;
	CHECK(vkCreateDescriptorSetLayout(device, &setInfo, NULL, &setLayout));
	VkPushConstantRange range = {};
	range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	range.size = sizeof(hdr_rect);
	VkPipelineLayoutCreateInfo layoutInfo = {};
	layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layoutInfo.setLayoutCount = 1;
	layoutInfo.pSetLayouts = &setLayout;
	layoutInfo.pushConstantRangeCount = 1;
	layoutInfo.pPushConstantRanges = &range;
	VkPipelineLayout layout;
	CHECK(vkCreatePipelineLayout(device, &layoutInfo, NULL, &layout));
	VkShaderModuleCreateInfo shaderInfo = {};
	shaderInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	shaderInfo.codeSize = sizeof(kHdrSpirv);
	shaderInfo.pCode = kHdrSpirv;
	VkShaderModule shader;
	CHECK(vkCreateShaderModule(device, &shaderInfo, NULL, &shader));
	VkComputePipelineCreateInfo pipelineInfo = {};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
	pipelineInfo.stage.sType
		= VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
	pipelineInfo.stage.module = shader;
	pipelineInfo.stage.pName = "main";
	pipelineInfo.layout = layout;
	VkPipeline pipeline;
	CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo,
		NULL, &pipeline));

	VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 };
	VkDescriptorPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.maxSets = 1;
	poolInfo.poolSizeCount = 1;
	poolInfo.pPoolSizes = &size;
	VkDescriptorPool pool;
	CHECK(vkCreateDescriptorPool(device, &poolInfo, NULL, &pool));
	VkDescriptorSetAllocateInfo setAllocate = {};
	setAllocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	setAllocate.descriptorPool = pool;
	setAllocate.descriptorSetCount = 1;
	setAllocate.pSetLayouts = &setLayout;
	VkDescriptorSet set;
	CHECK(vkAllocateDescriptorSets(device, &setAllocate, &set));
	VkDescriptorBufferInfo infos[2] = {
		{ source.buffer, 0, VK_WHOLE_SIZE }, { target.buffer, 0, VK_WHOLE_SIZE }
	};
	VkWriteDescriptorSet writes[2] = {};
	for (uint32_t i = 0; i < 2; i++) {
		writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[i].dstSet = set;
		writes[i].dstBinding = i;
		writes[i].descriptorCount = 1;
		writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		writes[i].pBufferInfo = &infos[i];
	}
	vkUpdateDescriptorSets(device, 2, writes, 0, NULL);

	VkCommandPoolCreateInfo commandPoolInfo = {};
	commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	VkCommandPool commandPool;
	CHECK(vkCreateCommandPool(device, &commandPoolInfo, NULL, &commandPool));

	// every grey in column 0, the rest any colour; the top byte is not alpha
	srand(1);
	for (uint32_t i = 0; i < kStride * kHeight; i++) {
		const uint32_t row = i / kStride;
		source.pixels[i] = i % kStride == 0 ? row * 0x010101u
			: ((uint32_t)rand() << 16) ^ (uint32_t)rand();
	}

	const float whites[] = { 100, 203, 400, 1000 };
	int failures = 0;
	double worst = 0;
	for (float white : whites) {
		for (uint32_t i = 0; i < kStride * kHeight; i++)
			target.pixels[i] = kUntouched;
		// the second one leaves an edge that must stay as it was
		const bool part = white == 400;
		const hdr_rect rect = { part ? 5u : 0u, part ? 9u : 0u,
			part ? 101u : kWidth, part ? 77u : kHeight, kStride, kStride, white };

		VkCommandBufferAllocateInfo allocate = {};
		allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocate.commandPool = commandPool;
		allocate.commandBufferCount = 1;
		VkCommandBuffer commands;
		CHECK(vkAllocateCommandBuffers(device, &allocate, &commands));
		VkCommandBufferBeginInfo begin = {};
		begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		CHECK(vkBeginCommandBuffer(commands, &begin));
		vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
		vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout,
			0, 1, &set, 0, NULL);
		vkCmdPushConstants(commands, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
			sizeof(rect), &rect);
		vkCmdDispatch(commands, (rect.width + 15) / 16, (rect.height + 15) / 16,
			1);
		CHECK(vkEndCommandBuffer(commands));
		VkSubmitInfo submit = {};
		submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submit.commandBufferCount = 1;
		submit.pCommandBuffers = &commands;
		CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
		CHECK(vkQueueWaitIdle(queue));

		for (uint32_t i = 0; i < kStride * kHeight; i++) {
			const uint32_t x = i % kStride;
			const uint32_t y = i / kStride;
			const uint32_t got = target.pixels[i];
			if (x < rect.x || x >= rect.x + rect.width || y < rect.y
				|| y >= rect.y + rect.height) {
				if (got != kUntouched)
					failures++;
				continue;
			}
			const double r = srgb_to_light(source.pixels[i] >> 16 & 0xff);
			const double g = srgb_to_light(source.pixels[i] >> 8 & 0xff);
			const double b = srgb_to_light(source.pixels[i] & 0xff);
			const double light[3] = {
				0.6274039 * r + 0.3292830 * g + 0.0433131 * b,
				0.0690973 * r + 0.9195404 * g + 0.0113623 * b,
				0.0163914 * r + 0.0880133 * g + 0.8955953 * b
			};
			bool good = got >> 30 == 3;
			for (int c = 0; c < 3; c++) {
				// red is in the lowest bits
				const double off = fabs((got >> (10 * c) & 0x3ff)
					- light_to_pq(light[c] * white) * 1023.0);
				worst = fmax(worst, off);
				good = good && off <= 1.0;
			}
			if (!good)
				failures++;
		}
	}
	printf("hdr shader on %s: %d wrong, largest difference %.3f of 1023\n",
		properties.deviceName, failures, worst);
	return failures == 0 ? 0 : 1;
}
