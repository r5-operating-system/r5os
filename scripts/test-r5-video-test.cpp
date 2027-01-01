/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A stand-in libvulkan.so.1 for scripts/test-r5-video-test.sh. FAKE_VIDEO
 * says what its one device is: "none" (no video queue), "off" (a video queue
 * without a codec), "nocall" (a loader without the video calls), "fail"
 * (vkCreateInstance fails), "empty" (no device), "vcn" (H.264, H.265 and VP9,
 * but no 10 bit VP9), or "free" (the same card with a driver that was built
 * without H.264 and H.265).
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>


static bool
is(const char* what)
{
	const char* mode = getenv("FAKE_VIDEO");
	return mode != NULL && strcmp(mode, what) == 0;
}


static VkResult
create_instance(const VkInstanceCreateInfo*, const VkAllocationCallbacks*,
	VkInstance* instance)
{
	if (is("fail"))
		return VK_ERROR_INCOMPATIBLE_DRIVER;
	*instance = (VkInstance)1;
	return VK_SUCCESS;
}


static void
destroy_instance(VkInstance, const VkAllocationCallbacks*)
{
	// The test looks for this line: every way out destroys the instance.
	printf("destroyed\n");
}


static VkResult
enumerate(VkInstance, uint32_t* count, VkPhysicalDevice* devices)
{
	if (is("empty")) {
		*count = 0;
		return VK_SUCCESS;
	}
	if (devices != NULL)
		devices[0] = (VkPhysicalDevice)2;
	*count = 1;
	return VK_SUCCESS;
}


static void
get_properties(VkPhysicalDevice, VkPhysicalDeviceProperties* properties)
{
	memset(properties, 0, sizeof(*properties));
	strcpy(properties->deviceName, "stand-in");
}


static VkResult
get_extensions(VkPhysicalDevice, const char*, uint32_t* count,
	VkExtensionProperties* extensions)
{
	static const char* const kNames[] = {
		VK_KHR_VIDEO_DECODE_VP9_EXTENSION_NAME,
		VK_KHR_VIDEO_DECODE_H264_EXTENSION_NAME,
		VK_KHR_VIDEO_DECODE_H265_EXTENSION_NAME
	};
	*count = is("free") ? 1 : 3;
	for (uint32_t i = 0; extensions != NULL && i < *count; i++)
		strcpy(extensions[i].extensionName, kNames[i]);
	return VK_SUCCESS;
}


static void
get_queues(VkPhysicalDevice, uint32_t* count, VkQueueFamilyProperties2* families)
{
	if (families != NULL) {
		families[0].queueFamilyProperties.queueFlags = VK_QUEUE_GRAPHICS_BIT;
		if (*count > 1) {
			families[1].queueFamilyProperties.queueFlags
				= VK_QUEUE_VIDEO_DECODE_BIT_KHR;
			VkQueueFamilyVideoPropertiesKHR* video
				= (VkQueueFamilyVideoPropertiesKHR*)families[1].pNext;
			if (is("vcn") || is("free")) {
				video->videoCodecOperations
					= VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR
						| VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR
						| VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR;
			}
		}
	}
	*count = is("none") ? 1 : 2;
}


static VkResult
get_capabilities(VkPhysicalDevice, const VkVideoProfileInfoKHR* profile,
	VkVideoCapabilitiesKHR* caps)
{
	VkVideoDecodeCapabilitiesKHR* decode
		= (VkVideoDecodeCapabilitiesKHR*)caps->pNext;
	bool deep = profile->lumaBitDepth
		== VK_VIDEO_COMPONENT_BIT_DEPTH_10_BIT_KHR;
	caps->maxDpbSlots = 17;
	caps->maxCodedExtent.width = 8192;
	caps->maxCodedExtent.height = 4352;
	switch (profile->videoCodecOperation) {
		case VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR:
			caps->maxCodedExtent.width = 4096;
			caps->maxCodedExtent.height = 4096;
			((VkVideoDecodeH264CapabilitiesKHR*)decode->pNext)->maxLevelIdc
				= STD_VIDEO_H264_LEVEL_IDC_5_2;
			return VK_SUCCESS;
		case VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR:
			((VkVideoDecodeH265CapabilitiesKHR*)decode->pNext)->maxLevelIdc
				= STD_VIDEO_H265_LEVEL_IDC_6_1;
			return VK_SUCCESS;
		case VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR:
			if (deep)
				return VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR;
			((VkVideoDecodeVP9CapabilitiesKHR*)decode->pNext)->maxLevel
				= STD_VIDEO_VP9_LEVEL_6_1;
			return VK_SUCCESS;
		default:
			return VK_ERROR_VIDEO_PROFILE_CODEC_NOT_SUPPORTED_KHR;
	}
}


extern "C" PFN_vkVoidFunction
vkGetInstanceProcAddr(VkInstance, const char* name)
{
	if (strcmp(name, "vkCreateInstance") == 0)
		return (PFN_vkVoidFunction)create_instance;
	if (strcmp(name, "vkDestroyInstance") == 0)
		return (PFN_vkVoidFunction)destroy_instance;
	if (strcmp(name, "vkEnumeratePhysicalDevices") == 0)
		return (PFN_vkVoidFunction)enumerate;
	if (strcmp(name, "vkGetPhysicalDeviceProperties") == 0)
		return (PFN_vkVoidFunction)get_properties;
	if (strcmp(name, "vkEnumerateDeviceExtensionProperties") == 0)
		return (PFN_vkVoidFunction)get_extensions;
	if (strcmp(name, "vkGetPhysicalDeviceQueueFamilyProperties2") == 0)
		return (PFN_vkVoidFunction)get_queues;
	if (strcmp(name, "vkGetPhysicalDeviceVideoCapabilitiesKHR") == 0
		&& !is("nocall"))
		return (PFN_vkVoidFunction)get_capabilities;
	return NULL;
}
