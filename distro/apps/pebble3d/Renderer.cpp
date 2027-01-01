/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: the Vulkan side. The instance, the R5 view surface, the
 * choice of device and the swapchain follow VulkanTeapot --window
 * (distro/apps/vulkanteapot/VulkanWindow.cpp). New here: MAILBOX (no cap on
 * the frame rate, owner 13 Dec 2026), 4x MSAA on a GPU, two frames in
 * flight, and four pipelines: the back wall, the soft shadows on it, the
 * pebbles (instanced) and the pixel counter.
 */


#ifndef VK_USE_PLATFORM_VIEW_RFIVE
#define VK_USE_PLATFORM_VIEW_RFIVE
#endif
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_r5.h>

#include "Renderer.h"

#include <R5Pebble3D.h>
#include <View.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pebble3d_spv.h"


namespace {

const int kFramesInFlight = 2;
const int kMaxImages = 4;

// Per instance, as the shaders read it.
struct PebbleInstance {
	float model[16];
	float normal[12];
};

struct ShadowInstance {
	float shadow[4];	// centre x and y on the wall, softness, strength
	float axes[4];		// the two axes of the ellipse on the wall
};

struct Vertex {
	float position[3];
	float normal[3];
	float color[3];
};

struct PushConstants {
	float viewProj[16];
	float camera[4];
	float light[4];
	float extra[4];
};

const VkDeviceSize kPebbleOffset = 0;
const VkDeviceSize kShadowOffset = 4096;
const VkDeviceSize kSquareOffset = 8192;
const VkDeviceSize kInstanceSize = kSquareOffset
	+ Renderer::kMaxSquares * sizeof(PixelRect);

static_assert(Renderer::kMaxPebbles * sizeof(PebbleInstance) <= kShadowOffset,
	"pebble instances overlap the shadows");
static_assert(kShadowOffset + Renderer::kMaxPebbles * sizeof(ShadowInstance)
	<= kSquareOffset, "shadow instances overlap the counter");

// The background, #10141c, as the clear colour.
const float kBackground[3] = {16 / 255.0f, 20 / 255.0f, 28 / 255.0f};


struct Frame {
	VkCommandBuffer	commands;
	VkFence			done;
	VkSemaphore		imageReady;
	VkBuffer		instances;
	VkDeviceMemory	instanceMemory;
	void*			mapped;
};


/* Same order as vkcube and VulkanTeapot: discrete, integrated, virtual, CPU. */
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


const char*
present_mode_name(VkPresentModeKHR mode)
{
	switch (mode) {
		case VK_PRESENT_MODE_MAILBOX_KHR:
			return "MAILBOX";
		case VK_PRESENT_MODE_IMMEDIATE_KHR:
			return "IMMEDIATE";
		case VK_PRESENT_MODE_FIFO_KHR:
			return "FIFO";
		default:
			return "other";
	}
}


bool
is_srgb(VkFormat format)
{
	return format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB
		|| format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
}


float
srgb_to_linear(float c)
{
	return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

}	// namespace


struct Renderer::Private {
	VkInstance			instance = VK_NULL_HANDLE;
	VkSurfaceKHR		surface = VK_NULL_HANDLE;
	VkPhysicalDevice	gpu = VK_NULL_HANDLE;
	VkDevice			device = VK_NULL_HANDLE;
	VkQueue				queue = VK_NULL_HANDLE;
	uint32_t			family = 0;
	bool				cpu = false;
	VkPhysicalDeviceMemoryProperties memory;

	VkFormat			format = VK_FORMAT_B8G8R8A8_UNORM;
	VkColorSpaceKHR		colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	VkPresentModeKHR	presentMode = VK_PRESENT_MODE_FIFO_KHR;
	VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
	VkRenderPass		pass = VK_NULL_HANDLE;
	VkPipelineLayout	layout = VK_NULL_HANDLE;
	VkPipeline			wall = VK_NULL_HANDLE;
	VkPipeline			shadows = VK_NULL_HANDLE;
	VkPipeline			pebbles = VK_NULL_HANDLE;
	VkPipeline			counter = VK_NULL_HANDLE;

	VkBuffer			vertices = VK_NULL_HANDLE;
	VkDeviceMemory		vertexMemory = VK_NULL_HANDLE;
	VkBuffer			indices = VK_NULL_HANDLE;
	VkDeviceMemory		indexMemory = VK_NULL_HANDLE;
	uint32_t			indexCount = 0;

	VkCommandPool		pool = VK_NULL_HANDLE;
	Frame				frames[kFramesInFlight] = {};
	int					current = 0;

	// The swapchain and what is made with it.
	VkSwapchainKHR		chain = VK_NULL_HANDLE;
	uint32_t			imageCount = 0;
	VkImage				images[kMaxImages] = {};
	VkImageView			views[kMaxImages] = {};
	VkFramebuffer		framebuffers[kMaxImages] = {};
	VkSemaphore			drawn[kMaxImages] = {};
	VkImage				depth = VK_NULL_HANDLE;
	VkDeviceMemory		depthMemory = VK_NULL_HANDLE;
	VkImageView			depthView = VK_NULL_HANDLE;
	VkImage				color = VK_NULL_HANDLE;		// the MSAA image
	VkDeviceMemory		colorMemory = VK_NULL_HANDLE;
	VkImageView			colorView = VK_NULL_HANDLE;
	uint32_t			width = 0;
	uint32_t			height = 0;

	uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags wanted,
		VkMemoryPropertyFlags fallback);
	VkResult MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buffer,
		VkDeviceMemory& memory, void** mapped);
	VkResult MakeImage(VkFormat imageFormat, VkImageUsageFlags usage,
		VkImageAspectFlags aspect, VkMemoryPropertyFlags wanted, VkImage& image,
		VkDeviceMemory& imageMemory, VkImageView& view);
	VkResult PickDevice();
	VkResult MakeRenderPass();
	VkResult MakePipelines();
	VkResult MakeMesh();
	VkResult MakeFrames();
	VkResult MakeSwapchain();
	void DestroySwapchain(bool keepChain);
	void Record(const Frame& frame, uint32_t image, const FrameScene& scene,
		int32 pebbleCount, int32 squareCount);
};


// #pragma mark - helpers


uint32_t
Renderer::Private::MemoryType(uint32_t bits, VkMemoryPropertyFlags wanted,
	VkMemoryPropertyFlags fallback)
{
	for (int pass = 0; pass < 2; pass++) {
		VkMemoryPropertyFlags flags = pass == 0 ? wanted : fallback;
		for (uint32_t i = 0; i < memory.memoryTypeCount; i++) {
			if ((bits & (1u << i)) != 0
				&& (memory.memoryTypes[i].propertyFlags & flags) == flags)
				return i;
		}
	}
	return UINT32_MAX;
}


VkResult
Renderer::Private::MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
	VkBuffer& buffer, VkDeviceMemory& bufferMemory, void** mapped)
{
	VkBufferCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = size;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VkResult result = vkCreateBuffer(device, &info, NULL, &buffer);
	if (result != VK_SUCCESS)
		return result;
	VkMemoryRequirements requirements;
	vkGetBufferMemoryRequirements(device, buffer, &requirements);
	const VkMemoryPropertyFlags hostFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
		| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VkMemoryAllocateInfo alloc = {};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = requirements.size;
	alloc.memoryTypeIndex = MemoryType(requirements.memoryTypeBits, hostFlags,
		hostFlags);
	if (alloc.memoryTypeIndex == UINT32_MAX)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	result = vkAllocateMemory(device, &alloc, NULL, &bufferMemory);
	if (result != VK_SUCCESS)
		return result;
	result = vkBindBufferMemory(device, buffer, bufferMemory, 0);
	if (result != VK_SUCCESS)
		return result;
	return vkMapMemory(device, bufferMemory, 0, size, 0, mapped);
}


VkResult
Renderer::Private::MakeImage(VkFormat imageFormat, VkImageUsageFlags usage,
	VkImageAspectFlags aspect, VkMemoryPropertyFlags wanted, VkImage& image,
	VkDeviceMemory& imageMemory, VkImageView& view)
{
	VkImageCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = imageFormat;
	info.extent.width = width;
	info.extent.height = height;
	info.extent.depth = 1;
	info.mipLevels = 1;
	info.arrayLayers = 1;
	info.samples = samples;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VkResult result = vkCreateImage(device, &info, NULL, &image);
	if (result != VK_SUCCESS)
		return result;
	VkMemoryRequirements requirements;
	vkGetImageMemoryRequirements(device, image, &requirements);
	VkMemoryAllocateInfo alloc = {};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = requirements.size;
	alloc.memoryTypeIndex = MemoryType(requirements.memoryTypeBits, wanted,
		VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	if (alloc.memoryTypeIndex == UINT32_MAX)
		alloc.memoryTypeIndex = MemoryType(requirements.memoryTypeBits, 0, 0);
	if (alloc.memoryTypeIndex == UINT32_MAX)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	result = vkAllocateMemory(device, &alloc, NULL, &imageMemory);
	if (result != VK_SUCCESS)
		return result;
	result = vkBindImageMemory(device, image, imageMemory, 0);
	if (result != VK_SUCCESS)
		return result;
	VkImageViewCreateInfo viewInfo = {};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = imageFormat;
	viewInfo.subresourceRange.aspectMask = aspect;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.layerCount = 1;
	return vkCreateImageView(device, &viewInfo, NULL, &view);
}


// #pragma mark - setup


VkResult
Renderer::Private::PickDevice()
{
	uint32_t count = 0;
	vkEnumeratePhysicalDevices(instance, &count, NULL);
	if (count == 0)
		return VK_ERROR_INITIALIZATION_FAILED;
	VkPhysicalDevice* gpus = (VkPhysicalDevice*)calloc(count, sizeof(*gpus));
	if (gpus == NULL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	vkEnumeratePhysicalDevices(instance, &count, gpus);
	int best = 0;
	for (uint32_t i = 0; i < count; i++) {
		uint32_t families = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &families, NULL);
		VkQueueFamilyProperties* info = (VkQueueFamilyProperties*)calloc(
			families ? families : 1, sizeof(*info));
		if (info == NULL)
			continue;
		vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &families, info);
		bool found = false;
		uint32_t which = 0;
		for (uint32_t q = 0; q < families && !found; q++) {
			if ((info[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0)
				continue;
			VkBool32 supported = VK_FALSE;
			vkGetPhysicalDeviceSurfaceSupportKHR(gpus[i], q, surface, &supported);
			if (supported == VK_TRUE) {
				which = q;
				found = true;
			}
		}
		free(info);
		if (!found)
			continue;
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(gpus[i], &properties);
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
	vkGetPhysicalDeviceProperties(gpu, &properties);
	cpu = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
	vkGetPhysicalDeviceMemoryProperties(gpu, &memory);

	// 4x MSAA on a GPU that has it for colour and depth; none on the CPU.
	VkSampleCountFlags both = properties.limits.framebufferColorSampleCounts
		& properties.limits.framebufferDepthSampleCounts;
	samples = !cpu && (both & VK_SAMPLE_COUNT_4_BIT) != 0
		? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;

	// The picture's format: UNORM, and the shaders write sRGB themselves,
	// like VulkanTeapot; an sRGB format if that is all there is.
	uint32_t formatCount = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &formatCount, NULL);
	if (formatCount == 0)
		return VK_ERROR_INITIALIZATION_FAILED;
	VkSurfaceFormatKHR* formats = (VkSurfaceFormatKHR*)calloc(formatCount,
		sizeof(*formats));
	if (formats == NULL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &formatCount, formats);
	const VkFormat preferred[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM,
		VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB};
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

	// MAILBOX, else IMMEDIATE, else FIFO (docs/design/PEBBLE-3D.md, "The
	// window and the frame loop").
	uint32_t modeCount = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface, &modeCount, NULL);
	VkPresentModeKHR modes[16];
	if (modeCount > 16)
		modeCount = 16;
	vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface, &modeCount, modes);
	presentMode = VK_PRESENT_MODE_FIFO_KHR;
	for (uint32_t i = 0; i < modeCount; i++) {
		if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR)
			presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
		else if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR
			&& presentMode != VK_PRESENT_MODE_MAILBOX_KHR)
			presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
	}

	printf("WavePebble 3D: device %s, present %s, %d samples, format %d\n",
		properties.deviceName, present_mode_name(presentMode), (int)samples,
		(int)format);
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
	VkResult result = vkCreateDevice(gpu, &deviceInfo, NULL, &device);
	if (result != VK_SUCCESS)
		return result;
	vkGetDeviceQueue(device, family, 0, &queue);
	return VK_SUCCESS;
}


VkResult
Renderer::Private::MakeRenderPass()
{
	bool multisampled = samples != VK_SAMPLE_COUNT_1_BIT;
	VkAttachmentDescription attachments[3] = {};
	// 0: colour (the MSAA image, or the swapchain image without MSAA)
	attachments[0].format = format;
	attachments[0].samples = samples;
	attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachments[0].storeOp = multisampled
		? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
	attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachments[0].finalLayout = multisampled
		? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	// 1: depth
	attachments[1].format = VK_FORMAT_D32_SFLOAT;
	attachments[1].samples = samples;
	attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	// 2: with MSAA, the swapchain image the samples are resolved into
	attachments[2].format = format;
	attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
	attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[2].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachments[2].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference colorRef = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkAttachmentReference depthRef = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
	VkAttachmentReference resolveRef = {2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkSubpassDescription subpass = {};
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &colorRef;
	subpass.pDepthStencilAttachment = &depthRef;
	subpass.pResolveAttachments = multisampled ? &resolveRef : NULL;

	// The MSAA and depth images are shared by both frames in flight: wait
	// for the previous frame's writes before this one clears them.
	VkSubpassDependency dependency = {};
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		| VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		| VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
		| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
		| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

	VkRenderPassCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	info.attachmentCount = multisampled ? 3 : 2;
	info.pAttachments = attachments;
	info.subpassCount = 1;
	info.pSubpasses = &subpass;
	info.dependencyCount = 1;
	info.pDependencies = &dependency;
	return vkCreateRenderPass(device, &info, NULL, &pass);
}


static VkShaderModule
make_shader(VkDevice device, const uint32_t* code, size_t size)
{
	VkShaderModuleCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	info.codeSize = size;
	info.pCode = code;
	VkShaderModule module = VK_NULL_HANDLE;
	if (vkCreateShaderModule(device, &info, NULL, &module) != VK_SUCCESS)
		return VK_NULL_HANDLE;
	return module;
}


struct PipelineDescription {
	const uint32_t*	vertexCode;
	size_t			vertexSize;
	const uint32_t*	fragmentCode;
	size_t			fragmentSize;
	const VkPipelineVertexInputStateCreateInfo* input;
	bool			depth;
	bool			blend;
};


static VkResult
make_pipeline(VkDevice device, VkRenderPass pass, VkPipelineLayout layout,
	VkSampleCountFlagBits samples, const PipelineDescription& description,
	VkPipeline& pipeline)
{
	VkShaderModule vertex = make_shader(device, description.vertexCode,
		description.vertexSize);
	VkShaderModule fragment = make_shader(device, description.fragmentCode,
		description.fragmentSize);
	if (vertex == VK_NULL_HANDLE || fragment == VK_NULL_HANDLE) {
		if (vertex != VK_NULL_HANDLE)
			vkDestroyShaderModule(device, vertex, NULL);
		if (fragment != VK_NULL_HANDLE)
			vkDestroyShaderModule(device, fragment, NULL);
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	VkPipelineShaderStageCreateInfo stages[2] = {};
	stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = vertex;
	stages[0].pName = "main";
	stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = fragment;
	stages[1].pName = "main";

	VkPipelineInputAssemblyStateCreateInfo assembly = {};
	assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo viewport = {};
	viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport.viewportCount = 1;
	viewport.scissorCount = 1;
	VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
	VkPipelineDynamicStateCreateInfo dynamic = {};
	dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic.dynamicStateCount = 2;
	dynamic.pDynamicStates = dynamics;
	VkPipelineRasterizationStateCreateInfo raster = {};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	// The stone is closed and the depth test hides its far side; no culling
	// keeps the winding out of it.
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	raster.lineWidth = 1;
	VkPipelineMultisampleStateCreateInfo multisample = {};
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = samples;
	VkPipelineDepthStencilStateCreateInfo depth = {};
	depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	depth.depthTestEnable = description.depth ? VK_TRUE : VK_FALSE;
	depth.depthWriteEnable = description.depth ? VK_TRUE : VK_FALSE;
	depth.depthCompareOp = VK_COMPARE_OP_LESS;
	VkPipelineColorBlendAttachmentState blend = {};
	blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
		| VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	if (description.blend) {
		blend.blendEnable = VK_TRUE;
		blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		blend.colorBlendOp = VK_BLEND_OP_ADD;
		blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
		blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
		blend.alphaBlendOp = VK_BLEND_OP_ADD;
	}
	VkPipelineColorBlendStateCreateInfo blendState = {};
	blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blendState.attachmentCount = 1;
	blendState.pAttachments = &blend;

	VkGraphicsPipelineCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	info.stageCount = 2;
	info.pStages = stages;
	info.pVertexInputState = description.input;
	info.pInputAssemblyState = &assembly;
	info.pViewportState = &viewport;
	info.pRasterizationState = &raster;
	info.pMultisampleState = &multisample;
	info.pDepthStencilState = &depth;
	info.pColorBlendState = &blendState;
	info.pDynamicState = &dynamic;
	info.layout = layout;
	info.renderPass = pass;
	VkResult result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info,
		NULL, &pipeline);
	vkDestroyShaderModule(device, vertex, NULL);
	vkDestroyShaderModule(device, fragment, NULL);
	return result;
}


VkResult
Renderer::Private::MakePipelines()
{
	VkPushConstantRange range = {};
	range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	range.size = sizeof(PushConstants);
	VkPipelineLayoutCreateInfo layoutInfo = {};
	layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layoutInfo.pushConstantRangeCount = 1;
	layoutInfo.pPushConstantRanges = &range;
	VkResult result = vkCreatePipelineLayout(device, &layoutInfo, NULL, &layout);
	if (result != VK_SUCCESS)
		return result;

	// The wall: no vertex input; the shader makes the plane.
	VkPipelineVertexInputStateCreateInfo none = {};
	none.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	PipelineDescription wallDescription = {kWallVertSpv, sizeof(kWallVertSpv),
		kWallFragSpv, sizeof(kWallFragSpv), &none, false, false};
	result = make_pipeline(device, pass, layout, samples, wallDescription, wall);
	if (result != VK_SUCCESS)
		return result;

	// The shadows: two vec4 per instance, blended over the wall.
	VkVertexInputBindingDescription shadowBinding = {0, sizeof(ShadowInstance),
		VK_VERTEX_INPUT_RATE_INSTANCE};
	VkVertexInputAttributeDescription shadowAttributes[2] = {
		{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
		{1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}
	};
	VkPipelineVertexInputStateCreateInfo shadowInput = {};
	shadowInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	shadowInput.vertexBindingDescriptionCount = 1;
	shadowInput.pVertexBindingDescriptions = &shadowBinding;
	shadowInput.vertexAttributeDescriptionCount = 2;
	shadowInput.pVertexAttributeDescriptions = shadowAttributes;
	PipelineDescription shadowDescription = {kShadowVertSpv, sizeof(kShadowVertSpv),
		kShadowFragSpv, sizeof(kShadowFragSpv), &shadowInput, false, true};
	result = make_pipeline(device, pass, layout, samples, shadowDescription, shadows);
	if (result != VK_SUCCESS)
		return result;

	// The pebbles: the mesh, and per instance the model and normal matrices.
	VkVertexInputBindingDescription pebbleBindings[2] = {
		{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX},
		{1, sizeof(PebbleInstance), VK_VERTEX_INPUT_RATE_INSTANCE}
	};
	VkVertexInputAttributeDescription pebbleAttributes[10];
	for (uint32_t i = 0; i < 3; i++) {
		pebbleAttributes[i].location = i;
		pebbleAttributes[i].binding = 0;
		pebbleAttributes[i].format = VK_FORMAT_R32G32B32_SFLOAT;
		pebbleAttributes[i].offset = i * 12;
	}
	for (uint32_t i = 0; i < 7; i++) {
		pebbleAttributes[3 + i].location = 3 + i;
		pebbleAttributes[3 + i].binding = 1;
		pebbleAttributes[3 + i].format = VK_FORMAT_R32G32B32A32_SFLOAT;
		pebbleAttributes[3 + i].offset = i * 16;
	}
	VkPipelineVertexInputStateCreateInfo pebbleInput = {};
	pebbleInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	pebbleInput.vertexBindingDescriptionCount = 2;
	pebbleInput.pVertexBindingDescriptions = pebbleBindings;
	pebbleInput.vertexAttributeDescriptionCount = 10;
	pebbleInput.pVertexAttributeDescriptions = pebbleAttributes;
	PipelineDescription pebbleDescription = {kPebbleVertSpv, sizeof(kPebbleVertSpv),
		kPebbleFragSpv, sizeof(kPebbleFragSpv), &pebbleInput, true, false};
	result = make_pipeline(device, pass, layout, samples, pebbleDescription, pebbles);
	if (result != VK_SUCCESS)
		return result;

	// The counter: one square per instance, on top of everything.
	VkVertexInputBindingDescription squareBinding = {0, sizeof(PixelRect),
		VK_VERTEX_INPUT_RATE_INSTANCE};
	VkVertexInputAttributeDescription squareAttributes[2] = {
		{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
		{1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}
	};
	VkPipelineVertexInputStateCreateInfo squareInput = {};
	squareInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	squareInput.vertexBindingDescriptionCount = 1;
	squareInput.pVertexBindingDescriptions = &squareBinding;
	squareInput.vertexAttributeDescriptionCount = 2;
	squareInput.pVertexAttributeDescriptions = squareAttributes;
	PipelineDescription counterDescription = {kCounterVertSpv,
		sizeof(kCounterVertSpv), kCounterFragSpv, sizeof(kCounterFragSpv),
		&squareInput, false, false};
	return make_pipeline(device, pass, layout, samples, counterDescription, counter);
}


// The stone from the one source (R5Pebble3D.h, written by the generator):
// closed, with smooth normals and the colours of the flat pebble.
VkResult
Renderer::Private::MakeMesh()
{
	int32 vertexCount = r5_pebble_3d_vertex_count();
	int32 triangleCount = r5_pebble_3d_triangle_count();
	float (*xyz)[3] = (float (*)[3])calloc(vertexCount, sizeof(*xyz));
	uint32 (*triangles)[3] = (uint32 (*)[3])calloc(triangleCount, sizeof(*triangles));
	Vertex* mesh = (Vertex*)calloc(vertexCount, sizeof(Vertex));
	if (xyz == NULL || triangles == NULL || mesh == NULL) {
		free(xyz);
		free(triangles);
		free(mesh);
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	r5_pebble_3d_build(xyz, triangles);

	// The stone is closed: the sign of its volume says whether the
	// triangles turn counter-clockwise seen from outside. If not, every
	// normal is turned around, so they all point out.
	double volume = 0;
	for (int32 t = 0; t < triangleCount; t++) {
		Point3 a = make3(xyz[triangles[t][0]][0], xyz[triangles[t][0]][1],
			xyz[triangles[t][0]][2]);
		Point3 b = make3(xyz[triangles[t][1]][0], xyz[triangles[t][1]][1],
			xyz[triangles[t][1]][2]);
		Point3 c = make3(xyz[triangles[t][2]][0], xyz[triangles[t][2]][1],
			xyz[triangles[t][2]][2]);
		volume += dot3(a, cross3(b, c));
	}
	float outward = volume < 0 ? -1.0f : 1.0f;

	for (int32 t = 0; t < triangleCount; t++) {
		const float* a = xyz[triangles[t][0]];
		const float* b = xyz[triangles[t][1]];
		const float* c = xyz[triangles[t][2]];
		// The cross product's length weights the normal by the triangle's
		// area.
		Point3 n = scale3(cross3(make3(b[0] - a[0], b[1] - a[1], b[2] - a[2]),
			make3(c[0] - a[0], c[1] - a[1], c[2] - a[2])), outward);
		for (int k = 0; k < 3; k++) {
			float* normal = mesh[triangles[t][k]].normal;
			normal[0] += n.x;
			normal[1] += n.y;
			normal[2] += n.z;
		}
	}
	for (int32 i = 0; i < vertexCount; i++) {
		Vertex& vertex = mesh[i];
		memcpy(vertex.position, xyz[i], sizeof(vertex.position));
		Point3 n = normalize3(make3(vertex.normal[0], vertex.normal[1],
			vertex.normal[2]));
		vertex.normal[0] = n.x;
		vertex.normal[1] = n.y;
		vertex.normal[2] = n.z;
		float rgb[3];
		r5_pebble_3d_color(xyz[i], rgb);
		for (int c = 0; c < 3; c++)
			vertex.color[c] = srgb_to_linear(rgb[c]);
	}

	void* mapped = NULL;
	VkResult result = MakeBuffer(vertexCount * sizeof(Vertex),
		VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices, vertexMemory, &mapped);
	if (result == VK_SUCCESS) {
		memcpy(mapped, mesh, vertexCount * sizeof(Vertex));
		vkUnmapMemory(device, vertexMemory);
		result = MakeBuffer(triangleCount * sizeof(*triangles),
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indices, indexMemory, &mapped);
	}
	if (result == VK_SUCCESS) {
		memcpy(mapped, triangles, triangleCount * sizeof(*triangles));
		vkUnmapMemory(device, indexMemory);
		indexCount = triangleCount * 3;
	}
	free(xyz);
	free(triangles);
	free(mesh);
	return result;
}


VkResult
Renderer::Private::MakeFrames()
{
	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolInfo.queueFamilyIndex = family;
	VkResult result = vkCreateCommandPool(device, &poolInfo, NULL, &pool);
	if (result != VK_SUCCESS)
		return result;
	for (int i = 0; i < kFramesInFlight; i++) {
		Frame& frame = frames[i];
		VkCommandBufferAllocateInfo commandInfo = {};
		commandInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		commandInfo.commandPool = pool;
		commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		commandInfo.commandBufferCount = 1;
		result = vkAllocateCommandBuffers(device, &commandInfo, &frame.commands);
		if (result != VK_SUCCESS)
			return result;
		VkFenceCreateInfo fenceInfo = {};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		result = vkCreateFence(device, &fenceInfo, NULL, &frame.done);
		if (result != VK_SUCCESS)
			return result;
		VkSemaphoreCreateInfo semaphoreInfo = {};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		result = vkCreateSemaphore(device, &semaphoreInfo, NULL, &frame.imageReady);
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
Renderer::Private::MakeSwapchain()
{
	VkSurfaceCapabilitiesKHR caps;
	VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps);
	if (result != VK_SUCCESS)
		return result;
	if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0
		|| caps.currentExtent.width == UINT32_MAX)
		return VK_ERROR_OUT_OF_DATE_KHR;

	// MAILBOX needs a third image to have one free while one is shown and
	// one waits.
	uint32_t wanted = presentMode == VK_PRESENT_MODE_MAILBOX_KHR ? 3 : 2;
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
	info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	info.presentMode = presentMode;
	info.clipped = VK_TRUE;
	info.oldSwapchain = old;
	result = vkCreateSwapchainKHR(device, &info, NULL, &chain);
	if (old != VK_NULL_HANDLE)
		vkDestroySwapchainKHR(device, old, NULL);
	if (result != VK_SUCCESS) {
		chain = VK_NULL_HANDLE;
		return result;
	}
	width = caps.currentExtent.width;
	height = caps.currentExtent.height;
	imageCount = 0;
	vkGetSwapchainImagesKHR(device, chain, &imageCount, NULL);
	if (imageCount > kMaxImages)
		imageCount = kMaxImages;
	result = vkGetSwapchainImagesKHR(device, chain, &imageCount, images);
	if (result != VK_SUCCESS && result != VK_INCOMPLETE)
		return result;

	result = MakeImage(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
		| VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
		VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, depth, depthMemory, depthView);
	if (result != VK_SUCCESS)
		return result;
	bool multisampled = samples != VK_SAMPLE_COUNT_1_BIT;
	if (multisampled) {
		result = MakeImage(format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
			| VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, color, colorMemory, colorView);
		if (result != VK_SUCCESS)
			return result;
	}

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
		result = vkCreateImageView(device, &viewInfo, NULL, &views[i]);
		if (result != VK_SUCCESS)
			return result;
		VkImageView attachments[3];
		uint32_t attachmentCount;
		if (multisampled) {
			attachments[0] = colorView;
			attachments[1] = depthView;
			attachments[2] = views[i];
			attachmentCount = 3;
		} else {
			attachments[0] = views[i];
			attachments[1] = depthView;
			attachmentCount = 2;
		}
		VkFramebufferCreateInfo framebufferInfo = {};
		framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		framebufferInfo.renderPass = pass;
		framebufferInfo.attachmentCount = attachmentCount;
		framebufferInfo.pAttachments = attachments;
		framebufferInfo.width = width;
		framebufferInfo.height = height;
		framebufferInfo.layers = 1;
		result = vkCreateFramebuffer(device, &framebufferInfo, NULL, &framebuffers[i]);
		if (result != VK_SUCCESS)
			return result;
		// One "drawn" semaphore per image: a present may still wait on the
		// one of an earlier frame.
		result = vkCreateSemaphore(device, &semaphoreInfo, NULL, &drawn[i]);
		if (result != VK_SUCCESS)
			return result;
	}
	return VK_SUCCESS;
}


void
Renderer::Private::DestroySwapchain(bool keepChain)
{
	if (device == VK_NULL_HANDLE)
		return;
	vkDeviceWaitIdle(device);
	for (uint32_t i = 0; i < kMaxImages; i++) {
		if (framebuffers[i] != VK_NULL_HANDLE)
			vkDestroyFramebuffer(device, framebuffers[i], NULL);
		if (views[i] != VK_NULL_HANDLE)
			vkDestroyImageView(device, views[i], NULL);
		if (drawn[i] != VK_NULL_HANDLE)
			vkDestroySemaphore(device, drawn[i], NULL);
		framebuffers[i] = VK_NULL_HANDLE;
		views[i] = VK_NULL_HANDLE;
		drawn[i] = VK_NULL_HANDLE;
		images[i] = VK_NULL_HANDLE;
	}
	imageCount = 0;
	if (depthView != VK_NULL_HANDLE)
		vkDestroyImageView(device, depthView, NULL);
	if (depth != VK_NULL_HANDLE)
		vkDestroyImage(device, depth, NULL);
	if (depthMemory != VK_NULL_HANDLE)
		vkFreeMemory(device, depthMemory, NULL);
	if (colorView != VK_NULL_HANDLE)
		vkDestroyImageView(device, colorView, NULL);
	if (color != VK_NULL_HANDLE)
		vkDestroyImage(device, color, NULL);
	if (colorMemory != VK_NULL_HANDLE)
		vkFreeMemory(device, colorMemory, NULL);
	depthView = VK_NULL_HANDLE;
	depth = VK_NULL_HANDLE;
	depthMemory = VK_NULL_HANDLE;
	colorView = VK_NULL_HANDLE;
	color = VK_NULL_HANDLE;
	colorMemory = VK_NULL_HANDLE;
	// The old chain is handed to the new one as oldSwapchain, and destroyed
	// after it is made.
	if (!keepChain && chain != VK_NULL_HANDLE) {
		vkDestroySwapchainKHR(device, chain, NULL);
		chain = VK_NULL_HANDLE;
	}
}


// #pragma mark - Renderer


Renderer::Renderer()
	:
	fPrivate(new Private)
{
}


Renderer::~Renderer()
{
	Private& d = *fPrivate;
	if (d.device != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(d.device);
		d.DestroySwapchain(false);
		for (int i = 0; i < kFramesInFlight; i++) {
			Frame& frame = d.frames[i];
			if (frame.instances != VK_NULL_HANDLE)
				vkDestroyBuffer(d.device, frame.instances, NULL);
			if (frame.instanceMemory != VK_NULL_HANDLE)
				vkFreeMemory(d.device, frame.instanceMemory, NULL);
			if (frame.imageReady != VK_NULL_HANDLE)
				vkDestroySemaphore(d.device, frame.imageReady, NULL);
			if (frame.done != VK_NULL_HANDLE)
				vkDestroyFence(d.device, frame.done, NULL);
		}
		if (d.pool != VK_NULL_HANDLE)
			vkDestroyCommandPool(d.device, d.pool, NULL);
		if (d.indices != VK_NULL_HANDLE)
			vkDestroyBuffer(d.device, d.indices, NULL);
		if (d.indexMemory != VK_NULL_HANDLE)
			vkFreeMemory(d.device, d.indexMemory, NULL);
		if (d.vertices != VK_NULL_HANDLE)
			vkDestroyBuffer(d.device, d.vertices, NULL);
		if (d.vertexMemory != VK_NULL_HANDLE)
			vkFreeMemory(d.device, d.vertexMemory, NULL);
		VkPipeline pipelines[4] = {d.wall, d.shadows, d.pebbles, d.counter};
		for (VkPipeline pipeline : pipelines) {
			if (pipeline != VK_NULL_HANDLE)
				vkDestroyPipeline(d.device, pipeline, NULL);
		}
		if (d.layout != VK_NULL_HANDLE)
			vkDestroyPipelineLayout(d.device, d.layout, NULL);
		if (d.pass != VK_NULL_HANDLE)
			vkDestroyRenderPass(d.device, d.pass, NULL);
		vkDestroyDevice(d.device, NULL);
	}
	if (d.surface != VK_NULL_HANDLE)
		vkDestroySurfaceKHR(d.instance, d.surface, NULL);
	if (d.instance != VK_NULL_HANDLE)
		vkDestroyInstance(d.instance, NULL);
	delete fPrivate;
}


status_t
Renderer::Init(BView* view)
{
	Private& d = *fPrivate;
	const char* names[] = {VK_KHR_SURFACE_EXTENSION_NAME,
		VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME};
	VkApplicationInfo appInfo = {};
	appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	appInfo.pApplicationName = "WavePebble 3D";
	appInfo.apiVersion = VK_API_VERSION_1_0;
	VkInstanceCreateInfo instanceInfo = {};
	instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceInfo.pApplicationInfo = &appInfo;
	instanceInfo.enabledExtensionCount = 2;
	instanceInfo.ppEnabledExtensionNames = names;
	if (vkCreateInstance(&instanceInfo, NULL, &d.instance) != VK_SUCCESS) {
		fprintf(stderr, "WavePebble 3D: no Vulkan instance\n");
		return B_ERROR;
	}

	VkViewSurfaceCreateInfoRFIVE create = {};
	create.sType = VK_STRUCTURE_TYPE_VIEW_SURFACE_CREATE_INFO_RFIVE;
	create.view = view;
	PFN_vkCreateViewSurfaceRFIVE createView
		= (PFN_vkCreateViewSurfaceRFIVE)vkGetInstanceProcAddr(d.instance,
			"vkCreateViewSurfaceRFIVE");
	if (createView == NULL
		|| createView(d.instance, &create, NULL, &d.surface) != VK_SUCCESS) {
		fprintf(stderr, "WavePebble 3D: no window surface\n");
		return B_ERROR;
	}

	VkResult result = d.PickDevice();
	if (result == VK_SUCCESS)
		result = d.MakeRenderPass();
	if (result == VK_SUCCESS)
		result = d.MakePipelines();
	if (result == VK_SUCCESS)
		result = d.MakeMesh();
	if (result == VK_SUCCESS)
		result = d.MakeFrames();
	if (result == VK_SUCCESS) {
		result = d.MakeSwapchain();
		if (result == VK_ERROR_OUT_OF_DATE_KHR) {
			// No size yet; DrawFrame() makes the chain once there is one.
			d.DestroySwapchain(false);
			result = VK_SUCCESS;
		}
	}
	if (result != VK_SUCCESS) {
		fprintf(stderr, "WavePebble 3D: Vulkan setup failed (%d)\n", (int)result);
		return B_ERROR;
	}
	return B_OK;
}


bool
Renderer::IsCPU() const
{
	return fPrivate->cpu;
}


uint32
Renderer::Width() const
{
	return fPrivate->width;
}


uint32
Renderer::Height() const
{
	return fPrivate->height;
}


bool
Renderer::EveryPresentShown() const
{
	return fPrivate->presentMode == VK_PRESENT_MODE_FIFO_KHR;
}


status_t
Renderer::Resize()
{
	Private& d = *fPrivate;
	d.DestroySwapchain(true);
	VkResult result = d.MakeSwapchain();
	if (result == VK_ERROR_OUT_OF_DATE_KHR) {
		// The window has no size right now (minimised). Drop the chain;
		// DrawFrame() tries again while it is gone.
		d.DestroySwapchain(false);
		return B_OK;
	}
	return result == VK_SUCCESS ? B_OK : B_ERROR;
}


void
Renderer::Private::Record(const Frame& frame, uint32_t image, const FrameScene& scene,
	int32 pebbleCount, int32 squareCount)
{
	VkCommandBuffer commands = frame.commands;
	vkResetCommandBuffer(commands, 0);
	VkCommandBufferBeginInfo begin = {};
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer(commands, &begin);

	bool encode = !is_srgb(format);
	VkClearValue clears[3] = {};
	for (int c = 0; c < 3; c++) {
		clears[0].color.float32[c] = encode ? kBackground[c]
			: srgb_to_linear(kBackground[c]);
	}
	clears[0].color.float32[3] = 1;
	clears[1].depthStencil.depth = 1;
	VkRenderPassBeginInfo passInfo = {};
	passInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	passInfo.renderPass = pass;
	passInfo.framebuffer = framebuffers[image];
	passInfo.renderArea.extent.width = width;
	passInfo.renderArea.extent.height = height;
	passInfo.clearValueCount = samples != VK_SAMPLE_COUNT_1_BIT ? 3 : 2;
	passInfo.pClearValues = clears;
	vkCmdBeginRenderPass(commands, &passInfo, VK_SUBPASS_CONTENTS_INLINE);

	VkViewport viewport = {0, 0, (float)width, (float)height, 0, 1};
	VkRect2D scissor = {{0, 0}, {width, height}};
	vkCmdSetViewport(commands, 0, 1, &viewport);
	vkCmdSetScissor(commands, 0, 1, &scissor);

	PushConstants constants;
	memcpy(constants.viewProj, scene.viewProj, sizeof(constants.viewProj));
	constants.camera[0] = scene.camera.x;
	constants.camera[1] = scene.camera.y;
	constants.camera[2] = scene.camera.z;
	constants.camera[3] = 1;
	constants.light[0] = scene.light.x;
	constants.light[1] = scene.light.y;
	constants.light[2] = scene.light.z;
	constants.light[3] = 0;
	constants.extra[0] = (float)width;
	constants.extra[1] = (float)height;
	constants.extra[2] = scene.wallZ;
	constants.extra[3] = encode ? 1.0f : 0.0f;
	vkCmdPushConstants(commands, layout,
		VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
		sizeof(constants), &constants);

	vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, wall);
	vkCmdDraw(commands, 6, 1, 0, 0);

	if (pebbleCount > 0) {
		VkDeviceSize offset = kShadowOffset;
		vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, shadows);
		vkCmdBindVertexBuffers(commands, 0, 1, &frame.instances, &offset);
		vkCmdDraw(commands, 6, pebbleCount, 0, 0);

		VkBuffer buffers[2] = {vertices, frame.instances};
		VkDeviceSize offsets[2] = {0, kPebbleOffset};
		vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pebbles);
		vkCmdBindVertexBuffers(commands, 0, 2, buffers, offsets);
		vkCmdBindIndexBuffer(commands, indices, 0, VK_INDEX_TYPE_UINT32);
		vkCmdDrawIndexed(commands, indexCount, pebbleCount, 0, 0, 0);
	}

	if (squareCount > 0) {
		VkDeviceSize offset = kSquareOffset;
		vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, counter);
		vkCmdBindVertexBuffers(commands, 0, 1, &frame.instances, &offset);
		vkCmdDraw(commands, 6, squareCount, 0, 0);
	}

	vkCmdEndRenderPass(commands);
	vkEndCommandBuffer(commands);
}


status_t
Renderer::DrawFrame(const FrameScene& scene, bool& presented)
{
	Private& d = *fPrivate;
	presented = false;
	if (d.chain == VK_NULL_HANDLE)
		return Resize();

	Frame& frame = d.frames[d.current];
	vkWaitForFences(d.device, 1, &frame.done, VK_TRUE, UINT64_MAX);
	uint32_t image = 0;
	VkResult acquired = vkAcquireNextImageKHR(d.device, d.chain,
		UINT64_C(1000000000), frame.imageReady, VK_NULL_HANDLE, &image);
	if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
		return Resize();
	if (acquired == VK_TIMEOUT || acquired == VK_NOT_READY)
		return B_OK;
	if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
		fprintf(stderr, "WavePebble 3D: acquire failed (%d)\n", (int)acquired);
		return B_ERROR;
	}
	if (image >= d.imageCount)
		return B_ERROR;
	vkResetFences(d.device, 1, &frame.done);

	// The instances of this frame: matrices, shadows and the counter.
	int32 pebbleCount = scene.pebbleCount < kMaxPebbles ? scene.pebbleCount : kMaxPebbles;
	int32 squareCount = scene.squareCount < kMaxSquares ? scene.squareCount : kMaxSquares;
	uint8* base = (uint8*)frame.mapped;
	PebbleInstance* pebbleOut = (PebbleInstance*)(base + kPebbleOffset);
	ShadowInstance* shadowOut = (ShadowInstance*)(base + kShadowOffset);
	Point3 light = normalize3(scene.light);
	float span = -2 * scene.wallZ;	// the depth of the box
	for (int32 i = 0; i < pebbleCount; i++) {
		const PebbleDraw& pebble = scene.pebbles[i];
		memcpy(pebbleOut[i].model, pebble.model, sizeof(pebble.model));
		memcpy(pebbleOut[i].normal, pebble.normal, sizeof(pebble.normal));
		// The disc seen from the sun, laid on the back wall: each point
		// moves along the light until it reaches the wall.
		float distance = pebble.center.z - scene.wallZ;
		Point3 center = sub3(pebble.center, scale3(light, distance / light.z));
		Point3 u = sub3(pebble.axisU, scale3(light, pebble.axisU.z / light.z));
		Point3 v = sub3(pebble.axisV, scale3(light, pebble.axisV.z / light.z));
		float t = span > 0 ? distance / span : 0;
		if (t < 0)
			t = 0;
		if (t > 1)
			t = 1;
		ShadowInstance& shadow = shadowOut[i];
		shadow.shadow[0] = center.x;
		shadow.shadow[1] = center.y;
		shadow.shadow[2] = 0.25f + 0.45f * t;	// softer farther from the wall
		shadow.shadow[3] = 0.6f - 0.3f * t;		// and fainter
		shadow.axes[0] = u.x;
		shadow.axes[1] = u.y;
		shadow.axes[2] = v.x;
		shadow.axes[3] = v.y;
	}
	if (squareCount > 0) {
		memcpy(base + kSquareOffset, scene.squares, squareCount * sizeof(PixelRect));
	}

	d.Record(frame, image, scene, pebbleCount, squareCount);

	VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkSubmitInfo submit = {};
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.waitSemaphoreCount = 1;
	submit.pWaitSemaphores = &frame.imageReady;
	submit.pWaitDstStageMask = &waitStage;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &frame.commands;
	submit.signalSemaphoreCount = 1;
	submit.pSignalSemaphores = &d.drawn[image];
	VkResult submitted = vkQueueSubmit(d.queue, 1, &submit, frame.done);
	if (submitted != VK_SUCCESS) {
		fprintf(stderr, "WavePebble 3D: submit failed (%d)\n", (int)submitted);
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
	VkResult result = vkQueuePresentKHR(d.queue, &present);
	if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
		presented = true;
	if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR
		|| acquired == VK_SUBOPTIMAL_KHR)
		return Resize();
	if (result != VK_SUCCESS) {
		fprintf(stderr, "WavePebble 3D: present failed (%d)\n", (int)result);
		return B_ERROR;
	}
	return B_OK;
}
