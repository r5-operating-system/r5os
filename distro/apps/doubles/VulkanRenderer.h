/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the board with Vulkan, on the R5 window surface
 * (VK_RFIVE_view_surface), set up like WavePebble 3D
 * (distro/apps/pebble3d/Renderer.cpp). libvulkan is opened at run time, so
 * Doubles starts without it and draws the board with a BView instead
 * (docs/design/DOUBLES.md, "Without a GPU"). Only the render thread calls
 * a VulkanRenderer.
 */
#ifndef DOUBLES_VULKAN_RENDERER_H
#define DOUBLES_VULKAN_RENDERER_H


#include <GraphicsDefs.h>
#include <SupportDefs.h>

#include <vector>

#include "GlassTiles.h"


class Atlas;
class BView;


class VulkanRenderer {
public:
								VulkanRenderer();
								~VulkanRenderer();

			// The view must belong to a window that is shown.
			status_t			Init(BView* view);

			// A CPU device (Lavapipe).
			bool				IsCPU() const;
			uint32				Width() const;
			uint32				Height() const;

			// Makes the swapchain again, for a new size of the view.
			status_t			Resize();

			// Draws and presents one frame. An error means Vulkan cannot
			// go on; the caller falls back to the BView.
			status_t			Draw(const std::vector<Quad>& quads,
									const Atlas& atlas, rgb_color clear);

private:
								VulkanRenderer(const VulkanRenderer&);
			VulkanRenderer&		operator=(const VulkanRenderer&);
				// not implemented: one renderer owns one swapchain

			struct Private;
			Private*			fPrivate;
};


#endif	// DOUBLES_VULKAN_RENDERER_H
