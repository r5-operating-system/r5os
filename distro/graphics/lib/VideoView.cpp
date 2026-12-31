/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * docs/design/GRAPHICS-KIT.md, "BVideoView".
 */


#include <VideoView.h>

#include "SharedDevice.h"
#include "VideoPicturePrivate.h"

#include <Autolock.h>
#include <Bitmap.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <new>
#include <vector>

#include "video_spv.h"


using namespace BPrivate::media;


namespace BGraphicsKit {


// What BVulkanView makes without options.
static const VkFormat kViewFormat = VK_FORMAT_B8G8R8A8_UNORM;

// As the FFmpeg add-on has it: a difference in shape below this is a rounding
// in the file.
static const float kShapeLimit = 1.01;

// Fits the largest sample, and what a copy to an image needs.
static const VkDeviceSize kUploadAlign = 16;


// The same as in video.frag.
struct video_constants {
	float		matrix[3][4];
	float		source[4];
	float		chroma[4];
	float		footprint[2];
	int32		planeCount;
	int32		smoothly;
};

struct overlay_bitmap {
	uint32				width;
	uint32				height;
	std::vector<uint32>	pixels;
};

struct texture {
	VkImage				image;
	VkDeviceMemory		memory;
	VkImageView			view;
	VkFormat			format;
	uint32				width;
	uint32				height;
	uint32				depth;
};

// Pixels in memory that go to a texture in this frame.
struct upload {
	VkImage				image;
	const uint8*		data;
	uint32				bytesPerRow;
	uint32				rowBytes;
	uint32				width;
	uint32				height;
	uint32				depth;
	VkDeviceSize		offset;
};

// What a frame uses. It can change when the GPU is done with that frame.
struct video_slot {
	VkDescriptorSet		set;
	VkBuffer			buffer;
	VkDeviceMemory		memory;
	void*				mapped;
	VkDeviceSize		size;
	std::vector<VkImageView> views;
	std::vector<texture> old;
	BVideoPicture		picture;

	video_slot()
		:
		set(VK_NULL_HANDLE),
		buffer(VK_NULL_HANDLE),
		memory(VK_NULL_HANDLE),
		mapped(NULL),
		size(0)
	{
	}
};


class BVideoView::Private {
public:
								Private();

			status_t			Connect(SharedDevice* device);
			void				Disconnect();
			void				EmptySlot(video_slot& slot);

			status_t			UploadPicture(const decoder_picture& picture,
									video_slot& slot,
									std::vector<upload>& uploads);
			status_t			UploadTable(const decoder_picture& picture,
									video_slot& slot,
									std::vector<upload>& uploads);
			status_t			UploadOverlay(const overlay_bitmap& bitmap,
									video_slot& slot,
									std::vector<upload>& uploads);
			status_t			RecordUploads(VkCommandBuffer commands,
									video_slot& slot,
									std::vector<upload>& uploads);
			status_t			UseImages(BVulkanView* view,
									VkCommandBuffer commands,
									video_slot& slot, VkImageView* _views);
	static	void				Submitted(void* data, bool submitted);
	static	void				Hidden(void* data, uint32 slot);

			// Of any thread, under this lock.
			BLocker				fLock;
			BVideoPicture		fPicture;
			BRect				fFrame;
			BRect				fBounds;
			bool				fSmooth;
			std::shared_ptr<const overlay_bitmap> fOverlay;
			BPoint				fOverlayWhere;

			// Of the drawing thread.
			SharedDevice*		fDevice;
			VkSampler			fSampler;
			VkDescriptorSetLayout fSetLayout;
			VkDescriptorPool	fPool;
			VkPipelineLayout	fLayout;
			VkPipeline			fVideoPipeline;
			VkPipeline			fTablePipeline;
									// for HDR films, made with the first one
			VkPipeline			fOverlayPipeline;
			video_slot			fSlots[B_VULKAN_FRAMES_IN_FLIGHT];
			texture				fPlanes[kMaxPicturePlanes];
			int64				fUploaded;
									// the number of the picture in fPlanes
			texture				fTable;
			int64				fUploadedTable;
									// its number
			texture				fOverlayTexture;
			std::shared_ptr<const overlay_bitmap> fUploadedOverlay;

			// Between Render() and the submit.
			const decoder_picture* fLocked;
			picture_image		fImages[kMaxPicturePlanes];

private:
			status_t			_MakePipeline(const uint32* code, size_t size,
									bool blend, VkPipeline* _pipeline,
									const float* constant = NULL);
			status_t			_FindMemory(
									const VkMemoryRequirements& needs,
									VkMemoryPropertyFlags flags,
									VkDeviceMemory* _memory);
			status_t			_SetTexture(texture& target, video_slot& slot,
									VkFormat format, uint32 width,
									uint32 height, uint32 depth = 1);
			void				_DestroyTexture(texture& target);
			status_t			_SetSize(video_slot& slot,
									VkDeviceSize size);
			void				_DestroyBuffer(video_slot& slot);
			status_t			_Check(VkResult result);
};


static VkFormat
plane_format(const picture_plane& plane)
{
	switch (plane.channels * 8 + plane.bytes_per_channel) {
		case 1 * 8 + 1:
			return VK_FORMAT_R8_UNORM;
		case 1 * 8 + 2:
			return VK_FORMAT_R16_UNORM;
		case 2 * 8 + 1:
			return VK_FORMAT_R8G8_UNORM;
		case 2 * 8 + 2:
			return VK_FORMAT_R16G16_UNORM;
		case 4 * 8 + 1:
			return VK_FORMAT_B8G8R8A8_UNORM;
		default:
			return VK_FORMAT_UNDEFINED;
	}
}


/*!	Where a picture goes, in the units of the view, as left, top, width and
	height.
*/
static void
place_picture(const decoder_picture& picture, BRect frame, BRect bounds,
	float* place)
{
	float shape = picture.shape;
	if (!frame.IsValid()) {
		frame = bounds;
		shape = picture.aspect * (frame.Height() + 1) / (frame.Width() + 1);
	} else if (shape < kShapeLimit && shape > 1 / kShapeLimit)
		shape = 1;

	const float width = frame.Width() + 1;
	const float height = frame.Height() + 1;
	place[2] = shape < 1 ? width * shape : width;
	place[3] = shape > 1 ? height / shape : height;
	place[0] = frame.left + (width - place[2]) / 2;
	place[1] = frame.top + (height - place[3]) / 2;
}


/*!	Whole pixels, so that the edge is sharp.

	\returns false when nothing is left of it.
*/
static bool
set_viewport(SharedDevice& d, VkCommandBuffer commands, const float* place,
	const float* scale, VkViewport& viewport)
{
	viewport.x = roundf(place[0] * scale[0]);
	viewport.y = roundf(place[1] * scale[1]);
	viewport.width = roundf((place[0] + place[2]) * scale[0]) - viewport.x;
	viewport.height = roundf((place[1] + place[3]) * scale[1]) - viewport.y;
	viewport.minDepth = 0;
	viewport.maxDepth = 1;
	const float limit = 16384;
	if (!(viewport.width >= 1 && viewport.height >= 1
			&& viewport.width <= limit && viewport.height <= limit
			&& fabsf(viewport.x) <= limit && fabsf(viewport.y) <= limit)) {
		return false;
	}
	d.CmdSetViewport(commands, 0, 1, &viewport);
	return true;
}


static VkImageMemoryBarrier2
image_barrier(VkImage image)
{
	VkImageMemoryBarrier2 barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.layerCount = 1;
	return barrier;
}


static void
record_barriers(SharedDevice& d, VkCommandBuffer commands,
	const VkImageMemoryBarrier2* barriers, uint32 count)
{
	VkDependencyInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	info.imageMemoryBarrierCount = count;
	info.pImageMemoryBarriers = barriers;
	d.CmdPipelineBarrier2(commands, &info);
}


// #pragma mark - BVideoView::Private


BVideoView::Private::Private()
	:
	fLock("Video view"),
	fSmooth(true),
	fDevice(NULL),
	fSampler(VK_NULL_HANDLE),
	fSetLayout(VK_NULL_HANDLE),
	fPool(VK_NULL_HANDLE),
	fLayout(VK_NULL_HANDLE),
	fVideoPipeline(VK_NULL_HANDLE),
	fTablePipeline(VK_NULL_HANDLE),
	fOverlayPipeline(VK_NULL_HANDLE),
	fPlanes(),
	fUploaded(0),
	fTable(),
	fUploadedTable(0),
	fOverlayTexture(),
	fLocked(NULL),
	fImages()
{
}


status_t
BVideoView::Private::_Check(VkResult result)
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


/*!	Makes what stays the same. Disconnect() cleans up, also when this stops
	half way.
*/
status_t
BVideoView::Private::Connect(SharedDevice* device)
{
	fDevice = device;
	SharedDevice& d = *device;

	const VkFormat formats[] = {VK_FORMAT_R8_UNORM, VK_FORMAT_R16_UNORM,
		VK_FORMAT_R8G8_UNORM, VK_FORMAT_R16G16_UNORM,
		VK_FORMAT_B8G8R8A8_UNORM};
	const VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
		| VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
		| VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
	for (VkFormat format : formats) {
		VkFormatProperties properties;
		d.GetPhysicalDeviceFormatProperties(d.fPhysicalDevice, format,
			&properties);
		if ((properties.optimalTilingFeatures & needed) != needed)
			return B_NOT_SUPPORTED;
	}

	VkSamplerCreateInfo sampler = {};
	sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	sampler.magFilter = VK_FILTER_LINEAR;
	sampler.minFilter = VK_FILTER_LINEAR;
	sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	VkResult result = d.CreateSampler(d.fDevice, &sampler, NULL, &fSampler);

	VkDescriptorSetLayoutBinding bindings[3] = {};
	for (uint32 i = 0; i < 3; i++) {
		bindings[i].binding = i;
		bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bindings[i].descriptorCount = i == 0 ? kMaxPicturePlanes : 1;
		bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	}
	VkDescriptorSetLayoutCreateInfo setLayout = {};
	setLayout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	setLayout.bindingCount = 3;
	setLayout.pBindings = bindings;
	if (result == VK_SUCCESS) {
		result = d.CreateDescriptorSetLayout(d.fDevice, &setLayout, NULL,
			&fSetLayout);
	}

	VkDescriptorPoolSize poolSize = {};
	poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	poolSize.descriptorCount = (kMaxPicturePlanes + 2)
		* B_VULKAN_FRAMES_IN_FLIGHT;
	VkDescriptorPoolCreateInfo pool = {};
	pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	pool.maxSets = B_VULKAN_FRAMES_IN_FLIGHT;
	pool.poolSizeCount = 1;
	pool.pPoolSizes = &poolSize;
	if (result == VK_SUCCESS)
		result = d.CreateDescriptorPool(d.fDevice, &pool, NULL, &fPool);
	for (int i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT && result == VK_SUCCESS;
			i++) {
		VkDescriptorSetAllocateInfo allocate = {};
		allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocate.descriptorPool = fPool;
		allocate.descriptorSetCount = 1;
		allocate.pSetLayouts = &fSetLayout;
		result = d.AllocateDescriptorSets(d.fDevice, &allocate,
			&fSlots[i].set);
	}

	VkPushConstantRange constants = {};
	constants.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	constants.size = sizeof(video_constants);
	VkPipelineLayoutCreateInfo layout = {};
	layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layout.setLayoutCount = 1;
	layout.pSetLayouts = &fSetLayout;
	layout.pushConstantRangeCount = 1;
	layout.pPushConstantRanges = &constants;
	if (result == VK_SUCCESS)
		result = d.CreatePipelineLayout(d.fDevice, &layout, NULL, &fLayout);

	status_t status = _Check(result);
	if (status == B_OK) {
		status = _MakePipeline(kVideoFragSpv, sizeof(kVideoFragSpv), false,
			&fVideoPipeline);
	}
	if (status == B_OK) {
		status = _MakePipeline(kOverlayFragSpv, sizeof(kOverlayFragSpv), true,
			&fOverlayPipeline);
	}
	return status;
}


/*!	With "constant" for the first constant of the shader, when it has one. */
status_t
BVideoView::Private::_MakePipeline(const uint32* code, size_t size, bool blend,
	VkPipeline* _pipeline, const float* constant)
{
	SharedDevice& d = *fDevice;
	VkPipelineShaderStageCreateInfo stages[2] = {};
	VkResult result = VK_SUCCESS;
	for (int i = 0; i < 2 && result == VK_SUCCESS; i++) {
		VkShaderModuleCreateInfo module = {};
		module.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		module.codeSize = i == 0 ? sizeof(kVideoVertSpv) : size;
		module.pCode = i == 0 ? kVideoVertSpv : code;
		stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT
			: VK_SHADER_STAGE_FRAGMENT_BIT;
		stages[i].pName = "main";
		result = d.CreateShaderModule(d.fDevice, &module, NULL,
			&stages[i].module);
	}

	const VkSpecializationMapEntry entry = {0, 0, sizeof(float)};
	VkSpecializationInfo constants = {};
	constants.mapEntryCount = 1;
	constants.pMapEntries = &entry;
	constants.dataSize = sizeof(float);
	constants.pData = constant;
	if (constant != NULL)
		stages[1].pSpecializationInfo = &constants;

	VkPipelineVertexInputStateCreateInfo vertex = {};
	vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	VkPipelineInputAssemblyStateCreateInfo assembly = {};
	assembly.sType
		= VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
	VkPipelineViewportStateCreateInfo viewport = {};
	viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport.viewportCount = 1;
	viewport.scissorCount = 1;
	VkPipelineRasterizationStateCreateInfo raster = {};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.lineWidth = 1;
	VkPipelineMultisampleStateCreateInfo samples = {};
	samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
	VkPipelineColorBlendAttachmentState attachment = {};
	attachment.blendEnable = blend;
	attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
	attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT
		| VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT
		| VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo colors = {};
	colors.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	colors.attachmentCount = 1;
	colors.pAttachments = &attachment;
	const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR};
	VkPipelineDynamicStateCreateInfo dynamic = {};
	dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic.dynamicStateCount = 2;
	dynamic.pDynamicStates = states;
	VkPipelineRenderingCreateInfo rendering = {};
	rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
	rendering.colorAttachmentCount = 1;
	rendering.pColorAttachmentFormats = &kViewFormat;

	VkGraphicsPipelineCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	info.pNext = &rendering;
	info.stageCount = 2;
	info.pStages = stages;
	info.pVertexInputState = &vertex;
	info.pInputAssemblyState = &assembly;
	info.pViewportState = &viewport;
	info.pRasterizationState = &raster;
	info.pMultisampleState = &samples;
	info.pColorBlendState = &colors;
	info.pDynamicState = &dynamic;
	info.layout = fLayout;
	if (result == VK_SUCCESS) {
		result = d.CreateGraphicsPipelines(d.fDevice, VK_NULL_HANDLE, 1, &info,
			NULL, _pipeline);
	}
	for (int i = 0; i < 2; i++)
		d.DestroyShaderModule(d.fDevice, stages[i].module, NULL);
	return _Check(result);
}


/*!	The GPU is done with everything. */
void
BVideoView::Private::Disconnect()
{
	if (fDevice == NULL)
		return;
	SharedDevice& d = *fDevice;
	for (int i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT; i++) {
		EmptySlot(fSlots[i]);
		_DestroyBuffer(fSlots[i]);
		fSlots[i].set = VK_NULL_HANDLE;
	}
	for (int i = 0; i < kMaxPicturePlanes; i++)
		_DestroyTexture(fPlanes[i]);
	fUploaded = 0;
	_DestroyTexture(fTable);
	fUploadedTable = 0;
	_DestroyTexture(fOverlayTexture);
	fUploadedOverlay.reset();

	d.DestroyPipeline(d.fDevice, fVideoPipeline, NULL);
	d.DestroyPipeline(d.fDevice, fTablePipeline, NULL);
	d.DestroyPipeline(d.fDevice, fOverlayPipeline, NULL);
	d.DestroyPipelineLayout(d.fDevice, fLayout, NULL);
	d.DestroyDescriptorPool(d.fDevice, fPool, NULL);
	d.DestroyDescriptorSetLayout(d.fDevice, fSetLayout, NULL);
	d.DestroySampler(d.fDevice, fSampler, NULL);
	fVideoPipeline = fTablePipeline = fOverlayPipeline = VK_NULL_HANDLE;
	fLayout = VK_NULL_HANDLE;
	fPool = VK_NULL_HANDLE;
	fSetLayout = VK_NULL_HANDLE;
	fSampler = VK_NULL_HANDLE;
	fDevice = NULL;
}


/*!	The GPU is done with the frame of this slot. */
void
BVideoView::Private::EmptySlot(video_slot& slot)
{
	for (size_t i = 0; i < slot.views.size(); i++)
		fDevice->DestroyImageView(fDevice->fDevice, slot.views[i], NULL);
	slot.views.clear();
	for (size_t i = 0; i < slot.old.size(); i++)
		_DestroyTexture(slot.old[i]);
	slot.old.clear();
	slot.picture.Unset();
}


status_t
BVideoView::Private::_FindMemory(const VkMemoryRequirements& needs,
	VkMemoryPropertyFlags flags, VkDeviceMemory* _memory)
{
	VkPhysicalDeviceMemoryProperties properties;
	fDevice->GetPhysicalDeviceMemoryProperties(fDevice->fPhysicalDevice,
		&properties);
	for (uint32 i = 0; i < properties.memoryTypeCount; i++) {
		if ((needs.memoryTypeBits & (1u << i)) == 0
			|| (properties.memoryTypes[i].propertyFlags & flags) != flags) {
			continue;
		}
		VkMemoryAllocateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		info.allocationSize = needs.size;
		info.memoryTypeIndex = i;
		return _Check(fDevice->AllocateMemory(fDevice->fDevice, &info, NULL,
			_memory));
	}
	return B_NOT_SUPPORTED;
}


/*!	Makes the texture again when it has another size or format. The former one
	goes with this slot: this frame ends after the ones that still use it.
*/
status_t
BVideoView::Private::_SetTexture(texture& target, video_slot& slot,
	VkFormat format, uint32 width, uint32 height, uint32 depth)
{
	if (target.view != VK_NULL_HANDLE && target.format == format
		&& target.width == width && target.height == height
		&& target.depth == depth) {
		return B_OK;
	}
	if (target.image != VK_NULL_HANDLE)
		slot.old.push_back(target);
	target = texture();
	target.format = format;
	target.width = width;
	target.height = height;
	target.depth = depth;

	SharedDevice& d = *fDevice;
	const uint32 limit = depth > 1
		? d.fProperties.limits.maxImageDimension3D
		: d.fProperties.limits.maxImageDimension2D;
	if (width > limit || height > limit)
		return B_NOT_SUPPORTED;
	VkImageCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
	info.format = format;
	info.extent.width = width;
	info.extent.height = height;
	info.extent.depth = depth;
	info.mipLevels = 1;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	status_t status = _Check(d.CreateImage(d.fDevice, &info, NULL,
		&target.image));
	if (status != B_OK)
		return status;

	VkMemoryRequirements needs;
	d.GetImageMemoryRequirements(d.fDevice, target.image, &needs);
	status = _FindMemory(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		&target.memory);
	if (status != B_OK)
		return status;
	status = _Check(d.BindImageMemory(d.fDevice, target.image, target.memory,
		0));
	if (status != B_OK)
		return status;

	VkImageViewCreateInfo view = {};
	view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	view.image = target.image;
	view.viewType = depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
	view.format = format;
	view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	view.subresourceRange.levelCount = 1;
	view.subresourceRange.layerCount = 1;
	return _Check(d.CreateImageView(d.fDevice, &view, NULL, &target.view));
}


void
BVideoView::Private::_DestroyTexture(texture& target)
{
	SharedDevice& d = *fDevice;
	d.DestroyImageView(d.fDevice, target.view, NULL);
	d.DestroyImage(d.fDevice, target.image, NULL);
	d.FreeMemory(d.fDevice, target.memory, NULL);
	target = texture();
}


status_t
BVideoView::Private::_SetSize(video_slot& slot, VkDeviceSize size)
{
	if (slot.size >= size)
		return B_OK;
	_DestroyBuffer(slot);

	SharedDevice& d = *fDevice;
	VkBufferCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = size;
	info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	status_t status = _Check(d.CreateBuffer(d.fDevice, &info, NULL,
		&slot.buffer));
	if (status != B_OK)
		return status;
	VkMemoryRequirements needs;
	d.GetBufferMemoryRequirements(d.fDevice, slot.buffer, &needs);
	status = _FindMemory(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
		| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &slot.memory);
	if (status == B_OK) {
		status = _Check(d.BindBufferMemory(d.fDevice, slot.buffer,
			slot.memory, 0));
	}
	if (status == B_OK) {
		status = _Check(d.MapMemory(d.fDevice, slot.memory, 0, VK_WHOLE_SIZE,
			0, &slot.mapped));
	}
	if (status == B_OK)
		slot.size = size;
	return status;
}


void
BVideoView::Private::_DestroyBuffer(video_slot& slot)
{
	SharedDevice& d = *fDevice;
	d.DestroyBuffer(d.fDevice, slot.buffer, NULL);
	d.FreeMemory(d.fDevice, slot.memory, NULL);
	slot.buffer = VK_NULL_HANDLE;
	slot.memory = VK_NULL_HANDLE;
	slot.mapped = NULL;
	slot.size = 0;
}


/*!	A picture in memory. */
status_t
BVideoView::Private::UploadPicture(const decoder_picture& picture,
	video_slot& slot, std::vector<upload>& uploads)
{
	for (uint32 i = 0; i < picture.plane_count; i++) {
		const picture_plane& plane = picture.planes[i];
		const VkFormat format = plane_format(plane);
		if (format == VK_FORMAT_UNDEFINED)
			return B_NOT_SUPPORTED;
		status_t status = _SetTexture(fPlanes[i], slot, format, plane.width,
			plane.height);
		if (status != B_OK)
			return status;
		upload copy = {};
		copy.image = fPlanes[i].image;
		copy.data = (const uint8*)plane.data;
		copy.bytesPerRow = plane.bytes_per_row;
		copy.rowBytes = plane.width * plane.channels * plane.bytes_per_channel;
		copy.width = plane.width;
		copy.height = plane.height;
		copy.depth = 1;
		uploads.push_back(copy);
	}
	return B_OK;
}


/*!	The colors of an HDR film. They are the same for the whole film. */
status_t
BVideoView::Private::UploadTable(const decoder_picture& picture,
	video_slot& slot, std::vector<upload>& uploads)
{
	SharedDevice& d = *fDevice;
	const VkFormat format = VK_FORMAT_R16G16B16A16_SNORM;
	if (fTablePipeline == VK_NULL_HANDLE) {
		const VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
			| VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
			| VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
		VkFormatProperties properties;
		d.GetPhysicalDeviceFormatProperties(d.fPhysicalDevice, format,
			&properties);
		if ((properties.optimalTilingFeatures & needed) != needed)
			return B_NOT_SUPPORTED;

		const float scale = 32767.0f / picture.table_one;
		status_t status = _MakePipeline(kHdrFragSpv, sizeof(kHdrFragSpv),
			false, &fTablePipeline, &scale);
		if (status != B_OK)
			return status;
	}

	const uint32 size = picture.table_size;
	status_t status = _SetTexture(fTable, slot, format, size, size, size);
	if (status != B_OK)
		return status;
	upload copy = {};
	copy.image = fTable.image;
	copy.data = (const uint8*)picture.table;
	copy.bytesPerRow = copy.rowBytes = size * 4 * sizeof(int16);
	copy.width = copy.height = copy.depth = size;
	uploads.push_back(copy);
	return B_OK;
}


status_t
BVideoView::Private::UploadOverlay(const overlay_bitmap& bitmap,
	video_slot& slot, std::vector<upload>& uploads)
{
	status_t status = _SetTexture(fOverlayTexture, slot,
		VK_FORMAT_B8G8R8A8_UNORM, bitmap.width, bitmap.height);
	if (status != B_OK)
		return status;
	upload copy = {};
	copy.image = fOverlayTexture.image;
	copy.data = (const uint8*)bitmap.pixels.data();
	copy.bytesPerRow = copy.rowBytes = bitmap.width * 4;
	copy.width = bitmap.width;
	copy.height = bitmap.height;
	copy.depth = 1;
	uploads.push_back(copy);
	return B_OK;
}


status_t
BVideoView::Private::RecordUploads(VkCommandBuffer commands, video_slot& slot,
	std::vector<upload>& uploads)
{
	if (uploads.empty())
		return B_OK;

	SharedDevice& d = *fDevice;
	VkDeviceSize size = 0;
	for (upload& copy : uploads) {
		copy.offset = size;
		size += (VkDeviceSize)copy.rowBytes * copy.height * copy.depth;
		size = (size + kUploadAlign - 1) / kUploadAlign * kUploadAlign;
	}
	status_t status = _SetSize(slot, size);
	if (status != B_OK)
		return status;

	std::vector<VkImageMemoryBarrier2> barriers;
	for (const upload& copy : uploads) {
		uint8* target = (uint8*)slot.mapped + copy.offset;
		const uint32 rows = copy.height * copy.depth;
		if (copy.bytesPerRow == copy.rowBytes)
			memcpy(target, copy.data, (size_t)copy.rowBytes * rows);
		else {
			for (uint32 y = 0; y < rows; y++) {
				memcpy(target + (size_t)y * copy.rowBytes,
					copy.data + (size_t)y * copy.bytesPerRow, copy.rowBytes);
			}
		}
		// The frame before this one can still read the texture.
		VkImageMemoryBarrier2 barrier = image_barrier(copy.image);
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
		barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barriers.push_back(barrier);
	}
	record_barriers(d, commands, barriers.data(), barriers.size());

	for (const upload& copy : uploads) {
		VkBufferImageCopy region = {};
		region.bufferOffset = copy.offset;
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.imageSubresource.layerCount = 1;
		region.imageExtent.width = copy.width;
		region.imageExtent.height = copy.height;
		region.imageExtent.depth = copy.depth;
		d.CmdCopyBufferToImage(commands, slot.buffer, copy.image,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	}

	for (VkImageMemoryBarrier2& barrier : barriers) {
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
		barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}
	record_barriers(d, commands, barriers.data(), barriers.size());
	return B_OK;
}


/*!	The picture of the slot is on the GPU. Its images stay locked until
	Submitted(): the decoder may need them for the next pictures.
*/
status_t
BVideoView::Private::UseImages(BVulkanView* view, VkCommandBuffer commands,
	video_slot& slot, VkImageView* _views)
{
	SharedDevice& d = *fDevice;
	const decoder_picture& picture = *fLocked;

	VkImageMemoryBarrier2 barriers[kMaxPicturePlanes];
	for (uint32 i = 0; i < picture.image_count; i++) {
		picture_image& image = fImages[i];
		// The wait is in the same stage, so this comes after it.
		barriers[i] = image_barrier((VkImage)image.image);
		barriers[i].srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		barriers[i].dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		barriers[i].dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
		barriers[i].oldLayout = (VkImageLayout)image.layout;
		barriers[i].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		view->AddWait((VkSemaphore)image.semaphore, image.value,
			VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
		image.value++;
		view->AddSignal((VkSemaphore)image.semaphore, image.value,
			VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
		image.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		image.access = VK_ACCESS_SHADER_READ_BIT;
	}
	record_barriers(d, commands, barriers, picture.image_count);

	for (uint32 i = 0; i < picture.plane_count; i++) {
		const picture_plane& plane = picture.planes[i];
		// The image can have a use, such as decoding, that the format of one
		// plane does not have.
		VkImageViewUsageCreateInfo usage = {};
		usage.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO;
		usage.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
		VkImageViewCreateInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		info.pNext = &usage;
		info.image = (VkImage)fImages[plane.image].image;
		info.viewType = VK_IMAGE_VIEW_TYPE_2D;
		info.format = plane_format(plane);
		info.subresourceRange.aspectMask = plane.aspect;
		info.subresourceRange.levelCount = 1;
		info.subresourceRange.layerCount = 1;
		status_t status = _Check(d.CreateImageView(d.fDevice, &info, NULL,
			&_views[i]));
		if (status != B_OK)
			return status;
		slot.views.push_back(_views[i]);
	}
	return B_OK;
}


/*!	BVulkanView calls this once for a Render() that asked for it. */
/*static*/ void
BVideoView::Private::Submitted(void* data, bool submitted)
{
	Private* self = (Private*)data;
	self->fLocked->unlock_images(self->fLocked->cookie,
		submitted ? self->fImages : NULL);
	self->fLocked = NULL;
}


/*!	BVulkanView calls this while nobody sees the view. The next frame starts
	with the picture of that moment, so the ones of before can go back to the
	decoder.
*/
/*static*/ void
BVideoView::Private::Hidden(void* data, uint32 slot)
{
	Private* self = (Private*)data;
	self->EmptySlot(self->fSlots[slot]);
}


// #pragma mark - BVideoView


BVideoView::BVideoView(BRect frame, const char* name, uint32 resizingMode,
	uint32 flags)
	:
	BVulkanView(frame, name, resizingMode, flags),
	fPrivate(new Private)
{
}


BVideoView::BVideoView(const char* name, uint32 flags)
	:
	BVulkanView(name, flags),
	fPrivate(new Private)
{
}


BVideoView::~BVideoView()
{
	delete fPrivate;
}


void
BVideoView::SetPicture(const BVideoPicture& picture)
{
	// The last reference goes without the lock.
	BVideoPicture former;
	{
		BAutolock _(fPrivate->fLock);
		former = fPrivate->fPicture;
		fPrivate->fPicture = picture;
	}
	RequestFrame();
}


void
BVideoView::SetVideoFrame(BRect frame)
{
	{
		BAutolock _(fPrivate->fLock);
		if (frame == fPrivate->fFrame)
			return;
		fPrivate->fFrame = frame;
	}
	RequestFrame();
}


BRect
BVideoView::VideoFrame() const
{
	BAutolock _(fPrivate->fLock);
	return fPrivate->fFrame;
}


void
BVideoView::SetSmooth(bool smooth)
{
	{
		BAutolock _(fPrivate->fLock);
		if (smooth == fPrivate->fSmooth)
			return;
		fPrivate->fSmooth = smooth;
	}
	RequestFrame();
}


bool
BVideoView::IsSmooth() const
{
	BAutolock _(fPrivate->fLock);
	return fPrivate->fSmooth;
}


status_t
BVideoView::SetOverlay(const BBitmap* bitmap, BPoint where)
{
	std::shared_ptr<overlay_bitmap> made;
	if (bitmap != NULL) {
		const color_space space = bitmap->ColorSpace();
		if (!bitmap->IsValid() || (space != B_RGBA32 && space != B_RGB32))
			return B_BAD_VALUE;
		try {
			made = std::make_shared<overlay_bitmap>();
			made->width = bitmap->Bounds().IntegerWidth() + 1;
			made->height = bitmap->Bounds().IntegerHeight() + 1;
			made->pixels.resize((size_t)made->width * made->height);
		} catch (std::bad_alloc&) {
			return B_NO_MEMORY;
		}
		uint32* target = made->pixels.data();
		for (uint32 y = 0; y < made->height; y++) {
			const uint8* source = (const uint8*)bitmap->Bits()
				+ (size_t)y * bitmap->BytesPerRow();
			for (uint32 x = 0; x < made->width; x++, source += 4) {
				const uint32 alpha = space == B_RGBA32 ? source[3] : 255;
				*target++ = (source[0] * alpha + 127) / 255
					| (source[1] * alpha + 127) / 255 << 8
					| (source[2] * alpha + 127) / 255 << 16
					| alpha << 24;
			}
		}
	}

	{
		BAutolock _(fPrivate->fLock);
		if (made == NULL && fPrivate->fOverlay == NULL)
			return B_OK;
		fPrivate->fOverlay = made;
		fPrivate->fOverlayWhere = where;
	}
	RequestFrame();
	return B_OK;
}


void
BVideoView::AttachedToWindow()
{
	{
		BAutolock _(fPrivate->fLock);
		fPrivate->fBounds = Bounds();
	}
	BVulkanView::AttachedToWindow();
}


void
BVideoView::FrameResized(float newWidth, float newHeight)
{
	{
		BAutolock _(fPrivate->fLock);
		fPrivate->fBounds = Bounds();
	}
	BVulkanView::FrameResized(newWidth, newHeight);
}


status_t
BVideoView::Perform(perform_code code, void* data)
{
	return BVulkanView::Perform(code, data);
}


status_t
BVideoView::DeviceConnected()
{
	_CallWhenHidden(&Private::Hidden, fPrivate);
	return fPrivate->Connect(_Shared());
}


void
BVideoView::DeviceDisconnected()
{
	fPrivate->Disconnect();
}


status_t
BVideoView::Render(const vulkan_frame& frame)
{
	SharedDevice& d = *fPrivate->fDevice;
	video_slot& slot = fPrivate->fSlots[frame.slot];
	fPrivate->EmptySlot(slot);

	BRect videoFrame;
	BRect bounds;
	bool smooth;
	std::shared_ptr<const overlay_bitmap> overlay;
	BPoint overlayWhere;
	{
		BAutolock _(fPrivate->fLock);
		slot.picture = fPrivate->fPicture;
		videoFrame = fPrivate->fFrame;
		bounds = fPrivate->fBounds;
		smooth = fPrivate->fSmooth;
		overlay = fPrivate->fOverlay;
		overlayWhere = fPrivate->fOverlayWhere;
	}

	if (slot.picture.InitCheck() != B_OK) {
		// Without a picture nothing asks for frames any more. The other slots
		// have to give theirs back too, each in a frame of its own.
		for (int i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT; i++) {
			if (fPrivate->fSlots[i].picture.InitCheck() == B_OK) {
				RequestFrame();
				break;
			}
		}
	}

	const decoder_picture* picture = NULL;
	if (slot.picture.InitCheck() == B_OK) {
		picture = &slot.picture.fPrivate->picture;
		if (picture->device != NULL && picture->device != d.fDevice) {
			// It went with the device that was lost.
			picture = NULL;
		}
	}

	VkCommandBuffer commands = frame.commands;
	VkImageView planes[kMaxPicturePlanes] = {};
	std::vector<upload> uploads;
	status_t status = B_OK;
	if (picture != NULL && picture->device == NULL) {
		const int64 number = slot.picture.fPrivate->number;
		if (fPrivate->fUploaded != number) {
			status = fPrivate->UploadPicture(*picture, slot, uploads);
			fPrivate->fUploaded = number;
		}
		for (uint32 i = 0; i < picture->plane_count; i++)
			planes[i] = fPrivate->fPlanes[i].view;
	}
	const bool withTable = picture != NULL && picture->table != NULL;
	if (status == B_OK && withTable
		&& fPrivate->fUploadedTable != picture->table_number) {
		status = fPrivate->UploadTable(*picture, slot, uploads);
		fPrivate->fUploadedTable = picture->table_number;
	}
	if (status == B_OK && overlay != NULL
		&& overlay != fPrivate->fUploadedOverlay) {
		status = fPrivate->UploadOverlay(*overlay, slot, uploads);
		fPrivate->fUploadedOverlay = overlay;
	}
	if (status == B_OK)
		status = fPrivate->RecordUploads(commands, slot, uploads);
	if (status != B_OK)
		return status;

	if (picture != NULL && picture->device != NULL) {
		picture->lock_images(picture->cookie, fPrivate->fImages);
		fPrivate->fLocked = picture;
		_CallAfterSubmit(&Private::Submitted, fPrivate);
		status = fPrivate->UseImages(this, commands, slot, planes);
		if (status != B_OK)
			return status;
	}

	VkDescriptorImageInfo images[kMaxPicturePlanes + 2] = {};
	for (int i = 0; i < kMaxPicturePlanes + 2; i++) {
		images[i].sampler = fPrivate->fSampler;
		images[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		if (i < kMaxPicturePlanes)
			images[i].imageView = planes[i] != VK_NULL_HANDLE ? planes[i]
				: planes[0];
		else {
			images[i].imageView = i == kMaxPicturePlanes
				? fPrivate->fOverlayTexture.view : fPrivate->fTable.view;
		}
	}
	VkWriteDescriptorSet writes[3] = {};
	uint32 writeCount = 0;
	if (picture != NULL) {
		writes[writeCount].dstBinding = 0;
		writes[writeCount].descriptorCount = kMaxPicturePlanes;
		writes[writeCount++].pImageInfo = images;
	}
	if (overlay != NULL) {
		writes[writeCount].dstBinding = 1;
		writes[writeCount].descriptorCount = 1;
		writes[writeCount++].pImageInfo = &images[kMaxPicturePlanes];
	}
	if (withTable) {
		writes[writeCount].dstBinding = 2;
		writes[writeCount].descriptorCount = 1;
		writes[writeCount++].pImageInfo = &images[kMaxPicturePlanes + 1];
	}
	for (uint32 i = 0; i < writeCount; i++) {
		writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[i].dstSet = slot.set;
		writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	}
	if (writeCount > 0)
		d.UpdateDescriptorSets(d.fDevice, writeCount, writes, 0, NULL);

	const VkExtent2D extent = frame.swapchain->extent;
	const VkImage image = frame.swapchain->images[frame.image_index];
	VkImageMemoryBarrier2 barrier = image_barrier(image);
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
		| VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
	barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	record_barriers(d, commands, &barrier, 1);

	VkRenderingAttachmentInfo attachment = {};
	attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	attachment.imageView = frame.swapchain->image_views[frame.image_index];
	attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachment.clearValue.color.float32[3] = 1;
	VkRenderingInfo rendering = {};
	rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	rendering.renderArea.extent = extent;
	rendering.layerCount = 1;
	rendering.colorAttachmentCount = 1;
	rendering.pColorAttachments = &attachment;
	d.CmdBeginRendering(commands, &rendering);
	d.CmdSetScissor(commands, 0, 1, &rendering.renderArea);
	if (writeCount > 0) {
		d.CmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
			fPrivate->fLayout, 0, 1, &slot.set, 0, NULL);
	}

	// The images can still have the size of before.
	const float scale[2] = {
		extent.width / (bounds.Width() + 1),
		extent.height / (bounds.Height() + 1)
	};
	VkViewport viewport;
	float place[4];
	if (picture != NULL) {
		place_picture(*picture, videoFrame, bounds, place);
		if (set_viewport(d, commands, place, scale, viewport)) {
			video_constants constants;
			memcpy(constants.matrix, picture->matrix,
				sizeof(constants.matrix));
			constants.source[0] = picture->left;
			constants.source[1] = picture->top;
			constants.source[2] = picture->width;
			constants.source[3] = picture->height;
			for (int i = 0; i < 2; i++) {
				constants.chroma[i] = picture->chroma_step[i];
				constants.chroma[2 + i] = picture->chroma_offset[i];
			}
			constants.footprint[0] = picture->width / viewport.width;
			constants.footprint[1] = picture->height / viewport.height;
			constants.planeCount = picture->plane_count;
			constants.smoothly = smooth;
			d.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
				withTable ? fPrivate->fTablePipeline
					: fPrivate->fVideoPipeline);
			d.CmdPushConstants(commands, fPrivate->fLayout,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(constants),
				&constants);
			d.CmdDraw(commands, 4, 1, 0, 0);
		}
	}
	if (overlay != NULL) {
		place[0] = overlayWhere.x;
		place[1] = overlayWhere.y;
		place[2] = overlay->width;
		place[3] = overlay->height;
		if (set_viewport(d, commands, place, scale, viewport)) {
			d.CmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
				fPrivate->fOverlayPipeline);
			d.CmdDraw(commands, 4, 1, 0, 0);
		}
	}
	d.CmdEndRendering(commands);

	barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
	barrier.dstAccessMask = VK_ACCESS_2_NONE;
	barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	record_barriers(d, commands, &barrier, 1);
	return B_OK;
}


void BVideoView::_ReservedVideoView1() {}
void BVideoView::_ReservedVideoView2() {}
void BVideoView::_ReservedVideoView3() {}
void BVideoView::_ReservedVideoView4() {}


} // namespace BGraphicsKit
