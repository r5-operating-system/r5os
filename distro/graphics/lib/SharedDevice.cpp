/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The choice of device follows VulkanTeapot and vkcube: discrete, integrated,
 * virtual, then the processor (Lavapipe).
 */


#include "SharedDevice.h"

#include <Autolock.h>

#include <dlfcn.h>
#include <string.h>

#include <algorithm>
#include <new>


namespace BGraphicsKit {


// A GPU that is lost this often in this time does not work. The program then
// goes on with the processor.
static const int32 kLostLimit = 3;
static const bigtime_t kLostTime = 10 * 1000000LL;

struct driver_id {
	uint32	vendor;
	uint32	device;
};

// Everything here is under sLock.
static BLocker sLock("shared GPU device");
static SharedDevice* sCurrent = NULL;
	// the one of the views
static SharedDevice* sOther = NULL;
	// for a queue that sCurrent does not have
static PFN_vkGetInstanceProcAddr sGetInstanceProcAddr = NULL;
static std::vector<driver_id> sCannotPresent;
static bigtime_t sLostTimes[kLostLimit];
static bool sSoftwareOnly = false;
static bool sSoftwareLost = false;


// Each one is turned on when the driver has it.
static const char* const kExtensions[] = {
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME,
	VK_EXT_SHADER_OBJECT_EXTENSION_NAME,
	VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
	VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
	VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
	VK_KHR_VIDEO_QUEUE_EXTENSION_NAME,
	VK_KHR_VIDEO_DECODE_QUEUE_EXTENSION_NAME,
	VK_KHR_VIDEO_DECODE_H264_EXTENSION_NAME,
	VK_KHR_VIDEO_DECODE_H265_EXTENSION_NAME,
	VK_KHR_VIDEO_DECODE_AV1_EXTENSION_NAME,
	VK_KHR_VIDEO_DECODE_VP9_EXTENSION_NAME
};


static bool
load_library()
{
	if (sGetInstanceProcAddr != NULL)
		return true;

	// It stays loaded: a driver can have threads and data of threads.
	void* library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	if (library == NULL)
		library = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
	if (library == NULL)
		return false;
	sGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(library,
		"vkGetInstanceProcAddr");
	return sGetInstanceProcAddr != NULL;
}


static int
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
		default:
			return 1;
	}
}


static status_t
to_status(VkResult result)
{
	switch (result) {
		case VK_SUCCESS:
			return B_OK;
		case VK_ERROR_OUT_OF_HOST_MEMORY:
		case VK_ERROR_OUT_OF_DEVICE_MEMORY:
			return B_NO_MEMORY;
		default:
			return B_ERROR;
	}
}


SharedDevice::SharedDevice()
	:
	fInstance(VK_NULL_HANDLE),
	fPhysicalDevice(VK_NULL_HANDLE),
	fDevice(VK_NULL_HANDLE),
	fProperties(),
	fFeatures(),
	fReferences(1),
	fLost(0),
	fQueues()
{
#define CLEAR_CALL(name) name = NULL;
	R5_VULKAN_INSTANCE_CALLS(CLEAR_CALL)
	R5_VULKAN_SURFACE_CALLS(CLEAR_CALL)
	R5_VULKAN_DEVICE_CALLS(CLEAR_CALL)
#undef CLEAR_CALL
}


SharedDevice::~SharedDevice()
{
	_DestroyDevice();
	if (fInstance != VK_NULL_HANDLE && DestroyInstance != NULL)
		DestroyInstance(fInstance, NULL);
}


/*static*/ status_t
SharedDevice::Get(SharedDevice** _device, int32 type)
{
	BAutolock _(sLock);
	SharedDevice* const known[] = {sCurrent, type != kAnyQueue ? sOther : NULL};
	for (size_t i = 0; i < B_COUNT_OF(known); i++) {
		if (known[i] == NULL || known[i]->IsLost()
			|| (type != kAnyQueue
				&& known[i]->Queue((gpu_queue_type)type) == NULL)) {
			continue;
		}
		known[i]->fReferences++;
		*_device = known[i];
		return B_OK;
	}

	SharedDevice* device = new(std::nothrow) SharedDevice;
	if (device == NULL)
		return B_NO_MEMORY;
	bool forViews;
	status_t status = device->_Init(type, forViews);
	if (status != B_OK) {
		delete device;
		return status;
	}
	if (forViews && (sCurrent == NULL || sCurrent->IsLost()))
		sCurrent = device;
	else
		sOther = device;
	*_device = device;
	return B_OK;
}


void
SharedDevice::Put()
{
	BAutolock _(sLock);
	if (--fReferences > 0)
		return;
	if (sCurrent == this)
		sCurrent = NULL;
	if (sOther == this)
		sOther = NULL;
	delete this;
}


bool
SharedDevice::IsLost() const
{
	return atomic_get((int32*)&fLost) != 0;
}


void
SharedDevice::SetLost()
{
	BAutolock _(sLock);
	if (atomic_get_and_set(&fLost, 1) != 0)
		return;

	if (fProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
		sSoftwareLost = true;
	for (int32 i = 1; i < kLostLimit; i++)
		sLostTimes[i - 1] = sLostTimes[i];
	bigtime_t now = system_time();
	sLostTimes[kLostLimit - 1] = now;
	if (sLostTimes[0] != 0 && now - sLostTimes[0] < kLostTime)
		sSoftwareOnly = true;

	for (size_t i = 0; i < fWatchers.size(); i++)
		release_sem(fWatchers[i]);
}


void
SharedDevice::SetCannotPresent()
{
	BAutolock _(sLock);
	driver_id id = {fProperties.vendorID, fProperties.deviceID};
	sCannotPresent.push_back(id);
	if (sCurrent == this) {
		sCurrent = NULL;
		sOther = this;
	}
}


bool
SharedDevice::IsForViews() const
{
	BAutolock _(sLock);
	return sCurrent == this;
}


status_t
SharedDevice::AddWatcher(sem_id sem)
{
	BAutolock _(sLock);
	fWatchers.push_back(sem);
	return IsLost() ? (status_t)B_GPU_DEVICE_LOST : (status_t)B_OK;
}


void
SharedDevice::RemoveWatcher(sem_id sem)
{
	BAutolock _(sLock);
	fWatchers.erase(std::remove(fWatchers.begin(), fWatchers.end(), sem),
		fWatchers.end());
}


const gpu_queue*
SharedDevice::Queue(gpu_queue_type type) const
{
	if ((uint32)type >= kQueueTypes || fQueues[type].queue == VK_NULL_HANDLE)
		return NULL;
	return fQueues + type;
}


BLocker*
SharedDevice::QueueLock(gpu_queue_type type) const
{
	const gpu_queue* queue = Queue(type);
	if (queue == NULL)
		return NULL;
	for (size_t i = 0; i < fQueueLocks.size(); i++) {
		if (fQueueLocks[i].queue == queue->queue)
			return fQueueLocks[i].lock;
	}
	return NULL;
}


bool
SharedDevice::LockAllQueues()
{
	// Always in the same order, so two threads cannot wait for each other.
	for (size_t i = 0; i < fQueueLocks.size(); i++) {
		if (!fQueueLocks[i].lock->Lock()) {
			while (i-- > 0)
				fQueueLocks[i].lock->Unlock();
			return false;
		}
	}
	return true;
}


void
SharedDevice::UnlockAllQueues()
{
	for (size_t i = fQueueLocks.size(); i-- > 0;)
		fQueueLocks[i].lock->Unlock();
}


PFN_vkVoidFunction
SharedDevice::GetProcAddress(const char* name) const
{
	PFN_vkVoidFunction function = GetDeviceProcAddr(fDevice, name);
	if (function == NULL)
		function = sGetInstanceProcAddr(fInstance, name);
	if (function == NULL)
		function = sGetInstanceProcAddr(VK_NULL_HANDLE, name);
	return function;
}


// #pragma mark - making one


/*!	_forViews: a view would get this device too. */
status_t
SharedDevice::_Init(int32 type, bool& _forViews)
{
	_forViews = true;
	if (sSoftwareLost)
		return B_ERROR;
	if (!load_library())
		return B_NOT_SUPPORTED;
	status_t status = _MakeInstance();
	if (status != B_OK)
		return status;

	uint32_t count = 0;
	VkResult result = EnumeratePhysicalDevices(fInstance, &count, NULL);
	std::vector<VkPhysicalDevice> devices(count);
	if (result == VK_SUCCESS && count > 0) {
		result = EnumeratePhysicalDevices(fInstance, &count, devices.data());
		devices.resize(count);
	}
	if (result != VK_SUCCESS && result != VK_INCOMPLETE)
		return to_status(result);

	struct choice {
		int					rank;
		VkPhysicalDevice	device;
		bool				canPresent;
	};
	std::vector<choice> choices;
	for (size_t i = 0; i < devices.size(); i++) {
		VkPhysicalDeviceProperties properties;
		GetPhysicalDeviceProperties(devices[i], &properties);
		bool software
			= properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
		if (properties.apiVersion < VK_API_VERSION_1_3
			|| (sSoftwareOnly && !software)) {
			continue;
		}
		bool canPresent = true;
		for (size_t j = 0; j < sCannotPresent.size(); j++) {
			if (sCannotPresent[j].vendor == properties.vendorID
				&& sCannotPresent[j].device == properties.deviceID) {
				canPresent = false;
			}
		}
		if (canPresent || type != kAnyQueue) {
			choice made = {device_rank(properties.deviceType), devices[i],
				canPresent};
			choices.push_back(made);
		}
	}
	std::stable_sort(choices.begin(), choices.end(),
		[](const choice& a, const choice& b) {
			return a.rank > b.rank;
		});

	status = B_NOT_SUPPORTED;
	for (size_t i = 0; i < choices.size(); i++) {
		status = _MakeDevice(choices[i].device, type);
		if (status == B_OK) {
			_forViews &= choices[i].canPresent;
			break;
		}
		_DestroyDevice();
		if (choices[i].canPresent && type != kAnyQueue)
			_forViews = false;
	}
	return status;
}


status_t
SharedDevice::_MakeInstance()
{
	PFN_vkEnumerateInstanceVersion enumerateVersion
		= (PFN_vkEnumerateInstanceVersion)sGetInstanceProcAddr(NULL,
			"vkEnumerateInstanceVersion");
	PFN_vkEnumerateInstanceExtensionProperties enumerateExtensions
		= (PFN_vkEnumerateInstanceExtensionProperties)sGetInstanceProcAddr(
			NULL, "vkEnumerateInstanceExtensionProperties");
	PFN_vkCreateInstance createInstance
		= (PFN_vkCreateInstance)sGetInstanceProcAddr(NULL,
			"vkCreateInstance");
	uint32_t version = 0;
	if (enumerateVersion == NULL || enumerateExtensions == NULL
		|| createInstance == NULL
		|| enumerateVersion(&version) != VK_SUCCESS
		|| version < VK_API_VERSION_1_3) {
		return B_NOT_SUPPORTED;
	}

	uint32_t count = 0;
	enumerateExtensions(NULL, &count, NULL);
	std::vector<VkExtensionProperties> available(count);
	enumerateExtensions(NULL, &count, available.data());
	bool surface = false;
	bool viewSurface = false;
	for (uint32_t i = 0; i < count; i++) {
		const char* name = available[i].extensionName;
		surface |= strcmp(name, VK_KHR_SURFACE_EXTENSION_NAME) == 0;
		viewSurface
			|= strcmp(name, VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME) == 0;
	}
	// Without them a program can still compute and decode.
	if (surface && viewSurface) {
		fInstanceExtensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
		fInstanceExtensions.push_back(VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME);
	}

	VkApplicationInfo application = {};
	application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	application.pEngineName = "R5 Graphics Kit";
	application.apiVersion = std::min(version,
		(uint32_t)VK_API_VERSION_1_4);
	VkInstanceCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &application;
	info.enabledExtensionCount = fInstanceExtensions.size();
	info.ppEnabledExtensionNames = fInstanceExtensions.data();
	VkResult result = createInstance(&info, NULL, &fInstance);
	if (result != VK_SUCCESS) {
		fInstance = VK_NULL_HANDLE;
		return to_status(result);
	}

	bool complete = true;
#define GET_CALL(name) \
	name = (PFN_vk##name)sGetInstanceProcAddr(fInstance, "vk" #name); \
	complete &= name != NULL;
	R5_VULKAN_INSTANCE_CALLS(GET_CALL)
	if (!fInstanceExtensions.empty()) {
		R5_VULKAN_SURFACE_CALLS(GET_CALL)
	}
#undef GET_CALL
	return complete ? B_OK : B_NOT_SUPPORTED;
}


/*!	For each type of queue the family that fits best, or UINT32_MAX. */
void
SharedDevice::_FindQueues(const std::vector<VkQueueFamilyProperties>& families,
	uint32* _found) const
{
	const VkQueueFlags all = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	for (int type = 0; type < kQueueTypes; type++)
		_found[type] = UINT32_MAX;

	for (uint32 i = families.size(); i-- > 0;) {
		if (families[i].queueCount == 0)
			continue;
		const VkQueueFlags flags = families[i].queueFlags;
		if ((flags & all) == all)
			_found[B_GPU_QUEUE_GRAPHICS] = i;
		if ((flags & all) == VK_QUEUE_COMPUTE_BIT)
			_found[B_GPU_QUEUE_COMPUTE] = i;
		if ((flags & VK_QUEUE_VIDEO_DECODE_BIT_KHR) != 0)
			_found[B_GPU_QUEUE_VIDEO_DECODE] = i;
		else if ((flags & all) == 0 && (flags & VK_QUEUE_TRANSFER_BIT) != 0)
			_found[B_GPU_QUEUE_COPY] = i;
	}

	// The graphics queue does these as well.
	if (_found[B_GPU_QUEUE_COMPUTE] == UINT32_MAX)
		_found[B_GPU_QUEUE_COMPUTE] = _found[B_GPU_QUEUE_GRAPHICS];
	if (_found[B_GPU_QUEUE_COPY] == UINT32_MAX)
		_found[B_GPU_QUEUE_COPY] = _found[B_GPU_QUEUE_GRAPHICS];
}


bool
SharedDevice::_HasExtension(const char* name) const
{
	for (size_t i = 0; i < fExtensions.size(); i++) {
		if (strcmp(fExtensions[i], name) == 0)
			return true;
	}
	return false;
}


/*!	Fills fFeatures and its chain with what the driver has. */
void
SharedDevice::_SetFeatures(uint32 apiVersion)
{
	fFeatures = {};
	fFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	fFeatures11 = {};
	fFeatures11.sType
		= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
	fFeatures12 = {};
	fFeatures12.sType
		= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	fFeatures13 = {};
	fFeatures13.sType
		= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
	fFeatures14 = {};
	fFeatures14.sType
		= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES;
	fShaderObject = {};
	fShaderObject.sType
		= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT;
	fVideoVP9 = {};
	fVideoVP9.sType
		= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_DECODE_VP9_FEATURES_KHR;

	fFeatures.pNext = &fFeatures11;
	fFeatures11.pNext = &fFeatures12;
	fFeatures12.pNext = &fFeatures13;
	void** next = &fFeatures13.pNext;
	if (apiVersion >= VK_API_VERSION_1_4) {
		*next = &fFeatures14;
		next = &fFeatures14.pNext;
	}
	if (_HasExtension(VK_EXT_SHADER_OBJECT_EXTENSION_NAME)) {
		*next = &fShaderObject;
		next = &fShaderObject.pNext;
	}
	if (_HasExtension(VK_KHR_VIDEO_DECODE_VP9_EXTENSION_NAME))
		*next = &fVideoVP9;

	GetPhysicalDeviceFeatures2(fPhysicalDevice, &fFeatures);

	// This one costs speed, and the others are for tools that record a
	// program and play it back.
	fFeatures.features.robustBufferAccess = VK_FALSE;
	fFeatures12.bufferDeviceAddressCaptureReplay = VK_FALSE;
}


status_t
SharedDevice::_MakeDevice(VkPhysicalDevice physicalDevice, int32 type)
{
	fPhysicalDevice = physicalDevice;
	GetPhysicalDeviceProperties(physicalDevice, &fProperties);

	uint32_t count = 0;
	GetPhysicalDeviceQueueFamilyProperties(physicalDevice, &count, NULL);
	std::vector<VkQueueFamilyProperties> families(count);
	GetPhysicalDeviceQueueFamilyProperties(physicalDevice, &count,
		families.data());
	uint32 found[kQueueTypes];
	_FindQueues(families, found);
	if (found[B_GPU_QUEUE_GRAPHICS] == UINT32_MAX
		|| (type != kAnyQueue && found[type] == UINT32_MAX)) {
		return B_NOT_SUPPORTED;
	}

	count = 0;
	EnumerateDeviceExtensionProperties(physicalDevice, NULL, &count, NULL);
	std::vector<VkExtensionProperties> available(count);
	EnumerateDeviceExtensionProperties(physicalDevice, NULL, &count,
		available.data());
	fExtensions.clear();
	for (size_t i = 0; i < B_COUNT_OF(kExtensions); i++) {
		// The swapchain needs the surface of the instance.
		if (i == 0 && fInstanceExtensions.empty())
			continue;
		for (uint32_t j = 0; j < count; j++) {
			if (strcmp(available[j].extensionName, kExtensions[i]) == 0) {
				fExtensions.push_back(kExtensions[i]);
				break;
			}
		}
	}
	_SetFeatures(fProperties.apiVersion);

	const float priority = 1;
	std::vector<VkDeviceQueueCreateInfo> queues;
	for (int type = 0; type < kQueueTypes; type++) {
		if (found[type] == UINT32_MAX)
			continue;
		bool known = false;
		for (size_t i = 0; i < queues.size(); i++)
			known |= queues[i].queueFamilyIndex == found[type];
		if (known)
			continue;
		VkDeviceQueueCreateInfo queue = {};
		queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queue.queueFamilyIndex = found[type];
		queue.queueCount = 1;
		queue.pQueuePriorities = &priority;
		queues.push_back(queue);
	}

	VkDeviceCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	info.pNext = &fFeatures;
	info.queueCreateInfoCount = queues.size();
	info.pQueueCreateInfos = queues.data();
	info.enabledExtensionCount = fExtensions.size();
	info.ppEnabledExtensionNames = fExtensions.data();
	VkResult result = CreateDevice(physicalDevice, &info, NULL, &fDevice);
	if (result != VK_SUCCESS) {
		fDevice = VK_NULL_HANDLE;
		return to_status(result);
	}

	const bool swapchain = _HasExtension(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	bool complete = true;
#define GET_CALL(name) \
	name = (PFN_vk##name)GetDeviceProcAddr(fDevice, "vk" #name); \
	complete &= name != NULL \
		|| (!swapchain && strstr(#name, "KHR") != NULL);
	R5_VULKAN_DEVICE_CALLS(GET_CALL)
#undef GET_CALL

	for (int type = 0; type < kQueueTypes; type++) {
		if (found[type] == UINT32_MAX)
			continue;
		gpu_queue& queue = fQueues[type];
		GetDeviceQueue(fDevice, found[type], 0, &queue.queue);
		queue.family = found[type];
		queue.index = 0;
		queue.flags = families[found[type]].queueFlags;
		if (QueueLock((gpu_queue_type)type) != NULL)
			continue;
		queue_lock lock;
		lock.queue = queue.queue;
		lock.lock = new(std::nothrow) BLocker("GPU queue");
		if (lock.lock == NULL)
			return B_NO_MEMORY;
		fQueueLocks.push_back(lock);
	}
	return complete ? B_OK : B_NOT_SUPPORTED;
}


void
SharedDevice::_DestroyDevice()
{
	if (fDevice != VK_NULL_HANDLE) {
		if (DeviceWaitIdle != NULL)
			DeviceWaitIdle(fDevice);
		if (DestroyDevice != NULL)
			DestroyDevice(fDevice, NULL);
		fDevice = VK_NULL_HANDLE;
	}
	for (size_t i = 0; i < fQueueLocks.size(); i++)
		delete fQueueLocks[i].lock;
	fQueueLocks.clear();
	for (int type = 0; type < kQueueTypes; type++)
		fQueues[type] = gpu_queue();
}


} // namespace BGraphicsKit
