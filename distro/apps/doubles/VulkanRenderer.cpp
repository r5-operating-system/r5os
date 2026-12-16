/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the Vulkan side. The instance, the R5 view surface, the choice
 * of device and the swapchain follow WavePebble 3D
 * (distro/apps/pebble3d/Renderer.cpp) and VulkanTeapot --window. New here:
 * libvulkan is opened with dlopen() (as r5-wsi-test does), one pipeline of
 * instanced quads, and the atlas as one texture. FIFO: the board is still
 * most of the time, and a frame is only drawn when something moves.
 */


#ifndef VK_USE_PLATFORM_VIEW_RFIVE
#define VK_USE_PLATFORM_VIEW_RFIVE
#endif
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_r5.h>

#include "VulkanRenderer.h"

#include <Bitmap.h>
#include <View.h>

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Atlas.h"
#include "doubles_spv.h"


namespace {

const int kFramesInFlight = 2;
const int kMaxImages = 4;
const uint32 kMaxQuads = 8192;
const VkDeviceSize kInstanceSize = kMaxQuads * sizeof(Quad);
const VkDeviceSize kAtlasBytes = (VkDeviceSize)Atlas::kSize * Atlas::kSize * 4;

static_assert(sizeof(Quad) == 64, "Quad is four vec4");


struct Frame {
	VkCommandBuffer	commands;
	VkFence			done;
	VkSemaphore		imageReady;
	VkBuffer		instances;
	VkDeviceMemory	instanceMemory;
	void*			mapped;
};


/* Same order as vkcube, VulkanTeapot and WavePebble 3D: discrete,
 * integrated, virtual, CPU. */
int
device_rank(VkPhysicalDeviceType type)
{
	switch (type) {
		case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
			return 5;
		case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
			return 4;
		case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
			return 3;
		case VK_PHYSICAL_DEVICE_TYPE_CPU:
			return 2;
		case VK_PHYSICAL_DEVICE_TYPE_OTHER:
			return 1;
		default:
			return -1;
	}
}


}	// namespace


// The Vulkan calls Doubles uses, loaded from libvulkan at run time.
#define DOUBLES_INSTANCE_CALLS(X) \
	X(DestroyInstance) \
	X(EnumeratePhysicalDevices) \
	X(GetPhysicalDeviceProperties) \
	X(GetPhysicalDeviceQueueFamilyProperties) \
	X(GetPhysicalDeviceMemoryProperties) \
	X(GetPhysicalDeviceSurfaceSupportKHR) \
	X(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
	X(GetPhysicalDeviceSurfaceFormatsKHR) \
	X(GetPhysicalDeviceSurfacePresentModesKHR) \
	X(DestroySurfaceKHR) \
	X(CreateDevice) \
	X(GetDeviceProcAddr)

#define DOUBLES_DEVICE_CALLS(X) \
	X(DestroyDevice) \
	X(GetDeviceQueue) \
	X(DeviceWaitIdle) \
	X(CreateSwapchainKHR) \
	X(DestroySwapchainKHR) \
	X(GetSwapchainImagesKHR) \
	X(AcquireNextImageKHR) \
	X(QueuePresentKHR) \
	X(QueueSubmit) \
	X(CreateImageView) \
	X(DestroyImageView) \
	X(CreateFramebuffer) \
	X(DestroyFramebuffer) \
	X(CreateRenderPass) \
	X(DestroyRenderPass) \
	X(CreateShaderModule) \
	X(DestroyShaderModule) \
	X(CreatePipelineLayout) \
	X(DestroyPipelineLayout) \
	X(CreateGraphicsPipelines) \
	X(DestroyPipeline) \
	X(CreateDescriptorSetLayout) \
	X(DestroyDescriptorSetLayout) \
	X(CreateDescriptorPool) \
	X(DestroyDescriptorPool) \
	X(AllocateDescriptorSets) \
	X(UpdateDescriptorSets) \
	X(CreateSampler) \
	X(DestroySampler) \
	X(CreateImage) \
	X(DestroyImage) \
	X(GetImageMemoryRequirements) \
	X(BindImageMemory) \
	X(CreateBuffer) \
	X(DestroyBuffer) \
	X(GetBufferMemoryRequirements) \
	X(BindBufferMemory) \
	X(AllocateMemory) \
	X(FreeMemory) \
	X(MapMemory) \
	X(UnmapMemory) \
	X(CreateCommandPool) \
	X(DestroyCommandPool) \
	X(AllocateCommandBuffers) \
	X(BeginCommandBuffer) \
	X(EndCommandBuffer) \
	X(ResetCommandBuffer) \
	X(CmdBeginRenderPass) \
	X(CmdEndRenderPass) \
	X(CmdBindPipeline) \
	X(CmdBindDescriptorSets) \
	X(CmdBindVertexBuffers) \
	X(CmdPushConstants) \
	X(CmdDraw) \
	X(CmdSetViewport) \
	X(CmdSetScissor) \
	X(CmdPipelineBarrier) \
	X(CmdCopyBufferToImage) \
	X(CreateFence) \
	X(DestroyFence) \
	X(WaitForFences) \
	X(ResetFences) \
	X(CreateSemaphore) \
	X(DestroySemaphore)


struct VulkanRenderer::Private {
	void*						library;
	PFN_vkGetInstanceProcAddr	GetInstanceProcAddr;
	PFN_vkCreateInstance		CreateInstance;
#define DECLARE(name) PFN_vk##name name;
	DOUBLES_INSTANCE_CALLS(DECLARE)
	DOUBLES_DEVICE_CALLS(DECLARE)
#undef DECLARE

	VkInstance					instance;
	VkSurfaceKHR				surface;
	VkPhysicalDevice			gpu;
	VkPhysicalDeviceMemoryProperties memory;
	VkDevice					device;
	VkQueue						queue;
	uint32_t					family;
	bool						cpu;
	VkFormat					format;
	VkColorSpaceKHR				colorSpace;

	VkRenderPass				pass;
	VkDescriptorSetLayout		setLayout;
	VkPipelineLayout			layout;
	VkPipeline					pipeline;
	VkDescriptorPool			descriptorPool;
	VkDescriptorSet				descriptors;
	VkSampler					sampler;
	VkCommandPool				pool;
	Frame						frames[kFramesInFlight];
	int							current;

	VkImage						atlasImage;
	VkDeviceMemory				atlasMemory;
	VkImageView					atlasView;
	VkBuffer					staging;
	VkDeviceMemory				stagingMemory;
	void*						stagingMapped;
	uint32						atlasGeneration;
	bool						atlasReady;

	VkSwapchainKHR				chain;
	// #5613: the swapchain is premultiplied: what the board does not
	// cover is clear, and the window's glass shows there
	bool						seeThrough;
	uint32_t					width;
	uint32_t					height;
	uint32_t					imageCount;
	VkImage						images[kMaxImages];
	VkImageView					views[kMaxImages];
	VkFramebuffer				framebuffers[kMaxImages];
	VkSemaphore					drawn[kMaxImages];

	Private()
	{
		memset((void*)this, 0, sizeof(*this));
	}

	bool		LoadLibrary();
	bool		LoadInstanceCalls();
	bool		LoadDeviceCalls();
	int32_t		MemoryType(uint32_t bits, VkMemoryPropertyFlags wanted);
	VkResult	MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
					VkBuffer& buffer, VkDeviceMemory& memory, void** mapped);
	VkResult	PickDevice();
	VkResult	MakeRenderPass();
	VkResult	MakePipeline();
	VkResult	MakeAtlas();
	VkResult	MakeFrames();
	VkResult	MakeSwapchain();
	void		DestroySwapchain(bool keepChain);
	void		UploadAtlas(VkCommandBuffer commands, const Atlas& atlas);
};


bool
VulkanRenderer::Private::LoadLibrary()
{
	library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	if (library == NULL)
		library = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
	if (library == NULL)
		return false;
	GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(library,
		"vkGetInstanceProcAddr");
	if (GetInstanceProcAddr == NULL)
		return false;
	CreateInstance = (PFN_vkCreateInstance)GetInstanceProcAddr(NULL,
		"vkCreateInstance");
	return CreateInstance != NULL;
}


bool
VulkanRenderer::Private::LoadInstanceCalls()
{
#define LOAD(name) \
	name = (PFN_vk##name)GetInstanceProcAddr(instance, "vk" #name); \
	if (name == NULL) \
		return false;
	DOUBLES_INSTANCE_CALLS(LOAD)
#undef LOAD
	return true;
}


bool
VulkanRenderer::Private::LoadDeviceCalls()
{
#define LOAD(name) \
	name = (PFN_vk##name)GetDeviceProcAddr(device, "vk" #name); \
	if (name == NULL) \
		return false;
	DOUBLES_DEVICE_CALLS(LOAD)
#undef LOAD
	return true;
}


int32_t
VulkanRenderer::Private::MemoryType(uint32_t bits, VkMemoryPropertyFlags wanted)
{
	for (uint32_t i = 0; i < memory.memoryTypeCount; i++) {
		if ((bits & (1u << i)) != 0
			&& (memory.memoryTypes[i].propertyFlags & wanted) == wanted)
			return (int32_t)i;
	}
	return -1;
}


VkResult
VulkanRenderer::Private::MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
	VkBuffer& buffer, VkDeviceMemory& bufferMemory, void** mapped)
{
	VkBufferCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = size;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VkResult result = CreateBuffer(device, &info, NULL, &buffer);
	if (result != VK_SUCCESS)
		return result;
	VkMemoryRequirements needs;
	GetBufferMemoryRequirements(device, buffer, &needs);
	int32_t type = MemoryType(needs.memoryTypeBits,
		VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	if (type < 0)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	VkMemoryAllocateInfo allocate = {};
	allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocate.allocationSize = needs.size;
	allocate.memoryTypeIndex = (uint32_t)type;
	result = AllocateMemory(device, &allocate, NULL, &bufferMemory);
	if (result != VK_SUCCESS)
		return result;
	result = BindBufferMemory(device, buffer, bufferMemory, 0);
	if (result != VK_SUCCESS)
		return result;
	return MapMemory(device, bufferMemory, 0, size, 0, mapped);
}


VkResult
VulkanRenderer::Private::PickDevice()
{
	uint32_t count = 0;
	EnumeratePhysicalDevices(instance, &count, NULL);
	if (count == 0)
		return VK_ERROR_INITIALIZATION_FAILED;
	VkPhysicalDevice* gpus = (VkPhysicalDevice*)calloc(count, sizeof(*gpus));
	if (gpus == NULL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	EnumeratePhysicalDevices(instance, &count, gpus);
	int best = -1;
	gpu = VK_NULL_HANDLE;
	for (uint32_t i = 0; i < count; i++) {
		uint32_t families = 0;
		GetPhysicalDeviceQueueFamilyProperties(gpus[i], &families, NULL);
		VkQueueFamilyProperties* info = (VkQueueFamilyProperties*)calloc(
			families, sizeof(*info));
		if (info == NULL)
			continue;
		GetPhysicalDeviceQueueFamilyProperties(gpus[i], &families, info);
		bool found = false;
		uint32_t which = 0;
		for (uint32_t q = 0; q < families && !found; q++) {
			if ((info[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0)
				continue;
			VkBool32 supported = VK_FALSE;
			GetPhysicalDeviceSurfaceSupportKHR(gpus[i], q, surface, &supported);
			if (supported == VK_TRUE) {
				which = q;
				found = true;
			}
		}
		free(info);
		if (!found)
			continue;
		VkPhysicalDeviceProperties properties;
		GetPhysicalDeviceProperties(gpus[i], &properties);
		int rank = device_rank(properties.deviceType);
		if (rank > best) {
			best = rank;
			gpu = gpus[i];
			family = which;
		}
	}
	free(gpus);
	if (gpu == VK_NULL_HANDLE)
		return VK_ERROR_INITIALIZATION_FAILED;

	VkPhysicalDeviceProperties properties;
	GetPhysicalDeviceProperties(gpu, &properties);
	cpu = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
	GetPhysicalDeviceMemoryProperties(gpu, &memory);

	// UNORM: the colours are written as app_server draws them, so the board
	// matches the window around it; an sRGB format only if that is all.
	uint32_t formatCount = 0;
	GetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &formatCount, NULL);
	if (formatCount == 0)
		return VK_ERROR_INITIALIZATION_FAILED;
	VkSurfaceFormatKHR* formats = (VkSurfaceFormatKHR*)calloc(formatCount,
		sizeof(*formats));
	if (formats == NULL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	GetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &formatCount, formats);
	const VkFormat preferred[] = {VK_FORMAT_B8G8R8A8_UNORM,
		VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB,
		VK_FORMAT_R8G8B8A8_SRGB};
	format = formats[0].format;
	colorSpace = formats[0].colorSpace;
	bool chosen = false;
	for (VkFormat wanted : preferred) {
		for (uint32_t i = 0; i < formatCount && !chosen; i++) {
			if (formats[i].format == wanted) {
				format = formats[i].format;
				colorSpace = formats[i].colorSpace;
				chosen = true;
			}
		}
		if (chosen)
			break;
	}
	free(formats);

	printf("Doubles: device %s%s, format %d\n", properties.deviceName,
		cpu ? " (CPU)" : "", (int)format);
	fflush(stdout);

	float priority = 1;
	VkDeviceQueueCreateInfo queueInfo = {};
	queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queueInfo.queueFamilyIndex = family;
	queueInfo.queueCount = 1;
	queueInfo.pQueuePriorities = &priority;
	const char* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
	VkDeviceCreateInfo deviceInfo = {};
	deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceInfo.queueCreateInfoCount = 1;
	deviceInfo.pQueueCreateInfos = &queueInfo;
	deviceInfo.enabledExtensionCount = 1;
	deviceInfo.ppEnabledExtensionNames = &extension;
	VkResult result = CreateDevice(gpu, &deviceInfo, NULL, &device);
	if (result != VK_SUCCESS)
		return result;
	if (!LoadDeviceCalls())
		return VK_ERROR_INITIALIZATION_FAILED;
	GetDeviceQueue(device, family, 0, &queue);
	return VK_SUCCESS;
}


VkResult
VulkanRenderer::Private::MakeRenderPass()
{
	VkAttachmentDescription attachment = {};
	attachment.format = format;
	attachment.samples = VK_SAMPLE_COUNT_1_BIT;
	attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference colorRef = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkSubpassDescription subpass = {};
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &colorRef;

	VkSubpassDependency dependency = {};
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

	VkRenderPassCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	info.attachmentCount = 1;
	info.pAttachments = &attachment;
	info.subpassCount = 1;
	info.pSubpasses = &subpass;
	info.dependencyCount = 1;
	info.pDependencies = &dependency;
	return CreateRenderPass(device, &info, NULL, &pass);
}


VkResult
VulkanRenderer::Private::MakePipeline()
{
	VkSamplerCreateInfo samplerInfo = {};
	samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	samplerInfo.magFilter = VK_FILTER_LINEAR;
	samplerInfo.minFilter = VK_FILTER_LINEAR;
	samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
	samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.maxLod = 0;
	VkResult result = CreateSampler(device, &samplerInfo, NULL, &sampler);
	if (result != VK_SUCCESS)
		return result;

	VkDescriptorSetLayoutBinding binding = {};
	binding.binding = 0;
	binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	binding.descriptorCount = 1;
	binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo setInfo = {};
	setInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	setInfo.bindingCount = 1;
	setInfo.pBindings = &binding;
	result = CreateDescriptorSetLayout(device, &setInfo, NULL, &setLayout);
	if (result != VK_SUCCESS)
		return result;

	VkPushConstantRange range = {};
	range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
	range.size = 2 * sizeof(float);
	VkPipelineLayoutCreateInfo layoutInfo = {};
	layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layoutInfo.setLayoutCount = 1;
	layoutInfo.pSetLayouts = &setLayout;
	layoutInfo.pushConstantRangeCount = 1;
	layoutInfo.pPushConstantRanges = &range;
	result = CreatePipelineLayout(device, &layoutInfo, NULL, &layout);
	if (result != VK_SUCCESS)
		return result;

	VkShaderModule modules[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
	VkShaderModuleCreateInfo moduleInfo = {};
	moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	moduleInfo.codeSize = sizeof(kQuadVertSpv);
	moduleInfo.pCode = kQuadVertSpv;
	result = CreateShaderModule(device, &moduleInfo, NULL, &modules[0]);
	if (result == VK_SUCCESS) {
		moduleInfo.codeSize = sizeof(kQuadFragSpv);
		moduleInfo.pCode = kQuadFragSpv;
		result = CreateShaderModule(device, &moduleInfo, NULL, &modules[1]);
	}
	if (result != VK_SUCCESS) {
		if (modules[0] != VK_NULL_HANDLE)
			DestroyShaderModule(device, modules[0], NULL);
		return result;
	}

	VkPipelineShaderStageCreateInfo stages[2] = {};
	stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = modules[0];
	stages[0].pName = "main";
	stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = modules[1];
	stages[1].pName = "main";

	// One instance per quad: four vec4.
	VkVertexInputBindingDescription vertexBinding = {};
	vertexBinding.binding = 0;
	vertexBinding.stride = sizeof(Quad);
	vertexBinding.inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
	VkVertexInputAttributeDescription attributes[4] = {};
	for (uint32_t i = 0; i < 4; i++) {
		attributes[i].location = i;
		attributes[i].binding = 0;
		attributes[i].format = VK_FORMAT_R32G32B32A32_SFLOAT;
		attributes[i].offset = i * 4 * sizeof(float);
	}
	VkPipelineVertexInputStateCreateInfo vertexInput = {};
	vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertexInput.vertexBindingDescriptionCount = 1;
	vertexInput.pVertexBindingDescriptions = &vertexBinding;
	vertexInput.vertexAttributeDescriptionCount = 4;
	vertexInput.pVertexAttributeDescriptions = attributes;

	VkPipelineInputAssemblyStateCreateInfo assembly = {};
	assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	VkPipelineViewportStateCreateInfo viewport = {};
	viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport.viewportCount = 1;
	viewport.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo raster = {};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	raster.lineWidth = 1;

	VkPipelineMultisampleStateCreateInfo multisample = {};
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	// Premultiplied colour over what is there.
	VkPipelineColorBlendAttachmentState blend = {};
	blend.blendEnable = VK_TRUE;
	blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
	blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	blend.colorBlendOp = VK_BLEND_OP_ADD;
	blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	blend.alphaBlendOp = VK_BLEND_OP_ADD;
	blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
		| VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo blendState = {};
	blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blendState.attachmentCount = 1;
	blendState.pAttachments = &blend;

	VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR};
	VkPipelineDynamicStateCreateInfo dynamic = {};
	dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic.dynamicStateCount = 2;
	dynamic.pDynamicStates = dynamics;

	VkGraphicsPipelineCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	info.stageCount = 2;
	info.pStages = stages;
	info.pVertexInputState = &vertexInput;
	info.pInputAssemblyState = &assembly;
	info.pViewportState = &viewport;
	info.pRasterizationState = &raster;
	info.pMultisampleState = &multisample;
	info.pColorBlendState = &blendState;
	info.pDynamicState = &dynamic;
	info.layout = layout;
	info.renderPass = pass;
	result = CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, NULL,
		&pipeline);
	DestroyShaderModule(device, modules[0], NULL);
	DestroyShaderModule(device, modules[1], NULL);
	return result;
}


VkResult
VulkanRenderer::Private::MakeAtlas()
{
	// The atlas: B_RGBA32 is blue, green, red, alpha in memory.
	VkImageCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = VK_FORMAT_B8G8R8A8_UNORM;
	info.extent.width = Atlas::kSize;
	info.extent.height = Atlas::kSize;
	info.extent.depth = 1;
	info.mipLevels = 1;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VkResult result = CreateImage(device, &info, NULL, &atlasImage);
	if (result != VK_SUCCESS)
		return result;
	VkMemoryRequirements needs;
	GetImageMemoryRequirements(device, atlasImage, &needs);
	int32_t type = MemoryType(needs.memoryTypeBits,
		VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	if (type < 0)
		type = MemoryType(needs.memoryTypeBits, 0);
	if (type < 0)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	VkMemoryAllocateInfo allocate = {};
	allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocate.allocationSize = needs.size;
	allocate.memoryTypeIndex = (uint32_t)type;
	result = AllocateMemory(device, &allocate, NULL, &atlasMemory);
	if (result != VK_SUCCESS)
		return result;
	result = BindImageMemory(device, atlasImage, atlasMemory, 0);
	if (result != VK_SUCCESS)
		return result;

	VkImageViewCreateInfo viewInfo = {};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = atlasImage;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = VK_FORMAT_B8G8R8A8_UNORM;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.layerCount = 1;
	result = CreateImageView(device, &viewInfo, NULL, &atlasView);
	if (result != VK_SUCCESS)
		return result;

	result = MakeBuffer(kAtlasBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging,
		stagingMemory, &stagingMapped);
	if (result != VK_SUCCESS)
		return result;

	VkDescriptorPoolSize size = {};
	size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	size.descriptorCount = 1;
	VkDescriptorPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.maxSets = 1;
	poolInfo.poolSizeCount = 1;
	poolInfo.pPoolSizes = &size;
	result = CreateDescriptorPool(device, &poolInfo, NULL, &descriptorPool);
	if (result != VK_SUCCESS)
		return result;
	VkDescriptorSetAllocateInfo setInfo = {};
	setInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	setInfo.descriptorPool = descriptorPool;
	setInfo.descriptorSetCount = 1;
	setInfo.pSetLayouts = &setLayout;
	result = AllocateDescriptorSets(device, &setInfo, &descriptors);
	if (result != VK_SUCCESS)
		return result;
	VkDescriptorImageInfo image = {};
	image.sampler = sampler;
	image.imageView = atlasView;
	image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	VkWriteDescriptorSet write = {};
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet = descriptors;
	write.dstBinding = 0;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	write.pImageInfo = &image;
	UpdateDescriptorSets(device, 1, &write, 0, NULL);
	atlasGeneration = 0;
	atlasReady = false;
	return VK_SUCCESS;
}


VkResult
VulkanRenderer::Private::MakeFrames()
{
	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolInfo.queueFamilyIndex = family;
	VkResult result = CreateCommandPool(device, &poolInfo, NULL, &pool);
	if (result != VK_SUCCESS)
		return result;
	for (int i = 0; i < kFramesInFlight; i++) {
		Frame& frame = frames[i];
		VkCommandBufferAllocateInfo allocate = {};
		allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocate.commandPool = pool;
		allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocate.commandBufferCount = 1;
		result = AllocateCommandBuffers(device, &allocate, &frame.commands);
		if (result != VK_SUCCESS)
			return result;
		VkFenceCreateInfo fenceInfo = {};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		result = CreateFence(device, &fenceInfo, NULL, &frame.done);
		if (result != VK_SUCCESS)
			return result;
		VkSemaphoreCreateInfo semaphoreInfo = {};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		result = CreateSemaphore(device, &semaphoreInfo, NULL, &frame.imageReady);
		if (result != VK_SUCCESS)
			return result;
		result = MakeBuffer(kInstanceSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
			frame.instances, frame.instanceMemory, &frame.mapped);
		if (result != VK_SUCCESS)
			return result;
	}
	return VK_SUCCESS;
}


VkResult
VulkanRenderer::Private::MakeSwapchain()
{
	VkSurfaceCapabilitiesKHR caps;
	VkResult result = GetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface,
		&caps);
	if (result != VK_SUCCESS)
		return result;
	if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0
		|| caps.currentExtent.width == UINT32_MAX)
		return VK_ERROR_OUT_OF_DATE_KHR;

	uint32_t wanted = 2;
	if (wanted < caps.minImageCount)
		wanted = caps.minImageCount;
	if (caps.maxImageCount > 0 && wanted > caps.maxImageCount)
		wanted = caps.maxImageCount;

	VkSwapchainKHR old = chain;
	VkSwapchainCreateInfoKHR info = {};
	info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	info.surface = surface;
	info.minImageCount = wanted;
	info.imageFormat = format;
	info.imageColorSpace = colorSpace;
	info.imageExtent = caps.currentExtent;
	info.imageArrayLayers = 1;
	info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	// #5613: premultiplied when the R5 surface offers it (an app_server
	// that blends a see-through view over the window's glass), so the
	// board's corners and the space around it show the glass; opaque, as
	// before, otherwise. The fragment shader writes premultiplied colour.
	seeThrough = (caps.supportedCompositeAlpha
		& VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) != 0;
	info.compositeAlpha = seeThrough
		? VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR
		: VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
	info.clipped = VK_TRUE;
	info.oldSwapchain = old;
	result = CreateSwapchainKHR(device, &info, NULL, &chain);
	if (old != VK_NULL_HANDLE)
		DestroySwapchainKHR(device, old, NULL);
	if (result != VK_SUCCESS) {
		chain = VK_NULL_HANDLE;
		return result;
	}
	width = caps.currentExtent.width;
	height = caps.currentExtent.height;
	imageCount = 0;
	GetSwapchainImagesKHR(device, chain, &imageCount, NULL);
	if (imageCount > kMaxImages)
		imageCount = kMaxImages;
	result = GetSwapchainImagesKHR(device, chain, &imageCount, images);
	if (result != VK_SUCCESS && result != VK_INCOMPLETE)
		return result;

	VkSemaphoreCreateInfo semaphoreInfo = {};
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	for (uint32_t i = 0; i < imageCount; i++) {
		VkImageViewCreateInfo viewInfo = {};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = images[i];
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = format;
		viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.layerCount = 1;
		result = CreateImageView(device, &viewInfo, NULL, &views[i]);
		if (result != VK_SUCCESS)
			return result;
		VkFramebufferCreateInfo framebufferInfo = {};
		framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		framebufferInfo.renderPass = pass;
		framebufferInfo.attachmentCount = 1;
		framebufferInfo.pAttachments = &views[i];
		framebufferInfo.width = width;
		framebufferInfo.height = height;
		framebufferInfo.layers = 1;
		result = CreateFramebuffer(device, &framebufferInfo, NULL,
			&framebuffers[i]);
		if (result != VK_SUCCESS)
			return result;
		// One "drawn" semaphore per image: a present may still wait on the
		// one of an earlier frame.
		result = CreateSemaphore(device, &semaphoreInfo, NULL, &drawn[i]);
		if (result != VK_SUCCESS)
			return result;
	}
	return VK_SUCCESS;
}


void
VulkanRenderer::Private::DestroySwapchain(bool keepChain)
{
	if (device == VK_NULL_HANDLE)
		return;
	DeviceWaitIdle(device);
	for (uint32_t i = 0; i < kMaxImages; i++) {
		if (framebuffers[i] != VK_NULL_HANDLE)
			DestroyFramebuffer(device, framebuffers[i], NULL);
		if (views[i] != VK_NULL_HANDLE)
			DestroyImageView(device, views[i], NULL);
		if (drawn[i] != VK_NULL_HANDLE)
			DestroySemaphore(device, drawn[i], NULL);
		framebuffers[i] = VK_NULL_HANDLE;
		views[i] = VK_NULL_HANDLE;
		drawn[i] = VK_NULL_HANDLE;
		images[i] = VK_NULL_HANDLE;
	}
	imageCount = 0;
	// The old chain is handed to the new one as oldSwapchain, and destroyed
	// after it is made.
	if (!keepChain && chain != VK_NULL_HANDLE) {
		DestroySwapchainKHR(device, chain, NULL);
		chain = VK_NULL_HANDLE;
	}
}


void
VulkanRenderer::Private::UploadAtlas(VkCommandBuffer commands,
	const Atlas& atlas)
{
	const BBitmap* bitmap = atlas.Bitmap();
	if (bitmap == NULL || atlas.Generation() == atlasGeneration)
		return;

	// The other frame in flight may still read the texture.
	DeviceWaitIdle(device);
	const uint8* source = (const uint8*)bitmap->Bits();
	int32 sourceRow = bitmap->BytesPerRow();
	uint8* target = (uint8*)stagingMapped;
	for (int32 y = 0; y < Atlas::kSize; y++) {
		memcpy(target + (size_t)y * Atlas::kSize * 4,
			source + (size_t)y * sourceRow, Atlas::kSize * 4);
	}

	VkImageMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.srcAccessMask = atlasReady ? VK_ACCESS_SHADER_READ_BIT : 0;
	barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.oldLayout = atlasReady ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
		: VK_IMAGE_LAYOUT_UNDEFINED;
	barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = atlasImage;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.layerCount = 1;
	CmdPipelineBarrier(commands, atlasReady
			? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
			: VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);

	VkBufferImageCopy copy = {};
	copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy.imageSubresource.layerCount = 1;
	copy.imageExtent.width = Atlas::kSize;
	copy.imageExtent.height = Atlas::kSize;
	copy.imageExtent.depth = 1;
	CmdCopyBufferToImage(commands, staging, atlasImage,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

	barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
	barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	CmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1,
		&barrier);

	atlasGeneration = atlas.Generation();
	atlasReady = true;
}


// #pragma mark - VulkanRenderer


VulkanRenderer::VulkanRenderer()
	:
	fPrivate(new Private)
{
}


VulkanRenderer::~VulkanRenderer()
{
	Private& d = *fPrivate;
	if (d.device != VK_NULL_HANDLE && d.DestroyDevice != NULL) {
		d.DeviceWaitIdle(d.device);
		d.DestroySwapchain(false);
		for (int i = 0; i < kFramesInFlight; i++) {
			Frame& frame = d.frames[i];
			if (frame.instances != VK_NULL_HANDLE)
				d.DestroyBuffer(d.device, frame.instances, NULL);
			if (frame.instanceMemory != VK_NULL_HANDLE)
				d.FreeMemory(d.device, frame.instanceMemory, NULL);
			if (frame.imageReady != VK_NULL_HANDLE)
				d.DestroySemaphore(d.device, frame.imageReady, NULL);
			if (frame.done != VK_NULL_HANDLE)
				d.DestroyFence(d.device, frame.done, NULL);
		}
		if (d.pool != VK_NULL_HANDLE)
			d.DestroyCommandPool(d.device, d.pool, NULL);
		if (d.staging != VK_NULL_HANDLE)
			d.DestroyBuffer(d.device, d.staging, NULL);
		if (d.stagingMemory != VK_NULL_HANDLE)
			d.FreeMemory(d.device, d.stagingMemory, NULL);
		if (d.atlasView != VK_NULL_HANDLE)
			d.DestroyImageView(d.device, d.atlasView, NULL);
		if (d.atlasImage != VK_NULL_HANDLE)
			d.DestroyImage(d.device, d.atlasImage, NULL);
		if (d.atlasMemory != VK_NULL_HANDLE)
			d.FreeMemory(d.device, d.atlasMemory, NULL);
		if (d.descriptorPool != VK_NULL_HANDLE)
			d.DestroyDescriptorPool(d.device, d.descriptorPool, NULL);
		if (d.pipeline != VK_NULL_HANDLE)
			d.DestroyPipeline(d.device, d.pipeline, NULL);
		if (d.layout != VK_NULL_HANDLE)
			d.DestroyPipelineLayout(d.device, d.layout, NULL);
		if (d.setLayout != VK_NULL_HANDLE)
			d.DestroyDescriptorSetLayout(d.device, d.setLayout, NULL);
		if (d.sampler != VK_NULL_HANDLE)
			d.DestroySampler(d.device, d.sampler, NULL);
		if (d.pass != VK_NULL_HANDLE)
			d.DestroyRenderPass(d.device, d.pass, NULL);
		d.DestroyDevice(d.device, NULL);
	}
	if (d.surface != VK_NULL_HANDLE && d.DestroySurfaceKHR != NULL)
		d.DestroySurfaceKHR(d.instance, d.surface, NULL);
	if (d.instance != VK_NULL_HANDLE && d.DestroyInstance != NULL)
		d.DestroyInstance(d.instance, NULL);
	if (d.library != NULL)
		dlclose(d.library);
	delete fPrivate;
}


status_t
VulkanRenderer::Init(BView* view)
{
	Private& d = *fPrivate;
	if (!d.LoadLibrary()) {
		fprintf(stderr, "Doubles: no libvulkan, the board is drawn without "
			"the GPU\n");
		return B_NOT_SUPPORTED;
	}

	const char* names[] = {VK_KHR_SURFACE_EXTENSION_NAME,
		VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME};
	VkApplicationInfo appInfo = {};
	appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	appInfo.pApplicationName = "Doubles";
	appInfo.apiVersion = VK_API_VERSION_1_0;
	VkInstanceCreateInfo instanceInfo = {};
	instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceInfo.pApplicationInfo = &appInfo;
	instanceInfo.enabledExtensionCount = 2;
	instanceInfo.ppEnabledExtensionNames = names;
	if (d.CreateInstance(&instanceInfo, NULL, &d.instance) != VK_SUCCESS
		|| !d.LoadInstanceCalls()) {
		fprintf(stderr, "Doubles: no Vulkan instance\n");
		return B_ERROR;
	}

	VkViewSurfaceCreateInfoRFIVE create = {};
	create.sType = VK_STRUCTURE_TYPE_VIEW_SURFACE_CREATE_INFO_RFIVE;
	create.view = view;
	PFN_vkCreateViewSurfaceRFIVE createView
		= (PFN_vkCreateViewSurfaceRFIVE)d.GetInstanceProcAddr(d.instance,
			"vkCreateViewSurfaceRFIVE");
	if (createView == NULL
		|| createView(d.instance, &create, NULL, &d.surface) != VK_SUCCESS) {
		fprintf(stderr, "Doubles: no window surface\n");
		return B_ERROR;
	}

	VkResult result = d.PickDevice();
	if (result == VK_SUCCESS)
		result = d.MakeRenderPass();
	if (result == VK_SUCCESS)
		result = d.MakePipeline();
	if (result == VK_SUCCESS)
		result = d.MakeAtlas();
	if (result == VK_SUCCESS)
		result = d.MakeFrames();
	if (result == VK_SUCCESS) {
		result = d.MakeSwapchain();
		if (result == VK_ERROR_OUT_OF_DATE_KHR) {
			// No size yet; Draw() makes the chain once there is one.
			d.DestroySwapchain(false);
			result = VK_SUCCESS;
		}
	}
	if (result != VK_SUCCESS) {
		fprintf(stderr, "Doubles: Vulkan setup failed (%d)\n", (int)result);
		return B_ERROR;
	}
	return B_OK;
}


bool
VulkanRenderer::IsCPU() const
{
	return fPrivate->cpu;
}


uint32
VulkanRenderer::Width() const
{
	return fPrivate->width;
}


uint32
VulkanRenderer::Height() const
{
	return fPrivate->height;
}


status_t
VulkanRenderer::Resize()
{
	Private& d = *fPrivate;
	d.DestroySwapchain(true);
	VkResult result = d.MakeSwapchain();
	if (result == VK_ERROR_OUT_OF_DATE_KHR) {
		// No size right now (minimised): drop the chain; Draw() tries again.
		d.DestroySwapchain(false);
		return B_OK;
	}
	return result == VK_SUCCESS ? B_OK : B_ERROR;
}


status_t
VulkanRenderer::Draw(const std::vector<Quad>& quads, const Atlas& atlas,
	rgb_color clear)
{
	Private& d = *fPrivate;
	if (d.chain == VK_NULL_HANDLE) {
		status_t status = Resize();
		if (status != B_OK || d.chain == VK_NULL_HANDLE)
			return status;
	}

	Frame& frame = d.frames[d.current];
	d.WaitForFences(d.device, 1, &frame.done, VK_TRUE, UINT64_MAX);
	uint32_t image = 0;
	VkResult acquired = d.AcquireNextImageKHR(d.device, d.chain,
		UINT64_C(1000000000), frame.imageReady, VK_NULL_HANDLE, &image);
	if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
		return Resize();
	if (acquired == VK_TIMEOUT || acquired == VK_NOT_READY)
		return B_OK;
	if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
		fprintf(stderr, "Doubles: acquire failed (%d)\n", (int)acquired);
		return B_ERROR;
	}
	if (image >= d.imageCount)
		return B_ERROR;
	d.ResetFences(d.device, 1, &frame.done);

	uint32 count = quads.size() < kMaxQuads ? (uint32)quads.size() : kMaxQuads;
	if (count > 0)
		memcpy(frame.mapped, quads.data(), count * sizeof(Quad));

	VkCommandBuffer commands = frame.commands;
	d.ResetCommandBuffer(commands, 0);
	VkCommandBufferBeginInfo begin = {};
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	d.BeginCommandBuffer(commands, &begin);

	d.UploadAtlas(commands, atlas);

	// #5613: a see-through swapchain starts clear (premultiplied 0), an
	// opaque one with the panel colour
	VkClearValue clearValue = {};
	if (!d.seeThrough) {
		clearValue.color.float32[0] = clear.red / 255.0f;
		clearValue.color.float32[1] = clear.green / 255.0f;
		clearValue.color.float32[2] = clear.blue / 255.0f;
		clearValue.color.float32[3] = 1.0f;
	}
	VkRenderPassBeginInfo passInfo = {};
	passInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	passInfo.renderPass = d.pass;
	passInfo.framebuffer = d.framebuffers[image];
	passInfo.renderArea.extent.width = d.width;
	passInfo.renderArea.extent.height = d.height;
	passInfo.clearValueCount = 1;
	passInfo.pClearValues = &clearValue;
	d.CmdBeginRenderPass(commands, &passInfo, VK_SUBPASS_CONTENTS_INLINE);

	if (count > 0 && d.atlasReady) {
		VkViewport viewport = {};
		viewport.width = (float)d.width;
		viewport.height = (float)d.height;
		viewport.maxDepth = 1;
		VkRect2D scissor = {};
		scissor.extent.width = d.width;
		scissor.extent.height = d.height;
		d.CmdSetViewport(commands, 0, 1, &viewport);
		d.CmdSetScissor(commands, 0, 1, &scissor);
		d.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, d.pipeline);
		d.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
			d.layout, 0, 1, &d.descriptors, 0, NULL);
		VkDeviceSize offset = 0;
		d.CmdBindVertexBuffers(commands, 0, 1, &frame.instances, &offset);
		float size[2] = {(float)d.width, (float)d.height};
		d.CmdPushConstants(commands, d.layout, VK_SHADER_STAGE_VERTEX_BIT, 0,
			sizeof(size), size);
		d.CmdDraw(commands, 6, count, 0, 0);
	}
	d.CmdEndRenderPass(commands);
	d.EndCommandBuffer(commands);

	VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkSubmitInfo submit = {};
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.waitSemaphoreCount = 1;
	submit.pWaitSemaphores = &frame.imageReady;
	submit.pWaitDstStageMask = &waitStage;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &commands;
	submit.signalSemaphoreCount = 1;
	submit.pSignalSemaphores = &d.drawn[image];
	VkResult submitted = d.QueueSubmit(d.queue, 1, &submit, frame.done);
	if (submitted != VK_SUCCESS) {
		fprintf(stderr, "Doubles: submit failed (%d)\n", (int)submitted);
		return B_ERROR;
	}
	d.current = (d.current + 1) % kFramesInFlight;

	VkPresentInfoKHR present = {};
	present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present.waitSemaphoreCount = 1;
	present.pWaitSemaphores = &d.drawn[image];
	present.swapchainCount = 1;
	present.pSwapchains = &d.chain;
	present.pImageIndices = &image;
	VkResult result = d.QueuePresentKHR(d.queue, &present);
	if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR
		|| acquired == VK_SUBOPTIMAL_KHR)
		return Resize();
	if (result != VK_SUCCESS) {
		fprintf(stderr, "Doubles: present failed (%d)\n", (int)result);
		return B_ERROR;
	}
	return B_OK;
}
