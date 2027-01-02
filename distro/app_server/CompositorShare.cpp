/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Compositor direct-access pause/resume and zero-copy shared Vulkan views.
 */


#include "CompositorPrivate.h"
#include "CompositorScanout.h"


//	#pragma mark - direct access (M11 step 5, decision 9)


/*!	A program is about to get B_DIRECT_START (a BDirectWindow) or has the
	screen (BWindowScreen). Called with fWindowLock write-locked, before the
	program learns the front buffer: waits for the compose in flight (a late
	fence is not a failure, decision 14), then every window draws to the
	screen again. The redraw the CPU-mode way follows from the compose
	thread once this write lock is released (_ApplyMode), because this can
	be called from inside a clipping rebuild.
*/
void
Compositor::DirectAccessStarting()
{
	if (!fActive || fPaused)
		return;
	{
		BAutolock slot(fComposeSlot);
		fPaused = true;
		// 6 Dec 2026 (audit 1.5): the program writes the front buffer
		// after this; a frame that still writes the screen's memory
		// (the RADV scanout, at most kFenceLimit) ends first. A late
		// frame in the compositor's memory is not shown in the pause.
		if (_FrameWritesScreen())
			_DrainComposeSlots();
		// #5633, 27 (gpu_page_flip): the program writes the boot frame
		// buffer, so the display shows that one again. The imports go; the
		// first frame after the pause makes them, and the second buffer,
		// again.
		if (_FlipActive()) {
			if (atomic_get(&fGpuBusy) != 0)
				_ScanExtraForget("direct window");
			else
				_ScanoutFree(fVulkan);
			fScanExtra->flip.failedGeneration = 0;
		}
	}
	_RebindEngines(false);
	{
		BAutolock _(fLayerLock);
		fLayers->MakeEmpty();
	}
	_DropAnimations();
	log_line("compositor paused: direct window");

	fPauseRedraw = true;
	fModePending = true;
	release_sem(fWakeSem);
}


/*!	fWindowLock write-locked. When the last direct access stops, the resume
	is left to the compose thread: it takes the window lock after the one
	held now, so a direct window that is moved (stop, then start, under one
	write lock) never resumes and pauses the compositor.
*/
void
Compositor::DirectAccessChanged(Window* window, bool accessing)
{
	BAutolock _(fEntryLock);
	if (accessing) {
		if (!fDirectWindows.HasItem(window))
			fDirectWindows.AddItem(window);
		return;
	}
	if (fDirectWindows.RemoveItem(window) && fDirectWindows.IsEmpty()
		&& fPaused) {
		fModePending = true;
		release_sem(fWakeSem);
	}
}


//!	BWindowScreen: Desktop::LockDirectScreen() and UnlockDirectScreen().
void
Compositor::DirectScreenChanged(bool locked)
{
	// M11 fourth review: an unlock gives its count back below even when
	// the GPU mode has ended meanwhile.
	if (!fActive && locked)
		return;
	if (locked) {
		if (!fDesktop->LockAllWindows())
			return;
		// set before the pause, so a resume the pause schedules sees it
		atomic_add(&fDirectScreenWanted, 1);
		DirectAccessStarting();
		// Display scaling: the program draws in the screen's pixels and
		// asks for its size as soon as it has the lock, so the desktop goes
		// to 100 % now and not from the compose thread.
		if (fScale != 1.0f) {
			fPauseRedraw = false;
			fDesktop->CompositorTurnedOff();
		}
		fDesktop->UnlockAllWindows();
		return;
	}
	// M11 review: a count, not a flag. A team that waits for the lock
	// while another gives it up keeps the pause.
	// Review after M11: atomic_add, not a compare-and-swap. Haiku's inline
	// atomic_test_and_set is a weak CAS and returns the expected value
	// also when it failed (ARM64), which would resume while a team still
	// holds the screen. A count that was already 0 (a lock taken while the
	// GPU mode was off) is given back.
	int32 wanted = atomic_add(&fDirectScreenWanted, -1);
	if (wanted <= 0) {
		atomic_add(&fDirectScreenWanted, 1);
		wanted = 0;
	}
	if (wanted > 1 || !fActive)
		return;
	fModePending = true;
	release_sem(fWakeSem);
}


/*!	The compose thread, outside the compose slot: after a pause, the desktop
	is redrawn the CPU-mode way; once no program has direct access, the
	windows go back to their buffers, every window draws once, and the
	compose starts again.
*/
void
Compositor::_ApplyMode()
{
	if (fSkia != NULL)
		fSkia->SetComposeBlocked(true);
	bool locked = fDesktop->LockAllWindows();
	if (fSkia != NULL)
		fSkia->SetComposeBlocked(false);
	if (!locked)
		return;
	fModePending = false;
	fEntryLock.Lock();
	// Display scaling: a BDirectWindow has its own memory then, and does not
	// keep the compositor paused once a BWindowScreen has gone.
	bool direct = (!fDirectWindows.IsEmpty() && ResumeScale() == 1.0f)
		|| atomic_get(&fDirectScreenWanted) > 0;
	fEntryLock.Unlock();
	if (fActive && fPaused && !direct) {
		_RebindEngines(true);
		fPaused = false;
		fPauseRedraw = false;
		// the clipping is rebuilt with the GPU mode's regions, the buffers
		// are checked, and every window draws all of itself once
		fDesktop->CompositorTurnedOff();
		Damage(BRegion(BRect(0, 0, (float)fFrameWidth - 1,
			(float)fFrameHeight - 1)));
		log_line("compositor resumed");
	} else if (fPaused && fPauseRedraw) {
		fPauseRedraw = false;
		fDesktop->CompositorTurnedOff();
	}
	fDesktop->UnlockAllWindows();
}


//!	All windows locked: every window draws into its buffer, or to the screen.
void
Compositor::_RebindEngines(bool toBuffers)
{
	BAutolock _(fEntryLock);
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		if (entry->window == NULL || entry->window->GetDrawingEngine() == NULL)
			continue;
		if (toBuffers)
			entry->window->GetDrawingEngine()->SetHWInterface(entry->iface);
		else
			entry->window->GetDrawingEngine()->SetHWInterface(fScreen);
	}
	// M11 review: the resume ends the pause under the same lock, so a
	// window AddWindow binds in between is not left on the screen
	if (toBuffers)
		fPaused = false;
}


//!	No animation while paused (step 5) or after the switch to the CPU mode.
void
Compositor::_DropAnimations()
{
	BAutolock entryLock(fEntryLock);
	BAutolock _(fAnimLock);
	for (int32 i = 0; i < fEntries.CountItems(); i++)
		fEntries.ItemAt(i)->animOpen = false;
	fGhosts.MakeEmpty();
	fSlideActive = false;
	fAnimationsRunning = false;
}


/*!	The CPU mode, or the device goes: every shared image that app_server
	holds goes back to its program, so none waits in its acquire for an
	image that will never be shown. Its next present is refused and it makes
	a copy swapchain (docs/APP-SERVER-COMPOSITOR.md, "The reset path").
*/
void
Compositor::_ReturnSharedImages()
{
	BAutolock _(fShareLock);
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		share->broken = true;
		// M11 review: app_server ended it, the program still waits.
		// #5548: an image a slot still reads goes back to its program too
		// (it will not be shown again), but its slot bits stay: the device
		// may still be live (_TurnOff("window memory"), a ladder step
		// after a failed draw) with a frame in flight that reads it, and
		// _ShareRetire() frees the buffer only once that slot is done.
		if (!share->ended || share->giveBack)
			_ShareGiveBack(share, true);
		else {
			for (uint32 n = 0; n < share->count; n++)
				share->images[n].draining = false;
		}
	}
}



//	#pragma mark - shared views (M11 step 3b)


/*!	"app_server: window <id> zero-copy off: <reason>", once per window.
	Called with all windows locked.
*/
void
Compositor::_ShareLog(Window* window, const char* reason)
{
	BAutolock _(fEntryLock);
	Entry* entry = _FindEntry(window);
	if (entry == NULL || entry->shareLogged)
		return;
	entry->shareLogged = true;
	int32 id = window->ServerWindow() != NULL
		? window->ServerWindow()->ClientToken() : -1;
	log_line("window %" B_PRId32 " zero-copy off: %s", id, reason);
}


/*!	"app_server: window <id> zero-copy on", once per window, when its
	first swapchain is imported (M11 stick, the counterpart of _ShareLog).
	Takes fEntryLock, so it is never called with fShareLock held.
*/
void
Compositor::_ShareLogOn(Window* window)
{
	BAutolock _(fEntryLock);
	Entry* entry = _FindEntry(window);
	if (entry == NULL || entry->shareOnLogged)
		return;
	entry->shareOnLogged = true;
	int32 id = window->ServerWindow() != NULL
		? window->ServerWindow()->ClientToken() : -1;
	log_line("window %" B_PRId32 " zero-copy on", id);
}


/*!	The view's part of the screen and the screen position of its pixel
	(0, 0), from its window. Called with all windows and fShareLock locked.
	A view that is gone, or that is in another window now, has no shape.
*/
void
Compositor::_ShareShape(Share* share)
{
	share->shape.MakeEmpty();
	Window* window = share->window;
	// M11 review: ~ServerWindow clears App() before ~Window ends the share.
	// Read once (third review): it can be cleared between two reads.
	if (window == NULL || share->ended || window->ServerWindow() == NULL)
		return;
	ServerApp* app = window->ServerWindow()->App();
	if (app == NULL)
		return;
	View* view = NULL;
	if (app->ViewTokens().GetToken(share->viewToken,
			B_HANDLER_TOKEN, (void**)&view) != B_OK
		|| view == NULL || view->Window() != window || !view->IsVisible())
		return;
	BRegion content;
	window->GetContentRegion(&content);
	share->shape = view->ScreenAndUserClipping(&content);
	IntRect bounds = view->Bounds();
	IntPoint origin(bounds.left, bounds.top);
	view->LocalToScreenTransform().Apply(&origin);
	share->left = origin.x;
	share->top = origin.y;
	// #5548: the program learns a new size from changedSem
	share->viewWidth = (uint32)max_c(bounds.Width() + 1, 1);
	share->viewHeight = (uint32)max_c(bounds.Height() + 1, 1);
	// Display scaling: the view in pixels. Images of the view's size in
	// pixels are shown 1:1, images of its logical size enlarged.
	const r5_scale_map map = window->R5Map();
	share->scale = map.scale;
	if (map.IsIdentity()) {
		// images of the view's size: at another scale the program is told
		// that the size changed
		if (share->count > 0)
			share->sizeKnown = true;
	} else {
		clipping_rect logical;
		logical.left = origin.x;
		logical.top = origin.y;
		logical.right = origin.x + (int32)share->viewWidth - 1;
		logical.bottom = origin.y + (int32)share->viewHeight - 1;
		clipping_rect real = map.ToReal(logical);
		uint32 realWidth = (uint32)(real.right - real.left + 1);
		uint32 realHeight = (uint32)(real.bottom - real.top + 1);
		map.ToReal(share->shape);
		share->left = real.left;
		share->top = real.top;
		if (!share->sizeKnown && share->count > 0) {
			// a window that resizes just now matches neither: the nearer
			int32 toLogical = abs((int32)share->images[0].width
				- (int32)share->viewWidth);
			int32 toReal = abs((int32)share->images[0].width
				- (int32)realWidth);
			share->logical = toLogical < toReal;
			share->sizeKnown = true;
		}
		if (!share->logical) {
			share->viewWidth = realWidth;
			share->viewHeight = realHeight;
		}
	}
	_ShareSizeSignal(share);
}


/*!	#5548, fix 4: releases the program's changed semaphore once when the
	view's size stops matching the images, so the WSI answers
	VK_SUBOPTIMAL_KHR without locking the window on every present. Again
	only after the size changed once more. fShareLock held.
*/
void
Compositor::_ShareSizeSignal(Share* share)
{
	if (share->changedSem < 0 || share->ended || share->count == 0
		|| share->viewWidth == 0)
		return;
	if (share->viewWidth == share->signalledWidth
		&& share->viewHeight == share->signalledHeight)
		return;
	share->signalledWidth = share->viewWidth;
	share->signalledHeight = share->viewHeight;
	if (share->viewWidth != share->images[0].width
		|| share->viewHeight != share->images[0].height)
		release_sem_etc(share->changedSem, 1, B_DO_NOT_RESCHEDULE);
}


/*!	Frees the imports of a share, with the device they were made on. The
	library's GEM_CLOSE ends each import's id. Called with fShareLock.
*/
void
Compositor::_ShareFree(Share* share)
{
	CompositorVulkan* vk = fVulkan;
	for (uint32 i = 0; i < share->count; i++) {
		Share::Image& image = share->images[i];
		if (vk != NULL && share->generation == fGeneration) {
			if (image.buffer != VK_NULL_HANDLE)
				vk->vkDestroyBuffer(vk->device, image.buffer, NULL);
			if (image.memory != VK_NULL_HANDLE)
				vk->vkFreeMemory(vk->device, image.memory, NULL);
		}
		image.buffer = VK_NULL_HANDLE;
		image.memory = VK_NULL_HANDLE;
	}
	share->count = 0;
}


/*!	M11 review: gives every image app_server holds of this share back to
	the program (current, pending, overtaken), as _ReturnSharedImages does
	for all. Compose thread at the start of a frame, with fShareLock.
	#5548, fix 5: a frame that was not waited for may still read the
	current image; it stays (draining) until that slot's fence, unless
	now (_ReturnSharedImages(): it goes back to the program, which is
	refused its next present, and keeps its slot bits, so the buffer is
	not freed under a frame in flight).
*/
void
Compositor::_ShareGiveBack(Share* share, bool now)
{
	share->giveBack = false;
	for (uint32 n = 0; n < share->count; n++) {
		Share::Image& image = share->images[n];
		if (!_ShareHeld(share, n))
			continue;
		image.retiring = false;
		if (image.slotReads != 0 && !now) {
			image.draining = true;
			continue;
		}
		image.draining = false;
		_ShareGive(share, n);
	}
	share->current = -1;
	share->pending = -1;
	share->queuedCount = 0;
}


/*!	#5548: whether app_server holds this image (current, pending,
	overtaken, or left current while a slot still reads it).
*/
bool
Compositor::_ShareHeld(Share* share, uint32 index)
{
	const Share::Image& image = share->images[index];
	return (int32)index == share->current || (int32)index == share->pending
		|| image.retiring || image.draining || _ShareQueued(share, index);
}


//!	GPU performance round 1, M1: whether this image waits in the FIFO queue.
bool
Compositor::_ShareQueued(Share* share, uint32 index)
{
	for (uint32 i = 0; i < share->queuedCount; i++) {
		if (share->queued[i] == (int32)index)
			return true;
	}
	return false;
}


/*!	#5548: gives one image back to the program: its own semaphore, then
	the share's wake semaphore, in that order, so a program woken by the
	second finds the first released. fShareLock held.
*/
void
Compositor::_ShareGive(Share* share, uint32 index)
{
	release_sem_etc(share->images[index].sem, 1, B_DO_NOT_RESCHEDULE);
	if (share->wakeSem >= 0)
		release_sem_etc(share->wakeSem, 1, B_DO_NOT_RESCHEDULE);
}


/*!	#5548, fix 5: the frame of this compose slot reads these images and is
	not waited for (the async scanout): they stay until its fence. In the
	compose slot; the shares cannot go meanwhile.
*/
void
Compositor::_ShareMarkSlot(const ShareDrawList& shares, uint32 slot)
{
	if (shares.CountItems() == 0)
		return;
	BAutolock _(fShareLock);
	for (int32 i = 0; i < shares.CountItems(); i++) {
		ShareDraw* draw = shares.ItemAt(i);
		draw->share->images[draw->index].slotReads |= (uint8)(1u << slot);
	}
}


/*!	#5548, fix 5: this compose slot's fence never came
	(_KeepComposeSlot()); the slot is used again, but what its frame read
	stays held until the device goes.
*/
void
Compositor::_ShareSlotKept(uint32 slot)
{
	BAutolock _(fShareLock);
	uint8 bit = (uint8)(1u << slot);
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		for (uint32 n = 0; n < share->count; n++) {
			Share::Image& image = share->images[n];
			if ((image.slotReads & bit) != 0)
				image.slotReads = (uint8)((image.slotReads & ~bit) | 4u);
		}
	}
}


/*!	#5548, fix 5: this compose slot's fence has signalled
	(_FreeComposeSlot()). An image that left current while the slot read it
	goes back now; an ended share whose images no slot reads any more is
	freed by the compose thread, which is woken for it.
*/
void
Compositor::_ShareSlotDone(uint32 slot)
{
	BAutolock _(fShareLock);
	uint8 bit = (uint8)(1u << slot);
	bool freeable = false;
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		bool reads = false;
		for (uint32 n = 0; n < share->count; n++) {
			Share::Image& image = share->images[n];
			if ((image.slotReads & bit) != 0) {
				image.slotReads &= (uint8)~bit;
				// ShareEnd cleared draining: those semaphores may be gone
				if (image.slotReads == 0 && image.draining) {
					image.draining = false;
					_ShareGive(share, n);
				}
			}
			if (image.slotReads != 0)
				reads = true;
		}
		if (share->ended && !reads)
			freeable = true;
	}
	if (freeable && fWakeSem >= 0)
		release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
}


/*!	#5548, review of fix 5: a compose slot whose fence has signalled but
	that no one waited for yet (async scanout waits only when the slot is
	used again, two frames on). The shared images it read are done with
	now; without this, app_server held current, draining and pending at
	once, all three images of a swapchain. The rest of the slot (Skia
	signals, buffers, compare copies) stays for _FreeComposeSlot(); a
	second _ShareSlotDone() there finds no bits. In the compose slot
	(fVulkan stays): the compose thread before it swaps images, and the
	retire thread.
*/
void
Compositor::_ShareSlotsPoll()
{
	CompositorVulkan* vk = fVulkan;
	if (vk == NULL)
		return;
	for (uint32 slot = 0; slot < 2; slot++) {
		if (!vk->slotInFlight[slot])
			continue;
		if (vk->vkWaitForFences(vk->device, 1, &vk->fences[slot], VK_TRUE, 0)
				== VK_SUCCESS)
			_ShareSlotDone(slot);
	}
}


//!	Frees the shares that ended. Compose thread, between frames.
void
Compositor::_ShareRetire()
{
	for (int32 i = fShares.CountItems(); i-- > 0;) {
		Share* share = fShares.ItemAt(i);
		if (!share->ended)
			continue;
		if (share->giveBack)
			_ShareGiveBack(share);
		// #5548, fix 5: a frame that was not waited for still reads its
		// buffers; it goes once that slot is done (_ShareSlotDone). Only
		// on the device that made them: _ShareFree() frees memory only
		// there. A device that went without its slots being freed or kept
		// (_ExitVulkan() while the GPU is busy, or with an abandoned Skia
		// before a ladder step) leaves its bits set; its buffers stay with
		// that device, so the share goes now, and a new device's slots 0
		// and 1, which may clear those bits, free nothing of it.
		bool reads = false;
		if (fVulkan != NULL && share->generation == fGeneration) {
			for (uint32 n = 0; n < share->count; n++) {
				if (share->images[n].slotReads != 0)
					reads = true;
			}
		}
		if (reads)
			continue;
		_ShareFree(share);
		fShares.RemoveItemAt(i);
		delete share;
	}
}


/*!	Whether a job is done, by its number from a present mark. FENCE_WAIT
	with timeout 0: the compose never waits for a program. GPU perf round
	1, I1: with _budget (gpu_share_wait_us), a mark that has not passed is
	waited for at most what is left of the frame's budget, which the wait
	uses up; fShareLock is held, so a present of that view waits as long.
*/
bool
Compositor::_ShareWait(uint64 sequence, bigtime_t* _budget)
{
	r5_gpu_fence wait;
	memset(&wait, 0, sizeof(wait));
	wait.size = sizeof(wait);
	wait.version = R5_GPU_SEQUENCE_VERSION;
	wait.sequence = sequence;
	wait.timeout_us = 0;
	if (fFenceFd < 0)
		return false;
	if (ioctl(fFenceFd, R5_GPU_FENCE_WAIT, &wait, sizeof(wait)) == 0)
		return true;
	if (_budget == NULL || *_budget <= 0)
		return false;
	bigtime_t started = system_time();
	wait.timeout_us = (uint64)*_budget;
	bool landed = ioctl(fFenceFd, R5_GPU_FENCE_WAIT, &wait, sizeof(wait))
		== 0;
	bigtime_t waited = system_time() - started;
	*_budget -= waited;
	if (landed)
		fShareWaitLanded++;
	else
		fShareWaitMissed++;
	if (waited > fShareWaitMax)
		fShareWaitMax = waited;
	return landed;
}


/*!	Whether every job on an image is done (r5_mark_wait(), one of
	R5_MARK_*). The waits of one image share the budget of _ShareWait().
	R5_MARK_NONE: no submit was ever marked on this image (a new buffer, or
	a mark set before the file's first submit). It is not shown; the WSI
	marks after the copy into the image, so its mark is never 0.
*/
int
Compositor::_ShareReady(uint32 importId, bigtime_t* _budget,
	uint64* _sequence)
{
	return r5_mark_wait(
		[&](uint64_t* sequence) {
			return fVulkan->markGet(importId, sequence);
		},
		[&](uint64_t sequence) {
			return _ShareWait(sequence, _budget);
		}, _sequence);
}


/*!	Gives back each overtaken image whose present mark the ring has
	passed: until then the copy into it may still run (review, M11 step
	3b). Sets fShareRetiring while one still waits, and _next to the
	lowest mark still waited for (0 for none). The compose thread, or
	(#5548) the retire thread holding the compose slot, which keeps
	fVulkan from going meanwhile; by says who, for the gpu_debug counts
	(kRetireByCompose, kRetireAtOnce, kRetireAfterWait).
*/
void
Compositor::_ShareRetireDone(int32 by, uint64* _next)
{
	if (_next != NULL)
		*_next = 0;
	if (!fShareRetiring)
		return;
	BAutolock _(fShareLock);
	bool waiting = false;
	uint64 next = 0;
	bigtime_t now = system_time();
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		for (uint32 n = 0; n < share->count; n++) {
			Share::Image& image = share->images[n];
			if (!image.retiring)
				continue;
			uint64 sequence = 0;
			int mark = R5_MARK_GONE;
			if (!share->ended && !share->broken && fVulkan != NULL
				&& share->generation == fGeneration)
				mark = _ShareReady(image.importId, NULL, &sequence);
			if (mark == R5_MARK_GONE) {
				// nothing reads it any more; an ended share's program
				// has stopped waiting on it. M11 review: not when
				// app_server ended it (giveBack): that program still waits.
				// Fourth review: so does the program of a share that did
				// not end (broken, a restart, a failed mark read).
				image.retiring = false;
				if (share->giveBack || !share->ended)
					_ShareGive(share, n);
				continue;
			}
			if (mark != R5_MARK_PASSED) {
				waiting = true;
				if (next == 0 || sequence < next)
					next = sequence;
				continue;
			}
			image.retiring = false;
			_ShareGive(share, n);
			// gpu_debug (#5548): who gave it back
			if (by == kRetireAtOnce)
				fShareRetireNow++;
			else if (by == kRetireByCompose)
				fShareRetireCompose++;
			else {
				fShareRetireWaited++;
				if (now - image.retiringSince > fShareRetireMax)
					fShareRetireMax = now - image.retiringSince;
			}
		}
	}
	fShareRetiring = waiting;
	if (_next != NULL)
		*_next = next;
}


/*static*/ status_t
Compositor::_RetireThread(void* data)
{
	static_cast<Compositor*>(data)->_RetireLoop();
	return B_OK;
}


/*!	#5548, fix 3: woken by every SharePresent() that overtook an image.
	Takes the compose slot (it keeps fVulkan; this thread may wait for it,
	a present may not), gives back what is ready, then waits in the kernel
	(FENCE_WAIT, the ring's interrupt) for the lowest mark still waited
	for and gives the image back as soon as it passed, not at the compose
	thread's next refresh. Then it looks again: another image may still
	wait, and with jobs on two rings the same mark can name the other one.
	Each wait has the full kShareRetireSlice, because one that times out
	makes the kernel dump the GPU's state. The first wait that times out or
	fails (a lost context, a reset) ends the round and leaves the rest to
	the compose thread's look once per refresh. The number of waits needs
	no limit: each one that succeeds means that a job ended.
*/
void
Compositor::_RetireLoop()
{
	while (!fQuit) {
		if (acquire_sem(fRetireSem) != B_OK)
			return;
		int32 by = kRetireAtOnce;
		while (!fQuit && fShareRetiring) {
			uint64 next = 0;
			{
				BAutolock slot(fComposeSlot);
				_ShareSlotsPoll();
				_ShareRetireDone(by, &next);
			}
			if (next == 0 || fFenceFd < 0)
				break;
			r5_gpu_fence wait;
			memset(&wait, 0, sizeof(wait));
			wait.size = sizeof(wait);
			wait.version = R5_GPU_SEQUENCE_VERSION;
			wait.sequence = next;
			wait.timeout_us = kShareRetireSlice;
			if (ioctl(fFenceFd, R5_GPU_FENCE_WAIT, &wait, sizeof(wait)) != 0)
				break;
			by = kRetireAfterWait;
		}
	}
}


/*!	The start of a frame: frees what ended, shows each pending image whose
	present mark the ring has passed, gives the image it replaces back to
	the program, and copies what this frame draws. A pending image that is
	not ready yet keeps the previous one; its view goes into retry.
*/
void
Compositor::_ShareFrame(ShareDrawList& draws, BRegion& retry)
{
	// #5548, review of fix 5: a slot that is done gives its images back
	// before the swap below, so the old current goes back now and not one
	// frame later (app_server would hold all three images)
	_ShareSlotsPoll();
	BAutolock _(fShareLock);
	_ShareRetire();
	// GPU perf round 1, I1: what this frame may still wait, all views
	bigtime_t budget = fShareWaitUs;
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		if (share->broken || share->generation != fGeneration)
			continue;
		if (share->pending >= 0) {
			Share::Image& next = share->images[share->pending];
			uint64 sequence = 0;
			// M11 review: mark 0 never passes (the WSI marks after its
			// copy, so it is never 0); retrying it would compose every
			// refresh period for good. Such a share is broken.
			int mark = _ShareReady(next.importId, &budget, &sequence);
			if (mark == R5_MARK_GONE || mark == R5_MARK_NONE) {
				share->broken = true;
				// M11 review: the program still waits on these
				_ShareGiveBack(share);
				continue;
			}
			if (mark == R5_MARK_PASSED) {
				int32 old = share->current;
				share->current = share->pending;
				share->pending = -1;
				// M1: the next queued present waits for the next frame,
				// so a FIFO program sees one image per refresh.
				if (share->queuedCount > 0) {
					share->pending = share->queued[0];
					share->queuedCount--;
					for (uint32 q = 0; q < share->queuedCount; q++)
						share->queued[q] = share->queued[q + 1];
					retry.Include(&share->shape);
				}
				// the last frame that read it is done (its fence); #5548,
				// fix 5: unless that frame was not waited for
				if (old >= 0) {
					if (share->images[old].slotReads != 0)
						share->images[old].draining = true;
					else
						_ShareGive(share, old);
				}
			} else {
				retry.Include(&share->shape);
				fShareNotReady++;
			}
		}
		if (share->current < 0 || share->shape.CountRects() == 0)
			continue;
		Share::Image& image = share->images[share->current];
		// GPU perf round 1, C2: from the pool the frame gives them back to
		ShareDraw* draw = NULL;
		if (!fShareDrawPool.empty()) {
			draw = fShareDrawPool.back();
			fShareDrawPool.pop_back();
		} else
			draw = new(std::nothrow) ShareDraw;
		if (draw == NULL)
			continue;
		draw->share = share;
		draw->index = (uint32)share->current;
		draw->window = share->window;
		draw->buffer = image.buffer;
		draw->width = image.width;
		draw->height = image.height;
		draw->pitch = image.pitch;
		draw->shape = share->shape;
		draw->left = share->left;
		draw->top = share->top;
		draw->premultiplied = share->premultiplied;
		draw->scale = share->logical ? share->scale : 1.0f;
		draw->shownWidth = image.width;
		draw->shownHeight = image.height;
		if (draw->scale != 1.0f) {
			draw->shownWidth = (uint32)floorf(image.width * draw->scale + 0.5f);
			draw->shownHeight
				= (uint32)floorf(image.height * draw->scale + 0.5f);
		}
		if (!draws.AddItem(draw))
			delete draw;
	}
}


void
Compositor::ShareDeclined(Window* window)
{
	_ShareLog(window, "lavapipe");
}


/*!	Imports a Vulkan view's swapchain images. app_server believes the
	kernel: each image's real size (BO_IMPORT, through the library) must
	hold its pitch times its height, and its semaphore must belong to the
	connection's team. Any refusal refuses the whole swapchain, and the
	program keeps the copy path.
*/
status_t
Compositor::ShareImages(Window* window, int32 viewToken, team_id team,
	uint32 count, const compositor_share_image* images, int32* _shareId)
{
	if (!fActive)
		return B_NOT_ALLOWED;
	if (fOnLavapipe) {
		_ShareLog(window, "lavapipe");
		return B_NOT_ALLOWED;
	}
	if (atomic_get(&fZeroCopyOff) != 0) {
		_ShareLog(window, "setting");
		return B_NOT_ALLOWED;
	}
	CompositorVulkan* vk = fVulkan;
	if (vk == NULL || !vk->canImport || fFenceFd < 0) {
		_ShareLog(window, "no import");
		return B_NOT_ALLOWED;
	}
	if (count == 0 || count > kMaxShareImages)
		return B_BAD_VALUE;

	uint32 ofTeam = 0;
	{
		BAutolock _(fShareLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			if (fShares.ItemAt(i)->team == team)
				ofTeam += fShares.ItemAt(i)->count;
		}
	}
	if (ofTeam + count > kMaxTeamShareImages) {
		_ShareLog(window, "limit");
		return B_NO_MEMORY;
	}

	for (uint32 i = 0; i < count; i++) {
		sem_info info;
		if (get_sem_info(images[i].sem, &info) != B_OK
			|| !r5_share_sem_ok(info.team, team)) {
			_ShareLog(window, "sem");
			return B_NOT_ALLOWED;
		}
		if (images[i].format != (uint32)B_RGBA32
			&& images[i].format != (uint32)B_RGB32) {
			_ShareLog(window, "format");
			return B_BAD_VALUE;
		}
		if (images[i].pitch % 4 != 0
			|| !r5_share_size_ok(images[i].width, images[i].height,
				images[i].pitch, R5_SHARE_MAX_IMAGE_BYTES)) {
			_ShareLog(window, "size");
			return B_BAD_VALUE;
		}
	}

	Share* share = new(std::nothrow) Share;
	if (share == NULL)
		return B_NO_MEMORY;
	share->window = window;
	share->viewToken = viewToken;
	share->team = team;
	share->count = 0;
	share->generation = fGeneration;
	share->current = -1;
	share->pending = -1;
	share->fifo = false;
	share->premultiplied = false;
	share->queuedCount = 0;
	share->ended = false;
	share->broken = false;
	share->giveBack = false;
	share->wakeSem = -1;
	share->changedSem = -1;
	share->viewWidth = 0;
	share->viewHeight = 0;
	share->signalledWidth = 0;
	share->signalledHeight = 0;
	share->sizeKnown = false;
	share->logical = false;
	share->scale = 1.0f;
	share->left = 0;
	share->top = 0;

	const char* reason = NULL;
	for (uint32 i = 0; i < count && reason == NULL; i++) {
		const compositor_share_image& in = images[i];
		Share::Image& image = share->images[i];
		memset(&image, 0, sizeof(image));
		share->count = i + 1;
		image.sem = in.sem;
		image.width = in.width;
		image.height = in.height;
		image.pitch = in.pitch;

		VkExternalMemoryBufferCreateInfo external = {};
		external.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO;
		external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		VkBufferCreateInfo bufferInfo = {};
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.pNext = &external;
		bufferInfo.size = (uint64)in.pitch * in.height;
		bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		if (vk->vkCreateBuffer(vk->device, &bufferInfo, NULL, &image.buffer)
				!= VK_SUCCESS) {
			image.buffer = VK_NULL_HANDLE;
			reason = "import";
			break;
		}
		VkMemoryRequirements requirements;
		vk->vkGetBufferMemoryRequirements(vk->device, image.buffer,
			&requirements);

		int fd = -1;
		if (vk->tokenToFd(-1, in.token, team, &fd, &image.importId) != 0) {
			reason = "import";
			break;
		}
		// RADV takes the fd on success; on a failure it stays ours.
		VkImportMemoryFdInfoKHR import = {};
		import.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR;
		import.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		import.fd = fd;
		VkMemoryAllocateInfo allocateInfo = {};
		allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocateInfo.pNext = &import;
		allocateInfo.allocationSize = requirements.size;
		allocateInfo.memoryTypeIndex = vk->memoryType;
		if ((requirements.memoryTypeBits & (1u << vk->memoryType)) == 0
			|| vk->vkAllocateMemory(vk->device, &allocateInfo, NULL,
				&image.memory) != VK_SUCCESS) {
			image.memory = VK_NULL_HANDLE;
			close(fd);
			reason = "import";
			break;
		}
		// The kernel's size, not the program's: pitch times height, and
		// the buffer RADV binds, must fit in it.
		uint64 bytes = 0;
		if (vk->importSize(image.importId, &bytes) != 0
			|| !r5_share_size_ok(in.width, in.height, in.pitch, bytes)
			|| requirements.size > bytes) {
			reason = "size";
			break;
		}
		if (vk->vkBindBufferMemory(vk->device, image.buffer, image.memory, 0)
				!= VK_SUCCESS) {
			reason = "import";
			break;
		}
	}

	if (reason != NULL) {
		// Not in the list yet, so no lock: and _ShareLog takes fEntryLock,
		// which comes before fShareLock (RemoveWindow).
		_ShareFree(share);
		delete share;
		_ShareLog(window, reason);
		return B_NOT_ALLOWED;
	}
	{
		BAutolock _(fShareLock);
		// A view has one swapchain: an older one of the same view ends.
		// Fourth review: the compose thread is woken to free it, as for
		// ShareEnd, or it waits for the next damage.
		bool endedOld = false;
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			Share* old = fShares.ItemAt(i);
			if (old->team == team && old->viewToken == viewToken
				&& !old->ended) {
				old->ended = true;
				old->giveBack = true;
				endedOld = true;
			}
		}
		if (endedOld)
			release_sem(fWakeSem);
		share->id = ++fShareCounter;
		if (!fShares.AddItem(share)) {
			_ShareFree(share);
			delete share;
			return B_NO_MEMORY;
		}
		_ShareShape(share);
		*_shareId = share->id;
	}
	// After fShareLock: _ShareLogOn takes fEntryLock, which comes first.
	_ShareLogOn(window);
	return B_OK;
}


//!	The share with this id of this team's view, or NULL. fShareLock held.
Compositor::Share*
Compositor::_ShareFind(team_id team, int32 viewToken, int32 shareId)
{
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* scan = fShares.ItemAt(i);
		if (scan->id == shareId && scan->team == team
			&& scan->viewToken == viewToken)
			return scan;
	}
	return NULL;
}


/*!	What a present of this image would get now. fShareLock held.
	B_BAD_VALUE: not the view's swapchain any more (a newer one replaced
	it); the program's new swapchain still shares. B_NOT_ALLOWED: this view
	takes no shared images now (a lost import, a reset, the CPU mode); the
	program takes the copy path.
*/
status_t
Compositor::_ShareCheck(Share* share, uint32 index)
{
	if (share == NULL || share->ended || index >= share->count)
		return B_BAD_VALUE;
	if (share->broken || !fActive)
		return B_NOT_ALLOWED;
	return B_OK;
}


//!	The refused semaphore must belong to the connection's team.
static bool
share_refused_sem_ok(sem_id refused, team_id team)
{
	sem_info info;
	return refused >= 0 && get_sem_info(refused, &info) == B_OK
		&& r5_share_sem_ok(info.team, team);
}


/*!	AS_R5_SHARE_ASYNC: the program asks to present this share without a
	reply. B_OK when the share takes presents now and the refused semaphore
	is the program's own; otherwise it keeps AS_R5_SHARE_PRESENT.
*/
status_t
Compositor::ShareAsync(team_id team, int32 viewToken, int32 shareId,
	sem_id refused)
{
	if (!share_refused_sem_ok(refused, team))
		return B_NOT_ALLOWED;
	BAutolock _(fShareLock);
	return _ShareCheck(_ShareFind(team, viewToken, shareId), 0);
}


/*!	GPU performance round 1, M1: AS_R5_SHARE_FIFO. From now on a present
	while an image is pending is queued (SharePresent) and shown one per
	frame (_ShareFrame), so a FIFO swapchain needs no retrace wait in the
	program. Set once; it cannot be turned off.
*/
status_t
Compositor::ShareFifo(team_id team, int32 viewToken, int32 shareId)
{
	BAutolock _(fShareLock);
	Share* share = _ShareFind(team, viewToken, shareId);
	status_t status = _ShareCheck(share, 0);
	if (status != B_OK)
		return status;
	share->fifo = true;
	return B_OK;
}


/*!	#5613: AS_R5_SHARE_ALPHA. The images of this share are premultiplied
	(VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR): from now on the compose
	draws them over the window's own pixels and glass below (kEffectOver)
	instead of copying them. Set once, before the first present; it cannot
	be turned off. A share without it stays opaque, as before.
*/
status_t
Compositor::ShareAlpha(team_id team, int32 viewToken, int32 shareId)
{
	BAutolock _(fShareLock);
	Share* share = _ShareFind(team, viewToken, shareId);
	status_t status = _ShareCheck(share, 0);
	if (status != B_OK)
		return status;
	share->premultiplied = true;
	return B_OK;
}


//!	AS_R5_SHARE_STATUS: what a present would get now.
status_t
Compositor::ShareStatus(team_id team, int32 viewToken, int32 shareId)
{
	BAutolock _(fShareLock);
	return _ShareCheck(_ShareFind(team, viewToken, shareId), 0);
}


/*!	AS_R5_SHARE_PRESENT_ASYNC was refused: app_server never took the
	image, so its free semaphore goes back to the program, which would
	otherwise wait for it. _ShareGiveBack() releases only what app_server
	holds (current, pending, retiring), so this is never a second release.
	Not for a share the program ended itself (ShareEnd): its semaphores may
	be gone. A share that is already freed is not found; the program learns
	of the refusal from its refused semaphore and stops waiting.
*/
void
Compositor::ShareRefused(team_id team, int32 viewToken, int32 shareId,
	uint32 index, sem_id refused)
{
	{
		BAutolock _(fShareLock);
		Share* share = _ShareFind(team, viewToken, shareId);
		if (share != NULL && index < share->count
			&& !(share->ended && !share->giveBack)
			&& (int32)index != share->current
			&& (int32)index != share->pending
			&& !share->images[index].retiring
			&& !share->images[index].draining
			&& !_ShareQueued(share, index))
			_ShareGive(share, index);
	}
	// After the image: the program looks once it sees this one.
	if (share_refused_sem_ok(refused, team))
		release_sem_etc(refused, 1, B_DO_NOT_RESCHEDULE);
}


/*!	#5548, AS_R5_SHARE_WAKE: from now on the share's wake semaphore is
	released after every image semaphore (_ShareGive()), and its changed
	semaphore when the view's size stops matching the images (-1: none,
	as Zink sends). Each must be the team's, as the image semaphores are
	(ShareImages). Set once.
*/
status_t
Compositor::ShareWake(team_id team, int32 viewToken, int32 shareId,
	sem_id wake, sem_id changed)
{
	if (!share_refused_sem_ok(wake, team)
		|| (changed >= 0 && !share_refused_sem_ok(changed, team)))
		return B_NOT_ALLOWED;
	BAutolock _(fShareLock);
	Share* share = _ShareFind(team, viewToken, shareId);
	status_t status = _ShareCheck(share, 0);
	if (status != B_OK)
		return status;
	if (share->wakeSem >= 0)
		return B_NOT_ALLOWED;
	share->wakeSem = wake;
	share->changedSem = changed;
	// a size that already differs
	_ShareSizeSignal(share);
	return B_OK;
}


/*!	A present: the image becomes pending. The compose shows it once its
	mark has passed. An image that was pending is overtaken and never
	shown, but the copy into it may still run: it goes back once its mark
	has passed (_ShareRetireDone). #5548: the retire thread looks at once,
	so without v-sync a program gets it back now and not at the next
	refresh, and if its copy still runs, as soon as the kernel says its
	mark passed. A present never waits for the compose slot (a frame).
*/
status_t
Compositor::SharePresent(team_id team, int32 viewToken, int32 shareId,
	uint32 index)
{
	BRegion damage;
	bool overtook = false;
	{
		BAutolock _(fShareLock);
		Share* share = _ShareFind(team, viewToken, shareId);
		status_t status = _ShareCheck(share, index);
		if (status != B_OK)
			return status;
		bool shown = (int32)index == share->current
			|| (int32)index == share->pending;
		// #5633, 28: an image that waits in the queue or was not given back
		// yet is not the program's to present. It became pending as well,
		// and went back twice.
		if (!shown && _ShareHeld(share, index))
			return B_BAD_VALUE;
		if (share->fifo && share->pending >= 0 && !shown
			&& share->queuedCount < share->count) {
			// M1: FIFO, nothing is overtaken
			share->queued[share->queuedCount++] = (int32)index;
		} else if (!shown) {
			if (share->pending >= 0) {
				Share::Image& old = share->images[share->pending];
				old.retiring = true;
				old.retiringSince = system_time();
				fShareRetiring = true;
				overtook = true;
			}
			share->pending = index;
		}
		damage = share->shape;
	}
	Damage(damage);
	// #5548 review: no try-lock of the compose slot here (a BLocker that
	// is busy keeps the benaphore count raised); the retire thread takes
	// it. Without that thread, the compose thread looks once per refresh.
	if (overtook && fShareRetiring) {
		if (fRetireThread >= 0)
			release_sem(fRetireSem);
		else
			release_sem(fWakeSem);
	}
	return B_OK;
}


/*!	M11 fourth review: the window's ServerWindow is going, and its app may
	go before ~Window ends the shares (RemoveWindow). Until then
	ClippingChanged would look the views up in the app's token space. The
	shares end here; RemoveWindow finds none left.
*/
void
Compositor::ShareWindowGone(Window* window)
{
	bool ended = false;
	{
		BAutolock shareLock(fShareLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			Share* share = fShares.ItemAt(i);
			if (share->window != window)
				continue;
			if (!share->ended)
				share->giveBack = true;
			share->ended = true;
			share->window = NULL;
			ended = true;
		}
	}
	if (ended)
		release_sem(fWakeSem);
}


/*!	M11 fourth review: a view of this window was hidden, shown, moved,
	resized, scrolled or removed. That changes no window's clipping, so
	ClippingChanged does not run; the shared views of the window get their
	place again here, or the last image stays where the view was. From the
	window's ServerWindow thread, with the window read-locked.
*/
void
Compositor::ShareViewsChanged(Window* window)
{
	BRegion damage;
	{
		BAutolock shareLock(fShareLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			Share* share = fShares.ItemAt(i);
			if (share->window != window || share->ended)
				continue;
			BRegion before = share->shape;
			int32 left = share->left;
			int32 top = share->top;
			_ShareShape(share);
			if (before == share->shape && left == share->left
				&& top == share->top)
				continue;
			damage.Include(&before);
			damage.Include(&share->shape);
		}
	}
	if (damage.CountRects() > 0)
		Damage(damage);
}


/*!	The program's swapchain is gone. From the reply on, no semaphore of it
	is released; the imports are freed at the start of the next frame.
*/
void
Compositor::ShareEnd(team_id team, int32 viewToken, int32 shareId)
{
	BRegion damage;
	{
		BAutolock _(fShareLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			Share* share = fShares.ItemAt(i);
			if (share->id == shareId && share->team == team
				&& share->viewToken == viewToken) {
				share->ended = true;
				// its semaphores may be gone: release none of them
				share->giveBack = false;
				// #5548: not those a slot still reads either; their
				// buffers stay until that slot is done (_ShareRetire)
				for (uint32 n = 0; n < share->count; n++)
					share->images[n].draining = false;
				damage = share->shape;
			}
		}
	}
	Damage(damage);
	// M11 review: a hidden view has no damage; the frame frees the imports
	release_sem(fWakeSem);
}

