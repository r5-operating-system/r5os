/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Internal declarations shared across the Compositor implementation files.
 */
#ifndef COMPOSITOR_PRIVATE_H
#define COMPOSITOR_PRIVATE_H


#include "Compositor.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <math.h>
#include <new>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <syslog.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>

#include <Autolock.h>
#include <FindDirectory.h>

#include <r5_gpu.h>
#include <driver_settings.h>
#include <safemode_defs.h>
#include <strings.h>
#include <syscalls.h>
#include <r5_share.h>
#include <TokenSpace.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "Desktop.h"
#include "DrawingEngine.h"
#include "AccelerantHWInterface.h"
#include "GPUCopy.h"
#include "HDRScreen.h"
#include "HWInterface.h"
#include "R5Scale.h"
#include "RenderingBuffer.h"
#include "ServerApp.h"
#include "ServerWindow.h"
#include "View.h"
#include "Window.h"
#include "WindowBuffer.h"
#include "WindowHWInterface.h"
#include "WindowEffectLevels.h"
#include "WindowOutline.h"
#include "decorator/Decorator.h"

#include <WindowPrivate.h>

#include "compose_period.h"

// M12 steps 2-5: the GPU draws the windows (gpu_draw true)
#include "SkiaDrawingEngine.h"
#include "SkiaGpu.h"
#include "SkiaOffscreen.h"
#include "SkiaStartCheck.h"


static const bigtime_t kFenceSlice = 100000;
// Decision 14 (docs/APP-SERVER-COMPOSITOR.md): the kernel hang watchdog (10 s)
// decides first so the GPU can reset and the compositor can restart once.
// Issue #4768: wait at most kFenceSlice (100 ms) per frame and skip frames in
// _PollPendingFence() (following Mutter's ClutterFrameClock) while keeping the
// 15 s + 5 s fallback threshold intact.
static const bigtime_t kFenceLimit = 15000000;
// M11 review: after a fence timeout, the last wait before memory is freed
static const uint64 kFenceGraceNs = 5000000000ULL;
static const uint64 kFenceStepNs = 100000000ULL;
static const bigtime_t kReportInterval = 10000000;
// #5548: the retire thread waits in the kernel for an overtaken image's
// mark in slices this long (a timeout logs a GPU dump, so it is long: a
// copy behind a frame of over a second is a hang, not a game).
static const bigtime_t kShareRetireSlice = 1000000;
// #5548: who gave an overtaken image back (gpu_debug counts):
// the retire thread on its first look, the retire thread after the
// kernel's fence wait, or the compose thread on its per-refresh look.
enum {
	kRetireByCompose = 0,
	kRetireAtOnce = 1,
	kRetireAfterWait = 2
};
// M13 step 0: a frame within this time of the one before counts as motion
// (dragging, scrolling, resizing), and damage within this time of a mouse
// move counts as its answer.
static const bigtime_t kFrameGap = 400000;
static const bigtime_t kInputWindow = 400000;
// M13 step 4: while a window's footprint keeps changing (a resize), its
// shadow mask is stretched from the one before; it is blurred again once the
// footprint stayed the same for this long.
static const bigtime_t kShadowSettle = 100000;


// The computer was started in safe mode, or with the fail-safe video mode.
bool compositor_safe_mode();


static inline void
log_line(const char* format, ...)
{
	char line[256];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	fprintf(stderr, "app_server: %s\n", line);
	syslog(LOG_INFO, "app_server: %s\n", line);
}


//	#pragma mark - Vulkan


#define VK_INSTANCE_FUNCTIONS(F) \
	F(vkDestroyInstance) \
	F(vkEnumeratePhysicalDevices) \
	F(vkGetPhysicalDeviceProperties) \
	F(vkGetPhysicalDeviceQueueFamilyProperties) \
	F(vkGetPhysicalDeviceMemoryProperties) \
	F(vkEnumerateDeviceExtensionProperties) \
	F(vkGetPhysicalDeviceFeatures2) \
	F(vkCreateDevice) \
	F(vkGetDeviceProcAddr)

#define VK_DEVICE_FUNCTIONS(F) \
	F(vkDestroyDevice) \
	F(vkGetDeviceQueue) \
	F(vkCreateBuffer) \
	F(vkDestroyBuffer) \
	F(vkGetBufferMemoryRequirements) \
	F(vkAllocateMemory) \
	F(vkFreeMemory) \
	F(vkBindBufferMemory) \
	F(vkMapMemory) \
	F(vkCreateShaderModule) \
	F(vkDestroyShaderModule) \
	F(vkCreateDescriptorSetLayout) \
	F(vkDestroyDescriptorSetLayout) \
	F(vkCreatePipelineLayout) \
	F(vkDestroyPipelineLayout) \
	F(vkCreateComputePipelines) \
	F(vkDestroyPipeline) \
	F(vkCreateCommandPool) \
	F(vkDestroyCommandPool) \
	F(vkAllocateCommandBuffers) \
	F(vkBeginCommandBuffer) \
	F(vkEndCommandBuffer) \
	F(vkResetCommandBuffer) \
	F(vkCmdBindPipeline) \
	F(vkCmdPushConstants) \
	F(vkCmdPushDescriptorSetKHR) \
	F(vkCmdDispatch) \
	F(vkCmdPipelineBarrier) \
	F(vkCreateFence) \
	F(vkDestroyFence) \
	F(vkResetFences) \
	F(vkWaitForFences) \
	F(vkQueueSubmit) \
	F(vkDeviceWaitIdle) \
	F(vkCmdCopyBuffer) \
	F(vkCreateImage) \
	F(vkDestroyImage) \
	F(vkGetImageMemoryRequirements) \
	F(vkBindImageMemory) \
	F(vkCreateImageView) \
	F(vkDestroyImageView) \
	F(vkCreateSampler) \
	F(vkDestroySampler) \
	F(vkCmdCopyImageToBuffer) \
	F(vkCreateQueryPool) \
	F(vkDestroyQueryPool) \
	F(vkCmdResetQueryPool) \
	F(vkCmdWriteTimestamp) \
	F(vkGetQueryPoolResults)

#define VK_DECLARE(name) PFN_##name name;

// M11 step 3b: the R5 DRM library that RADV loaded (r5_translate.h, MIT).
typedef int (*r5_token_to_fd_hook)(int, const uint8_t[16], int32_t, int*,
	uint32_t*);
typedef int (*r5_mark_get_hook)(uint32_t, uint64_t*);
typedef int (*r5_import_size_hook)(uint32_t, uint64_t*);


//!	9 Dec 2026: a glass view's area on screen and its colour (frame word).
struct glass_tint {
	BRegion	region;
	uint32	word;
};


struct CompositorScratch {
	std::vector<VkBufferCopy>				bufferCopies;
	std::vector<VkBufferImageCopy>			imageCopies;
	std::vector<BRegion>					covered;
	std::vector<BRegion>					hidden;
	std::vector<uint64>						slotSignals[2];
	std::vector<BReference<WindowBuffer>>	slotBuffers[2];
	std::vector<BReference<SkiaImage>>		slotImages[2];
	// 6 Dec 2026 (audit A1-6, 1.14): a slot whose fence wait failed; the
	// GPU may still use all of it, so it goes only with the device
	std::vector<uint64>						keptSignals;
	std::vector<BReference<WindowBuffer>>	keptBuffers;
	std::vector<BReference<SkiaImage>>		keptImages;
	// 14 Dec 2026 (performance audit P25): _RecordGlass()'s copy of a
	// window's glass views (struct glass_tint, above)
	std::vector<glass_tint>					tints;
	// GPU perf round 1, C2: the submit's Skia semaphores and their wait
	// stages, kept from frame to frame (compose thread, in the slot)
	std::vector<uint64>						signals;
	std::vector<VkSemaphore>				waits;
	std::vector<VkPipelineStageFlags>		waitStages;
};


// GPU perf round 1, A4: down levels 1 to 4, up levels 1 to 3
static const int32 kLevelImages = 8;


struct CompositorVulkan {
	void*						library;
	PFN_vkGetInstanceProcAddr	vkGetInstanceProcAddr;
	PFN_vkCreateInstance		vkCreateInstance;
	VK_INSTANCE_FUNCTIONS(VK_DECLARE)
	VK_DEVICE_FUNCTIONS(VK_DECLARE)

	VkInstance					instance;
	VkPhysicalDevice			physical;
	VkDevice					device;
	VkQueue						queue;
	uint32						memoryType;
	VkDescriptorSetLayout		setLayout;
	VkPipelineLayout			pipelineLayout;
	VkPipeline					pipeline;
	VkCommandPool				commandPool;
	VkCommandBuffer				commandBuffers[2];
	VkFence						fences[2];
	uint32						frameSlot;
	bool						slotInFlight[2];
	// #5633, 20: a submit took this slot's fence after its last reset. A
	// fence without one never signals, and _ExitVulkan() waited 15 s on it.
	bool						fenceSubmitted[2];
	VkCommandBuffer				commands;
	VkFence						fence;
	CompositorScratch*			scratchPools;

	// M13 step 2: the sampler for the window images (VK_FILTER_LINEAR),
	// and a 1x1 image for the binding when a pass reads a buffer
	VkSampler					sampler;
	VkImage						blankImage;
	VkDeviceMemory				blankMemory;
	VkImageView					blankView;

	// M13 step 2, gpu_debug: GPU timestamps between the compose's passes
	VkQueryPool					timestamps;
	float						timestampPeriod;

	VkBuffer					frame;
	VkDeviceMemory				frameMemory;
	uint32*						frameBits;

	// M11 step 4 (decision 16): the effects pipeline, and the levels of
	// the Dual Kawase blur.
	VkDescriptorSetLayout		effectsSetLayout;
	VkPipelineLayout			effectsPipelineLayout;
	VkPipeline					effectsPipeline;
	VkBuffer					scratch;
	VkDeviceMemory				scratchMemory;
	uint64						scratchBytes;
	// GPU perf round 1, A4 (gpu_glass_images): the levels as images
	// (R8G8B8A8_UNORM, GENERAL layout), read through the sampler: down 1
	// to 4 (index k - 1), then up 1 to 3 (index 3 + k), each the size of
	// the frame's level k with two pixels to spare. levelFresh: made since
	// the last blur, still to be moved to GENERAL. Own objects, as scratch.
	VkImage						levelImages[kLevelImages];
	VkDeviceMemory				levelMemory[kLevelImages];
	VkImageView					levelViews[kLevelImages];
	uint32						levelFrameWidth;
	uint32						levelFrameHeight;
	bool						levelFresh;
	// A4: a 1x1 storage image for binding 4 when a pass writes no level;
	// the device's, as blankImage
	VkImage						blankStorage;
	VkDeviceMemory				blankStorageMemory;
	VkImageView					blankStorageView;

	// M11 step 4b: the workspace slide, the old picture and the new one
	VkBuffer					slideOld;
	VkDeviceMemory				slideOldMemory;
	VkBuffer					slideNew;
	VkDeviceMemory				slideNewMemory;
	uint64						slideBytes;
	char						deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
	// for the driver of this card (SkiaStartCheck.h)
	uint32						vendorID;
	uint32						deviceID;
	// M12: what Skia is told about this device
	uint32						family;
	// 6 Dec 2026 (audit 3.4): the compositor's own and those Skia
	// prefers (SkiaDeviceFeatures, owned by the device's maker: NULL in a
	// shared compositor's copy)
	const char*					extensions[64];
	uint32						extensionCount;
	const char*					instanceExtensions[16];
	uint32						instanceExtensionCount;
	void*						skiaFeatures;

	// M11 step 3b: imports of shared views (RADV only).
	bool						canImport;
	void*						drm;
	r5_token_to_fd_hook			tokenToFd;
	r5_mark_get_hook			markGet;
	r5_import_size_hook			importSize;

	// M11 step 3b, decision 4: GPUCopy's back buffer and the scanout,
	// imported from app_server's own exports.
	bool						scanActive;
	uint32						scanGeneration;
	// The GPUCopy generation of the last attempt that failed: no new
	// export until the back buffer or the scanout is a new one.
	uint32						scanFailedGeneration;
	VkBuffer					back;
	VkDeviceMemory				backMemory;
	uint32						backPitch;
	VkBuffer					scanout;
	VkDeviceMemory				scanoutMemory;
	uint32						scanPitch;
	// GPU perf round 1, A6 (gpu_rect_compose): the scanout was imported
	// as a storage buffer too, so compose.comp writes narrow rectangles
	bool						scanStorage;
	// Fast user switching: true when VkInstance/VkDevice/pipelines/sampler
	// are owned by the shared app_server device rather than this compositor.
	bool						shared;
	// #5907: which device of the reset ladder this is
	// (SharedCompositorState::generation); a failure is reported with it
	int32						deviceGeneration;
};

extern int64 gCompositorTotalWindowBytes;


// M11 step 4: the push constants of effects.comp.
struct effect_rect {
	uint32	mode;
	uint32	width;
	uint32	height;
	uint32	targetX;
	uint32	targetY;
	uint32	targetStride;
	uint32	sourceX;
	uint32	sourceY;
	uint32	sourceStride;
	uint32	sourceWidth;
	uint32	sourceHeight;
	uint32	auxX;
	uint32	auxY;
	uint32	auxStride;
	uint32	amount;
	float	offset;
	int32	shape[16];		// mode 4: four rectangles, left top right bottom
};

enum {
	kEffectShadow = 0,
	kEffectDown = 1,
	kEffectUp = 2,
	kEffectGlass = 3,
	kEffectWindow = 4,
	kEffectSlide = 5,
	kEffectCorner = 6,
	// GPU perf round 1, A7 (gpu_shadow_analytic): the shadow of up to
	// four rectangles computed in the shader (shape[0..3], screen
	// coordinates, auxStride of them; offset: the box width 2r + 1)
	kEffectShadowAnalytic = 7,
	// #5613: a see-through shared view (AS_R5_SHARE_ALPHA), premultiplied,
	// over what is composed below
	kEffectOver = 8
};

static const uint32 kEffectFixedGlass = 0x100;
static const uint32 kEffectDarkGlass = 0x200;
// #5613: in a corner (kEffectCorner), the shared view's pixel is
// premultiplied and lies over what is below before the coverage
static const uint32 kEffectPremultiplied = 0x400;
// Display scaling, with kEffectEnlarge in kEffectOver: the shared view's
// pixel replaces what is below
static const uint32 kEffectOpaque = 0x800;
// Display scaling, the same mode: the pixel with its alpha, for a window's
// picture at another scale (_RecordParts())
static const uint32 kEffectKeepAlpha = 0x1000;


struct compose_rect {
	uint32	sourceX;
	uint32	sourceY;
	uint32	sourceStride;
	uint32	frameX;
	uint32	frameY;
	uint32	frameStride;
	uint32	width;
	uint32	height;
	uint32	fill;		// 1: the colour, 2: from the image (M13 step 2)
	uint32	color;
};

static const uint32 kComposeFromImage = 2;
// M13 step 2: effects.comp reads the window from its image
static const uint32 kEffectFromImage = 0x10;
// GPU perf round 1, A4: modes 1 and 2 read their source level through the
// sampler (binding 3), and write their target level to binding 4
static const uint32 kEffectLevelSource = 0x20;
static const uint32 kEffectLevelTarget = 0x40;
// Display scaling: modes 6 and 8 read a shared view that was drawn at its
// logical size, enlarged by effect.offset (R5Scale.h)
static const uint32 kEffectEnlarge = 0x80;


//!	Pushes the two buffers of compose.comp and the image (M13 step 2; the
//!	blank one when \a image is VK_NULL_HANDLE).
static inline void
push_compose_buffers(CompositorVulkan* vk, VkBuffer source, VkBuffer frame,
	VkImageView image = VK_NULL_HANDLE)
{
	VkDescriptorBufferInfo infos[2] = {};
	infos[0].buffer = source;
	infos[0].range = VK_WHOLE_SIZE;
	infos[1].buffer = frame;
	infos[1].range = VK_WHOLE_SIZE;
	VkDescriptorImageInfo imageInfo = {};
	imageInfo.sampler = vk->sampler;
	imageInfo.imageView = image != VK_NULL_HANDLE ? image : vk->blankView;
	imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	VkWriteDescriptorSet writes[3] = {};
	for (int i = 0; i < 3; i++) {
		writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[i].dstBinding = i;
		writes[i].descriptorCount = 1;
		if (i < 2) {
			writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			writes[i].pBufferInfo = &infos[i];
		} else {
			writes[i].descriptorType
				= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[i].pImageInfo = &imageInfo;
		}
	}
	vk->vkCmdPushDescriptorSetKHR(vk->commands,
		VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipelineLayout, 0, 3, writes);
}



//!	Pushes the three buffers of effects.comp, and the image (M13 step 2;
//!	the blank one when \a image is VK_NULL_HANDLE). GPU perf round 1, A4:
//!	and the storage image of binding 4 (the blank one when \a level is
//!	VK_NULL_HANDLE); \a levelSource: \a image is a blur level (GENERAL).
static inline void
push_effect_buffers(CompositorVulkan* vk, VkBuffer source, VkBuffer target,
	VkBuffer aux, VkImageView image = VK_NULL_HANDLE,
	VkImageView level = VK_NULL_HANDLE, bool levelSource = false)
{
	VkDescriptorBufferInfo infos[3] = {};
	infos[0].buffer = source;
	infos[1].buffer = target;
	infos[2].buffer = aux;
	VkDescriptorImageInfo imageInfo = {};
	imageInfo.sampler = vk->sampler;
	imageInfo.imageView = image != VK_NULL_HANDLE ? image : vk->blankView;
	imageInfo.imageLayout = levelSource ? VK_IMAGE_LAYOUT_GENERAL
		: VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	VkDescriptorImageInfo storageInfo = {};
	storageInfo.imageView = level != VK_NULL_HANDLE ? level
		: vk->blankStorageView;
	storageInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
	VkWriteDescriptorSet writes[5] = {};
	for (int i = 0; i < 5; i++) {
		writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[i].dstBinding = i;
		writes[i].descriptorCount = 1;
		if (i < 3) {
			infos[i].range = VK_WHOLE_SIZE;
			writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			writes[i].pBufferInfo = &infos[i];
		} else if (i == 3) {
			writes[i].descriptorType
				= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[i].pImageInfo = &imageInfo;
		} else {
			writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			writes[i].pImageInfo = &storageInfo;
		}
	}
	vk->vkCmdPushDescriptorSetKHR(vk->commands,
		VK_PIPELINE_BIND_POINT_COMPUTE, vk->effectsPipelineLayout, 0, 5,
		writes);
}


static inline void
dispatch_effect(CompositorVulkan* vk, const effect_rect& effect)
{
	vk->vkCmdPushConstants(vk->commands, vk->effectsPipelineLayout,
		VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(effect), &effect);
	vk->vkCmdDispatch(vk->commands, (effect.width + 15) / 16,
		(effect.height + 15) / 16, 1);
}



static inline void
effect_barrier(CompositorVulkan* vk)
{
	VkMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT;
	vk->vkCmdPipelineBarrier(vk->commands,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, NULL, 0,
		NULL);
}



//!	\a region with every rectangle grown by \a by on each side.
static inline BRegion
grow_region(const BRegion& region, int32 by)
{
	BRegion grown;
	for (int32 i = 0; i < region.CountRects(); i++) {
		clipping_rect r = region.RectAtInt(i);
		r.left -= by;
		r.top -= by;
		r.right += by;
		r.bottom += by;
		grown.Include(r);
	}
	return grown;
}



//	#pragma mark - Entry and Layer


// struct glass_tint (a glass view's area and colour) is above
// CompositorScratch, which keeps a list of them.


/*!	A window the compositor knows. It owns the window's interface, which
	must outlive the window's engine and every compose that reads it.
*/
struct Compositor::Entry : public BReferenceable {
	Entry(Window* window, WindowHWInterface* iface)
		:
		window(window),
		iface(iface),
		lastShown(0),
		shareLogged(false),
		shareOnLogged(false),
		hasGlassViews(false),
		maskWidth(0),
		maskHeight(0),
		maskReach(0),
		maskSmall(false),
		maskStrength(0),
		maskStretched(false),
		maskChanged(0),
		glassLeft(0),
		glassTop(0),
		glassStrength(0),
		glassScale(1.0f),
		glassBelow(0),
		glassValid(false),
		glassTints(4),
		animOpen(false),
		animStart(0),
		animFrom(0),
		animFrames(0),
		animLength(0),
		animShiftX(0),
		animShiftY(0),
		animSlide(false),
		transition(false),
		transitionHide(0),
		hadPixels(false),
		partDrawn(false),
		partUsed(false),
		partLogged(false)
	{
	}

	virtual ~Entry()
	{
		delete iface;
	}

	Window*				window;
	WindowHWInterface*	iface;
	bigtime_t			lastShown;
	// "window <id> zero-copy off: <reason>" was logged for this window.
	bool				shareLogged;
	// "window <id> zero-copy on" was logged for this window (M11 stick).
	bool				shareOnLogged;
	// M11 step 4: ContentDamage taken by the compose thread this frame.
	BRegion				takenDamage;

	// M11 step 4. Written with all windows locked: one of its views asked
	// for glass. Everything below is the compose thread's own.
	bool				hasGlassViews;

	// The shadow mask: one byte per pixel, the footprint blurred once
	// when its shape, its focus or the step changes; kept.
	BReference<WindowBuffer> mask;
	int32				maskWidth;
	int32				maskHeight;
	int32				maskReach;
	bool				maskSmall;
	int32				maskStrength;
	BRegion				maskShape;		// footprint, window coordinates
	// M13 step 4: the mask was stretched, not blurred, for maskShape; and
	// when maskShape last changed
	bool				maskStretched;
	bigtime_t			maskChanged;
	// GPU perf round 1, A7: the mask before a stretch, written by the
	// next one when no frame in flight holds it any more
	BReference<WindowBuffer> maskSpare;

	// The kept blur behind the glass: one full-size pixel per glass pixel,
	// the rectangles of glassShape one after another.
	BReference<WindowBuffer> glass;
	BRegion				glassShape;		// screen coordinates
	int32				glassLeft;
	int32				glassTop;
	int32				glassStrength;
	float				glassScale;		// display scaling
	uint32				glassBelow;		// which windows lay below
	bool				glassValid;
	// 9 Dec 2026, under fTintLock: the area (screen) and colour of each of
	// the window's glass views, later ones on top (_UpdateGlassTints()).
	BObjectList<glass_tint, true> glassTints;
	// the area of all of them in the last ClippingChanged(); with the lock
	// of the entries
	BRegion				glassArea;
	// review 17 Nov 2026: glass left unblurred while it was hidden; it is
	// blurred when it shows, even without damage from below
	BRegion				glassStale;

	// M11 step 4b, under fAnimLock: the open animation
	bool				animOpen;
	bigtime_t			animStart;
	float				animFrom;
	int32				animFrames;
	// Notifications (29 Nov 2026): the open's length. A window with its
	// own transition (set_window_transition()) slides from animShift to 0
	// instead of growing. transition and transitionHide are taken at every
	// clipping rebuild: the window can be gone when it closes.
	bigtime_t			animLength;
	int32				animShiftX;
	int32				animShiftY;
	bool				animSlide;
	bool				transition;
	bigtime_t			transitionHide;

	// The compose thread's: the window had pixels at the last compose. A
	// new window's first compose has none and skips its shadow; its first
	// drawing damages only its own pixels (22 Nov 2026).
	bool				hadPixels;
	BRegion				animArea;

	// Display scaling, a scale per screen: the window on each screen with
	// another grid than its own (Compositor::_AddParts()), entries without
	// a window and an interface. Under fEntryLock.
	std::vector<BReference<Entry> > parts;
	// Of such a part: its screen in pixels, the window's pixels resampled
	// for it, and which of them are still to be made (screen coordinates,
	// the compose thread's).
	BRect				partScreen;
	BReference<WindowBuffer> partBuffer;
	BRegion				partStale;
	// partBuffer was drawn for this screen (Compositor::_DrawPart()), not
	// resampled: which pixels of the screen it has, with which grid, and the
	// screen in units.
	bool				partDrawn;
	clipping_rect		partPixels;
	r5_scale_map		partGrid;
	BRect				partFrame;
	bool				partUsed;
	bool				partLogged;
};


/*!	M11 step 4b: a window that closed, drawn from its last buffer while it
	fades and shrinks. Under fAnimLock.
*/
/*!	The round outline of a layer (WindowOutline.h), kept as one value so a
	copy of the layer (the compose thread's snapshot, a closing ghost) takes
	all of it. Review, 22 Nov 2026: the snapshot copied field by field and
	left these out, so no corner was ever drawn round.
*/
struct layer_round {
	layer_round()
		:
		cornerCount(0),
		edgeColor(0),
		edgeWidth(0)
	{
	}

	bool IsRound() const { return cornerCount > 0; }

	// the pixels the arc crosses: they do not hide what lies below
	BRegion			edge;
	// every pixel in a corner's square: drawn by _RecordCorners() (mode 6)
	// or, for glass, _RecordGlass() (mode 3)
	BRegion			area;
	int32			cornerCount;
	window_corner	corners[R5_WINDOW_OUTLINE_MAX_RECTS * 4];
	// the decorator's line along the outer edge (Decorator::GetEdgeLine()),
	// as a frame word; width 0: none
	uint32			edgeColor;
	int32			edgeWidth;
};


struct Compositor::Ghost {
	BReference<Entry>			entry;
	BReference<WindowBuffer>	buffer;
	int32						left;
	int32						top;
	BRegion						shape;
	layer_round					round;
	BRegion						area;
	bigtime_t					start;
	float						from;
	float						visible;
	int32						frames;
	// set_window_transition(): its length, and a fade without the shrink
	bigtime_t					length;
	bool						slide;
	// Display scaling: Layer::clip
	bool						clipped;
	BRegion						clip;
	BRegion						whole;
};


/*!	M11 step 3b: the images of one Vulkan view's swapchain, imported from
	the program. current is the image the compose samples, pending the one
	presented last and not shown yet. Every other image is the program's;
	its semaphore was released when it left current or pending. #5548: a
	frame that is not waited for (the async scanout) marks the images it
	reads (Image::slotReads); one that leaves current while marked stays
	(draining) until that slot's fence, so no GPU work reads an image the
	program has.
*/
struct Compositor::Share {
	struct Image {
		VkBuffer		buffer;
		VkDeviceMemory	memory;
		uint32			importId;
		sem_id			sem;
		uint32			width;
		uint32			height;
		uint32			pitch;
		// overtaken while pending; back to the program once its mark has
		// passed (_ShareRetireDone)
		bool			retiring;
		// #5548: when it was overtaken
		bigtime_t		retiringSince;
		// #5548, fix 5: the compose slots (bit 0, bit 1) whose frame reads
		// this image and was not waited for (the async scanout). Cleared
		// by _ShareSlotDone() when the slot's fence has signalled. Bit 2:
		// a frame whose fence never came (_ShareSlotKept()); only the
		// device going clears it (_ReturnSharedImages()).
		uint8			slotReads;
		// Left current while a slot still read it: app_server still holds
		// it and gives it back once slotReads is 0.
		bool			draining;
	};

	Window*				window;
	int32				viewToken;
	team_id				team;
	int32				id;
	uint32				count;
	uint32				generation;
	Image				images[kMaxShareImages];
	int32				current;
	int32				pending;
	// GPU performance round 1, M1 (AS_R5_SHARE_FIFO): presents that came
	// while an image was pending, oldest first. Each becomes pending in
	// turn, one per compose frame; app_server holds them.
	bool				fifo;
	// #5613: AS_R5_SHARE_ALPHA (R5ServerProtocol.h). The images are
	// premultiplied and drawn over the window's pixels and glass below
	// (kEffectOver) instead of copied over them.
	bool				premultiplied;
	int32				queued[kMaxShareImages];
	uint32				queuedCount;
	// No more semaphores released, no more presents taken; freed by the
	// compose thread at the start of its next frame.
	bool				ended;
	// The import is gone (mark_get failed): the program gets a refusal
	// at its next present and makes a copy swapchain.
	bool				broken;
	// M11 review: ended by app_server (its window went, or a newer
	// swapchain of the view), not by the program: the images app_server
	// holds go back when it is freed, or an acquire may wait for good.
	bool				giveBack;
	// #5548: AS_R5_SHARE_WAKE (R5ServerProtocol.h). wakeSem is released
	// after every image semaphore of this share (_ShareGive()), so the
	// program waits for whichever image comes back first; changedSem
	// when the view's size stops matching the images (_ShareSizeSignal()),
	// so the program needs no window lock per present. -1 when the
	// program sent none.
	sem_id				wakeSem;
	sem_id				changedSem;
	// The view's size from the last _ShareShape() (0: not known yet), and
	// the size changedSem was last checked against.
	uint32				viewWidth;
	uint32				viewHeight;
	uint32				signalledWidth;
	uint32				signalledHeight;
	// Display scaling: whether the images have the view's logical size (an
	// OpenGL program, or a Vulkan one that did not ask for the size) and
	// are enlarged by scale. Decided once: a swapchain keeps its size.
	bool				sizeKnown;
	bool				logical;
	float				scale;
	// From the last clipping rebuild: the view's part of the screen and
	// the screen position of the image's pixel (0, 0).
	BRegion				shape;
	int32				left;
	int32				top;
};


//!	One shared image in one frame, copied under fShareLock.
struct Compositor::ShareDraw {
	// #5548, fix 5: the image this draw reads, so a frame that is not
	// waited for marks it (Image::slotReads). Valid during the frame:
	// shares are freed only by the compose thread, between frames.
	Share*				share;
	uint32				index;
	Window*				window;
	VkBuffer			buffer;
	uint32				width;
	uint32				height;
	uint32				pitch;
	BRegion				shape;
	int32				left;
	int32				top;
	// #5613: Share::premultiplied when the frame was made
	bool				premultiplied;
	// Display scaling: 1, or how much the image is enlarged, and the
	// pixels it covers then
	float				scale;
	uint32				shownWidth;
	uint32				shownHeight;
};


/*!	One window in the compose, back to front. A copy taken under the
	Desktop lock, so the compose thread never needs that lock.
*/
struct Compositor::Layer {
	Layer()
		:
		left(0),
		top(0),
		shadow(false),
		shadowSmall(false),
		shadowFlat(false),
		shadowAnalytic(false),
		belowHash(0),
		animatable(false),
		visible(-1),
		animScale(1.0f),
		shiftX(0),
		shiftY(0),
		scale(1.0f),
		clipped(false),
		partRatio(1.0f),
		partX(0),
		partY(0),
		baseX(0),
		baseY(0),
		partDrawn(false),
		partFresh(false)
	{
		imageX = 0;
		imageY = 0;
	}

	bool HasEffects() const
	{
		return shadow || glassFixed.CountRects() > 0
			|| glassAlpha.CountRects() > 0;
	}

	//! Copies every clipping-rebuild field for the compose thread's snapshot.
	void CopySnapshotFrom(const Layer& source)
	{
		entry = source.entry;
		buffer = source.buffer;
		left = source.left;
		top = source.top;
		shape = source.shape;
		shadow = source.shadow;
		shadowSmall = source.shadowSmall;
		shadowFlat = source.shadowFlat;
		shadowAnalytic = source.shadowAnalytic;
		shadowArea = source.shadowArea;
		outline = source.outline;
		glassFixed = source.glassFixed;
		glassAlpha = source.glassAlpha;
		animatable = source.animatable;
		round = source.round;
		seams = source.seams;
		scale = source.scale;
		clipped = source.clipped;
		clip = source.clip;
		whole = source.whole;
		base = source.base;
		partRatio = source.partRatio;
		partX = source.partX;
		partY = source.partY;
		baseX = source.baseX;
		baseY = source.baseY;
		partDrawn = source.partDrawn;
	}

	//! The window's entry, also of a part.
	Entry* Owner() const { return base.IsSet() ? base.Get() : entry.Get(); }

	//! The footprint of all of the window, for its shadow and animation.
	const BRegion& Whole() const { return clipped ? whole : shape; }

	//! Display scaling: only \a area of the screen shows this layer.
	void ClipTo(const BRegion& area)
	{
		whole = shape;
		clipped = true;
		clip = area;
		shape.IntersectWith(&clip);
		shadowArea.IntersectWith(&clip);
		shadow = shadow && shadowArea.CountRects() > 0;
		outline.IntersectWith(&clip);
		glassFixed.IntersectWith(&clip);
		glassAlpha.IntersectWith(&clip);
		round.edge.IntersectWith(&clip);
		round.area.IntersectWith(&clip);
		grid.IntersectWith(&clip);
	}

	//! Every pixel of a part that \a region of the window's own layer
	//! touches, one more on each side for the filter.
	BRegion FromBase(const BRegion& region) const
	{
		BRegion result;
		for (int32 i = 0; i < region.CountRects(); i++) {
			clipping_rect r = region.RectAtInt(i);
			r.left = partX + (int32)floorf((r.left - baseX - 1) * partRatio)
				- 1;
			r.top = partY + (int32)floorf((r.top - baseY - 1) * partRatio) - 1;
			r.right = partX + (int32)ceilf((r.right - baseX + 2) * partRatio)
				+ 1;
			r.bottom = partY + (int32)ceilf((r.bottom - baseY + 2) * partRatio)
				+ 1;
			result.Include(r);
		}
		return result;
	}

	BReference<Entry>			entry;
	BReference<WindowBuffer>	buffer;
	int32						left;
	int32						top;
	BRegion						shape;

	// M13 step 2, per frame: the image of a window that Skia draws, and
	// where its pixel (0, 0) lies in the buffer; held until the fence
	BReference<SkiaImage>		image;
	int32						imageX;
	int32						imageY;

	//! The screen rectangle the window's pixels come from.
	BRect PixelRect() const
	{
		if (image.IsSet()) {
			return BRect((float)(left + imageX), (float)(top + imageY),
				(float)(left + imageX + image->Width() - 1),
				(float)(top + imageY + image->Height() - 1));
		}
		return BRect((float)left, (float)top,
			(float)left + buffer->Width() - 1,
			(float)top + buffer->Height() - 1);
	}

	//! Pixels to show: an image, or a buffer with memory. 7 Dec 2026 (Skia
	//! CPU): memory only once something drawn was copied into it
	//! (WindowBuffer::IsShown()); before, it was cleared memory.
	bool HasPixels() const
	{
		return image.IsSet()
			|| (buffer.IsSet() && buffer->VulkanBuffer() != 0
				&& buffer->IsShown());
	}

	//! Screen to source coordinates.
	int32 SourceLeft() const { return image.IsSet() ? left + imageX : left; }
	int32 SourceTop() const { return image.IsSet() ? top + imageY : top; }

	// M11 step 4, from the clipping rebuild: where the shadow falls
	// (outside the footprint, inside the decorator's extent), and the
	// glass of the tab and frame line (fixed) and of glass views (alpha).
	bool						shadow;
	bool						shadowSmall;
	// Deskbar styles: set_window_shadow() kind 2, the shadow without its
	// offset, for a window against a screen edge
	bool						shadowFlat;
	// GPU perf round 1, A7: the shadow is computed in the shader; the
	// window has no mask
	bool						shadowAnalytic;
	BRegion						shadowArea;
	// M13 step 4: the outline of a resize on Lavapipe (screen coordinates),
	// drawn over the window by _RecordOutline(); not part of shape
	BRegion						outline;
	BRegion						glassFixed;
	BRegion						glassAlpha;

	// Per frame: what this window changed, what the blur is redone for,
	// and which windows lie below it.
	BRegion						contentDamage;
	BRegion						blurRegion;
	uint32						belowHash;

	// M11 step 4b: may be animated (a decorated window, not a menu, no
	// direct access), and this frame's visibility while it opens (-1:
	// not animating)
	bool						animatable;
	float						visible;
	// this frame's scale at visible 0 (1: none) and the slide's offset
	// in pixels (set_window_transition())
	float						animScale;
	int32						shiftX;
	int32						shiftY;

	// The round outline (WindowOutline.h); the cut corners are already out
	// of shape.
	layer_round					round;

	// Display scaling, at a scale that is not whole: the spare edge pixels
	// (r5_seam in R5Scale.h), not part of shape. grid is only used by the
	// clipping rebuild that finds them.
	std::vector<r5_seam>		seams;
	BRegion						grid;

	// Display scaling, a scale per screen (_AddParts()): the pixels per
	// unit, and where the layer shows when the window lies on screens with
	// different grids. shape and the regions above are inside clip then;
	// whole is the footprint before.
	float						scale;
	bool						clipped;
	BRegion						clip;
	BRegion						whole;
	// A part: the window's own entry, whose layer is before this one in the
	// list; one pixel of that layer is partRatio pixels here, and the
	// window's left top corner is at (baseX, baseY) there, at (partX,
	// partY) here.
	BReference<Entry>			base;
	float						partRatio;
	int32						partX;
	int32						partY;
	int32						baseX;
	int32						baseY;
	// the part has its own picture, nothing is resampled (Entry::partDrawn)
	bool						partDrawn;
	// in fLayers: no frame has taken this part yet
	bool						partFresh;
};




/*!	The corner's circle (shape[0]) and the decorator's edge line (shape[1]:
	its colour as a frame word, its width) for effects modes 3 and 6.
*/
static inline void
set_corner(effect_rect& effect, const window_corner& corner,
	const layer_round& round)
{
	effect.shape[0] = corner.centerX;
	effect.shape[1] = corner.centerY;
	effect.shape[2] = corner.radius;
	effect.shape[3] = 1;
	effect.shape[4] = (int32)round.edgeColor;
	effect.shape[5] = corner.lined ? round.edgeWidth : 0;
	effect.shape[6] = 0;
	effect.shape[7] = 0;
}



//!	M11 step 4b: ease out, cubic.
static inline float
ease_out(float t)
{
	if (t >= 1.0f)
		return 1.0f;
	if (t <= 0.0f)
		return 0.0f;
	float rest = 1.0f - t;
	return 1.0f - rest * rest * rest;
}



// Defined in CompositorVulkan.cpp; used by the frame, scratch, slide and
// compare buffers.
bool	compositor_allocate_host_buffer(CompositorVulkan* vk, uint64 bytes,
			VkBuffer* _buffer, VkDeviceMemory* _memory, void** _bits);
// 14 Dec 2026 (performance audit P7): the scratch and slide buffers,
// in the GPU's own memory where it has some; never mapped.
// GPU perf round 1, A4: the blur levels as images (CompositorVulkan.cpp)
bool	compositor_create_level_image(CompositorVulkan* vk, uint32 width,
			uint32 height, VkImage* _image, VkDeviceMemory* _memory,
			VkImageView* _view);
void	compositor_level_images_to_general(CompositorVulkan* vk,
			const VkImage* images, int32 count);
void	compositor_destroy_level_images(CompositorVulkan* vk);
void	compositor_destroy_blank_storage(CompositorVulkan* vk);
// GPU perf round 1: the A7 and A4 switches, read at start
void	compositor_read_effect_switches();
bool	compositor_allocate_device_buffer(CompositorVulkan* vk, uint64 bytes,
			VkBuffer* _buffer, VkDeviceMemory* _memory);


#endif	// COMPOSITOR_PRIVATE_H
