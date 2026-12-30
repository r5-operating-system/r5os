/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "VulkanShim.h"

#include <vulkan/vulkan_r5.h>

#include <algorithm>


shim_settings gShim;
std::atomic<int> gShimErrors(0);

struct surface_info {
	BView*			view;
	bool			asked;
	uint32			width;
	uint32			height;
};

struct chain_info {
	VkSurfaceKHR	surface;
	VkDevice		device;
	VkFormat		format;
	VkExtent2D		extent;
	bool			fifo;
	bool			outOfDate;
	std::vector<VkImage> images;
};

struct device_info {
	VkPhysicalDevice physicalDevice;
	bool			gpu;
	bool			lost;
	int				submits;
	uint32			family;
};

static std::recursive_mutex sLock;
static std::map<VkSurfaceKHR, surface_info> sSurfaces;
static std::map<VkSwapchainKHR, chain_info> sChains;
static std::map<VkDevice, device_info> sDevices;
static std::map<VkQueue, VkDevice> sQueues;
static std::map<VkQueue, int> sQueueUsers;
static std::map<BView*, shim_picture> sPictures;
static std::map<std::string, int> sCounts;
static std::vector<VkPhysicalDevice> sPretended;


#define LOCKED std::lock_guard<std::recursive_mutex> _(sLock)

static void
error(const char* what)
{
	gShimErrors++;
	fprintf(stderr, "FAIL vulkan: %s\n", what);
}


/*!	Vulkan does not allow two threads in one queue. */
class QueueUser {
public:
	QueueUser(VkQueue queue)
		:
		fQueue(queue)
	{
		LOCKED;
		if (sQueueUsers[queue]++ > 0)
			error("two threads use one queue");
	}

	~QueueUser()
	{
		LOCKED;
		sQueueUsers[fQueue]--;
	}

private:
	VkQueue fQueue;
};


static void
count(const char* name, int change)
{
	LOCKED;
	sCounts[name] += change;
}


int
shim_count_objects()
{
	LOCKED;
	int total = 0;
	for (const auto& entry : sCounts) {
		if (entry.second != 0)
			printf("left: %d %s\n", entry.second, entry.first.c_str());
		total += abs(entry.second);
	}
	return total;
}


shim_picture
shim_get_picture(BView* view)
{
	LOCKED;
	return sPictures[view];
}


static bool
is_pretended(VkPhysicalDevice device)
{
	LOCKED;
	return std::find(sPretended.begin(), sPretended.end(), device)
		!= sPretended.end();
}


// #pragma mark - counted calls


#define COUNTED(type, handle, createInfo) \
	static VKAPI_ATTR VkResult VKAPI_CALL \
	shim_Create##type(VkDevice device, const createInfo* info, \
		const VkAllocationCallbacks* allocator, handle* _created) \
	{ \
		VkResult result = vkCreate##type(device, info, allocator, _created); \
		if (result == VK_SUCCESS) \
			count(#type, 1); \
		return result; \
	} \
	static VKAPI_ATTR void VKAPI_CALL \
	shim_Destroy##type(VkDevice device, handle object, \
		const VkAllocationCallbacks* allocator) \
	{ \
		if (object != VK_NULL_HANDLE) \
			count(#type, -1); \
		vkDestroy##type(device, object, allocator); \
	}

COUNTED(Fence, VkFence, VkFenceCreateInfo)
COUNTED(Semaphore, VkSemaphore, VkSemaphoreCreateInfo)
COUNTED(ImageView, VkImageView, VkImageViewCreateInfo)
COUNTED(CommandPool, VkCommandPool, VkCommandPoolCreateInfo)


// #pragma mark - the instance


static VKAPI_ATTR VkResult VKAPI_CALL
shim_EnumerateInstanceExtensionProperties(const char* layer, uint32_t* _count,
	VkExtensionProperties* properties)
{
	uint32_t real = 0;
	vkEnumerateInstanceExtensionProperties(layer, &real, NULL);
	if (properties == NULL) {
		*_count = real + 1;
		return VK_SUCCESS;
	}
	vkEnumerateInstanceExtensionProperties(layer, &real, properties);
	strcpy(properties[real].extensionName,
		VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME);
	properties[real].specVersion = 1;
	*_count = real + 1;
	return VK_SUCCESS;
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_CreateInstance(const VkInstanceCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkInstance* _instance)
{
	std::vector<const char*> names(info->ppEnabledExtensionNames,
		info->ppEnabledExtensionNames + info->enabledExtensionCount);
	for (const char*& name : names) {
		if (strcmp(name, VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME) == 0)
			name = VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME;
	}
	VkInstanceCreateInfo changed = *info;
	changed.ppEnabledExtensionNames = names.data();
	VkResult result = vkCreateInstance(&changed, allocator, _instance);
	if (result == VK_SUCCESS)
		count("Instance", 1);
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
shim_DestroyInstance(VkInstance instance,
	const VkAllocationCallbacks* allocator)
{
	count("Instance", -1);
	vkDestroyInstance(instance, allocator);
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_EnumeratePhysicalDevices(VkInstance instance, uint32_t* _count,
	VkPhysicalDevice* devices)
{
	VkResult result = vkEnumeratePhysicalDevices(instance, _count, devices);
	if (devices != NULL && gShim.pretendGPU) {
		if (*_count < 2)
			error("the test needs two devices, see test-vulkan-view.sh");
		LOCKED;
		sPretended.push_back(devices[*_count - 1]);
	}
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
shim_GetPhysicalDeviceProperties(VkPhysicalDevice device,
	VkPhysicalDeviceProperties* properties)
{
	vkGetPhysicalDeviceProperties(device, properties);
	if (is_pretended(device)) {
		properties->deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
		properties->deviceID = 0x15e7;
		strcpy(properties->deviceName, "Pretended GPU");
	}
}


static VKAPI_ATTR void VKAPI_CALL
shim_GetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice device,
	uint32_t* _count, VkQueueFamilyProperties* families)
{
	vkGetPhysicalDeviceQueueFamilyProperties(device, _count, families);
	if (families != NULL && *_count > 0 && gShim.gpuDecodes
		&& is_pretended(device)) {
		families[0].queueFlags |= VK_QUEUE_VIDEO_DECODE_BIT_KHR;
	}
}


// #pragma mark - the surface


static VKAPI_ATTR VkResult VKAPI_CALL
shim_CreateViewSurfaceRFIVE(VkInstance instance,
	const VkViewSurfaceCreateInfoRFIVE* info,
	const VkAllocationCallbacks* allocator, VkSurfaceKHR* _surface)
{
	VkHeadlessSurfaceCreateInfoEXT headless = {};
	headless.sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT;
	PFN_vkCreateHeadlessSurfaceEXT create
		= (PFN_vkCreateHeadlessSurfaceEXT)vkGetInstanceProcAddr(instance,
			"vkCreateHeadlessSurfaceEXT");
	VkResult result = create(instance, &headless, allocator, _surface);
	if (result == VK_SUCCESS) {
		count("Surface", 1);
		LOCKED;
		sSurfaces[*_surface] = {info->view, false, 1, 1};
	}
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
shim_DestroySurfaceKHR(VkInstance instance, VkSurfaceKHR surface,
	const VkAllocationCallbacks* allocator)
{
	count("Surface", -1);
	{
		LOCKED;
		for (const auto& chain : sChains) {
			if (chain.second.surface == surface)
				error("a surface goes before its swapchain");
		}
		sSurfaces.erase(surface);
	}
	vkDestroySurfaceKHR(instance, surface, allocator);
}


/*!	The driver makes its surface at the first question, and waits for the
	window without a limit.
*/
static void
ask_surface(VkSurfaceKHR surface)
{
	BView* view;
	{
		LOCKED;
		surface_info& info = sSurfaces[surface];
		if (info.asked)
			return;
		info.asked = true;
		view = info.view;
	}
	BWindow* window = view->Window();
	if (window == NULL || !window->IsLocked()) {
		error("the first question about a surface does not come from the "
			"thread of the window");
		return;
	}
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_GetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice device,
	uint32_t family, VkSurfaceKHR surface, VkBool32* _supported)
{
	ask_surface(surface);
	if (gShim.gpuCannotPresent && is_pretended(device)) {
		*_supported = VK_FALSE;
		return VK_SUCCESS;
	}
	return vkGetPhysicalDeviceSurfaceSupportKHR(device, family, surface,
		_supported);
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_GetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice device,
	VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* caps)
{
	ask_surface(surface);
	VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device,
		surface, caps);
	BView* view;
	{
		LOCKED;
		view = sSurfaces[surface].view;
	}
	// A busy window: the size of before.
	bool locked = view->LockLooperWithTimeout(16667) == B_OK;
	BRect bounds;
	if (locked)
		bounds = view->Bounds();
	{
		LOCKED;
		surface_info& info = sSurfaces[surface];
		if (locked) {
			info.width = std::max(bounds.IntegerWidth() + 1, 1);
			info.height = std::max(bounds.IntegerHeight() + 1, 1);
		}
		caps->currentExtent.width = info.width;
		caps->currentExtent.height = info.height;
	}
	if (locked)
		view->UnlockLooper();
	caps->minImageCount = 2;
	caps->maxImageCount = 3;
	caps->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	if (gShim.transparent) {
		caps->supportedCompositeAlpha
			|= VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
	}
	return result;
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_GetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice,
	VkSurfaceKHR surface, uint32_t* _count, VkSurfaceFormatKHR* formats)
{
	ask_surface(surface);
	if (formats != NULL) {
		formats[0] = {VK_FORMAT_B8G8R8A8_UNORM,
			VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
		formats[1] = {VK_FORMAT_B8G8R8A8_SRGB,
			VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
	}
	*_count = 2;
	return VK_SUCCESS;
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_GetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice,
	VkSurfaceKHR surface, uint32_t* _count, VkPresentModeKHR* modes)
{
	ask_surface(surface);
	if (modes != NULL) {
		modes[0] = VK_PRESENT_MODE_FIFO_KHR;
		modes[1] = VK_PRESENT_MODE_MAILBOX_KHR;
	}
	*_count = 2;
	return VK_SUCCESS;
}


// #pragma mark - the device


static VKAPI_ATTR VkResult VKAPI_CALL
shim_CreateDevice(VkPhysicalDevice physicalDevice,
	const VkDeviceCreateInfo* info, const VkAllocationCallbacks* allocator,
	VkDevice* _device)
{
	VkResult result = vkCreateDevice(physicalDevice, info, allocator, _device);
	if (result == VK_SUCCESS) {
		count("Device", 1);
		LOCKED;
		sDevices[*_device] = {physicalDevice, is_pretended(physicalDevice),
			false, 0, info->pQueueCreateInfos[0].queueFamilyIndex};
	}
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
shim_DestroyDevice(VkDevice device, const VkAllocationCallbacks* allocator)
{
	count("Device", -1);
	{
		LOCKED;
		sDevices.erase(device);
	}
	vkDestroyDevice(device, allocator);
}


static VKAPI_ATTR void VKAPI_CALL
shim_GetDeviceQueue(VkDevice device, uint32_t family, uint32_t index,
	VkQueue* _queue)
{
	vkGetDeviceQueue(device, family, index, _queue);
	LOCKED;
	sQueues[*_queue] = device;
}


static bool
is_lost(VkDevice device)
{
	LOCKED;
	return sDevices[device].lost;
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_WaitForFences(VkDevice device, uint32_t fenceCount, const VkFence* fences,
	VkBool32 all, uint64_t timeout)
{
	if (is_lost(device))
		return VK_ERROR_DEVICE_LOST;
	// A test that hangs here tells more than one that waits for ever.
	VkResult result = vkWaitForFences(device, fenceCount, fences, all,
		std::min(timeout, (uint64_t)20000000000));
	if (result == VK_TIMEOUT && timeout == UINT64_MAX)
		error("a fence is never signalled");
	return result;
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_QueueWaitIdle(VkQueue queue)
{
	QueueUser user(queue);
	return vkQueueWaitIdle(queue);
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_QueueSubmit2(VkQueue queue, uint32_t submitCount,
	const VkSubmitInfo2* submits, VkFence fence)
{
	QueueUser user(queue);
	{
		LOCKED;
		device_info& device = sDevices[sQueues[queue]];
		device.submits++;
		if (gShim.loseAfter >= 0 && gShim.loseAfter-- == 0)
			device.lost = true;
		if (device.gpu && gShim.loseGPUAfter >= 0
			&& device.submits > gShim.loseGPUAfter) {
			device.lost = true;
		}
		if (device.lost)
			return VK_ERROR_DEVICE_LOST;
	}
	return vkQueueSubmit2(queue, submitCount, submits, fence);
}


// #pragma mark - the swapchain


static VKAPI_ATTR VkResult VKAPI_CALL
shim_CreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* info,
	const VkAllocationCallbacks* allocator, VkSwapchainKHR* _chain)
{
	VkSwapchainCreateInfoKHR changed = *info;
	changed.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	changed.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	VkResult result = vkCreateSwapchainKHR(device, &changed, allocator,
		_chain);
	if (result != VK_SUCCESS)
		return result;
	count("Swapchain", 1);
	chain_info chain = {info->surface, device, info->imageFormat,
		info->imageExtent, info->presentMode == VK_PRESENT_MODE_FIFO_KHR,
		false, {}};
	uint32_t images = 0;
	vkGetSwapchainImagesKHR(device, *_chain, &images, NULL);
	chain.images.resize(images);
	vkGetSwapchainImagesKHR(device, *_chain, &images, chain.images.data());
	LOCKED;
	sChains[*_chain] = chain;
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
shim_DestroySwapchainKHR(VkDevice device, VkSwapchainKHR chain,
	const VkAllocationCallbacks* allocator)
{
	count("Swapchain", -1);
	{
		LOCKED;
		sChains.erase(chain);
	}
	vkDestroySwapchainKHR(device, chain, allocator);
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_AcquireNextImageKHR(VkDevice device, VkSwapchainKHR chain,
	uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* _index)
{
	if (is_lost(device))
		return VK_ERROR_DEVICE_LOST;
	{
		LOCKED;
		if (gShim.outOfDate > 0) {
			gShim.outOfDate--;
			sChains[chain].outOfDate = true;
		}
		if (sChains[chain].outOfDate)
			return VK_ERROR_OUT_OF_DATE_KHR;
	}
	return vkAcquireNextImageKHR(device, chain, timeout, semaphore, fence,
		_index);
}


static uint32
memory_for(VkPhysicalDevice physicalDevice, uint32 types)
{
	VkPhysicalDeviceMemoryProperties memory;
	vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memory);
	for (uint32 i = 0; i < memory.memoryTypeCount; i++) {
		if ((types & (1u << i)) != 0 && (memory.memoryTypes[i].propertyFlags
				& VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0) {
			return i;
		}
	}
	error("no memory to read a picture");
	return 0;
}


/*!	Takes the place of the wait of a present, and reads the picture. */
static void
read_picture(VkQueue queue, const device_info& deviceInfo,
	const chain_info& chain, uint32_t index, const VkPresentInfoKHR* present,
	shim_picture& picture)
{
	VkDevice device = chain.device;
	VkBufferCreateInfo bufferInfo = {};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = chain.extent.width * chain.extent.height * 4;
	bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	VkBuffer buffer;
	vkCreateBuffer(device, &bufferInfo, NULL, &buffer);
	VkMemoryRequirements needs;
	vkGetBufferMemoryRequirements(device, buffer, &needs);
	VkMemoryAllocateInfo allocate = {};
	allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocate.allocationSize = needs.size;
	allocate.memoryTypeIndex = memory_for(deviceInfo.physicalDevice,
		needs.memoryTypeBits);
	VkDeviceMemory memory;
	vkAllocateMemory(device, &allocate, NULL, &memory);
	vkBindBufferMemory(device, buffer, memory, 0);

	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.queueFamilyIndex = deviceInfo.family;
	VkCommandPool pool;
	vkCreateCommandPool(device, &poolInfo, NULL, &pool);
	VkCommandBufferAllocateInfo commandsInfo = {};
	commandsInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	commandsInfo.commandPool = pool;
	commandsInfo.commandBufferCount = 1;
	VkCommandBuffer commands;
	vkAllocateCommandBuffers(device, &commandsInfo, &commands);
	VkCommandBufferBeginInfo begin = {};
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	vkBeginCommandBuffer(commands, &begin);
	VkImageMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = chain.images[index];
	barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
	VkBufferImageCopy copy = {};
	copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
	copy.imageExtent = {chain.extent.width, chain.extent.height, 1};
	vkCmdCopyImageToBuffer(commands, chain.images[index],
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
	std::swap(barrier.oldLayout, barrier.newLayout);
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
	vkEndCommandBuffer(commands);

	std::vector<VkPipelineStageFlags> stages(present->waitSemaphoreCount,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
	VkSubmitInfo submit = {};
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.waitSemaphoreCount = present->waitSemaphoreCount;
	submit.pWaitSemaphores = present->pWaitSemaphores;
	submit.pWaitDstStageMask = stages.data();
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &commands;
	vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
	vkQueueWaitIdle(queue);

	void* mapped;
	vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &mapped);
	picture.width = chain.extent.width;
	picture.height = chain.extent.height;
	picture.format = chain.format;
	picture.pixels.assign((uint32*)mapped,
		(uint32*)mapped + picture.width * picture.height);
	vkDestroyCommandPool(device, pool, NULL);
	vkDestroyBuffer(device, buffer, NULL);
	vkFreeMemory(device, memory, NULL);
}


static VKAPI_ATTR VkResult VKAPI_CALL
shim_QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* present)
{
	QueueUser user(queue);
	chain_info chain;
	device_info device;
	BView* view;
	{
		LOCKED;
		chain = sChains[present->pSwapchains[0]];
		device = sDevices[chain.device];
		view = sSurfaces[chain.surface].view;
	}
	if (device.lost)
		return VK_ERROR_DEVICE_LOST;

	shim_picture picture;
	read_picture(queue, device, chain, present->pImageIndices[0], present,
		picture);
	VkPresentInfoKHR changed = *present;
	changed.waitSemaphoreCount = 0;
	VkResult result = vkQueuePresentKHR(queue, &changed);
	if (result != VK_SUCCESS)
		return result;
	if (chain.outOfDate)
		return VK_ERROR_OUT_OF_DATE_KHR;
	if (gShim.surfaceLost > 0) {
		gShim.surfaceLost--;
		return VK_ERROR_SURFACE_LOST_KHR;
	}
	if (chain.fifo)
		snooze(4000);

	// The window's lock, for one refresh at most.
	if (view->LockLooperWithTimeout(16667) != B_OK)
		return VK_SUCCESS;
	BRect bounds = view->Bounds();
	view->UnlockLooper();
	LOCKED;
	picture.presents = sPictures[view].presents + 1;
	sPictures[view] = picture;
	if ((uint32)bounds.IntegerWidth() + 1 != chain.extent.width
		|| (uint32)bounds.IntegerHeight() + 1 != chain.extent.height) {
		sChains[present->pSwapchains[0]].outOfDate = true;
		return VK_SUBOPTIMAL_KHR;
	}
	return VK_SUCCESS;
}


// #pragma mark - finding a call


static PFN_vkVoidFunction
find_call(const char* name)
{
#define CALL(call) \
	if (strcmp(name, "vk" #call) == 0) \
		return (PFN_vkVoidFunction)shim_##call;
	CALL(AcquireNextImageKHR)
	CALL(CreateCommandPool)
	CALL(CreateDevice)
	CALL(CreateFence)
	CALL(CreateImageView)
	CALL(CreateInstance)
	CALL(CreateSemaphore)
	CALL(CreateSwapchainKHR)
	CALL(CreateViewSurfaceRFIVE)
	CALL(DestroyCommandPool)
	CALL(DestroyDevice)
	CALL(DestroyFence)
	CALL(DestroyImageView)
	CALL(DestroyInstance)
	CALL(DestroySemaphore)
	CALL(DestroySurfaceKHR)
	CALL(DestroySwapchainKHR)
	CALL(EnumerateInstanceExtensionProperties)
	CALL(EnumeratePhysicalDevices)
	CALL(GetDeviceQueue)
	CALL(GetPhysicalDeviceProperties)
	CALL(GetPhysicalDeviceQueueFamilyProperties)
	CALL(GetPhysicalDeviceSurfaceCapabilitiesKHR)
	CALL(GetPhysicalDeviceSurfaceFormatsKHR)
	CALL(GetPhysicalDeviceSurfacePresentModesKHR)
	CALL(GetPhysicalDeviceSurfaceSupportKHR)
	CALL(QueuePresentKHR)
	CALL(QueueSubmit2)
	CALL(QueueWaitIdle)
	CALL(WaitForFences)
#undef CALL
	return NULL;
}


static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
shim_GetDeviceProcAddr(VkDevice device, const char* name)
{
	PFN_vkVoidFunction real = vkGetDeviceProcAddr(device, name);
	if (real == NULL)
		return NULL;
	PFN_vkVoidFunction call = find_call(name);
	return call != NULL ? call : real;
}


static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
shim_GetInstanceProcAddr(VkInstance instance, const char* name)
{
	// FFmpeg gets its calls from what it is given here.
	if (strcmp(name, "vkGetInstanceProcAddr") == 0)
		return (PFN_vkVoidFunction)shim_GetInstanceProcAddr;
	if (strcmp(name, "vkGetDeviceProcAddr") == 0)
		return (PFN_vkVoidFunction)shim_GetDeviceProcAddr;
	PFN_vkVoidFunction call = find_call(name);
	return call != NULL ? call : vkGetInstanceProcAddr(instance, name);
}


void*
shim_dlopen(const char*, int) noexcept
{
	return gShim.noVulkan ? NULL : (void*)&gShim;
}


void*
shim_dlsym(void*, const char*) noexcept
{
	return (void*)shim_GetInstanceProcAddr;
}
