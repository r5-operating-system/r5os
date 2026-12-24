/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12: the Graphite context of app_server (SkiaGpu.h).
 */


#include "SkiaGpu.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>
#include <sys/stat.h>

#include <Autolock.h>
#include <FindDirectory.h>
#include <driver_settings.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkExecutor.h"
#include "include/core/SkImage.h"
#include "include/core/SkMilestone.h"
#include "include/core/SkSurface.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/GraphiteTypes.h"
#include "include/gpu/graphite/PersistentPipelineStorage.h"
#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/Recording.h"
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/vk/VulkanGraphiteContext.h"
#include "include/gpu/graphite/vk/VulkanGraphiteTypes.h"
#include "include/gpu/MutableTextureState.h"
#include "include/gpu/vk/VulkanBackendContext.h"
#include "include/gpu/vk/VulkanExtensions.h"
#include "include/gpu/vk/VulkanMemoryAllocator.h"
#include "include/gpu/vk/VulkanMutableTextureState.h"
#include "include/gpu/vk/VulkanPreferredFeatures.h"
#include "src/gpu/vk/vulkanmemoryallocator/VulkanMemoryAllocatorPriv.h"

#include "GPUNode.h"
#include "PipelineDump.h"
#include "SkiaPainter.h"


#ifndef R5_SKIA_VERSION
#	define R5_SKIA_VERSION "m158"
#endif


namespace ContextFactory = skgpu::graphite::ContextFactory;
using skgpu::graphite::BackendTexture;
using skgpu::graphite::ContextOptions;
using skgpu::graphite::InsertRecordingInfo;
using skgpu::graphite::InsertStatus;
using skgpu::graphite::Recorder;
using skgpu::graphite::RecorderOptions;
using skgpu::graphite::Recording;
using skgpu::graphite::SampleCount;
using skgpu::graphite::SubmitInfo;
using skgpu::graphite::SyncToCpu;
typedef skgpu::graphite::Context GraphiteContext;


static PFN_vkGetInstanceProcAddr sGetInstanceProc;
static PFN_vkGetDeviceProcAddr sGetDeviceProc;


// The smallest device-local heap: VRAM on a GPU with its own memory or a
// carve-out, the system memory on Lavapipe. 0 when there is none.
static size_t
smallest_local_heap(VkInstance instance, VkPhysicalDevice physical)
{
	PFN_vkGetPhysicalDeviceMemoryProperties getProperties
		= (PFN_vkGetPhysicalDeviceMemoryProperties)sGetInstanceProc(instance,
			"vkGetPhysicalDeviceMemoryProperties");
	if (getProperties == NULL)
		return 0;
	VkPhysicalDeviceMemoryProperties properties;
	getProperties(physical, &properties);
	VkDeviceSize smallest = 0;
	for (uint32_t i = 0; i < properties.memoryHeapCount; i++) {
		const VkMemoryHeap& heap = properties.memoryHeaps[i];
		if ((heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) == 0)
			continue;
		if (smallest == 0 || heap.size < smallest)
			smallest = heap.size;
	}
	return (size_t)smallest;
}


// One VkQueue, two threads: the draw thread submits Skia's work and the
// compose thread its frame. Vulkan wants every call that uses the queue
// externally synchronized, so Graphite's queue calls (through get_proc) and
// the compositor's (SkiaGpu::LockQueue()) take this lock.
static BLocker sQueueLock("vulkan queue");


// M13 step 2: the pipeline cache on disk
static const bigtime_t kPipelineSyncInterval = 10000000;
static const size_t kPipelineDataLargest = 32 * 1024 * 1024;
static PFN_vkQueueSubmit sQueueSubmit;
static PFN_vkQueueWaitIdle sQueueWaitIdle;
static PFN_vkDeviceWaitIdle sDeviceWaitIdle;
static PFN_vkQueueBindSparse sQueueBindSparse;


static VKAPI_ATTR VkResult VKAPI_CALL
locked_queue_submit(VkQueue queue, uint32_t count, const VkSubmitInfo* submits,
	VkFence fence)
{
	BAutolock _(sQueueLock);
	return sQueueSubmit(queue, count, submits, fence);
}


static VKAPI_ATTR VkResult VKAPI_CALL
locked_queue_wait_idle(VkQueue queue)
{
	BAutolock _(sQueueLock);
	return sQueueWaitIdle(queue);
}


static VKAPI_ATTR VkResult VKAPI_CALL
locked_device_wait_idle(VkDevice device)
{
	BAutolock _(sQueueLock);
	return sDeviceWaitIdle(device);
}


static VKAPI_ATTR VkResult VKAPI_CALL
locked_queue_bind_sparse(VkQueue queue, uint32_t count,
	const VkBindSparseInfo* infos, VkFence fence)
{
	BAutolock _(sQueueLock);
	return sQueueBindSparse(queue, count, infos, fence);
}


static bool sDebugProfile = false;
// GPU perf round 1, A9: SkiaGpu::SetTwoRuns()
static bool sTwoRuns = false;
// X1 boot i7d: SkiaGpu::SetDesktopShown()
static int32 sDesktopShown = 0;
// X1 boot i7d: VK_EXT_pipeline_creation_feedback is on for the device
static int32 sCreationFeedback = 0;
// Review of boot i7d: the time of a fixed chain of dependent integer steps
// at the first slow pipeline, in microseconds (0: not measured yet)
static int64 sCpuProbeFirst = 0;


// The same work every time: a dependent multiply-add chain the compiler
// cannot shorten. Its time follows the core's clock, unlike the TSC, so a
// longer time than at the first slow pipeline means a slower CPU (a turbo
// window that ran out), not a heavier shader. A 3-cycle multiply per
// step: about 0.8 ms at 4 GHz.
static bigtime_t
cpu_speed_probe()
{
	uint64 value = 0x9e3779b97f4a7c15ull;
	bigtime_t start = system_time();
	for (uint32 i = 0; i < (1u << 20); i++)
		value = value * 6364136223846793005ull + i;
	bigtime_t took = system_time() - start;
	// keeps the chain
	if (value == 0)
		took++;
	return took;
}


static PFN_vkCreateGraphicsPipelines sRawCreateGraphicsPipelines;
static PFN_vkCreateComputePipelines sRawCreateComputePipelines;
static PFN_vkCreateShaderModule sRawCreateShaderModule;
static PFN_vkAllocateMemory sRawVulkanAllocateMemory;


static VkResult VKAPI_CALL
profiled_create_graphics_pipelines(VkDevice device,
	VkPipelineCache pipelineCache, uint32_t createInfoCount,
	const VkGraphicsPipelineCreateInfo* pCreateInfos,
	const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
	// X1 boot i7d: one pipeline gets the driver's feedback, unless the
	// caller asked for it already
	VkGraphicsPipelineCreateInfo info;
	VkPipelineCreationFeedbackCreateInfo feedbackInfo = {};
	VkPipelineCreationFeedback total = {};
	VkPipelineCreationFeedback stageFeedback[8] = {};
	bool feedback = false;
	if (atomic_get(&sCreationFeedback) != 0 && createInfoCount == 1
		&& pCreateInfos[0].stageCount <= 8) {
		feedback = true;
		for (const VkBaseInStructure* next
				= (const VkBaseInStructure*)pCreateInfos[0].pNext;
				next != NULL; next = next->pNext) {
			if (next->sType
					== VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO)
				feedback = false;
		}
	}
	if (feedback) {
		info = pCreateInfos[0];
		feedbackInfo.sType
			= VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO;
		feedbackInfo.pNext = info.pNext;
		feedbackInfo.pPipelineCreationFeedback = &total;
		feedbackInfo.pipelineStageCreationFeedbackCount = info.stageCount;
		feedbackInfo.pPipelineStageCreationFeedbacks = stageFeedback;
		info.pNext = &feedbackInfo;
		pCreateInfos = &info;
	}

	bigtime_t start = system_time();
	thread_info before;
	bool cpuKnown = get_thread_info(find_thread(NULL), &before) == B_OK;
	VkResult result = sRawCreateGraphicsPipelines(device, pipelineCache,
		createInfoCount, pCreateInfos, pAllocator, pPipelines);
	bigtime_t took = system_time() - start;
	SkiaGpu::Profile(SkiaGpu::kCountPipelines, createInfoCount);
	SkiaGpu::Profile(SkiaGpu::kTimePipelines, took);
	// X1 boot i7d (14 Dec 2026): on ANV's first start one pipeline took
	// 0.3 to 3 s (the profile's time is the wall clock). A slow one says
	// whether the driver computed (thread CPU near the wall time) or
	// waited (a lock, the disk), with its stages.
	thread_info after;
	if (took >= 250000 && cpuKnown
		&& get_thread_info(find_thread(NULL), &after) == B_OK) {
		bigtime_t cpu = (after.user_time + after.kernel_time)
			- (before.user_time + before.kernel_time);
		uint32 stages = createInfoCount > 0 ? pCreateInfos[0].stageCount : 0;
		// Review of boot i7d: whether the CPU itself got slower
		bigtime_t probe = cpu_speed_probe();
		atomic_test_and_set64(&sCpuProbeFirst, probe, 0);
		syslog(LOG_INFO, "app_server: gpu draw pipeline slow: %" B_PRId64
			" ms, thread cpu %" B_PRId64 " ms (kernel %" B_PRId64 " ms), %"
			B_PRIu32 " pipelines, %" B_PRIu32 " stages, cache %s, cpu probe %"
			B_PRId64 " us (first %" B_PRId64 " us)\n",
			took / 1000, cpu / 1000,
			(after.kernel_time - before.kernel_time) / 1000,
			createInfoCount, stages,
			pipelineCache != VK_NULL_HANDLE ? "yes" : "no", probe,
			atomic_get64(&sCpuProbeFirst));
		// X1 boot 54: the pipeline itself, to compile it again on Linux
		PipelineDump::Write(createInfoCount, pCreateInfos, took, cpu,
			after.kernel_time - before.kernel_time);
		if (feedback && (total.flags
				& VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT) != 0) {
			// the driver's own clock: the whole pipeline, whether a cache
			// had it, and each stage (on ANV the NIR and brw work of that
			// stage); the rest of the wall time is outside the stages
			char line[256];
			const VkPipelineCreationFeedbackFlags kCacheHit
				= VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT;
			int length = snprintf(line, sizeof(line), "driver %" B_PRIu64
				" ms%s, stages", total.duration / 1000000,
				(total.flags & kCacheHit) != 0 ? " (cache hit)" : "");
			for (uint32 s = 0; s < stages && length > 0
					&& length < (int)sizeof(line); s++) {
				length += snprintf(line + length, sizeof(line) - length,
					" %#x:%" B_PRIu64 " ms",
					(unsigned)pCreateInfos[0].pStages[s].stage,
					(stageFeedback[s].flags
						& VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT) != 0
						? stageFeedback[s].duration / 1000000 : 0);
			}
			syslog(LOG_INFO, "app_server: gpu draw pipeline slow: %s\n",
				line);
		}
	}
	return result;
}


static VkResult VKAPI_CALL
profiled_create_compute_pipelines(VkDevice device,
	VkPipelineCache pipelineCache, uint32_t createInfoCount,
	const VkComputePipelineCreateInfo* pCreateInfos,
	const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines)
{
	bigtime_t start = system_time();
	VkResult result = sRawCreateComputePipelines(device, pipelineCache,
		createInfoCount, pCreateInfos, pAllocator, pPipelines);
	SkiaGpu::Profile(SkiaGpu::kCountComputePipelines, createInfoCount);
	SkiaGpu::Profile(SkiaGpu::kTimeComputePipelines, system_time() - start);
	return result;
}


static VkResult VKAPI_CALL
profiled_create_shader_module(VkDevice device,
	const VkShaderModuleCreateInfo* pCreateInfo,
	const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule)
{
	bigtime_t start = system_time();
	VkResult result = sRawCreateShaderModule(device, pCreateInfo, pAllocator,
		pShaderModule);
	SkiaGpu::Profile(SkiaGpu::kCountShaders, 1);
	SkiaGpu::Profile(SkiaGpu::kTimeShaders, system_time() - start);
	return result;
}


static VkResult VKAPI_CALL
profiled_allocate_memory(VkDevice device,
	const VkMemoryAllocateInfo* pAllocateInfo,
	const VkAllocationCallbacks* pAllocator, VkDeviceMemory* pMemory)
{
	bigtime_t start = system_time();
	VkResult result = sRawVulkanAllocateMemory(device, pAllocateInfo,
		pAllocator, pMemory);
	SkiaGpu::Profile(SkiaGpu::kCountAllocMem, 1);
	SkiaGpu::Profile(SkiaGpu::kTimeAllocMem, system_time() - start);
	return result;
}


static PFN_vkVoidFunction
get_proc(const char* name, VkInstance instance, VkDevice device)
{
	if (device == VK_NULL_HANDLE)
		return sGetInstanceProc(instance, name);
	PFN_vkVoidFunction function = sGetDeviceProc(device, name);
	if (function == NULL)
		return NULL;
	// X1 boot 54: with gpu_debug, what a slow pipeline was made of
	function = PipelineDump::Wrap(name, function);
	if (strcmp(name, "vkQueueSubmit") == 0) {
		sQueueSubmit = (PFN_vkQueueSubmit)function;
		return (PFN_vkVoidFunction)locked_queue_submit;
	}
	if (strcmp(name, "vkQueueWaitIdle") == 0) {
		sQueueWaitIdle = (PFN_vkQueueWaitIdle)function;
		return (PFN_vkVoidFunction)locked_queue_wait_idle;
	}
	if (strcmp(name, "vkDeviceWaitIdle") == 0) {
		sDeviceWaitIdle = (PFN_vkDeviceWaitIdle)function;
		return (PFN_vkVoidFunction)locked_device_wait_idle;
	}
	if (strcmp(name, "vkQueueBindSparse") == 0) {
		sQueueBindSparse = (PFN_vkQueueBindSparse)function;
		return (PFN_vkVoidFunction)locked_queue_bind_sparse;
	}
	// X1 boot i7d (14 Dec 2026): for the "pipeline slow" line. GPU perf
	// round 1, A13: only with gpu_debug on every GPU, as the profile
	// counters (the wrapper timed every pipeline on Intel too)
	if (sDebugProfile
		&& strcmp(name, "vkCreateGraphicsPipelines") == 0) {
		sRawCreateGraphicsPipelines = (PFN_vkCreateGraphicsPipelines)function;
		return (PFN_vkVoidFunction)profiled_create_graphics_pipelines;
	}
	if (sDebugProfile) {
		if (strcmp(name, "vkCreateComputePipelines") == 0) {
			sRawCreateComputePipelines = (PFN_vkCreateComputePipelines)function;
			return (PFN_vkVoidFunction)profiled_create_compute_pipelines;
		}
		if (strcmp(name, "vkCreateShaderModule") == 0) {
			sRawCreateShaderModule = (PFN_vkCreateShaderModule)function;
			return (PFN_vkVoidFunction)profiled_create_shader_module;
		}
		if (strcmp(name, "vkAllocateMemory") == 0) {
			sRawVulkanAllocateMemory = (PFN_vkAllocateMemory)function;
			return (PFN_vkVoidFunction)profiled_allocate_memory;
		}
	}
	return function;
}


// M13 step 2: the window images and the run's semaphores, made by
// app_server on the compositor's device
static VkDevice sDevice;
static VkQueue sQueue;
static PFN_vkQueueSubmit sRawQueueSubmit;
static PFN_vkCreateImage sCreateImage;
static PFN_vkDestroyImage sDestroyImage;
static PFN_vkGetImageMemoryRequirements sGetImageMemoryRequirements;
static PFN_vkAllocateMemory sAllocateMemory;
static PFN_vkFreeMemory sFreeMemory;
static PFN_vkBindImageMemory sBindImageMemory;
static PFN_vkCreateImageView sCreateImageView;
static PFN_vkDestroyImageView sDestroyImageView;
static PFN_vkCreateSemaphore sCreateSemaphore;
static PFN_vkDestroySemaphore sDestroySemaphore;
static PFN_vkCreateFence sCreateFence;
static PFN_vkDestroyFence sDestroyFence;
static PFN_vkResetFences sResetFences;
static PFN_vkWaitForFences sWaitForFences;
static VkPhysicalDeviceMemoryProperties sMemoryProperties;
// Review 17 Nov 2026: one flag kept every image of every later device too
// (after a failed RADV start Lavapipe never freed a window image). Now a
// device's images are kept only when that device's memory had to be kept.
static int32 sImageGeneration = 0;
static int32 sKeptGeneration = -1;
// 6 Dec 2026 (audit A3-1, A4-12): the device's maxImageDimension2D; a
// larger window image is not asked of the driver (invalid usage)
static uint32 sMaxImageDimension = 0;
// 6 Dec 2026 (audit 1.12, A3-2): the longest a run's fence is waited for.
// RADV: as the compose fence (kFenceLimit); the kernel's 10 s hang
// watchdog decides first. Lavapipe: a run is CPU work, the longest seen
// was 49 s (third QEMU run, 2048-operation pictures, before the throttle
// of 6 Dec); a run this long is a stuck driver.
static const bigtime_t kRunFenceLimit = 15000000;
static const bigtime_t kCpuRunFenceLimit = 120000000;


/*static*/ bool
SkiaGpu::ImageFits(int32 width, int32 height)
{
	if (width <= 0 || height <= 0)
		return false;
	return sMaxImageDimension == 0 || ((uint32)width <= sMaxImageDimension
		&& (uint32)height <= sMaxImageDimension);
}


SkiaDeviceFeatures::SkiaDeviceFeatures(uint32 apiVersion)
	:
	fPreferred(new(std::nothrow) skgpu::VulkanPreferredFeatures),
	fFeatures2(new(std::nothrow) VkPhysicalDeviceFeatures2)
{
	if (fPreferred != NULL)
		((skgpu::VulkanPreferredFeatures*)fPreferred)->init(apiVersion);
	if (fFeatures2 != NULL) {
		VkPhysicalDeviceFeatures2* features
			= (VkPhysicalDeviceFeatures2*)fFeatures2;
		memset(features, 0, sizeof(*features));
		features->sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	}
}


SkiaDeviceFeatures::~SkiaDeviceFeatures()
{
	// the chain behind fFeatures2 belongs to fPreferred
	delete (skgpu::VulkanPreferredFeatures*)fPreferred;
	delete (VkPhysicalDeviceFeatures2*)fFeatures2;
}


bool
SkiaDeviceFeatures::InitCheck() const
{
	return fPreferred != NULL && fFeatures2 != NULL;
}


void
SkiaDeviceFeatures::AddInstanceExtensions(const void* available,
	uint32 count, std::vector<const char*>& extensions)
{
	if (!InitCheck())
		return;
	((skgpu::VulkanPreferredFeatures*)fPreferred)->addToInstanceExtensions(
		(const VkExtensionProperties*)available, count, extensions);
}


const void*
SkiaDeviceFeatures::AddDeviceFeatures(void* getFeatures2, void* physical,
	const void* available, uint32 count, std::vector<const char*>& extensions)
{
	if (!InitCheck() || getFeatures2 == NULL)
		return NULL;
	skgpu::VulkanPreferredFeatures* preferred
		= (skgpu::VulkanPreferredFeatures*)fPreferred;
	VkPhysicalDeviceFeatures2* features
		= (VkPhysicalDeviceFeatures2*)fFeatures2;
	preferred->addFeaturesToQuery((const VkExtensionProperties*)available,
		count, *features);
	((PFN_vkGetPhysicalDeviceFeatures2)getFeatures2)(
		(VkPhysicalDevice)physical, features);
	preferred->addFeaturesToEnable(extensions, *features);
	return features;
}


SkiaImage::SkiaImage()
	:
	fImage(0),
	fView(0),
	fMemory(0),
	fWidth(0),
	fHeight(0),
	fTexture(NULL),
	fGeneration(atomic_get(&sImageGeneration)),
	fAllocatedWidth(0),
	fAllocatedHeight(0),
	fBacking(NULL)
{
}


SkiaImage::~SkiaImage()
{
	// M13 step 4: an image on another one's VkImage frees nothing itself;
	// the owner goes with its last reference
	if (fBacking != NULL) {
		fBacking->ReleaseReference();
		return;
	}
	// Every user is done: Graphite called the release proc after its last
	// command buffer with the image finished, and the last compose frame
	// that sampled it passed its fence.
	delete (BackendTexture*)fTexture;
	if (fGeneration <= atomic_get(&sKeptGeneration))
		return;
	if (fView != 0)
		sDestroyImageView(sDevice, (VkImageView)fView, NULL);
	if (fImage != 0)
		sDestroyImage(sDevice, (VkImage)fImage, NULL);
	if (fMemory != 0)
		sFreeMemory(sDevice, (VkDeviceMemory)fMemory, NULL);
}


/*static*/ void
SkiaGpu::KeepImageMemory()
{
	atomic_set(&sKeptGeneration, atomic_get(&sImageGeneration));
}


/*static*/ void
SkiaGpu::LockQueue()
{
	sQueueLock.Lock();
}


/*static*/ void
SkiaGpu::UnlockQueue()
{
	sQueueLock.Unlock();
}


/*!	M13 step 2 (step 1's item, owner 16 Nov 2026): Graphite's Vulkan
	pipeline cache on disk, so the warm-up after the first boot is short.
	app_server runs as uid 0, so the file is in the system cache directory
	(/boot/system/cache/app_server), not in a user's ~/config/cache. Its
	header holds a key made of the Skia version, the device and the driver
	(driverVersion and pipelineCacheUUID, which change with every Mesa
	build), so a Mesa update throws it away. A file that is too short or
	too long, or has another key, another size or a wrong checksum, is
	ignored and replaced at the next store.
*/
class PipelineStorage : public skgpu::graphite::PersistentPipelineStorage {
public:
	PipelineStorage(const VkPhysicalDeviceProperties& properties)
		:
		fIsCpu(properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU),
		fLastSize(0),
		fLastChecksum(0),
		fOfferedSize(0),
		fLock("skia pipeline storage"),
		fSem(-1),
		fWriter(-1),
		fQuit(false)
	{
		snprintf(fKey, sizeof(fKey), "r5 skia %s vendor %#" B_PRIx32
			" device %#" B_PRIx32 " driver %#" B_PRIx32 " %s uuid ",
			R5_SKIA_VERSION, (uint32)properties.vendorID,
			(uint32)properties.deviceID, (uint32)properties.driverVersion,
			properties.deviceName);
		size_t length = strlen(fKey);
		for (uint32 i = 0; i < VK_UUID_SIZE && length + 3 < sizeof(fKey); i++) {
			snprintf(fKey + length, sizeof(fKey) - length, "%02x",
				properties.pipelineCacheUUID[i]);
			length += 2;
		}
		fPath[0] = '\0';
		char directory[B_PATH_NAME_LENGTH];
		if (find_directory(B_SYSTEM_CACHE_DIRECTORY, -1, true, directory,
				sizeof(directory)) == B_OK) {
			strlcat(directory, "/app_server", sizeof(directory));
			mkdir(directory, 0755);
			// Separate cache file per vendor/device so a Lavapipe start never
			// overwrites or invalidates the RADV pipeline cache.
			snprintf(fPath, sizeof(fPath), "%s/skia-pipelines-%04" B_PRIx32
				"-%04" B_PRIx32, directory, (uint32)properties.vendorID,
				(uint32)properties.deviceID);
		}
		if (!fIsCpu && fPath[0] != '\0') {
			fSem = create_sem(0, "skia pipeline store");
			if (fSem >= 0) {
				fWriter = spawn_thread(_WriterThread, "skia pipeline cache",
					B_LOW_PRIORITY, this);
				if (fWriter >= 0)
					resume_thread(fWriter);
			}
		}
	}

	~PipelineStorage() override
	{
		if (fWriter >= 0) {
			{
				BAutolock _(fLock);
				fQuit = true;
			}
			release_sem(fSem);
			status_t dummy;
			wait_for_thread(fWriter, &dummy);
			fWriter = -1;
		}
		if (fSem >= 0) {
			delete_sem(fSem);
			fSem = -1;
		}
	}

	/*!	X1 boot i7 (14 Dec 2026): true when no usable cache is on disk for
		this device and driver, before the context reads it: the first
		start of a GPU, or the first after a Mesa update. Only the header
		and the file size are read here; load() still checks the checksum.
	*/
	bool Cold() const
	{
		if (fIsCpu || fPath[0] == '\0')
			return false;
		int fd = open(fPath, O_RDONLY);
		if (fd < 0)
			return true;
		struct stat st;
		Header header;
		bool usable = fstat(fd, &st) == 0
			&& st.st_size > (off_t)sizeof(Header)
			&& st.st_size <= (off_t)(sizeof(Header) + kLargest)
			&& read(fd, &header, sizeof(header)) == (ssize_t)sizeof(header)
			&& memcmp(header.magic, kMagic, sizeof(header.magic)) == 0
			&& strncmp(header.key, fKey, sizeof(header.key)) == 0
			&& header.size == (uint64)st.st_size - sizeof(Header);
		close(fd);
		return !usable;
	}

	sk_sp<SkData> load() override
	{
		if (fIsCpu || fPath[0] == '\0')
			return nullptr;
		int fd = open(fPath, O_RDONLY);
		if (fd < 0) {
			syslog(LOG_INFO, "app_server: gpu draw pipeline cache none\n");
			return nullptr;
		}
		struct stat st;
		sk_sp<SkData> data;
		if (fstat(fd, &st) == 0 && st.st_size > (off_t)sizeof(Header)
			&& st.st_size <= (off_t)(sizeof(Header) + kLargest)) {
			Header header;
			size_t size = (size_t)st.st_size - sizeof(Header);
			sk_sp<SkData> bytes = SkData::MakeUninitialized(size);
			if (read(fd, &header, sizeof(header)) == (ssize_t)sizeof(header)
				&& read(fd, bytes->writable_data(), size) == (ssize_t)size
				&& memcmp(header.magic, kMagic, sizeof(header.magic)) == 0
				&& strncmp(header.key, fKey, sizeof(header.key)) == 0
				&& header.size == size
				&& header.checksum == _Checksum(bytes->data(), size)) {
				data = bytes;
				fLastSize = size;
				fLastChecksum = header.checksum;
				fOfferedSize = size;
			}
		}
		close(fd);
		syslog(LOG_INFO, "app_server: gpu draw pipeline cache %s\n",
			data ? "loaded" : "ignored");
		return data;
	}

	void store(const SkData& data) override
	{
		// Lavapipe's VkPipelineCache is a no-op stub (312-byte header only);
		// its on-disk caching is handled by Mesa's llvmpipe disk cache.
		if (fIsCpu || fPath[0] == '\0' || data.size() == 0
			|| data.size() > kLargest)
			return;
		// 14 Dec 2026 (performance audit, P18): an AMD syslog of 12 Dec
		// shows "pipeline cache stored 683 KB" four times: the same size
		// with another checksum, copied on the draw thread and written
		// again every 10 s (up to 4.4 MB on ANV). The driver's cache grows
		// when a pipeline is added; the same size is taken as the same
		// pipelines with their bytes in another order (not proven on the
		// driver side). A cache of the size last loaded or offered gets no
		// copy and no write.
		if (data.size() == fOfferedSize)
			return;
		fOfferedSize = data.size();
		if (fWriter >= 0) {
			sk_sp<SkData> copy = SkData::MakeWithCopy(data.data(), data.size());
			if (copy == nullptr)
				return;
			{
				BAutolock _(fLock);
				fPending = std::move(copy);
			}
			release_sem_etc(fSem, 1, B_DO_NOT_RESCHEDULE);
			return;
		}
		_WriteNow(data);
	}

private:
	struct Header {
		char		magic[8];
		char		key[256];
		uint64		size;
		uint64		checksum;
	};

	static status_t _WriterThread(void* arg)
	{
		((PipelineStorage*)arg)->_WriterLoop();
		return B_OK;
	}

	void _WriterLoop()
	{
		while (true) {
			status_t status = acquire_sem(fSem);
			if (status == B_INTERRUPTED)
				continue;
			if (status != B_OK)
				break;
			sk_sp<SkData> work;
			bool quit = false;
			{
				BAutolock _(fLock);
				work = std::move(fPending);
				quit = fQuit;
			}
			if (work != nullptr)
				_WriteNow(*work);
			if (quit) {
				BAutolock _(fLock);
				if (fPending == nullptr)
					break;
			}
		}
	}

	void _WriteNow(const SkData& data)
	{
		uint64 checksum = _Checksum(data.data(), data.size());
		if (data.size() == fLastSize && checksum == fLastChecksum)
			return;
		Header header;
		memset(&header, 0, sizeof(header));
		memcpy(header.magic, kMagic, sizeof(header.magic));
		strlcpy(header.key, fKey, sizeof(header.key));
		header.size = data.size();
		header.checksum = checksum;
		// a new file, renamed over the old one: a crash leaves the old
		// file or the new one, never half of one
		char temporary[B_PATH_NAME_LENGTH + 8];
		snprintf(temporary, sizeof(temporary), "%s.new", fPath);
		int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd < 0)
			return;
		bool ok = write(fd, &header, sizeof(header)) == (ssize_t)sizeof(header)
			&& write(fd, data.data(), data.size()) == (ssize_t)data.size();
		close(fd);
		if (!ok || rename(temporary, fPath) != 0) {
			unlink(temporary);
			return;
		}
		fLastSize = data.size();
		fLastChecksum = checksum;
		syslog(LOG_INFO, "app_server: gpu draw pipeline cache stored %zu KB\n",
			data.size() / 1024);
	}

	static uint64 _Checksum(const void* data, size_t size)
	{
		// FNV-1a: finds a damaged file, not an attack (only uid 0 writes)
		const uint8* bytes = (const uint8*)data;
		uint64 hash = 0xcbf29ce484222325ull;
		for (size_t i = 0; i < size; i++) {
			hash ^= bytes[i];
			hash *= 0x100000001b3ull;
		}
		return hash;
	}

	static const size_t	kLargest = 64 * 1024 * 1024;
	static constexpr char kMagic[8] = {'R', '5', 'S', 'K', 'P', 'C', '1',
		'\0'};
			bool				fIsCpu;
			size_t				fLastSize;
			uint64				fLastChecksum;
			// P18: the size of the cache load() read or store() took last,
			// on the context's thread
			size_t				fOfferedSize;
			BLocker				fLock;
			sem_id				fSem;
			thread_id			fWriter;
			bool				fQuit;
			sk_sp<SkData>		fPending;
			char				fKey[256];
			char				fPath[B_PATH_NAME_LENGTH];
};


// libskia.a is built with -fno-rtti while app_server uses RTTI; emit the
// base class typeinfo here so PipelineExecutor links cleanly.
template class SkExecutorBase<std::function<void()>>;


/*!	Perf round 2: parallel Graphite pipeline compilation on Lavapipe.
	SkSL->SPIR-V and Lavapipe's SPIR-V->NIR->optimize stages run lock-free
	across worker threads instead of serialising on the draw thread.
*/
class PipelineExecutor : public SkExecutor {
public:
	PipelineExecutor(int32 threadCount)
		:
		fLock("skia pipeline executor"),
		fSem(create_sem(0, "skia pipeline work")),
		fQuit(false),
		fStarted(0)
	{
		for (int32 i = 0; i < kMaxWorkers; i++) {
			fBusySince[i] = 0;
			fDone[i] = 0;
			fWorker[i] = -1;
		}
		if (fSem < 0)
			return;
		if (threadCount > kMaxWorkers)
			threadCount = kMaxWorkers;
		for (int32 i = 0; i < threadCount; i++) {
			char name[32];
			snprintf(name, sizeof(name), "skia compile %" B_PRId32, i);
			thread_id tid = spawn_thread(_Worker, name, B_NORMAL_PRIORITY,
				this);
			if (tid >= 0) {
				fThreads.push_back(tid);
				resume_thread(tid);
			}
		}
	}

	~PipelineExecutor() override
	{
		{
			BAutolock _(fLock);
			fQuit = true;
		}
		if (fSem >= 0 && !fThreads.empty())
			release_sem_etc(fSem, (int32)fThreads.size(), 0);
		for (size_t i = 0; i < fThreads.size(); i++) {
			status_t result;
			wait_for_thread(fThreads[i], &result);
		}
		if (fSem >= 0)
			delete_sem(fSem);
	}

	bool Ready() const { return fSem >= 0 && !fThreads.empty(); }

	// GPU perf round 1, H5 (A13): the stack of a compile worker, in KiB
	// (0 when unknown), for the line that tells a deep compile from a
	// hang on the boot that turns the executor on
	int32 StackKiB() const
	{
		thread_info info;
		if (fThreads.empty() || get_thread_info(fThreads[0], &info) != B_OK)
			return 0;
		return (int32)(((addr_t)info.stack_end - (addr_t)info.stack_base)
			/ 1024);
	}
	int32 ThreadCount() const { return (int32)fThreads.size(); }

	/*!	X1 boot i7b (14 Dec 2026): every 10 s (SkiaGpu::TakeProfile()),
		one line per worker whose compile has run longer than 5 s, and the
		compiles done and still queued. Graphite's run thread waits for a
		compile it needs without a timeout (PipelineManager::
		potentiallyWaitOn()), so a compile that never ends stops every
		run; this names the thread and how long it has been at it.
	*/
	void Report()
	{
		bigtime_t now = system_time();
		int32 queued;
		{
			BAutolock _(fLock);
			queued = (int32)fQueue.size();
		}
		int64 done = 0;
		for (int32 i = 0; i < kMaxWorkers; i++) {
			done += atomic_get_and_set64(&fDone[i], 0);
			bigtime_t since = atomic_get64(&fBusySince[i]);
			if (since != 0 && now - since > kLongCompile) {
				syslog(LOG_INFO, "app_server: gpu draw compile thread %"
					B_PRId32 " (%" B_PRId32 ") busy %" B_PRId64 " ms\n", i,
					atomic_get(&fWorker[i]), (now - since) / 1000);
			}
		}
		if (done > 0 || queued > 0) {
			syslog(LOG_INFO, "app_server: gpu draw compiles %" B_PRId64
				" done, %" B_PRId32 " queued\n", done, queued);
		}
	}

	using SkExecutor::add;

	void add(std::function<void()> work) override
	{
		{
			BAutolock _(fLock);
			if (fQuit) {
				work();
				return;
			}
			fQueue.push_back(std::move(work));
		}
		release_sem_etc(fSem, 1, B_DO_NOT_RESCHEDULE);
	}

	void borrow() override
	{
		std::function<void()> work;
		{
			BAutolock _(fLock);
			if (fQueue.empty())
				return;
			work = std::move(fQueue.front());
			fQueue.pop_front();
		}
		if (work)
			work();
	}

private:
	static status_t _Worker(void* data)
	{
		((PipelineExecutor*)data)->_Run();
		return B_OK;
	}

	void _Run()
	{
		int32 index = atomic_add(&fStarted, 1);
		if (index < kMaxWorkers)
			atomic_set(&fWorker[index], find_thread(NULL));
		while (true) {
			status_t status = acquire_sem(fSem);
			if (status == B_INTERRUPTED)
				continue;
			if (status != B_OK)
				break;
			std::function<void()> work;
			{
				BAutolock _(fLock);
				if (!fQueue.empty()) {
					work = std::move(fQueue.front());
					fQueue.pop_front();
				} else if (fQuit) {
					break;
				}
			}
			if (work) {
				if (index < kMaxWorkers)
					atomic_set64(&fBusySince[index], system_time());
				work();
				if (index < kMaxWorkers) {
					atomic_set64(&fBusySince[index], 0);
					atomic_add64(&fDone[index], 1);
				}
			}
		}
	}

	static const int32		kMaxWorkers = 8;
	static const bigtime_t	kLongCompile = 5000000;

	BLocker								fLock;
	sem_id								fSem;
	bool								fQuit;
	std::deque<std::function<void()>>	fQueue;
	std::vector<thread_id>				fThreads;
	int32								fStarted;
	int64								fBusySince[kMaxWorkers];
	int64								fDone[kMaxWorkers];
	int32								fWorker[kMaxWorkers];
};


struct SkiaBackend {
	skgpu::VulkanExtensions			extensions;
	VkPhysicalDeviceFeatures2		features;
	skgpu::VulkanBackendContext		backend;
	// Perf round 2: outlives the Graphite context (ContextOptions::fExecutor)
	std::unique_ptr<PipelineExecutor> executor;
	// M13 step 2: outlives the context (ContextOptions)
	std::unique_ptr<PipelineStorage> pipelines;
};


struct WorkItem;
// review: items of a RunWork() whose submit failed; Graphite may still call
// read_done() for them until the context is destroyed
static std::vector<std::unique_ptr<WorkItem>> sLeftovers;


struct WorkItem {
	SkiaTarget*			target;
	std::unique_ptr<Recording> recording;
	sk_sp<SkSurface>	surface;
	BRegion				damage;
	clipping_rect		frame;
	// the target's origin at the snap, under its lock
	int32				left;
	int32				top;
	bigtime_t			firstDraw;
	void*				cookie;
	bool				read;
	bool				delivered;
	// 6 Dec 2026, under SkiaGpu::fTargetLock: Drawn() or DeliveryFailed()
	// of this item is going on without that lock
	bool				delivering = false;
	// 14 Dec 2026 (performance audit, P4), under SkiaGpu::fTargetLock: the
	// target's Snap() is going on without that lock and without fLock
	bool				snapping = false;
	// the target was snapped in this run (it had work)
	bool				snapped = false;
	// M13 step 2: a window's image, which stays on the GPU
	BReference<SkiaImage> image;
	// 7 Dec 2026 (audit 1.15): insert order; 0 an offscreen image, 1 one
	// that drew another's, 2 a window
	int32				order = 0;
};


static void
read_done(SkImage::ReadPixelsContext context,
	std::unique_ptr<const SkImage::AsyncReadResult> result)
{
	WorkItem* item = (WorkItem*)context;
	item->read = true;
	// M13 step 4: NULL when the target was removed during the run
	if (item->target == NULL || !result || result->count() < 1)
		return;
	item->target->Deliver(item->cookie, item->damage, item->frame,
		(const uint8*)result->data(0), (uint32)result->rowBytes(0));
	item->delivered = true;
}


SkiaGpu::SkiaGpu()
	:
	fLock("skia gpu"),
	fRunLock("skia run"),
	fTargetLock("skia targets"),
	fTargets(20),
	fInFlight(NULL),
	fWaitingUnlocked(false),
	fOnCpu(false),
	fColdStart(false),
	fWindowRunDone(0),
	fWarmUpDone(0),
	fContext(NULL),
	fBackend(NULL),
	fForceFail(false),
	fShutDown(false),
	fAbandoned(0),
	fRecorderBudget(RecorderOptions::kDefaultRecorderBudget),
	fRunThread(-1),
	fWake(NULL),
	fWakeCookie(NULL),
	fWakeRequested(0),
	fFailure(NULL),
	fComposeBlocked(0),
	fTicket(0),
	fDone(0),
	fWaiters(0),
	fWaitLock("skia waiters"),
	fStatsLock("skia stats"),
	fSampleCount(0),
	fQueueFamily(0),
	fRunFence(0),
	fRunInFlight(false),
	fTwoRuns(false),
	fRunSlot(0),
	fRunSubmitted(false),
	fPipelinesSynced(0)
{
	// GPU perf round 1, A9
	for (int i = 0; i < 2; i++) {
		fRunFences[i] = 0;
		fRunBusy[i] = false;
	}
}


SkiaGpu::~SkiaGpu()
{
	DestroyContext();
	// P21: the semaphores kept for later waits
	BAutolock _(fWaitLock);
	for (size_t i = 0; i < fSpareSems.size(); i++)
		delete_sem(fSpareSems[i]);
	fSpareSems.clear();
}


void
SkiaGpu::DestroyContext()
{
	if (atomic_get(&fAbandoned) != 0) {
		BAutolock _(fLock);
		// The context still points at the device. Leave both.
		fContext = NULL;
		fBackend = NULL;
		return;
	}
	Shutdown();
	BAutolock _(fLock);
	// M13 step 4: RunWork() may wait for its fence without the lock; the
	// fence and the context stay until it is back (the compositor stops
	// the draw thread first, so this does not wait in practice)
	while (fWaitingUnlocked) {
		fLock.Unlock();
		snooze(1000);
		fLock.Lock();
	}
	// M13 step 2: what the session compiled, for the next boot
	if (fContext != NULL)
		((GraphiteContext*)fContext)->syncPipelineData(kPipelineDataLargest);
	// 6 Dec 2026 (audit A1-7): the items of a failed run hold surfaces of
	// recorders and recordings of the context: they go first, then the
	// recorders whose deletion waited for a run, then the context
	sLeftovers.clear();
	_DeleteDeadRecorders();
	delete (GraphiteContext*)fContext;
	fContext = NULL;
	_DestroySemaphores();
	SkiaBackend* backend = (SkiaBackend*)fBackend;
	if (backend != NULL)
		backend->backend.fMemoryAllocator.reset();
	delete backend;
	fBackend = NULL;
}


/*static*/ const char*
SkiaGpu::Version()
{
	return R5_SKIA_VERSION;
}


/*static*/ void
SkiaGpu::SetDesktopShown()
{
	atomic_set(&sDesktopShown, 1);
}


/*static*/ bool
SkiaGpu::DesktopShown()
{
	return atomic_get(&sDesktopShown) != 0;
}


/*static*/ void
SkiaGpu::SetCreationFeedback(bool on)
{
	atomic_set(&sCreationFeedback, on ? 1 : 0);
}


/*static*/ SkiaGpu*
SkiaGpu::Create(const skia_vulkan_device& device, bool forceFail,
	int samples, const char** _reason)
{
	// a new device: its images are freed unless its own memory is kept
	atomic_add(&sImageGeneration, 1);
	SkiaGpu* gpu = new(std::nothrow) SkiaGpu;
	SkiaBackend* backend = new(std::nothrow) SkiaBackend;
	if (gpu == NULL || backend == NULL) {
		delete gpu;
		delete backend;
		*_reason = "no memory";
		return NULL;
	}
	gpu->fBackend = backend;
	gpu->fForceFail = forceFail;

	sGetInstanceProc = (PFN_vkGetInstanceProcAddr)device.getInstanceProc;
	VkInstance instance = (VkInstance)device.instance;
	sGetDeviceProc = (PFN_vkGetDeviceProcAddr)sGetInstanceProc(instance,
		"vkGetDeviceProcAddr");
	if (sGetDeviceProc == NULL) {
		delete gpu;
		*_reason = "no vkGetDeviceProcAddr";
		return NULL;
	}

	VkPhysicalDevice physical = (VkPhysicalDevice)device.physicalDevice;

	// M13 step 2: what app_server calls itself for the window images
	sDevice = (VkDevice)device.device;
	sQueue = (VkQueue)device.queue;
	gpu->fQueueFamily = device.queueFamily;
#define R5_DEVICE_PROC(variable, name) \
	variable = (PFN_##name)sGetDeviceProc(sDevice, #name)
	R5_DEVICE_PROC(sRawQueueSubmit, vkQueueSubmit);
	R5_DEVICE_PROC(sCreateImage, vkCreateImage);
	R5_DEVICE_PROC(sDestroyImage, vkDestroyImage);
	R5_DEVICE_PROC(sGetImageMemoryRequirements, vkGetImageMemoryRequirements);
	R5_DEVICE_PROC(sAllocateMemory, vkAllocateMemory);
	R5_DEVICE_PROC(sFreeMemory, vkFreeMemory);
	R5_DEVICE_PROC(sBindImageMemory, vkBindImageMemory);
	R5_DEVICE_PROC(sCreateImageView, vkCreateImageView);
	R5_DEVICE_PROC(sDestroyImageView, vkDestroyImageView);
	R5_DEVICE_PROC(sCreateSemaphore, vkCreateSemaphore);
	R5_DEVICE_PROC(sDestroySemaphore, vkDestroySemaphore);
	R5_DEVICE_PROC(sCreateFence, vkCreateFence);
	R5_DEVICE_PROC(sDestroyFence, vkDestroyFence);
	R5_DEVICE_PROC(sResetFences, vkResetFences);
	R5_DEVICE_PROC(sWaitForFences, vkWaitForFences);
#undef R5_DEVICE_PROC
	PFN_vkGetPhysicalDeviceMemoryProperties getMemory
		= (PFN_vkGetPhysicalDeviceMemoryProperties)sGetInstanceProc(instance,
			"vkGetPhysicalDeviceMemoryProperties");
	PFN_vkGetPhysicalDeviceProperties getProperties
		= (PFN_vkGetPhysicalDeviceProperties)sGetInstanceProc(instance,
			"vkGetPhysicalDeviceProperties");
	VkFence runFence = VK_NULL_HANDLE;
	VkFenceCreateInfo fenceInfo = {};
	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	if (sRawQueueSubmit == NULL || sCreateImage == NULL
		|| sDestroyImage == NULL || sGetImageMemoryRequirements == NULL
		|| sAllocateMemory == NULL || sFreeMemory == NULL
		|| sBindImageMemory == NULL || sCreateImageView == NULL
		|| sDestroyImageView == NULL || sCreateSemaphore == NULL
		|| sDestroySemaphore == NULL || sCreateFence == NULL
		|| sDestroyFence == NULL || sResetFences == NULL
		|| sWaitForFences == NULL || getMemory == NULL
		|| getProperties == NULL
		|| sCreateFence(sDevice, &fenceInfo, NULL, &runFence)
			!= VK_SUCCESS) {
		delete gpu;
		*_reason = "no vulkan image calls";
		return NULL;
	}
	gpu->fRunFence = (uint64)runFence;
	gpu->fRunFences[0] = (uint64)runFence;
	gpu->fRunFences[1] = 0;
	gpu->fRunBusy[0] = false;
	gpu->fRunBusy[1] = false;
	getMemory(physical, &sMemoryProperties);
	VkPhysicalDeviceProperties properties;
	getProperties(physical, &properties);
	sMaxImageDimension = properties.limits.maxImageDimension2D;

	backend->extensions.init(get_proc, instance, physical,
		device.instanceExtensionCount,
		(const char* const*)device.instanceExtensions,
		device.deviceExtensionCount,
		(const char* const*)device.deviceExtensions);
	// 6 Dec 2026 (audit 3.4): the features the compositor turned on with
	// skgpu::VulkanPreferredFeatures (part 2); none without them. Skia
	// reads every one as optional.
	memset(&backend->features, 0, sizeof(backend->features));
	backend->features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;

	skgpu::VulkanBackendContext& context = backend->backend;
	context.fInstance = instance;
	context.fPhysicalDevice = physical;
	context.fDevice = (VkDevice)device.device;
	context.fQueue = (VkQueue)device.queue;
	context.fGraphicsQueueIndex = device.queueFamily;
	context.fMaxAPIVersion = device.apiVersion;
	context.fVkExtensions = &backend->extensions;
	context.fDeviceFeatures2 = device.deviceFeatures2 != NULL
		? (const VkPhysicalDeviceFeatures2*)device.deviceFeatures2
		: &backend->features;
	context.fGetProc = get_proc;
	PipelineDump::SetDevice(properties, device.deviceExtensionCount,
		(const char* const*)device.deviceExtensions, context.fDeviceFeatures2);
	// every window records on its own thread (part 2)
	context.fMemoryAllocator = skgpu::VulkanMemoryAllocators::Make(context,
		static_cast<skgpu::ThreadSafe>(true));
	if (!context.fMemoryAllocator) {
		delete gpu;
		*_reason = "no memory allocator";
		return NULL;
	}

	ContextOptions options;
	// 5625U stick, boot 1: Skia's budgets are 256 MB for the context and
	// 256 MB for every recorder (one per window), more than the 256 MB of
	// VRAM of a Renoir with the default carve-out; the kernel refused the
	// next buffer and the drawing turned off ("insert failed"). The
	// budgets follow the smallest device-local heap the GPU reports: a
	// quarter for the context, a sixteenth for each window, never more
	// than Skia's own defaults (so Lavapipe, whose heap is system memory,
	// keeps them).
	size_t heap = smallest_local_heap(instance, physical);
	if (heap > 0) {
		options.fGpuBudgetInBytes = std::min(heap / 4,
			ContextOptions::kDefaultContextBudget);
		gpu->fRecorderBudget = std::min(heap / 16,
			RecorderOptions::kDefaultRecorderBudget);
	}
	syslog(LOG_INFO, "app_server: gpu draw budget heap %zu MB context %zu MB window "
		"%zu MB\n", heap >> 20, options.fGpuBudgetInBytes >> 20,
		gpu->fRecorderBudget >> 20);
	// M13 step 2: the pipeline cache on disk (getProperties from above)
	if (getProperties != NULL) {
		VkPhysicalDeviceProperties properties;
		getProperties(physical, &properties);
		// M13 step 4: Lavapipe is the CPU device (as the compositor's
		// device choice)
		gpu->fOnCpu = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
		// GPU perf round 1, A9: a second run fence on a GPU; Lavapipe
		// waits for every run (a long software run, below)
		VkFence secondFence = VK_NULL_HANDLE;
		if (sTwoRuns && !gpu->fOnCpu
			&& sCreateFence(sDevice, &fenceInfo, NULL, &secondFence)
				== VK_SUCCESS) {
			gpu->fRunFences[1] = (uint64)secondFence;
			gpu->fTwoRuns = true;
			syslog(LOG_INFO, "app_server: gpu draw two runs in flight "
				"(setting)\n");
		}
		backend->pipelines.reset(new(std::nothrow) PipelineStorage(
			properties));
		options.fPersistentPipelineStorage = backend->pipelines.get();
		// 6 Dec 2026 (audit 4.4, A4-9): Lavapipe's heap is system memory,
		// so it keeps Skia's defaults (256 MB for the context and for
		// every window). The settings set them for a measurement.
		if (gpu->fOnCpu && device.lavapipeContextBudget > 0)
			options.fGpuBudgetInBytes = device.lavapipeContextBudget;
		if (gpu->fOnCpu && device.lavapipeWindowBudget > 0)
			gpu->fRecorderBudget = device.lavapipeWindowBudget;
		if (gpu->fOnCpu && (device.lavapipeContextBudget > 0
				|| device.lavapipeWindowBudget > 0)) {
			syslog(LOG_INFO, "app_server: lavapipe budget (setting) context "
				"%zu MB window %zu MB\n", options.fGpuBudgetInBytes >> 20,
				gpu->fRecorderBudget >> 20);
		}
		// X1 boot i7 (14 Dec 2026): the first start of a GPU has no
		// pipeline cache, and every pipeline is compiled on the CPU. On ANV
		// that was 8 to 16 s per window and a warm-up of 29 s that timed
		// out, with three long stops of the screen. Such a cold start
		// warms up in parts after the first desktop frame
		// (skia_warm_up()); a start with the cache on disk is as before.
		// Review of #5547: not on AMD, which keeps its old warm-up timing
		// even when a Mesa update leaves its cache stale.
		gpu->fColdStart = !gpu->fOnCpu && !GPUNode::IsAmd()
			&& backend->pipelines != nullptr && backend->pipelines->Cold();
		// X1 boot i7b (14 Dec 2026): with the executor on ANV no run
		// finished after the first 10 s, the warm-up never ended, one core
		// stayed at 100 % and the screen stayed blue. Graphite's run thread
		// waits for a compile on a worker without a timeout, so one compile
		// that does not end stops the desktop. Boot i7, without the
		// executor, reached the desktop. On a GPU the executor is opt-in
		// ("gpu_draw_parallel_compile true" in the render node driver's
		// settings) until a boot shows it safe; Lavapipe keeps it.
		bool parallel = gpu->fOnCpu;
		if (!gpu->fOnCpu && gpu->fColdStart) {
			void* settings = load_driver_settings(GPUNode::Driver());
			if (settings != NULL) {
				parallel = get_driver_boolean_parameter(settings,
					"gpu_draw_parallel_compile", false, true);
				unload_driver_settings(settings);
			}
			if (!parallel) {
				syslog(LOG_INFO, "app_server: gpu draw pipeline cache cold: "
					"compiles on the draw thread\n");
			}
		}
		if (parallel) {
			// Perf round 2. The ordered recordings of that round are set
			// for every device below (P9).
			// Compile Skia pipelines in parallel across CPU cores so
			//    SkSL->SPIR-V and Lavapipe SPIR-V->NIR->optimize do not
			//    serialise on the draw thread.
			system_info sysInfo;
			int32 cpus = get_system_info(&sysInfo) == B_OK
				? (int32)sysInfo.cpu_count : 2;
			int32 workers = std::min((int32)4, std::max((int32)2, cpus / 2));
			backend->executor.reset(new(std::nothrow) PipelineExecutor(workers));
			if (backend->executor && backend->executor->Ready()) {
				options.fExecutor = backend->executor.get();
				if (gpu->fOnCpu) {
					syslog(LOG_INFO, "app_server: lavapipe pipeline executor "
						"%" B_PRId32 " threads (ordered recordings)\n",
						backend->executor->ThreadCount());
				} else {
					syslog(LOG_INFO, "app_server: gpu draw pipeline cache "
						"cold: executor %" B_PRId32 " threads\n",
						backend->executor->ThreadCount());
					// GPU perf round 1, H5
					syslog(LOG_INFO, "app_server: pipeline executor stack KiB "
						"%" B_PRId32 "\n", backend->executor->StackKiB());
				}
			}
		}
	}

	// Q3: curved shapes on the GPU with 4x MSAA, no CPU path atlas
	// M13 step 3: gpu_lavapipe_msaa 1 on Lavapipe: no MSAA, Skia's own
	// coverage for paths (4x MSAA is four times the software
	// rasterisation there)
	options.fInternalMultisampleCount = samples == 1 ? SampleCount::k1
		: SampleCount::k4;
	options.fMinimumPathSizeForMSAA = 0;
	// 14 Dec 2026 (performance audit, P9): RunWork() inserts each
	// Recorder's Recordings in the order they were snapped on every device,
	// not only on Lavapipe (perf round 2): one run at a time (fRunLock), at
	// most one Recording per Recorder in a run, and a failed insert is never
	// tried again. Graphite then skips the cache flushes it does at the
	// start of a Recording that may come out of order.
	options.fRequireOrderedRecordings = true;
	std::unique_ptr<GraphiteContext> graphite = ContextFactory::MakeVulkan(context,
		options);
	if (!graphite) {
		delete gpu;
		*_reason = "no graphite context";
		return NULL;
	}
	gpu->fContext = graphite.release();
	return gpu;
}


static SkiaGpu* sCurrent = NULL;
static int64 sProfile[SkiaGpu::kProfileCount];
// X1 boot 54: the same counts, never reset. TakeProfile() clears sProfile
// every 10 s, and the warm-up's difference of two reads across such a
// clear was negative ("snap -11768 ms").
static int64 sProfileTotal[SkiaGpu::kProfileCount];


/*static*/ void
SkiaGpu::SetDebug(bool debug)
{
	sDebugProfile = debug;
	PipelineDump::SetEnabled(debug);
}


/*static*/ void
SkiaGpu::SetTwoRuns(bool twoRuns)
{
	sTwoRuns = twoRuns;
}


/*static*/ bool
SkiaGpu::Debug()
{
	return sDebugProfile;
}


/*static*/ void
SkiaGpu::Profile(int which, int64 value)
{
	if (which >= 0 && which < kProfileCount) {
		atomic_add64(&sProfile[which], value);
		atomic_add64(&sProfileTotal[which], value);
	}
}


void
SkiaGpu::TakeProfile(int64 values[kProfileCount])
{
	for (int i = 0; i < kProfileCount; i++)
		values[i] = atomic_get_and_set64(&sProfile[i], 0);
	// X1 boot i7b: what the compile threads do, every 10 s
	SkiaBackend* backend = (SkiaBackend*)fBackend;
	if (backend != NULL && backend->executor)
		backend->executor->Report();
}


/*static*/ void
SkiaGpu::PeekProfile(int64 values[kProfileCount])
{
	for (int i = 0; i < kProfileCount; i++)
		values[i] = atomic_get64(&sProfileTotal[i]);
}


/*static*/ SkiaGpu*
SkiaGpu::Current()
{
	return sCurrent;
}


static BLocker sCurrentLock("skia current");
static int32 sCurrentUsers = 0;


/*static*/ void
SkiaGpu::SetCurrent(SkiaGpu* gpu)
{
	BAutolock _(sCurrentLock);
	if (sCurrent == gpu)
		return;
	// 6 Dec 2026 (audit 1.15): the old one may be deleted after this
	while (sCurrentUsers > 0) {
		sCurrentLock.Unlock();
		snooze(1000);
		sCurrentLock.Lock();
	}
	sCurrent = gpu;
}


/*static*/ SkiaGpu*
SkiaGpu::AcquireCurrent()
{
	BAutolock _(sCurrentLock);
	if (sCurrent != NULL)
		sCurrentUsers++;
	return sCurrent;
}


/*static*/ void
SkiaGpu::ReleaseCurrent()
{
	BAutolock _(sCurrentLock);
	if (sCurrentUsers > 0)
		sCurrentUsers--;
}


void
SkiaGpu::SetWaker(void (*wake)(void*), void* cookie)
{
	fWake = wake;
	fWakeCookie = cookie;
}


// M13 step 2: device-local memory first (VRAM on RADV), any other type the
// image allows when that fails (the R5 DRM library itself moves a full
// VRAM to GTT, #4305; Lavapipe has only host memory).
static VkDeviceMemory
allocate_image_memory(const VkMemoryRequirements& requirements)
{
	for (int pass = 0; pass < 2; pass++) {
		for (uint32 i = 0; i < sMemoryProperties.memoryTypeCount; i++) {
			if ((requirements.memoryTypeBits & (1u << i)) == 0)
				continue;
			bool local = (sMemoryProperties.memoryTypes[i].propertyFlags
				& VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
			if (pass == 0 && !local)
				continue;
			VkMemoryAllocateInfo info = {};
			info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			info.allocationSize = requirements.size;
			info.memoryTypeIndex = i;
			VkDeviceMemory memory;
			if (sAllocateMemory(sDevice, &info, NULL, &memory) == VK_SUCCESS)
				return memory;
		}
	}
	return VK_NULL_HANDLE;
}


SkiaImage*
SkiaGpu::NewImage(int32 width, int32 height)
{
	return NewImage(width, height, width, height);
}


SkiaImage*
SkiaGpu::NewImage(int32 width, int32 height, int32 allocatedWidth,
	int32 allocatedHeight)
{
	if (fShutDown || width <= 0 || height <= 0 || allocatedWidth < width
		|| allocatedHeight < height)
		return NULL;
	// 6 Dec 2026 (audit A3-1, A4-12): a size from a program over the
	// device's limit is invalid usage of vkCreateImage(); refused here
	if (sMaxImageDimension > 0
		&& ((uint32)allocatedWidth > sMaxImageDimension
			|| (uint32)allocatedHeight > sMaxImageDimension))
		return NULL;
	const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
		| VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT
		| VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
	VkImageCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = VK_FORMAT_B8G8R8A8_UNORM;
	// M13 step 4: the VkImage may be larger than the window
	info.extent.width = (uint32)allocatedWidth;
	info.extent.height = (uint32)allocatedHeight;
	info.extent.depth = 1;
	info.mipLevels = 1;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VkImage image;
	if (sCreateImage(sDevice, &info, NULL, &image) != VK_SUCCESS)
		return NULL;
	VkMemoryRequirements requirements;
	sGetImageMemoryRequirements(sDevice, image, &requirements);
	VkDeviceMemory memory = allocate_image_memory(requirements);
	if (memory == VK_NULL_HANDLE
		|| sBindImageMemory(sDevice, image, memory, 0) != VK_SUCCESS) {
		if (memory != VK_NULL_HANDLE)
			sFreeMemory(sDevice, memory, NULL);
		sDestroyImage(sDevice, image, NULL);
		return NULL;
	}
	VkImageViewCreateInfo viewInfo = {};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = info.format;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.layerCount = 1;
	VkImageView view;
	if (sCreateImageView(sDevice, &viewInfo, NULL, &view) != VK_SUCCESS) {
		sFreeMemory(sDevice, memory, NULL);
		sDestroyImage(sDevice, image, NULL);
		return NULL;
	}

	skgpu::graphite::VulkanTextureInfo textureInfo(VK_SAMPLE_COUNT_1_BIT,
		skgpu::Mipmapped::kNo, 0, info.format, info.tiling, usage,
		info.sharingMode, VK_IMAGE_ASPECT_COLOR_BIT,
		skgpu::VulkanYcbcrConversionInfo());
	skgpu::VulkanAlloc alloc;
	alloc.fMemory = memory;
	alloc.fSize = requirements.size;
	BackendTexture* texture = new(std::nothrow) BackendTexture(
		skgpu::graphite::BackendTextures::MakeVulkan(
			SkISize::Make(allocatedWidth, allocatedHeight), textureInfo,
			VK_IMAGE_LAYOUT_UNDEFINED, fQueueFamily, image, alloc));
	SkiaImage* result = new(std::nothrow) SkiaImage;
	if (texture == NULL || result == NULL || !texture->isValid()) {
		delete texture;
		delete result;
		sDestroyImageView(sDevice, view, NULL);
		sFreeMemory(sDevice, memory, NULL);
		sDestroyImage(sDevice, image, NULL);
		return NULL;
	}
	result->fImage = (uint64)image;
	result->fView = (uint64)view;
	result->fMemory = (uint64)memory;
	result->fWidth = width;
	result->fHeight = height;
	result->fAllocatedWidth = allocatedWidth;
	result->fAllocatedHeight = allocatedHeight;
	result->fTexture = texture;
	return result;
}


/*!	M13 step 4: a resize within the VkImage of \a backing makes no Vulkan
	object (5625U stick 3: a new VkImage and its memory per size took a
	run from 47 us to 3.3 ms while a window was resized). The new image is
	another SkiaImage, so whoever still holds the old one (a window buffer
	until the next Drawn(), a compose frame until its fence) keeps the old
	size; both show the same VkImage, from pixel (0, 0).
*/
SkiaImage*
SkiaGpu::ShareImage(SkiaImage* backing, int32 width, int32 height)
{
	if (backing == NULL || fShutDown || width <= 0 || height <= 0)
		return NULL;
	SkiaImage* owner = backing->fBacking != NULL ? backing->fBacking
		: backing;
	if (width > owner->fAllocatedWidth || height > owner->fAllocatedHeight
		|| owner->fGeneration != atomic_get(&sImageGeneration))
		return NULL;
	SkiaImage* result = new(std::nothrow) SkiaImage;
	if (result == NULL)
		return NULL;
	owner->AcquireReference();
	result->fBacking = owner;
	result->fImage = owner->fImage;
	result->fView = owner->fView;
	result->fMemory = owner->fMemory;
	result->fTexture = owner->fTexture;
	result->fGeneration = owner->fGeneration;
	result->fWidth = width;
	result->fHeight = height;
	result->fAllocatedWidth = owner->fAllocatedWidth;
	result->fAllocatedHeight = owner->fAllocatedHeight;
	return result;
}


//!	Queue lock held: a semaphore for one run to signal.
uint64
SkiaGpu::_Signal()
{
	if (!fFreeSemaphores.empty()) {
		uint64 semaphore = fFreeSemaphores.back();
		fFreeSemaphores.pop_back();
		return semaphore;
	}
	VkSemaphoreCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	VkSemaphore semaphore;
	if (sCreateSemaphore(sDevice, &info, NULL, &semaphore) != VK_SUCCESS)
		return 0;
	return (uint64)semaphore;
}


void
SkiaGpu::TakeSignals(std::vector<uint64>& signals)
{
	BAutolock _(sQueueLock);
	signals.swap(fSignalled);
	fSignalled.clear();
}


void
SkiaGpu::ReturnSignals(const std::vector<uint64>& signals)
{
	BAutolock _(sQueueLock);
	for (size_t i = 0; i < signals.size(); i++)
		fFreeSemaphores.push_back(signals[i]);
}


//!	The device is idle or gone with the context: every semaphore goes.
void
SkiaGpu::_DestroySemaphores()
{
	BAutolock _(sQueueLock);
	if (sDestroySemaphore != NULL) {
		for (size_t i = 0; i < fFreeSemaphores.size(); i++)
			sDestroySemaphore(sDevice, (VkSemaphore)fFreeSemaphores[i], NULL);
		for (size_t i = 0; i < fSignalled.size(); i++)
			sDestroySemaphore(sDevice, (VkSemaphore)fSignalled[i], NULL);
	}
	fFreeSemaphores.clear();
	fSignalled.clear();
	// GPU perf round 1, A9: the device is idle or gone
	for (int i = 0; i < 2; i++) {
		if (sDestroySemaphore != NULL) {
			for (size_t j = 0; j < fRetiredSemaphores[i].size(); j++) {
				sDestroySemaphore(sDevice,
					(VkSemaphore)fRetiredSemaphores[i][j], NULL);
			}
		}
		fRetiredSemaphores[i].clear();
		fRunBusy[i] = false;
	}
	// fRunFence is one of the two (the newest run's)
	for (int i = 0; i < 2; i++) {
		if (fRunFences[i] != 0 && sDestroyFence != NULL)
			sDestroyFence(sDevice, (VkFence)fRunFences[i], NULL);
		fRunFences[i] = 0;
	}
	fRunFence = 0;
}


void*
SkiaGpu::NewRecorder()
{
	BAutolock _(fLock);
	if (fShutDown || fContext == NULL)
		return NULL;
	RecorderOptions options;
	options.fGpuBudgetInBytes = fRecorderBudget;
	std::unique_ptr<Recorder> recorder
		= ((GraphiteContext*)fContext)->makeRecorder(options);
	return recorder.release();
}


void
SkiaGpu::DeleteRecorder(void* recorder)
{
	if (recorder == NULL || atomic_get(&fAbandoned) != 0)
		return;
	// 6 Dec 2026 (audit A1-5, A4-6): a closing window (~Window holds the
	// compositor's entry lock) no longer waits for the run that holds
	// fLock; a run's items may still hold surfaces of this recorder
	{
		BAutolock _(fTargetLock);
		fDeadRecorders.push_back(recorder);
	}
	Wake();
}


/*!	6 Dec 2026 (audit 1.12, A3-2): a run's fence. A quick poll, then in
	1 s slices without fLock when the caller holds it once, so NewRecorder(),
	AddTarget(), RemoveTarget() and Abandon() do not wait for the GPU.
	B_OK when it signalled, B_ERROR for a lost or abandoned device, and
	B_TIMED_OUT after kRunFenceLimit (kCpuRunFenceLimit on Lavapipe): a GPU
	that stops without reporting a lost device no longer keeps the draw
	thread, and every Finish() waiter, waiting for good.
*/
status_t
SkiaGpu::_WaitRunFence(uint64 _fence)
{
	VkFence fence = (VkFence)_fence;
	VkResult result = sWaitForFences(sDevice, 1, &fence, VK_TRUE, 0);
	if (result == VK_TIMEOUT) {
		bigtime_t limit = system_time()
			+ (fOnCpu ? kCpuRunFenceLimit : kRunFenceLimit);
		bool unlock = fLock.CountLocks() == 1;
		if (unlock) {
			fWaitingUnlocked = true;
			fLock.Unlock();
		}
		do {
			if (atomic_get(&fAbandoned) != 0)
				result = VK_ERROR_DEVICE_LOST;
			else if (system_time() >= limit)
				break;
			else {
				result = sWaitForFences(sDevice, 1, &fence, VK_TRUE,
					1000000000ull);
			}
		} while (result == VK_TIMEOUT);
		if (unlock) {
			fLock.Lock();
			fWaitingUnlocked = false;
		}
		if (result == VK_TIMEOUT) {
			syslog(LOG_ERR, "app_server: skia run fence over %" B_PRId64
				" s\n", (fOnCpu ? kCpuRunFenceLimit : kRunFenceLimit)
					/ 1000000);
			return B_TIMED_OUT;
		}
	}
	if (atomic_get(&fAbandoned) != 0 || result != VK_SUCCESS)
		return B_ERROR;
	return B_OK;
}


void
SkiaGpu::_DeleteDeadRecorders()
{
	std::vector<void*> dead;
	{
		BAutolock _(fTargetLock);
		// a run in flight still holds surfaces of these recorders
		if (fInFlight != NULL || !sLeftovers.empty())
			return;
		dead.swap(fDeadRecorders);
	}
	for (size_t i = 0; i < dead.size(); i++)
		delete (Recorder*)dead[i];
}


void
SkiaGpu::AddTarget(SkiaTarget* target)
{
	BAutolock _(fTargetLock);
	fTargets.AddItem(target);
}


void
SkiaGpu::RemoveTarget(SkiaTarget* target)
{
	BAutolock _(fTargetLock);
	fTargets.RemoveItem(target);
	// M13 step 4: the run does not touch this target afterwards (it is
	// deleted after this call). 6 Dec 2026: the run lets go of the item's
	// surface itself; its recorder is only deleted after the run
	// (DeleteRecorder()). A delivery to this target that is going on
	// right now is waited for.
	while (fInFlight != NULL) {
		std::vector<std::unique_ptr<WorkItem>>& items
			= *(std::vector<std::unique_ptr<WorkItem>>*)fInFlight;
		bool busy = false;
		for (size_t i = 0; i < items.size(); i++) {
			// NULL: moved to sLeftovers or let go after a lost device
			WorkItem* item = items[i].get();
			if (item == NULL || item->target != target)
				continue;
			// P4: a snap of this target is going on as well
			if (item->delivering || item->snapping)
				busy = true;
			else
				item->target = NULL;
		}
		if (!busy)
			break;
		fTargetLock.Unlock();
		snooze(500);
		fTargetLock.Lock();
	}
}


void
SkiaGpu::Wake()
{
	if (fWake != NULL && atomic_get_and_set(&fWakeRequested, 1) == 0)
		fWake(fWakeCookie);
}


bool
SkiaGpu::_RunFenceBroken()
{
	if (fRunFence == 0 || !fRunSubmitted || sWaitForFences == NULL)
		return false;
	VkFence fence = (VkFence)fRunFence;
	VkResult result = sWaitForFences(sDevice, 1, &fence, VK_TRUE, 0);
	return result != VK_SUCCESS && result != VK_TIMEOUT;
}


bool
SkiaGpu::RunWork(const char** _reason)
{
	// 4 Dec 2026: a drawing call on the thread that runs the work (none
	// today) must never wait for a run (SkiaDrawingEngine::Draw)
	// 6 Dec 2026 (audit 3.6): one run at a time, also when compose
	// threads run the work (no draw thread): fInFlight names the items of
	// one run, and fRunThread the thread that runs it
	BAutolock runLock(fRunLock);
	fRunThread = find_thread(NULL);
	BAutolock _(fLock);
	// a target that records from now on wakes the thread again
	atomic_set(&fWakeRequested, 0);
	// 6 Dec 2026: a ticket of this run's own. A Finish() that asked
	// before this point has a ticket at most this one, one that asks
	// later has a higher one, and SkiaTarget::SnapTicket() names this run.
	int64 ticket = atomic_add64(&fTicket, 1) + 1;
	GraphiteContext* context = (GraphiteContext*)fContext;
	if (fShutDown || context == NULL) {
		atomic_set64(&fDone, ticket);
		_ReleaseWaiters();
		return true;
	}

	// review 5: a window whose image could not be made stops the GPU
	// drawing of the whole desktop (decisions 1 and 8)
	if (fFailure != NULL) {
		*_reason = fFailure;
		atomic_set64(&fDone, ticket);
		_ReleaseWaiters();
		return false;
	}

	// M13 step 2: one run on the GPU at a time. Without this wait the
	// draw thread sent two to three times as many, smaller runs as the GPU
	// could do (QEMU, Lavapipe: 143-177 runs per 10 s against 60 with
	// SyncToCpu), and the composes waited behind them (frame 205 ms
	// against 138 ms). Waiting here, before the snap, lets the windows'
	// drawing gather into the next run while the GPU works, as before;
	// the compose itself never waits on the CPU.
	// GPU perf round 1, A9: with two runs, the run of this slot is the
	// one two before; the one just before stays on the GPU
	uint32 runSlot = fTwoRuns ? fRunSlot : 0;
	// A9: this run overlaps only when the run before it (the other
	// slot) is still on the GPU
	if (fTwoRuns && fRunBusy[runSlot ^ 1] && fRunFences[runSlot ^ 1] != 0) {
		VkFence other = (VkFence)fRunFences[runSlot ^ 1];
		if (sWaitForFences(sDevice, 1, &other, VK_TRUE, 0) == VK_TIMEOUT)
			Profile(kCountRunsOverlapped);
	}
	if (fTwoRuns ? fRunBusy[runSlot] : fRunInFlight) {
		bigtime_t waitStart = system_time();
		status_t waited = _WaitRunFence(fRunFences[runSlot]);
		fRunInFlight = false;
		fRunBusy[runSlot] = false;
		if (waited == B_OK && !fRetiredSemaphores[runSlot].empty()) {
			BAutolock queueLock(sQueueLock);
			for (size_t i = 0; i < fRetiredSemaphores[runSlot].size(); i++) {
				sDestroySemaphore(sDevice,
					(VkSemaphore)fRetiredSemaphores[runSlot][i], NULL);
			}
			fRetiredSemaphores[runSlot].clear();
		}
		Profile(kTimeDeliver, system_time() - waitStart);
		if (waited != B_OK) {
			*_reason = waited == B_TIMED_OUT ? "fence timeout" : "device lost";
			if (waited == B_TIMED_OUT) {
				// audit 1.12, A3-2: the GPU may still use all of it
				KeepImageMemory();
				Abandon();
			}
			atomic_set64(&fDone, ticket);
			_ReleaseWaiters();
			return false;
		}
	}
	// Stick 72: after a GPU reset that another client caused (the hang
	// test), the fence waits of this device fail with an error RADV does
	// not turn into VK_ERROR_DEVICE_LOST, and Graphite aborts when it polls
	// its own fences below. Ask the run fence first; anything but signalled
	// or not yet means the device is gone, and the desktop leaves RADV the
	// way a failed submit does (#4471).
	if (_RunFenceBroken()) {
		*_reason = "device lost";
		atomic_set64(&fDone, ticket);
		_ReleaseWaiters();
		return false;
	}
	// finished work calls Graphite's release procs (the window images it
	// let go of) here
	context->checkAsyncWorkCompletion();
	// 6 Dec 2026: the recorders of closed windows, now that no run holds
	// their surfaces
	_DeleteDeadRecorders();

	bigtime_t profileStart = system_time();
	// a Finish() waits for everything drawn so far: no window is held
	bool holds = atomic_get(&fWaiters) == 0;
	std::vector<std::unique_ptr<WorkItem>> items;
	// 6 Dec 2026 (audit A4-6): the items are in fInFlight from the snap to
	// the end of the run, under fTargetLock, for RemoveTarget()
	struct InFlight {
		BLocker& lock;
		void*& inFlight;
		~InFlight()
		{
			BAutolock _(lock);
			inFlight = NULL;
		}
	} inFlight = { fTargetLock, fInFlight };
	// 14 Dec 2026 (performance audit, P4): a snap compiles the pipelines a
	// window's drawing needs for the first time, 100 ms on RADV and seconds
	// on ANV. It held fLock and fTargetLock, so no window could open
	// (NewRecorder()), close or move to another device (RemoveTarget())
	// meanwhile. The targets are taken under fTargetLock as items first;
	// each is snapped with only its own lock held, flagged "snapping", which
	// RemoveTarget() waits for as it does for a delivery. fLock is let go
	// the way the delivery and the fence wait let it go (fWaitingUnlocked).
	// A window that snaps still waits for its own compile.
	fTargetLock.Lock();
	int32 targetCount = fTargets.CountItems();
	for (int32 i = 0; i < targetCount; i++) {
		std::unique_ptr<WorkItem> item(new(std::nothrow) WorkItem);
		if (!item)
			continue;
		item->target = fTargets.ItemAt(i);
		item->firstDraw = 0;
		item->cookie = NULL;
		item->read = false;
		item->delivered = false;
		items.push_back(std::move(item));
	}
	fInFlight = &items;
	fTargetLock.Unlock();
	bool unlockSnap = !items.empty() && fLock.CountLocks() == 1;
	if (unlockSnap) {
		fWaitingUnlocked = true;
		fLock.Unlock();
	}
	// 7 Dec 2026 (audit 1.15): a window may draw an offscreen window's
	// image (skia_offscreen_lock_source()). The windows are snapped first,
	// the others after them, so what a window drew from one is in that
	// one's recording of this run or of an earlier one; below, those are
	// inserted before the recordings that read them.
	for (int32 pass = 0; pass < 2; pass++) {
		for (size_t i = 0; i < items.size(); i++) {
			WorkItem* item = items[i].get();
			SkiaTarget* target;
			{
				BAutolock _(fTargetLock);
				target = item->target;
				if (target == NULL || item->snapped)
					continue;
				item->snapping = true;
			}
			if (target->Lock()) {
				if (target->UsesSharedImage() == (pass == 0)
					&& target->HasWork() && target->HasSurface()
					&& !(holds && target->Held(profileStart))) {
					bool reads = target->TakeReadsTargets();
					item->order = target->UsesSharedImage() ? 2 : reads ? 1 : 0;
					item->recording = target->Snap(item->damage,
						&item->firstDraw);
					target->SetSnapTicket(ticket);
					item->left = target->Left();
					item->top = target->Top();
					item->surface = sk_ref_sp(target->Surface());
					BRegion surface(BRect(target->Left(), target->Top(),
						target->Left() + target->Width() - 1,
						target->Top() + target->Height() - 1));
					item->damage.IntersectWith(&surface);
					item->frame = item->damage.FrameInt();
					item->image.SetTo(target->SharedImage());
					item->cookie = target->PrepareDelivery();
					item->snapped = true;
				}
				target->Unlock();
			}
			BAutolock _(fTargetLock);
			item->snapping = false;
		}
	}
	if (unlockSnap) {
		fLock.Lock();
		fWaitingUnlocked = false;
	}
	fTargetLock.Lock();
	// the targets without work, and those removed before their snap; a
	// snapped item of a target removed since keeps going, and its surface
	// is let go below, as after a removal during the fence wait
	for (size_t i = items.size(); i-- > 0;) {
		if (!items[i]->snapped)
			items.erase(items.begin() + i);
	}
	std::stable_sort(items.begin(), items.end(),
		[](const std::unique_ptr<WorkItem>& a,
			const std::unique_ptr<WorkItem>& b) {
			return a->order < b->order;
		});
	fTargetLock.Unlock();
	// a Shutdown() or an Abandon() while the snaps went on
	if (atomic_get(&fAbandoned) != 0) {
		// the recorders and their surfaces stay (as below)
		{
			// #5633, 15: RemoveTarget() reads the items under this lock
			BAutolock _(fTargetLock);
			for (size_t i = 0; i < items.size(); i++)
				(void)items[i].release();
			items.clear();
		}
		atomic_set64(&fDone, ticket);
		_ReleaseWaiters();
		return false;
	}
	if (fShutDown) {
		// Shutdown() dropped the targets' devices; the items go with the
		// context (DestroyContext())
		BAutolock _(fTargetLock);
		for (size_t i = 0; i < items.size(); i++)
			sLeftovers.push_back(std::move(items[i]));
		items.clear();
		atomic_set64(&fDone, ticket);
		_ReleaseWaiters();
		return true;
	}

	bigtime_t profileSnapped = system_time();
	if (!items.empty()) {
		Profile(kCountRuns);
		Profile(kCountTargets, (int64)items.size());
		Profile(kTimeSnap, profileSnapped - profileStart);
	}
	bool ok = true;
	if (!items.empty() && fForceFail) {
		// gpu_draw_fail: the first submit with work counts as failed
		fForceFail = false;
		*_reason = "forced failure";
		ok = false;
	}
	// #5633, 25: with two runs the other slot's run may still be on the GPU.
	// Without new work nothing below waits for it, but a Finish() was told
	// that everything drawn so far is done.
	if (fTwoRuns && items.empty() && fRunBusy[runSlot ^ 1]
		&& atomic_get(&fWaiters) > 0) {
		uint32 other = runSlot ^ 1;
		status_t waited = _WaitRunFence(fRunFences[other]);
		fRunInFlight = false;
		fRunBusy[other] = false;
		if (waited == B_OK) {
			BAutolock queueLock(sQueueLock);
			for (size_t i = 0; i < fRetiredSemaphores[other].size(); i++) {
				sDestroySemaphore(sDevice,
					(VkSemaphore)fRetiredSemaphores[other][i], NULL);
			}
			fRetiredSemaphores[other].clear();
		} else {
			*_reason = waited == B_TIMED_OUT ? "fence timeout" : "device lost";
			ok = false;
			if (waited == B_TIMED_OUT) {
				// audit 1.12, A3-2: the GPU may still use all of it
				KeepImageMemory();
				Abandon();
			}
		}
	}
	for (size_t i = 0; ok && i < items.size(); i++) {
		if (!items[i]->recording)
			continue;
		InsertRecordingInfo info;
		info.fRecording = items[i]->recording.get();
		// No second insert of the same recording after a failure: Skia's
		// QueueManager keeps the commands it already added (review,
		// 16 Nov 2026), so they would run twice. A full VRAM no longer
		// fails here since the R5 DRM library falls back to GTT (#4305).
		if (context->insertRecording(info) != InsertStatus::kSuccess) {
			*_reason = "insert failed";
			ok = false;
		}
	}
	bigtime_t profileInserted = system_time();
	if (!items.empty())
		Profile(kTimeInsert, profileInserted - profileSnapped);
	// M13 step 2: a window's image ends every run ready for the compose's
	// sampler; Graphite takes it from there for its next drawing
	bool shared = false;
	bool readBack = false;
	for (size_t i = 0; ok && i < items.size(); i++) {
		WorkItem* item = items[i].get();
		if (item->image.IsSet()) {
			shared = true;
			if (!context->setMutableState(
					*(BackendTexture*)item->image->Texture(),
					skgpu::MutableTextureStates::MakeVulkan(
						VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
						fQueueFamily))) {
				*_reason = "image layout";
				ok = false;
			}
			continue;
		}
		if (item->damage.CountRects() == 0)
			continue;
		readBack = true;
		SkIRect rect = SkIRect::MakeLTRB(
			item->frame.left - item->left,
			item->frame.top - item->top,
			item->frame.right + 1 - item->left,
			item->frame.bottom + 1 - item->top);
		SkImageInfo info = SkImageInfo::Make(rect.width(), rect.height(),
			kBGRA_8888_SkColorType, kPremul_SkAlphaType, nullptr);
		context->asyncRescaleAndReadPixels(item->surface.get(), info, rect,
			SkImage::RescaleGamma::kSrc, SkImage::RescaleMode::kNearest,
			read_done, item);
	}
	if (ok && !items.empty()) {
		// M13 step 2: no CPU wait (SyncToCpu::kNo). Right after Graphite's
		// submit, under the same queue lock, an empty batch signals the
		// semaphore the compose waits on: its signal covers everything
		// submitted before it, and no compose submit lands in between.
		// Only a read-back waits, for a fence of that same batch.
		SubmitInfo submit;
		submit.fSync = SyncToCpu::kNo;
		bigtime_t submitStart = system_time();
		// the fence: the next run waits for it, a read-back right now
		// (A9: with two runs, this slot's)
		VkFence fence = (VkFence)fRunFences[runSlot];
		bool submitted;
		const char* failure = NULL;
		{
			BAutolock queueLock(sQueueLock);
			submitted = context->submit(submit);
			if (!submitted)
				failure = "submit failed: graphite";
			if (submitted) {
				// 5625U stick, 17 Nov 2026: only the newest run's semaphore
				// waits for a compose.
				// - A pass without a compose used to wait for them in an
				//   empty batch; RADV turns an empty submit with waits into
				//   sync files (radv_amdgpu_cs_submit_zero), which the R5
				//   DRM library has not, and the device was lost.
				// - Then up to 8 waited in one compose, and with RADV's own
				//   waits the kernel refused the CS (at most 8 waits, the
				//   R5 GPU interface's kMaxList: B_BAD_VALUE).
				// A run before this one is done on the GPU (each run waits
				// for its fence below), so its semaphore is signalled and
				// no submit waits for it: it is destroyed here, under the
				// queue lock that TakeSignals() takes too.
				// GPU perf round 1, A9: with two runs the run before may
				// still be on the GPU; its semaphore goes once its fence
				// passed (the other slot's wait above)
				if (fTwoRuns) {
					std::vector<uint64>& retired
						= fRetiredSemaphores[runSlot ^ 1];
					retired.insert(retired.end(), fSignalled.begin(),
						fSignalled.end());
				} else {
					for (size_t i = 0; i < fSignalled.size(); i++) {
						sDestroySemaphore(sDevice,
							(VkSemaphore)fSignalled[i], NULL);
					}
				}
				fSignalled.clear();
				bool signal = shared;
				VkSemaphore semaphore = signal
					? (VkSemaphore)_Signal() : VK_NULL_HANDLE;
				VkSubmitInfo batch = {};
				batch.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
				batch.signalSemaphoreCount = semaphore != VK_NULL_HANDLE
					? 1 : 0;
				batch.pSignalSemaphores = &semaphore;
				if (fence != VK_NULL_HANDLE)
					sResetFences(sDevice, 1, &fence);
				VkResult batchResult = VK_SUCCESS;
				if (signal && semaphore == VK_NULL_HANDLE)
					failure = "submit failed: no semaphore";
				else if ((batchResult = sRawQueueSubmit(sQueue, 1, &batch,
						fence)) != VK_SUCCESS)
					failure = "submit failed: signal batch";
				if (failure != NULL) {
					// 5625U stick, 17 Nov 2026: say which and why
					syslog(LOG_INFO, "app_server: gpu draw %s, result %d, "
						"semaphores %zu free %zu signalled\n", failure,
						(int)batchResult, fFreeSemaphores.size(),
						fSignalled.size());
					if (semaphore != VK_NULL_HANDLE)
						sDestroySemaphore(sDevice, semaphore, NULL);
					submitted = false;
				} else {
					fRunInFlight = true;
					fRunSubmitted = true;
					// A9: this slot's run is on the GPU; the next run uses
					// the other slot
					fRunBusy[runSlot] = true;
					fRunFence = (uint64)fence;
					if (fTwoRuns)
						fRunSlot = runSlot ^ 1;
					if (semaphore != VK_NULL_HANDLE)
						fSignalled.push_back((uint64)semaphore);
				}
			}
		}
		if (!submitted) {
			*_reason = failure != NULL ? failure : "submit failed";
			ok = false;
		} else {
			bigtime_t submitTime = system_time();
			Profile(kTimeSubmit, submitTime - submitStart);
			// On a hardware GPU (!fOnCpu) with no CPU read-back and no
			// Finish() waiter, keep this run in flight (fRunInFlight stays
			// true) and deliver window damage immediately: the compositor
			// synchronizes on the GPU semaphore, and the next RunWork() waits
			// for fRunFence before snapping. On Lavapipe (fOnCpu), wait here
			// so a long software run does not trigger the compositor's 15 s
			// compose fence timeout.
			bool waitNow = fOnCpu || readBack || atomic_get(&fWaiters) > 0;
			if (waitNow) {
				status_t waited = _WaitRunFence((uint64)fence);
				if (waited != B_OK) {
					*_reason = waited == B_TIMED_OUT
						? "fence timeout" : "device lost";
					ok = false;
					if (waited == B_TIMED_OUT) {
						// audit 1.12, A3-2: the GPU may still use all of
						// it; the items stay (the abandoned case below)
						KeepImageMemory();
						Abandon();
					}
				}
				fRunInFlight = false;
				// A9: when it is done, nothing of it is left on the GPU,
				// nor of the run before it (one queue, in order): both
				// slots' semaphores go
				if (waited == B_OK) {
					fRunBusy[runSlot] = false;
					if (fTwoRuns) {
						fRunBusy[runSlot ^ 1] = false;
						BAutolock queueLock(sQueueLock);
						for (uint32 s = 0; s < 2; s++) {
							for (size_t i = 0;
									i < fRetiredSemaphores[s].size(); i++) {
								sDestroySemaphore(sDevice,
									(VkSemaphore)fRetiredSemaphores[s][i],
									NULL);
							}
							fRetiredSemaphores[s].clear();
						}
					}
				}
			}
			if (atomic_get(&fAbandoned) != 0) {
				// The recorder and its surfaces stay. Destroying them
				// calls back into RADV.
				{
					// #5633, 15: as above
					BAutolock _(fTargetLock);
					for (size_t i = 0; i < items.size(); i++)
						(void)items[i].release();
					items.clear();
				}
				atomic_set64(&fDone, ticket);
				_ReleaseWaiters();
				return false;
			}
			bigtime_t fenceDone = system_time();
			if (sDebugProfile && waitNow)
				Profile(kTimeFenceWait, fenceDone - submitTime);
			if (ok && waitNow)
				context->checkAsyncWorkCompletion();
			bigtime_t deliverDone = system_time();
			if (sDebugProfile && waitNow)
				Profile(kTimeAsyncCheck, deliverDone - fenceDone);
			if (waitNow)
				Profile(kTimeDeliver, deliverDone - submitTime);
			// 6 Dec 2026 (audit A4-9)
			if (sDebugProfile) {
				Profile(kCountContextBytes,
					(int64)context->currentBudgetedBytes());
			}
		}
		if (context->isDeviceLost()) {
			*_reason = "device lost";
			ok = false;
		}
	}

	bigtime_t now = system_time();
	bool windowDrawn = false;
	// 6 Dec 2026 (audit A1-5, A4-6): the delivery takes each window's
	// parallel access and the compositor's damage lock; without fLock, so
	// a window that opens (NewRecorder()) does not wait for it, and under
	// fTargetLock only to read the item's target
	bool unlockDelivery = !items.empty() && fLock.CountLocks() == 1;
	if (unlockDelivery) {
		fWaitingUnlocked = true;
		fLock.Unlock();
	}
	for (size_t i = 0; i < items.size(); i++) {
		WorkItem* item = items[i].get();
		if (item->image.IsSet())
			windowDrawn = true;
		SkiaTarget* target;
		{
			BAutolock _(fTargetLock);
			target = item->target;
			if (target != NULL)
				item->delivering = true;
		}
		// M13 step 4: removed while the run waited for its fence (the
		// targets' cookies hold nothing that must be released); after a
		// Shutdown() during that wait no target gets a damage any more.
		// The surface goes now; its recorder is deleted after this run.
		if (target == NULL) {
			item->surface.reset();
			continue;
		}
		if (item->image.IsSet() && ok && !fShutDown) {
			// the semaphore is signalled first, then the damage goes out:
			// the compose that takes it waits for this run on the GPU
			target->Drawn(item->cookie, item->damage, item->image.Get());
			item->delivered = true;
		}
		if (!item->delivered)
			target->DeliveryFailed(item->cookie);
		else if (item->firstDraw > 0)
			AddDrawSample(now - item->firstDraw);
		// the surface belongs to the target's recorder: let it go under
		// the target's lock
		if (target->Lock()) {
			item->surface.reset();
			target->Unlock();
		}
		BAutolock _(fTargetLock);
		item->delivering = false;
	}
	if (unlockDelivery) {
		fLock.Lock();
		fWaitingUnlocked = false;
	}

	if (!ok) {
		// #5633, 15: as above
		BAutolock _(fTargetLock);
		for (size_t i = 0; i < items.size(); i++)
			sLeftovers.push_back(std::move(items[i]));
		items.clear();
	}

	// M13 step 2: new pipelines go to disk, at most every 10 s (Graphite
	// returns at once when there are none)
	if (ok && now - fPipelinesSynced > kPipelineSyncInterval) {
		fPipelinesSynced = now;
		context->syncPipelineData(kPipelineDataLargest);
	}

	// M13 step 4: the warm-up on Lavapipe starts after this
	if (windowDrawn)
		atomic_set(&fWindowRunDone, 1);
	// M13 step 4: a Shutdown() during the fence wait set every ticket done
	if (!fShutDown)
		atomic_set64(&fDone, ticket);
	_ReleaseWaiters();
	return ok;
}


size_t
SkiaGpu::PendingLimit() const
{
	static const size_t kMinimumPending = 64 * 1024 * 1024;
	return std::max(fRecorderBudget / 4, kMinimumPending);
}


int64
SkiaGpu::RunPixelBudget() const
{
	// about eight full windows of 1920 by 1080; a run of that much
	// drawing takes well under a second on Lavapipe at 4 CPUs
	static const int64 kRunPixels = 16 * 1024 * 1024;
	return kRunPixels;
}


status_t
SkiaGpu::Finish(bigtime_t timeout)
{
	if (fShutDown)
		return B_ERROR;
	// #5633, 25: counted before the ticket. A run that takes the ticket sees
	// the waiter then; otherwise it held windows back, or left its work on
	// the GPU, and still marked the ticket done.
	atomic_add(&fWaiters, 1);
	status_t status = WaitTicket(atomic_add64(&fTicket, 1) + 1, timeout);
	atomic_add(&fWaiters, -1);
	return status;
}


status_t
SkiaGpu::WaitTicket(int64 ticket, bigtime_t timeout)
{
	if (fShutDown)
		return B_ERROR;
	if (atomic_get64(&fDone) >= ticket)
		return B_OK;
	// 14 Dec 2026 (performance audit, P21): a semaphore of an earlier wait
	// when there is one, instead of create_sem() and delete_sem() for every
	// BWindow::Sync() or bitmap read. A count it kept from a run that
	// ended after its waiter left only makes one more check of fDone, as
	// the comment below says.
	sem_id sem = -1;
	fWaitLock.Lock();
	if (!fSpareSems.empty()) {
		sem = fSpareSems.back();
		fSpareSems.pop_back();
	}
	fWaitLock.Unlock();
	if (sem < 0)
		sem = create_sem(0, "skia wait");
	if (sem < 0)
		return sem;
	fWaitLock.Lock();
	fWaitSems.push_back(sem);
	fWaitLock.Unlock();
	atomic_add(&fWaiters, 1);
	Wake();
	bigtime_t deadline = system_time() + timeout;
	status_t status = B_OK;
	while (atomic_get64(&fDone) < ticket && !fShutDown) {
		// review 2: the compose thread waits for the window lock (a mode
		// change, the switch to the CPU mode); waiting here could hold
		// that up while the caller holds a window's lock
		if (atomic_get(&fComposeBlocked) != 0) {
			status = B_BUSY;
			break;
		}
		bigtime_t left = deadline - system_time();
		if (left <= 0) {
			status = B_TIMED_OUT;
			break;
		}
		// a release is for this waiter alone: an extra count from a run
		// that ended meanwhile only makes one more check of fDone
		acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT, left);
	}
	atomic_add(&fWaiters, -1);
	fWaitLock.Lock();
	for (size_t i = 0; i < fWaitSems.size(); i++) {
		if (fWaitSems[i] == sem) {
			fWaitSems.erase(fWaitSems.begin() + i);
			break;
		}
	}
	// P21: a few are kept; more waits at once than that are rare
	bool keep = fSpareSems.size() < 8;
	if (keep)
		fSpareSems.push_back(sem);
	fWaitLock.Unlock();
	if (!keep)
		delete_sem(sem);
	if (fShutDown)
		return B_ERROR;
	return status;
}


int64
SkiaGpu::AskTicket()
{
	int64 ticket = atomic_add64(&fTicket, 1) + 1;
	Wake();
	return ticket;
}


bool
SkiaGpu::TicketDone(int64 ticket)
{
	return fShutDown || atomic_get64(&fDone) >= ticket;
}


void
SkiaGpu::Abandon()
{
	BAutolock _(fLock);
	if (atomic_get(&fAbandoned) != 0)
		return;
	atomic_set(&fAbandoned, 1);
	// A run may be between its unlock and the fence. Its surfaces stay
	// with the leaked recorder; do not reset them from here.
	fWaitingUnlocked = false;
	BAutolock targetLock(fTargetLock);
	for (int32 i = 0; i < fTargets.CountItems(); i++) {
		SkiaTarget* target = fTargets.ItemAt(i);
		if (target->Lock()) {
			target->LeakGpu();
			target->Unlock();
		}
	}
	fShutDown = true;
	atomic_set64(&fDone, atomic_get64(&fTicket));
	atomic_set(&fWindowRunDone, 1);
	_ReleaseWaiters();
}


void
SkiaGpu::Shutdown()
{
	BAutolock _(fLock);
	if (atomic_get(&fAbandoned) != 0 || fShutDown)
		return;
	// M13 step 4: a run that waits for its fence without the lock holds
	// surfaces of the targets; they go before the recorders do. 6 Dec
	// 2026: not an item being delivered right now (the run resets it).
	BAutolock targetLock(fTargetLock);
	if (fInFlight != NULL) {
		std::vector<std::unique_ptr<WorkItem>>& items
			= *(std::vector<std::unique_ptr<WorkItem>>*)fInFlight;
		for (size_t i = 0; i < items.size(); i++) {
			if (items[i] == NULL)
				continue;
			SkiaTarget* target = items[i]->target;
			if (target != NULL && !items[i]->delivering
				&& !items[i]->snapping && target->Lock()) {
				items[i]->surface.reset();
				target->Unlock();
			}
		}
	}
	for (int32 i = 0; i < fTargets.CountItems(); i++) {
		SkiaTarget* target = fTargets.ItemAt(i);
		if (target->Lock()) {
			target->DropGpu();
			target->Unlock();
		}
	}
	// 6 Dec 2026: the recorders DropGpu() let go of, unless a run still
	// holds surfaces of them (then DestroyContext() does it)
	_DeleteDeadRecorders();
	fShutDown = true;
	atomic_set64(&fDone, atomic_get64(&fTicket));
	// M13 step 4: the warm-up waits for nothing any more
	atomic_set(&fWindowRunDone, 1);
	_ReleaseWaiters();
}


void
SkiaGpu::_ReleaseWaiters()
{
	BAutolock _(fWaitLock);
	for (size_t i = 0; i < fWaitSems.size(); i++)
		release_sem_etc(fWaitSems[i], 1, B_DO_NOT_RESCHEDULE);
}


void
SkiaGpu::ReportFailure(const char* reason)
{
	if (fFailure == NULL)
		fFailure = reason;
	Wake();
}


void
SkiaGpu::SetComposeBlocked(bool blocked)
{
	atomic_set(&fComposeBlocked, blocked ? 1 : 0);
	if (blocked)
		_ReleaseWaiters();
}


void
SkiaGpu::AddDrawSample(bigtime_t time)
{
	BAutolock _(fStatsLock);
	if (fSampleCount < (int32)(sizeof(fSamples) / sizeof(fSamples[0])))
		fSamples[fSampleCount++] = time;
	else
		fSamples[(fSampleCount++) % 256] = time;
}


bool
SkiaGpu::TakeDrawMedian(bigtime_t* _median, int32* _count)
{
	BAutolock _(fStatsLock);
	int32 count = min_c(fSampleCount, 256);
	*_count = fSampleCount;
	if (count == 0)
		return false;
	std::sort(fSamples, fSamples + count);
	*_median = fSamples[count / 2];
	fSampleCount = 0;
	return true;
}


/*!	GPU perf round 1, A11: a window whose origin moves (a resize from the
	left or the top) keeps its last VkImage as a spare and draws the next
	size into it, when nothing else reads it any more. Off by default: the
	spare is window memory the compositor does not count.
*/
/*static*/ bool
SkiaGpu::SpareImages()
{
	static int32 sSpareImages = -1;
	int32 value = atomic_get(&sSpareImages);
	if (value < 0) {
		value = GPUNode::NamedTrue("gpu_draw_spare_image") ? 1 : 0;
		if (atomic_test_and_set(&sSpareImages, value, -1) < 0 && value == 1)
			syslog(LOG_INFO, "app_server: gpu draw spare images (setting)\n");
	}
	return value == 1;
}
