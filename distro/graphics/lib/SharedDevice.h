/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Inside libr5graphics.so: the one device that the BGPUDevice objects of a
 * program stand for.
 */
#ifndef SHARED_DEVICE_H
#define SHARED_DEVICE_H


#include <GPUDevice.h>
#include <Locker.h>
#include <OS.h>

#ifndef VK_USE_PLATFORM_VIEW_RFIVE
#define VK_USE_PLATFORM_VIEW_RFIVE
#endif
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_r5.h>

#include <vector>


namespace BGraphicsKit {


// The calls of Vulkan that the kit makes. The ones of KHR_surface are missing
// (NULL) when nothing on this computer can show a picture.
#define R5_VULKAN_INSTANCE_CALLS(CALL) \
	CALL(CreateDevice) \
	CALL(DestroyInstance) \
	CALL(EnumerateDeviceExtensionProperties) \
	CALL(EnumeratePhysicalDevices) \
	CALL(GetDeviceProcAddr) \
	CALL(GetPhysicalDeviceFeatures2) \
	CALL(GetPhysicalDeviceFormatProperties) \
	CALL(GetPhysicalDeviceMemoryProperties) \
	CALL(GetPhysicalDeviceProperties) \
	CALL(GetPhysicalDeviceQueueFamilyProperties)

#define R5_VULKAN_SURFACE_CALLS(CALL) \
	CALL(CreateViewSurfaceRFIVE) \
	CALL(DestroySurfaceKHR) \
	CALL(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
	CALL(GetPhysicalDeviceSurfaceFormatsKHR) \
	CALL(GetPhysicalDeviceSurfacePresentModesKHR) \
	CALL(GetPhysicalDeviceSurfaceSupportKHR)

#define R5_VULKAN_DEVICE_CALLS(CALL) \
	CALL(AcquireNextImageKHR) \
	CALL(AllocateCommandBuffers) \
	CALL(AllocateDescriptorSets) \
	CALL(AllocateMemory) \
	CALL(BeginCommandBuffer) \
	CALL(BindBufferMemory) \
	CALL(BindImageMemory) \
	CALL(CmdBeginRendering) \
	CALL(CmdBindDescriptorSets) \
	CALL(CmdBindPipeline) \
	CALL(CmdCopyBufferToImage) \
	CALL(CmdDraw) \
	CALL(CmdEndRendering) \
	CALL(CmdPipelineBarrier2) \
	CALL(CmdPushConstants) \
	CALL(CmdSetScissor) \
	CALL(CmdSetViewport) \
	CALL(CreateBuffer) \
	CALL(CreateCommandPool) \
	CALL(CreateDescriptorPool) \
	CALL(CreateDescriptorSetLayout) \
	CALL(CreateFence) \
	CALL(CreateGraphicsPipelines) \
	CALL(CreateImage) \
	CALL(CreateImageView) \
	CALL(CreatePipelineLayout) \
	CALL(CreateSampler) \
	CALL(CreateSemaphore) \
	CALL(CreateShaderModule) \
	CALL(CreateSwapchainKHR) \
	CALL(DestroyBuffer) \
	CALL(DestroyCommandPool) \
	CALL(DestroyDescriptorPool) \
	CALL(DestroyDescriptorSetLayout) \
	CALL(DestroyDevice) \
	CALL(DestroyFence) \
	CALL(DestroyImage) \
	CALL(DestroyImageView) \
	CALL(DestroyPipeline) \
	CALL(DestroyPipelineLayout) \
	CALL(DestroySampler) \
	CALL(DestroySemaphore) \
	CALL(DestroyShaderModule) \
	CALL(DestroySwapchainKHR) \
	CALL(DeviceWaitIdle) \
	CALL(EndCommandBuffer) \
	CALL(FreeMemory) \
	CALL(GetBufferMemoryRequirements) \
	CALL(GetDeviceQueue) \
	CALL(GetImageMemoryRequirements) \
	CALL(GetSwapchainImagesKHR) \
	CALL(MapMemory) \
	CALL(QueuePresentKHR) \
	CALL(QueueSubmit2) \
	CALL(QueueWaitIdle) \
	CALL(ResetCommandBuffer) \
	CALL(ResetFences) \
	CALL(UpdateDescriptorSets) \
	CALL(WaitForFences)


enum {
	kQueueTypes		= B_GPU_QUEUE_VIDEO_DECODE + 1,
	kAnyQueue		= -1
};


class SharedDevice {
public:
	// The device of this program, or a new one when there is none that works.
	// The caller calls Put() when it is done with it.
	// With a type it has a queue for that, and it need not be the one of the
	// views.
	static	status_t			Get(SharedDevice** _device,
									int32 type = kAnyQueue);
			void				Put();

			bool				IsLost() const;
			void				SetLost();
			// The driver refuses to show pictures in a window. The next Get()
			// takes another one.
			void				SetCannotPresent();
			bool				IsForViews() const;

			// This semaphore is released when the device is lost.
			status_t			AddWatcher(sem_id sem);
			void				RemoveWatcher(sem_id sem);

			const gpu_queue*	Queue(gpu_queue_type type) const;
			BLocker*			QueueLock(gpu_queue_type type) const;
			bool				LockAllQueues();
			void				UnlockAllQueues();

			PFN_vkVoidFunction	GetProcAddress(const char* name) const;

#define DECLARE_CALL(name) PFN_vk##name name;
			R5_VULKAN_INSTANCE_CALLS(DECLARE_CALL)
			R5_VULKAN_SURFACE_CALLS(DECLARE_CALL)
			R5_VULKAN_DEVICE_CALLS(DECLARE_CALL)
#undef DECLARE_CALL

			VkInstance			fInstance;
			VkPhysicalDevice	fPhysicalDevice;
			VkDevice			fDevice;
			VkPhysicalDeviceProperties fProperties;
			VkPhysicalDeviceFeatures2 fFeatures;
			std::vector<const char*> fExtensions;
			std::vector<const char*> fInstanceExtensions;

private:
	struct queue_lock {
			VkQueue				queue;
			BLocker*			lock;
	};

								SharedDevice();
								~SharedDevice();

			status_t			_Init(int32 type, bool& _forViews);
			status_t			_MakeInstance();
			status_t			_MakeDevice(VkPhysicalDevice physicalDevice,
									int32 type);
			void				_DestroyDevice();
			void				_FindQueues(
									const std::vector<VkQueueFamilyProperties>&
										families, uint32* _found) const;
			void				_SetFeatures(uint32 apiVersion);
			bool				_HasExtension(const char* name) const;

			int32				fReferences;
			int32				fLost;
			gpu_queue			fQueues[kQueueTypes];
			std::vector<queue_lock> fQueueLocks;
									// one for each VkQueue
			std::vector<sem_id>	fWatchers;

			VkPhysicalDeviceVulkan11Features fFeatures11;
			VkPhysicalDeviceVulkan12Features fFeatures12;
			VkPhysicalDeviceVulkan13Features fFeatures13;
			VkPhysicalDeviceVulkan14Features fFeatures14;
			VkPhysicalDeviceShaderObjectFeaturesEXT fShaderObject;
			VkPhysicalDeviceVideoDecodeVP9FeaturesKHR fVideoVP9;
};


class BGPUDevice::Private {
public:
			SharedDevice*		device;
			status_t			status;
};


} // namespace BGraphicsKit


#endif	// SHARED_DEVICE_H
