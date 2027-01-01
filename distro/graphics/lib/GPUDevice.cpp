/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <GPUDevice.h>

#include "SharedDevice.h"

#include <string.h>

#include <new>


namespace BGraphicsKit {


typedef const char* const extension_name;


BGPUDevice::BGPUDevice()
	:
	fPrivate(new(std::nothrow) Private)
{
	if (fPrivate == NULL)
		return;
	fPrivate->device = NULL;
	fPrivate->status = SharedDevice::Get(&fPrivate->device);
}


BGPUDevice::BGPUDevice(gpu_queue_type type)
	:
	fPrivate(new(std::nothrow) Private)
{
	if (fPrivate == NULL)
		return;
	fPrivate->device = NULL;
	fPrivate->status = (uint32)type < kQueueTypes
		? SharedDevice::Get(&fPrivate->device, type) : B_BAD_VALUE;
}


BGPUDevice::~BGPUDevice()
{
	if (fPrivate != NULL && fPrivate->device != NULL)
		fPrivate->device->Put();
	delete fPrivate;
}


status_t
BGPUDevice::InitCheck() const
{
	if (fPrivate == NULL)
		return B_NO_MEMORY;
	if (fPrivate->device != NULL && fPrivate->device->IsLost())
		return B_GPU_DEVICE_LOST;
	return fPrivate->status;
}


const char*
BGPUDevice::Name() const
{
	return fPrivate->device->fProperties.deviceName;
}


bool
BGPUDevice::IsSoftware() const
{
	return fPrivate->device->fProperties.deviceType
		== VK_PHYSICAL_DEVICE_TYPE_CPU;
}


VkInstance
BGPUDevice::Instance() const
{
	return fPrivate->device->fInstance;
}


VkPhysicalDevice
BGPUDevice::PhysicalDevice() const
{
	return fPrivate->device->fPhysicalDevice;
}


VkDevice
BGPUDevice::Device() const
{
	return fPrivate->device->fDevice;
}


PFN_vkVoidFunction
BGPUDevice::GetProcAddress(const char* name) const
{
	return fPrivate->device->GetProcAddress(name);
}


const VkPhysicalDeviceFeatures2*
BGPUDevice::Features() const
{
	const VkPhysicalDeviceFeatures2* features = &fPrivate->device->fFeatures;
	return features;
}


bool
BGPUDevice::HasExtension(const char* name) const
{
	const std::vector<const char*>& extensions = fPrivate->device->fExtensions;
	for (size_t i = 0; i < extensions.size(); i++) {
		if (strcmp(extensions[i], name) == 0)
			return true;
	}
	return false;
}


extension_name*
BGPUDevice::Extensions(int32* _count) const
{
	*_count = fPrivate->device->fExtensions.size();
	return fPrivate->device->fExtensions.data();
}


extension_name*
BGPUDevice::InstanceExtensions(int32* _count) const
{
	*_count = fPrivate->device->fInstanceExtensions.size();
	return fPrivate->device->fInstanceExtensions.data();
}


const gpu_queue*
BGPUDevice::Queue(gpu_queue_type type) const
{
	return fPrivate->device->Queue(type);
}


bool
BGPUDevice::LockQueue(gpu_queue_type type)
{
	BLocker* lock = fPrivate->device->QueueLock(type);
	return lock != NULL && lock->Lock();
}


void
BGPUDevice::UnlockQueue(gpu_queue_type type)
{
	BLocker* lock = fPrivate->device->QueueLock(type);
	if (lock != NULL)
		lock->Unlock();
}


bool
BGPUDevice::LockAllQueues()
{
	return fPrivate->device->LockAllQueues();
}


void
BGPUDevice::UnlockAllQueues()
{
	fPrivate->device->UnlockAllQueues();
}


void
BGPUDevice::SetLost()
{
	fPrivate->device->SetLost();
}


bool
BGPUDevice::IsForViews() const
{
	return fPrivate->device->IsForViews();
}


} // namespace BGraphicsKit
