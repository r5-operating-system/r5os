/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * GPU performance round 1, A2 and A3 (docs/GPU-ARCHITECTURE.md, "Scanout
 * buffers and page flip"): the compositor's second scanout buffer and the
 * flip at the vertical blank (gpu_page_flip), and one scanout buffer per
 * further screen (gpu_multi_scanout). Both off by default.
 */
#ifndef COMPOSITOR_SCANOUT_H
#define COMPOSITOR_SCANOUT_H


#include "CompositorPrivate.h"

#include <Region.h>
#include <r5_display_outputs.h>


// A2: buffer 0 is the boot frame buffer (CompositorVulkan::scanout),
// buffer 1 is this one. A frame writes the buffer that is not shown and
// shows it once its fence passed; the next frame waits until the display
// reads it (the flip is no longer pending) before it writes the other.
struct compositor_flip {
	bool						active;
	// A refusal (size, pitch or VRAM) is not tried again
	// until the scanout is a new one.
	uint32						failedGeneration;
	GPUCopy::Scanout			scan;
	VkBuffer					buffer;
	VkDeviceMemory				memory;
	uint32						width;
	uint32						height;
	uint32						pitch;
	uint32						shown;
	// The buffer to show once this frame's fence passed; -1 none.
	int32						queued;
	bool						pending;
	// Going back to buffer 0 for good (stopWhy); buffer 1 goes once
	// buffer 0 is shown again.
	bool						stopping;
	const char*					stopWhy;
	// _TurnOff(): the CPU draws into buffer 0 from now on, so buffer 1 is
	// never shown again (atomic; the compose thread may still end frames).
	int32						cpuOff;
	// A buffer 1 that went while the flip back to buffer 0 was still
	// pending or failed: kept until the display reads buffer 0 again.
	GPUCopy::Scanout			parked;
	// The last flip back to buffer 0 failed: the display may read buffer 1.
	bool						ownFailed;
	// The damage the frame before wrote into the other buffer.
	BRegion						lastDamage;
	r5_display_flip_hook		flip;
	r5_display_flip_pending_hook flipPending;
	// gpu_debug, per 10 s
	int64						flips;
	int64						waits;
	int64						late;
	bigtime_t					waitMax;
	bigtime_t					reportStart;
};


// A3: one further screen's scanout, imported, and its place on the desktop.
struct compositor_screen_scan {
	VkBuffer					buffer;
	VkDeviceMemory				memory;
	uint32						pitch;
	int32						left;
	int32						top;
	uint32						width;
	uint32						height;
};


struct compositor_scan_extra {
	compositor_flip				flip;
	// A3
	bool						multiActive;
	uint32						multiGeneration;
	uint32						multiFailedGeneration;
	int32						mainLeft;
	int32						mainTop;
	uint32						mainWidth;
	uint32						mainHeight;
	int32						screenCount;
	compositor_screen_scan		screens[HWInterface::kR5MaxOutputs];
	bool						multiLogged;
};


// CompositorVulkan.cpp: a VkBuffer over one of app_server's own exports
// that the copy writes (device memory), as the scanout is imported.
bool compositor_scan_import(CompositorVulkan* vk, const uint8 token[16],
	uint64 bytes, VkBuffer* buffer, VkDeviceMemory* memory);
// The same for a back buffer (host memory the compose writes and the copy
// reads), as the single screen's back buffer is imported.
bool compositor_back_import(CompositorVulkan* vk, const uint8 token[16],
	uint64 bytes, VkBuffer* buffer, VkDeviceMemory* memory);


#endif	// COMPOSITOR_SCANOUT_H
