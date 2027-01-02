/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The compositor in app_server (M11 A1, docs/APP-SERVER-COMPOSITOR.md).
 * Each window draws into its own buffer; a compose thread puts them on
 * the screen with Vulkan (RADV, or Lavapipe without a GPU). On by
 * default; gpu_compositor false in the radeon_hd settings, safe mode and
 * the fail-safe video mode keep the CPU mode.
 */
#ifndef COMPOSITOR_H
#define COMPOSITOR_H


#include <GraphicsDefs.h>
#include <Locker.h>
#include <ObjectList.h>
#include <OS.h>
#include <Referenceable.h>
#include <Region.h>

#include <vector>


// M11 step 3b: one image of a Vulkan view's swapchain, from the program's
// AS_R5_SHARE_IMAGES message (docs/APP-SERVER-COMPOSITOR.md).
struct compositor_share_image {
	uint8		token[16];
	sem_id		sem;
	uint32		width;
	uint32		height;
	uint32		pitch;
	uint32		format;
};

static const uint32 kMaxShareImages = 4;
// Half of what the R5 DRM library keeps (R5_SHARE_IMPORTS, r5_translate.c), so
// that one program cannot have them all. With those of swapchains that ended and
// are not freed yet.
static const uint32 kMaxTeamShareImages = 64;


class Desktop;
class DrawingEngine;
class HWInterface;
class RenderingBuffer;
class ServerBitmap;
class SkiaGpu;
struct r5_scale_map;
class View;
class Window;
class WindowBuffer;
class WindowHWInterface;
struct CompositorVulkan;
struct compositor_scan_extra;


class Compositor {
public:
	// NULL when gpu_compositor is false, in safe mode, or when no Vulkan
	// device starts:
	// the desktop then runs in the CPU mode.
	static	Compositor*			Create(Desktop* desktop, HWInterface* screen,
									bool startHidden = false);
								~Compositor();

	// Fast user switching: hide or show this desktop's compositor without
	// destroying its window buffers. Called with fWindowLock write-locked.
			void				SetHidden(bool hidden, HWInterface* screen);
	// Before a screen goes to HDR: the main screen shows its own buffer
	// again, which HDR is converted from. After a change: the page flip
	// starts again when it can, and the screens in HDR get all there is.
			void				HDRStarting();
			void				HDRChanged();
			bool				IsHidden() const { return fHidden; }
			uint64				WindowBytes() const
									{ return (uint64)atomic_get64(
										(int64*)&fWindowBytes); }
	static	uint64				TotalWindowBytes();
	// 7 Dec 2026 (Skia CPU): a CPU window's back buffer (WindowBackBuffer)
	// counts in the window memory and its budget, as its buffer does.
	// ReserveBackBytes() fails when it would pass the budget; the window
	// then stays single buffered.
			bool				ReserveBackBytes(uint64 bytes);
			void				ReturnBackBytes(uint64 bytes);

	// M13 step 0: a mouse move, for the input latency in the report.
	// Called by the screen's MoveCursorTo, from the mouse thread.
	static	void				NoteInput();

	// Whether windows draw into their buffers and the compose runs now.
	// False in the CPU mode and while paused for direct access (step 5).
			bool				IsActive() const
									{ return fActive && !fPaused; }
	// The GPU mode for this session, also while paused.
			bool				IsEnabled() const { return fActive; }

	// M11 step 5, decision 9: programs that write straight to the screen.
	// fWindowLock write-locked, before the program gets B_DIRECT_START:
	// waits for the compose in flight and pauses.
			void				DirectAccessStarting();
	// fWindowLock write-locked, after the program's state changed.
			void				DirectAccessChanged(Window* window,
									bool accessing);
	// BWindowScreen (Desktop::LockDirectScreen), no lock held.
			void				DirectScreenChanged(bool locked);

	// ServerWindow::_CreateWindow: the engine of a new window.
			DrawingEngine*		CreateWindowEngine(WindowHWInterface** _iface);
			void				AddWindow(Window* window,
									WindowHWInterface* iface);
	// Window::~Window, after its engine is gone.
			void				RemoveWindow(Window* window);
	// Window::~Window, around the engine's end and RemoveWindow, so a
	// rebind (pause, CPU mode, restart) never uses the deleted engine.
			bool				LockEntries() { return fEntryLock.Lock(); }
			void				UnlockEntries() { fEntryLock.Unlock(); }

	// Desktop thread, all windows locked.
			void				ClippingChanged();
			void				SetBackgroundColor(rgb_color color);

	// Any thread: a part of the screen needs a new compose. With a source,
	// that window changed it (its own drawing or its move): the glass of
	// the windows above it is blurred again there (M11 step 4).
			void				Damage(const BRegion& region);
			void				Damage(const BRegion& region,
									WindowHWInterface* source);
	// Display scaling: a part of the desktop in logical units, as Desktop
	// and ServerApp know it.
			void				DamageLogical(const BRegion& region);
	// All windows locked, before the clipping is rebuilt for it.
			void				SetScale(float scale);
			float				Scale() const { return fScale; }
	// The scale of the desktop's person (Desktop::_R5AdoptScale()).
			void				SetChosenScale(float scale);
	// False where Painter draws: Safe mode, gpu_draw false, no Skia.
			bool				CanScale() const;
	// The chosen scale, 1 where the desktop cannot be scaled now.
			float				WantedScale() const;
	// The same without a pause: the scale once it is over.
			float				ResumeScale() const;

	// M11 step 4: the user's window effects (<WindowEffects.h>). The first
	// at start, the second with all windows locked.
			void				SetInitialEffects(uint32 effects,
									int32 strength);
			void				SetEffects(uint32 effects, int32 strength);
	// Dark glass shows half the blur (a theme's dark colours). Set by the
	// desktop thread at start and when the colours change, so the
	// compositor thread never takes the settings lock.
			void				SetDarkGlass(bool dark);
	// Whether a glass view's background is drawn with alpha 0 now.
			bool				GlassActive() const;
	// M13 step 4 (owner, 17 Nov 2026): on Lavapipe a resize shows only the
	// window's outline, and the window is drawn at its new size at the end.
			bool				OutlineResize() const
									{ return IsActive() && fOnLavapipe; }
	// A graphics card renders the desktop now, not the processor.
			bool				OnGraphicsCard() const
									{ return IsActive() && !fOnLavapipe; }

	// Start splash (owner, 17 Nov 2026): Window::EndUpdate of a window with
	// a frame that has no update left. While the boot picture is held, the
	// hold ends once everything recorded up to now is drawn.
			void				WindowDrawn();

	// M12: Skia's context while the GPU draws (gpu_draw), else NULL.
			SkiaGpu*			Skia() const { return fSkia; }
			bool				DebugEnabled() const { return fDebug; }
	// All windows locked: a view of this window was marked or unmarked.
			void				GlassViewChanged(Window* window, View* view);
	// With the window locked: whether its glass views are elsewhere than in
	// the last ClippingChanged(), which then has to run again.
			bool				GlassAreaMoved(Window* window);
	// 9 Dec 2026, from View::Draw() (window locked): a glass view of this
	// window has a new colour; the glass effect takes the colours of its
	// glass views again, for the edges of what is drawn on them.
			void				GlassTintsChanged(Window* window);
	// Display scaling, from View::Draw() (window locked): the background of
	// a desktop window's view changed. On a screen with another scale than
	// the main one it is drawn again in the pixels of that screen.
			void				DrawParts(Window* window, View* view);

	// The screen rectangle the window's buffer covers; false without a
	// buffer. Drawing is limited to it, whatever the window's regions say.
			bool				BufferBounds(Window* window,
									clipping_rect* _bounds, int32* _firstX,
									int32* _firstY);

	// M11 step 3b, from a ServerApp thread. ShareImages and ShareDeclined
	// with all windows locked; window is the view's window, team the
	// connection's ServerApp::ClientTeam().
			status_t			ShareImages(Window* window, int32 viewToken,
									team_id team, uint32 count,
									const compositor_share_image* images,
									int32* _shareId);
			void				ShareDeclined(Window* window);
			status_t			SharePresent(team_id team, int32 viewToken,
									int32 shareId, uint32 index);
			void				ShareEnd(team_id team, int32 viewToken,
									int32 shareId);
	// 13 Dec 2026, the present without a reply: the handshake (the share
	// exists and the refused semaphore is the team's), what SharePresent
	// would answer now (index 0), and a refused present: its image goes
	// back and the refused semaphore is released.
			status_t			ShareAsync(team_id team, int32 viewToken,
									int32 shareId, sem_id refused);
			status_t			ShareStatus(team_id team, int32 viewToken,
									int32 shareId);
			void				ShareRefused(team_id team, int32 viewToken,
									int32 shareId, uint32 index,
									sem_id refused);
	// #5548: AS_R5_SHARE_WAKE. The program's wake semaphore (released
	// after every image semaphore) and its changed semaphore (released
	// when the view's size stops matching the images). B_OK when the
	// share takes presents and both are the team's.
			status_t			ShareWake(team_id team, int32 viewToken,
									int32 shareId, sem_id wake,
									sem_id changed);
	// GPU performance round 1, M1: AS_R5_SHARE_FIFO (R5ServerProtocol.h).
	// From B_OK on, presents of this share queue instead of overtaking.
			status_t			ShareFifo(team_id team, int32 viewToken,
									int32 shareId);
	// #5613: AS_R5_SHARE_ALPHA (R5ServerProtocol.h). From B_OK on, the
	// share's images are premultiplied and drawn over what lies below.
			status_t			ShareAlpha(team_id team, int32 viewToken,
									int32 shareId);
	// M11 fourth review: from a ServerWindow thread, window read-locked.
			void				ShareViewsChanged(Window* window);
	// M11 fourth review: from ~ServerWindow, all windows locked, before
	// the app can go.
			void				ShareWindowGone(Window* window);

private:
	friend class WindowBuffer;

			struct Entry;
			struct Ghost;
			struct Layer;
			struct Share;
			struct ShareDraw;
			typedef BObjectList<Layer, true> LayerList;
			typedef BObjectList<ShareDraw, true> ShareDrawList;

								Compositor(Desktop* desktop,
									HWInterface* screen);

			status_t			_Init();
			status_t			_InitVulkan(bool radv, const char** reason);
			status_t			_InitSharedVulkan(CompositorVulkan* shared,
									const char** reason);
			// M13 step 2: the sampler and the blank image
			bool				_InitImages(const char** _reason);
			// M13 step 2, gpu_debug: the compose time per pass
			enum {
				kPassCopy = 0,
				kPassBlur,
				kPassShadow,
				kPassGlass,
				kPassAnimation,
				kPassCount
			};
			static const int32	kPassStamps = 128;
			void				_Stamp(int32 pass);
			bool				_RecordBufferCopy(const Layer* layer,
									const BRegion& region,
									struct VkBuffer_T* frame,
									uint32 frameStride, bool lean = false);
			// M13 step 3: gpu_lavapipe_msaa (0: the default, 4)
			int32				fLavapipeMsaa = 0;
			// gpu_compositor_cull false: no occlusion culling (test switch)
			bool				fNoCull = false;
			// GPU perf round 1, I1: gpu_share_wait_us, the most a frame
			// waits for shared views whose mark has not passed yet (0: off,
			// the poll as before); the clock-paced loop wakes that much
			// earlier. Per report (gpu_debug): waits that landed, that ran
			// out, and the longest.
			// GPU perf round 1, C2: the shared-view draws of a frame,
			// reused (their regions keep their memory); compose thread
			std::vector<ShareDraw*>	fShareDrawPool;
			bigtime_t			fShareWaitUs = 0;
			int64				fShareWaitLanded = 0;
			int64				fShareWaitMissed = 0;
			bigtime_t			fShareWaitMax = 0;
			// GPU perf round 1, A6: gpu_rect_compose, narrow rectangles
			// with compose.comp instead of one copy per row (off by
			// default); A10: gpu_lean_barriers, a barrier between layers
			// only where a later one touches what an earlier one wrote
			bool				fRectCompose = false;
			bool				fLeanBarriers = false;
			bool				_RecordImageCopy(const Layer* layer,
									const BRegion& region,
									struct VkBuffer_T* frame,
									uint32 frameStride, bool lean = false);
			void				_TakeStamps(uint32 slot);
			int32				fStampCount = 0;
			int32				fStampPass[kPassStamps];
			// GPU perf round 1, A12: the timestamps of each compose slot
			// (queries slot * kPassStamps on), read once its fence passed,
			// so a gpu_debug frame may stay in flight too
			int32				fSlotStampCount[2] = { 0, 0 };
			int32				fSlotStampPass[2][kPassStamps];
			bigtime_t			fPassTime[kPassCount] = {};
			int32				fPassFrames = 0;
			// M12
			void				_InitSkia(bool forceFail);
	static	void				_SkiaWake(void* cookie);
	static	status_t			_SkiaWarmUp(void* cookie);
	// M12: Skia's runs on their own thread, so one slow run (seconds on
	// Lavapipe while other programs use every core) does not stop the
	// compose, the pointer and the windows that already have pixels
	static	status_t			_DrawThread(void* data);
			void				_DrawLoop();
			void				_StopDrawThread();
			void				_ExitVulkan();
			bool				_WaitRetrace(bigtime_t next);
			void				_DestroyOwnObjects(CompositorVulkan* vk);
			bool				_WaitComposeSlot(uint32 slot,
									const char** _failure = NULL);
			void				_FreeComposeSlot(CompositorVulkan* vk,
									uint32 slot);
			bool				_PollPendingFence();
			void				_DrainComposeSlots();
	static	void				_DrainForRead(void* cookie);
			void				_WaitSlotsForRead();
			void				_SetSlotInFlight(CompositorVulkan* vk,
									uint32 slot, bool inFlight);
			// 6 Dec 2026 (audit area 2): a frame's fence that is not
			// waited for holds what the frame reads (_HoldFrame()); a slot
			// whose wait failed keeps all of it for good (_KeepComposeSlot(),
			// freed with the device); fAsyncInFlight follows the slots.
			bool				_AnySlotInFlight() const;
			bool				_FrameWritesScreen() const;
			void				_HoldFrame(CompositorVulkan* vk, uint32 slot,
									const LayerList& layers,
									std::vector<uint64>& signals);
			void				_KeepComposeSlot(CompositorVulkan* vk,
									uint32 slot);
			void				_UpdateAsyncInFlight(CompositorVulkan* vk);
			WindowBuffer*		_AllocateBuffer(uint32 width, uint32 height,
									bool memory = true);
			void				_FreeBuffer(WindowBuffer* buffer,
									uint64 vulkanBuffer, uint64 vulkanMemory);
			bool				_EnsureFrame(uint32 width, uint32 height);
			WindowBuffer*		_AllocateOrMakeRoom(uint32 width,
									uint32 height, const Entry* keep,
									bool memory);
			Entry*				_FindEntry(Window* window) const;
			// 9 Dec 2026: the window locked
			void				_UpdateGlassTints(Entry* entry,
									Window* window,
									const r5_scale_map& map);

	static	status_t			_ComposeThread(void* data);
			void				_ComposeLoop();
			bool				_Compose(const BRegion& damage,
									const LayerList& layers,
									const ShareDrawList& shares,
									bool effects);
			// Display scaling, a scale per screen: a window on a screen
			// with another grid than its own
			struct WindowShape;
			bool				_ShapeOf(Window* window,
									const r5_scale_map& map,
									WindowShape& shape);
			void				_FillLayer(Layer* layer, Window* window,
									const r5_scale_map& map,
									const WindowShape& shape);
			void				_AddParts(Layer* layer, Window* window,
									const r5_scale_map& map,
									LayerList& parts);
			// fEntryLock held
			WindowBuffer*		_KeepPart(const ServerBitmap* picture);
			void				_TakePartDamage(BRegion& damage,
									BRegion& generic);
			void				_RecordParts(const LayerList& layers);
	static	ShareDraw*			_ShareOn(const Layer* layer, ShareDraw* draw,
									ShareDraw& mapped);
			// Display scaling: the spare edge pixels (r5_seam)
			void				_FindSeams(LayerList& layers) const;
			void				_GrowSeams(BRegion& region,
									const LayerList& layers) const;
			void				_RecordSeams(const Layer* layer,
									const BRegion& damage, uint64 frame,
									uint32 frameStride);
			// M11 step 4
			bool				_PrepareEffects(BRegion& damage,
									const LayerList& layers,
									const BRegion& generic);
			bool				_EnsureShadowMask(Layer* layer);
			// M13 step 4
			bool				_StretchShadowMask(Layer* layer,
										const BRegion& local);
			bool				_ShadowSettleDamage(bigtime_t now);
			bool				_EnsureGlassCache(Layer* layer,
									const BRegion& glass);
			// 9 Dec 2026: a blur this frame does not record is redone
			void				_KeepBlurStale(Layer* layer);
			bool				_EnsureScratch();
			void				_RecordBlur(Layer* layer, uint64 frame,
									uint32 frameStride);
	// GPU perf round 1, A4 (gpu_glass_images)
			bool				_EnsureLevelImages();
			void				_RecordBlurBatched(Layer* layer,
									uint64 frame, uint32 frameStride);
			WindowBuffer*		_AllocateDeviceBuffer(uint32 width,
									uint32 height = 1);
			void				_RecordShadow(Layer* layer,
									const BRegion& damage, uint64 frame,
									uint32 frameStride);
	// GPU perf round 1, A7 (gpu_shadow_analytic)
			void				_RecordShadowAnalytic(Layer* layer,
									const BRegion& part, uint64 frame,
									uint32 frameStride);
			void				_RecordGlass(Layer* layer,
									const BRegion& damage, uint64 frame,
									uint32 frameStride);
			// The round outline: the arc's pixels blended by coverage
			void				_RecordCorners(Layer* layer,
									const BRegion& part, uint64 frame,
									uint32 frameStride);
			void				_RecordShareCorners(const Layer* layer,
									const ShareDraw* draw, const BRegion& part,
									uint64 frame, uint32 frameStride);
			// #5613: a see-through shared view (AS_R5_SHARE_ALPHA),
			// premultiplied, over what is composed below
			void				_RecordShareOver(const ShareDraw* draw,
									const BRegion& part, uint64 frame,
									uint32 frameStride);
			// M13 step 4: the outline of a resize on Lavapipe
			bool				_RecordOutline(Layer* layer,
									const BRegion& damage, uint64 frame,
									uint32 frameStride);
			void				_DropEffects();
			// M11 step 4b
			bool				_AnimationDamage(bigtime_t now);
			void				_AnimationFrame(LayerList& layers,
									bigtime_t now);
			void				_RecordWindowAnimation(const Layer* layer,
									const BRegion& damage, uint64 frame,
									uint32 frameStride);
			bool				_EnsureSlideBuffers(uint32 frameStride);
			void				_RecordSlideCopy(uint64 from, uint64 to,
									uint32 frameStride);
			void				_RecordSlide(uint64 frame,
									uint32 frameStride);
			void				_Present(const BRegion& damage);
			// M13 step 2: a compare frame's copies of the window images
			struct CompareCopy {
				const Layer*		layer;
				uint64				buffer;		// VkBuffer
				uint64				memory;		// VkDeviceMemory
				void*				bits;
			};
			typedef std::vector<CompareCopy> CompareCopies;
			void				_RecordCompareCopies(const LayerList& layers,
									CompareCopies& copies);
			void				_FreeCompareCopies(CompareCopies& copies);
			bool				_Compare(const BRegion& damage,
									const LayerList& layers,
									uint32 background,
									const BRegion& shared,
									const CompareCopies& copies);
			void				_ShareLog(Window* window, const char* reason);
			void				_ShareLogOn(Window* window);
			void				_ShareShape(Share* share);
			void				_ShareFrame(ShareDrawList& draws,
									BRegion& retry);
			void				_ShareFree(Share* share);
			void				_ShareRetire();
			void				_ShareGiveBack(Share* share, bool now = false);
			Share*				_ShareFind(team_id team, int32 viewToken,
									int32 shareId);
			status_t			_ShareCheck(Share* share, uint32 index);
			bool				_ShareWait(uint64 sequence,
									bigtime_t* _budget);
			int					_ShareReady(uint32 importId,
									bigtime_t* _budget, uint64* _sequence);
			void				_ShareGive(Share* share, uint32 index);
			void				_ShareSizeSignal(Share* share);
			bool				_ShareHeld(Share* share, uint32 index);
			bool				_ShareQueued(Share* share, uint32 index);
			void				_ShareRetireDone(int32 by = 0,
									uint64* _next = NULL);
			void				_ShareSlotDone(uint32 slot);
			void				_ShareSlotsPoll();
			void				_ReportShare(bigtime_t now);
			void				_ShareSlotKept(uint32 slot);
			void				_ShareMarkSlot(const ShareDrawList& shares,
									uint32 slot);
	static	status_t			_RetireThread(void* data);
			void				_RetireLoop();
			void				_ScanoutFree(CompositorVulkan* vk);
			bool				_ScanoutPrepare(RenderingBuffer* back);
			// GPU performance round 1, A2 and A3 (CompositorScanout.cpp)
			compositor_scan_extra* _ScanExtra();
			void				_ScanExtraFree(CompositorVulkan* vk);
			void				_ScanExtraForget(const char* why);
			bool				_FlipFreeParked(bigtime_t wait);
			void				_FlipCpuOff();
			bool				_FlipActive() const;
			void				_FlipStart(CompositorVulkan* vk,
									RenderingBuffer* back);
			void				_FlipWaitShown(CompositorVulkan* vk);
			int32				_FlipTarget(CompositorVulkan* vk,
									BRegion& copy, const char* stopWhy);
			void*				_FlipBuffer(CompositorVulkan* vk,
									int32 target) const;
			void				_FlipAfterFence();
			void				_FlipDropQueued();
			void				_FlipFree(CompositorVulkan* vk,
									const char* why);
			bool				_MultiScanActive() const;
			bool				_MultiScanPrepare(RenderingBuffer* back);
			void				_MultiScanFree(CompositorVulkan* vk);
			void				_MultiScanRecord(CompositorVulkan* vk,
									const BRegion& copy);
			// ownFailure: this desktop alone failed (its move onto a new
			// shared device), never the device shared by the others
			void				_TurnOff(const char* reason,
									bool ownFailure = false);
			void				_ApplyMode();
			void				_RebindEngines(bool toBuffers);
			void				_DropAnimations();
			void				_ReturnSharedImages();
			bool				_RestartAfterReset();
			// 7 Dec 2026 (audit 3.1, 3.7, A3-3): the reset ladder
			bool				_ClimbLadder(int32 failedGeneration,
									bool* _ownFailure);
			bool				_MoveToShared(bool* _ownFailure);
	static	bool				_RebuildShared(Desktop* desktop,
									HWInterface* screen, Compositor* caller,
									const char** _reason);
	static	bool				_BootSharedDevice(Desktop* desktop,
									HWInterface* screen, bool allowRadv);
			void				_Report();
			void				_ReadZeroCopySwitch();
			void				_UpdatePeriod();
			// Start splash: the boot picture is copied from the screen at
			// start, then drawn by the compose until the first window with
			// a frame is drawn
			bool				_CaptureSplash(const char** _reason);
			void				_SplashLayers(LayerList& layers,
										bigtime_t now);
			bool				_SplashDone(const LayerList& layers,
										bigtime_t now, const char** _reason);
			void				_EndSplash();

private:
			Desktop*			fDesktop;
			HWInterface*		fScreen;
			CompositorVulkan*	fVulkan;
			bool				fActive;
			bool				fOnLavapipe;
			bool				fDebug;
			bool				fForceFail;
			bool				fForceTimeout;
			bool				fForceTimeoutActive;
			// Issue #4768: pending compose fence polled across frames instead
			// of blocking _ComposeLoop synchronously.
			bool				fPendingFence;
			bool				fPendingNeedPresent;
			uint32				fPendingSlot;
			bigtime_t			fPendingStart;
			size_t				fPendingSignals;
			int32				fPendingShares;
			int32				fPendingSkipped;
			const char*			fPendingSite;
			BRegion				fPendingDamage;
			// M11 step 3b, decision 4: gpu_compositor_scanout.
			bool				fWantScanout;
			bool				fScanoutLogged;
			// GPU performance round 1, A2 and A3: gpu_page_flip and
			// gpu_multi_scanout (CompositorScanout.h); NULL until used
			compositor_scan_extra* fScanExtra;
			// This frame's front was written by the Vulkan copy.
			bool				fFrontByVulkan;
			int32				fAsyncInFlight;
			bigtime_t			fPresentSamples[128];
			int32				fPresentCount;
			bool				fRestarted;
			uint32				fGeneration;
			// M13 step 4: one row of 255 for _RecordOutline()
			BReference<WindowBuffer>	fOutlineMask;
			// 6 Dec 2026 (audit 1.6): a compare frame's copies stay with
			// its slot until the fence; those of a failed wait for good
			CompareCopies		fSlotCopies[2];
			CompareCopies		fKeptCopies;
			// 6 Dec 2026 (audit 1.7): fVulkan and fGeneration as
			// _FreeBuffer() (any thread) sees them
			BLocker				fBufferFreeLock;
			// 6 Dec 2026 (audit 1.10): the shared SkiaGpu whose signals
			// the slots still hold after _TurnOff() let go of fSkia
			SkiaGpu*			fSlotSkia = NULL;

			BLocker				fEntryLock;
			BObjectList<Entry, false> fEntries;
			// 9 Dec 2026: Entry::glassTints. A leaf lock: nothing else is
			// taken while it is held.
			BLocker				fTintLock;

			// M11 step 3b: shared views. fShareLock is taken after the
			// window lock and fEntryLock, never before.
			BLocker				fShareLock;
			BObjectList<Share, false> fShares;
			int32				fShareCounter;
			int					fFenceFd;
			// An overtaken image still waits for its mark (written under
			// fShareLock, read by the compose thread without it).
	volatile bool				fShareRetiring;
			// #5548: when the oldest overtaken image that still waits was
			// overtaken (fShareLock), and gpu_debug's counts per report:
			// given back in the present, given back later by the compose
			// thread, and the longest wait of those later ones.
			int64				fShareRetireNow;
			int64				fShareRetireWaited;
			int64				fShareRetireCompose;
			bigtime_t			fShareRetireMax;
			// #5548: gpu_debug_share, the shared-view lines of gpu_debug
			// without its timestamps and CPU compare, which keep every
			// frame on the waited path (no async scanout).
			bool				fDebugShare;
			bigtime_t			fShareReportStart;
			// #5548, fix 3: the thread that gives back an overtaken image
			// once the kernel says its mark passed, woken by fRetireSem
			// (SharePresent) instead of the compose loop's next refresh.
			sem_id				fRetireSem;
			thread_id			fRetireThread;
			// #5548, gpu_debug per report: presents of a share whose mark
			// had not passed at its frame (_ShareFrame retries), frames
			// paced by the retrace and by the clock, and the compose time
			// of frames with a shared view.
			int64				fShareNotReady;
			int64				fPacedRetrace;
			int64				fPacedClock;
			bigtime_t			fShareSamples[128];
			int32				fShareSampleCount;
			int32				fShareAsyncCount;

			BLocker				fLayerLock;
			LayerList*			fLayers;
			uint32				fBackground;

			BLocker				fDamageLock;
			BRegion				fDamage;
			bool				fWakePending;
			sem_id				fWakeSem;
			thread_id			fThread;
			bool				fQuit;
			bool				fOutOfMemory;

			bigtime_t			fPeriod;
			// 6 Dec 2026 (audit 3.5): the screens fPeriod was made for,
			// and whether the screen gives a retrace
			int32				fPeriodOutputs = -1;
			bool				fRetraceOk = true;
			bigtime_t			fLastCompose;
			// M13 step 4: the frames keep to a grid of fGridPeriod from
			// fGridEpoch; fGridSlot is the last slot that composed
			bigtime_t			fGridEpoch;
			bigtime_t			fGridPeriod;
			int64				fGridSlot;
			// M13 step 4: when the first stretched shadow mask is blurred
			// again, or 0 (compose thread)
			bigtime_t			fShadowDue;
			uint32				fFrameWidth;
			uint32				fFrameHeight;
			uint32*				fScratch;

			uint64				fWindowBytes;
			uint64				fBackBytes;
			uint64				fBudget;
			uint32				fFrames;
			bigtime_t			fSamples[128];
			int32				fSampleCount;
			// M13 step 0: the time between two frames while something
			// moves, and from a mouse move to its frame (compose thread;
			// fFrameInput under fDamageLock)
			bigtime_t			fFrameSamples[1024];
			int32				fFrameCount;
			bigtime_t			fLastFrame;
			bigtime_t			fInputSamples[1024];
			int32				fInputCount;
			bigtime_t			fFrameInput;
			bigtime_t			fReportStart;
			bigtime_t			fCpuAtReport;
			bigtime_t			fTeamCpuAtReport;
			// M11 stick: gpu_compositor_zero_copy false. Read by ShareImages,
			// written at start and by _Report.
			int32				fZeroCopyOff;
			bigtime_t			fLateLogged;

			// M11 step 4: written with all windows locked, read by the
			// compose thread once per frame.
	volatile uint32				fEffects;
	volatile int32				fStrength;
	// display scaling: pixels per logical unit, for the effects' lengths
			float				fScale;
			float				fChosenScale;
	int32						fDarkGlass;
			BRegion				fGenericDamage;
			bool				fEffectsLogged;

			// M11 step 4b: the animations. fAnimLock is taken after the
			// window lock, fEntryLock and fLayerLock, never before.
			BLocker				fAnimLock;
			BObjectList<Ghost, true> fGhosts;
			int32				fLastWorkspace;
			// M11 review: the start of the last ClippingChanged pass
			bigtime_t			fClipPassTime;
			bool				fSlideActive;
			bool				fSlideSnapshot;
			bigtime_t			fSlideStart;
			int32				fSlideDirection;
			int32				fSlideFrames;
	volatile bool				fAnimationsRunning;
			// This frame's, the compose thread's own
			LayerList*			fFrameGhosts;

			bool				fFrameAnimating;
			bool				fFrameSlide;
			bool				fFrameSlideSnapshot;
			int32				fFrameSlideShift;

			// M11 step 5. fComposeSlot is held by the compose thread for
			// one frame; it never takes the window lock while holding it.
			// Order: fWindowLock (write) -> fComposeSlot -> HWInterface.
			// 6 Dec 2026: it also guards the compose slots (slotInFlight,
			// the scratch pools' slot vectors), fPending*, fAsyncInFlight
			// writes and fVulkan going away. Every thread that changes
			// them holds it (CHANGELOG, "no freeze at Sign in"); a fence
			// wait under it is bounded by the GPU only, never by a thread
			// that needs this lock.
			BLocker				fComposeSlot;
			// #5633, 18: slotInFlight and fVulkan going away, for a screen
			// read that waits on the fences without fComposeSlot. The last
			// lock of all: its holder takes no other.
			BLocker				fSlotWaitLock;
			// the read gave up; the compose thread drains the slots
			int32				fDrainWanted = 0;
	volatile bool				fPaused;
	volatile bool				fHidden;
	volatile bool				fModePending;
			bool				fPauseRedraw;
			BObjectList<Window, false> fDirectWindows;
	// M11 review: the teams that hold or wait for the direct screen
	// (LockDirectScreen); the pause ends when none is left
			int32				fDirectScreenWanted;
			// #5907: the failure the compose loop handles next, and the
			// device it happened on. Set by _ReportFailure() from any
			// thread, taken by _TakeFailure(), both under fFailureLock (a
			// last lock: its holder takes no other). fDeviceMoved: another
			// desktop made the next device; that is not a failure.
			BLocker				fFailureLock;
			const char*	volatile fFailure;
			int32				fFailureGeneration = 0;
			int32				fDeviceMoved = 0;
			// M11 review: a compose job outlived its fence limit and the
			// grace after it; its memory is never freed (the GPU may still
			// read or write it), and the device is not torn down.
			int32				fGpuBusy;

			// M12: Skia draws the windows (gpu_draw true). The compose
			// thread runs its work; fDrawFailure says the switch to the
			// CPU mode came from the drawing (decision 8); it goes with
			// fFailure, under fFailureLock.
			SkiaGpu*			fSkia;
			bool				fDrawFailure;
			bool				fSharedDevice;
			// 7 Dec 2026 (audit 3.1): the shared device this one is on.
			// Written by the compose thread, under fFailureLock (#5907).
			int32				fSharedGeneration = 0;
			thread_id			fDrawThread;
			sem_id				fDrawSem;
			volatile bool		fDrawQuit;
			void				_NotifySharedDrawFailure(const char* reason,
									int32 generation);
			void				_NotifyDeviceMoved();
			void				_ReportFailure(const char* reason,
									int32 generation, bool draw = false);
			const char*			_TakeFailure(int32& _generation);
			void				_ForgetOldDevice();
	static	void				_SharedSkiaWake(void* cookie);
	static	status_t			_SharedDrawThread(void* data);
	static	void				_SharedDrawLoop(int32 generation);

			// Start splash. fSplashHolding is cleared by the compose thread
			// only; fSplashAsked is set by WindowDrawn() from any thread.
	volatile bool				fSplashHolding;
			int32				fSplashAsked;
			int32				fSplashRenew;
			int64				fSplashTicket;
			bigtime_t			fSplashStart;
			// the last frame in which a window changed (compose thread)
			bigtime_t			fSplashChanged;
			bool				fFrameSplash;
			// X1 boot i7d: the first frame with the windows was shown
			bool				fDesktopShown;
			BRect				fSplashArea;
			BReference<WindowBuffer>	fSplashText;
			BReference<WindowBuffer>	fSplashPebble;
			BReference<WindowBuffer>	fSplashIcons;
			int32				fSplashTextLeft;
			int32				fSplashPebbleLeft;
			int32				fSplashLogoTop;
			int32				fSplashIconsLeft;
			int32				fSplashIconsTop;
};


#endif	// COMPOSITOR_H
