/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12 (docs/APP-SERVER-GPU-DRAWING.md, part 4 "Alpha masks" and part 6
 * "Offscreen BBitmap views"): a drawing engine that draws on the GPU into
 * a ServerBitmap's memory. The pixels are in the bitmap after
 * skia_offscreen_finish() (a read point). No Skia type here, so Haiku's
 * own files (AlphaMask.cpp, OffscreenWindow.cpp) can call it.
 */
#ifndef SKIA_OFFSCREEN_H
#define SKIA_OFFSCREEN_H


#include <SupportDefs.h>

#include "IntRect.h"
#include "R5Scale.h"


class DrawingEngine;
class HWInterface;
class ServerBitmap;


// The GPU engine of `bitmap` (B_RGBA32 or B_RGB32 memory), whose pixel
// (0, 0) is drawing coordinate (origin.left, origin.top). lockInterface
// gives the locks. NULL when the GPU does not draw now (gpu_draw off, the
// CPU mode, no memory): the caller then uses Painter, as before.
// track: an offscreen window's bitmap, which skia_offscreen_sync() finds.
DrawingEngine*	skia_offscreen_engine(HWInterface* lockInterface,
					ServerBitmap* bitmap, const IntRect& origin,
					bool track = false);

// Display scaling: an engine of skia_offscreen_engine() that draws a layer or
// a mask at the size it has on screen. origin is in pixels then.
void			skia_offscreen_set_map(DrawingEngine* engine,
					const r5_scale_map& map);

// Display scaling: Skia raster on a B_RGBA32 bitmap that shows a piece of a
// screen with the grid \a map; origin is in pixels. No pixel of it is
// transparent. Never waits for the GPU; what is drawn is in the bitmap at
// once. NULL as for skia_offscreen_engine().
DrawingEngine*	skia_screen_engine(HWInterface* lockInterface,
					ServerBitmap* bitmap, const IntRect& origin,
					const r5_scale_map& map);

// app_server is about to read this bitmap's pixels (DrawBitmap(), a drag
// bitmap): if the GPU draws into it, its memory is brought up to date.
// The caller holds no drawing engine's lock.
void			skia_offscreen_sync(const ServerBitmap* bitmap);
void			skia_offscreen_untrack(const ServerBitmap* bitmap);

// A read point: everything this engine drew is in the bitmap afterwards.
// upload: the bitmap's memory is copied into the GPU image first (the
// program may have written the bits itself).
status_t		skia_offscreen_finish(DrawingEngine* engine);
status_t		skia_offscreen_upload(DrawingEngine* engine);

// 7 Dec 2026 (audit A1-1): set by ServerWindow around a message that plays
// a picture. When one message draws far more than the GPU has run, the
// drawing waits between two of its drawing calls: release() lets go of the
// Desktop's lock and the window's access, acquire() takes them back and
// brings the clipping and the drawing state up to date. Per thread; the
// call returns the hook it replaces, which the caller puts back.
struct skia_pause_hook {
	void			(*release)(void* cookie);
	void			(*acquire)(void* cookie);
	void*			cookie;
};
const skia_pause_hook*	skia_set_pause_hook(const skia_pause_hook* hook);

// Whether the GPU draws now.
bool			skia_gpu_drawing();

// Step 5c: draw the usual combinations once into a small bitmap, so their
// pipelines are compiled before the first window needs them (a thread of
// its own; it waits for the compose thread).
void			skia_warm_up();


#endif	// SKIA_OFFSCREEN_H
