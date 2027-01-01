/*
 * Copyright 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * View-surface WSI. Lavapipe keeps a CPU image. RADV does not set
 * wants_linear, so the same CPU image parameters ask Mesa for a buffer
 * image (wsi_configure_buffer_image): a device image copied into a
 * host-visible buffer. That buffer is ordinary host-coherent memory.
 * The M6 write-combining boot never passed, so this is not a
 * write-combined mapping, and there is no second mapping.
 * Written from the R5 view-surface specification. No code is taken from
 * haiku-amdgpu, haiku-rpi, or summit.
 *
 * M11 step 3b (docs/APP-SERVER-COMPOSITOR.md, "The WSI"): on RADV the
 * swapchain first tries to share its images with app_server. It is then
 * a WSI_IMAGE_TYPE_DRM swapchain with linear, exportable buffers (the
 * prime path of wsi_common_drm.c). Each buffer's export number and a
 * "free again" semaphore go to app_server once, on the application's own
 * link; a present marks the buffer (BO_PRESENT_MARK through the R5 DRM
 * library) and names the image. When app_server refuses, or on Lavapipe,
 * the copy into a BBitmap below stays.
 */

#define VK_USE_PLATFORM_VIEW_RFIVE 1

#include "wsi_common_private.h"
#include "vk_alloc.h"
#include "vk_device.h"
#include "vk_instance.h"
#include "vk_queue.h"
#include "vulkan/vulkan_r5.h"
// The render node rule for every vendor, installed by the R5 DRM library
// (MIT; docs/GPU-ARCHITECTURE.md, "Finding the render node").
#include <r5/r5_gpu_node.h>
#include "r5_late_picture.h"

#include <driver_settings.h>

#include <Application.h>
#include <Bitmap.h>
#include <FindDirectory.h>
#include <Messenger.h>
#include <Screen.h>
#include <View.h>
#include <Window.h>

#include <AppMisc.h>
#include <AppServerLink.h>
#include <ServerProtocol.h>
#include <R5ServerProtocol.h>

#include <OS.h>
#include <syslog.h>

#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <new>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* The R5 DRM library (distro/graphics/libdrm-r5/r5_translate.h, MIT),
 * linked into RADV. Weak, so a driver without it keeps the copy path. */
extern "C" {
int r5_drm_fd_to_token(int fd, uint8_t token[16], uint32_t *id)
	__attribute__((weak));
int r5_drm_mark_set(uint32_t id) __attribute__((weak));
}

/* Three images: one on screen, one presented and not composed yet, one
 * for the program. app_server holds at most the first two. */
#define R5_SHARE_IMAGES 3u

struct r5_surface {
	VkIcdSurfaceViewRFIVE icd;
	BMessenger window;
	BView *view;
	/* Knows whether the view still exists, without touching it. */
	BMessenger view_target;
	uint32_t width;
	uint32_t height;
	/* The size the program sees; width and height are pixels. */
	uint32_t view_width;
	uint32_t view_height;
	/* app_server's last answer for that size, and when it gave it. */
	uint32_t pixel_width;
	uint32_t pixel_height;
	bigtime_t size_checked;
	/* Atomic: 1 when that answer may be old (app_server's signal, a new
	 * swapchain), so the next look asks again. */
	int32 size_stale;
	bigtime_t refresh;
	BBitmap *view_bitmap;
	pthread_mutex_t bitmap_mu;
	/* app_server refused sharing for this view: the copy path from now. */
	bool no_share;

	r5_surface()
		: window(),
		  view(NULL),
		  view_target(),
		  width(1),
		  height(1),
		  view_width(1),
		  view_height(1),
		  pixel_width(1),
		  pixel_height(1),
		  size_checked(0),
		  size_stale(1),
		  refresh(16667),
		  view_bitmap(NULL),
		  no_share(false)
	{
		icd.base.platform = VK_ICD_WSI_PLATFORM_VIEW_RFIVE;
		icd.view = NULL;
		pthread_mutex_init(&bitmap_mu, NULL);
	}

	~r5_surface()
	{
		pthread_mutex_destroy(&bitmap_mu);
	}
};

struct r5_wsi_slot {
	struct wsi_device *wsi;
	uint64_t graphics;
};

#define R5_MAX_WSI_SLOTS 32

static struct r5_wsi_slot g_slots[R5_MAX_WSI_SLOTS];
static pthread_mutex_t g_slot_mu = PTHREAD_MUTEX_INITIALIZER;

static uint64_t
r5_graphics_for(struct wsi_device *wsi)
{
	uint64_t mask = 0;
	pthread_mutex_lock(&g_slot_mu);
	for (int i = 0; i < R5_MAX_WSI_SLOTS; i++) {
		if (g_slots[i].wsi == wsi)
			mask = g_slots[i].graphics;
	}
	pthread_mutex_unlock(&g_slot_mu);
	return mask;
}

static BBitmap *
r5_view_bitmap(struct r5_surface *surface)
{
	pthread_mutex_lock(&surface->bitmap_mu);
	BBitmap *bitmap = surface->view_bitmap;
	pthread_mutex_unlock(&surface->bitmap_mu);
	return bitmap;
}

static void
r5_set_view_bitmap(struct r5_surface *surface, BBitmap *bitmap)
{
	pthread_mutex_lock(&surface->bitmap_mu);
	surface->view_bitmap = bitmap;
	pthread_mutex_unlock(&surface->bitmap_mu);
}

struct r5_image {
	struct wsi_image base;
	BBitmap *bitmap;
	bool held;
	/* Shared images: the export id for the present mark, the semaphore
	 * app_server releases once it no longer reads the image, and whether
	 * app_server holds the image now. */
	uint32_t export_id;
	sem_id free_sem;
	bool with_server;
	uint64_t presented;
};

struct r5_swapchain {
	struct wsi_swapchain base;
	struct r5_surface *surface;
	struct r5_image *images;
	uint32_t width;
	uint32_t height;
	/* Display scaling (r5_size_changed()): made with the surface's current
	 * extent. size_differs: that extent was out of date already when the
	 * chain was made, so its first present says so. */
	bool native_size;
	bool size_differs;
	pthread_mutex_t mu;
	pthread_cond_t cv;
	pthread_mutex_t present_mu;
	bool out_of_date;
	bool lost;
	bigtime_t refresh;
	bigtime_t last_present;
	bool retrace_failed;
	BScreen *screen;
	/* The image after the last one presented. Zero until the first present. */
	uint32_t next_image;
	/* M11 step 3b: the images are shared with app_server. */
	bool shared;
	int32 view_token;
	int32 share_id;
	uint64_t present_count;
	/* 13 Dec 2026: presents go without a reply once app_server said yes
	 * to AS_R5_SHARE_ASYNC. app_server releases refused_sem when it
	 * refused one; refused is set once the WSI asked why and the answer
	 * makes the chain out of date. */
	bool async;
	sem_id refused_sem;
	bool refused;
	/* #5548 (AS_R5_SHARE_WAKE): app_server releases wake_sem after every
	 * image semaphore of this chain, so an acquire waits for whichever
	 * image comes back first, and changed_sem once the view's size stops
	 * matching the images, so a present needs no window lock. -1 with an
	 * older app_server: the acquire waits on the oldest image and the
	 * present reads the size under the window lock, as before. */
	sem_id wake_sem;
	sem_id changed_sem;
	/* GPU performance round 1, M1 (AS_R5_SHARE_FIFO): app_server queues
	 * this FIFO chain's presents and shows one per refresh, so a present
	 * does not wait for the retrace first. False: r5_fifo_wait(). */
	bool fifo_queue;
	/* #5613: made with VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR. A shared
	 * chain told app_server (AS_R5_SHARE_ALPHA); the copy path makes the
	 * pixels straight and sets R5_VIEW_BITMAP_STRAIGHT_ALPHA. False: the
	 * chain is opaque and every byte goes on as before. */
	bool premultiplied;
	/* gpu_debug (#5548): acquires that had to wait, the longest and the
	 * total wait, per report (syslog every 10 s). */
	uint32_t acquire_waits;
	bigtime_t acquire_wait_max;
	bigtime_t acquire_wait_total;
	bigtime_t acquire_report;
	/* Acquires that wait outside chain->mu; destroy waits for them to
	 * leave before it frees the chain (review, M11 step 3b). */
	int32_t waiters;
	/* #6316, the copy path: the picture that waits for a busy window. */
	struct r5_late_picture late;
};

static void r5_share_off_once(struct r5_surface *surface, const char *reason);

static struct r5_surface *
r5_surface_from_icd(VkIcdSurfaceBase *base)
{
	return reinterpret_cast<struct r5_surface *>(base);
}

static bigtime_t
r5_refresh_period(BWindow *window)
{
	display_mode mode;
	BScreen screen(window);
	if (screen.GetMode(&mode) != B_OK)
		return 16667;
	if (mode.timing.h_total == 0 || mode.timing.v_total == 0
		|| mode.timing.pixel_clock == 0)
		return 16667;
	double lines = (double)mode.timing.h_total * (double)mode.timing.v_total;
	double hz = (mode.timing.pixel_clock * 1000.0) / lines;
	if (hz < 1.0)
		return 16667;
	return (bigtime_t)(1000000.0 / hz);
}

/* B_TIMED_OUT: the window is busy. Another error: it is gone, or the view is
 * not in it any more. */
static status_t
r5_try_window(struct r5_surface *surface, bigtime_t timeout, BWindow **window_out)
{
	status_t status = surface->window.LockTargetWithTimeout(timeout);
	if (status != B_OK)
		return status;
	BLooper *looper = NULL;
	surface->window.Target(&looper);
	BWindow *window = static_cast<BWindow *>(looper);
	if (window == NULL || surface->view == NULL
		|| surface->view_target.Target(NULL) != surface->view
		|| surface->view->Window() != window) {
		if (window != NULL)
			window->Unlock();
		return B_BAD_VALUE;
	}
	*window_out = window;
	return B_OK;
}

static bool
r5_lock_window(struct r5_surface *surface, bigtime_t timeout, BWindow **window_out)
{
	return r5_try_window(surface, timeout, window_out) == B_OK;
}

/* Display scaling (docs/design/SCALING.md): a view's size in the pixels of
 * the screen, so the images are shown 1:1. app_server says it for the size
 * the program sees; at 100 %, and with an app_server without a scale, that
 * is the size itself. The caller has the window locked. */
static void
r5_view_pixels(BView *view, uint32_t *width, uint32_t *height)
{
	if (be_app == NULL || *width == 0 || *height == 0)
		return;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_VIEW_PIXELS);
	link.Attach<int32>(_get_object_token_(view));
	link.Attach<uint32>(*width);
	link.Attach<uint32>(*height);
	int32 code = B_ERROR;
	uint32 pixels_w = 0;
	uint32 pixels_h = 0;
	if (link.FlushWithReply(code) == B_OK && code == B_OK
		&& link.Read<uint32>(&pixels_w) == B_OK
		&& link.Read<uint32>(&pixels_h) == B_OK
		&& pixels_w > 0 && pixels_h > 0) {
		*width = pixels_w;
		*height = pixels_h;
	}
}

/* The view's size as the program sees it, and in pixels. app_server is asked
 * when the view's size changed, after its own signal (changed_sem) and for a
 * new swapchain, and at most once a second otherwise, however often a program
 * presents or asks for the capabilities. The caller has the window locked. */
static void
r5_read_size(struct r5_surface *surface)
{
	BRect bounds = surface->view->Bounds();
	uint32_t live_w = (uint32_t)(bounds.IntegerWidth() + 1);
	uint32_t live_h = (uint32_t)(bounds.IntegerHeight() + 1);
	bigtime_t now = system_time();
	/* cleared before the question: a signal during it counts again */
	bool stale = atomic_get_and_set(&surface->size_stale, 0) != 0;
	if (stale || live_w != surface->view_width
		|| live_h != surface->view_height
		|| now - surface->size_checked >= 1000000) {
		surface->view_width = live_w;
		surface->view_height = live_h;
		surface->size_checked = now;
		r5_view_pixels(surface->view, &live_w, &live_h);
		surface->pixel_width = live_w;
		surface->pixel_height = live_h;
	}
	/* the surface of an empty view is 1x1 */
	surface->width = surface->pixel_width > 0 ? surface->pixel_width : 1;
	surface->height = surface->pixel_height > 0 ? surface->pixel_height : 1;
}

static void
r5_read_extent(struct r5_surface *surface)
{
	BWindow *window = NULL;
	if (!r5_lock_window(surface, surface->refresh, &window))
		return;
	r5_read_size(surface);
	surface->refresh = r5_refresh_period(window);
	window->Unlock();
}

/* #5613: whether app_server knows AS_R5_SHARE_ALPHA and
 * R5_VIEW_BITMAP_STRAIGHT_ALPHA. Asked once per program with view token and
 * share id -1: an app_server that knows the code answers B_BAD_VALUE (no
 * such share) or B_NOT_ALLOWED (no compositor), an older one B_ERROR. Only
 * then does a surface offer the premultiplied swapchain; otherwise it offers
 * the opaque one alone, as before. */
static pthread_once_t gAlphaOnce = PTHREAD_ONCE_INIT;
static bool gAlphaKnown;

static void
r5_ask_alpha(void)
{
	if (be_app == NULL)
		return;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SHARE_ALPHA);
	link.Attach<int32>(-1);
	link.Attach<int32>(-1);
	int32 code = B_ERROR;
	if (link.FlushWithReply(code) == B_OK && code != B_ERROR)
		gAlphaKnown = true;
}

static bool
r5_alpha_known(void)
{
	pthread_once(&gAlphaOnce, r5_ask_alpha);
	return gAlphaKnown;
}

/* #5613: a chain is premultiplied only when it asks for it and the
 * capabilities offered it. Every other value is shown opaque, as every
 * value was before (the WSI never refused one). */
static bool
r5_wants_premultiplied(const VkSwapchainCreateInfoKHR *info)
{
	return info->compositeAlpha == VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR
		&& r5_alpha_known();
}

static void
r5_fill_capabilities(struct r5_surface *surface, VkSurfaceCapabilitiesKHR *caps)
{
	memset(caps, 0, sizeof(*caps));
	caps->minImageCount = 2;
	caps->maxImageCount = 3;
	caps->currentExtent.width = surface->width;
	caps->currentExtent.height = surface->height;
	caps->minImageExtent.width = 1;
	caps->minImageExtent.height = 1;
	caps->maxImageExtent = caps->currentExtent;
	caps->maxImageArrayLayers = 1;
	caps->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	caps->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
	/* #5613: opaque first and always; premultiplied for a program that
	 * asks for it (the glass games), when app_server can show it */
	caps->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	if (r5_alpha_known())
		caps->supportedCompositeAlpha
			|= VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
	caps->supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT
		| VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
}

static pthread_once_t gSettingsOnce = PTHREAD_ONCE_INIT;
// The render node whose driver settings were read (r5_read_settings()).
static char gNode[B_PATH_NAME_LENGTH] = "/dev/gpu/radeon_hd/0";
// M10: -1 when the settings do not name gpu_present. The GPU's
// availability bit then decides (r5_gpu_available).
static int gGpuPresent = -1;
static bool gGpuPresentOff;
static bool gGpuPresentFail;
/* 13 Dec 2026: "gpu_present_async false" keeps every shared swapchain on
 * the present with a reply (AS_R5_SHARE_PRESENT). */
static bool gPresentAsync = true;
/* GPU performance round 1, M1: gpu_fifo_queue in the driver's settings
 * (off by default). */
static bool gFifoQueue;
/* #5548: gpu_debug or gpu_debug_share (the shared-view lines alone, with
 * the async scanout on), as app_server reads them: the acquire's waits in
 * the syslog every 10 s. */
static bool gDebug;
static bool gRefused;

static void
r5_read_settings_once(void)
{
	// #5335: the settings of the driver whose render node programs use
	// (intel_extreme on Intel), radeon_hd when there is none. The one rule
	// of r5_gpu_node.h, shared with app_server, EGL and the R5 DRM library.
	char driver[64];
	r5_gpu_settings_driver(driver, sizeof(driver));
	snprintf(gNode, sizeof(gNode), R5_GPU_NODE_DIR "/%s/0", driver);
	// The computer's driver settings (home layout, 9 Dec 2026), the same
	// file for every person, read with Haiku's own parser as the kernel
	// driver reads it (reuse audit C3, supersedes #5134). A key without a
	// value means true.
	void *settings = load_driver_settings(driver);
	if (settings == NULL) {
		// The old place in /boot/home until R5 2027.1, read only when the
		// computer has no file for this driver (review of #5547).
		char old[B_PATH_NAME_LENGTH];
		snprintf(old, sizeof(old),
			"/boot/home/config/settings/kernel/drivers/%s", driver);
		settings = load_driver_settings(old);
	}
	if (settings == NULL)
		return;
	if (get_driver_parameter(settings, "gpu_present", NULL, "") != NULL)
		gGpuPresent = get_driver_boolean_parameter(settings, "gpu_present",
			false, true) ? 1 : 0;
	gGpuPresentOff = !get_driver_boolean_parameter(settings, "gpu", true, true);
	gGpuPresentFail = get_driver_boolean_parameter(settings, "gpu_present_fail",
		false, true);
	gPresentAsync = get_driver_boolean_parameter(settings, "gpu_present_async",
		true, true);
	gFifoQueue = get_driver_boolean_parameter(settings, "gpu_fifo_queue",
		false, true);
	gDebug = get_driver_boolean_parameter(settings, "gpu_debug", false, true)
		|| get_driver_boolean_parameter(settings, "gpu_debug_share", false,
			true);
	unload_driver_settings(settings);
}

static void
r5_read_settings(void)
{
	pthread_once(&gSettingsOnce, r5_read_settings_once);
}

// R5 GPU interface (r5_gpu.h, MIT): the first 32 bytes of GET_INFO end
// with the capabilities. R5_GPU_CAP_AVAILABLE (8) is set when the four
// checks at boot passed and the GPU was not turned off since.
// noinline: scripts/check-libdrm-symbols.py allows its one ioctl only
// in a function of this name.
__attribute__((noinline)) static bool
r5_gpu_available(void)
{
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
	static int available = -1;
	int cached = __atomic_load_n(&available, __ATOMIC_ACQUIRE);
	if (cached >= 0)
		return cached != 0;
	pthread_mutex_lock(&lock);
	cached = __atomic_load_n(&available, __ATOMIC_RELAXED);
	if (cached >= 0) {
		pthread_mutex_unlock(&lock);
		return cached != 0;
	}
	int value = 0;
	// The node whose settings are in use, not any node (#5335).
	r5_read_settings();
	int fd = open(gNode, O_RDWR | O_CLOEXEC);
	if (fd >= 0) {
		uint32_t info[8];
		memset(info, 0, sizeof(info));
		info[0] = sizeof(info);
		if (ioctl(fd, 30479u, info, sizeof(info)) == 0 && (info[7] & 8u) != 0)
			value = 1;
		close(fd);
	}
	__atomic_store_n(&available, value, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&lock);
	return value != 0;
}

static bool
r5_radv_may_present(void)
{
	r5_read_settings();
	if (gGpuPresentOff || gGpuPresentFail || gGpuPresent == 0)
		return false;
	return gGpuPresent == 1 || r5_gpu_available();
}

static void
r5_log_refuse_once(void)
{
	if (__atomic_exchange_n(&gRefused, true, __ATOMIC_ACQ_REL))
		return;
	syslog(LOG_INFO, "RADV view surface: no, window through Lavapipe");
}

static VkResult
r5_get_support(VkIcdSurfaceBase *icd, struct wsi_device *wsi,
	uint32_t queueFamilyIndex, VkBool32 *supported)
{
	(void)icd;
	uint64_t mask = r5_graphics_for(wsi);
	bool graphics = queueFamilyIndex < 64
		&& (mask & ((uint64_t)1 << queueFamilyIndex)) != 0;
	if (!wsi->sw) {
		if (!r5_radv_may_present()) {
			r5_log_refuse_once();
			*supported = VK_FALSE;
			return VK_SUCCESS;
		}
		*supported = graphics ? VK_TRUE : VK_FALSE;
		return VK_SUCCESS;
	}
	*supported = graphics ? VK_TRUE : VK_FALSE;
	return VK_SUCCESS;
}

static VkResult
r5_get_capabilities2(VkIcdSurfaceBase *icd, struct wsi_device *wsi,
	const void *info_next, VkSurfaceCapabilities2KHR *caps2)
{
	(void)wsi;
	(void)info_next;
	struct r5_surface *surface = r5_surface_from_icd(icd);
	if (surface->window.IsValid())
		r5_read_extent(surface);
	r5_fill_capabilities(surface, &caps2->surfaceCapabilities);
	return VK_SUCCESS;
}

static const VkSurfaceFormatKHR r5_formats[2] = {
	{ VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR },
	{ VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR },
};

static VkResult
r5_get_formats(VkIcdSurfaceBase *icd, struct wsi_device *wsi,
	uint32_t *count, VkSurfaceFormatKHR *formats)
{
	(void)icd;
	(void)wsi;
	if (formats == NULL) {
		*count = 2;
		return VK_SUCCESS;
	}
	uint32_t n = *count < 2 ? *count : 2;
	for (uint32_t i = 0; i < n; i++)
		formats[i] = r5_formats[i];
	*count = n;
	return n < 2 ? VK_INCOMPLETE : VK_SUCCESS;
}

static VkResult
r5_get_formats2(VkIcdSurfaceBase *icd, struct wsi_device *wsi,
	const void *info_next, uint32_t *count, VkSurfaceFormat2KHR *formats)
{
	(void)info_next;
	if (formats == NULL)
		return r5_get_formats(icd, wsi, count, NULL);
	VkSurfaceFormatKHR plain[2];
	uint32_t n = 2;
	VkResult result = r5_get_formats(icd, wsi, &n, plain);
	uint32_t write = *count < n ? *count : n;
	for (uint32_t i = 0; i < write; i++) {
		formats[i].sType = VK_STRUCTURE_TYPE_SURFACE_FORMAT_2_KHR;
		formats[i].pNext = NULL;
		formats[i].surfaceFormat = plain[i];
	}
	*count = write;
	if (result == VK_INCOMPLETE || write < 2)
		return VK_INCOMPLETE;
	return VK_SUCCESS;
}

static const VkPresentModeKHR r5_present_modes[3] = {
	VK_PRESENT_MODE_FIFO_KHR,
	VK_PRESENT_MODE_MAILBOX_KHR,
	VK_PRESENT_MODE_IMMEDIATE_KHR,
};

static VkResult
r5_get_present_modes(VkIcdSurfaceBase *icd, struct wsi_device *wsi,
	uint32_t *count, VkPresentModeKHR *modes)
{
	(void)icd;
	(void)wsi;
	if (modes == NULL) {
		*count = 3;
		return VK_SUCCESS;
	}
	uint32_t n = *count < 3 ? *count : 3;
	for (uint32_t i = 0; i < n; i++)
		modes[i] = r5_present_modes[i];
	*count = n;
	return n < 3 ? VK_INCOMPLETE : VK_SUCCESS;
}

static VkResult
r5_get_present_rectangles(VkIcdSurfaceBase *icd, struct wsi_device *wsi,
	uint32_t *count, VkRect2D *rects)
{
	(void)wsi;
	struct r5_surface *surface = r5_surface_from_icd(icd);
	if (rects == NULL) {
		*count = 1;
		return VK_SUCCESS;
	}
	if (*count < 1) {
		*count = 0;
		return VK_INCOMPLETE;
	}
	rects[0].offset.x = 0;
	rects[0].offset.y = 0;
	rects[0].extent.width = surface->width;
	rects[0].extent.height = surface->height;
	*count = 1;
	return VK_SUCCESS;
}

static void
r5_release_image(struct r5_swapchain *chain, uint32_t index)
{
	pthread_mutex_lock(&chain->mu);
	if (index < chain->base.image_count)
		chain->images[index].held = false;
	pthread_cond_broadcast(&chain->cv);
	pthread_mutex_unlock(&chain->mu);
}

static struct wsi_image *
r5_get_wsi_image(struct wsi_swapchain *wsi_chain, uint32_t image_index)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)wsi_chain;
	return &chain->images[image_index].base;
}

/* app_server refused an asynchronous present when it released
 * refused_sem. Ask once what a present would get now (AS_R5_SHARE_STATUS)
 * and act as on a refused present with a reply: B_BAD_VALUE (a newer
 * swapchain) makes the chain out of date, anything else also sends the
 * next swapchain to the copy path. B_OK (the compositor came back) carries
 * on; app_server gave the image back. True when the chain is out of date.
 * Called without chain->mu. */
static bool
r5_check_refused(struct r5_swapchain *chain)
{
	if (!chain->async || chain->refused_sem < 0)
		return false;
	if (acquire_sem_etc(chain->refused_sem, 1, B_RELATIVE_TIMEOUT, 0) != B_OK)
		return false;
	int32 more = 0;
	if (get_sem_count(chain->refused_sem, &more) == B_OK && more > 0)
		acquire_sem_etc(chain->refused_sem, more, B_RELATIVE_TIMEOUT, 0);
	int32 code = B_ERROR;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SHARE_STATUS);
	link.Attach<int32>(chain->view_token);
	link.Attach<int32>(chain->share_id);
	if (link.FlushWithReply(code) != B_OK)
		code = B_ERROR;
	if (code == B_OK)
		return false;
	pthread_mutex_lock(&chain->mu);
	if (code != B_BAD_VALUE)
		r5_share_off_once(chain->surface, "present refused");
	chain->out_of_date = true;
	chain->refused = true;
	pthread_cond_broadcast(&chain->cv);
	pthread_mutex_unlock(&chain->mu);
	return true;
}

/* gpu_debug (#5548): an acquire that waited this long. chain->mu held. */
static void
r5_acquire_waited(struct r5_swapchain *chain, bigtime_t waited)
{
	chain->acquire_waits++;
	chain->acquire_wait_total += waited;
	if (waited > chain->acquire_wait_max)
		chain->acquire_wait_max = waited;
	bigtime_t now = system_time();
	if (chain->acquire_report == 0)
		chain->acquire_report = now;
	if (now - chain->acquire_report < 10000000)
		return;
	syslog(LOG_INFO, "r5 wsi: acquire waits %u, average %lld us, max %lld us"
		" (%s, wake %s, %u images)", chain->acquire_waits,
		(long long)(chain->acquire_wait_total / chain->acquire_waits),
		(long long)chain->acquire_wait_max,
		chain->base.present_mode == VK_PRESENT_MODE_FIFO_KHR
			? (chain->fifo_queue ? "fifo queued" : "fifo") : "no v-sync",
		chain->wake_sem >= 0 ? "any" : "oldest",
		chain->base.image_count);
	chain->acquire_waits = 0;
	chain->acquire_wait_total = 0;
	chain->acquire_wait_max = 0;
	chain->acquire_report = now;
}

/* A shared image is free when app_server released its semaphore. The
 * wait is the program's own timeout; nothing in that time is VK_TIMEOUT,
 * as the Vulkan specification says and as the copy path does (decided in
 * step 3b). A semaphore that is gone makes the surface lost. */
static VkResult
r5_acquire_shared(struct r5_swapchain *chain,
	const VkAcquireNextImageInfoKHR *info, uint32_t *image_index)
{
	bigtime_t deadline = 0;
	bool forever = info->timeout == UINT64_MAX;
	if (!forever && info->timeout != 0)
		deadline = system_time() + (bigtime_t)(info->timeout / 1000);

	pthread_mutex_lock(&chain->mu);
	bigtime_t waitStart = 0;
	for (;;) {
		if (chain->lost) {
			pthread_mutex_unlock(&chain->mu);
			return VK_ERROR_SURFACE_LOST_KHR;
		}
		/* A refused present may have left an image app_server never
		 * gives back; the program makes a new swapchain. */
		if (chain->refused) {
			pthread_mutex_unlock(&chain->mu);
			return VK_ERROR_OUT_OF_DATE_KHR;
		}
		/* #5548: what the wake semaphore counted so far is seen by the
		 * look at every image below; app_server releases an image's own
		 * semaphore before the wake semaphore. */
		if (chain->wake_sem >= 0) {
			int32 woken = 0;
			if (get_sem_count(chain->wake_sem, &woken) == B_OK && woken > 0)
				acquire_sem_etc(chain->wake_sem, woken, B_RELATIVE_TIMEOUT, 0);
		}
		uint32_t count = chain->base.image_count;
		uint32_t start = chain->next_image;
		for (uint32_t n = 0; n < count; n++) {
			uint32_t i = (start + n) % count;
			if (chain->images[i].held || chain->images[i].with_server)
				continue;
			chain->images[i].held = true;
			*image_index = i;
			if (waitStart != 0 && gDebug)
				r5_acquire_waited(chain, system_time() - waitStart);
			pthread_mutex_unlock(&chain->mu);
			return VK_SUCCESS;
		}
		/* app_server gives an image back when it leaves its current or
		 * pending place, which is not always the oldest one (a pending
		 * image that is overtaken goes back once its copy is done). So
		 * every image it holds is tried without waiting first; only then
		 * is the wake semaphore (#5548), or with an older app_server the
		 * oldest image, waited on for at most one refresh period, and all
		 * are tried again. */
		struct r5_image *oldest = NULL;
		bool freed = false;
		for (uint32_t i = 0; i < count; i++) {
			struct r5_image *image = &chain->images[i];
			if (!image->with_server || image->held)
				continue;
			status_t got = acquire_sem_etc(image->free_sem, 1,
				B_RELATIVE_TIMEOUT, 0);
			if (got == B_OK) {
				image->with_server = false;
				freed = true;
			} else if (got != B_WOULD_BLOCK && got != B_TIMED_OUT
				&& got != B_INTERRUPTED)
				chain->lost = true;
			else if (oldest == NULL || image->presented < oldest->presented)
				oldest = image;
		}
		if (freed || chain->lost)
			continue;
		if (info->timeout == 0) {
			pthread_mutex_unlock(&chain->mu);
			return VK_TIMEOUT;
		}
		if (oldest == NULL) {
			/* Every image is held by the program (none with app_server).
			 * Wait on chain->cv until another thread presents or releases
			 * an image, or the swapchain ends (#5634). */
			if (waitStart == 0)
				waitStart = system_time();
			struct timespec ts;
			if (!forever) {
				bigtime_t left = deadline - system_time();
				if (left <= 0) {
					pthread_mutex_unlock(&chain->mu);
					return VK_TIMEOUT;
				}
				clock_gettime(CLOCK_REALTIME, &ts);
				ts.tv_sec += left / 1000000;
				ts.tv_nsec += (left % 1000000) * 1000;
				if (ts.tv_nsec >= 1000000000L) {
					ts.tv_sec++;
					ts.tv_nsec -= 1000000000L;
				}
			}
			chain->waiters++;
			int wait = forever
				? pthread_cond_wait(&chain->cv, &chain->mu)
				: pthread_cond_timedwait(&chain->cv, &chain->mu, &ts);
			chain->waiters--;
			pthread_cond_broadcast(&chain->cv);
			if (wait == ETIMEDOUT && !forever && !chain->lost
				&& !chain->refused) {
				pthread_mutex_unlock(&chain->mu);
				return VK_TIMEOUT;
			}
			continue;
		}
		bool wake = chain->wake_sem >= 0;
		sem_id sem = wake ? chain->wake_sem : oldest->free_sem;
		bigtime_t slice = chain->refresh > 0 ? chain->refresh : 16667;
		if (waitStart == 0)
			waitStart = system_time();
		if (!forever) {
			bigtime_t left = deadline - system_time();
			if (left <= 0) {
				pthread_mutex_unlock(&chain->mu);
				return VK_TIMEOUT;
			}
			if (left < slice)
				slice = left;
		}
		chain->waiters++;
		pthread_mutex_unlock(&chain->mu);
		status_t got = acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT, slice);
		/* Still a waiter, so destroy waits: a refusal is noticed within
		 * one slice even when no image comes back. */
		if (got != B_OK)
			r5_check_refused(chain);
		pthread_mutex_lock(&chain->mu);
		chain->waiters--;
		pthread_cond_broadcast(&chain->cv);
		if (chain->lost)
			continue;
		if (got == B_OK) {
			/* the wake semaphore: look at every image again */
			if (!wake)
				oldest->with_server = false;
			continue;
		}
		if (got == B_TIMED_OUT || got == B_WOULD_BLOCK
			|| got == B_INTERRUPTED)
			continue;
		chain->lost = true;
	}
}

static VkResult
r5_acquire_next_image(struct wsi_swapchain *wsi_chain,
	const VkAcquireNextImageInfoKHR *info, uint32_t *image_index)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)wsi_chain;
	if (chain->shared)
		return r5_acquire_shared(chain, info, image_index);
	struct timespec deadline;
	bool timed = info->timeout != UINT64_MAX;
	if (timed && info->timeout != 0) {
		clock_gettime(CLOCK_REALTIME, &deadline);
		deadline.tv_sec += info->timeout / 1000000000ull;
		deadline.tv_nsec += info->timeout % 1000000000ull;
		if (deadline.tv_nsec >= 1000000000L) {
			deadline.tv_sec++;
			deadline.tv_nsec -= 1000000000L;
		}
	}

	pthread_mutex_lock(&chain->mu);
	for (;;) {
		if (chain->lost) {
			pthread_mutex_unlock(&chain->mu);
			return VK_ERROR_SURFACE_LOST_KHR;
		}
		uint32_t count = chain->base.image_count;
		uint32_t start = chain->next_image;
		for (uint32_t n = 0; n < count; n++) {
			uint32_t i = (start + n) % count;
			if (chain->images[i].held)
				continue;
			/* Still on screen. The next present must not write this bitmap. */
			if (chain->images[i].bitmap != NULL
				&& chain->images[i].bitmap == r5_view_bitmap(chain->surface))
				continue;
			chain->images[i].held = true;
			*image_index = i;
			pthread_mutex_unlock(&chain->mu);
			return VK_SUCCESS;
		}
		/* A picture that waits for the window has to make place: the
		 * program draws a newer one. The window's thread can be waiting
		 * for this one, so this does not wait for the window. */
		int32_t late = r5_late_take(&chain->late);
		if (late >= 0) {
			*image_index = (uint32_t)late;
			pthread_mutex_unlock(&chain->mu);
			return VK_SUCCESS;
		}
		if (info->timeout == 0) {
			pthread_mutex_unlock(&chain->mu);
			return VK_TIMEOUT;
		}
		int wait;
		if (!timed)
			wait = pthread_cond_wait(&chain->cv, &chain->mu);
		else
			wait = pthread_cond_timedwait(&chain->cv, &chain->mu, &deadline);
		if (wait != 0) {
			pthread_mutex_unlock(&chain->mu);
			return VK_TIMEOUT;
		}
	}
}

static VkResult
r5_release_images(struct wsi_swapchain *wsi_chain, uint32_t count,
	const uint32_t *indices)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)wsi_chain;
	pthread_mutex_lock(&chain->mu);
	for (uint32_t i = 0; i < count; i++) {
		uint32_t index = indices[i];
		if (index < chain->base.image_count)
			chain->images[index].held = false;
	}
	pthread_cond_broadcast(&chain->cv);
	pthread_mutex_unlock(&chain->mu);
	return VK_SUCCESS;
}

/* #5613: one row of premultiplied B, G, R, A words made straight, as
 * app_server's B_ALPHA_COMPOSITE reads a B_RGBA32 bitmap. A pixel with
 * alpha 0 shows nothing; one with alpha 255 is copied. */
static void
r5_straight_row(const uint8_t *src, uint8_t *dst, uint32_t width)
{
	for (uint32_t x = 0; x < width; x++, src += 4, dst += 4) {
		uint32_t alpha = src[3];
		if (alpha == 255) {
			memcpy(dst, src, 4);
			continue;
		}
		if (alpha == 0) {
			memset(dst, 0, 4);
			continue;
		}
		for (int c = 0; c < 3; c++) {
			uint32_t value = (src[c] * 255u + alpha / 2) / alpha;
			dst[c] = (uint8_t)(value > 255 ? 255 : value);
		}
		dst[3] = (uint8_t)alpha;
	}
}

static void
r5_copy_rows(struct wsi_image *image, BBitmap *bitmap, uint32_t width,
	uint32_t height, bool premultiplied)
{
	uint8_t *src = (uint8_t *)image->cpu_map;
	uint8_t *dst = (uint8_t *)bitmap->Bits();
	uint32_t src_pitch = image->row_pitches[0];
	uint32_t dst_pitch = (uint32_t)bitmap->BytesPerRow();
	uint32_t row = width * 4;
	if (src_pitch == 0)
		src_pitch = row;
	if (premultiplied) {
		for (uint32_t y = 0; y < height; y++)
			r5_straight_row(src + y * src_pitch, dst + y * dst_pitch, width);
		return;
	}
	if (src_pitch == row && dst_pitch == row) {
		memcpy(dst, src, (size_t)row * height);
		return;
	}
	for (uint32_t y = 0; y < height; y++)
		memcpy(dst + y * dst_pitch, src + y * src_pitch, row);
}

static void
r5_fifo_wait(struct r5_swapchain *chain, BWindow *window)
{
	if (chain->retrace_failed) {
		bigtime_t now = system_time();
		if (chain->last_present != 0) {
			bigtime_t elapsed = now - chain->last_present;
			if (elapsed < chain->refresh)
				snooze(chain->refresh - elapsed);
		}
		chain->last_present = system_time();
		return;
	}
	if (chain->screen == NULL)
		chain->screen = new (std::nothrow) BScreen(window);
	/* Two periods: a retrace that comes a little late is still a retrace.
	 * Only a screen without one (B_UNSUPPORTED) moves to the clock; a
	 * timeout does not, as in app_server's Compositor::_WaitRetrace(). */
	status_t status = chain->screen != NULL
		? chain->screen->WaitForRetrace(chain->refresh * 2) : B_NO_MEMORY;
	if (status != B_OK && status != B_TIMED_OUT) {
		chain->retrace_failed = true;
		delete chain->screen;
		chain->screen = NULL;
	}
	chain->last_present = system_time();
}

/* Whether the view has another size than the images. A chain made with the
 * size of the surface follows it; one a program made with the size it sees
 * is enlarged by app_server and stays as it is. The caller has the window
 * locked. */
static bool
r5_size_changed(struct r5_swapchain *chain)
{
	struct r5_surface *surface = chain->surface;
	BRect bounds = surface->view->Bounds();
	if (!chain->native_size
		&& (uint32_t)(bounds.IntegerWidth() + 1) == chain->width
		&& (uint32_t)(bounds.IntegerHeight() + 1) == chain->height)
		return false;
	r5_read_size(surface);
	return surface->pixel_width != chain->width
		|| surface->pixel_height != chain->height;
}

/* A shared present. Mesa submitted the copy into the linear buffer
 * before this call, so the mark (the file's last submit) covers the
 * frame. app_server shows it once the ring has passed that number. */
static VkResult
r5_present_shared(struct r5_swapchain *chain, uint32_t image_index)
{
	struct r5_surface *surface = chain->surface;
	struct r5_image *image = &chain->images[image_index];

	/* An earlier present without a reply was refused. */
	if (r5_check_refused(chain)) {
		r5_release_image(chain, image_index);
		return VK_ERROR_OUT_OF_DATE_KHR;
	}

	BWindow *window = NULL;
	/* M1: a chain app_server queues for needs no retrace wait. */
	bool fifo = chain->base.present_mode == VK_PRESENT_MODE_FIFO_KHR
		&& !chain->fifo_queue;
	bool mismatch = false;
	/* #5548, fix 4: app_server tells a new view size on changed_sem, so
	 * the window is locked only with an older app_server, or once for
	 * FIFO to find the window's screen. queue_present checked that the
	 * window is still there; a share that app_server ended is refused. */
	if (chain->changed_sem >= 0
		&& !(fifo && chain->screen == NULL && !chain->retrace_failed)) {
		mismatch = chain->size_differs;
		if (acquire_sem_etc(chain->changed_sem, 1, B_RELATIVE_TIMEOUT, 0)
				== B_OK) {
			/* the program asks for the size next: not the answer kept */
			atomic_set(&surface->size_stale, 1);
			mismatch = true;
		}
	} else {
		status_t locked = r5_try_window(surface, chain->refresh, &window);
		if (locked == B_OK) {
			mismatch = r5_size_changed(chain);
			/* WaitForRetrace can need the window thread. Do not hold its
			 * lock. */
			window->Unlock();
		} else if (locked == B_TIMED_OUT) {
			/* A busy window. app_server shows the image without it, so
			 * this one goes without the wait for the retrace, and the
			 * next present looks at the size (#6316). */
			mismatch = chain->size_differs;
			fifo = false;
		} else {
			if (!surface->window.IsValid()) {
				pthread_mutex_lock(&chain->mu);
				chain->lost = true;
				pthread_mutex_unlock(&chain->mu);
				r5_release_image(chain, image_index);
				return VK_ERROR_SURFACE_LOST_KHR;
			}
			r5_release_image(chain, image_index);
			return VK_SUCCESS;
		}
	}
	if (fifo)
		r5_fifo_wait(chain, window);

	status_t code = B_ERROR;
	if (r5_drm_mark_set != NULL && r5_drm_mark_set(image->export_id) == 0) {
		BPrivate::AppServerLink link;
		if (chain->async) {
			/* No reply: a refusal comes back on refused_sem, and
			 * app_server then gives this image back. */
			link.StartMessage(AS_R5_SHARE_PRESENT_ASYNC);
			link.Attach<int32>(chain->view_token);
			link.Attach<int32>(chain->share_id);
			link.Attach<uint32>(image_index);
			link.Attach<int32>(chain->refused_sem);
			code = link.Flush() == B_OK ? B_OK : B_ERROR;
		} else {
			link.StartMessage(AS_R5_SHARE_PRESENT);
			link.Attach<int32>(chain->view_token);
			link.Attach<int32>(chain->share_id);
			link.Attach<uint32>(image_index);
			if (link.FlushWithReply(code) != B_OK)
				code = B_ERROR;
		}
	}
	pthread_mutex_lock(&chain->mu);
	if (code != B_OK) {
		/* B_BAD_VALUE: this swapchain is not the view's one any more (a
		 * newer one replaced it after a resize); the new one shares.
		 * Anything else: app_server stopped taking this view's images (a
		 * reset, the CPU mode, a lost import), and a new swapchain takes
		 * the copy path. */
		if (code != B_BAD_VALUE)
			r5_share_off_once(surface, "present refused");
		chain->out_of_date = true;
		image->held = false;
		pthread_cond_broadcast(&chain->cv);
		pthread_mutex_unlock(&chain->mu);
		return VK_ERROR_OUT_OF_DATE_KHR;
	}
	image->with_server = true;
	image->presented = ++chain->present_count;
	image->held = false;
	chain->next_image = (image_index + 1) % chain->base.image_count;
	pthread_cond_broadcast(&chain->cv);
	if (mismatch)
		chain->out_of_date = true;
	pthread_mutex_unlock(&chain->mu);
	return mismatch ? VK_SUBOPTIMAL_KHR : VK_SUCCESS;
}

/* Copy path: the image's bitmap is on the view from now. The caller has the
 * window locked. */
static void
r5_show_image(struct r5_swapchain *chain, uint32_t image_index, BWindow *window)
{
	struct r5_surface *surface = chain->surface;
	BBitmap *bitmap = chain->images[image_index].bitmap;
	/* #5613: a premultiplied chain's pixels, now straight, lie over the
	 * view's colour (its glass on a glass view) */
	surface->view->SetViewBitmap(bitmap, bitmap->Bounds(),
		surface->view->Bounds(), B_FOLLOW_ALL,
		chain->premultiplied ? (uint32)R5_VIEW_BITMAP_STRAIGHT_ALPHA : 0);
	surface->view->Invalidate();
	r5_set_view_bitmap(surface, bitmap);
	pthread_mutex_lock(&chain->mu);
	chain->next_image = (image_index + 1) % chain->base.image_count;
	pthread_mutex_unlock(&chain->mu);
	/* Flush asynchronously instead of Sync() so the render thread does not
	 * block on a round-trip IPC to app_server; r5_acquire_next_image keeps
	 * the currently shown bitmap untouched until replaced. */
	window->Flush();
}

static enum r5_late_window
r5_late_lock(void *cookie)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)cookie;
	BWindow *window;
	status_t status = r5_try_window(chain->surface, chain->refresh, &window);
	if (status == B_OK)
		return R5_LATE_LOCKED;
	return status == B_TIMED_OUT ? R5_LATE_BUSY : R5_LATE_GONE;
}

static void
r5_late_unlock(void *cookie)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)cookie;
	chain->surface->view->Window()->Unlock();
}

static void
r5_late_show(void *cookie, uint32_t image_index)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)cookie;
	r5_show_image(chain, image_index, chain->surface->view->Window());
}

static void
r5_late_release(void *cookie, uint32_t image_index)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)cookie;
	chain->images[image_index].held = false;
	pthread_cond_broadcast(&chain->cv);
}

static const struct r5_late_ops r5_late_calls = {
	r5_late_lock,
	r5_late_unlock,
	r5_late_show,
	r5_late_release
};

static VkResult
r5_queue_present(struct wsi_swapchain *wsi_chain, uint32_t image_index,
	uint64_t present_id, const VkPresentRegionKHR *damage)
{
	(void)present_id;
	(void)damage;
	struct r5_swapchain *chain = (struct r5_swapchain *)wsi_chain;
	struct r5_surface *surface = chain->surface;
	struct r5_image *image = &chain->images[image_index];

	pthread_mutex_lock(&chain->present_mu);

	pthread_mutex_lock(&chain->mu);
	bool lost = chain->lost || !surface->window.IsValid();
	bool later = chain->out_of_date;
	pthread_mutex_unlock(&chain->mu);
	if (lost) {
		pthread_mutex_lock(&chain->mu);
		chain->lost = true;
		pthread_mutex_unlock(&chain->mu);
		r5_release_image(chain, image_index);
		pthread_mutex_unlock(&chain->present_mu);
		return VK_ERROR_SURFACE_LOST_KHR;
	}
	if (later) {
		r5_release_image(chain, image_index);
		pthread_mutex_unlock(&chain->present_mu);
		return VK_ERROR_OUT_OF_DATE_KHR;
	}

	if (chain->shared) {
		VkResult shared = r5_present_shared(chain, image_index);
		pthread_mutex_unlock(&chain->present_mu);
		return shared;
	}

	if (image->base.cpu_map == NULL || image->bitmap == NULL) {
		r5_release_image(chain, image_index);
		pthread_mutex_unlock(&chain->present_mu);
		return VK_ERROR_SURFACE_LOST_KHR;
	}

	/*
	 * The bitmap on the view is the one app_server is reading. Copying into
	 * it would replace the frame that is still on screen.
	 */
	BBitmap *showing = r5_view_bitmap(surface);
	assert(image->bitmap != showing);
	if (image->bitmap == showing) {
		r5_release_image(chain, image_index);
		pthread_mutex_unlock(&chain->present_mu);
		return VK_SUCCESS;
	}

	/*
	 * RADV's blit runs on its own queue. The graphics-queue fence does not
	 * cover it, and Mesa waits that fence only for a software device.
	 * Wait for the blit queue before reading the host-visible buffer.
	 */
	if (chain->base.blit.type == WSI_SWAPCHAIN_BUFFER_BLIT
		&& chain->base.blit.queue != NULL) {
		VK_FROM_HANDLE(vk_device, vkdev, chain->base.device);
		VkResult waited = vkdev->dispatch_table.QueueWaitIdle(
			vk_queue_to_handle(chain->base.blit.queue));
		if (waited != VK_SUCCESS) {
			r5_release_image(chain, image_index);
			pthread_mutex_unlock(&chain->present_mu);
			return waited;
		}
	}

	/*
	 * Without a separate blit queue (RADV with no SDMA queue, or
	 * RADV_DEBUG=nodmablit) the blit runs on the program's own queue in the
	 * submit that signals the per-image fence. Mesa waits that fence only
	 * for a software device, so wait for it here, bounded to one second,
	 * before reading the host-visible buffer.
	 */
	if (chain->base.blit.type == WSI_SWAPCHAIN_BUFFER_BLIT
		&& chain->base.blit.queue == NULL && !chain->base.wsi->sw
		&& chain->base.fences[image_index] != VK_NULL_HANDLE) {
		VkResult waited = chain->base.wsi->WaitForFences(chain->base.device,
			1, &chain->base.fences[image_index], VK_TRUE, 1000000000ull);
		if (waited != VK_SUCCESS) {
			r5_release_image(chain, image_index);
			pthread_mutex_unlock(&chain->present_mu);
			return waited == VK_TIMEOUT ? VK_ERROR_DEVICE_LOST : waited;
		}
	}

	r5_copy_rows(&image->base, image->bitmap, chain->width, chain->height,
		chain->premultiplied);

	/* For FIFO, wait for retrace before locking the window so we only lock
	 * BWindow once per present. */
	if (chain->base.present_mode == VK_PRESENT_MODE_FIFO_KHR) {
		if (chain->screen == NULL)
			chain->screen = new (std::nothrow) BScreen(B_MAIN_SCREEN_ID);
		r5_fifo_wait(chain, NULL);
	}

	BWindow *window = NULL;
	if (!r5_lock_window(surface, chain->refresh, &window)) {
		bool gone = !surface->window.IsValid();
		if (gone) {
			pthread_mutex_lock(&chain->mu);
			chain->lost = true;
			pthread_mutex_unlock(&chain->mu);
			r5_release_image(chain, image_index);
			pthread_mutex_unlock(&chain->present_mu);
			return VK_ERROR_SURFACE_LOST_KHR;
		}
		/* The window was busy for a whole frame. The picture is shown as
		 * soon as it is free (#6316). An acquire that waits can take it
		 * back, so it has to look again. */
		int error = r5_late_keep(&chain->late, image_index);
		if (error != 0)
			r5_release_image(chain, image_index);
		else {
			pthread_mutex_lock(&chain->mu);
			pthread_cond_broadcast(&chain->cv);
			pthread_mutex_unlock(&chain->mu);
		}
		pthread_mutex_unlock(&chain->present_mu);
		if (error == ECANCELED)
			return VK_ERROR_OUT_OF_DATE_KHR;
		return error == 0 ? VK_SUCCESS : VK_ERROR_OUT_OF_HOST_MEMORY;
	}

	bool mismatch = r5_size_changed(chain);
	pthread_mutex_lock(&chain->mu);
	bool already = chain->out_of_date;
	pthread_mutex_unlock(&chain->mu);
	if (already) {
		window->Unlock();
		r5_release_image(chain, image_index);
		pthread_mutex_unlock(&chain->present_mu);
		return VK_ERROR_OUT_OF_DATE_KHR;
	}

	r5_show_image(chain, image_index, window);
	/* An older picture that still waited must not come after this one. */
	pthread_mutex_lock(&chain->mu);
	int32_t older = r5_late_take(&chain->late);
	if (older >= 0)
		r5_late_release(chain, (uint32_t)older);
	pthread_mutex_unlock(&chain->mu);
	window->Unlock();

	r5_release_image(chain, image_index);
	pthread_mutex_unlock(&chain->present_mu);

	if (mismatch) {
		pthread_mutex_lock(&chain->mu);
		chain->out_of_date = true;
		pthread_mutex_unlock(&chain->mu);
		return VK_SUBOPTIMAL_KHR;
	}
	return VK_SUCCESS;
}

static VkResult
r5_swapchain_destroy(struct wsi_swapchain *wsi_chain,
	const VkAllocationCallbacks *allocator)
{
	struct r5_swapchain *chain = (struct r5_swapchain *)wsi_chain;
	struct r5_surface *surface = chain->surface;

	/* The view's bitmap does not change any more after this. */
	r5_late_finish(&chain->late);

	if (chain->shared) {
		/* An acquire still waiting on one of the semaphores wakes when
		 * they are deleted and sees the chain lost; one waiting on
		 * chain->cv (all images held) wakes on broadcast. The chain is
		 * freed only after it has left. */
		pthread_mutex_lock(&chain->mu);
		chain->lost = true;
		pthread_cond_broadcast(&chain->cv);
		pthread_mutex_unlock(&chain->mu);
	}
	if (chain->shared && chain->share_id > 0) {
		/* app_server stops releasing these semaphores before it replies,
		 * and closes its imports after its next fence. */
		BPrivate::AppServerLink link;
		link.StartMessage(AS_R5_SHARE_END);
		link.Attach<int32>(chain->view_token);
		link.Attach<int32>(chain->share_id);
		int32 code;
		link.FlushWithReply(code);
	}
	for (uint32_t i = 0; chain->shared && i < chain->base.image_count; i++) {
		if (chain->images[i].free_sem >= 0)
			delete_sem(chain->images[i].free_sem);
		chain->images[i].free_sem = -1;
	}
	if (chain->shared && chain->refused_sem >= 0) {
		delete_sem(chain->refused_sem);
		chain->refused_sem = -1;
	}
	if (chain->shared && chain->wake_sem >= 0) {
		delete_sem(chain->wake_sem);
		chain->wake_sem = -1;
	}
	if (chain->shared && chain->changed_sem >= 0) {
		delete_sem(chain->changed_sem);
		chain->changed_sem = -1;
	}
	if (chain->shared) {
		pthread_mutex_lock(&chain->mu);
		while (chain->waiters > 0)
			pthread_cond_wait(&chain->cv, &chain->mu);
		pthread_mutex_unlock(&chain->mu);
	}

	BBitmap *showing = r5_view_bitmap(surface);
	bool ours = false;
	for (uint32_t i = 0; i < chain->base.image_count; i++) {
		if (chain->images[i].bitmap != NULL && chain->images[i].bitmap == showing)
			ours = true;
	}
	BWindow *window = NULL;
	if (ours && r5_lock_window(surface, chain->refresh, &window)) {
		surface->view->ClearViewBitmap();
		r5_set_view_bitmap(surface, NULL);
		window->Unlock();
	}

	for (uint32_t i = 0; i < chain->base.image_count; i++) {
		if (chain->images[i].base.image != VK_NULL_HANDLE)
			wsi_destroy_image(&chain->base, &chain->images[i].base);
		delete chain->images[i].bitmap;
		chain->images[i].bitmap = NULL;
	}

	delete chain->screen;
	chain->screen = NULL;

	pthread_mutex_destroy(&chain->mu);
	pthread_cond_destroy(&chain->cv);
	pthread_mutex_destroy(&chain->present_mu);
	wsi_swapchain_finish(&chain->base);
	vk_free(allocator, chain->images);
	vk_free(allocator, chain);
	return VK_SUCCESS;
}

static void
r5_share_off_once(struct r5_surface *surface, const char *reason)
{
	if (surface->no_share)
		return;
	surface->no_share = true;
	syslog(LOG_INFO, "r5 wsi: zero-copy off: %s", reason);
}

/* Tells app_server that this view's swapchain does not share (Lavapipe
 * has no render node). app_server logs it once per window. */
static void
r5_share_decline(struct r5_surface *surface)
{
	if (be_app == NULL || surface->no_share)
		return;
	surface->no_share = true;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SHARE_IMAGES);
	link.Attach<int32>(_get_object_token_(surface->view));
	link.Attach<uint32>(0);
	int32 code;
	link.FlushWithReply(code);
}

/* The shared swapchain. VK_SUCCESS with *out set, or an error after
 * which the caller makes the copy swapchain. */
static VkResult
r5_create_shared(struct r5_surface *surface, VkDevice device,
	struct wsi_device *wsi_device, const VkSwapchainCreateInfoKHR *info,
	const VkAllocationCallbacks *allocator, bool native_size, bool size_differs,
	struct wsi_swapchain **out)
{
	if (be_app == NULL || r5_drm_fd_to_token == NULL
		|| r5_drm_mark_set == NULL) {
		r5_share_off_once(surface, "no r5 library");
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	uint32_t count = R5_SHARE_IMAGES;
	if (info->minImageCount > count) {
		static bool sLogged;
		if (!sLogged) {
			sLogged = true;
			syslog(LOG_INFO, "r5 wsi: zero-copy off: %u images asked",
				info->minImageCount);
		}
		return VK_ERROR_INITIALIZATION_FAILED;
	}

	struct r5_swapchain *chain = (struct r5_swapchain *)vk_zalloc(allocator,
		sizeof(*chain), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
	if (chain == NULL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;

	/* Not the same GPU as far as Mesa knows: that gives a buffer blit
	 * into a linear buffer that is exported (wsi_configure_prime_image).
	 * No modifiers, no explicit sync; the mark is the sync. */
	struct wsi_drm_image_params params = {};
	params.base.image_type = WSI_IMAGE_TYPE_DRM;
	params.same_gpu = false;
	params.explicit_sync = false;
	VkResult result = wsi_swapchain_init(wsi_device, &chain->base, device,
		info, &params.base, allocator);
	if (result != VK_SUCCESS) {
		vk_free(allocator, chain);
		r5_share_off_once(surface, "swapchain");
		return result;
	}
	chain->images = (struct r5_image *)vk_zalloc(allocator,
		sizeof(chain->images[0]) * count, 8,
		VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
	if (chain->images == NULL) {
		wsi_swapchain_finish(&chain->base);
		vk_free(allocator, chain);
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	for (uint32_t i = 0; i < count; i++)
		chain->images[i].free_sem = -1;
	chain->refused_sem = -1;
	chain->wake_sem = -1;
	chain->changed_sem = -1;

	chain->surface = surface;
	chain->width = info->imageExtent.width;
	chain->height = info->imageExtent.height;
	chain->native_size = native_size;
	chain->size_differs = size_differs;
	chain->refresh = surface->refresh;
	chain->shared = true;
	chain->view_token = _get_object_token_(surface->view);
	pthread_mutex_init(&chain->mu, NULL);
	pthread_cond_init(&chain->cv, NULL);
	pthread_mutex_init(&chain->present_mu, NULL);
	r5_late_init(&chain->late, &r5_late_calls, chain, &chain->mu);
	chain->base.destroy = r5_swapchain_destroy;
	chain->base.get_wsi_image = r5_get_wsi_image;
	chain->base.acquire_next_image = r5_acquire_next_image;
	chain->base.release_images = r5_release_images;
	chain->base.queue_present = r5_queue_present;
	chain->base.present_mode = info->presentMode;
	chain->base.image_count = count;

	uint8_t tokens[R5_SHARE_IMAGES][16];
	const char *reason = NULL;
	for (uint32_t i = 0; i < count && reason == NULL; i++) {
		struct r5_image *image = &chain->images[i];
		result = wsi_create_image(&chain->base, &chain->base.image_info,
			&image->base);
		if (result != VK_SUCCESS) {
			chain->base.image_count = i;
			reason = "image";
			break;
		}
		if (image->base.dma_buf_fd < 0
			|| r5_drm_fd_to_token(image->base.dma_buf_fd, tokens[i],
				&image->export_id) != 0)
			reason = "export";
		image->free_sem = create_sem(0, "r5 wsi free");
		if (image->free_sem < 0)
			reason = "semaphore";
	}

	int32 code = B_ERROR;
	if (reason == NULL) {
		BPrivate::AppServerLink link;
		link.StartMessage(AS_R5_SHARE_IMAGES);
		link.Attach<int32>(chain->view_token);
		link.Attach<uint32>(count);
		for (uint32_t i = 0; i < count; i++) {
			struct r5_image *image = &chain->images[i];
			link.Attach(tokens[i], sizeof(tokens[i]));
			link.Attach<int32>(image->free_sem);
			link.Attach<uint32>(chain->width);
			link.Attach<uint32>(chain->height);
			link.Attach<uint32>(image->base.row_pitches[0]);
			link.Attach<uint32>((uint32)B_RGBA32);
		}
		if (link.FlushWithReply(code) != B_OK)
			code = B_ERROR;
		if (code == B_OK) {
			link.Read<int32>(&chain->share_id);
			for (uint32_t i = 0; i < count; i++) {
				int32 status = B_ERROR;
				if (link.Read<int32>(&status) != B_OK || status != B_OK)
					code = B_ERROR;
			}
		}
		if (code != B_OK)
			reason = "refused";
	}
	/* #5613: a premultiplied chain is drawn over what lies below; without
	 * app_server's yes it would show opaque, so it takes the copy path */
	if (reason == NULL && r5_wants_premultiplied(info)) {
		BPrivate::AppServerLink link;
		link.StartMessage(AS_R5_SHARE_ALPHA);
		link.Attach<int32>(chain->view_token);
		link.Attach<int32>(chain->share_id);
		int32 alphaCode = B_ERROR;
		if (link.FlushWithReply(alphaCode) != B_OK || alphaCode != B_OK)
			reason = "alpha refused";
		else
			chain->premultiplied = true;
	}
	if (reason != NULL) {
		r5_share_off_once(surface, reason);
		r5_swapchain_destroy(&chain->base, allocator);
		return VK_ERROR_INITIALIZATION_FAILED;
	}

	/* Presents without a reply, when app_server knows them: an older one
	 * answers this handshake with B_ERROR and the chain keeps
	 * AS_R5_SHARE_PRESENT. */
	r5_read_settings();
	if (gPresentAsync) {
		chain->refused_sem = create_sem(0, "r5 wsi refused");
		if (chain->refused_sem >= 0) {
			BPrivate::AppServerLink link;
			link.StartMessage(AS_R5_SHARE_ASYNC);
			link.Attach<int32>(chain->view_token);
			link.Attach<int32>(chain->share_id);
			link.Attach<int32>(chain->refused_sem);
			int32 asyncCode = B_ERROR;
			if (link.FlushWithReply(asyncCode) == B_OK && asyncCode == B_OK)
				chain->async = true;
		}
		if (!chain->async && chain->refused_sem >= 0) {
			delete_sem(chain->refused_sem);
			chain->refused_sem = -1;
		}
	}
	/* #5548: wake on any image that comes back, and the view's size
	 * without the window lock. An older app_server answers B_ERROR. */
	chain->wake_sem = create_sem(0, "r5 wsi wake");
	chain->changed_sem = create_sem(0, "r5 wsi changed");
	if (chain->wake_sem >= 0 && chain->changed_sem >= 0) {
		BPrivate::AppServerLink link;
		link.StartMessage(AS_R5_SHARE_WAKE);
		link.Attach<int32>(chain->view_token);
		link.Attach<int32>(chain->share_id);
		link.Attach<int32>(chain->wake_sem);
		link.Attach<int32>(chain->changed_sem);
		int32 wakeCode = B_ERROR;
		if (link.FlushWithReply(wakeCode) != B_OK)
			wakeCode = B_ERROR;
		if (wakeCode != B_OK) {
			delete_sem(chain->wake_sem);
			chain->wake_sem = -1;
		}
	}
	if (chain->wake_sem < 0 && chain->changed_sem >= 0) {
		delete_sem(chain->changed_sem);
		chain->changed_sem = -1;
	}
	/* GPU performance round 1, M1: app_server paces a FIFO chain itself.
	 * Only with the wake semaphore (the acquire then waits for whichever
	 * image comes back) and only when app_server says yes; an older one
	 * answers B_ERROR and the chain keeps its retrace wait. */
	if (gFifoQueue && chain->wake_sem >= 0 && chain->changed_sem >= 0
		&& info->presentMode == VK_PRESENT_MODE_FIFO_KHR) {
		BPrivate::AppServerLink link;
		link.StartMessage(AS_R5_SHARE_FIFO);
		link.Attach<int32>(chain->view_token);
		link.Attach<int32>(chain->share_id);
		int32 fifoCode = B_ERROR;
		if (link.FlushWithReply(fifoCode) == B_OK && fifoCode == B_OK)
			chain->fifo_queue = true;
	}
	if (chain->wake_sem >= 0 && chain->changed_sem < 0) {
		delete_sem(chain->wake_sem);
		chain->wake_sem = -1;
	}
	*out = &chain->base;
	return VK_SUCCESS;
}

static VkResult
r5_create_swapchain(VkIcdSurfaceBase *icd, VkDevice device,
	struct wsi_device *wsi_device, const VkSwapchainCreateInfoKHR *info,
	const VkAllocationCallbacks *allocator, struct wsi_swapchain **out)
{
	struct r5_surface *surface = r5_surface_from_icd(icd);

	if (!wsi_device->sw && !r5_radv_may_present()) {
		r5_log_refuse_once();
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	if (info->presentMode != VK_PRESENT_MODE_FIFO_KHR
		&& info->presentMode != VK_PRESENT_MODE_MAILBOX_KHR
		&& info->presentMode != VK_PRESENT_MODE_IMMEDIATE_KHR)
		return VK_ERROR_INITIALIZATION_FAILED;
	if (info->minImageCount > 3 || info->imageArrayLayers != 1)
		return VK_ERROR_INITIALIZATION_FAILED;
	bool format_ok = false;
	for (uint32_t i = 0; i < 2; i++) {
		if (info->imageFormat == r5_formats[i].format
			&& info->imageColorSpace == r5_formats[i].colorSpace)
			format_ok = true;
	}
	if (!format_ok)
		return VK_ERROR_INITIALIZATION_FAILED;

	/* A picture of the old swapchain that still waits for the window must
	 * not come after one of the new swapchain. */
	VK_FROM_HANDLE(wsi_swapchain, old, info->oldSwapchain);
	if (old != NULL)
		r5_late_stop(&((struct r5_swapchain *)old)->late);

	/* Made with the size this surface gave last? Then ask what it is now.
	 * When that is another one, the first present answers
	 * VK_SUBOPTIMAL_KHR and the program finds the new size, so it makes one
	 * more swapchain and not one at every present. */
	const VkExtent2D extent = info->imageExtent;
	bool native_size = extent.width == surface->width
		&& extent.height == surface->height;
	atomic_set(&surface->size_stale, 1);
	r5_read_extent(surface);
	bool fresh_size = extent.width == surface->width
		&& extent.height == surface->height;
	bool size_differs = native_size && !fresh_size;
	native_size = native_size || fresh_size;

	if (wsi_device->sw)
		r5_share_decline(surface);
	else if (!surface->no_share) {
		VkResult shared = r5_create_shared(surface, device, wsi_device, info,
			allocator, native_size, size_differs, out);
		if (shared == VK_SUCCESS)
			return VK_SUCCESS;
		if (shared == VK_ERROR_OUT_OF_HOST_MEMORY)
			return shared;
	}

	uint32_t count = info->minImageCount;
	if (count < 2)
		count = 2;

	struct r5_swapchain *chain = (struct r5_swapchain *)vk_zalloc(allocator,
		sizeof(*chain), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
	if (chain == NULL)
		return VK_ERROR_OUT_OF_HOST_MEMORY;

	/*
	 * WSI_IMAGE_TYPE_CPU. Lavapipe sets wants_linear and stays a CPU image.
	 * RADV does not, so Mesa calls wsi_configure_buffer_image.
	 */
	struct wsi_cpu_image_params params = {};
	params.base.image_type = WSI_IMAGE_TYPE_CPU;

	VkResult result = wsi_swapchain_init(wsi_device, &chain->base, device,
		info, &params.base, allocator);
	if (result != VK_SUCCESS) {
		vk_free(allocator, chain);
		return result;
	}

	/*
	 * RADV rounds a buffer's memory requirement up to 16 bytes
	 * (radv_get_buffer_memory_requirements). The CPU image path asks
	 * for stride 1 and size 1, so a size that is not a multiple of 16
	 * asserts in wsi_create_buffer_blit_context. The prime path in
	 * wsi_common_drm.c uses a 256-byte row stride and a 4096-byte
	 * size. 4096 is a multiple of 16, so linear_size is at least the
	 * requirement for every extent.
	 */
	if (chain->base.blit.type == WSI_SWAPCHAIN_BUFFER_BLIT) {
		wsi_configure_buffer_image(&chain->base, info, 256, 4096,
			&chain->base.image_info);
	}

	chain->images = (struct r5_image *)vk_zalloc(allocator,
		sizeof(chain->images[0]) * count, 8,
		VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
	if (chain->images == NULL) {
		wsi_swapchain_finish(&chain->base);
		vk_free(allocator, chain);
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}

	chain->surface = surface;
	chain->width = info->imageExtent.width;
	chain->height = info->imageExtent.height;
	chain->native_size = native_size;
	chain->size_differs = size_differs;
	chain->refresh = surface->refresh;
	chain->premultiplied = r5_wants_premultiplied(info);
	pthread_mutex_init(&chain->mu, NULL);
	pthread_cond_init(&chain->cv, NULL);
	pthread_mutex_init(&chain->present_mu, NULL);
	r5_late_init(&chain->late, &r5_late_calls, chain, &chain->mu);
	chain->base.destroy = r5_swapchain_destroy;
	chain->base.get_wsi_image = r5_get_wsi_image;
	chain->base.acquire_next_image = r5_acquire_next_image;
	chain->base.release_images = r5_release_images;
	chain->base.queue_present = r5_queue_present;
	chain->base.present_mode = info->presentMode;
	chain->base.image_count = count;

	BRect frame(0, 0, (float)chain->width - 1, (float)chain->height - 1);
	for (uint32_t i = 0; i < count; i++) {
		chain->images[i].bitmap = new (std::nothrow) BBitmap(frame, B_RGBA32, false);
		if (chain->images[i].bitmap == NULL
			|| chain->images[i].bitmap->InitCheck() != B_OK) {
			delete chain->images[i].bitmap;
			chain->images[i].bitmap = NULL;
			chain->base.image_count = i;
			r5_swapchain_destroy(&chain->base, allocator);
			return VK_ERROR_INITIALIZATION_FAILED;
		}
		result = wsi_create_image(&chain->base, &chain->base.image_info,
			&chain->images[i].base);
		if (result != VK_SUCCESS) {
			chain->base.image_count = i + 1;
			r5_swapchain_destroy(&chain->base, allocator);
			return result;
		}
	}

	*out = &chain->base;
	return VK_SUCCESS;
}

static struct wsi_interface r5_interface = {
	r5_get_support,
	r5_get_capabilities2,
	r5_get_formats,
	r5_get_formats2,
	r5_get_present_modes,
	r5_get_present_rectangles,
	r5_create_swapchain,
};

extern "C" {

/* The entry points of this back end. Their callers (radv_wsi.c, anv_wsi.c,
 * lvp_wsi.c and wsi_common.c, through the R5 Mesa patches) declare them
 * themselves; ANV builds this file with -Werror=missing-declarations, so they
 * are declared here before they are defined. */
void wsi_view_r5_init_wsi(struct wsi_device *wsi, uint64_t graphics_mask);
void wsi_view_r5_finish_wsi(struct wsi_device *wsi);
void wsi_view_r5_surface_destroy(VkIcdSurfaceBase *icd, VkInstance instance,
	const VkAllocationCallbacks *allocator);
VKAPI_ATTR VkResult VKAPI_CALL wsi_CreateViewSurfaceRFIVE(VkInstance _instance,
	const VkViewSurfaceCreateInfoRFIVE *info,
	const VkAllocationCallbacks *allocator, VkSurfaceKHR *out);

void
wsi_view_r5_init_wsi(struct wsi_device *wsi, uint64_t graphics_mask)
{
	pthread_mutex_lock(&g_slot_mu);
	int free_slot = -1;
	for (int i = 0; i < R5_MAX_WSI_SLOTS; i++) {
		if (g_slots[i].wsi == wsi) {
			g_slots[i].graphics = graphics_mask;
			free_slot = -2;
			break;
		}
		if (g_slots[i].wsi == NULL && free_slot < 0)
			free_slot = i;
	}
	if (free_slot >= 0) {
		g_slots[free_slot].wsi = wsi;
		g_slots[free_slot].graphics = graphics_mask;
	}
	pthread_mutex_unlock(&g_slot_mu);
	wsi->wsi[VK_ICD_WSI_PLATFORM_VIEW_RFIVE] = &r5_interface;
	/* Step I3d: no dma-buf implicit sync. R5 has none: the copy path and
	 * the shared path sync on the present mark (r5_drm_mark_set). Since the
	 * R5 DRM library answers the dma-buf sync-file calls (step I3a, which
	 * ANV needs to start), Mesa's check would pass and every present would
	 * export a sync file and import it into the image's dma-buf: a CPU wait
	 * per frame on the shared path, a failed present on the copy path (its
	 * images have no dma-buf). Mesa keeps the answer of that check in this
	 * field as the result minus one; FEATURE_NOT_PRESENT is what it found
	 * before step I3a, on every vendor. */
	wsi->cached_sync_file_import_export_result
		= (uint32_t)(VK_ERROR_FEATURE_NOT_PRESENT - 1);
}

void
wsi_view_r5_finish_wsi(struct wsi_device *wsi)
{
	wsi->wsi[VK_ICD_WSI_PLATFORM_VIEW_RFIVE] = NULL;
	pthread_mutex_lock(&g_slot_mu);
	for (int i = 0; i < R5_MAX_WSI_SLOTS; i++) {
		if (g_slots[i].wsi == wsi) {
			g_slots[i].wsi = NULL;
			g_slots[i].graphics = 0;
		}
	}
	pthread_mutex_unlock(&g_slot_mu);
}

void
wsi_view_r5_surface_destroy(VkIcdSurfaceBase *icd, VkInstance instance,
	const VkAllocationCallbacks *allocator)
{
	VK_FROM_HANDLE(vk_instance, vk, instance);
	struct r5_surface *surface = r5_surface_from_icd(icd);
	const VkAllocationCallbacks *alloc = &vk->alloc;
	surface->~r5_surface();
	vk_free2(alloc, allocator, surface);
}

VKAPI_ATTR VkResult VKAPI_CALL
wsi_CreateViewSurfaceRFIVE(VkInstance _instance,
	const VkViewSurfaceCreateInfoRFIVE *info,
	const VkAllocationCallbacks *allocator, VkSurfaceKHR *out)
{
	VK_FROM_HANDLE(vk_instance, instance, _instance);

	if (info == NULL || info->sType != VK_STRUCTURE_TYPE_VIEW_SURFACE_CREATE_INFO_RFIVE
		|| info->pNext != NULL || info->flags != 0 || info->view == NULL)
		return VK_ERROR_INITIALIZATION_FAILED;

	BWindow *window = info->view->Window();
	if (window == NULL)
		return VK_ERROR_INITIALIZATION_FAILED;
	/* Wait for the window as long as it takes, as every BView call does.
	 * The loader creates this surface on the first query that needs it
	 * (wsi_unwrap_icd_surface()), and when creating fails it answers
	 * vkGetPhysicalDeviceSurfaceSupportKHR with "no": a time limit here
	 * made a window whose thread was busy for a moment, say just after
	 * it was shown, look like a device that cannot present at all.
	 * BLooper::Lock() fails only when the window is gone. */
	if (!window->Lock())
		return VK_ERROR_INITIALIZATION_FAILED;
	if (info->view->Window() != window) {
		window->Unlock();
		return VK_ERROR_INITIALIZATION_FAILED;
	}

	void *mem = vk_alloc2(&instance->alloc, allocator, sizeof(struct r5_surface),
		16, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
	if (mem == NULL) {
		window->Unlock();
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}

	struct r5_surface *surface = new (mem) r5_surface();
	surface->view = info->view;
	surface->icd.view = info->view;
	surface->window = BMessenger(window);
	surface->view_target = BMessenger(info->view);
	r5_read_size(surface);
	surface->refresh = r5_refresh_period(window);
	window->Unlock();

	*out = VkIcdSurfaceBase_to_handle(&surface->icd.base);
	return VK_SUCCESS;
}

}
