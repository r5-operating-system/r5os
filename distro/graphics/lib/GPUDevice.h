/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 Graphics Kit, libr5graphics.so (docs/design/GRAPHICS-KIT.md).
 * BGPUDevice is the program's shared Vulkan device, in the way BScreen is
 * the screen: an object on the stack that stands for something shared.
 */
#ifndef _GPU_DEVICE_H
#define _GPU_DEVICE_H


#include <Errors.h>
#include <SupportDefs.h>

#include <vulkan/vulkan_core.h>


namespace BGraphicsKit {


class BVulkanView;


enum {
	B_GPU_DEVICE_LOST			= B_DEVICE_ERROR_BASE + 0x800
		// the GPU was reset, or the driver gave up; make a new BGPUDevice
};

enum gpu_queue_type {
	B_GPU_QUEUE_GRAPHICS		= 0,
		// draws, computes and copies; every device has it
	B_GPU_QUEUE_COMPUTE			= 1,
	B_GPU_QUEUE_COPY			= 2,
	B_GPU_QUEUE_VIDEO_DECODE	= 3
};

// The kit makes this, and it only ever grows at the end. A program reads it
// through the pointer from Queue(). It does not make one or copy one by its
// size.
struct gpu_queue {
	VkQueue						queue;
	uint32						family;
	uint32						index;
	VkQueueFlags				flags;
};


/*!	All objects in a program that exist at the same time stand for the same
	VkDevice, as long as that device works. It is made for the first one and
	destroyed with the last one. Without a GPU it is Lavapipe. The kit turns on
	every feature of Vulkan that the driver has, except robustBufferAccess and
	the one for capture and replay, and the extensions in
	docs/design/GRAPHICS-KIT.md. That document also has the list of what is
	always there. It is at least Vulkan 1.3.

	After a lost device an object keeps the old VkDevice, so what was made on
	it can still be destroyed. A new object gets a new device.

	A GPU can be turned off for windows. The views then have Lavapipe, and so
	does an object that is made after them. A program that only needs a queue
	asks for it by its type, and gets the GPU all the same.
*/
class BGPUDevice {
public:
								BGPUDevice();
								// The same device when it has a queue for
								// this. Otherwise another one that has it,
								// also a GPU that does not show pictures in
								// a window. B_NOT_SUPPORTED without one.
	explicit					BGPUDevice(gpu_queue_type type);
								~BGPUDevice();

			// B_OK, B_GPU_DEVICE_LOST, or why there is no Vulkan. Only
			// with B_OK or B_GPU_DEVICE_LOST the calls below have an answer.
			status_t			InitCheck() const;

			const char*			Name() const;
			// The processor does the work (Lavapipe).
			bool				IsSoftware() const;

			VkInstance			Instance() const;
			VkPhysicalDevice	PhysicalDevice() const;
			VkDevice			Device() const;

			// Any call of Vulkan, for a program that does not link
			// libvulkan.so, as BGLView::GetGLProcAddress().
			PFN_vkVoidFunction	GetProcAddress(const char* name) const;

			// What the kit turned on. The chain in pNext belongs to the kit.
			const VkPhysicalDeviceFeatures2*
								Features() const;
			bool				HasExtension(const char* name) const;
			const char* const*	Extensions(int32* _count) const;
			const char* const*	InstanceExtensions(int32* _count) const;

			// NULL when the device has no queue for this. Two types can
			// have the same VkQueue. It exists as long as this object.
			const gpu_queue*	Queue(gpu_queue_type type) const;
			// Other threads use the queues too. Hold the lock around
			// vkQueueSubmit(), vkQueuePresentKHR() and vkQueueWaitIdle().
			// Returns false, and locks nothing, when the device has no
			// queue for this. Types with the same VkQueue have the same
			// lock. A thread may lock a queue again that it has already,
			// also as another type, and unlocks it as often. To have two
			// different queues at once, use LockAllQueues().
			bool				LockQueue(gpu_queue_type type);
			void				UnlockQueue(gpu_queue_type type);
			// All queues, for vkDeviceWaitIdle().
			bool				LockAllQueues();
			void				UnlockAllQueues();

			// The program saw VK_ERROR_DEVICE_LOST: tells the others.
			void				SetLost();

			// The views of this program render on this device, so they can
			// show an image of it as it is. When not, copy it to memory.
			bool				IsForViews() const;

private:
	friend class BVulkanView;

								BGPUDevice(const BGPUDevice& other);
			BGPUDevice&			operator=(const BGPUDevice& other);
				// not implemented

			class Private;
			Private*			fPrivate;
			uint32				_reserved[4];
};


} // namespace BGraphicsKit


#endif	// _GPU_DEVICE_H
