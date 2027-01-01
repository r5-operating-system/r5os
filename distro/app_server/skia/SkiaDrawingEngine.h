/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12 (docs/APP-SERVER-GPU-DRAWING.md, part 4): the DrawingEngine that
 * draws with Skia on the GPU. While it is bound to its window buffer (the
 * GPU mode) every call goes to SkiaPainter and nothing to Painter; while it
 * is bound to the screen (the CPU mode, the direct-window pause) every call
 * is the base class, Painter, as before (decision 1: never mixed).
 *
 * No Skia type in this header (decision 3).
 */
#ifndef SKIA_DRAWING_ENGINE_H
#define SKIA_DRAWING_ENGINE_H


#include "DrawingEngine.h"


class Compositor;
class SkiaGpu;
class SkiaPainter;
class SkiaTarget;
class WindowHWInterface;


class SkiaDrawingEngine : public DrawingEngine {
public:
	// A window's engine: the GPU while bound to windowInterface.
								SkiaDrawingEngine(
									WindowHWInterface* windowInterface,
									SkiaGpu* gpu, Compositor* compositor);
	// An engine on a target of its own (r5-draw-compare, offscreen
	// bitmaps): the GPU while the GPU drawing runs. lockInterface is only
	// used for the locks and for the CPU mode.
								SkiaDrawingEngine(HWInterface* lockInterface,
									SkiaTarget* ownedTarget);
	virtual						~SkiaDrawingEngine();

	// Also asked from other windows' threads (skia_offscreen_sync(),
	// skia_offscreen_lock_source()): no side effect, no lock, fGpu read
	// once (review of #4939, finding 1).
			bool				OnGpu() const;
	// 7 Dec 2026 (Skia CPU, generated/SKIA-CPU-SPEED-PLAN.md option B):
	// Skia draws on the CPU, straight into the window buffer or the
	// bitmap; no recording, no run, no throttle.
			bool				IsRaster() const { return fRaster; }
	// 7 Dec 2026 (audit A3-1, A2-3, owner): this window draws with Skia
	// raster from now on, the others stay on the GPU. The compositor calls
	// it, with every window locked, before it gives the window memory.
			void				SwitchToRaster();
	// 7 Dec 2026 (audit 3.1, 3.7, A3-3): the reset ladder moved the shared
	// device; under the Desktop's lock for all windows, with the engine on
	// the screen. A window engine goes onto gpu, or raster on Skia CPU.
			void				MoveToGpu(SkiaGpu* gpu);
	// An offscreen window's bitmap (skia_offscreen_sync() finds it).
			void				SetTrackedBitmap(ServerBitmap* bitmap);
			void				SetPixelBitmap(ServerBitmap* bitmap);
	// Every pixel of the image has alpha 255 (no glass views): COPY and
	// OVER with one colour use Skia's own blending.
			void				SetOpaque(bool opaque);
	// The window has glass views (SkiaTarget::SetGlass()).
			void				SetGlass(bool glass);
			SkiaTarget*			Target() const { return fTarget; }

	// A read point (part 6): everything drawn so far is in memory when
	// this returns. No-op in the CPU mode. M13 step 4: the warm-up on
	// Lavapipe waits longer than the 5 s default.
			status_t			Finish(bigtime_t timeout = 5000000);

	// The window target's surface size when it is not a window engine.
			bool				SetTargetSize(int32 width, int32 height);
	// The same with an origin (drawing coordinate of surface pixel 0, 0)
	// and the bytes the image starts with (may be NULL).
			bool				AttachSurface(int32 width, int32 height,
									int32 left, int32 top, const uint8* bits,
									uint32 bytesPerRow);
	// Display scaling (R5Scale.h): the factor of an engine on its own
	// target (r5-draw-compare --scale); a window's comes from its
	// WindowHWInterface.
			void				SetScale(float scale);
			void				SetMap(const r5_scale_map& map);
	virtual	r5_scale_map		R5Map() const;
	// #6460: SkiaPainter::SetLineClipping() and StartDrawing()
	virtual	void				R5SetClipping(const void* view,
									uint64 clipping);
	virtual	void				R5StartDrawing(const BRegion& dirty);

	virtual	void				FrameBufferChanged();

	virtual	void				SetCopyToFrontEnabled(bool enable);
	// 6 Dec 2026 (audit A1-1, 1.1, 1.2): the throttle's wait, called by
	// ServerWindow between two batches of messages with no lock held.
	virtual	void				WaitForPendingWork();
	// The compositor took the window's buffer back (an off-screen window)
			void				ReleaseBuffer();
	virtual	void				CopyToFront(BRegion& region);

	virtual	status_t			ReadBitmap(ServerBitmap* bitmap,
									bool drawCursor, BRect bounds);

	virtual	void				ConstrainClippingRegion(const BRegion* region);
	virtual	void				SetDrawState(const DrawState* state,
									int32 xOffset = 0, int32 yOffset = 0);
	virtual	void				SetHighColor(const rgb_color& color);
	virtual	void				SetLowColor(const rgb_color& color);
	virtual	void				SetPenSize(float size);
	virtual	void				SetStrokeMode(cap_mode lineCap,
									join_mode joinMode, float miterLimit);
	virtual	void				SetFillRule(int32 fillRule);
	virtual	void				SetPattern(const struct pattern& pattern);
	virtual	void				SetDrawingMode(drawing_mode mode);
	virtual	void				SetDrawingMode(drawing_mode mode,
									drawing_mode& oldMode);
	virtual	void				SetBlendingMode(source_alpha srcAlpha,
									alpha_function alphaFunc);
	virtual	void				SetFont(const ServerFont& font);
	virtual	void				SetFont(const DrawState* state);
	virtual	void				SetTransform(const BAffineTransform& transform,
									int32 xOffset, int32 yOffset);

	virtual	void				CopyRegion(BRegion* region, int32 xOffset,
									int32 yOffset);
	virtual	void				InvertRect(BRect r);
	virtual	void				DrawBitmap(ServerBitmap* bitmap,
									const BRect& bitmapRect,
									const BRect& viewRect, uint32 options = 0);
	virtual	void				R5DrawBitmap(ServerBitmap* bitmap,
									const BRect& bitmapRect,
									const BRect& viewRect,
									const BRect& realRect, uint32 options);
	virtual	void				DrawArc(BRect r, const float& angle,
									const float& span, bool filled);
	virtual	void				DrawArc(BRect r, const float& angle,
									const float& span, bool filled,
									const BGradient& gradient);
	virtual	void				DrawBezier(BPoint* pts, bool filled);
	virtual	void				DrawBezier(BPoint* pts, bool filled,
									const BGradient& gradient);
	virtual	void				DrawEllipse(BRect r, bool filled);
	virtual	void				DrawEllipse(BRect r, bool filled,
									const BGradient& gradient);
	virtual	void				DrawPolygon(BPoint* ptlist, int32 numpts,
									BRect bounds, bool filled, bool closed);
	virtual	void				DrawPolygon(BPoint* ptlist, int32 numpts,
									BRect bounds, bool filled, bool closed,
									const BGradient& gradient);
	virtual	void				StrokePoint(const BPoint& point,
									const rgb_color& color);
	virtual	void				StrokeRect(BRect rect, const rgb_color& color);
	virtual	void				FillRect(BRect rect, const rgb_color& color);
	virtual	void				FillRegion(BRegion& region,
									const rgb_color& color);
	virtual	void				StrokeRect(BRect rect);
	virtual	void				StrokeRect(BRect rect,
									const BGradient& gradient);
	virtual	void				FillRect(BRect rect);
	virtual	void				FillRect(BRect rect, const BGradient& gradient);
	virtual	void				FillRegion(BRegion& region);
	virtual	void				FillRegion(BRegion& region,
									const BGradient& gradient);
	virtual	void				DrawRoundRect(BRect rect, float xrad,
									float yrad, bool filled);
	virtual	void				DrawRoundRect(BRect rect, float xrad,
									float yrad, bool filled,
									const BGradient& gradient);
	virtual	void				DrawShape(const BRect& bounds, int32 opcount,
									const uint32* oplist, int32 ptcount,
									const BPoint* ptlist, bool filled,
									const BPoint& viewToScreenOffset,
									float viewScale);
	virtual	void				DrawShape(const BRect& bounds, int32 opcount,
									const uint32* oplist, int32 ptcount,
									const BPoint* ptlist, bool filled,
									const BGradient& gradient,
									const BPoint& viewToScreenOffset,
									float viewScale);
	virtual	void				DrawTriangle(BPoint* points,
									const BRect& bounds, bool filled);
	virtual	void				DrawTriangle(BPoint* points,
									const BRect& bounds, bool filled,
									const BGradient& gradient);
	virtual	void				StrokeLine(const BPoint& start,
									const BPoint& end, const rgb_color& color);
	virtual	void				StrokeLine(const BPoint& start,
									const BPoint& end);
	virtual	void				StrokeLine(const BPoint& start,
									const BPoint& end,
									const BGradient& gradient);
	virtual	void				StrokeLineArray(int32 numlines,
									const ViewLineArrayInfo* data);
	virtual	BPoint				DrawString(const char* string, int32 length,
									const BPoint& pt,
									escapement_delta* delta = NULL);
	virtual	BPoint				DrawString(const char* string, int32 length,
									const BPoint* offsets);

	// gpu_debug: the whole GPU drawing of one window as one line, for the
	// compositor's report
	static	void				SetDebug(bool debug);
	// Step 5b: gpu_draw_classic (SkiaPainter::SetClassic()).
	static	void				SetClassic(bool classic);
	// M13, option E (SkiaPainter::SetHardwareBlend())
	static	void				SetHardwareBlend(bool on);
	// Step 5b: SkiaPainter::SetLinearEdges().
	static	void				SetLinearEdges(bool linear);
	// 7 Dec 2026 (Skia CPU): on a CPU device (Lavapipe) new window and
	// bitmap engines draw with Skia's raster backend. On by default; the
	// radeon_hd setting gpu_draw_raster false is the test switch.
	static	void				SetRaster(bool raster);
	static	bool				Raster();
	// Decision 9: Painter's drawing sessions (the CPU path), closed by the
	// compose thread once per compose; the median per 10 s.
	static	void				CloseCpuSessions();
	static	bool				TakeCpuMedian(bigtime_t* _median,
									int32* _count);

private:
			class Draw;
			class WindowTarget;
			class CpuTimer;
			friend class CpuTimer;
			friend class Draw;

			void				_Init();
			bool				_Gpu() const;
			// fGpu read and written as one word: the window's thread reads
			// it without a lock while the compositor moves it (finding 2)
			SkiaGpu*			_GpuNow() const;
			void				_SetGpu(SkiaGpu* gpu);
			void				_Wake();
			// 4 Dec 2026: wait for a run when the drawing since the last
			// one holds too much GPU memory (SkiaTarget::PendingBytes()).
			// 6 Dec 2026: under the target's lock, what the drawing call
			// that just ended needs (kThrottle*); the wait itself is
			// without the target's lock.
			int32				_Throttle(int64* _ticket);
			void				_WaitForTicket(SkiaGpu* gpu, int64 ticket,
									bool inside);
			// 7 Dec 2026 (audit A1-1): the wait inside a message, with
			// the message's locks let go (skia_pause_hook); false when
			// this message cannot let go of them.
			bool				_PauseAndWait(int64 ticket);
			// 7 Dec 2026 (Skia CPU): after 20 ms in one message, lets a
			// waiting window through (the same hook, without a wait)
			void				_YieldIfLong();
			// 7 Dec 2026 (audit 3.1): an offscreen bitmap whose device the
			// reset ladder left draws with Skia raster from then on
			void				_LeaveLostGpu();

			enum {
				kThrottleNone = 0,
				kThrottleWake,		// a run, no wait (run pixel budget)
				kThrottleLater,		// wait between messages
				kThrottleRun,		// now: the run of the last snap
				kThrottleAll		// now: everything drawn so far
			};

private:
			SkiaPainter*		fSkia;
			SkiaTarget*			fTarget;
			bool				fOwnsTarget;
			WindowHWInterface*	fWindowInterface;
			Compositor*			fCompositor;
			SkiaGpu*			fGpu;
			bool				fRaster;
			bool				fOnGpu;
			// set by a drawing call over the limit, taken by
			// WaitForPendingWork()
			int32				fWaitLater;
			ServerBitmap*		fTrackedBitmap;
			ServerBitmap*		fPixelBitmap;
	volatile bigtime_t			fCpuFirst;
	volatile bigtime_t			fCpuLast;
};


#endif	// SKIA_DRAWING_ENGINE_H
