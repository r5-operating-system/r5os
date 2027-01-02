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


/*! NULL when InitCheck() says that there is no device. */
template<typename Private>
static inline SharedDevice*
device_of(const Private* data)
{
	return data != NULL ? data->device : NULL;
}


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
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? device->fProperties.deviceName : NULL;
}


bool
BGPUDevice::IsSoftware() const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL
		&& device->fProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
}


VkInstance
BGPUDevice::Instance() const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? device->fInstance : VK_NULL_HANDLE;
}


VkPhysicalDevice
BGPUDevice::PhysicalDevice() const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? device->fPhysicalDevice : VK_NULL_HANDLE;
}


VkDevice
BGPUDevice::Device() const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? device->fDevice : VK_NULL_HANDLE;
}


PFN_vkVoidFunction
BGPUDevice::GetProcAddress(const char* name) const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? device->GetProcAddress(name) : NULL;
}


const VkPhysicalDeviceFeatures2*
BGPUDevice::Features() const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? &device->fFeatures : NULL;
}


bool
BGPUDevice::HasExtension(const char* name) const
{
	SharedDevice* device = device_of(fPrivate);
	if (device == NULL)
		return false;
	const std::vector<const char*>& extensions = device->fExtensions;
	for (size_t i = 0; i < extensions.size(); i++) {
		if (strcmp(extensions[i], name) == 0)
			return true;
	}
	return false;
}


extension_name*
BGPUDevice::Extensions(int32* _count) const
{
	SharedDevice* device = device_of(fPrivate);
	*_count = device != NULL ? device->fExtensions.size() : 0;
	return device != NULL ? device->fExtensions.data() : NULL;
}


extension_name*
BGPUDevice::InstanceExtensions(int32* _count) const
{
	SharedDevice* device = device_of(fPrivate);
	*_count = device != NULL ? device->fInstanceExtensions.size() : 0;
	return device != NULL ? device->fInstanceExtensions.data() : NULL;
}


const gpu_queue*
BGPUDevice::Queue(gpu_queue_type type) const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL ? device->Queue(type) : NULL;
}


bool
BGPUDevice::LockQueue(gpu_queue_type type)
{
	SharedDevice* device = device_of(fPrivate);
	BLocker* lock = device != NULL ? device->QueueLock(type) : NULL;
	return lock != NULL && lock->Lock();
}


void
BGPUDevice::UnlockQueue(gpu_queue_type type)
{
	SharedDevice* device = device_of(fPrivate);
	BLocker* lock = device != NULL ? device->QueueLock(type) : NULL;
	if (lock != NULL)
		lock->Unlock();
}


bool
BGPUDevice::LockAllQueues()
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL && device->LockAllQueues();
}


void
BGPUDevice::UnlockAllQueues()
{
	SharedDevice* device = device_of(fPrivate);
	if (device != NULL)
		device->UnlockAllQueues();
}


void
BGPUDevice::SetLost()
{
	SharedDevice* device = device_of(fPrivate);
	if (device != NULL)
		device->SetLost();
}


bool
BGPUDevice::IsForViews() const
{
	SharedDevice* device = device_of(fPrivate);
	return device != NULL && device->IsForViews();
}


} // namespace BGraphicsKit
