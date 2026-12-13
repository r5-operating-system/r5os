/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: drawing with Vulkan into a BView, on the R5 window surface
 * (VK_RFIVE_view_surface), the way VulkanTeapot --window does. Only the
 * render thread calls a Renderer.
 */
#ifndef WAVEPEBBLE3D_RENDERER_H
#define WAVEPEBBLE3D_RENDERER_H


#include <SupportDefs.h>

#include "Counter.h"
#include "Math3D.h"
#include "World.h"


class BView;


struct FrameScene {
	float				viewProj[16];
	Point3				camera;
	Point3				light;		// towards the sun
	float				wallZ;		// the back wall
	const PebbleDraw*	pebbles;
	int32				pebbleCount;
	const PixelRect*	squares;	// the frame counter
	int32				squareCount;
};


class Renderer {
public:
	enum {
		kMaxPebbles = 30,
		kMaxSquares = 2048
	};

								Renderer();
								~Renderer();

			// The view must belong to a window that is shown.
			status_t			Init(BView* view);

			// A CPU device (Lavapipe): fewer pebbles, no MSAA.
			bool				IsCPU() const;
			uint32				Width() const;
			uint32				Height() const;
			// True with FIFO, where every present reaches the screen. With
			// MAILBOX or IMMEDIATE a newer present can replace one that was
			// never shown (docs/design/PEBBLE-3D.md, "Frame rate").
			bool				EveryPresentShown() const;

			// Makes the swapchain again, for a new window size.
			status_t			Resize();

			// Draws and presents one frame. presented is true when the
			// present was accepted. An error means drawing cannot go on.
			status_t			DrawFrame(const FrameScene& scene, bool& presented);

private:
			struct Private;
			Private*			fPrivate;
};


#endif	// WAVEPEBBLE3D_RENDERER_H
