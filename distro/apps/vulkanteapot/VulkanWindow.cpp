/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * VulkanTeapot --window, on the Graphics Kit: BVulkanView has the device,
 * the swapchain, the thread and a new size, and this file draws the teapot.
 * --selftest does not call this file. --seconds <n> closes the window after
 * n seconds and prints "window fps <x> frames <n> over <s> s" (the M11 stick
 * compares zero-copy and the copy path with it). --window keeps FIFO, which
 * waits for the screen. --mailbox and --immediate ask for those present modes
 * when the surface offers them, so the count shows how fast frames can be
 * made. The title shows the device and the frames per second, as the default
 * mode's does (X1 stick 68: --window on ANV showed only "VulkanTeapot").
 */

#include <vulkan/vulkan.h>

#include "teapot_spv.h"

#include <Application.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <VulkanView.h>
#include <Window.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>


using namespace BGraphicsKit;


struct Vertex {
	float position[3];
	float normal[3];
};

struct Mesh {
	Vertex* vertices;
	uint32_t vertexCount;
	uint32_t* indices;
	uint32_t indexCount;
};

Mesh build_teapot(void);
Mesh build_cube(void);
void mvp_turned(float out[16], float angle);
uint32_t memory_type(VkPhysicalDevice gpu, uint32_t bits, VkMemoryPropertyFlags flags);


static const uint32 kMsgTitle = 'titl';

/* What run_window() prints when the window is gone. */
static int gDeviceLost = 0;
static status_t gError = B_OK;
static int gFrames = 0;
static bigtime_t gStarted = 0;
static bigtime_t gEnded = 0;


static const char*
present_name(VkPresentModeKHR mode)
{
	switch (mode) {
		case VK_PRESENT_MODE_MAILBOX_KHR:
			return "mailbox";
		case VK_PRESENT_MODE_IMMEDIATE_KHR:
			return "immediate";
		default:
			return "fifo";
	}
}


/*! What a hook of the view returns. With B_GPU_DEVICE_LOST the kit makes a new
	device and starts again, and any other error ends the view.
*/
static status_t
status_of(VkResult result)
{
	switch (result) {
		case VK_SUCCESS:
			return B_OK;
		case VK_ERROR_DEVICE_LOST:
			return B_GPU_DEVICE_LOST;
		case VK_ERROR_OUT_OF_HOST_MEMORY:
		case VK_ERROR_OUT_OF_DEVICE_MEMORY:
			return B_NO_MEMORY;
		default:
			return B_ERROR;
	}
}


class WindowTeapot : public BVulkanView {
public:
								WindowTeapot(BRect frame, const Mesh& mesh,
									int seconds);

	virtual	void				AttachedToWindow();

protected:
	virtual	status_t			DeviceConnected();
	virtual	void				DeviceLost();
	virtual	void				DeviceDisconnected();
	virtual	status_t			SwapchainChanged(
									const vulkan_swapchain& swapchain);
	virtual	status_t			Render(const vulkan_frame& frame);
	virtual	void				ErrorCallback(status_t error);

private:
			status_t			_MakeBuffers();
			status_t			_MakeBuffer(const void* data,
									VkDeviceSize size,
									VkBufferUsageFlags usage,
									VkBuffer& buffer,
									VkDeviceMemory& memory);
			status_t			_MakePass(const vulkan_swapchain& swapchain);
			status_t			_MakePipeline();
			status_t			_MakeDepth(const vulkan_swapchain& swapchain);
			void				_DestroySizes();
			void				_Count();

			Mesh				fMesh;
			int					fSeconds;
			BMessenger			fWindow;
			bigtime_t			fMark;
			int					fMarkFrames;

			VkRenderPass		fPass;
			VkPipeline			fPipeline;
			VkPipelineLayout	fLayout;
			VkShaderModule		fVertexShader;
			VkShaderModule		fFragmentShader;
			VkBuffer			fVertexBuffer;
			VkBuffer			fIndexBuffer;
			VkDeviceMemory		fVertexMemory;
			VkDeviceMemory		fIndexMemory;

			// These have the size of the view.
			VkImage				fDepth;
			VkDeviceMemory		fDepthMemory;
			VkImageView			fDepthView;
			std::vector<VkFramebuffer> fFramebuffers;
};


class WindowHost : public BWindow {
public:
	WindowHost(const Mesh& mesh, int seconds)
		: BWindow(BRect(80, 80, 80 + 383, 80 + 383), "VulkanTeapot",
			B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS)
	{
		fTeapot = new WindowTeapot(Bounds(), mesh, seconds);
		AddChild(fTeapot);
	}

	WindowTeapot* Teapot()
	{
		return fTeapot;
	}

	void MessageReceived(BMessage* message)
	{
		const char* title;
		if (message->what == kMsgTitle
			&& message->FindString("title", &title) == B_OK)
			SetTitle(title);
		else
			BWindow::MessageReceived(message);
	}

private:
	WindowTeapot* fTeapot;
};


WindowTeapot::WindowTeapot(BRect frame, const Mesh& mesh, int seconds)
	:
	BVulkanView(frame, "teapot", B_FOLLOW_ALL, 0),
	fMesh(mesh),
	fSeconds(seconds),
	fMark(0),
	fMarkFrames(0),
	fPass(VK_NULL_HANDLE),
	fPipeline(VK_NULL_HANDLE),
	fLayout(VK_NULL_HANDLE),
	fVertexShader(VK_NULL_HANDLE),
	fFragmentShader(VK_NULL_HANDLE),
	fVertexBuffer(VK_NULL_HANDLE),
	fIndexBuffer(VK_NULL_HANDLE),
	fVertexMemory(VK_NULL_HANDLE),
	fIndexMemory(VK_NULL_HANDLE),
	fDepth(VK_NULL_HANDLE),
	fDepthMemory(VK_NULL_HANDLE),
	fDepthView(VK_NULL_HANDLE)
{
}


void
WindowTeapot::AttachedToWindow()
{
	fWindow = BMessenger(Window());
	BVulkanView::AttachedToWindow();
}


status_t
WindowTeapot::DeviceConnected()
{
	printf("window driver %s\n", Device()->Name());
	printf("window present %s\n", present_name(PresentMode()));
	fflush(stdout);
	if (gStarted == 0)
		gStarted = fMark = system_time();
	return _MakeBuffers();
}


void
WindowTeapot::DeviceLost()
{
	gDeviceLost = 1;
}


void
WindowTeapot::DeviceDisconnected()
{
	VkDevice device = Device()->Device();
	_DestroySizes();
	vkDestroyPipeline(device, fPipeline, NULL);
	vkDestroyPipelineLayout(device, fLayout, NULL);
	vkDestroyShaderModule(device, fVertexShader, NULL);
	vkDestroyShaderModule(device, fFragmentShader, NULL);
	vkDestroyRenderPass(device, fPass, NULL);
	vkDestroyBuffer(device, fVertexBuffer, NULL);
	vkDestroyBuffer(device, fIndexBuffer, NULL);
	vkFreeMemory(device, fVertexMemory, NULL);
	vkFreeMemory(device, fIndexMemory, NULL);
	fPipeline = VK_NULL_HANDLE;
	fLayout = VK_NULL_HANDLE;
	fVertexShader = VK_NULL_HANDLE;
	fFragmentShader = VK_NULL_HANDLE;
	fPass = VK_NULL_HANDLE;
	fVertexBuffer = VK_NULL_HANDLE;
	fIndexBuffer = VK_NULL_HANDLE;
	fVertexMemory = VK_NULL_HANDLE;
	fIndexMemory = VK_NULL_HANDLE;
}


status_t
WindowTeapot::SwapchainChanged(const vulkan_swapchain& swapchain)
{
	VkDevice device = Device()->Device();
	_DestroySizes();
	status_t status = B_OK;
	if (fPass == VK_NULL_HANDLE) {
		status = _MakePass(swapchain);
		if (status == B_OK)
			status = _MakePipeline();
	}
	if (status == B_OK)
		status = _MakeDepth(swapchain);
	if (status != B_OK)
		return status;

	for (uint32_t i = 0; i < swapchain.image_count; i++) {
		VkImageView attachments[2] = {swapchain.image_views[i], fDepthView};
		VkFramebufferCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		info.renderPass = fPass;
		info.attachmentCount = 2;
		info.pAttachments = attachments;
		info.width = swapchain.extent.width;
		info.height = swapchain.extent.height;
		info.layers = 1;
		VkFramebuffer framebuffer;
		VkResult result = vkCreateFramebuffer(device, &info, NULL,
			&framebuffer);
		if (result != VK_SUCCESS)
			return status_of(result);
		fFramebuffers.push_back(framebuffer);
	}
	return B_OK;
}


status_t
WindowTeapot::Render(const vulkan_frame& frame)
{
	VkCommandBuffer cmd = frame.commands;
	const VkExtent2D extent = frame.swapchain->extent;
	VkClearValue clears[2] = {};
	clears[0].color.float32[0] = 0.15f;
	clears[0].color.float32[1] = 0.18f;
	clears[0].color.float32[2] = 0.22f;
	clears[0].color.float32[3] = 1;
	clears[1].depthStencil.depth = 1;
	VkRenderPassBeginInfo beginPass = {};
	beginPass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	beginPass.renderPass = fPass;
	beginPass.framebuffer = fFramebuffers[frame.image_index];
	beginPass.renderArea.extent.width = extent.width;
	beginPass.renderArea.extent.height = extent.height;
	beginPass.clearValueCount = 2;
	beginPass.pClearValues = clears;
	vkCmdBeginRenderPass(cmd, &beginPass, VK_SUBPASS_CONTENTS_INLINE);
	VkViewport viewport = {0, 0, (float)extent.width, (float)extent.height, 0, 1};
	VkRect2D scissor = {{0, 0}, {extent.width, extent.height}};
	vkCmdSetViewport(cmd, 0, 1, &viewport);
	vkCmdSetScissor(cmd, 0, 1, &scissor);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fPipeline);
	float matrix[16];
	float turns = (float)(frame.time % 4000000) / 4000000.0f;
	mvp_turned(matrix, turns * 6.2831853f);
	vkCmdPushConstants(cmd, fLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
		sizeof(matrix), matrix);
	VkDeviceSize zero = 0;
	vkCmdBindVertexBuffers(cmd, 0, 1, &fVertexBuffer, &zero);
	vkCmdBindIndexBuffer(cmd, fIndexBuffer, 0, VK_INDEX_TYPE_UINT32);
	vkCmdDrawIndexed(cmd, fMesh.indexCount, 1, 0, 0, 0);
	vkCmdEndRenderPass(cmd);

	_Count();
	return B_OK;
}


void
WindowTeapot::ErrorCallback(status_t error)
{
	gError = error;
	be_app->PostMessage(B_QUIT_REQUESTED);
}


/*! Counts this frame and asks for the next one, or ends the program. */
void
WindowTeapot::_Count()
{
	gFrames++;
	bigtime_t now = system_time();
	gEnded = now;
	if (fSeconds > 0 && now - gStarted >= (bigtime_t)fSeconds * 1000000) {
		be_app->PostMessage(B_QUIT_REQUESTED);
		return;
	}
	if (now - fMark >= 1000000) {
		char title[160];
		snprintf(title, sizeof(title), "%s  %s  %d fps", Device()->Name(),
			present_name(PresentMode()), gFrames - fMarkFrames);
		BMessage message(kMsgTitle);
		message.AddString("title", title);
		/* The window may be waiting for this thread, so do not wait. */
		fWindow.SendMessage(&message, (BHandler*)NULL, 0);
		fMark = now;
		fMarkFrames = gFrames;
	}
	RequestFrame();
}


status_t
WindowTeapot::_MakeBuffers()
{
	status_t status = _MakeBuffer(fMesh.vertices,
		fMesh.vertexCount * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		fVertexBuffer, fVertexMemory);
	if (status != B_OK)
		return status;
	return _MakeBuffer(fMesh.indices, fMesh.indexCount * sizeof(uint32_t),
		VK_BUFFER_USAGE_INDEX_BUFFER_BIT, fIndexBuffer, fIndexMemory);
}


status_t
WindowTeapot::_MakeBuffer(const void* data, VkDeviceSize size,
	VkBufferUsageFlags usage, VkBuffer& buffer, VkDeviceMemory& memory)
{
	VkDevice device = Device()->Device();
	VkBufferCreateInfo bufferInfo = {};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = size;
	bufferInfo.usage = usage;
	VkResult result = vkCreateBuffer(device, &bufferInfo, NULL, &buffer);
	if (result != VK_SUCCESS)
		return status_of(result);
	VkMemoryRequirements requirements;
	vkGetBufferMemoryRequirements(device, buffer, &requirements);
	VkMemoryAllocateInfo alloc = {};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = requirements.size;
	alloc.memoryTypeIndex = memory_type(Device()->PhysicalDevice(),
		requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
			| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	result = vkAllocateMemory(device, &alloc, NULL, &memory);
	if (result == VK_SUCCESS)
		result = vkBindBufferMemory(device, buffer, memory, 0);
	void* mapped = NULL;
	if (result == VK_SUCCESS)
		result = vkMapMemory(device, memory, 0, size, 0, &mapped);
	if (result != VK_SUCCESS)
		return status_of(result);
	memcpy(mapped, data, size);
	vkUnmapMemory(device, memory);
	return B_OK;
}


status_t
WindowTeapot::_MakePass(const vulkan_swapchain& swapchain)
{
	VkAttachmentDescription attachments[2] = {};
	attachments[0].format = swapchain.format;
	attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
	attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	attachments[1].format = VK_FORMAT_D32_SFLOAT;
	attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
	attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	VkAttachmentReference color = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkAttachmentReference depth = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
	VkSubpassDescription subpass = {};
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &color;
	subpass.pDepthStencilAttachment = &depth;
	/* Frames in flight share the depth image: a frame's depth clear waits
	 * for the previous frame's depth writes, and its colour writes wait
	 * for the image the acquire semaphore gave. */
	VkSubpassDependency dependency = {};
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		| VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		| VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	dependency.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
		| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT
		| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	VkRenderPassCreateInfo passInfo = {};
	passInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	passInfo.attachmentCount = 2;
	passInfo.pAttachments = attachments;
	passInfo.subpassCount = 1;
	passInfo.pSubpasses = &subpass;
	passInfo.dependencyCount = 1;
	passInfo.pDependencies = &dependency;
	return status_of(vkCreateRenderPass(Device()->Device(), &passInfo, NULL,
		&fPass));
}


status_t
WindowTeapot::_MakePipeline()
{
	VkDevice device = Device()->Device();
	VkShaderModuleCreateInfo shaderInfo = {};
	shaderInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	shaderInfo.codeSize = kTeapotVertSpvWords * 4;
	shaderInfo.pCode = kTeapotVertSpv;
	VkResult result = vkCreateShaderModule(device, &shaderInfo, NULL,
		&fVertexShader);
	if (result != VK_SUCCESS)
		return status_of(result);
	shaderInfo.codeSize = kTeapotFragSpvWords * 4;
	shaderInfo.pCode = kTeapotFragSpv;
	result = vkCreateShaderModule(device, &shaderInfo, NULL, &fFragmentShader);
	if (result != VK_SUCCESS)
		return status_of(result);
	VkPushConstantRange range = {};
	range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
	range.size = sizeof(float) * 16;
	VkPipelineLayoutCreateInfo layoutInfo = {};
	layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layoutInfo.pushConstantRangeCount = 1;
	layoutInfo.pPushConstantRanges = &range;
	result = vkCreatePipelineLayout(device, &layoutInfo, NULL, &fLayout);
	if (result != VK_SUCCESS)
		return status_of(result);
	VkPipelineShaderStageCreateInfo stages[2] = {};
	stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = fVertexShader;
	stages[0].pName = "main";
	stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = fFragmentShader;
	stages[1].pName = "main";
	VkVertexInputBindingDescription binding = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
	VkVertexInputAttributeDescription attributes[2] = {};
	attributes[0].location = 0;
	attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
	attributes[1].location = 1;
	attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
	attributes[1].offset = 12;
	VkPipelineVertexInputStateCreateInfo vertex = {};
	vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertex.vertexBindingDescriptionCount = 1;
	vertex.pVertexBindingDescriptions = &binding;
	vertex.vertexAttributeDescriptionCount = 2;
	vertex.pVertexAttributeDescriptions = attributes;
	VkPipelineInputAssemblyStateCreateInfo assembly = {};
	assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo viewportState = {};
	viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewportState.viewportCount = 1;
	viewportState.scissorCount = 1;
	VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
	VkPipelineDynamicStateCreateInfo dynamic = {};
	dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic.dynamicStateCount = 2;
	dynamic.pDynamicStates = dynamics;
	VkPipelineRasterizationStateCreateInfo raster = {};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	raster.lineWidth = 1;
	VkPipelineMultisampleStateCreateInfo samples = {};
	samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
	VkPipelineDepthStencilStateCreateInfo depthState = {};
	depthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	depthState.depthTestEnable = VK_TRUE;
	depthState.depthWriteEnable = VK_TRUE;
	depthState.depthCompareOp = VK_COMPARE_OP_LESS;
	VkPipelineColorBlendAttachmentState blend = {};
	blend.colorWriteMask = 0xf;
	VkPipelineColorBlendStateCreateInfo blendState = {};
	blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blendState.attachmentCount = 1;
	blendState.pAttachments = &blend;
	VkGraphicsPipelineCreateInfo pipeInfo = {};
	pipeInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipeInfo.stageCount = 2;
	pipeInfo.pStages = stages;
	pipeInfo.pVertexInputState = &vertex;
	pipeInfo.pInputAssemblyState = &assembly;
	pipeInfo.pViewportState = &viewportState;
	pipeInfo.pRasterizationState = &raster;
	pipeInfo.pMultisampleState = &samples;
	pipeInfo.pDepthStencilState = &depthState;
	pipeInfo.pColorBlendState = &blendState;
	pipeInfo.pDynamicState = &dynamic;
	pipeInfo.layout = fLayout;
	pipeInfo.renderPass = fPass;
	return status_of(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1,
		&pipeInfo, NULL, &fPipeline));
}


status_t
WindowTeapot::_MakeDepth(const vulkan_swapchain& swapchain)
{
	VkDevice device = Device()->Device();
	VkPhysicalDevice gpu = Device()->PhysicalDevice();
	VkImageCreateInfo depthInfo = {};
	depthInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	depthInfo.imageType = VK_IMAGE_TYPE_2D;
	depthInfo.format = VK_FORMAT_D32_SFLOAT;
	depthInfo.extent.width = swapchain.extent.width;
	depthInfo.extent.height = swapchain.extent.height;
	depthInfo.extent.depth = 1;
	depthInfo.mipLevels = 1;
	depthInfo.arrayLayers = 1;
	depthInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	depthInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	VkResult result = vkCreateImage(device, &depthInfo, NULL, &fDepth);
	if (result != VK_SUCCESS)
		return status_of(result);
	VkMemoryRequirements requirements;
	vkGetImageMemoryRequirements(device, fDepth, &requirements);
	VkMemoryAllocateInfo alloc = {};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = requirements.size;
	alloc.memoryTypeIndex = memory_type(gpu, requirements.memoryTypeBits,
		VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	result = vkAllocateMemory(device, &alloc, NULL, &fDepthMemory);
	if (result == VK_SUCCESS)
		result = vkBindImageMemory(device, fDepth, fDepthMemory, 0);
	if (result != VK_SUCCESS)
		return status_of(result);
	VkImageViewCreateInfo viewInfo = {};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = fDepth;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = VK_FORMAT_D32_SFLOAT;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.layerCount = 1;
	return status_of(vkCreateImageView(device, &viewInfo, NULL, &fDepthView));
}


void
WindowTeapot::_DestroySizes()
{
	VkDevice device = Device()->Device();
	for (size_t i = 0; i < fFramebuffers.size(); i++)
		vkDestroyFramebuffer(device, fFramebuffers[i], NULL);
	fFramebuffers.clear();
	vkDestroyImageView(device, fDepthView, NULL);
	vkDestroyImage(device, fDepth, NULL);
	vkFreeMemory(device, fDepthMemory, NULL);
	fDepthView = VK_NULL_HANDLE;
	fDepth = VK_NULL_HANDLE;
	fDepthMemory = VK_NULL_HANDLE;
}


int
run_window(int cube, int seconds, int presentMode)
{
	Mesh mesh = cube ? build_cube() : build_teapot();
	BApplication* app = new BApplication("application/x-vnd.R5OS-VulkanTeapot");
	WindowHost* host = new WindowHost(mesh, seconds);
	/* A mode that the window does not have becomes FIFO. */
	host->Teapot()->SetPresentMode((VkPresentModeKHR)presentMode);
	host->Show();
	app->Run();
	delete app;

	if (gError != B_OK)
		fprintf(stderr, "window %s\n", strerror(gError));
	else if (seconds > 0) {
		double took = (double)(gEnded - gStarted) / 1000000.0;
		printf("window fps %.1f frames %d over %.1f s\n",
			took > 0 ? gFrames / took : 0.0, gFrames, took);
	}
	printf("device lost %s\n", gDeviceLost ? "yes" : "no");
	fflush(stdout);
	free(mesh.vertices);
	free(mesh.indices);
	return gError == B_OK ? 0 : 1;
}
