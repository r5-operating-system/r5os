/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * How it works, and why closing a window cannot hang, is in
 * docs/design/GRAPHICS-KIT.md. The swapchain follows VulkanTeapot and
 * Doubles.
 */


#include <VulkanView.h>

#include "SharedDevice.h"

#include <Autolock.h>
#include <Message.h>
#include <Messenger.h>
#include <Window.h>

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <new>
#include <vector>


namespace BGraphicsKit {


static const uint32 kMsgMakeSurface = 'R5vs';
static const uint32 kMsgError = 'R5ve';

// How often a view that nobody sees looks whether that has changed. Only
// while a frame is asked for.
static const bigtime_t kLookInterval = 100000;

// A window that loses its surface this often in a row has none.
static const int32 kSurfaceLimit = 3;

// Results inside this file, next to B_GPU_DEVICE_LOST.
enum {
	kQuit			= B_GPU_DEVICE_LOST + 1,
	kSurfaceLost,
	kOtherDevice
};


struct swapchain {
	VkSwapchainKHR				chain;
	vulkan_swapchain			info;
	std::vector<VkImage>		images;
	std::vector<VkImageView>	views;
	std::vector<VkSemaphore>	drawn;
		// one for each image: a present may still wait for the one of an
		// earlier frame

	swapchain()
		:
		chain(VK_NULL_HANDLE),
		info()
	{
	}
};

struct frame_slot {
	VkCommandBuffer				commands;
	VkSemaphore					imageReady;
	VkFence						done;
	bool						submitted;
};


class BVulkanView::Private {
public:
								Private(BVulkanView* view, uint32 options);
								~Private();

			status_t			Start();
			void				Stop();
			void				Wake(bool look = false);
			void				Request(bigtime_t when);

			status_t			SetPresentMode(VkPresentModeKHR mode);

			void				MakeSurface();

			BVulkanView*		fView;
			uint32				fOptions;
			BLocker				fLock;
			sem_id				fWake;
			thread_id			fThread;

			// Under fLock.
			bool				fWoken;
			bool				fQuitting;
			bool				fLook;
									// see again whether the view is hidden
			bigtime_t			fRequest;
									// when the next frame is due
			status_t			fStatus;
			bool				fTransparent;
			VkPresentModeKHR	fPresentMode;
			std::vector<VkPresentModeKHR> fPresentModes;
			bool				fNewSwapchain;
			bool				fSurfaceWanted;
			status_t			fSurfaceStatus;

			// Of the drawing thread.
			BGPUDevice*			fDevice;
			std::vector<VkSemaphoreSubmitInfo> fWaits;
			std::vector<VkSemaphoreSubmitInfo> fSignals;
			bool				fRendering;
			void				(*fSubmitHook)(void* data, bool submitted);
			void*				fSubmitData;
			void				(*fHiddenHook)(void* data, uint32 slot);
			void*				fHiddenData;
			SharedDevice*		fShared;

private:
	static	status_t			_ThreadEntry(void* data);
			void				_Run();
			status_t			_Connect();
			status_t			_GetSurface();
			status_t			_MakeFrameSlots();
			status_t			_MakeSwapchain();
			void				_DestroySwapchain(swapchain* chain);
			void				_Disconnect(bool lost);
			status_t			_Wait();
			bool				_IsSeen();
			status_t			_DrawFrame();
			void				_WaitForGPU();
			bool				_IsQuitting();
			void				_SetStatus(status_t status);
			status_t			_Check(VkResult result);
			void				_Submitted(bool submitted);
			void				_Hidden();

			VkSurfaceKHR		fSurface;
			VkCommandPool		fCommandPool;
			frame_slot			fSlots[B_VULKAN_FRAMES_IN_FLIGHT];
			uint32				fSlot;
			swapchain*			fSwapchain;
			bool				fConnected;
			bool				fSeen;
			bigtime_t			fLooked;
			int32				fSurfacesLost;
};


BVulkanView::Private::Private(BVulkanView* view, uint32 options)
	:
	fView(view),
	fOptions(options),
	fLock("Vulkan view"),
	fWake(-1),
	fThread(-1),
	fWoken(false),
	fQuitting(false),
	fLook(false),
	fRequest(B_INFINITE_TIMEOUT),
	fStatus(B_NO_INIT),
	fTransparent(false),
	fPresentMode(VK_PRESENT_MODE_FIFO_KHR),
	fNewSwapchain(false),
	fSurfaceWanted(false),
	fSurfaceStatus(B_NO_INIT),
	fDevice(NULL),
	fRendering(false),
	fSubmitHook(NULL),
	fSubmitData(NULL),
	fHiddenHook(NULL),
	fHiddenData(NULL),
	fShared(NULL),
	fSurface(VK_NULL_HANDLE),
	fCommandPool(VK_NULL_HANDLE),
	fSlots(),
	fSlot(0),
	fSwapchain(NULL),
	fConnected(false),
	fSeen(true),
	fLooked(0),
	fSurfacesLost(0)
{
}


BVulkanView::Private::~Private()
{
}


// #pragma mark - called by any thread


/*!	In the window's thread, when the view comes into a window. */
status_t
BVulkanView::Private::Start()
{
	BAutolock _(fLock);
	fQuitting = false;
	fWoken = false;
	fStatus = B_NO_INIT;
	fSeen = true;
	fLooked = 0;
	fSurfacesLost = 0;
	fWake = create_sem(0, "Vulkan view wake");
	if (fWake < 0)
		return fStatus = fWake;
	fThread = spawn_thread(_ThreadEntry, "Vulkan view", B_DISPLAY_PRIORITY,
		this);
	if (fThread < 0)
		return fStatus = fThread;
	resume_thread(fThread);
	return B_OK;
}


/*!	In the window's thread, when the view leaves it. */
void
BVulkanView::Private::Stop()
{
	fLock.Lock();
	fQuitting = true;
	thread_id thread = fThread;
	fLock.Unlock();
	Wake();

	if (thread >= 0) {
		// the thread uses this object, so nothing goes before it has ended
		status_t result;
		while (wait_for_thread(thread, &result) == B_INTERRUPTED)
			;
	}

	BAutolock _(fLock);
	fThread = -1;
	if (fWake >= 0)
		delete_sem(fWake);
	fWake = -1;
	fStatus = B_NO_INIT;
}


void
BVulkanView::Private::Wake(bool look)
{
	BAutolock _(fLock);
	fLook |= look;
	if (fWoken || fWake < 0)
		return;
	fWoken = true;
	release_sem(fWake);
}


void
BVulkanView::Private::Request(bigtime_t when)
{
	BAutolock _(fLock);
	if (when >= fRequest)
		return;
	fRequest = when;
	Wake();
}


status_t
BVulkanView::Private::SetPresentMode(VkPresentModeKHR mode)
{
	BAutolock _(fLock);
	if (mode == fPresentMode)
		return B_OK;
	if (!fPresentModes.empty()) {
		if (std::find(fPresentModes.begin(), fPresentModes.end(), mode)
				== fPresentModes.end()) {
			return B_NOT_SUPPORTED;
		}
		fNewSwapchain = true;
	}
	fPresentMode = mode;
	return B_OK;
}


/*!	In the window's thread. The driver locks the window for as long as it
	takes when it makes its surface, and it makes it at the first question. The
	drawing thread cannot do that: the window may be waiting for it.
*/
void
BVulkanView::Private::MakeSurface()
{
	{
		BAutolock _(fLock);
		if (!fSurfaceWanted || fQuitting)
			return;
	}

	// The drawing thread waits, so what is not under the lock is ours.
	VkViewSurfaceCreateInfoRFIVE info = {};
	info.sType = VK_STRUCTURE_TYPE_VIEW_SURFACE_CREATE_INFO_RFIVE;
	info.view = fView;
	VkResult result = fShared->CreateViewSurfaceRFIVE(fShared->fInstance,
		&info, NULL, &fSurface);
	status_t status = B_ERROR;
	if (result == VK_SUCCESS) {
		VkBool32 supported = VK_FALSE;
		result = fShared->GetPhysicalDeviceSurfaceSupportKHR(
			fShared->fPhysicalDevice,
			fShared->Queue(B_GPU_QUEUE_GRAPHICS)->family, fSurface,
			&supported);
		status = result == VK_SUCCESS && supported ? B_OK
			: (status_t)kOtherDevice;
	} else
		fSurface = VK_NULL_HANDLE;

	BAutolock _(fLock);
	fSurfaceWanted = false;
	fSurfaceStatus = status;
	Wake();
}


// #pragma mark - the drawing thread


/*static*/ status_t
BVulkanView::Private::_ThreadEntry(void* data)
{
	((Private*)data)->_Run();
	return B_OK;
}


void
BVulkanView::Private::_Run()
{
	BMessenger messenger(fView);
	status_t status;
	do {
		status = _Connect();
		while (status == B_OK) {
			status = _Wait();
			if (status == B_OK)
				status = _DrawFrame();
		}
		// Also when a hook of the program said so: the others on this device
		// have to hear it, and the next one must be a new device.
		if (status == B_GPU_DEVICE_LOST && fShared != NULL)
			fShared->SetLost();
		_Disconnect(status == B_GPU_DEVICE_LOST);
		if (status == kSurfaceLost) {
			// Mostly the window that closes. This thread hears that soon.
			for (int i = 0; i < 50 && !_IsQuitting(); i++)
				snooze(10000);
		}
	} while (!_IsQuitting() && (status == B_GPU_DEVICE_LOST
		|| status == kOtherDevice || status == kSurfaceLost));

	if (_IsQuitting())
		return;

	_SetStatus(status);
	BMessage message(kMsgError);
	message.AddInt32("error", status);
	while (messenger.SendMessage(&message, (BHandler*)NULL, 100000)
			== B_TIMED_OUT && !_IsQuitting()) {
	}
}


status_t
BVulkanView::Private::_Connect()
{
	fDevice = new(std::nothrow) BGPUDevice;
	if (fDevice == NULL)
		return B_NO_MEMORY;
	status_t status = fDevice->InitCheck();
	if (status != B_OK)
		return status;
	fShared = fDevice->fPrivate->device;
	status = fShared->AddWatcher(fWake);
	if (status != B_OK)
		return status;
	if (fShared->CreateViewSurfaceRFIVE == NULL
		|| fShared->CreateSwapchainKHR == NULL) {
		return B_NOT_SUPPORTED;
	}

	status = _GetSurface();
	if (status == kOtherDevice)
		fShared->SetCannotPresent();
	if (status == B_OK)
		status = _MakeFrameSlots();
	if (status != B_OK)
		return status;

	uint32_t count = 0;
	VkResult result = fShared->GetPhysicalDeviceSurfacePresentModesKHR(
		fShared->fPhysicalDevice, fSurface, &count, NULL);
	std::vector<VkPresentModeKHR> modes(count);
	if (result == VK_SUCCESS) {
		result = fShared->GetPhysicalDeviceSurfacePresentModesKHR(
			fShared->fPhysicalDevice, fSurface, &count, modes.data());
	}
	status = _Check(result);
	if (status != B_OK)
		return status;
	{
		BAutolock _(fLock);
		fPresentModes = modes;
		if (std::find(modes.begin(), modes.end(), fPresentMode)
				== modes.end()) {
			// every surface has this one
			fPresentMode = VK_PRESENT_MODE_FIFO_KHR;
		}
		fStatus = B_OK;
	}

	fConnected = true;
	status = fView->DeviceConnected();
	if (status == B_OK)
		status = _MakeSwapchain();
	if (status == B_OK)
		Request(0);
	return status;
}


/*!	Asks the window's thread for a surface, and waits for it. */
status_t
BVulkanView::Private::_GetSurface()
{
	{
		BAutolock _(fLock);
		fSurfaceWanted = true;
	}
	BMessenger messenger(fView);
	BMessage message(kMsgMakeSurface);
	while (true) {
		// A window with a full queue may be waiting for this thread.
		status_t status = messenger.SendMessage(&message, (BHandler*)NULL,
			100000);
		if (_IsQuitting())
			return kQuit;
		if (status == B_OK)
			break;
		if (status != B_TIMED_OUT && status != B_WOULD_BLOCK)
			return status;
	}

	while (true) {
		acquire_sem(fWake);
		BAutolock _(fLock);
		fWoken = false;
		if (fQuitting)
			return kQuit;
		if (!fSurfaceWanted)
			return fSurfaceStatus;
	}
}


status_t
BVulkanView::Private::_MakeFrameSlots()
{
	SharedDevice& d = *fShared;
	VkCommandPoolCreateInfo pool = {};
	pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	pool.queueFamilyIndex = d.Queue(B_GPU_QUEUE_GRAPHICS)->family;
	VkResult result = d.CreateCommandPool(d.fDevice, &pool, NULL,
		&fCommandPool);
	for (int i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT && result == VK_SUCCESS;
			i++) {
		VkCommandBufferAllocateInfo allocate = {};
		allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocate.commandPool = fCommandPool;
		allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocate.commandBufferCount = 1;
		result = d.AllocateCommandBuffers(d.fDevice, &allocate,
			&fSlots[i].commands);
		VkSemaphoreCreateInfo semaphore = {};
		semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		if (result == VK_SUCCESS) {
			result = d.CreateSemaphore(d.fDevice, &semaphore, NULL,
				&fSlots[i].imageReady);
		}
		VkFenceCreateInfo fence = {};
		fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		if (result == VK_SUCCESS)
			result = d.CreateFence(d.fDevice, &fence, NULL, &fSlots[i].done);
	}
	fSlot = 0;
	return _Check(result);
}


/*!	Makes the images for the size that the view has now, and tells the
	program. The ones of before go away after that.
*/
status_t
BVulkanView::Private::_MakeSwapchain()
{
	SharedDevice& d = *fShared;
	VkSurfaceCapabilitiesKHR caps;
	status_t status = _Check(d.GetPhysicalDeviceSurfaceCapabilitiesKHR(
		d.fPhysicalDevice, fSurface, &caps));
	if (status != B_OK)
		return status;
	uint32_t count = 0;
	d.GetPhysicalDeviceSurfaceFormatsKHR(d.fPhysicalDevice, fSurface, &count,
		NULL);
	std::vector<VkSurfaceFormatKHR> formats(count);
	status = _Check(d.GetPhysicalDeviceSurfaceFormatsKHR(d.fPhysicalDevice,
		fSurface, &count, formats.data()));
	if (status != B_OK)
		return status;

	VkSwapchainCreateInfoKHR info = {};
	info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	info.surface = fSurface;
	info.imageFormat = (fOptions & B_VULKAN_SRGB) != 0
		? VK_FORMAT_B8G8R8A8_SRGB : VK_FORMAT_B8G8R8A8_UNORM;
	info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	bool found = false;
	for (uint32_t i = 0; i < count; i++) {
		found |= formats[i].format == info.imageFormat
			&& formats[i].colorSpace == info.imageColorSpace;
	}
	if (!found)
		return B_NOT_SUPPORTED;

	bool transparent = (fOptions & B_VULKAN_TRANSPARENT) != 0
		&& (caps.supportedCompositeAlpha
			& VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) != 0;
	{
		BAutolock _(fLock);
		info.presentMode = fPresentMode;
		fNewSwapchain = false;
		fTransparent = transparent;
	}
	// Two are enough when the screen sets the pace. Without that, one is on
	// the screen, one waits, and the program draws in the third.
	info.minImageCount = info.presentMode == VK_PRESENT_MODE_FIFO_KHR ? 2 : 3;
	info.minImageCount = std::max(info.minImageCount, caps.minImageCount);
	if (caps.maxImageCount > 0)
		info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
	info.imageExtent = caps.currentExtent;
	info.imageArrayLayers = 1;
	info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	info.compositeAlpha = transparent
		? VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR
		: VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	info.clipped = VK_TRUE;
	info.oldSwapchain = fSwapchain != NULL ? fSwapchain->chain
		: VK_NULL_HANDLE;

	_WaitForGPU();

	swapchain* made = new(std::nothrow) swapchain;
	if (made == NULL)
		return B_NO_MEMORY;
	VkResult result = d.CreateSwapchainKHR(d.fDevice, &info, NULL,
		&made->chain);
	if (result == VK_SUCCESS) {
		count = 0;
		result = d.GetSwapchainImagesKHR(d.fDevice, made->chain, &count, NULL);
	}
	if (result == VK_SUCCESS) {
		made->images.resize(count);
		result = d.GetSwapchainImagesKHR(d.fDevice, made->chain, &count,
			made->images.data());
	}
	for (uint32_t i = 0; i < count && result == VK_SUCCESS; i++) {
		VkImageViewCreateInfo viewInfo = {};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = made->images[i];
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = info.imageFormat;
		viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.layerCount = 1;
		VkImageView imageView;
		result = d.CreateImageView(d.fDevice, &viewInfo, NULL, &imageView);
		if (result != VK_SUCCESS)
			break;
		made->views.push_back(imageView);
		VkSemaphoreCreateInfo semaphoreInfo = {};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		VkSemaphore semaphore;
		result = d.CreateSemaphore(d.fDevice, &semaphoreInfo, NULL,
			&semaphore);
		if (result == VK_SUCCESS)
			made->drawn.push_back(semaphore);
	}
	status = _Check(result);
	if (status != B_OK) {
		_DestroySwapchain(made);
		return status;
	}

	made->info.format = info.imageFormat;
	made->info.extent = info.imageExtent;
	made->info.image_count = count;
	made->info.images = made->images.data();
	made->info.image_views = made->views.data();

	swapchain* old = fSwapchain;
	fSwapchain = made;
	status = fView->SwapchainChanged(made->info);
	_DestroySwapchain(old);
	return status;
}


void
BVulkanView::Private::_DestroySwapchain(swapchain* chain)
{
	if (chain == NULL)
		return;
	SharedDevice& d = *fShared;
	for (size_t i = 0; i < chain->views.size(); i++)
		d.DestroyImageView(d.fDevice, chain->views[i], NULL);
	for (size_t i = 0; i < chain->drawn.size(); i++)
		d.DestroySemaphore(d.fDevice, chain->drawn[i], NULL);
	if (chain->chain != VK_NULL_HANDLE)
		d.DestroySwapchainKHR(d.fDevice, chain->chain, NULL);
	delete chain;
}


/*!	Puts away everything that _Connect() made, also when it stopped half way. */
void
BVulkanView::Private::_Disconnect(bool lost)
{
	if (fShared != NULL) {
		SharedDevice& d = *fShared;
		if (fCommandPool != VK_NULL_HANDLE)
			_WaitForGPU();
		if (fConnected) {
			if (lost)
				fView->DeviceLost();
			fView->DeviceDisconnected();
			fConnected = false;
		}
		_DestroySwapchain(fSwapchain);
		fSwapchain = NULL;
		for (int i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT; i++) {
			if (fSlots[i].imageReady != VK_NULL_HANDLE)
				d.DestroySemaphore(d.fDevice, fSlots[i].imageReady, NULL);
			if (fSlots[i].done != VK_NULL_HANDLE)
				d.DestroyFence(d.fDevice, fSlots[i].done, NULL);
			fSlots[i] = frame_slot();
		}
		if (fCommandPool != VK_NULL_HANDLE)
			d.DestroyCommandPool(d.fDevice, fCommandPool, NULL);
		fCommandPool = VK_NULL_HANDLE;
		if (fSurface != VK_NULL_HANDLE)
			d.DestroySurfaceKHR(d.fInstance, fSurface, NULL);
		fSurface = VK_NULL_HANDLE;
		d.RemoveWatcher(fWake);
		fShared = NULL;
	}
	delete fDevice;
	fDevice = NULL;

	BAutolock _(fLock);
	fSurfaceWanted = false;
	fPresentModes.clear();
}


/*!	Waits until there is a frame to draw. */
status_t
BVulkanView::Private::_Wait()
{
	while (true) {
		bigtime_t next;
		bool look;
		{
			BAutolock _(fLock);
			if (fQuitting)
				return kQuit;
			next = fRequest;
			look = fLook;
			fLook = false;
		}
		if (fShared->IsLost())
			return B_GPU_DEVICE_LOST;

		if (look)
			fLooked = 0;
		if (next <= system_time()) {
			if (_IsSeen())
				return B_OK;
			_Hidden();
			next = system_time() + kLookInterval;
		}

		status_t status;
		do {
			status = acquire_sem_etc(fWake, 1, B_ABSOLUTE_TIMEOUT, next);
		} while (status == B_INTERRUPTED);
		if (status == B_OK) {
			BAutolock _(fLock);
			fWoken = false;
		}
	}
}


/*!	Nothing tells a view that its window was hidden or minimised, so the
	drawing thread looks now and then. When the window is busy, the last answer
	counts.
*/
bool
BVulkanView::Private::_IsSeen()
{
	bigtime_t now = system_time();
	if (fLooked != 0 && now - fLooked < kLookInterval)
		return fSeen;
	if (fView->LockLooperWithTimeout(5000) == B_OK) {
		BWindow* window = fView->Window();
		fSeen = window != NULL && !fView->IsHidden()
			&& !window->IsMinimized();
		fView->UnlockLooper();
	}
	fLooked = now;
	return fSeen;
}


status_t
BVulkanView::Private::_DrawFrame()
{
	SharedDevice& d = *fShared;
	frame_slot& slot = fSlots[fSlot];
	status_t status;
	if (slot.submitted) {
		status = _Check(d.WaitForFences(d.fDevice, 1, &slot.done, VK_TRUE,
			UINT64_MAX));
		if (status != B_OK)
			return status;
		slot.submitted = false;
	}

	fLock.Lock();
	bool newSwapchain = fNewSwapchain;
	fLock.Unlock();
	if (newSwapchain) {
		status = _MakeSwapchain();
		if (status != B_OK)
			return status;
	}

	// The program sees a view that leaves its window within this time.
	uint32_t index = 0;
	VkResult result = d.AcquireNextImageKHR(d.fDevice, fSwapchain->chain,
		100000000, slot.imageReady, VK_NULL_HANDLE, &index);
	if (result == VK_TIMEOUT || result == VK_NOT_READY)
		return B_OK;
	bool wrongSize = result == VK_SUBOPTIMAL_KHR;
	if (result == VK_ERROR_OUT_OF_DATE_KHR) {
		BAutolock _(fLock);
		fNewSwapchain = true;
		return B_OK;
	}
	if (!wrongSize) {
		status = _Check(result);
		if (status != B_OK)
			return status;
	}

	{
		// From here on a request is for the next frame.
		BAutolock _(fLock);
		fRequest = B_INFINITE_TIMEOUT;
	}

	d.ResetCommandBuffer(slot.commands, 0);
	VkCommandBufferBeginInfo begin = {};
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	status = _Check(d.BeginCommandBuffer(slot.commands, &begin));
	if (status != B_OK)
		return status;

	// The kit cannot know which stage uses the image first.
	fWaits.resize(1);
	fWaits[0] = {};
	fWaits[0].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
	fWaits[0].semaphore = slot.imageReady;
	fWaits[0].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	fSignals.resize(1);
	fSignals[0] = fWaits[0];
	fSignals[0].semaphore = fSwapchain->drawn[index];

	vulkan_frame frame = {};
	frame.commands = slot.commands;
	frame.image_index = index;
	frame.slot = fSlot;
	frame.time = system_time();
	frame.swapchain = &fSwapchain->info;
	fRendering = true;
	status = fView->Render(frame);
	fRendering = false;
	if (status == B_OK)
		status = _Check(d.EndCommandBuffer(slot.commands));
	if (status != B_OK) {
		_Submitted(false);
		return status;
	}

	VkCommandBufferSubmitInfo commands = {};
	commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
	commands.commandBuffer = slot.commands;
	VkSubmitInfo2 submit = {};
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
	submit.waitSemaphoreInfoCount = fWaits.size();
	submit.pWaitSemaphoreInfos = fWaits.data();
	submit.commandBufferInfoCount = 1;
	submit.pCommandBufferInfos = &commands;
	submit.signalSemaphoreInfoCount = fSignals.size();
	submit.pSignalSemaphoreInfos = fSignals.data();
	VkPresentInfoKHR present = {};
	present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present.waitSemaphoreCount = 1;
	present.pWaitSemaphores = &fSwapchain->drawn[index];
	present.swapchainCount = 1;
	present.pSwapchains = &fSwapchain->chain;
	present.pImageIndices = &index;

	const VkQueue queue = d.Queue(B_GPU_QUEUE_GRAPHICS)->queue;
	BLocker* lock = d.QueueLock(B_GPU_QUEUE_GRAPHICS);
	d.ResetFences(d.fDevice, 1, &slot.done);
	lock->Lock();
	result = d.QueueSubmit2(queue, 1, &submit, slot.done);
	_Submitted(result == VK_SUCCESS);
	if (result == VK_SUCCESS) {
		slot.submitted = true;
		result = d.QueuePresentKHR(queue, &present);
	}
	lock->Unlock();
	fSlot = (fSlot + 1) % B_VULKAN_FRAMES_IN_FLIGHT;

	if (wrongSize || result == VK_SUBOPTIMAL_KHR
		|| result == VK_ERROR_OUT_OF_DATE_KHR) {
		{
			BAutolock _(fLock);
			fNewSwapchain = true;
		}
		Request(0);
		return B_OK;
	}
	status = _Check(result);
	if (status == B_OK)
		fSurfacesLost = 0;
	return status;
}


void
BVulkanView::Private::_Submitted(bool submitted)
{
	if (fSubmitHook != NULL)
		fSubmitHook(fSubmitData, submitted);
	fSubmitHook = NULL;
}


/*!	There is a frame to draw, and nobody sees it. */
void
BVulkanView::Private::_Hidden()
{
	if (fHiddenHook == NULL)
		return;
	SharedDevice& d = *fShared;
	for (uint32 i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT; i++) {
		// A slot that is still busy has its turn at the next look.
		if (!fSlots[i].submitted || d.WaitForFences(d.fDevice, 1,
				&fSlots[i].done, VK_TRUE, 0) == VK_SUCCESS) {
			fHiddenHook(fHiddenData, i);
		}
	}
}


/*!	Waits until the GPU is done with the frames of this view. */
void
BVulkanView::Private::_WaitForGPU()
{
	SharedDevice& d = *fShared;
	for (int i = 0; i < B_VULKAN_FRAMES_IN_FLIGHT; i++) {
		if (!fSlots[i].submitted)
			continue;
		// A device that was lost gives an answer, but do not count on it.
		d.WaitForFences(d.fDevice, 1, &fSlots[i].done, VK_TRUE,
			d.IsLost() ? 1000000000 : UINT64_MAX);
		fSlots[i].submitted = false;
	}
	// The presents have no fence.
	BLocker* lock = d.QueueLock(B_GPU_QUEUE_GRAPHICS);
	lock->Lock();
	d.QueueWaitIdle(d.Queue(B_GPU_QUEUE_GRAPHICS)->queue);
	lock->Unlock();
}


bool
BVulkanView::Private::_IsQuitting()
{
	BAutolock _(fLock);
	return fQuitting;
}


void
BVulkanView::Private::_SetStatus(status_t status)
{
	BAutolock _(fLock);
	fStatus = status;
}


status_t
BVulkanView::Private::_Check(VkResult result)
{
	switch (result) {
		case VK_SUCCESS:
			return B_OK;
		case VK_ERROR_DEVICE_LOST:
			fShared->SetLost();
			return B_GPU_DEVICE_LOST;
		case VK_ERROR_SURFACE_LOST_KHR:
			return ++fSurfacesLost < kSurfaceLimit ? (status_t)kSurfaceLost
				: B_ERROR;
		case VK_ERROR_OUT_OF_HOST_MEMORY:
		case VK_ERROR_OUT_OF_DEVICE_MEMORY:
			return B_NO_MEMORY;
		default:
			return B_ERROR;
	}
}


// #pragma mark - BVulkanView


BVulkanView::BVulkanView(BRect frame, const char* name, uint32 resizingMode,
	uint32 flags, uint32 options)
	:
	BView(frame, name, resizingMode, flags | B_WILL_DRAW | B_FRAME_EVENTS),
	fPrivate(new Private(this, options))
{
}


BVulkanView::BVulkanView(const char* name, uint32 flags, uint32 options)
	:
	BView(name, flags | B_WILL_DRAW | B_FRAME_EVENTS),
	fPrivate(new Private(this, options))
{
}


BVulkanView::~BVulkanView()
{
	// The program's part of this object is gone already.
	if (fPrivate->fThread >= 0) {
		debugger("Trying to delete a BVulkanView that belongs to a window. "
			"Call RemoveSelf first.");
		fPrivate->Stop();
	}
	delete fPrivate;
}


status_t
BVulkanView::InitCheck() const
{
	BAutolock _(fPrivate->fLock);
	return fPrivate->fStatus;
}


void
BVulkanView::RequestFrame()
{
	fPrivate->Request(0);
}


void
BVulkanView::RequestFrameAt(bigtime_t when)
{
	fPrivate->Request(when);
}


status_t
BVulkanView::SetPresentMode(VkPresentModeKHR mode)
{
	return fPrivate->SetPresentMode(mode);
}


VkPresentModeKHR
BVulkanView::PresentMode() const
{
	BAutolock _(fPrivate->fLock);
	return fPrivate->fPresentMode;
}


bool
BVulkanView::IsTransparent() const
{
	BAutolock _(fPrivate->fLock);
	return fPrivate->fTransparent;
}


void
BVulkanView::AttachedToWindow()
{
	BView::AttachedToWindow();
	status_t status = fPrivate->Start();
	if (status != B_OK)
		ErrorCallback(status);
}


void
BVulkanView::DetachedFromWindow()
{
	fPrivate->Stop();
	BView::DetachedFromWindow();
}


void
BVulkanView::FrameResized(float newWidth, float newHeight)
{
	BView::FrameResized(newWidth, newHeight);
	{
		BAutolock _(fPrivate->fLock);
		fPrivate->fNewSwapchain = true;
	}
	RequestFrame();
}


void
BVulkanView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgMakeSurface:
			fPrivate->MakeSurface();
			break;
		case kMsgError:
		{
			int32 error;
			if (message->FindInt32("error", &error) == B_OK
				&& error == InitCheck()) {
				Invalidate();
				ErrorCallback(error);
			}
			break;
		}
		default:
			BView::MessageReceived(message);
	}
}


void
BVulkanView::Show()
{
	BView::Show();
	fPrivate->Wake(true);
}


void
BVulkanView::Hide()
{
	BView::Hide();
	fPrivate->Wake(true);
}


status_t
BVulkanView::Perform(perform_code code, void* data)
{
	return BView::Perform(code, data);
}


status_t
BVulkanView::DeviceConnected()
{
	return B_OK;
}


void
BVulkanView::DeviceLost()
{
}


void
BVulkanView::DeviceDisconnected()
{
}


status_t
BVulkanView::SwapchainChanged(const vulkan_swapchain& swapchain)
{
	return B_OK;
}


void
BVulkanView::ErrorCallback(status_t error)
{
	fprintf(stderr, "Vulkan view \"%s\": %s\n", Name() != NULL ? Name() : "",
		strerror(error));
}


BGPUDevice*
BVulkanView::Device() const
{
	return fPrivate->fDevice;
}


status_t
BVulkanView::AddWait(VkSemaphore semaphore, uint64 value,
	VkPipelineStageFlags2 stages)
{
	if (!fPrivate->fRendering)
		return B_NOT_ALLOWED;
	VkSemaphoreSubmitInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
	info.semaphore = semaphore;
	info.value = value;
	info.stageMask = stages;
	fPrivate->fWaits.push_back(info);
	return B_OK;
}


status_t
BVulkanView::AddSignal(VkSemaphore semaphore, uint64 value,
	VkPipelineStageFlags2 stages)
{
	if (!fPrivate->fRendering)
		return B_NOT_ALLOWED;
	VkSemaphoreSubmitInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
	info.semaphore = semaphore;
	info.value = value;
	info.stageMask = stages;
	fPrivate->fSignals.push_back(info);
	return B_OK;
}


void
BVulkanView::_CallAfterSubmit(void (*hook)(void* data, bool submitted),
	void* data)
{
	fPrivate->fSubmitHook = hook;
	fPrivate->fSubmitData = data;
}


void
BVulkanView::_CallWhenHidden(void (*hook)(void* data, uint32 slot),
	void* data)
{
	fPrivate->fHiddenHook = hook;
	fPrivate->fHiddenData = data;
}


SharedDevice*
BVulkanView::_Shared() const
{
	return fPrivate->fShared;
}


void BVulkanView::_ReservedVulkanView1() {}
void BVulkanView::_ReservedVulkanView2() {}
void BVulkanView::_ReservedVulkanView3() {}
void BVulkanView::_ReservedVulkanView4() {}
void BVulkanView::_ReservedVulkanView5() {}
void BVulkanView::_ReservedVulkanView6() {}
void BVulkanView::_ReservedVulkanView7() {}
void BVulkanView::_ReservedVulkanView8() {}


} // namespace BGraphicsKit
