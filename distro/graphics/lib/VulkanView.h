/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 Graphics Kit, libr5graphics.so (docs/design/GRAPHICS-KIT.md).
 * BVulkanView is a view that a program draws in with Vulkan, in the line of
 * BGLView. The kit has the device, the surface, the swapchain, the drawing
 * thread, a new size and a lost device. The program writes Render().
 */
#ifndef _VULKAN_VIEW_H
#define _VULKAN_VIEW_H


#include <GPUDevice.h>
#include <View.h>


namespace BGraphicsKit {


class SharedDevice;


// Options for the constructor.
enum {
	B_VULKAN_SRGB				= 0x01,
		// an sRGB format: the GPU converts the linear colours of a shader
	B_VULKAN_TRANSPARENT		= 0x02
		// premultiplied alpha, the window shows through; see IsTransparent()
};

// Frames that the GPU can have in work at the same time.
enum {
	B_VULKAN_FRAMES_IN_FLIGHT	= 2
};


// The kit makes the two structs below, and they only ever grow at the end. A
// program reads them through the pointer or reference that it gets. It does not
// make one, copy one by its size, or keep a pointer after the hook.

// The images of the view. They change with its size.
struct vulkan_swapchain {
	VkFormat					format;
	VkExtent2D					extent;
		// in pixels of the screen, not in units of the view
	uint32						image_count;
	const VkImage*				images;
		// for drawing, and for copying and clearing into them
	const VkImageView*			image_views;
};

// One frame, for Render().
struct vulkan_frame {
	VkCommandBuffer				commands;
		// begun; the kit ends and submits it
	uint32						image_index;
		// in vulkan_swapchain
	uint32						slot;
		// 0 to B_VULKAN_FRAMES_IN_FLIGHT - 1. The GPU is done with the
		// previous frame of this slot, so its buffers can be filled again
	bigtime_t					time;
		// system_time() at the start of this frame
	const vulkan_swapchain*		swapchain;
};


/*!	Each view has a drawing thread of its own, so the hooks of two views can
	run at the same time. All views of a program share one device. When it is
	lost, every view gets DeviceLost(), each in its own thread.

	A class that overrides AttachedToWindow(), DetachedFromWindow(),
	FrameResized(), MessageReceived(), Show() or Hide() calls the version of
	BVulkanView as well. Without it the view does not start, does not stop, or
	keeps its old size.
*/
class BVulkanView : public BView {
public:
								BVulkanView(BRect frame, const char* name,
									uint32 resizingMode, uint32 flags,
									uint32 options = 0);
								BVulkanView(const char* name, uint32 flags,
									uint32 options = 0);
									// for a layout
	virtual						~BVulkanView();

			// B_NO_INIT until the drawing thread has a device, then B_OK or
			// why the view cannot draw. It stays B_OK while the kit makes a
			// new device after a lost one.
			status_t			InitCheck() const;

			// Draws a frame, from any thread. Several requests before that
			// frame give one frame. A program that always moves calls this
			// in Render(); the screen sets the pace. The kit asks for one
			// itself at the start, after a new size and on a new device.
			void				RequestFrame();
			// The same at a moment of system_time(). The earliest counts.
			void				RequestFrameAt(bigtime_t when);

			// VK_PRESENT_MODE_FIFO_KHR, which waits for the screen, unless
			// the program asks for another one. B_NOT_SUPPORTED when the
			// view does not have it; the mode then stays as it was.

			// Before there is a device nobody knows what the view has. The
			// mode is then remembered, SetPresentMode() returns B_OK and
			// PresentMode() returns that mode. When the view turns out not to
			// have it, it draws with FIFO, and from DeviceConnected() on
			// PresentMode() says so.
			status_t			SetPresentMode(VkPresentModeKHR mode);
			VkPresentModeKHR	PresentMode() const;

			// Whether app_server can show the window through this view.
			bool				IsTransparent() const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				FrameResized(float newWidth, float newHeight);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Show();
	virtual	void				Hide();
	virtual	status_t			Perform(perform_code code, void* data);

protected:
			// The hooks below run in the drawing thread, without the window
			// locked. They must not wait for the window: when it closes, it
			// waits for this thread. An error ends the drawing.

			// When the view leaves its window, DetachedFromWindow() waits
			// until the drawing thread has called DeviceDisconnected() and
			// has ended. No hook runs after DetachedFromWindow() returns.

			// There is a device: make pipelines and buffers.
	virtual	status_t			DeviceConnected();
			// The device was lost. DeviceDisconnected() follows, and then
			// DeviceConnected() with a new device.
	virtual	void				DeviceLost();
			// Destroy everything that was made on the device. The GPU is
			// done with it. Called once for each DeviceConnected(), also
			// for one that returned an error, and also when the view leaves
			// its window.
	virtual	void				DeviceDisconnected();
			// New images: make framebuffers. The GPU is done with the ones
			// of before, which go away after this hook. Called once after
			// DeviceConnected(), too.
	virtual	status_t			SwapchainChanged(
									const vulkan_swapchain& swapchain);
			// Record one frame. The image has nothing in it, layout
			// VK_IMAGE_LAYOUT_UNDEFINED. Leave it in
			// VK_IMAGE_LAYOUT_PRESENT_SRC_KHR.
	virtual	status_t			Render(const vulkan_frame& frame) = 0;

			// In the window's thread, as BGLView::ErrorCallback(): the view
			// cannot draw any more. From here on Draw() can draw instead.
	virtual	void				ErrorCallback(status_t error);

			// Only in the hooks of the drawing thread.
			BGPUDevice*			Device() const;

			// Only in Render(), for work that is submitted elsewhere, such
			// as a decoded picture: this frame starts after the wait, and
			// signals when it is done. The value is for a timeline
			// semaphore, 0 for a binary one.
			status_t			AddWait(VkSemaphore semaphore, uint64 value,
									VkPipelineStageFlags2 stages);
			status_t			AddSignal(VkSemaphore semaphore,
									uint64 value,
									VkPipelineStageFlags2 stages);

private:
	friend class BVideoView;

			// Only in Render(): calls the hook once, right after the kit
			// submitted this frame, or when it did not.
			void				_CallAfterSubmit(
									void (*hook)(void* data, bool submitted),
									void* data);
			// Only in DeviceConnected(): while nobody sees the view no frame
			// is drawn. The hook is then called instead of Render(), for each
			// slot that the GPU is done with.
			void				_CallWhenHidden(
									void (*hook)(void* data, uint32 slot),
									void* data);
			SharedDevice*		_Shared() const;

	virtual	void				_ReservedVulkanView1();
	virtual	void				_ReservedVulkanView2();
	virtual	void				_ReservedVulkanView3();
	virtual	void				_ReservedVulkanView4();
	virtual	void				_ReservedVulkanView5();
	virtual	void				_ReservedVulkanView6();
	virtual	void				_ReservedVulkanView7();
	virtual	void				_ReservedVulkanView8();

								BVulkanView(const BVulkanView& other);
			BVulkanView&		operator=(const BVulkanView& other);
				// not implemented

			class Private;
			Private*			fPrivate;
			uint32				_reserved[8];
};


} // namespace BGraphicsKit


#endif	// _VULKAN_VIEW_H
