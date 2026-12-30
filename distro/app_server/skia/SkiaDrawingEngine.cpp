/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12: SkiaDrawingEngine (SkiaDrawingEngine.h). In the GPU mode each call
 * computes its bounds as Haiku's DrawingEngine.cpp does (Copyright
 * 2001-2018 Haiku, Inc., MIT; followed, not copied) and draws with
 * SkiaPainter; the changed pixels reach the window buffer when the compose
 * thread has run the recording (SkiaGpu::RunWork), and only then are they
 * reported as damage.
 */


#include "SkiaDrawingEngine.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>

#include <Autolock.h>
#include <ObjectList.h>

#include <algorithm>

#include "Compositor.h"
#include "DrawState.h"
#include "Painter.h"
#include "ServerBitmap.h"
#include "WindowBuffer.h"
#include "WindowHWInterface.h"

#include "SkiaGpu.h"
#include "SkiaOffscreen.h"
#include "SkiaPainter.h"


static bool sDebug = false;
// 7 Dec 2026 (Skia CPU): SetRaster()
static bool sRaster = true;

// Decision 9, Painter's side: one drawing session of a window is its first
// drawing call since the last compose until its last one returned (Painter
// writes the buffer directly). Window engines register here.
static BLocker sCpuLock("draw cpu");
// 7 Dec 2026 (audit A1-1): this thread's message may let go of its locks
static __thread const skia_pause_hook* sPauseHook = NULL;
// 7 Dec 2026 (Skia CPU, the hang of run a): when this thread last took
// its locks, and how long one message holds them before it lets a waiting
// window through (_YieldIfLong())
static __thread bigtime_t sPauseSince = 0;
static const bigtime_t kYieldAfter = 20000;
static BObjectList<SkiaDrawingEngine, false> sCpuEngines(20);
static bigtime_t sCpuSamples[256];
static int32 sCpuCount = 0;


class SkiaDrawingEngine::CpuTimer {
public:
	CpuTimer(SkiaDrawingEngine* engine)
		:
		fEngine(sDebug && engine->fWindowInterface != NULL ? engine : NULL)
	{
		if (fEngine != NULL && fEngine->fCpuFirst == 0)
			fEngine->fCpuFirst = system_time();
	}

	~CpuTimer()
	{
		if (fEngine != NULL)
			fEngine->fCpuLast = system_time();
	}

private:
	SkiaDrawingEngine*	fEngine;
};


/*static*/ void
SkiaDrawingEngine::CloseCpuSessions()
{
	if (!sDebug)
		return;
	BAutolock _(sCpuLock);
	for (int32 i = 0; i < sCpuEngines.CountItems(); i++) {
		SkiaDrawingEngine* engine = sCpuEngines.ItemAt(i);
		bigtime_t first = engine->fCpuFirst;
		bigtime_t last = engine->fCpuLast;
		if (first == 0 || last < first)
			continue;
		engine->fCpuFirst = 0;
		sCpuSamples[sCpuCount++ % 256] = last - first;
	}
}


/*static*/ bool
SkiaDrawingEngine::TakeCpuMedian(bigtime_t* _median, int32* _count)
{
	BAutolock _(sCpuLock);
	int32 count = min_c(sCpuCount, 256);
	*_count = sCpuCount;
	sCpuCount = 0;
	if (count == 0)
		return false;
	std::sort(sCpuSamples, sCpuSamples + count);
	*_median = sCpuSamples[count / 2];
	return true;
}


static inline void
make_rect_valid(BRect& rect)
{
	if (rect.left > rect.right) {
		float temp = rect.left;
		rect.left = rect.right;
		rect.right = temp;
	}
	if (rect.top > rect.bottom) {
		float temp = rect.top;
		rect.top = rect.bottom;
		rect.bottom = temp;
	}
}


static inline void
extend_by_stroke_width(BRect& rect, float penSize)
{
	// "- 0.5" because if stroke width == 1, we don't need to extend
	float inset = -ceilf(penSize / 2.0 - 0.5);
	rect.InsetBy(inset, inset);
}


/*!	The window's image. M13 step 2: the compositor samples it; nothing is
	read back or copied into a window buffer.
*/
class SkiaDrawingEngine::WindowTarget : public SkiaTarget {
public:
	WindowTarget(SkiaGpu* gpu, Compositor* compositor,
			WindowHWInterface* windowInterface, bool raster)
		:
		SkiaTarget(gpu, raster),
		fCompositor(compositor),
		fInterface(windowInterface)
	{
	}

	virtual ~WindowTarget()
	{
		// 7 Dec 2026 (Skia CPU): a raster surface wraps fBack's memory,
		// which goes with this object, before ~SkiaTarget() releases it
		if (IsRaster())
			ReleaseSurface();
	}

	virtual bool UsesSharedImage() const
	{
		// 7 Dec 2026 (Skia CPU): a raster window draws into its buffer,
		// which the compositor reads as Painter's
		return !IsRaster();
	}

	virtual bool WrapsBits() const
	{
		return IsRaster();
	}

	// under the lock, from FrameBufferChanged(); 7 Dec 2026 (Skia CPU): a
	// raster window's surface wraps the back buffer, kept alive here as
	// the buffer is
	void SetBuffer(WindowBuffer* buffer, int32 left, int32 top,
		WindowBackBuffer* back)
	{
		// 5625U stick, 16 Nov 2026 (boot 3): a window that gets another
		// buffer (a new one, or one the compositor hands out again) must
		// show its whole image there. M13 step 2: the buffer shows the
		// image from the next run on (Drawn()), so a run is asked for.
		if (buffer != NULL && buffer != fBuffer.Get()) {
			AddDamage(BRect(left, top, left + (int32)buffer->Width() - 1,
				top + (int32)buffer->Height() - 1));
			MarkDrawn();
		}
		fBuffer.SetTo(buffer);
		fBack.SetTo(back);
	}

	virtual void* PrepareDelivery()
	{
		return NULL;
	}

	virtual void Deliver(void* cookie, const BRegion& screenDamage,
		const clipping_rect& frame, const uint8* bits, uint32 bytesPerRow)
	{
		// never called: this target reads nothing back
	}

	virtual void Drawn(void* cookie, const BRegion& screenDamage,
		SkiaImage* image)
	{
		// 7 Dec 2026 (audit A3-1): a run snapped before the window went
		// raster; its buffer is memory now, which has its own pixels
		if (IsRaster())
			return;
		// The buffer the window has now: a slow run (seconds on Lavapipe)
		// can end after the compositor gave the window another buffer.
		BReference<WindowBuffer> current;
		int32 left = 0;
		int32 top = 0;
		if (fInterface->LockParallelAccess()) {
			current.SetTo(fInterface->Buffer());
			left = fInterface->Left();
			top = fInterface->Top();
			fInterface->UnlockParallelAccess();
		}
		WindowBuffer* buffer = current.Get();
		if (buffer == NULL)
			return;
		// An image of another size belongs to a buffer the window had
		// before a resize; the new buffer keeps showing the old image
		// (Compositor::ClippingChanged()) until its own image is drawn.
		if (image != NULL && image->Width() == (int32)buffer->Width()
			&& image->Height() == (int32)buffer->Height())
			buffer->SetImage(image, 0, 0);
		BRegion damage(screenDamage);
		BRegion inside(BRect(left, top, left + (int32)buffer->Width() - 1,
			top + (int32)buffer->Height() - 1));
		damage.IntersectWith(&inside);
		fCompositor->Damage(damage, fInterface);
	}

	virtual void DeliveryFailed(void* cookie)
	{
	}

private:
	Compositor*					fCompositor;
	WindowHWInterface*			fInterface;
	BReference<WindowBuffer>	fBuffer;
	BReference<WindowBackBuffer> fBack;
};


/*!	DrawTransaction of DrawingEngine.cpp for the GPU: the target is locked
	for the call, the dirty test is the same, and the damage is reported by
	the target when the pixels are in memory.
*/
class SkiaDrawingEngine::Draw {
public:
	Draw(SkiaDrawingEngine* engine, const BRect& bounds)
		:
		fEngine(engine),
		fLocked(engine->fTarget->Lock()),
		fShowNow(false),
		fInPixels(false)
	{
		const BRegion* clip = engine->fSkia->ClippingRegion();
		if (fLocked) {
			engine->fTarget->UploadIfPending();
			engine->fTarget->DropStaleSpare();
		}
		if (fLocked && clip != NULL && bounds.IsValid()) {
			const int32 reach = engine->fSkia->LineReach();
			fDirty.Set(bounds.InsetByCopy(-reach, -reach));
			fDirty.IntersectWith(clip);
		}
	}

	Draw(SkiaDrawingEngine* engine)
		:
		fEngine(engine),
		fLocked(engine->fTarget->Lock()),
		fShowNow(false),
		fInPixels(false)
	{
		const BRegion* clip = engine->fSkia->ClippingRegion();
		if (fLocked) {
			engine->fTarget->UploadIfPending();
			engine->fTarget->DropStaleSpare();
		}
		if (fLocked && clip != NULL)
			fDirty = *clip;
	}

	/*!	7 Dec 2026: DrawingEngine::CopyRegion() copies the region it is
		given, whatever the clipping is (Window::CopyContents() clips the
		region itself and sets no clipping), and shows each copied
		rectangle at once, also inside an update. The region it touched
		is set with SetTouched().
		#5633, 35: FillRegion() has such a region too, but is shown as
		every other drawing call is (showNow false).
	*/
	Draw(SkiaDrawingEngine* engine, const BRegion& region, bool showNow)
		:
		fEngine(engine),
		fLocked(engine->fTarget->Lock()),
		fShowNow(showNow),
		fInPixels(false)
	{
		if (fLocked) {
			engine->fTarget->UploadIfPending();
			engine->fTarget->DropStaleSpare();
			fDirty = region;
		}
	}

	// in the target's pixels
	void SetTouched(const BRegion& touched)
	{
		fDirty = touched;
		fInPixels = true;
	}

	~Draw()
	{
		// 7 Dec 2026 (Skia CPU): the pixels are in the buffer now; the
		// damage goes to the compositor as DrawingEngine's DrawTransaction
		// sends it (Haiku, MIT), and there is no run to wait for
		if (fEngine->fRaster) {
			// 7 Dec 2026: the window is double buffered (WindowHWInterface);
			// inside an update the buffer gets the drawing at EndUpdate(),
			// or as it is once the update is held longer than 100 ms, as
			// a GPU window's run (SkiaTarget::Held())
			bool held = false;
			if (fLocked) {
				if (fDirty.CountRects() > 0 && fEngine->fPixelBitmap != NULL)
					fEngine->fPixelBitmap->PixelsChanged();
				held = fEngine->fTarget->Held(system_time());
				if (!fInPixels)
					fEngine->fSkia->DamageToReal(fDirty);
				fEngine->fTarget->Unlock();
			}
			if (fLocked && fEngine->fWindowInterface != NULL
				&& (fShowNow || fEngine->CopyToFrontEnabled() || !held)
				&& fDirty.CountRects() > 0)
				fEngine->GraphicsCard()->InvalidateRegion(fDirty);
			fEngine->_YieldIfLong();
			return;
		}
		// M13 step 1: inside BeginUpdate()..EndUpdate() the run leaves the
		// window's drawing alone (SkiaTarget::Held()), so a wake per draw
		// call only makes runs for the other windows; EndUpdate()'s
		// CopyToFront() wakes once for the whole update. Drawing outside an
		// update, and an update held longer than 100 ms, wake as before,
		// so the input latency stays.
		bool held = false;
		int32 throttle = kThrottleNone;
		int64 ticket = 0;
		if (fLocked) {
			if (fDirty.CountRects() > 0 && fEngine->fPixelBitmap != NULL)
				fEngine->fPixelBitmap->PixelsChanged();
			held = fEngine->fTarget->Held(system_time());
			throttle = fEngine->_Throttle(&ticket);
			fEngine->fTarget->Unlock();
		}
		// 6 Dec 2026 (audit A4-5): a target over its run budget asks for
		// a run also inside an update
		if (!held || throttle != kThrottleNone)
			fEngine->_Wake();
		// 6 Dec 2026 (audit A1-1): this runs inside a message, with the
		// Desktop's read lock and the window's parallel access held, so
		// it never waits here with them. 7 Dec 2026 (lead's review of
		// da2664d6e24): the memory guard of one long message (a long
		// BPicture, the app_quit_stress blocker) waits between two of its
		// drawing calls with those locks let go (_PauseAndWait()); a
		// message that cannot let go of them waits after it
		// (WaitForPendingWork()), like every other wait.
		if ((throttle == kThrottleRun || throttle == kThrottleAll)
			&& !fEngine->_PauseAndWait(ticket))
			throttle = kThrottleLater;
		if (throttle == kThrottleLater)
			atomic_set(&fEngine->fWaitLater, 1);
		fEngine->_YieldIfLong();
	}

	bool IsDirty() const
	{
		return fLocked && fDirty.CountRects() > 0
			&& fEngine->fTarget->HasSurface();
	}

	/*!	#6460: whether a line or an outline, or what touches one, has to be
		drawn. Lines of one width remember it, also where nothing of it is
		seen: the right side of a frame needs to know its top.
	*/
	bool IsNeeded() const
	{
		return IsDirty() || (fLocked && fEngine->fSkia->RemembersLines()
			&& fEngine->fSkia->ClippingRegion() != NULL
			&& fEngine->fTarget->HasSurface());
	}

private:
	SkiaDrawingEngine*	fEngine;
	bool				fLocked;
	bool				fShowNow;
	bool				fInPixels;
	BRegion				fDirty;
};


SkiaDrawingEngine::SkiaDrawingEngine(WindowHWInterface* windowInterface,
	SkiaGpu* gpu, Compositor* compositor)
	:
	DrawingEngine(NULL),
	fSkia(new(std::nothrow) SkiaPainter),
	fTarget(NULL),
	fOwnsTarget(true),
	fWindowInterface(windowInterface),
	fCompositor(compositor),
	fGpu(gpu),
	fRaster(sRaster && gpu != NULL && gpu->OnCpu()),
	fOnGpu(false),
	fWaitLater(0),
	fTrackedBitmap(NULL),
	fPixelBitmap(NULL),
	fCpuFirst(0),
	fCpuLast(0)
{
	// 7 Dec 2026 (Skia CPU): a raster window has nothing on the device
	if (fRaster)
		fGpu = NULL;
	fTarget = new(std::nothrow) WindowTarget(fGpu, compositor,
		windowInterface, fRaster);
	// a new window has no glass view yet (Compositor::GlassViewChanged)
	if (fTarget != NULL)
		fTarget->SetOpaque(true);
	_Init();
	{
		BAutolock _(sCpuLock);
		sCpuEngines.AddItem(this);
	}
	SetHWInterface(windowInterface);
}


SkiaDrawingEngine::SkiaDrawingEngine(HWInterface* lockInterface,
	SkiaTarget* ownedTarget)
	:
	DrawingEngine(NULL),
	fSkia(new(std::nothrow) SkiaPainter),
	fTarget(ownedTarget),
	fOwnsTarget(true),
	fWindowInterface(NULL),
	fCompositor(NULL),
	fGpu(ownedTarget != NULL ? ownedTarget->Gpu() : NULL),
	fRaster(ownedTarget != NULL && ownedTarget->IsRaster()),
	fOnGpu(false),
	fWaitLater(0),
	fTrackedBitmap(NULL),
	fPixelBitmap(NULL),
	fCpuFirst(0),
	fCpuLast(0)
{
	_Init();
	SetHWInterface(lockInterface);
}


SkiaDrawingEngine::~SkiaDrawingEngine()
{
	{
		BAutolock _(sCpuLock);
		sCpuEngines.RemoveItem(this);
	}
	if (fTrackedBitmap != NULL) {
		skia_offscreen_untrack(fTrackedBitmap);
		// 7 Dec 2026 (audit 1.15): a window that found the target before
		// the untrack may still draw from it (skia_offscreen_lock_source())
		if (fTarget != NULL && fTarget->Lock())
			fTarget->Unlock();
	}
	SetHWInterface(NULL);
	if (fGpu != NULL && fTarget != NULL)
		fGpu->RemoveTarget(fTarget);
	if (fOwnsTarget)
		delete fTarget;
	delete fSkia;
}


void
SkiaDrawingEngine::_Init()
{
	if (fSkia != NULL)
		fSkia->SetTarget(fTarget);
	if (fGpu != NULL && fTarget != NULL)
		fGpu->AddTarget(fTarget);
}


/*static*/ void
SkiaDrawingEngine::SetClassic(bool classic)
{
	SkiaPainter::SetClassic(classic);
}


/*static*/ void
SkiaDrawingEngine::SetHardwareBlend(bool on)
{
	SkiaPainter::SetHardwareBlend(on);
}


/*static*/ void
SkiaDrawingEngine::SetLinearEdges(bool linear)
{
	SkiaPainter::SetLinearEdges(linear);
}


/*static*/ void
SkiaDrawingEngine::SetDebug(bool debug)
{
	sDebug = debug;
}


/*static*/ void
SkiaDrawingEngine::SetRaster(bool raster)
{
	sRaster = raster;
}


/*static*/ bool
SkiaDrawingEngine::Raster()
{
	return sRaster;
}


SkiaGpu*
SkiaDrawingEngine::_GpuNow() const
{
	// a SkiaGpu is never deleted while windows live (a left device stays
	// in place), so a pointer read once stays valid
	return __atomic_load_n(&fGpu, __ATOMIC_ACQUIRE);
}


void
SkiaDrawingEngine::_SetGpu(SkiaGpu* gpu)
{
	__atomic_store_n(&fGpu, gpu, __ATOMIC_RELEASE);
}


/*!	7 Dec 2026 (review of #4939, finding 1): what the other windows' threads
	ask. _Gpu() may leave a lost device, which locks the target: from
	skia_offscreen_lock_source() (reader's lock and the track lock held)
	that could deadlock, and two threads could both leave. A lost device
	is shut down, so this answers false for it without leaving it.
*/
bool
SkiaDrawingEngine::OnGpu() const
{
	if (fRaster)
		return fOnGpu;
	SkiaGpu* gpu = _GpuNow();
	return fOnGpu && gpu != NULL && !gpu->IsShutDown();
}


bool
SkiaDrawingEngine::_Gpu() const
{
	// the GPU drawing went off (decision 8): Painter, as everywhere. A
	// raster engine needs no device; the compositor's CPU mode binds it
	// to the screen, which turns fOnGpu off (FrameBufferChanged()).
	if (fRaster)
		return fOnGpu;
	// 7 Dec 2026 (audit 3.1): on the thread that draws into it; other
	// threads ask OnGpu()
	SkiaGpu* gpu = _GpuNow();
	if (fWindowInterface == NULL && fPixelBitmap != NULL && gpu != NULL
		&& gpu->Abandoned())
		const_cast<SkiaDrawingEngine*>(this)->_LeaveLostGpu();
	return OnGpu();
}


void
SkiaDrawingEngine::_LeaveLostGpu()
{
	SkiaGpu* gpu = _GpuNow();
	if (fTarget == NULL || fRaster || gpu == NULL || !gpu->Abandoned())
		return;
	// outside the target's lock: RemoveTarget() waits for a run that
	// delivers to the target, and that delivery takes the target's lock
	gpu->RemoveTarget(fTarget);
	if (!fTarget->Lock())
		return;
	// (review of #4939, finding 1) checked again under the lock
	if (fRaster || _GpuNow() != gpu) {
		fTarget->Unlock();
		return;
	}
	int32 left = fTarget->Left();
	int32 top = fTarget->Top();
	fTarget->LeakGpu();
	fTarget->SetGpu(NULL);
	_SetGpu(NULL);
	atomic_set(&fWaitLater, 0);
	fRaster = true;
	fOnGpu = false;
	fSkia->LeakGpu();
	const uint8* bits = fPixelBitmap->Bits();
	uint32 bytesPerRow = fPixelBitmap->BytesPerRow();
	if (fTarget->UploadSource(&bits, &bytesPerRow)) {
		fOnGpu = fTarget->SetSurface(fPixelBitmap->Width(),
			fPixelBitmap->Height(), left, top, bits, bytesPerRow);
	}
	fTarget->Unlock();
}


void
SkiaDrawingEngine::MoveToGpu(SkiaGpu* gpu)
{
	if (fTarget == NULL || fWindowInterface == NULL)
		return;
	// outside the target's lock, as in _LeaveLostGpu()
	SkiaGpu* old = _GpuNow();
	if (old != NULL)
		old->RemoveTarget(fTarget);
	if (!fTarget->Lock())
		return;
	// the old device's objects stay with it
	fTarget->LeakGpu();
	fSkia->LeakGpu();
	// a window that was raster stays raster
	bool raster = fRaster || gpu == NULL || (sRaster && gpu->OnCpu());
	fTarget->SetGpu(raster ? NULL : gpu);
	_SetGpu(raster ? NULL : gpu);
	fRaster = raster;
	fOnGpu = false;
	atomic_set(&fWaitLater, 0);
	fTarget->Unlock();
	if (!raster)
		gpu->AddTarget(fTarget);
}


void
SkiaDrawingEngine::SetOpaque(bool opaque)
{
	if (fTarget != NULL)
		fTarget->SetOpaque(opaque);
}


void
SkiaDrawingEngine::SetGlass(bool glass)
{
	if (fTarget != NULL)
		fTarget->SetGlass(glass);
}


void
SkiaDrawingEngine::SetTrackedBitmap(ServerBitmap* bitmap)
{
	fTrackedBitmap = bitmap;
}


void
SkiaDrawingEngine::SetPixelBitmap(ServerBitmap* bitmap)
{
	fPixelBitmap = bitmap;
}


void
SkiaDrawingEngine::SwitchToRaster()
{
	if (fRaster || fTarget == NULL || fWindowInterface == NULL)
		return;
	// 7 Dec 2026 (review of #4939, finding 7): the run leaves the target
	// alone from now on (outside the target's lock, as in
	// _LeaveLostGpu()); its recorder goes (SkiaTarget::MakeRaster()), and
	// nothing waits for this device any more
	SkiaGpu* gpu = _GpuNow();
	if (gpu != NULL)
		gpu->RemoveTarget(fTarget);
	if (!fTarget->Lock()) {
		if (gpu != NULL)
			gpu->AddTarget(fTarget);
		return;
	}
	fTarget->SetGpu(NULL);
	_SetGpu(NULL);
	atomic_set(&fWaitLater, 0);
	fRaster = true;
	// the mask shader the painter keeps was made for the GPU image
	fSkia->SetTarget(NULL);
	fSkia->SetTarget(fTarget);
	fTarget->Unlock();
}


void
SkiaDrawingEngine::_Wake()
{
	if (fRaster)
		return;
	SkiaGpu* gpu = _GpuNow();
	if (gpu != NULL && fOnGpu)
		gpu->Wake();
}


/*!	Under the target's lock. 4 Dec 2026 (QEMU, Lavapipe): a program that
	drew one picture of hundreds of full-window gradients after another
	ran app_server out of the guest's 4 GB within seconds. Each of those
	draws makes a copy of the destination, a GPU image that Graphite
	allocates at the snap and frees after the run; the drawing went on
	while the CPU device still ran the run before, so the copies of the
	next picture piled up without a bound. Painter draws synchronously.
*/
int32
SkiaDrawingEngine::_Throttle(int64* _ticket)
{
	if (!fOnGpu || fGpu == NULL || fRaster)
		return kThrottleNone;
	size_t limit = fGpu->PendingLimit();
	size_t pending = fTarget->PendingBytes();
	bool overPixels = fTarget->PendingPixels() > fGpu->RunPixelBudget();
	if (fTarget->ThrottleOff() || pending <= limit)
		return overPixels ? kThrottleWake : kThrottleNone;
	// 6 Dec 2026 (audit A1-1, A4-4): over the limit the drawing thread
	// waits for the run that took this target's last snap, so one run can
	// be on the GPU while the next part is recorded. Normally that wait is
	// between two messages, without any lock (WaitForPendingWork()). One
	// message that draws far more (a long BPicture, the app_quit_stress
	// blocker) cannot wait that long: at twice the limit it waits for the
	// run of its last snap now, and at four times the limit for
	// everything it drew, as before 6 Dec, so no program can make
	// app_server run out of memory with a single message. 7 Dec 2026: that
	// wait lets go of the message's locks (_PauseAndWait()).
	if (pending > 4 * limit) {
		*_ticket = 0;
		return kThrottleAll;
	}
	if (pending > 2 * limit && !fGpu->TicketDone(fTarget->SnapTicket())) {
		*_ticket = fTarget->SnapTicket();
		return kThrottleRun;
	}
	return kThrottleLater;
}


/*!	The throttle's wait (4 Dec 2026), without the target's lock: for the
	run of \a ticket, or with ticket 0 for a run that covers everything
	drawn so far. \a inside is true inside a message (locks held).
	A nested drawing call (the lock still held) and the thread of the run
	itself do not wait.
	The wait goes on as long as runs finish: on Lavapipe one run can take
	longer than any fixed timeout, and giving up then let the next run grow
	(QEMU, 4 Dec 2026: the first version gave up after 2 s and app_server
	still ran out of memory). It ends when no run finishes for 5 s: the
	caller may hold its window's parallel access (ServerWindow), and a run
	that delivers to this window waits for that lock when a move or resize
	(SetBuffer(), a write lock) is queued behind it. A wait that ends
	without a run that took this target's drawing (that case, the compose
	waiting for the windows, a target without an image that no run snaps)
	turns the wait off until the next snap, so a blocked run costs one
	wait, not one per call.
	6 Dec 2026 (audit 1.1): the ticket is taken once; a new ticket per
	timeout made every timeout wait for one more whole run.
*/
void
SkiaDrawingEngine::_WaitForTicket(SkiaGpu* gpu, int64 ticket, bool inside)
{
	static const bigtime_t kStuckWait = 5000000;
	// 7 Dec 2026 (review of #4939, finding 2): gpu was read where fGpu
	// could not change; without the locks the compositor's move can set
	// fGpu to NULL. A device left meanwhile ends the wait at once.
	if (gpu == NULL || fTarget->IsLockedByCaller() || gpu->IsRunThread())
		return;
	if (ticket == 0)
		ticket = gpu->AskTicket();
	if (gpu->TicketDone(ticket))
		return;
	SkiaGpu::Profile(inside ? SkiaGpu::kCountThrottleWaitInside
		: SkiaGpu::kCountThrottleWait);
	bigtime_t start = system_time();
	status_t status;
	while (true) {
		int64 done = gpu->DoneTicket();
		status = gpu->WaitTicket(ticket, kStuckWait);
		if (status != B_TIMED_OUT || gpu->DoneTicket() == done)
			break;
	}
	SkiaGpu::Profile(SkiaGpu::kTimeThrottleWait, system_time() - start);
	if (status == B_OK || !fTarget->Lock())
		return;
	size_t pending = fTarget->PendingBytes();
	if (pending > gpu->PendingLimit()) {
		fTarget->SetThrottleOff();
		syslog(LOG_INFO, "app_server: gpu draw wait for the GPU ended "
			"without a run (%s), %zu MB pending\n", strerror(status),
			pending >> 20);
	}
	fTarget->Unlock();
}


/*!	7 Dec 2026 (audit A1-1): the in-message wait of _Throttle(). Only
	where ServerWindow set a pause hook for this thread (around a picture's
	playback, the one message that draws without a bound), and only
	between two drawing calls: not inside a nested one (the target's lock
	still held), not on the thread of the run. The hook lets go of the
	Desktop's read lock and the window's parallel access, so a run that
	delivers to this window, a move, a resize or a closing window never
	waits behind this wait; then it takes them back and sets the clipping
	and the drawing state again, and asks the program to draw the window
	again if it moved or its clipping changed meanwhile.
*/
bool
SkiaDrawingEngine::_PauseAndWait(int64 ticket)
{
	const skia_pause_hook* hook = sPauseHook;
	// read while the message's locks are still held (finding 2)
	SkiaGpu* gpu = _GpuNow();
	if (hook == NULL || gpu == NULL || fTarget->IsLockedByCaller()
		|| gpu->IsRunThread())
		return false;
	// no second pause from a drawing call of the hook itself
	sPauseHook = NULL;
	hook->release(hook->cookie);
	_WaitForTicket(gpu, ticket, true);
	hook->acquire(hook->cookie);
	sPauseHook = hook;
	sPauseSince = system_time();
	// what was drawn meanwhile goes into the next run
	_Wake();
	return true;
}


/*!	7 Dec 2026 (Skia CPU, the hang of run a): one message that draws for
	long (a picture of thousands of operations) held the Desktop's read
	lock for all of it, on a raster target without any pause. Every window
	that opened or closed meanwhile (the Desktop's write lock) waited the
	whole picture: in the app_quit_stress run of 7 Dec a picture of the
	blocker took minutes and twelve programs went past 300 s. After
	kYieldAfter in one message, between two drawing calls, the hook lets
	go of the locks and takes them back at once; a waiting writer goes
	first (rw_lock: a reader waits while a writer is queued). Painter, in
	Safe mode, keeps Haiku's behaviour.
*/
void
SkiaDrawingEngine::_YieldIfLong()
{
	const skia_pause_hook* hook = sPauseHook;
	SkiaGpu* gpu = _GpuNow();
	if (hook == NULL || fTarget->IsLockedByCaller()
		|| (gpu != NULL && gpu->IsRunThread()))
		return;
	bigtime_t now = system_time();
	if (now - sPauseSince < kYieldAfter)
		return;
	sPauseHook = NULL;
	hook->release(hook->cookie);
	hook->acquire(hook->cookie);
	sPauseHook = hook;
	sPauseSince = system_time();
}


const skia_pause_hook*
skia_set_pause_hook(const skia_pause_hook* hook)
{
	const skia_pause_hook* previous = sPauseHook;
	sPauseHook = hook;
	sPauseSince = system_time();
	return previous;
}


/*!	6 Dec 2026 (audit A1-1, 1.1, 1.2): ServerWindow calls this between
	two batches of messages, with no lock held, so a closing window or a
	new one (the Desktop's write lock) never waits behind this thread's
	wait for the GPU. Waits for the run of the target's last snap when a
	drawing call went over the limit since the last call.
*/
void
SkiaDrawingEngine::WaitForPendingWork()
{
	if (atomic_get_and_set(&fWaitLater, 0) == 0)
		return;
	if (!fOnGpu || fRaster || !fTarget->Lock())
		return;
	// under the target's lock, where MoveToGpu() sets it (finding 2)
	SkiaGpu* gpu = _GpuNow();
	int64 ticket = fTarget->SnapTicket();
	bool over = gpu != NULL && !fRaster && !fTarget->ThrottleOff()
		&& fTarget->PendingBytes() > gpu->PendingLimit();
	fTarget->Unlock();
	if (!over)
		return;
	_WaitForTicket(gpu, ticket, false);
	// what was drawn meanwhile goes into the next run
	_Wake();
}


status_t
SkiaDrawingEngine::Finish(bigtime_t timeout)
{
	// 7 Dec 2026 (Skia CPU): the pixels are drawn; a target that keeps
	// them apart (a converted bitmap, r5-draw-compare) hands them over
	if (fRaster) {
		if (fOnGpu && fTarget != NULL && fTarget->Lock()) {
			fTarget->RasterFinish();
			fTarget->Unlock();
		}
		return B_OK;
	}
	SkiaGpu* gpu = _GpuNow();
	if (!fOnGpu || gpu == NULL)
		return B_OK;
	return gpu->Finish(timeout);
}


bool
SkiaDrawingEngine::SetTargetSize(int32 width, int32 height)
{
	return AttachSurface(width, height, 0, 0, NULL, 0);
}


bool
SkiaDrawingEngine::AttachSurface(int32 width, int32 height, int32 left,
	int32 top, const uint8* bits, uint32 bytesPerRow)
{
	if (fTarget == NULL || fWindowInterface != NULL
		|| (!fRaster && (fGpu == NULL || fGpu->IsShutDown())))
		return false;
	if (!fTarget->Lock())
		return false;
	bool ok = fTarget->SetSurface(width, height, left, top, bits,
		bytesPerRow);
	fSkia->ForgetLines();
	fTarget->Unlock();
	fOnGpu = ok;
	return ok;
}


void
SkiaDrawingEngine::SetScale(float scale)
{
	r5_scale_map map;
	map.scale = scale;
	SetMap(map);
}


void
SkiaDrawingEngine::SetMap(const r5_scale_map& map)
{
	if (fSkia != NULL)
		fSkia->SetMap(map);
}


/*!	The map of what draws now, on the thread that draws. While the engine is
	on the screen (the CPU mode, a pause) that is Painter, at 100 %.
*/
r5_scale_map
SkiaDrawingEngine::R5Map() const
{
	return _Gpu() ? fSkia->Map() : r5_scale_map();
}


void
SkiaDrawingEngine::R5SetClipping(const void* view, uint64 clipping)
{
	if (!fTarget->Lock())
		return;
	fSkia->SetLineClipping(view, clipping);
	fTarget->Unlock();
}


void
SkiaDrawingEngine::R5StartDrawing(const BRegion& dirty)
{
	if (!fTarget->Lock())
		return;
	fSkia->StartDrawing(dirty);
	fTarget->Unlock();
}


/*!	5625U stick 69 (16 Dec 2026): Painter::AttachToBuffer() ignores a
	buffer without pixels and keeps the one it had. A window that Skia
	draws has a buffer without pixels, so its Painter still pointed at the
	last buffer with pixels it was given, such as the screen's back buffer
	while the engine was parked on the screen (Compositor::_MoveToShared()),
	which a second screen replaces with a wider one. When the GPU drawing
	went off, the window's background (DrawingEngine::FillRegion()) went
	to Painter and wrote there; app_server's window thread stopped in the
	debugger (Painter::FillRectNoClipping()).
	Without pixels Painter has no buffer now, so Painter draws nothing
	there: its bounds are empty and its clipping is not valid. This is
	DrawingEngine::FrameBufferChanged() with that case added; the buffer is
	looked at and Painter attached or let go under the same exclusive lock
	(review of #5570: no drawing into the old buffer in between).
*/
void
DrawingEngine::AttachPainter()
{
	if (fGraphicsCard == NULL) {
		fPainter->DetachFromBuffer();
		return;
	}
	if (LockExclusiveAccess()) {
		RenderingBuffer* drawing = fGraphicsCard->DrawingBuffer();
		if (drawing != NULL && drawing->InitCheck() == B_OK)
			fPainter->AttachToBuffer(drawing);
		else
			fPainter->DetachFromBuffer();
		UnlockExclusiveAccess();
	}
}


void
SkiaDrawingEngine::FrameBufferChanged()
{
	// in place of DrawingEngine::FrameBufferChanged() (see AttachPainter())
	AttachPainter();
	if (fSkia == NULL || fTarget == NULL)
		return;
	if (fWindowInterface == NULL) {
		// an engine on its own target is on the GPU once it has a size
		return;
	}

	HWInterface* card = GraphicsCard();
	SkiaGpu* device = _GpuNow();
	bool gpu = card != NULL && card == fWindowInterface
		&& (fRaster || (device != NULL && !device->IsShutDown()));
	if (!fTarget->Lock())
		return;
	if (gpu) {
		WindowBuffer* buffer = fWindowInterface->Buffer();
		fSkia->SetMap(fWindowInterface->Map());
		if (buffer == NULL)
			gpu = false;
		else {
			// 7 Dec 2026 (Skia CPU): a raster window draws into its back
			// buffer (WindowHWInterface), which has the buffer's layout;
			// the buffer gets what is finished
			gpu = fTarget->SetSurface(buffer->Width(), buffer->Height(),
				fWindowInterface->Left(), fWindowInterface->Top(),
				(const uint8*)fWindowInterface->DrawingBits(),
				buffer->BytesPerRow());
			// 7 Dec 2026 (review of #4939, finding 3): a raster surface
			// that failed wraps nothing any more (_SetRasterSurface()), so
			// the old buffer's reference can go
			((WindowTarget*)fTarget)->SetBuffer(buffer,
				fWindowInterface->Left(), fWindowInterface->Top(),
				fWindowInterface->Back());
			if (!gpu && fRaster) {
				// 7 Dec 2026 (Skia CPU): only bad arguments make a raster
				// surface fail; Painter draws into the same buffer
				syslog(LOG_ERR, "app_server: gpu draw raster surface "
					"%" B_PRIu32 "x%" B_PRIu32 " failed\n", buffer->Width(),
					buffer->Height());
			} else if (!gpu) {
				// never Painter for this one window while the others draw
				// on the GPU (decision 1): the whole desktop switches
				// (decision 8); until then this window draws nothing
				device->ReportFailure("window image");
				gpu = true;
			}
		}
	}
	fOnGpu = gpu;
	fTarget->Unlock();
}


void
SkiaDrawingEngine::ReleaseBuffer()
{
	// WindowHWInterface::SetBuffer(NULL) does not call
	// FrameBufferChanged(), so the target let go of nothing and the
	// compositor's eviction freed no memory for a Skia window
	if (fWindowInterface == NULL || fTarget == NULL || !fTarget->Lock())
		return;
	((WindowTarget*)fTarget)->SetBuffer(NULL, 0, 0, NULL);
	// M13 step 2: the image is the window's memory now
	fTarget->ReleaseSurface();
	fTarget->Unlock();
}


void
SkiaDrawingEngine::SetCopyToFrontEnabled(bool enable)
{
	DrawingEngine::SetCopyToFrontEnabled(enable);
	// Window::_BeginUpdate() turns it off, EndUpdate() on again and then
	// calls CopyToFront(), which wakes the run that takes the update
	if (fTarget != NULL && fTarget->Lock()) {
		fTarget->SetHeld(!enable);
		fTarget->Unlock();
	}
}


void
SkiaDrawingEngine::CopyToFront(BRegion& region)
{
	// the GPU mode reports damage when the pixels are in the buffer;
	// raster has them there already, as Painter
	if (!_Gpu())
		DrawingEngine::CopyToFront(region);
	else if (fRaster) {
		if (fSkia->Map().IsIdentity())
			DrawingEngine::CopyToFront(region);
		else {
			BRegion real(region);
			fSkia->Map().ToReal(real);
			DrawingEngine::CopyToFront(real);
		}
	} else
		_Wake();
}


status_t
SkiaDrawingEngine::ReadBitmap(ServerBitmap* bitmap, bool drawCursor,
	BRect bounds)
{
	// a read point (part 6): the buffer holds everything drawn so far
	if (fOnGpu)
		Finish();
	return DrawingEngine::ReadBitmap(bitmap, drawCursor, bounds);
}


//	#pragma mark - state: both engines get it


void
SkiaDrawingEngine::ConstrainClippingRegion(const BRegion* region)
{
	DrawingEngine::ConstrainClippingRegion(region);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #6460: it changes what the painter remembers of the lines, as drawing
	// and FrameBufferChanged() do, so it takes the lock they take
	const bool locked = fTarget != NULL && fTarget->Lock();
	fSkia->ConstrainClipping(region);
	if (locked)
		fTarget->Unlock();
// SPDX-SnippetEnd
}


void
SkiaDrawingEngine::SetDrawState(const DrawState* state, int32 xOffset,
	int32 yOffset)
{
	DrawingEngine::SetDrawState(state, xOffset, yOffset);
	fSkia->SetDrawState(state, xOffset, yOffset);
}


void
SkiaDrawingEngine::SetHighColor(const rgb_color& color)
{
	DrawingEngine::SetHighColor(color);
	fSkia->SetHighColor(color);
}


void
SkiaDrawingEngine::SetLowColor(const rgb_color& color)
{
	DrawingEngine::SetLowColor(color);
	fSkia->SetLowColor(color);
}


void
SkiaDrawingEngine::SetPenSize(float size)
{
	DrawingEngine::SetPenSize(size);
	fSkia->SetPenSize(size);
}


void
SkiaDrawingEngine::SetStrokeMode(cap_mode lineCap, join_mode joinMode,
	float miterLimit)
{
	DrawingEngine::SetStrokeMode(lineCap, joinMode, miterLimit);
	fSkia->SetStrokeMode(lineCap, joinMode, miterLimit);
}


void
SkiaDrawingEngine::SetFillRule(int32 fillRule)
{
	DrawingEngine::SetFillRule(fillRule);
	fSkia->SetFillRule(fillRule);
}


void
SkiaDrawingEngine::SetPattern(const struct pattern& pattern)
{
	DrawingEngine::SetPattern(pattern);
	fSkia->SetPattern(pattern);
}


void
SkiaDrawingEngine::SetDrawingMode(drawing_mode mode)
{
	DrawingEngine::SetDrawingMode(mode);
	fSkia->SetDrawingMode(mode);
}


void
SkiaDrawingEngine::SetDrawingMode(drawing_mode mode, drawing_mode& oldMode)
{
	DrawingEngine::SetDrawingMode(mode, oldMode);
	fSkia->SetDrawingMode(mode);
}


void
SkiaDrawingEngine::SetBlendingMode(source_alpha srcAlpha,
	alpha_function alphaFunc)
{
	DrawingEngine::SetBlendingMode(srcAlpha, alphaFunc);
	fSkia->SetBlendingMode(srcAlpha, alphaFunc);
}


void
SkiaDrawingEngine::SetFont(const ServerFont& font)
{
	DrawingEngine::SetFont(font);
	fSkia->SetFont(font);
}


void
SkiaDrawingEngine::SetFont(const DrawState* state)
{
	DrawingEngine::SetFont(state);
	fSkia->SetFont(state);
}


void
SkiaDrawingEngine::SetTransform(const BAffineTransform& transform,
	int32 xOffset, int32 yOffset)
{
	DrawingEngine::SetTransform(transform, xOffset, yOffset);
	fSkia->SetTransform(transform, xOffset, yOffset);
}


//	#pragma mark - drawing


void
SkiaDrawingEngine::CopyRegion(BRegion* region, int32 xOffset, int32 yOffset)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::CopyRegion(region, xOffset, yOffset);
		return;
	}
	if (region == NULL)
		return;
	// 7 Dec 2026 (Skia CPU stick, Writan): as DrawingEngine::CopyRegion(),
	// not limited by the clipping a view left behind, and each copied
	// rectangle reported; a raster window reported only that clipping, so
	// the screen kept the old pixels where a scroll had moved them
	Draw draw(this, *region, true);
	if (!draw.IsDirty())
		return;
	BRegion touched;
	fSkia->CopyRegion(*region, xOffset, yOffset, touched);
	draw.SetTouched(touched);
}


void
SkiaDrawingEngine::InvertRect(BRect r)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::InvertRect(r);
		return;
	}
	make_rect_valid(r);
	Draw draw(this, fSkia->ClipRect(r));
	if (!draw.IsDirty())
		return;
	fSkia->InvertRect(r);
}


void
SkiaDrawingEngine::DrawBitmap(ServerBitmap* bitmap, const BRect& bitmapRect,
	const BRect& viewRect, uint32 options)
{
	// a read point of a bitmap Skia raster draws into (part 6, point 3),
	// before this engine takes its own lock; 7 Dec 2026 (audit 1.15):
	// without a wait for the GPU
	skia_offscreen_sync(bitmap);
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawBitmap(bitmap, bitmapRect, viewRect, options);
		return;
	}
	Draw draw(this, fSkia->TransformAndClipRect(viewRect));
	if (draw.IsDirty())
		fSkia->DrawBitmap(bitmap, bitmapRect, viewRect, options);
}


void
SkiaDrawingEngine::R5DrawBitmap(ServerBitmap* bitmap, const BRect& bitmapRect,
	const BRect& viewRect, const BRect& realRect, uint32 options)
{
	skia_offscreen_sync(bitmap);
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawBitmap(bitmap, bitmapRect, viewRect, options);
		return;
	}
	Draw draw(this, fSkia->TransformAndClipRect(viewRect));
	if (draw.IsDirty())
		fSkia->R5DrawBitmap(bitmap, bitmapRect, viewRect, realRect, options);
}


void
SkiaDrawingEngine::DrawArc(BRect r, const float& angle, const float& span,
	bool filled)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawArc(r, angle, span, filled);
		return;
	}
	make_rect_valid(r);
	fSkia->AlignEllipseRect(&r, filled);
	BRect clipped(r);
	if (!filled)
		extend_by_stroke_width(clipped, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsDirty())
		return;
	float xRadius = r.Width() / 2.0;
	float yRadius = r.Height() / 2.0;
	BPoint center(r.left + xRadius, r.top + yRadius);
	fSkia->DrawArc(center, xRadius, yRadius, angle, span, filled, NULL);
}


void
SkiaDrawingEngine::DrawArc(BRect r, const float& angle, const float& span,
	bool filled, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawArc(r, angle, span, filled, gradient);
		return;
	}
	make_rect_valid(r);
	// #5633, 35: an outline reaches half a pen outside r
	fSkia->AlignEllipseRect(&r, filled);
	BRect clipped(r);
	if (!filled)
		extend_by_stroke_width(clipped, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsDirty())
		return;
	float xRadius = r.Width() / 2.0;
	float yRadius = r.Height() / 2.0;
	BPoint center(r.left + xRadius, r.top + yRadius);
	fSkia->DrawArc(center, xRadius, yRadius, angle, span, filled, &gradient);
}


void
SkiaDrawingEngine::DrawBezier(BPoint* pts, bool filled)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawBezier(pts, filled);
		return;
	}
	Draw draw(this);
	if (draw.IsDirty())
		fSkia->DrawBezier(pts, filled, NULL);
}


void
SkiaDrawingEngine::DrawBezier(BPoint* pts, bool filled,
	const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawBezier(pts, filled, gradient);
		return;
	}
	Draw draw(this);
	if (draw.IsDirty())
		fSkia->DrawBezier(pts, filled, &gradient);
}


void
SkiaDrawingEngine::DrawEllipse(BRect r, bool filled)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawEllipse(r, filled);
		return;
	}
	make_rect_valid(r);
	BRect clipped = r;
	fSkia->AlignEllipseRect(&clipped, filled);
	if (!filled)
		extend_by_stroke_width(clipped, fSkia->PenSize());
	clipped.left = floorf(clipped.left);
	clipped.top = floorf(clipped.top);
	clipped.right = ceilf(clipped.right);
	clipped.bottom = ceilf(clipped.bottom);
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsNeeded())
		return;
	fSkia->DrawEllipse(r, filled, NULL);
}


void
SkiaDrawingEngine::DrawEllipse(BRect r, bool filled,
	const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawEllipse(r, filled, gradient);
		return;
	}
	make_rect_valid(r);
	BRect clipped = r;
	fSkia->AlignEllipseRect(&clipped, filled);
	if (!filled)
		extend_by_stroke_width(clipped, fSkia->PenSize());
	clipped.left = floorf(clipped.left);
	clipped.top = floorf(clipped.top);
	clipped.right = ceilf(clipped.right);
	clipped.bottom = ceilf(clipped.bottom);
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsNeeded())
		return;
	fSkia->DrawEllipse(r, filled, &gradient);
}


void
SkiaDrawingEngine::DrawPolygon(BPoint* ptlist, int32 numpts, BRect bounds,
	bool filled, bool closed)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawPolygon(ptlist, numpts, bounds, filled, closed);
		return;
	}
	make_rect_valid(bounds);
	if (!filled)
		extend_by_stroke_width(bounds, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(bounds));
	if (!draw.IsDirty())
		return;
	fSkia->DrawPolygon(ptlist, numpts, filled, closed, NULL);
}


void
SkiaDrawingEngine::DrawPolygon(BPoint* ptlist, int32 numpts, BRect bounds,
	bool filled, bool closed, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawPolygon(ptlist, numpts, bounds, filled, closed,
			gradient);
		return;
	}
	make_rect_valid(bounds);
	if (!filled)
		extend_by_stroke_width(bounds, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(bounds));
	if (!draw.IsDirty())
		return;
	fSkia->DrawPolygon(ptlist, numpts, filled, closed, &gradient);
}


void
SkiaDrawingEngine::StrokePoint(const BPoint& point, const rgb_color& color)
{
	StrokeLine(point, point, color);
}


void
SkiaDrawingEngine::StrokeLine(const BPoint& start, const BPoint& end,
	const rgb_color& color)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeLine(start, end, color);
		return;
	}
	BRect touched(start, end);
	make_rect_valid(touched);
	touched = fSkia->ClipRect(touched);
	Draw draw(this, touched);
	if (!draw.IsNeeded())
		return;
	if (!fSkia->StraightLine(start, end, color)) {
		rgb_color previousColor = fSkia->HighColor();
		drawing_mode previousMode = fSkia->DrawingMode();
		fSkia->SetHighColor(color);
		fSkia->SetDrawingMode(B_OP_OVER);
		fSkia->StrokeLine(start, end);
		fSkia->SetDrawingMode(previousMode);
		fSkia->SetHighColor(previousColor);
	}
}


void
SkiaDrawingEngine::StrokeRect(BRect r, const rgb_color& color)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeRect(r, color);
		return;
	}
	make_rect_valid(r);
	Draw draw(this, fSkia->ClipRect(r));
	if (!draw.IsNeeded())
		return;
	fSkia->StrokeRect(r, color);
}


void
SkiaDrawingEngine::FillRect(BRect r, const rgb_color& color)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::FillRect(r, color);
		return;
	}
	make_rect_valid(r);
	Draw draw(this, fSkia->ClipRect(r));
	if (!draw.IsNeeded())
		return;
	fSkia->FillRect(r, color);
}


void
SkiaDrawingEngine::FillRegion(BRegion& r, const rgb_color& color)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::FillRegion(r, color);
		return;
	}
	BRect frame = fSkia->Map().ToReal(r.Frame());
	if (!fSkia->Bounds().Contains(frame))
		return;
	// #5633, 35: the region is clipped already, as in Haiku's engine; the
	// clipping a view left behind is another one
	Draw draw(this, r, false);
	if (!draw.IsDirty())
		return;
	fSkia->FillRegionNoClipping(r, color);
}


void
SkiaDrawingEngine::StrokeRect(BRect r)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeRect(r);
		return;
	}
	make_rect_valid(r);
	BRect clipped(r);
	extend_by_stroke_width(clipped, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsNeeded())
		return;
	fSkia->StrokeRect(r, NULL);
}


void
SkiaDrawingEngine::FillRect(BRect r)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::FillRect(r);
		return;
	}
	make_rect_valid(r);
	r = fSkia->AlignRect(r);
	Draw draw(this, fSkia->TransformAndClipRect(r));
	if (!draw.IsNeeded())
		return;
	fSkia->FillRect(r, NULL);
}


void
SkiaDrawingEngine::StrokeRect(BRect r, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeRect(r, gradient);
		return;
	}
	make_rect_valid(r);
	BRect clipped(r);
	extend_by_stroke_width(clipped, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsNeeded())
		return;
	fSkia->StrokeRect(r, &gradient);
}


void
SkiaDrawingEngine::FillRect(BRect r, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::FillRect(r, gradient);
		return;
	}
	make_rect_valid(r);
	r = fSkia->AlignRect(r);
	Draw draw(this, fSkia->TransformAndClipRect(r));
	if (!draw.IsNeeded())
		return;
	fSkia->FillRect(r, &gradient);
}


void
SkiaDrawingEngine::FillRegion(BRegion& r)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::FillRegion(r);
		return;
	}
	BRect clipped = fSkia->TransformAndClipRect(r.Frame());
	Draw draw(this, clipped);
	if (!draw.IsDirty())
		return;
	fSkia->FillRegion(&r, NULL);
}


void
SkiaDrawingEngine::FillRegion(BRegion& r, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::FillRegion(r, gradient);
		return;
	}
	BRect clipped = fSkia->TransformAndClipRect(r.Frame());
	Draw draw(this, clipped);
	if (!draw.IsDirty())
		return;
	fSkia->FillRegion(&r, &gradient);
}


void
SkiaDrawingEngine::DrawRoundRect(BRect r, float xrad, float yrad,
	bool filled)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawRoundRect(r, xrad, yrad, filled);
		return;
	}
	make_rect_valid(r);
	BRect bounds(r);
	if (!filled)
		extend_by_stroke_width(bounds, fSkia->PenSize());
	BRect clipped = fSkia->TransformAndClipRect(bounds);
	clipped.left = floorf(clipped.left);
	clipped.top = floorf(clipped.top);
	clipped.right = ceilf(clipped.right);
	clipped.bottom = ceilf(clipped.bottom);
	Draw draw(this, clipped);
	if (!draw.IsNeeded())
		return;
	fSkia->DrawRoundRect(r, xrad, yrad, filled, NULL);
}


void
SkiaDrawingEngine::DrawRoundRect(BRect r, float xrad, float yrad,
	bool filled, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawRoundRect(r, xrad, yrad, filled, gradient);
		return;
	}
	make_rect_valid(r);
	BRect bounds(r);
	if (!filled)
		extend_by_stroke_width(bounds, fSkia->PenSize());
	BRect clipped = fSkia->TransformAndClipRect(bounds);
	clipped.left = floorf(clipped.left);
	clipped.top = floorf(clipped.top);
	clipped.right = ceilf(clipped.right);
	clipped.bottom = ceilf(clipped.bottom);
	Draw draw(this, clipped);
	if (!draw.IsNeeded())
		return;
	fSkia->DrawRoundRect(r, xrad, yrad, filled, &gradient);
}


void
SkiaDrawingEngine::DrawShape(const BRect& bounds, int32 opcount,
	const uint32* oplist, int32 ptcount, const BPoint* ptlist, bool filled,
	const BPoint& viewToScreenOffset, float viewScale)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawShape(bounds, opcount, oplist, ptcount, ptlist,
			filled, viewToScreenOffset, viewScale);
		return;
	}
	Draw draw(this);
	if (draw.IsDirty()) {
		fSkia->DrawShape(opcount, oplist, ptcount, ptlist, filled,
			viewToScreenOffset, viewScale, NULL);
	}
}


void
SkiaDrawingEngine::DrawShape(const BRect& bounds, int32 opcount,
	const uint32* oplist, int32 ptcount, const BPoint* ptlist, bool filled,
	const BGradient& gradient, const BPoint& viewToScreenOffset,
	float viewScale)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawShape(bounds, opcount, oplist, ptcount, ptlist,
			filled, gradient, viewToScreenOffset, viewScale);
		return;
	}
	Draw draw(this);
	if (draw.IsDirty()) {
		fSkia->DrawShape(opcount, oplist, ptcount, ptlist, filled,
			viewToScreenOffset, viewScale, &gradient);
	}
}


void
SkiaDrawingEngine::DrawTriangle(BPoint* pts, const BRect& bounds,
	bool filled)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawTriangle(pts, bounds, filled);
		return;
	}
	BRect clipped(bounds);
	if (!filled)
		extend_by_stroke_width(clipped, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsDirty())
		return;
	fSkia->DrawTriangle(pts[0], pts[1], pts[2], filled, NULL);
}


void
SkiaDrawingEngine::DrawTriangle(BPoint* pts, const BRect& bounds,
	bool filled, const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::DrawTriangle(pts, bounds, filled, gradient);
		return;
	}
	BRect clipped(bounds);
	if (!filled)
		extend_by_stroke_width(clipped, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(clipped));
	if (!draw.IsDirty())
		return;
	fSkia->DrawTriangle(pts[0], pts[1], pts[2], filled, &gradient);
}


void
SkiaDrawingEngine::StrokeLine(const BPoint& start, const BPoint& end)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeLine(start, end);
		return;
	}
	BRect touched(start, end);
	make_rect_valid(touched);
	extend_by_stroke_width(touched, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(touched));
	if (!draw.IsNeeded())
		return;
	fSkia->StrokeLine(start, end);
}


void
SkiaDrawingEngine::StrokeLine(const BPoint& start, const BPoint& end,
	const BGradient& gradient)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeLine(start, end, gradient);
		return;
	}
	BRect touched(start, end);
	make_rect_valid(touched);
	extend_by_stroke_width(touched, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(touched));
	if (!draw.IsNeeded())
		return;
	fSkia->StrokeLine(start, end, gradient);
}


void
SkiaDrawingEngine::StrokeLineArray(int32 numLines,
	const ViewLineArrayInfo* lineData)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		DrawingEngine::StrokeLineArray(numLines, lineData);
		return;
	}
	if (lineData == NULL || numLines <= 0)
		return;
	const ViewLineArrayInfo* data = &lineData[0];
	BRect touched(min_c(data->startPoint.x, data->endPoint.x),
		min_c(data->startPoint.y, data->endPoint.y),
		max_c(data->startPoint.x, data->endPoint.x),
		max_c(data->startPoint.y, data->endPoint.y));
	for (int32 i = 1; i < numLines; i++) {
		data = &lineData[i];
		BRect box(min_c(data->startPoint.x, data->endPoint.x),
			min_c(data->startPoint.y, data->endPoint.y),
			max_c(data->startPoint.x, data->endPoint.x),
			max_c(data->startPoint.y, data->endPoint.y));
		touched = touched | box;
	}
	extend_by_stroke_width(touched, fSkia->PenSize());
	Draw draw(this, fSkia->TransformAndClipRect(touched));
	if (!draw.IsNeeded())
		return;

	rgb_color oldColor = fSkia->HighColor();
	struct pattern pattern = fSkia->Pattern();
	fSkia->SetPattern(B_SOLID_HIGH);
	for (int32 i = 0; i < numLines; i++)
		fSkia->AnnounceLine(lineData[i].startPoint, lineData[i].endPoint);
	for (int32 i = 0; i < numLines; i++) {
		data = &lineData[i];
		fSkia->SetHighColor(data->color);
		fSkia->StrokeLine(data->startPoint, data->endPoint);
	}
	fSkia->SetHighColor(oldColor);
	fSkia->SetPattern(pattern);
}


BPoint
SkiaDrawingEngine::DrawString(const char* string, int32 length,
	const BPoint& pt, escapement_delta* delta)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		return DrawingEngine::DrawString(string, length, pt, delta);
	}
	// The pen position stays ServerFont's (decision 5). M13 step 1: for
	// unrotated text without a view transform, DrawStringDry() is the
	// string's width, the x of the same GlyphLayoutEngine pass that the
	// drawing does (font, delta and spacing alike), so a drawn string is
	// laid out once. Otherwise, and when nothing is drawn, as before.
	bool fast = fSkia->Font().Rotation() == 0.0f
		&& fSkia->IsIdentityTransform();
	double advance = HUGE_VAL;
	{
		Draw draw(this);
		if (draw.IsDirty()) {
			fSkia->DrawString(string, length, pt, delta, NULL,
				fast ? &advance : NULL);
		}
	}
	if (fast && advance != HUGE_VAL)
		return BPoint(pt.x + (float)advance, pt.y);
	return DrawStringDry(string, length, pt, delta);
}


BPoint
SkiaDrawingEngine::DrawString(const char* string, int32 length,
	const BPoint* offsets)
{
	if (!_Gpu()) {
		CpuTimer cpuTimer(this);
		return DrawingEngine::DrawString(string, length, offsets);
	}
	// One layout: the pen is GlyphLayoutEngine's Finish() after the last
	// offset glyph. DrawStringDry() only when nothing was drawn.
	BPoint pen(HUGE_VAL, HUGE_VAL);
	{
		Draw draw(this);
		if (draw.IsDirty())
			fSkia->DrawString(string, length, BPoint(), NULL, offsets, NULL,
				&pen);
	}
	if (pen.x != HUGE_VAL)
		return pen;
	return DrawStringDry(string, length, offsets);
}
