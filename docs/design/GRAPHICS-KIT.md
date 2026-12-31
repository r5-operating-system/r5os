<!-- SPDX-License-Identifier: MIT -->
# Graphics Kit: the shared device and the Vulkan view

Written on 28 Dec 2026. The library is `libr5graphics.so`, in `distro/graphics/lib`, and `VulkanTeapot --window` draws with it. It has run on a Linux host with Lavapipe (`scripts/test-vulkan-view.sh`), and not yet in R5 or on a GPU. The names and the task of the kit were decided on 6 Nov 2026 (`docs/ROADMAP.md`, "Graphics Kit"). The owner chose video without the extra copy on 28 Dec 2026 (`docs/design/VIDEO-DECODE.md`, section 7), and that starts here.

## In plain words

Every R5 program that draws with Vulkan has its own copy of the same code: find a GPU, make a device, connect it to a window, and start again when the window gets another size. This kit does that once. A program makes a `BVulkanView`, puts it in a window like any other view, and writes the function that draws a frame.

A video player needs the same thing. The decoder and the window have to use the same device, otherwise a picture has to be copied. `BGPUDevice` is that shared device.

## Inventory

Read in the code of 28 Dec 2026. "Renderer" is `distro/apps/pebble3d/Renderer.cpp`, "Doubles" is `distro/apps/doubles/VulkanRenderer.cpp`, which Memory and Sudoku build too, and "Teapot" is `distro/apps/vulkanteapot/VulkanWindow.cpp`.

| Piece | What exists | In the kit |
|---|---|---|
| Choose a device: discrete, integrated, virtual, processor | The same function `device_rank()` in all three | `BGPUDevice` |
| Instance, device, queue | All three make their own, with Vulkan 1.0, one graphics queue and one extension | `BGPUDevice`, with Vulkan 1.3 where the driver has it, and the video queue |
| Start without `libvulkan.so` | Doubles opens it with `dlopen()`; the other two link it | The kit opens it. `GetProcAddress()` for the program, as `BGLView::GetGLProcAddress()` |
| Surface of a view | `vkCreateViewSurfaceRFIVE()`, `docs/VULKAN-WSI.md` | `BVulkanView` |
| Swapchain, image views, semaphores, fences, new size | In all three | `BVulkanView` |
| Transparent view over the glass | Doubles | Option `B_VULKAN_TRANSPARENT`, `IsTransparent()` |
| sRGB format | Renderer | Option `B_VULKAN_SRGB` |
| Present mode | Renderer takes MAILBOX, Doubles FIFO, Teapot what the command line says | `SetPresentMode()`, FIFO unless asked |
| Drawing thread and its end | All three, each in its own way. All three refuse to close the window until the thread has ended | `BVulkanView`, in `DetachedFromWindow()`. The window closes as any window |
| Draw only when something changed | Doubles, with a semaphore and three speeds | `RequestFrame()`, `RequestFrameAt()` |
| Lost device | All three stop drawing. Doubles goes on with a `BView` | A new device, then Lavapipe, then `ErrorCallback()` |
| Render pass, depth buffer, pipelines, shaders, MSAA | In each program | Stays there. The kit does not hide Vulkan |
| Drawing without Vulkan | Doubles, in `Draw()` | Stays there, started by `ErrorCallback()` |

`BGLView`, `BScreen`, `BDirectWindow` and `BWindowScreen` do not do this: none of them has a Vulkan device. No header or class in the Haiku tree has the name `GPUDevice.h`, `VulkanView.h`, `GraphicsKit.h`, `BGPUDevice` or `BVulkanView`. `libr5power.so` has global constants that start with `B_GPU_` (`SensorRoster.h`). The kit's are in the namespace `BGraphicsKit` and have other names.

## Next to BScreen and BGLView

| | Haiku | The kit | Why it differs |
|---|---|---|---|
| Shared object | `BScreen` on the stack, `IsValid()` | `BGPUDevice` on the stack, `InitCheck()` | The caller has to know a lost device from no device |
| Constructor | `BGLView(rect, name, resizingMode, mode, options)` | `BVulkanView(frame, name, resizingMode, flags, options)`, and one for a layout | `BGLView` has no constructor for a layout |
| Drawing | The program calls `LockGL()`, draws, `SwapBuffers()` | The kit calls `Render()` in a thread of the view | Chosen on 6 Nov 2026. With Vulkan the kit also has to wait for images and fences around every frame |
| When | The program's loop | `RequestFrame()`, as `Invalidate()` asks for `Draw()` | A paused film must not draw |
| Lock | `LockGL()` for the context | `LockQueue()` for a queue | Vulkan lets threads record at the same time. Only a queue needs a lock |
| Error | `ErrorCallback()` | `ErrorCallback()` | The same |
| Any function | `GetGLProcAddress()` | `GetProcAddress()` | The same |
| Archive | `BGLView::Archive()` | Not there | Pipelines and buffers cannot be archived |

## How it works

**The device.** All `BGPUDevice` objects that exist at the same time stand for one `VkDevice`. A second view, or a decoder, gets the device that the program already uses. When a device is lost, an object keeps the old one, and a new object gets a new one. So a decoder can put away its pictures in its own time, and nobody has to be told first.

**What is turned on.** A shared device cannot get more features later. So the kit turns on every feature that the driver reports, except `robustBufferAccess`, which costs speed, and `bufferDeviceAddressCaptureReplay`, which is for tools that record a program. The extensions are a fixed list, each one only when the driver has it: `VK_KHR_swapchain`, `VK_KHR_video_queue`, `VK_KHR_video_decode_queue` with H.264, H.265, AV1 and VP9, `VK_KHR_push_descriptor`, `VK_EXT_shader_object`, and the external memory and semaphore extensions. FFmpeg wants the lists of what was turned on, so a program can read them.

**What a program may count on.** These are there with RADV (GFX8 and later), ANV and Lavapipe, so a program may use them without asking. Read in the source of our Mesa, 26.3.2. The host test asks Lavapipe (Mesa 26.0.8) for the same list.

- Vulkan 1.3. All three have 1.4, but `InitCheck()` asks only for 1.3.
- Vulkan 1.0: `depthClamp`, `dualSrcBlend`, `fillModeNonSolid`, `fragmentStoresAndAtomics`, `geometryShader`, `imageCubeArray`, `independentBlend`, `largePoints`, `multiDrawIndirect`, `multiViewport`, `sampleRateShading`, `samplerAnisotropy`, `shaderInt16`, `shaderInt64`, `tessellationShader`, `textureCompressionBC`, `vertexPipelineStoresAndAtomics`, `wideLines`.
- Vulkan 1.1 and 1.2: `samplerYcbcrConversion`, `shaderDrawParameters`, `bufferDeviceAddress`, `descriptorIndexing`, `drawIndirectCount`, `runtimeDescriptorArray`, `scalarBlockLayout`, `shaderInt8`, `storageBuffer8BitAccess`, `timelineSemaphore`.
- Vulkan 1.3: `dynamicRendering`, `maintenance4`, `synchronization2`.
- The extensions `VK_KHR_push_descriptor` and `VK_EXT_shader_object`, and `VK_KHR_swapchain` in a view.

Anything else is a question for `Features()` or `HasExtension()`. Known differences are `shaderFloat64` (not on ANV), `depthBounds`, the sparse features, ETC2 and ASTC textures, `shaderFloat16` and `hostImageCopy`. Limits, such as the size of a texture, are always a question for the device.

**The present mode.** FIFO is the default. Before there is a device nobody knows which modes the view has, so `SetPresentMode()` remembers the mode and returns `B_OK`, and `PresentMode()` returns it. When the view does not have it after all, it draws with FIFO, and `PresentMode()` says so from `DeviceConnected()` on. With a device, a mode that is not there gives `B_NOT_SUPPORTED` and changes nothing.

**The queues.** `Queue()` and `LockQueue()` return `NULL` and `false` for a type that the device does not have. There is one lock for each `VkQueue`, not for each type, and a thread may take it again.

**Structs.** `gpu_queue`, `vulkan_swapchain` and `vulkan_frame` can only grow at the end. The kit makes them, and a program gets a pointer or a reference. That is why `Queue()` returns a pointer and does not fill a struct of the program.

**A frame.** The kit waits for the slot, gets an image, begins the command buffer and calls `Render()`. After that it submits and presents. `AddWait()` and `AddSignal()` are for the decoder: FFmpeg gives a picture with a timeline semaphore, and the frame has to wait for it and signal it afterwards.

**Closing the window.** The window's thread calls `DetachedFromWindow()`, which waits until the drawing thread has ended. That thread cannot be waiting for the window at that moment without an end. Read in `distro/mesa/wsi/wsi_common_haiku.cpp`: a present, a swapchain and the question for the size wait for the window for one refresh at most. Only making the driver's surface waits as long as it takes. So the drawing thread makes the device, sends the view a message, and the window's own thread makes the surface and asks the driver the first question about it. What remains are two rules for the program: a hook must not wait for the window, and a semaphore given to `AddWait()` has to be signalled, because the kit waits for its frames before it ends.

**A view that is deleted by itself.** When a window closes, it takes its views out before it deletes them, so `Render()` never runs on half an object. A program that deletes an attached view calls `RemoveSelf()` first. The kit cannot do that, because the program's part of the object is gone when the kit's destructor starts. The destructor calls `debugger()` in that case.

**A lost device.** The kit calls `DeviceLost()` and `DeviceDisconnected()`, makes a new device and calls `DeviceConnected()`. When three devices are lost within ten seconds, the program takes Lavapipe for the rest of its life. When that is lost as well, the view calls `ErrorCallback()`. A lost device reaches every view of the program, each in its own thread.

**A GPU that cannot show anything in a window.** That is the case with `gpu_present false` in the driver settings. The view then takes the next device, Lavapipe, and so does every `BGPUDevice` that is made after that. An object that was there already keeps its device. A program that needs a queue and no window asks for it by its type: `BGPUDevice(B_GPU_QUEUE_VIDEO_DECODE)` gives the GPU, also after a view has Lavapipe. There are two devices in the program then, and `IsForViews()` says whether a device is the one that the views render on.

**A window that nobody sees.** While the view is hidden or the window is minimised, the kit does not call `Render()`. It draws one frame when the window comes back. Nothing tells a view that its window was hidden or minimised, so the drawing thread looks ten times a second, and only while a frame is asked for. A program that asks for nothing costs nothing.

**A busy window.** Without a shared GPU image the driver copies the picture under the window's lock. When the window is busy for longer than one refresh, the driver keeps the picture and shows it as soon as the window is free (`distro/mesa/wsi/r5_late_picture.h`, #6316), so a program that draws once does not have to ask for another frame. Until the Mesa packages are built again, the installed drivers still skip such a picture.

## Video

`BVideoPicture` is one picture and `BVideoView` shows it. The names of the calls follow `BMediaTrack` and `BBitmap`; there is no Haiku class that does this.

- **The road to the decoder** is `BMediaTrack::Perform()`, which Haiku has for such additions. `libmedia` passes the question to the decoder add-on, which fills a `decoder_picture` (`DecoderPicture.h`, private). The add-on stays loaded as long as a picture of it exists.
- **One device.** The FFmpeg add-on decodes on the device of `BGPUDevice`, so the view can use the image as it is. A picture of another or a lost device is not rendered. When the card may not render in windows, the add-on still decodes on it, and copies each picture to memory for the window.
- **Waiting.** The view waits for the decoder with `AddWait()` on the picture's own semaphore, and holds the picture until the GPU has shown the next one.
- **Colours.** The add-on gives a matrix with the picture, from the rule in `VideoColors.h`. The kit has no rule of its own.
- **An HDR film** has a table with the picture instead: for 65 x 65 x 65 colors of the film the color on the screen. The add-on makes it once for each film, and the processor uses the same one (`docs/FFMPEG.md`, "HDR films"). The view keeps it as a 3D texture. The shader for it is made at the first such picture.
- **A picture from the processor** is copied to a texture. Colours and size are then still done by the graphics card.
- **The subtitle** is a bitmap that the view copies and draws over the video.

## Example

A view that shows one moving colour. `scripts/test-vulkan-view.cpp` draws in the same way.

```cpp
#include <GraphicsKit.h>

#include <math.h>

using namespace BGraphicsKit;


class ColorView : public BVulkanView {
public:
	ColorView()
		:
		BVulkanView("color", 0)
	{
	}

protected:
	virtual status_t DeviceConnected()
	{
		fBarrier = (PFN_vkCmdPipelineBarrier)
			Device()->GetProcAddress("vkCmdPipelineBarrier");
		fClear = (PFN_vkCmdClearColorImage)
			Device()->GetProcAddress("vkCmdClearColorImage");
		return fBarrier != NULL && fClear != NULL ? B_OK : B_ERROR;
	}

	virtual status_t Render(const vulkan_frame& frame)
	{
		VkImageMemoryBarrier barrier = {};
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = frame.swapchain->images[frame.image_index];
		barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.layerCount = 1;
		fBarrier(frame.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);

		VkClearColorValue color = {};
		color.float32[2] = 0.5f + 0.5f * sinf(frame.time / 1000000.0f);
		color.float32[3] = 1;
		fClear(frame.commands, barrier.image, barrier.newLayout, &color, 1,
			&barrier.subresourceRange);

		barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.dstAccessMask = 0;
		barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		fBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1,
			&barrier);

		RequestFrame();
		return B_OK;
	}

private:
	PFN_vkCmdPipelineBarrier	fBarrier;
	PFN_vkCmdClearColorImage	fClear;
};
```

## What the three programs become

- **VulkanTeapot.** Done. The render pass, depth buffer and pipeline stay. `--window` uses `BVulkanView`. `--mailbox` and `--immediate` use `SetPresentMode()`. The default mode without a swapchain, and `--selftest`, do not change.
- **WavePebble 3D.** `FrameScene` and the drawing stay. The world moves in `Render()`. Its MSAA image is made in `SwapchainChanged()`.
- **Doubles, Memory and Sudoku.** `BuildScene()` stays. Its three speeds become `RequestFrame()` and `RequestFrameAt()`, and `ErrorCallback()` starts the drawing with a `BView`.

## Order

1. This document and the headers. Done.
2. The library with both classes, its lines in `docs/LIBR5.md` and the R5Book, and VulkanTeapot on it. Done, on Lavapipe on the host.
3. `BVideoPicture` and `BVideoView`, with MediaPlayer on them. Written, and off by default until the decoder has worked on hardware.
4. WavePebble 3D.
5. Doubles, with Memory and Sudoku.

## Open points

1. **The number of `B_GPU_DEVICE_LOST`.** Haiku keeps everything after `B_ERRORS_END` for programs, so a library should not take a number there. It is `B_DEVICE_ERROR_BASE + 0x800`, inside the range for devices. `strerror()` does not know it.
2. **Turning on every feature.** The other way is that a program says what it needs before the first device is made. Then two parts of one program can want different things, and a video decoder in a plug-in comes too late.
3. **Both images.** Both install it. The kit opens `libvulkan.so` itself, so it can be in the minimum image without Mesa. `InitCheck()` then says that there is no Vulkan.
4. **The queue lock.** FFmpeg 8.1 calls its own lock functions deprecated and points to `VK_KHR_internally_synchronized_queues`. RADV and ANV have it in our Mesa, Lavapipe does not (read, not tried). When every driver has that extension, `LockQueue()` can do nothing. The call stays.
