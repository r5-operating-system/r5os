/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Step A4 of docs/design/VIDEO-DECODE.md. Asks Vulkan which videos the
 * graphics card decodes. For every Vulkan device one line with its name, then
 * one line per format:
 *
 *   video-test: device "<name>"
 *   video-test: h265 10 bit up to 8192x4352, level 6.1, 17 pictures kept
 *
 * The level is "-" when this program does not know the driver's number. The
 * last line is one of
 *
 *   video-test: <n> formats
 *   video-test: no video engine
 *   video-test: FAIL <reason>
 *
 * Exit code: 0 when a device decodes something, 2 when none has a video
 * engine (which is no error), 1 when Vulkan itself failed.
 *
 * With films, or a folder of films, as arguments it decodes them and compares
 * the pictures (step V1, FilmTest.cpp), one line per film:
 *
 *   video-test: <film>: 120 of 120 pictures the same, and the checksums are right
 *   video-test: <film>: not decoded by the graphics card
 *   video-test: FAIL <film>: <n> of <m> pictures the same, ...
 *
 * scripts/hw-trace/make-video-tests.sh makes the films and their checksums.
 * The exit code is 0 when all films that the card takes are right, 2 when it
 * takes none, and 1 when something is wrong.
 */


#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <new>

#include <vulkan/vulkan.h>

#include "FilmTest.h"


struct Functions {
	PFN_vkDestroyInstance					destroyInstance;
	PFN_vkEnumeratePhysicalDevices			enumerate;
	PFN_vkGetPhysicalDeviceProperties		properties;
	PFN_vkEnumerateDeviceExtensionProperties	extensions;
	PFN_vkGetPhysicalDeviceQueueFamilyProperties2	queues;
	PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR		videoCapabilities;
};


struct Format {
	const char*							name;
	int									bits;
	VkVideoCodecOperationFlagBitsKHR	operation;
	int									profile;
};


static const Format kFormats[] = {
	{ "h264", 8, VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR,
		STD_VIDEO_H264_PROFILE_IDC_HIGH },
	{ "h265", 8, VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR,
		STD_VIDEO_H265_PROFILE_IDC_MAIN },
	{ "h265", 10, VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR,
		STD_VIDEO_H265_PROFILE_IDC_MAIN_10 },
	{ "vp9", 8, VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR,
		STD_VIDEO_VP9_PROFILE_0 },
	{ "vp9", 10, VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR,
		STD_VIDEO_VP9_PROFILE_2 },
	{ "av1", 8, VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR,
		STD_VIDEO_AV1_PROFILE_MAIN },
	{ "av1", 10, VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR,
		STD_VIDEO_AV1_PROFILE_MAIN }
};


static int
fail(const char* reason, int code)
{
	printf("video-test: FAIL %s (%d)\n", reason, code);
	return kExitFailed;
}


// The level as people write it. The header numbers the levels from 0 in the
// order of the standards.
static const char*
level_name(VkVideoCodecOperationFlagBitsKHR operation, int level)
{
	static const char* const kH264[] = { "1.0", "1.1", "1.2", "1.3", "2.0",
		"2.1", "2.2", "3.0", "3.1", "3.2", "4.0", "4.1", "4.2", "5.0", "5.1",
		"5.2", "6.0", "6.1", "6.2" };
	static const char* const kH265[] = { "1.0", "2.0", "2.1", "3.0", "3.1",
		"4.0", "4.1", "5.0", "5.1", "5.2", "6.0", "6.1", "6.2" };
	static const char* const kVP9[] = { "1.0", "1.1", "2.0", "2.1", "3.0",
		"3.1", "4.0", "4.1", "5.0", "5.1", "5.2", "6.0", "6.1", "6.2" };
	static const char* const kAV1[] = { "2.0", "2.1", "2.2", "2.3", "3.0",
		"3.1", "3.2", "3.3", "4.0", "4.1", "4.2", "4.3", "5.0", "5.1", "5.2",
		"5.3", "6.0", "6.1", "6.2", "6.3", "7.0", "7.1", "7.2", "7.3" };

	const char* const* names;
	int count;
	switch (operation) {
		case VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR:
			names = kH264;
			count = sizeof(kH264) / sizeof(kH264[0]);
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR:
			names = kH265;
			count = sizeof(kH265) / sizeof(kH265[0]);
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR:
			names = kVP9;
			count = sizeof(kVP9) / sizeof(kVP9[0]);
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR:
			names = kAV1;
			count = sizeof(kAV1) / sizeof(kAV1[0]);
			break;
		default:
			return "-";
	}
	return level >= 0 && level < count ? names[level] : "-";
}


// Asks for one format and prints its line. False when the driver has not got it.
static bool
print_format(const Functions& vk, VkPhysicalDevice device, const Format& format)
{
	VkVideoDecodeH264ProfileInfoKHR h264 = {};
	h264.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PROFILE_INFO_KHR;
	h264.stdProfileIdc = (StdVideoH264ProfileIdc)format.profile;
	h264.pictureLayout = VK_VIDEO_DECODE_H264_PICTURE_LAYOUT_PROGRESSIVE_KHR;
	VkVideoDecodeH265ProfileInfoKHR h265 = {};
	h265.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_PROFILE_INFO_KHR;
	h265.stdProfileIdc = (StdVideoH265ProfileIdc)format.profile;
	VkVideoDecodeVP9ProfileInfoKHR vp9 = {};
	vp9.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_VP9_PROFILE_INFO_KHR;
	vp9.stdProfile = (StdVideoVP9Profile)format.profile;
	VkVideoDecodeAV1ProfileInfoKHR av1 = {};
	av1.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_PROFILE_INFO_KHR;
	av1.stdProfile = (StdVideoAV1Profile)format.profile;

	VkVideoDecodeH264CapabilitiesKHR h264Caps = {};
	h264Caps.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_CAPABILITIES_KHR;
	VkVideoDecodeH265CapabilitiesKHR h265Caps = {};
	h265Caps.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_CAPABILITIES_KHR;
	VkVideoDecodeVP9CapabilitiesKHR vp9Caps = {};
	vp9Caps.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_VP9_CAPABILITIES_KHR;
	VkVideoDecodeAV1CapabilitiesKHR av1Caps = {};
	av1Caps.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_CAPABILITIES_KHR;

	VkVideoProfileInfoKHR profile = {};
	profile.sType = VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR;
	profile.videoCodecOperation = format.operation;
	profile.chromaSubsampling = VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR;
	profile.lumaBitDepth = format.bits == 10
		? VK_VIDEO_COMPONENT_BIT_DEPTH_10_BIT_KHR
		: VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR;
	profile.chromaBitDepth = profile.lumaBitDepth;

	VkVideoDecodeCapabilitiesKHR decodeCaps = {};
	decodeCaps.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_CAPABILITIES_KHR;
	switch (format.operation) {
		case VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR:
			profile.pNext = &h264;
			decodeCaps.pNext = &h264Caps;
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR:
			profile.pNext = &h265;
			decodeCaps.pNext = &h265Caps;
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR:
			profile.pNext = &vp9;
			decodeCaps.pNext = &vp9Caps;
			break;
		default:
			profile.pNext = &av1;
			decodeCaps.pNext = &av1Caps;
			break;
	}
	VkVideoCapabilitiesKHR caps = {};
	caps.sType = VK_STRUCTURE_TYPE_VIDEO_CAPABILITIES_KHR;
	caps.pNext = &decodeCaps;

	if (vk.videoCapabilities(device, &profile, &caps) != VK_SUCCESS)
		return false;

	int level;
	switch (format.operation) {
		case VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR:
			level = (int)h264Caps.maxLevelIdc;
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR:
			level = (int)h265Caps.maxLevelIdc;
			break;
		case VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR:
			level = (int)vp9Caps.maxLevel;
			break;
		default:
			level = (int)av1Caps.maxLevel;
			break;
	}
	printf("video-test: %s %d bit up to %ux%u, level %s, %u pictures kept\n",
		format.name, format.bits, (unsigned)caps.maxCodedExtent.width,
		(unsigned)caps.maxCodedExtent.height,
		level_name(format.operation, level), (unsigned)caps.maxDpbSlots);
	return true;
}


// The decoders that the driver was built with. ANV names H.264 and H.265 at its
// queue, and answers questions about them, also without their decoders.
static VkVideoCodecOperationFlagsKHR
built_operations(const Functions& vk, VkPhysicalDevice device)
{
	static const struct {
		const char*							name;
		VkVideoCodecOperationFlagBitsKHR	operation;
	} kDecoders[] = {
		{ VK_KHR_VIDEO_DECODE_H264_EXTENSION_NAME,
			VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR },
		{ VK_KHR_VIDEO_DECODE_H265_EXTENSION_NAME,
			VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR },
		{ VK_KHR_VIDEO_DECODE_VP9_EXTENSION_NAME,
			VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR },
		{ VK_KHR_VIDEO_DECODE_AV1_EXTENSION_NAME,
			VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR }
	};

	uint32_t count = 0;
	if (vk.extensions(device, NULL, &count, NULL) != VK_SUCCESS || count == 0)
		return 0;
	VkExtensionProperties* extensions
		= new(std::nothrow) VkExtensionProperties[count];
	VkVideoCodecOperationFlagsKHR operations = 0;
	if (extensions != NULL
		&& vk.extensions(device, NULL, &count, extensions) >= 0) {
		for (uint32_t i = 0; i < count; i++) {
			for (size_t j = 0; j < sizeof(kDecoders) / sizeof(kDecoders[0]);
					j++) {
				if (strcmp(extensions[i].extensionName, kDecoders[j].name) == 0)
					operations |= kDecoders[j].operation;
			}
		}
	}
	delete[] extensions;
	return operations;
}


// The codecs that the device's decode queues take. 0: it has no such queue.
static VkVideoCodecOperationFlagsKHR
decode_operations(const Functions& vk, VkPhysicalDevice device)
{
	uint32_t count = 0;
	vk.queues(device, &count, NULL);
	if (count == 0)
		return 0;

	VkQueueFamilyProperties2* families
		= new(std::nothrow) VkQueueFamilyProperties2[count];
	VkQueueFamilyVideoPropertiesKHR* video
		= new(std::nothrow) VkQueueFamilyVideoPropertiesKHR[count];
	VkVideoCodecOperationFlagsKHR operations = 0;
	if (families != NULL && video != NULL) {
		memset(families, 0, count * sizeof(families[0]));
		memset(video, 0, count * sizeof(video[0]));
		for (uint32_t i = 0; i < count; i++) {
			families[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2;
			families[i].pNext = &video[i];
			video[i].sType
				= VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR;
		}
		vk.queues(device, &count, families);
		for (uint32_t i = 0; i < count; i++) {
			if ((families[i].queueFamilyProperties.queueFlags
					& VK_QUEUE_VIDEO_DECODE_BIT_KHR) != 0)
				operations |= video[i].videoCodecOperations;
		}
	}
	delete[] families;
	delete[] video;
	return operations;
}


static int
list_formats(const Functions& vk, VkInstance instance)
{
	uint32_t count = 0;
	VkResult result = vk.enumerate(instance, &count, NULL);
	if (result != VK_SUCCESS)
		return fail("vkEnumeratePhysicalDevices", result);
	VkPhysicalDevice devices[8];
	if (count > sizeof(devices) / sizeof(devices[0]))
		count = sizeof(devices) / sizeof(devices[0]);
	// VK_INCOMPLETE is success: more devices than fit.
	if (count > 0) {
		result = vk.enumerate(instance, &count, devices);
		if (result < 0)
			return fail("vkEnumeratePhysicalDevices", result);
	}

	int formats = 0;
	for (uint32_t i = 0; i < count; i++) {
		VkPhysicalDeviceProperties properties;
		vk.properties(devices[i], &properties);
		printf("video-test: device \"%s\"\n", properties.deviceName);

		// Without this call the loader knows no driver with video.
		if (vk.videoCapabilities == NULL)
			continue;
		VkVideoCodecOperationFlagsKHR operations
			= decode_operations(vk, devices[i])
				& built_operations(vk, devices[i]);
		for (size_t j = 0; j < sizeof(kFormats) / sizeof(kFormats[0]); j++) {
			if ((operations & kFormats[j].operation) != 0
				&& print_format(vk, devices[i], kFormats[j]))
				formats++;
		}
	}

	if (formats == 0) {
		printf("video-test: no video engine\n");
		return kExitNoEngine;
	}
	printf("video-test: %d formats\n", formats);
	return kExitGood;
}


int
main(int argc, char** argv)
{
	if (argc > 1 && argv[1][0] == '-') {
		printf("usage: %s [<film or folder> ...]\n"
			"Lists the videos that the graphics card decodes. With films it "
			"compares their\npictures with those of the processor.\n",
			argv[0]);
		return strcmp(argv[1], "--help") == 0 ? kExitGood : kExitFailed;
	}

	// Mesa has video behind these switches, for Intel and for older AMD cards.
	// A test wants to see it. Mesa reads them when the driver is loaded.
	setenv("ANV_DEBUG", "video-decode", 0);
	setenv("RADV_EXPERIMENTAL", "video_decode", 0);

	if (argc > 1)
		return test_films(argv + 1, argc - 1);

	void* library = dlopen("libvulkan.so.1", RTLD_NOW);
	if (library == NULL)
		return fail("no Vulkan loader", 0);
	PFN_vkGetInstanceProcAddr get = (PFN_vkGetInstanceProcAddr)dlsym(library,
		"vkGetInstanceProcAddr");
	PFN_vkCreateInstance create = get == NULL
		? NULL : (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
	if (create == NULL)
		return fail("no Vulkan loader", 0);

	VkApplicationInfo application = {};
	application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	application.pApplicationName = "r5-video-test";
	application.apiVersion = VK_API_VERSION_1_3;
	VkInstanceCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &application;
	VkInstance instance = VK_NULL_HANDLE;
	VkResult result = create(&info, NULL, &instance);
	if (result != VK_SUCCESS)
		return fail("vkCreateInstance", result);

	Functions vk;
	vk.destroyInstance = (PFN_vkDestroyInstance)get(instance,
		"vkDestroyInstance");
	vk.enumerate = (PFN_vkEnumeratePhysicalDevices)get(instance,
		"vkEnumeratePhysicalDevices");
	vk.properties = (PFN_vkGetPhysicalDeviceProperties)get(instance,
		"vkGetPhysicalDeviceProperties");
	vk.extensions = (PFN_vkEnumerateDeviceExtensionProperties)get(instance,
		"vkEnumerateDeviceExtensionProperties");
	vk.queues = (PFN_vkGetPhysicalDeviceQueueFamilyProperties2)get(instance,
		"vkGetPhysicalDeviceQueueFamilyProperties2");
	vk.videoCapabilities = (PFN_vkGetPhysicalDeviceVideoCapabilitiesKHR)get(
		instance, "vkGetPhysicalDeviceVideoCapabilitiesKHR");
	if (vk.destroyInstance == NULL || vk.enumerate == NULL
		|| vk.properties == NULL || vk.extensions == NULL || vk.queues == NULL)
		return fail("a Vulkan function is missing", 0);

	int status = list_formats(vk, instance);
	vk.destroyInstance(instance, NULL);
	return status;
}
