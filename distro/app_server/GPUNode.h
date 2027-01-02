/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Step I7 of docs/design/INTEL-GPU-PLAN.md (#5335 in app_server): the
 * render node app_server uses and the driver whose settings go with it.
 * Every vendor's driver publishes /dev/gpu/<driver>/<n>; the GPU checks of
 * the compositor, GPUCopy and Skia read the settings of that driver, as
 * EGL and the window system integration do. A thin wrapper over
 * r5_gpu_node.h, the one rule every R5 GPU program uses.
 */

#ifndef GPU_NODE_H
#define GPU_NODE_H

#include <SupportDefs.h>


class GPUNode {
public:
	// The driver of the render node: radeon_hd when /dev/gpu/radeon_hd/0
	// is there (the AMD path stays as it was), else the first driver with
	// a node 0 in /dev/gpu, else radeon_hd. Found once per app_server.
	static	const char*			Driver();
	// "/dev/gpu/<driver>/0"
	static	const char*			Path();
	static	bool				IsAmd();
	static	bool				IsIntel();
	// Intel's own driver has the screens of that card too (intel_gpu_screen), not
	// intel_extreme.
	static	bool				IsIntelWithScreens();
	// The Vulkan driver's short name for the log: "radv", "anv"
	static	const char*			VulkanName();
	// The switch is named in the driver's settings and true. A named
	// switch is the development override on a GPU that renders but is
	// not release-supported (docs/GPU-ARCHITECTURE.md).
	static	bool				NamedTrue(const char* name);
	// The switch is named in the driver's settings and false: something that is
	// on by default is turned off.
	static	bool				NamedFalse(const char* name);
};

#endif
