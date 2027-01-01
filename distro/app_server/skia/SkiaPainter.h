/*
 * SPDX-FileCopyrightText: 2005-2007 Stephan Aßmus <superstippi@gmx.de>
 * SPDX-FileCopyrightText: 2008 Andrej Spielmann <andrej.spielmann@seh.ox.ac.uk>
 * SPDX-FileCopyrightText: 2015 Julian Harnath <julian.harnath@rwth-aachen.de>
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12 (docs/APP-SERVER-GPU-DRAWING.md, part 4): Painter's drawing calls on
 * the GPU. The geometry before rasterisation (pixel alignment, pen size
 * rules, the ellipse and rectangle alignment, the shape iteration) follows
 * Painter.cpp line for line, so both engines start from the same numbers.
 * Skia only computes coverage; Haiku's integer blend formulas of every
 * drawing mode run in one R5 runtime shader on the GPU.
 *
 * The class follows Haiku's src/servers/app/drawing/Painter/Painter.h,
 * distributed under the MIT License; its authors are listed above.
 *
 * Only app_server's Skia code includes this header (decision 3).
 */
#ifndef SKIA_PAINTER_H
#define SKIA_PAINTER_H


#include <AffineTransform.h>
#include <Font.h>
#include <GraphicsDefs.h>
#include <InterfaceDefs.h>
#include <Locker.h>
#include <Rect.h>
#include <Region.h>

#include <functional>
#include <memory>
#include <vector>

#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPath.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkBlender.h"
#include "include/core/SkShader.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"

#include "R5Scale.h"
#include "R5ThinLines.h"
#include "ServerFont.h"
#include "SkiaGpu.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "MemoryRows.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
struct r5_raster_gradient;
// SPDX-SnippetEnd


class AlphaMask;
class BGradient;
class DrawState;
class ServerBitmap;
class SkiaGpu;
struct escapement_delta;

namespace skgpu { namespace graphite { class Recorder; class Recording; } }


/*!	One GPU image that a SkiaPainter draws into: a window's image (its
	pixels end up in the M11 window buffer), an offscreen bitmap's image,
	or a test image of r5-draw-compare. Surface pixel (0, 0) is screen
	pixel (Left(), Top()).
*/
class SkiaTarget {
public:
	// 7 Dec 2026 (Skia CPU, generated/SKIA-CPU-SPEED-PLAN.md option B):
	// raster draws with Skia's CPU backend, without a recorder, straight
	// into memory; gpu is then NULL.
								SkiaTarget(SkiaGpu* gpu, bool raster = false);
	virtual						~SkiaTarget();

			bool				Lock() { return fLock.Lock(); }
	// 7 Dec 2026 (audit 1.15): never waits; true when the lock is held.
			bool				TryLock()
									{ return fLock.LockWithTimeout(0) == B_OK; }
			void				Unlock() { fLock.Unlock(); }

	// Under the lock. A new size makes a new image: the pixels of the
	// old one that overlap on screen are copied on the GPU, the rest is
	// set from initialBits (the buffer's current bytes, may be NULL).
	// M13 step 4: a window's new size that fits in its VkImage keeps that
	// VkImage and the surface, with a new SkiaImage of the new size.
			bool				SetSurface(int32 width, int32 height,
									int32 left, int32 top,
									const uint8* initialBits,
									uint32 bytesPerRow);
			void				SetOrigin(int32 left, int32 top);
	// Under the lock: the memory's bytes into the image (an offscreen
	// bitmap the program wrote itself, part 6 point 2).
			bool				Upload(const uint8* bits, uint32 bytesPerRow);
	// After a read point: the next drawing uploads UploadSource() first.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU perf round 1, A14: unless the memory is still what the image
	// holds. #5587: fKnownRows has a hash of each row of the memory the
	// image matches; Deliver() keeps it up to date for the rows it writes
	// (MemoryRows.h). ImageUploads() when a run takes the drawing.
			uint32				ImageUploads();
			void				ForgetKnown();
			void				SetUploadPending(bool delivered = false);
	virtual	bool				MemorySource(const uint8** _bits,
									size_t* _bytesPerRow, int32* _rows)
									{ return false; }
	// SPDX-SnippetEnd
			void				UploadIfPending();
	virtual	bool				UploadSource(const uint8** _bits,
									uint32* _bytesPerRow) { return false; }
			void				DropGpu();
	// The device is being left in place. Drops the pointers and does not
	// call Vulkan.
			void				LeakGpu();
	// M13 step 2: under the lock, the compositor took the window's buffer
	// back (an off-screen window): the image goes too, so its memory is
	// freed; the next SetSurface() makes a new one.
			void				ReleaseSurface();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU perf round 1, A11: under the lock, at the start of a draw: a
	// spare image not used for a second goes (gpu_draw_spare_image)
			void				DropStaleSpare();
	// SPDX-SnippetEnd

	// M13 step 2: a window's target draws into an image of its own that
	// the compositor samples (SkiaGpu::NewImage()); the others into one
	// of Graphite's, read back into memory.
	virtual	bool				UsesSharedImage() const { return false; }
	// Under the lock: the image the surface draws into, or NULL.
			SkiaImage*			SharedImage() const { return fImage.Get(); }

	// Step 5c: textures of bitmaps drawn into this target. A bitmap
	// app_server owns is kept while its generation is unchanged. A client
	// bitmap is kept while a sample of its bytes matches, and a full hash
	// every 32 lookups confirms the sample.
			sk_sp<SkImage>		FindTexture(const void* id, const uint8* bits,
									int32 length, int32 width, int32 height,
									int32 bytesPerRow, int32 space, bool raw,
									uint32 generation, bool owned,
									bool* _hasFullHash = NULL,
									uint64* _fullHash = NULL,
									bool* _streaming = NULL);
	// M13 step 1: the GPU image of a gradient's colours (the 256-entry
	// ramp, or a vertical gradient's column), kept per target while the
	// same colours come again; under the lock. NULL when it cannot be
	// uploaded.
			sk_sp<SkImage>		GradientImage(const SkBitmap& colors);
			void				KeepTexture(const void* id, const uint8* bits,
									int32 length, int32 width, int32 height,
									int32 bytesPerRow, int32 space, bool raw,
									uint32 generation, bool owned,
									const sk_sp<SkImage>& image,
									bool hasFullHash = false,
									uint64 fullHash = 0,
									bool streaming = false);
			bool				HasSurface() const
									{ return fSurface != nullptr; }
	// Every pixel has alpha 255 (a window without glass views, an opaque
	// compare background): Skia's own blending then gives Haiku's result
	// for B_OP_COPY and B_OP_OVER with one colour, without a copy of the
	// destination (owner, 15 Nov 2026). Set without the lock.
			void				SetOpaque(bool opaque) { fOpaque = opaque; }
			bool				IsOpaque() const { return fOpaque; }
	// A window with glass views (#6146): an edge drawn with B_OP_COPY or
	// B_OP_OVER on a pixel with alpha below 255 keeps that see-through. Not
	// for bitmaps: Haiku programs expect alpha 255 there.
			void				SetGlass(bool glass) { fGlass = glass; }
			bool				IsGlass() const { return fGlass; }

			int32				Left() const { return fLeft; }
			int32				Top() const { return fTop; }
			int32				Width() const { return fWidth; }
			int32				Height() const { return fHeight; }

			SkSurface*			Surface() const { return fSurface.get(); }
			SkCanvas*			Canvas() const;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (review of #4939, finding 8): area (screen pixels) is what
	// the caller draws into; the scratch (the coverage image; lcd: with
	// Skia's subpixel geometry from the Antialiasing tab, Q5) covers only
	// that, grown when needed, never larger than the window. Since 14 Dec
	// 2026 (audit P15) a GPU target's too, in steps of 128 pixels.
	// ScratchRect() turns a screen rectangle into the scratch's own pixels.
			SkSurface*			Scratch(bool lcd, const SkIRect& area);
			SkIRect				ScratchRect(const SkSurface* scratch,
									const SkIRect& screen) const;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (Skia CPU): what was drawn into rect of a scratch
	// surface, as an image. A raster target wraps the scratch memory (no
	// copy): use the image before the scratch is drawn into again.
			sk_sp<SkImage>		ScratchImage(SkSurface* scratch,
									const SkIRect& rect);
	// SPDX-SnippetEnd
			skgpu::graphite::Recorder* Recorder() const
									{ return fRecorder; }
			SkiaGpu*			Gpu() const { return fGpu; }

	// 7 Dec 2026 (Skia CPU): a raster target draws on the CPU at once;
	// nothing is recorded, snapped or delivered.
			bool				IsRaster() const { return fRaster; }
	// A raster target whose SetSurface() bits are the memory it draws
	// into (a window buffer, a bitmap), not a copy of them.
	virtual	bool				WrapsBits() const { return false; }
	// A raster target's read point (SkiaDrawingEngine::Finish()), under
	// the lock: what was drawn goes where a run would deliver it.
	virtual	void				RasterFinish() {}
	// 7 Dec 2026 (audit A3-1, A2-3, owner: "Skia CPU voor dat venster"):
	// under the lock, a GPU target becomes a raster one for good. Its
	// images, textures and unsnapped drawing go; the recorder stays until
	// the owner removes the target from SkiaGpu. The next SetSurface()
	// wraps the window's memory.
			void				MakeRaster();
	// 7 Dec 2026 (audit 3.1): under the lock, after LeakGpu(): the target
	// on the device of gpu, or raster with NULL (the reset ladder).
			void				SetGpu(SkiaGpu* gpu);

	// Under the lock: screen pixels that changed and must be copied out.
			void				AddDamage(const BRegion& screen);
			void				AddDamage(const BRect& screen);
			void				MarkDrawn();

	// 4 Dec 2026 (app_server out of memory under Skia): GPU memory that
	// the drawing since the last Snap() holds until its run is done, under
	// the lock. Every copy of the destination or of the coverage image,
	// and every texture made from CPU memory, is a new GPU image that
	// Graphite only allocates at the snap and frees after the run; a
	// program that draws faster than the GPU runs (DrawPicture() of
	// hundreds of full-window gradients on Lavapipe) made them without a
	// bound. Over SkiaGpu::PendingLimit() the drawing thread waits for a
	// run (SkiaDrawingEngine::Draw), as Painter draws synchronously.
			void				AddPendingBytes(int32 width, int32 height);
			size_t				PendingBytes() const
									{ return fPendingBytes; }
	// After a wait that did not end in a run (a timeout, a blocked
	// compose), no further wait until the next Snap().
			void				SetThrottleOff() { fThrottleOff = true; }
			bool				ThrottleOff() const { return fThrottleOff; }
	// 6 Dec 2026 (audit A4-4, 1.1): the ticket of the run that took the
	// last Snap(); SkiaGpu::RunWork sets it under the lock. The drawing
	// thread waits for that run only.
			void				SetSnapTicket(int64 ticket)
									{ fSnapTicket = ticket; }
			int64				SnapTicket() const { return fSnapTicket; }
	// 6 Dec 2026 (audit A4-5): the pixels drawn since the last Snap(),
	// every draw, also the one-colour fills PendingBytes() leaves out.
	// Not memory: the work the next run has. Over SkiaGpu::
	// RunPixelBudget() the drawing asks for a run (SkiaGpu::Wake()) and
	// never waits, so a run stays short for the windows behind it. Both
	// counters go to the gpu_debug draw profile at the snap.
			void				AddPendingPixels(int32 width, int32 height);
			int64				PendingPixels() const
									{ return fPendingPixels; }
	// The calling thread still holds the lock (a nested drawing call).
			bool				IsLockedByCaller() const
									{ return fLock.IsLocked(); }

	// SkiaGpu::RunWork, under the lock.
			bool				HasWork() const { return fRecorded; }
	// A window inside BeginUpdate()..EndUpdate() (Haiku turns copy to
	// front off for it): RunWork leaves its drawing for a later run, so
	// a half-drawn update is never composed (5625U stick, 16 Nov 2026:
	// the Settings list flickered under the pointer). Under the lock.
			void				SetHeld(bool held);
			bool				Held(bigtime_t now) const;
			std::unique_ptr<skgpu::graphite::Recording> Snap(
									BRegion& screenDamage,
									bigtime_t* _firstDraw);

	// Where the pixels go; called by RunWork under the lock, right after
	// Snap(). The returned cookie is handed to Deliver().
	virtual	void*				PrepareDelivery() = 0;
	// Compose thread, without the target lock: the pixels of screenFrame
	// (rows of bytesPerRow, BGRA, straight alpha as Haiku keeps them) for
	// the damage of that snap. Must also release the cookie.
	virtual	void				Deliver(void* cookie,
									const BRegion& screenDamage,
									const clipping_rect& screenFrame,
									const uint8* bits, uint32 bytesPerRow)
									= 0;
	virtual	void				DeliveryFailed(void* cookie) = 0;
	// M13 step 2, for UsesSharedImage(): instead of Deliver(), after the
	// run's submit, without the target lock. image is the one the snap
	// drew into; it is ready for the compose's sampler. Must also release
	// the cookie.
	virtual	void				Drawn(void* cookie,
									const BRegion& screenDamage,
									SkiaImage* image) {}

protected:
			SkiaGpu*			fGpu;
			BLocker				fLock;
			skgpu::graphite::Recorder* fRecorder;
			sk_sp<SkSurface>	fSurface;
			BReference<SkiaImage> fImage;
			sk_sp<SkSurface>	fScratch;
			sk_sp<SkSurface>	fScratchLcd;
			bool				fScratchLcdRGB;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
			SkIPoint			fScratchOrigin = { 0, 0 };
			SkIPoint			fScratchLcdOrigin = { 0, 0 };
	// SPDX-SnippetEnd
			int32				fLeft;
			int32				fTop;
			int32				fWidth;
			int32				fHeight;
			BRegion				fDamage;
			bool				fRecorded;
			bigtime_t			fFirstDraw;
			bigtime_t			fHeldSince;
			bool				fUploadPending;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU perf round 1, A14: the memory's rows when the image last held
	// the same bytes. fUploads counts the images' uploads: a drawing that
	// was taken before the last one says nothing about this image.
	// fKnownLock is taken last; the draw thread delivers without fLock.
			BLocker				fKnownLock;
			MemoryRows			fKnownRows;
			uint32				fUploads = 0;
	// SPDX-SnippetEnd
	volatile bool				fOpaque;
	volatile bool				fGlass = false;
			// 7 Dec 2026 (Skia CPU)
			bool				fRaster;
			const uint8*		fRasterBits;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU perf round 1, A11: the window's last VkImage (its owner) and
	// the surface that wraps it, kept after a moved origin
			BReference<SkiaImage> fSpare;
			sk_sp<SkSurface>	fSpareSurface;
			bigtime_t			fSpareUsed = 0;
			void				_DropSpare();
	// SPDX-SnippetEnd

			bool				_SetRasterSurface(int32 width, int32 height,
									int32 left, int32 top,
									const uint8* initialBits,
									uint32 bytesPerRow);

			struct Texture {
				const void*			id;
				int32				width;
				int32				height;
				int32				bytesPerRow;
				int32				space;
				bool				raw;
				// A bitmap app_server owns is identified by its generation.
				// A client bitmap keeps the hash of all its bytes (6 Dec
				// 2026, audit A2-2: a sample missed changes between its
				// words). sample and lookups are no longer read.
				int32				length;
				uint32				generation;
				bool				owned;
				uint64				sample;
				uint64				hash;
				uint32				lookups;
				sk_sp<SkImage>		image;
				bigtime_t			used;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// GPU performance round 1, A8: draws in a row whose bytes
				// changed, the draws uploaded since without a hash, and
				// whether this image was kept without one.
				uint32				changed;
				uint32				skipped;
				bool				hashless;
				// SPDX-SnippetEnd
			};
			std::vector<Texture>	fTextures;

			struct Gradient {
				// 6 Dec 2026 (audit 4.9): compared first, then the bytes
				uint64				hash;
				std::vector<uint8>	bits;
				int32				width;
				int32				height;
				sk_sp<SkImage>		image;
				bigtime_t			used;
			};
			std::vector<Gradient>	fGradients;
			size_t				fTextureBytes = 0;
			size_t				fPendingBytes = 0;
			bool				fThrottleOff = false;
			int64				fSnapTicket = 0;
			int64				fPendingPixels = 0;
			// 7 Dec 2026 (audit 1.15): drew another target's image since
			// the last Snap(); RunWork inserts it after that one
			bool				fReadsTargets = false;
public:
	// Under the lock.
			void				SetReadsTargets() { fReadsTargets = true; }
			bool				TakeReadsTargets()
								{
									bool reads = fReadsTargets;
									fReadsTargets = false;
									return reads;
								}
};


/*!	7 Dec 2026 (audit 1.15): the target of an offscreen window that draws
	bitmap on the GPU of reader, locked without a wait, its memory uploaded
	if the program wrote it after a read point, and marked so its drawing
	goes into the next run. NULL when there is none, when it is reader
	itself, draws with Skia raster, or is busy right now: the caller then
	reads the bitmap's memory. The caller unlocks it after its drawing.
	Defined in SkiaOffscreen.cpp.
*/
SkiaTarget*		skia_offscreen_lock_source(const ServerBitmap* bitmap,
					SkiaTarget* reader);
// 7 Dec 2026 (audit 1.15): what DrawBitmap() makes in memory of a B_RGB32
// bitmap it does not draw as it is, made on target's GPU from image (an
// offscreen window's). Defined in SkiaOffscreen.cpp.
sk_sp<SkImage>	skia_convert_source_image(SkiaTarget* target,
					sk_sp<SkImage> image, bool opaque);


class SkiaPainter {
public:
	// Step 5b: the classic look (AGG-like linear coverage, Haiku's hinting
	// and subpixel choice) instead of light hinting and clean grayscale
	// text. gpu_draw_classic true in the radeon_hd settings.
	static	void				SetClassic(bool classic);
	// M13, option E: gpu_draw_hardware_blend false keeps the R5 shader
	// (with the copy of the destination) for bitmaps too; a test switch
	static	void				SetHardwareBlend(bool on);
	static	bool				Classic();
	// Step 5b: anti-aliased edges mixed in linear light (a coverage pass
	// per shape). Off by default: thin dark lines on a light background
	// come out lighter and uneven, and the pass costs time (side-by-side
	// sheet, 16 Nov 2026); gpu_draw_linear_edges true turns it on.
	static	void				SetLinearEdges(bool linear);

								SkiaPainter();
								~SkiaPainter();

			void				SetTarget(SkiaTarget* target);
	// 7 Dec 2026 (audit 3.1): the device went; what the painter keeps of
	// it is left, not freed (as SkiaTarget::LeakGpu()).
			void				LeakGpu();
			SkiaTarget*			Target() const { return fTarget; }
	// Display scaling (R5Scale.h): from the coordinates of the drawing calls
	// to the target's pixels. Every call and the clipping stay logical;
	// Target() is in pixels. The identity map is the drawing without it.
			void				SetMap(const r5_scale_map& map);
			const r5_scale_map&	Map() const { return fMap; }
	// #6460 (R5ThinLines.h): lines of one width at a scale that is not
	// whole. The caller of these holds the target's lock, except for
	// SetLineClipping(), which goes with ConstrainClipping().
			bool				RemembersLines() const
									{ return fScaled && fLines.IsActive(); }
			void				SetLineClipping(const void* view,
									uint64 clipping);
			void				StartDrawing(const BRegion& dirty);
			void				ForgetLines();
			void				AnnounceLine(BPoint a, BPoint b);
	// how far from a shape, in units, its call can change a pixel
			int32				LineReach() const
									{ return RemembersLines() ? 5 : 0; }
	// what a drawing call changed, in pixels: with the pixels a rounded or
	// smoothed edge can reach outside it
			void				DamageToReal(BRegion& region) const;

	// state, as Painter
			void				SetDrawState(const DrawState* state,
									int32 xOffset, int32 yOffset);
			void				ConstrainClipping(const BRegion* region);
			const BRegion*		ClippingRegion() const
									{ return fLogicalClipping; }
			void				SetTransform(BAffineTransform transform,
									int32 xOffset, int32 yOffset);
			bool				IsIdentityTransform() const
									{ return fIdentityTransform; }
			void				SetHighColor(const rgb_color& color)
									{ fHighColor = color; }
			rgb_color			HighColor() const { return fHighColor; }
			void				SetLowColor(const rgb_color& color)
									{ fLowColor = color; }
			rgb_color			LowColor() const { return fLowColor; }
			void				SetPenSize(float size) { fPenSize = size; }
			float				PenSize() const { return fPenSize; }
			void				SetStrokeMode(cap_mode cap, join_mode join,
									float miterLimit);
			void				SetFillRule(int32 rule) { fFillRule = rule; }
			void				SetPattern(const pattern& p) { fPattern = p; }
			pattern				Pattern() const { return fPattern; }
			void				SetDrawingMode(drawing_mode mode)
									{ fDrawingMode = mode; }
			drawing_mode		DrawingMode() const { return fDrawingMode; }
			void				SetBlendingMode(source_alpha src,
									alpha_function fnc);
			void				SetFont(const ServerFont& font);
			void				SetFont(const DrawState* state);
			const ServerFont&	Font() const { return fFont; }
			void				SetRendererOffset(int32 x, int32 y);

	// geometry, as Painter
			BRect				AlignRect(BRect rect) const;
			BRect				ClipRect(BRect rect) const;
			BRect				TransformAndClipRect(BRect rect) const;
			BRect				AlignAndClipRect(BRect rect) const;
			BRect				TransformAlignAndClipRect(BRect rect) const;
			void				AlignEllipseRect(BRect* rect,
									bool filled) const;
			BRect				Bounds() const;

	// drawing, as Painter; the touched rectangle in screen coordinates
			void				StrokeLine(BPoint a, BPoint b);
			void				StrokeLine(BPoint a, BPoint b,
									const BGradient& gradient);
			bool				StraightLine(BPoint a, BPoint b,
									const rgb_color& c);
			BRect				DrawTriangle(BPoint p1, BPoint p2, BPoint p3,
									bool fill, const BGradient* gradient);
			BRect				DrawPolygon(BPoint* p, int32 count,
									bool filled, bool closed,
									const BGradient* gradient);
			BRect				DrawBezier(BPoint* p, bool filled,
									const BGradient* gradient);
			BRect				DrawShape(int32 opCount, const uint32* opList,
									int32 ptCount, const BPoint* points,
									bool filled, const BPoint& offset,
									float scale, const BGradient* gradient);
			BRect				StrokeRect(const BRect& r,
									const BGradient* gradient);
			void				StrokeRect(const BRect& r,
									const rgb_color& c);
			BRect				FillRect(const BRect& r,
									const BGradient* gradient);
			void				FillRect(const BRect& r, const rgb_color& c);
			void				FillRectNoClipping(const clipping_rect& r,
									const rgb_color& c);
			void				FillRegionNoClipping(const BRegion& region,
									const rgb_color& c);
			BRect				DrawRoundRect(const BRect& r, float xRadius,
									float yRadius, bool filled,
									const BGradient* gradient);
			BRect				DrawEllipse(BRect r, bool fill,
									const BGradient* gradient);
			BRect				DrawArc(BPoint center, float xRadius,
									float yRadius, float angle, float span,
									bool filled, const BGradient* gradient);
			BRect				DrawBitmap(const ServerBitmap* bitmap,
									BRect bitmapRect, BRect viewRect,
									uint32 options);
			// the same, with the place in pixels known
			BRect				R5DrawBitmap(const ServerBitmap* bitmap,
									BRect bitmapRect, BRect viewRect,
									const BRect& realRect, uint32 options);
			BRect				FillRegion(const BRegion* region,
									const BGradient* gradient);
			BRect				InvertRect(const BRect& r);
			void				CopyRegion(const BRegion& region,
									int32 xOffset, int32 yOffset,
									BRegion& _touched);

	// text (step 4); the pen position stays ServerFont's
	// M13 step 1: _advance gets the layout's pen advance (the x of
	// GlyphLayoutEngine's Finish()), and _pen the absolute pen after the
	// last glyph when the positions come from an offset array. Both stay
	// untouched when nothing was laid out, so that call is the only layout.
			BRect				DrawString(const char* string, uint32 length,
									BPoint baseLine,
									const escapement_delta* delta,
									const BPoint* offsets,
									double* _advance = NULL,
									BPoint* _pen = NULL);

private:
			// what the R5 shader blends (SkiaPainter.cpp, _Composite())
			struct Source {
				Source()
					:
					useColors(false),
					forceSolidHigh(false),
					special(0),
					blendAlpha(0),
					lcd(false),
					sampling(0)
				{
				}

				bool				useColors;
				sk_sp<SkShader>		colors;
				bool				forceSolidHigh;
				int					special;
				int					blendAlpha;
				rgb_color			specialColor;
				bool				lcd;
				// text: Skia's text gamma, not the linear blend (step 5b)
				bool				text = false;
				// Painter's scaled bitmap sampling (1 nearest, 2 bilinear)
				int					sampling;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// 6 Dec 2026: every colour of `colors` has alpha 255
				bool				opaque = false;
				// SPDX-SnippetEnd
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// 7 Dec 2026 (Skia CPU): the gradient of colors for the
				// C++ blend of a raster target (SkiaRasterBlend.h)
				std::shared_ptr<r5_raster_gradient>	cpuGradient;
				// review of #4939, finding 9: with cpuGradient, colors is
				// not made; _Composite() makes it from this when it draws
				// with the shader after all
				const BGradient*	gradient = NULL;
				// SPDX-SnippetEnd
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// 14 Dec 2026 (audit P13): an unscaled bitmap on a raster
				// target, its pixel (0, 0) at screen (rasterLeft, rasterTop):
				// the C++ blend reads it as it is, without drawing `colors`
				// into a bitmap first
				sk_sp<SkImage>		rasterImage;
				int32				rasterLeft = 0;
				int32				rasterTop = 0;
				// SPDX-SnippetEnd
				float				destOrigin[2];
				float				srcSize[2];
				float				scale[2];
				float				srcShift[2];
			};

			float				_Align(float coord, bool round,
									bool centerOffset) const;
			void				_Align(BPoint* point,
									bool centerOffset = true) const;
			void				_Align(BPoint* point, bool round,
									bool centerOffset) const;
			BRect				_Clipped(const BRect& rect) const;
			BRect				_TransformBounds(const BRect& rect) const;
			SkMatrix			_Matrix() const;
	// Display scaling: a shape without a transform of the program lies on
	// whole pixels, as it does at 100 %
			bool				_Snaps() const
									{ return fScaled && fIdentityTransform; }
			SkIRect				_ToReal(const SkIRect& rect) const;
			SkRect				_ToReal(float left, float top, float right,
									float bottom) const;
			float				_RealPen() const;
			BPoint				_RealPenPoint(BPoint point) const;
			void				_FillPixels(const BRegion& region,
									const BGradient* gradient);
			bool				_StrokeStraight(BPoint a, BPoint b,
									const BGradient* gradient);
			bool				_EvenLines() const;
			bool				_LineColor(const BGradient* gradient,
									uint32& _color) const;
			void				_FillSpares(const r5_thin_pixels& pixels);
			bool				_EvenLine(const r5_edges& units,
									const rgb_color* color,
									const BGradient* gradient);
			bool				_EvenFrame(const r5_edges& units,
									const rgb_color* color,
									const BGradient* gradient);
			void				_EvenFill(const r5_edges& units, bool solid,
									uint32 color, r5_thin_pixels& _pixels);
			void				_AddPainted(const r5_thin_pixels& pixels);
			void				_CoverLines(const clipping_rect& units);
			void				_EvenRound(BPoint leftTop, BPoint rightBottom,
									bool filled, R5ThinLines::round_kind kind,
									SkRect& outside, SkRect& inside,
									float* outerRadii = NULL,
									float* innerRadii = NULL);

	// onPixels: the path is in the target's pixels already
			BRect				_FillPath(const SkPath& path,
									const BGradient* gradient,
									bool onPixels = false);
			void				_DrawTextLines(SkCanvas* canvas,
									const class GlyphCollector& collector,
									const SkPaint& ink);
			int					_AlphaKind() const;
			bool				_DirectColor(bool forceSolidHigh,
									bool* _draw, SkColor* _color) const;
			void				_DirectDraw(const SkIRect& bounds,
									const SkMatrix& matrix,
									const std::function<void(SkCanvas*)>& draw);
			BRect				_StrokePath(const SkPath& path,
									cap_mode cap, const BGradient* gradient,
									bool onPixels = false);
			BRect				_DrawCoverage(const SkRect& bounds,
									const SkPath* path, const SkPaint* paint,
									const SkRRect* rrect, bool oval,
									const BGradient* gradient,
									bool onPixels = false);
			void				_FillSolid(const BRegion& region,
									const rgb_color& color, bool clip);
			void				_FillSolidPixels(BRegion& rects,
									const rgb_color& color, bool clip);
			bool				_Composite(const SkIRect& bounds,
									const sk_sp<SkImage>& coverage,
									const Source& source);
			void				_ClipRects(const SkIRect& bounds,
									BRegion& _rects) const;
			sk_sp<SkShader>		_MaskShader(const SkIRect& bounds);
			sk_sp<SkShader>		_MaskImageShader(const SkIRect& bounds);
			sk_sp<SkShader>		_GradientShader(const BGradient& gradient,
									bool* _ok, bool* _opaque = NULL,
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
									std::shared_ptr<r5_raster_gradient>*
										_cpu = NULL);
			bool				_RasterComposite(const SkIRect& bounds,
									const SkIPoint& coverageOrigin,
									const sk_sp<SkImage>& coverage,
									const sk_sp<SkShader>& mask,
									const Source& source,
									const BRegion& rects);
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool				_ReadsDestination(const Source& source) const;
			bool				_DirectGradient(const SkIRect& bounds,
									const BGradient& gradient,
									const SkPaint* shapePaint, bool edges,
									bool onPixels,
									const std::function<void(SkCanvas*,
										const SkPaint&)>& draw);
			// SPDX-SnippetEnd

private:
			SkiaTarget*			fTarget;
			r5_scale_map		fMap;
			bool				fScaled;
			R5ThinLines			fLines;
			uint64				fClippingCount;
			// the place in pixels, during R5DrawBitmap()
			const BRect*		fBitmapPlace;

			bool				fSubpixelPrecise;
			bool				fIdentityTransform;
			BAffineTransform	fTransform;
			float				fPenSize;
	// in the target's pixels; the logical one without scaling
			const BRegion*		fClippingRegion;
			const BRegion*		fLogicalClipping;
			BRegion				fLogicalCopy;
			BRegion				fRealClipping;
			drawing_mode		fDrawingMode;
			source_alpha		fAlphaSrcMode;
			alpha_function		fAlphaFncMode;
			cap_mode			fLineCapMode;
			join_mode			fLineJoinMode;
			float				fMiterLimit;
			int32				fFillRule;
			pattern				fPattern;
			rgb_color			fHighColor;
			rgb_color			fLowColor;
			int32				fPatternX;
			int32				fPatternY;
			int32				fRendererX;
			int32				fRendererY;
			ServerFont			fFont;
			bool				fAntialiasText;
			bool				fHasAlphaMask;
			AlphaMask*			fAlphaMask;
			BReference<AlphaMask> fCachedMask;
			SkiaTarget*			fCachedMaskTarget;
			int32				fCachedMaskX;
			int32				fCachedMaskY;
			BPoint				fCachedMaskOrigin;
			size_t				fCachedMaskSize;
			uint8				fCachedMaskOutside;
			bool				fCachedMaskInverted;
			bool				fCachedMaskClipped;
			SkIRect				fCachedMaskBounds;
			sk_sp<SkShader>		fCachedMaskShader;
			// 6 Dec 2026 (audit A2-1): AlphaMask::Generation()
			int32				fCachedMaskGeneration;
};


#endif	// SKIA_PAINTER_H
