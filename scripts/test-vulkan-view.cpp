/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Graphics Kit on the host (test-vulkan-view.sh).
 */


#include <GraphicsKit.h>

#include "VulkanShim.h"

#include <Window.h>

#include <functional>


using namespace BGraphicsKit;


static std::atomic<int> sFailed(0);


static void
check(bool condition, const std::string& what)
{
	if (condition)
		return;
	sFailed++;
	fprintf(stderr, "FAIL %s\n", what.c_str());
}


static bool
wait_until(std::function<bool()> condition, bigtime_t limit = 20000000)
{
	bigtime_t end = system_time() + limit;
	while (!condition()) {
		if (system_time() > end)
			return false;
		snooze(1000);
	}
	return true;
}


/*!	A view of one colour, which counts what the kit calls. */
class ColorView : public BVulkanView {
public:
	ColorView(uint32 options = 0)
		:
		BVulkanView("color", 0, options)
	{
	}

	virtual void DetachedFromWindow()
	{
		BVulkanView::DetachedFromWindow();
		detached = true;
	}

	virtual void AttachedToWindow()
	{
		detached = false;
		BVulkanView::AttachedToWindow();
	}

	std::atomic<int>	connected{0};
	std::atomic<int>	disconnected{0};
	std::atomic<int>	lost{0};
	std::atomic<int>	frames{0};
	std::atomic<int>	swapchains{0};
	std::atomic<int>	errors{0};
	std::atomic<int>	error{0};
	std::atomic<bool>	detached{true};
	std::atomic<bool>	moving{false};
	std::atomic<bool>	software{false};
	std::atomic<int>	connectError{0};
	std::atomic<int>	renderError{0};
	std::atomic<bool>	loseInConnect{false};
	std::atomic<bool>	loseInSwapchain{false};
	std::atomic<bool>	loseInRender{false};
		// once, as a program that got VK_ERROR_DEVICE_LOST itself
	std::atomic<uint32>	width{0};
	std::atomic<uint32>	height{0};
	std::atomic<VkDevice> device{VK_NULL_HANDLE};
	std::function<void(const vulkan_frame&)> extra;

protected:
	virtual status_t DeviceConnected()
	{
		_Hook();
		check(connected == disconnected, "a device while there is one");
		connected++;
		slots = 0;
		device = Device()->Device();
		software = Device()->IsSoftware();
		check(InitCheck() == B_OK, "InitCheck() with a device");
		return loseInConnect.exchange(false) ? (int)B_GPU_DEVICE_LOST
			: connectError.load();
	}

	virtual void DeviceLost()
	{
		_Hook();
		lost++;
		check(Device()->InitCheck() == B_GPU_DEVICE_LOST,
			"InitCheck() of a lost device");
	}

	virtual void DeviceDisconnected()
	{
		_Hook();
		disconnected++;
		check(Device()->Device() == device, "the device goes too early");
	}

	virtual status_t SwapchainChanged(const vulkan_swapchain& swapchain)
	{
		_Hook();
		swapchains++;
		width = swapchain.extent.width;
		height = swapchain.extent.height;
		format = swapchain.format;
		return loseInSwapchain.exchange(false)
			? (status_t)B_GPU_DEVICE_LOST : (status_t)B_OK;
	}

	virtual status_t Render(const vulkan_frame& frame)
	{
		_Hook();
		check(frame.slot == (uint32)(slots++ % B_VULKAN_FRAMES_IN_FLIGHT),
			"the slot");
		VkImageMemoryBarrier barrier = {};
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = frame.swapchain->images[frame.image_index];
		barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
		vkCmdPipelineBarrier(frame.commands,
			VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
		VkClearColorValue color = {};
		color.float32[2] = 1;
		color.float32[1] = (frames % 200) / 255.0f;
		color.float32[3] = 1;
		vkCmdClearColorImage(frame.commands, barrier.image, barrier.newLayout,
			&color, 1, &barrier.subresourceRange);
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.dstAccessMask = 0;
		barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1,
			&barrier);
		if (extra)
			extra(frame);
		frames++;
		if (moving)
			RequestFrame();
		return loseInRender.exchange(false) ? (int)B_GPU_DEVICE_LOST
			: renderError.load();
	}

	virtual void ErrorCallback(status_t status)
	{
		check(Window() != NULL && Window()->IsLocked(),
			"ErrorCallback() is not in the thread of the window");
		printf("  error %x\n", (unsigned)status);
		error = status;
		errors++;
	}

public:
	using BVulkanView::AddSignal;
	using BVulkanView::AddWait;
	using BVulkanView::Device;

	std::atomic<VkFormat> format{VK_FORMAT_UNDEFINED};
	int					slots = 0;

private:
	void _Hook()
	{
		check(!detached, "a hook after DetachedFromWindow()");
		check(Window() != NULL && !Window()->IsLocked(),
			"a hook in the thread of the window");
	}
};


class TestWindow : public BWindow {
public:
	TestWindow(std::vector<BView*> views)
		:
		BWindow(BRect(0, 0, 99, 79), "test", B_TITLED_WINDOW, 0)
	{
		for (BView* view : views)
			AddChild(view);
		ResizeTo(99, 79);
		Show();
	}

	void Close()
	{
		Lock();
		Unlock();
		PostMessage(B_QUIT_REQUESTED);
	}
};


static void
close_and_wait(BWindow* window, ColorView* view)
{
	// Keep the view, to look at what it counted.
	window->Lock();
	view->RemoveSelf();
	window->Unlock();
	check(view->detached && view->connected == view->disconnected,
		"the view is not done when it leaves its window");
	check(view->InitCheck() == B_NO_INIT, "InitCheck() without a window");
	window->PostMessage(B_QUIT_REQUESTED);
}


static uint32
pixel_of(ColorView* view)
{
	shim_picture picture = shim_get_picture(view);
	if (picture.pixels.empty())
		return 0;
	for (uint32 pixel : picture.pixels)
		check(pixel == picture.pixels[0], "the picture has two colours");
	return picture.pixels[0];
}


// #pragma mark - tests


static void
test_frames()
{
	ColorView* view = new ColorView;
	check(view->InitCheck() == B_NO_INIT, "InitCheck() before the window");
	check(view->AddWait(VK_NULL_HANDLE, 0, 0) == B_NOT_ALLOWED,
		"AddWait() outside Render()");
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return shim_get_picture(view).presents == 1; }),
		"the first frame");
	check(pixel_of(view) == 0xff0000ff, "the colour of the first frame");
	check(view->width == 100 && view->height == 80, "the size");
	check(view->format == VK_FORMAT_B8G8R8A8_UNORM, "the format");
	check(!view->IsTransparent(), "transparent without asking");
	snooze(300000);
	check(view->frames == 1, "frames that nobody asked for");

	// many requests, few frames
	view->moving = false;
	for (int i = 0; i < 1000; i++)
		view->RequestFrame();
	snooze(200000);
	int frames = view->frames;
	check(frames >= 2 && frames <= 20, "1000 requests give "
		+ std::to_string(frames - 1) + " frames");

	// at a time, the earliest one
	bigtime_t start = system_time();
	view->RequestFrameAt(start + 5000000);
	view->RequestFrameAt(start + 150000);
	view->RequestFrameAt(start + 9000000);
	check(wait_until([&] { return view->frames > frames; }), "RequestFrameAt()");
	bigtime_t took = system_time() - start;
	check(took >= 150000 && took < 400000, "RequestFrameAt() took "
		+ std::to_string(took));
	snooze(200000);
	check(view->frames == frames + 1, "RequestFrameAt() gives one frame");

	view->moving = true;
	view->RequestFrame();
	check(wait_until([&] { return view->frames > frames + 50; }), "moving");
	close_and_wait(window, view);

	// and in another window
	window = new TestWindow({view});
	frames = view->frames;
	check(wait_until([&] { return view->frames > frames + 5; }),
		"the second window");
	check(view->connected == 2, "a second window, a second device");
	close_and_wait(window, view);
	delete view;
}


static void
test_size()
{
	ColorView* view = new ColorView;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "the first frame");
	for (int i = 0; i < 40; i++) {
		window->ResizeTo(60 + i * 3, 200 - i);
		if (i % 5 == 0)
			snooze(8000);
	}
	auto right = [&] {
		shim_picture picture = shim_get_picture(view);
		return picture.width == 178 && picture.height == 162;
	};
	check(wait_until(right), "the last size is not on the screen");
	snooze(200000);
	int frames = view->frames;
	snooze(200000);
	check(view->frames == frames, "the view does not come to rest");
	check(view->width == 178 && view->height == 162, "the last size");
	close_and_wait(window, view);
	delete view;
}


static void
test_hidden()
{
	ColorView* view = new ColorView;
	view->moving = true;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 5; }), "the first frames");

	std::vector<std::pair<const char*, std::function<void(bool)>>> ways = {
		{"the view", [&](bool hide) { hide ? view->Hide() : view->Show(); }},
		{"the window", [&](bool hide) { hide ? window->Hide()
			: window->Show(); }},
		{"minimised", [&](bool hide) { window->Minimize(hide); }}
	};
	for (auto& way : ways) {
		window->Lock();
		way.second(true);
		window->Unlock();
		snooze(300000);
		int frames = view->frames;
		snooze(300000);
		check(view->frames == frames, std::string("frames while hidden: ")
			+ way.first);
		window->Lock();
		way.second(false);
		window->Unlock();
		check(wait_until([&] { return view->frames > frames + 3; }, 1000000),
			std::string("no frames after hiding: ") + way.first);
	}
	close_and_wait(window, view);
	delete view;
}


static void
test_present_mode()
{
	ColorView* view = new ColorView;
	check(view->PresentMode() == VK_PRESENT_MODE_FIFO_KHR, "FIFO first");
	check(view->SetPresentMode(VK_PRESENT_MODE_MAILBOX_KHR) == B_OK
		&& view->PresentMode() == VK_PRESENT_MODE_MAILBOX_KHR,
		"a mode before the device");
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "the first frame");
	check(view->PresentMode() == VK_PRESENT_MODE_MAILBOX_KHR,
		"the mode is forgotten");
	check(view->SetPresentMode(VK_PRESENT_MODE_IMMEDIATE_KHR)
			== B_NOT_SUPPORTED
		&& view->PresentMode() == VK_PRESENT_MODE_MAILBOX_KHR,
		"a mode that is not there");
	int swapchains = view->swapchains;
	check(view->SetPresentMode(VK_PRESENT_MODE_FIFO_KHR) == B_OK, "back");
	view->RequestFrame();
	check(wait_until([&] { return view->swapchains > swapchains; }),
		"another mode, another swapchain");
	close_and_wait(window, view);

	view->SetPresentMode(VK_PRESENT_MODE_IMMEDIATE_KHR);
	check(view->PresentMode() == VK_PRESENT_MODE_IMMEDIATE_KHR,
		"a mode without a window");
	int frames = view->frames;
	window = new TestWindow({view});
	check(wait_until([&] { return view->frames > frames; }), "a frame");
	check(view->PresentMode() == VK_PRESENT_MODE_FIFO_KHR,
		"a mode that turns out not to be there");
	close_and_wait(window, view);
	delete view;
}


static void
test_options()
{
	gShim.transparent = true;
	ColorView* view = new ColorView(B_VULKAN_SRGB | B_VULKAN_TRANSPARENT);
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "the first frame");
	check(view->format == VK_FORMAT_B8G8R8A8_SRGB, "sRGB");
	check(view->IsTransparent(), "not transparent");
	close_and_wait(window, view);
	delete view;
}


/*!	Three views and a device that something else holds. */
static void
test_lost()
{
	gShim.pretendGPU = true;
		// one that is lost gives a new one, which Lavapipe does not
	BGPUDevice* other = new BGPUDevice;
	check(other->InitCheck() == B_OK, "a device without a window");
	VkDevice first = other->Device();
	ColorView* views[3];
	std::vector<BView*> list;
	for (ColorView*& view : views) {
		view = new ColorView;
		list.push_back(view);
	}
	views[0]->moving = views[1]->moving = true;
		// the third one sleeps
	TestWindow* window = new TestWindow(list);
	for (ColorView* view : views) {
		check(wait_until([&] { return view->frames > 0; }), "the first frame");
		check(view->device == first, "not the same device");
	}

	gShim.loseAfter = 10;
	for (ColorView* view : views) {
		check(wait_until([&] { return view->connected == 2; }),
			"no new device");
		check(view->lost == 1 && view->disconnected == 1,
			"DeviceLost() and DeviceDisconnected(), once each");
	}
	for (ColorView* view : views) {
		check(view->device == views[0]->device && view->device != first,
			"the new device");
		int frames = view->frames;
		view->RequestFrame();
		check(wait_until([&] { return view->frames > frames; }),
			"a frame on the new device");
		check(view->errors == 0, "an error");
	}
	check(other->InitCheck() == B_GPU_DEVICE_LOST && other->Device() == first,
		"the old device is not kept");

	// A program that saw it itself.
	BGPUDevice now;
	check(now.InitCheck() == B_OK && now.Device() == views[0]->device,
		"a new object is not the new device");
	now.SetLost();
	for (ColorView* view : views) {
		check(wait_until([&] { return view->connected == 3; }),
			"no new device after SetLost()");
	}
	delete other;

	for (ColorView* view : views) {
		window->Lock();
		view->RemoveSelf();
		window->Unlock();
		check(view->disconnected == 3, "disconnected at the end");
		delete view;
	}
	window->Close();
}


/*!	Only a hook of one view knows that the device is lost. The other view,
	which sleeps, has to hear it, and neither may get the same device again,
	also not while something else holds it.
*/
static void
test_lost_in_hook()
{
	gShim.pretendGPU = true;
	for (std::atomic<bool> ColorView::* lose : {&ColorView::loseInConnect,
			&ColorView::loseInSwapchain, &ColorView::loseInRender}) {
		BGPUDevice other;
		check(other.InitCheck() == B_OK, "a device without a window");
		VkDevice first = other.Device();
		ColorView* sleeper = new ColorView;
		TestWindow* window = new TestWindow({sleeper});
		check(wait_until([&] { return sleeper->frames > 0; }), "the sleeper");

		ColorView* view = new ColorView;
		bool atOnce = lose == &ColorView::loseInConnect;
		if (atOnce)
			view->*lose = true;
		TestWindow* window2 = new TestWindow({view});
		if (!atOnce) {
			check(wait_until([&] { return view->frames > 0; }), "a frame");
			check(view->device == first, "not the same device");
			view->*lose = true;
			window2->ResizeTo(149, 119);
			view->RequestFrame();
		}
		for (ColorView* each : {view, sleeper}) {
			check(wait_until([&] { return each->connected == 2; }),
				"no new device");
			check(wait_until([&] { return each->frames > 1
				|| (atOnce && each->frames > 0); }), "no new frame");
			check(each->device != first, "the lost device again");
			check(each->connected == 2 && each->lost == 1
				&& each->disconnected == 1 && each->errors == 0,
				"lost more than once");
		}
		check(!(view->*lose), "the hook was not called");
		check(other.InitCheck() == B_GPU_DEVICE_LOST, "the holder");
		close_and_wait(window2, view);
		close_and_wait(window, sleeper);
		delete view;
		delete sleeper;
	}
}


/*!	A GPU that is lost again and again. */
static void
test_software()
{
	gShim.pretendGPU = true;
	gShim.loseGPUAfter = 5;
	ColorView* view = new ColorView;
	view->moving = true;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "the first frame");
	check(!view->software, "not the GPU first");
	check(wait_until([&] { return view->software.load(); }), "not Lavapipe");
	check(view->lost == 3, "lost " + std::to_string(view->lost));
	int frames = view->frames;
	check(wait_until([&] { return view->frames > frames + 10; }),
		"frames on Lavapipe");

	// and when that goes too, it is over
	gShim.loseAfter = 0;
	check(wait_until([&] { return view->errors > 0; }), "no error");
	snooze(100000);
	check(view->errors == 1 && view->InitCheck() == view->error,
		"the error, once");
	close_and_wait(window, view);
	delete view;
}


/*!	A GPU that computes, but cannot show anything in a window. */
static void
test_cannot_present()
{
	gShim.pretendGPU = true;
	gShim.gpuCannotPresent = true;
	BGPUDevice decoder;
	check(decoder.InitCheck() == B_OK && !decoder.IsSoftware(), "the GPU");
	ColorView* view = new ColorView;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "the first frame");
	check(view->software && view->lost == 0 && view->errors == 0,
		"not on Lavapipe");
	check(decoder.InitCheck() == B_OK, "the first one still works");
	close_and_wait(window, view);
	delete view;
}


/*!	The same GPU, for a program that asks for its video engine. */
static void
test_decoder()
{
	gShim.pretendGPU = true;
	gShim.gpuCannotPresent = true;
	{
		BGPUDevice none(B_GPU_QUEUE_VIDEO_DECODE);
		check(none.InitCheck() == B_NOT_SUPPORTED, "a GPU without the engine");
		BGPUDevice wrong((gpu_queue_type)17);
		check(wrong.InitCheck() == B_BAD_VALUE, "a type from the future");
	}
	gShim.gpuDecodes = true;
	BGPUDevice* first = new BGPUDevice(B_GPU_QUEUE_VIDEO_DECODE);
	check(first->InitCheck() == B_OK && !first->IsSoftware()
		&& first->IsForViews(), "the GPU, before there is a view");

	ColorView* view = new ColorView;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "the first frame");
	check(view->software, "not on Lavapipe");
	check(!first->IsForViews(), "the GPU is not the one of the views");
	{
		BGPUDevice plain;
		check(plain.IsSoftware() && plain.IsForViews(), "the one of the views");
		BGPUDevice second(B_GPU_QUEUE_VIDEO_DECODE);
		check(second.InitCheck() == B_OK && second.Device() == first->Device(),
			"one GPU for two decoders");
		BGPUDevice graphics(B_GPU_QUEUE_GRAPHICS);
		check(graphics.Device() == plain.Device(),
			"a queue that the first one has");
	}
	delete first;
	{
		// as MediaPlayer: the decoder comes after the view
		BGPUDevice later(B_GPU_QUEUE_VIDEO_DECODE);
		check(later.InitCheck() == B_OK && !later.IsSoftware()
			&& !later.IsForViews(), "the GPU, after the view");
		later.SetLost();
		BGPUDevice next(B_GPU_QUEUE_VIDEO_DECODE);
		check(next.InitCheck() == B_OK && next.Device() != later.Device(),
			"a new GPU after a lost one");
	}
	const int frames = view->frames;
	view->RequestFrame();
	check(wait_until([&] { return view->frames > frames; }) && view->lost == 0,
		"the view goes on");
	close_and_wait(window, view);
	delete view;
	{
		BGPUDevice alone(B_GPU_QUEUE_VIDEO_DECODE);
		check(alone.InitCheck() == B_OK && !alone.IsForViews(),
			"still not for views");
		BGPUDevice plain;
		check(plain.IsSoftware() && plain.IsForViews(), "and a view later");
	}
}


static void
test_no_vulkan()
{
	gShim.noVulkan = true;
	BGPUDevice device;
	check(device.InitCheck() == B_NOT_SUPPORTED, "a device from nothing");
	ColorView* view = new ColorView;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->errors > 0; }), "no error");
	snooze(100000);
	check(view->errors == 1 && view->error == B_NOT_SUPPORTED
		&& view->InitCheck() == B_NOT_SUPPORTED, "the error");
	check(view->connected == 0, "connected with nothing");
	close_and_wait(window, view);
	delete view;
}


static void
test_errors()
{
	ColorView* view = new ColorView;
	view->renderError = B_NO_MEMORY;
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->errors > 0; }), "Render() fails");
	check(view->error == B_NO_MEMORY && view->disconnected == 1
		&& view->frames == 1, "after a Render() that fails");
	view->RequestFrame();
	close_and_wait(window, view);

	view->errors = 0;
	view->renderError = B_OK;
	view->connectError = B_BAD_VALUE;
	window = new TestWindow({view});
	check(wait_until([&] { return view->errors > 0; }), "DeviceConnected()");
	check(view->error == B_BAD_VALUE && view->disconnected == 2
		&& view->swapchains == 1, "after a DeviceConnected() that fails");
	close_and_wait(window, view);

	// A surface that is lost once is made again. One that stays lost is not.
	view->errors = 0;
	view->connectError = B_OK;
	view->slots = 0;
	view->moving = true;
	window = new TestWindow({view});
	int frames = view->frames;
	check(wait_until([&] { return view->frames > frames + 3; }), "frames");
	gShim.surfaceLost = 1;
	int connected = view->connected;
	check(wait_until([&] { return view->connected > connected; }),
		"a new surface");
	gShim.surfaceLost = 1000;
	check(wait_until([&] { return view->errors > 0; }), "lost for good");
	close_and_wait(window, view);
	delete view;
}


/*!	Work from elsewhere, such as a decoder: a frame waits for it and says when
	it is done.
*/
static void
test_semaphores()
{
	ColorView* view = new ColorView;
	VkSemaphore semaphore = VK_NULL_HANDLE;
	view->extra = [&](const vulkan_frame& frame) {
		if (semaphore == VK_NULL_HANDLE) {
			VkSemaphoreTypeCreateInfo type = {};
			type.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
			type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
			VkSemaphoreCreateInfo info = {};
			info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
			info.pNext = &type;
			vkCreateSemaphore(view->Device()->Device(), &info, NULL,
				&semaphore);
		}
		check(view->AddWait(semaphore, 1, VK_PIPELINE_STAGE_2_TRANSFER_BIT)
			== B_OK, "AddWait()");
		check(view->AddSignal(semaphore, 2, VK_PIPELINE_STAGE_2_TRANSFER_BIT)
			== B_OK, "AddSignal()");
	};
	TestWindow* window = new TestWindow({view});
	check(wait_until([&] { return view->frames > 0; }), "Render()");
	snooze(200000);
	check(shim_get_picture(view).presents == 0, "the frame did not wait");
	VkDevice device = view->device;
	uint64_t value = 0;
	vkGetSemaphoreCounterValue(device, semaphore, &value);
	check(value == 0, "a signal too early");
	VkSemaphoreSignalInfo signal = {};
	signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO;
	signal.semaphore = semaphore;
	signal.value = 1;
	vkSignalSemaphore(device, &signal);
	check(wait_until([&] { return shim_get_picture(view).presents == 1; }),
		"the frame after the wait");
	vkGetSemaphoreCounterValue(device, semaphore, &value);
	check(value == 2, "no signal");
	BGPUDevice keep;
	close_and_wait(window, view);
	vkDestroySemaphore(device, semaphore, NULL);
	delete view;
}


static void
test_queues()
{
	BGPUDevice device;
	BGPUDevice second;
	check(device.InitCheck() == B_OK && second.Device() == device.Device(),
		"one device");
	const gpu_queue* graphics = device.Queue(B_GPU_QUEUE_GRAPHICS);
	check(graphics != NULL && (graphics->flags & VK_QUEUE_GRAPHICS_BIT) != 0,
		"the graphics queue");
	for (int i = 0; i < 4; i++) {
		gpu_queue_type type = (gpu_queue_type)i;
		bool there = device.Queue(type) != NULL;
		check(device.LockQueue(type) == there, "LockQueue()");
		if (there)
			device.UnlockQueue(type);
	}
	check(device.Queue(B_GPU_QUEUE_VIDEO_DECODE) == NULL,
		"Lavapipe decodes video");
	check(device.Queue((gpu_queue_type)17) == NULL, "a type from the future");

	// One VkQueue, one lock, and no thread waits for itself.
	check(device.Queue(B_GPU_QUEUE_COPY)->queue == graphics->queue,
		"this test needs two types with one queue");
	device.LockQueue(B_GPU_QUEUE_GRAPHICS);
	device.LockQueue(B_GPU_QUEUE_COPY);
	device.LockAllQueues();
	device.UnlockAllQueues();
	device.UnlockQueue(B_GPU_QUEUE_GRAPHICS);
	std::atomic<bool> inside(false);
	std::thread thread([&] {
		second.LockQueue(B_GPU_QUEUE_COMPUTE);
		inside = true;
		second.UnlockQueue(B_GPU_QUEUE_COMPUTE);
	});
	snooze(100000);
	check(!inside, "two threads in one queue");
	device.UnlockQueue(B_GPU_QUEUE_COPY);
	thread.join();
	check(inside, "the lock stays closed");
}


/*!	What docs/design/GRAPHICS-KIT.md says a program may count on. */
static void
test_promises()
{
	BGPUDevice device;
	check(device.InitCheck() == B_OK, "a device");
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(device.PhysicalDevice(), &properties);
	check(properties.apiVersion >= VK_API_VERSION_1_3, "Vulkan 1.3");
	const VkPhysicalDeviceFeatures2* features = device.Features();
	const VkPhysicalDeviceFeatures& f = features->features;
	check(!f.robustBufferAccess, "robustBufferAccess");
#define PROMISED(set, name) check(set.name, "not there: " #name);
	PROMISED(f, depthClamp)
	PROMISED(f, dualSrcBlend)
	PROMISED(f, fillModeNonSolid)
	PROMISED(f, fragmentStoresAndAtomics)
	PROMISED(f, geometryShader)
	PROMISED(f, imageCubeArray)
	PROMISED(f, independentBlend)
	PROMISED(f, largePoints)
	PROMISED(f, multiDrawIndirect)
	PROMISED(f, multiViewport)
	PROMISED(f, sampleRateShading)
	PROMISED(f, samplerAnisotropy)
	PROMISED(f, shaderInt16)
	PROMISED(f, shaderInt64)
	PROMISED(f, tessellationShader)
	PROMISED(f, textureCompressionBC)
	PROMISED(f, vertexPipelineStoresAndAtomics)
	PROMISED(f, wideLines)
	int found = 0;
	for (const VkBaseInStructure* next
				= (const VkBaseInStructure*)features->pNext;
			next != NULL; next = next->pNext) {
		if (next->sType
				== VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES) {
			auto& v = *(const VkPhysicalDeviceVulkan11Features*)next;
			PROMISED(v, samplerYcbcrConversion)
			PROMISED(v, shaderDrawParameters)
			found++;
		} else if (next->sType
				== VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES) {
			auto& v = *(const VkPhysicalDeviceVulkan12Features*)next;
			PROMISED(v, bufferDeviceAddress)
			PROMISED(v, descriptorIndexing)
			PROMISED(v, drawIndirectCount)
			PROMISED(v, runtimeDescriptorArray)
			PROMISED(v, scalarBlockLayout)
			PROMISED(v, shaderInt8)
			PROMISED(v, storageBuffer8BitAccess)
			PROMISED(v, timelineSemaphore)
			check(!v.bufferDeviceAddressCaptureReplay, "capture and replay");
			found++;
		} else if (next->sType
				== VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES) {
			auto& v = *(const VkPhysicalDeviceVulkan13Features*)next;
			PROMISED(v, dynamicRendering)
			PROMISED(v, maintenance4)
			PROMISED(v, synchronization2)
			found++;
		}
	}
	check(found == 3, "the chain of features");
	for (const char* name : {VK_KHR_SWAPCHAIN_EXTENSION_NAME,
			VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME,
			VK_EXT_SHADER_OBJECT_EXTENSION_NAME}) {
		check(device.HasExtension(name), std::string("not there: ") + name);
	}
	check(!device.HasExtension(VK_KHR_VIDEO_QUEUE_EXTENSION_NAME)
		|| device.Queue(B_GPU_QUEUE_VIDEO_DECODE) != NULL, "video");
	int32 count = 0;
	check(device.Extensions(&count) != NULL && count >= 3, "Extensions()");
	check(device.InstanceExtensions(&count) != NULL && count == 2,
		"InstanceExtensions()");
	for (const char* name : {"vkCmdDraw", "vkCreateShadersEXT",
			"vkGetPhysicalDeviceFeatures", "vkCreateInstance"}) {
		check(device.GetProcAddress(name) != NULL,
			std::string("GetProcAddress() of ") + name);
	}
	check(device.GetProcAddress("vkNoSuchCall") == NULL, "a call from nothing");
}


/*!	A window that closes at any moment: while the device is made, while the
	size changes, with a full queue, and with a device that is lost.
*/
static void
test_close()
{
	gShim.pretendGPU = true;
	BGPUDevice keep;
		// makes each round short
	for (int i = 0; i < 120; i++) {
		ColorView* views[2] = {new ColorView, new ColorView};
		views[0]->moving = views[1]->moving = true;
		TestWindow* window = new TestWindow({views[0], views[1]});
		window->queueFull = i % 4 == 1;
		snooze((i * 7919) % 60000);
		if (i % 3 == 0)
			window->ResizeTo(50 + i, 50 + i);
		if (i == 60)
			gShim.loseAfter = 3;
		window->Lock();
		snooze(i % 5 * 4000);
			// a busy window
		for (ColorView* view : views)
			view->RemoveSelf();
		window->Unlock();
		for (ColorView* view : views) {
			check(view->connected == view->disconnected, "connected");
			check(view->errors == 0, "an error");
			delete view;
		}
		window->queueFull = false;
		window->Close();
	}

	// And without taking the view out: the window does that.
	for (int i = 0; i < 20; i++) {
		ColorView* view = new ColorView;
		view->moving = true;
		TestWindow* window = new TestWindow({view});
		snooze(i * 3000);
		window->Close();
	}
	snooze(500000);
}


static const std::pair<const char*, void (*)()> kTests[] = {
	{"frames", test_frames},
	{"size", test_size},
	{"hidden", test_hidden},
	{"present_mode", test_present_mode},
	{"options", test_options},
	{"lost", test_lost},
	{"lost_in_hook", test_lost_in_hook},
	{"software", test_software},
	{"cannot_present", test_cannot_present},
	{"decoder", test_decoder},
	{"no_vulkan", test_no_vulkan},
	{"errors", test_errors},
	{"semaphores", test_semaphores},
	{"queues", test_queues},
	{"promises", test_promises},
	{"close", test_close}
};


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	for (const auto& test : kTests) {
		if (argc == 2 && strcmp(argv[1], "--list") == 0) {
			printf("%s\n", test.first);
			continue;
		}
		if (argc != 2 || strcmp(argv[1], test.first) != 0)
			continue;
		bigtime_t start = system_time();
		test.second();
		check(shim_count_objects() == 0, "something is left");
		bool passed = sFailed == 0 && gShimErrors == 0;
		printf("%s: %s, %.1f s\n", test.first, passed ? "ok" : "FAILED",
			(system_time() - start) / 1000000.0);
		return passed ? 0 : 1;
	}
	return argc == 2 && strcmp(argv[1], "--list") == 0 ? 0 : 1;
}
