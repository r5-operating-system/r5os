/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * GPU performance round 1, A2 and A3 (docs/GPU-ARCHITECTURE.md, "Scanout
 * buffers and page flip").
 *
 * A2, gpu_page_flip: the compositor copied each frame into the buffer the
 * display was reading, so a frame could show half old, half new. With the
 * switch on, one screen and a hardware cursor, it gets a second buffer in
 * VRAM (R5_GPU_SCANOUT_BO, R5_GPU_SCANOUT_NEW), writes the buffer that is not shown
 * and shows it at the next vertical blank (the accelerant's R5_DISPLAY_FLIP,
 * Display Core's flip as Linux's amdgpu_dm_commit_planes() does it). The
 * next frame first waits until the display reads the new buffer
 * (R5_DISPLAY_FLIP_PENDING), then writes the other one with its own damage
 * and the frame before's (that buffer is two frames old).
 *
 * A3, gpu_multi_scanout: with more than one screen the Vulkan copy went off
 * and the CPU copied the desktop to every screen. With the switch on, the
 * desktop back buffer is a GPU buffer, every further screen shows a GPU
 * buffer of its own (R5OutputHWInterface), and the copy writes each
 * screen's part of the damage into its buffer.
 */


#include "Compositor.h"
#include "CompositorScanout.h"

#include <new>
#include <string.h>

#include "AccelerantHWInterface.h"
#include "R5OutputHWInterface.h"


compositor_scan_extra*
Compositor::_ScanExtra()
{
	if (fScanExtra == NULL) {
		fScanExtra = new(std::nothrow) compositor_scan_extra;
		if (fScanExtra == NULL)
			return NULL;
		compositor_flip& flip = fScanExtra->flip;
		flip.active = false;
		flip.failedGeneration = 0;
		memset(&flip.scan, 0, sizeof(flip.scan));
		flip.scan.area = -1;
		flip.buffer = VK_NULL_HANDLE;
		flip.memory = VK_NULL_HANDLE;
		flip.width = flip.height = flip.pitch = 0;
		flip.shown = 0;
		flip.queued = -1;
		flip.pending = false;
		flip.stopping = false;
		flip.stopWhy = NULL;
		flip.cpuOff = 0;
		memset(&flip.parked, 0, sizeof(flip.parked));
		flip.parked.area = -1;
		flip.ownFailed = false;
		flip.flip = NULL;
		flip.flipPending = NULL;
		flip.flips = flip.waits = flip.late = 0;
		flip.waitMax = 0;
		flip.reportStart = 0;
		fScanExtra->multiActive = false;
		fScanExtra->multiGeneration = 0;
		fScanExtra->multiFailedGeneration = 0;
		fScanExtra->mainLeft = fScanExtra->mainTop = 0;
		fScanExtra->mainWidth = fScanExtra->mainHeight = 0;
		fScanExtra->screenCount = 0;
		for (int32 i = 0; i < HWInterface::kR5MaxOutputs; i++) {
			fScanExtra->screens[i].buffer = VK_NULL_HANDLE;
			fScanExtra->screens[i].memory = VK_NULL_HANDLE;
		}
		fScanExtra->multiLogged = false;
	}
	return fScanExtra;
}


bool
Compositor::_FlipActive() const
{
	return fScanExtra != NULL && fScanExtra->flip.active;
}


//	#pragma mark - A2: page flip


/*!	Asks the display to show the boot frame buffer. False, logged and kept
	in ownFailed, when the accelerant refuses: the display may still read
	buffer 1.
*/
static bool
flip_back(compositor_flip& flip)
{
	status_t status = flip.flip != NULL
		? flip.flip(R5_DISPLAY_MAIN_SCREEN, R5_DISPLAY_FLIP_OWN, flip.width,
			flip.height, flip.pitch)
		: B_NO_INIT;
	if (status != B_OK) {
		if (!flip.ownFailed) {
			log_line("page flip: the flip back to the first buffer failed:"
				" %s", strerror(status));
		}
		flip.ownFailed = true;
		return false;
	}
	flip.ownFailed = false;
	flip.pending = true;
	return true;
}


//!	Waits at most wait until no flip is pending. True when none is.
static bool
flip_landed(compositor_flip& flip, bigtime_t wait)
{
	if (flip.flipPending == NULL)
		return false;
	bigtime_t started = system_time();
	int32 pending = flip.flipPending(R5_DISPLAY_MAIN_SCREEN);
	while (pending > 0 && system_time() - started < wait) {
		snooze(250);
		pending = flip.flipPending(R5_DISPLAY_MAIN_SCREEN);
	}
	return pending == 0;
}


/*!	Shows the boot frame buffer again and waits until the display reads it,
	at most 100 ms. True when it does. *damaged: buffer 0 missed frames.
*/
static bool
flip_show_own(compositor_flip& flip, bool* damaged)
{
	*damaged = false;
	if (flip.shown != 0 || flip.ownFailed) {
		*damaged = flip.shown != 0;
		flip.shown = 0;
		if (!flip_back(flip))
			return false;
	}
	if (!flip.pending)
		return true;
	flip.pending = false;
	return flip_landed(flip, 100000);
}


/*!	A parked buffer 1 goes once the display reads buffer 0 (a failed flip
	back is asked again), waiting at most wait. True when none is left.
*/
static bool
flip_free_parked(compositor_flip& flip, bigtime_t wait)
{
	if (flip.parked.handle == 0)
		return true;
	if (flip.ownFailed && !flip_back(flip))
		return false;
	if (!flip_landed(flip, wait))
		return false;
	flip.pending = false;
	GPUCopy::FreeScanout(&flip.parked);
	memset(&flip.parked, 0, sizeof(flip.parked));
	flip.parked.area = -1;
	return true;
}


/*!	Frees a parked buffer 1 (see flip_free_parked()); the compositor's end
	and the ends of the flip call it. True when none is left.
*/
bool
Compositor::_FlipFreeParked(bigtime_t wait)
{
	if (fScanExtra == NULL)
		return true;
	return flip_free_parked(fScanExtra->flip, wait);
}


/*!	Buffer 1's own handle goes, or, while the display may still read it
	(landed false), it is parked until it does not.
*/
static void
flip_release_scan(compositor_flip& flip, bool landed)
{
	if (landed)
		GPUCopy::FreeScanout(&flip.scan);
	else {
		flip.parked = flip.scan;
		log_line("page flip: the flip back is late or failed; the second"
			" buffer stays until the screen shows the first again");
	}
	memset(&flip.scan, 0, sizeof(flip.scan));
	flip.scan.area = -1;
}


/*!	After a new scanout was imported (one screen): the second buffer, when
	gpu_page_flip is on. The GPU is idle (the compose slots were drained).
*/
void
Compositor::_FlipStart(CompositorVulkan* vk, RenderingBuffer* back)
{
	compositor_scan_extra* extra = _ScanExtra();
	if (extra != NULL)
		flip_free_parked(extra->flip, 0);
	if (extra == NULL || !GPUCopy::PageFlipWanted() || fOnLavapipe
		|| HDRScreen::Exists(fScreen)
		|| back == NULL || vk == NULL || !vk->scanActive)
		return;
	compositor_flip& flip = extra->flip;
	if (flip.active || flip.failedGeneration == vk->scanGeneration
		|| atomic_get(&flip.cpuOff) != 0)
		return;
	const char* reason = NULL;
	flip.flip = (r5_display_flip_hook)fScreen->R5AccelerantHook(
		R5_DISPLAY_FLIP);
	flip.flipPending = (r5_display_flip_pending_hook)
		fScreen->R5AccelerantHook(R5_DISPLAY_FLIP_PENDING);
	if (flip.flip == NULL || flip.flipPending == NULL)
		reason = "the accelerant cannot flip (Display Core off)";
	else if (flip.parked.handle != 0)
		reason = "the screen still reads the last second buffer";
	else if (!GPUCopy::NewScanout(back->Width(), back->Height(),
			vk->scanPitch, false, &flip.scan))
		reason = "no second scanout buffer (kernel, pitch or VRAM)";
	else {
		uint8 token[16];
		if (!GPUCopy::ExportScanout(flip.scan, token)
			|| !compositor_scan_import(vk, token,
				(uint64)vk->scanPitch * back->Height(), &flip.buffer,
				&flip.memory)) {
			reason = "import of the second buffer";
		}
	}
	if (reason != NULL) {
		if (flip.buffer != VK_NULL_HANDLE)
			vk->vkDestroyBuffer(vk->device, flip.buffer, NULL);
		if (flip.memory != VK_NULL_HANDLE)
			vk->vkFreeMemory(vk->device, flip.memory, NULL);
		flip.buffer = VK_NULL_HANDLE;
		flip.memory = VK_NULL_HANDLE;
		GPUCopy::FreeScanout(&flip.scan);
		flip.failedGeneration = vk->scanGeneration;
		log_line("page flip off: %s", reason);
		return;
	}
	flip.width = back->Width();
	flip.height = back->Height();
	flip.pitch = vk->scanPitch;
	flip.active = true;
	flip.shown = 0;
	flip.queued = -1;
	flip.pending = false;
	flip.stopping = false;
	flip.stopWhy = NULL;
	// Buffer 1 is empty: its first frame writes the whole screen.
	flip.lastDamage.Set(BRect(0, 0, (float)flip.width - 1,
		(float)flip.height - 1));
	flip.reportStart = system_time();
	log_line("page flip on: %" B_PRIu32 "x%" B_PRIu32 " pitch %" B_PRIu32
		", second buffer at vram+0x%" B_PRIx64, flip.width, flip.height,
		flip.pitch, flip.scan.displayOffset);
}


/*!	Waits until the display reads the buffer of the last flip, so the other
	one may be written. At most two refreshes; a flip still pending then
	counts as late and the frame goes on (it may tear, as without the flip).
*/
void
Compositor::_FlipWaitShown(CompositorVulkan* vk)
{
	compositor_flip& flip = fScanExtra->flip;
	if (!flip.pending)
		return;
	bigtime_t started = system_time();
	bigtime_t limit = fPeriod > 0 ? fPeriod * 2 : 34000;
	if (limit < 20000)
		limit = 20000;
	if (limit > 100000)
		limit = 100000;
	int32 pending = flip.flipPending(R5_DISPLAY_MAIN_SCREEN);
	bool waited = false;
	while (pending > 0 && system_time() - started < limit && !fQuit) {
		waited = true;
		snooze(250);
		pending = flip.flipPending(R5_DISPLAY_MAIN_SCREEN);
	}
	bigtime_t took = system_time() - started;
	if (waited) {
		flip.waits++;
		if (took > flip.waitMax)
			flip.waitMax = took;
	}
	if (pending > 0)
		flip.late++;
	flip.pending = false;
	if (pending < 0 && !flip.stopping) {
		flip.stopping = true;
		flip.stopWhy = "the screen gave no flip state";
	}
	if (flip.stopping && flip.shown == 0)
		_FlipFree(vk, flip.stopWhy);
}


/*!	The buffer this frame's copy writes, 0 (the boot frame buffer) or 1;
	adds to copy what that buffer missed. stopWhy (not NULL) ends the page
	flip: buffer 0 is written and shown again, then buffer 1 goes.
*/
int32
Compositor::_FlipTarget(CompositorVulkan* vk, BRegion& copy,
	const char* stopWhy)
{
	if (!_FlipActive())
		return 0;
	compositor_flip& flip = fScanExtra->flip;
	_FlipWaitShown(vk);
	if (!flip.active)
		return 0;
	if (stopWhy == NULL && atomic_get(&flip.cpuOff) != 0)
		stopWhy = "gpu compositor off";
	if (stopWhy != NULL && !flip.stopping) {
		flip.stopping = true;
		flip.stopWhy = stopWhy;
	}
	if (flip.stopping && flip.shown == 0) {
		_FlipFree(vk, flip.stopWhy);
		return 0;
	}
	int32 target = flip.stopping ? 0 : 1 - (int32)flip.shown;
	BRegion missed(flip.lastDamage);
	flip.lastDamage = copy;
	copy.Include(&missed);
	flip.queued = target;
	return target;
}


/*!	The frame that wrote the queued buffer failed: nothing changes on the
	screen, and the next frame writes the hidden buffer whole.
*/
void
Compositor::_FlipDropQueued()
{
	if (!_FlipActive())
		return;
	compositor_flip& flip = fScanExtra->flip;
	flip.queued = -1;
	flip.lastDamage.Set(BRect(0, 0, (float)flip.width - 1,
		(float)flip.height - 1));
}


//!	The buffer to copy into for target (see _FlipTarget).
void*
Compositor::_FlipBuffer(CompositorVulkan* vk, int32 target) const
{
	if (target == 1 && _FlipActive())
		return (void*)fScanExtra->flip.buffer;
	return (void*)vk->scanout;
}


/*!	The fence of the frame that wrote the queued buffer passed: show it from
	the next vertical blank on. In the compose slot.
*/
void
Compositor::_FlipAfterFence()
{
	if (!_FlipActive() || fScanExtra->flip.queued < 0)
		return;
	compositor_flip& flip = fScanExtra->flip;
	int32 target = flip.queued;
	flip.queued = -1;
	if ((uint32)target == flip.shown) {
		// Only after a refusal; nothing to change on screen.
		return;
	}
	if (target != 0 && atomic_get(&flip.cpuOff) != 0) {
		// _TurnOff(): the CPU draws into buffer 0, which stays on screen
		if (!flip.stopping) {
			flip.stopping = true;
			flip.stopWhy = "gpu compositor off";
		}
		return;
	}
	uint64 offset = target == 0 ? R5_DISPLAY_FLIP_OWN
		: flip.scan.displayOffset;
	status_t status = flip.flip(R5_DISPLAY_MAIN_SCREEN, offset, flip.width,
		flip.height, flip.pitch);
	if (status == B_OK && target != 0 && atomic_get(&flip.cpuOff) != 0) {
		// _TurnOff() showed buffer 0 between the check above and this flip;
		// when the flip back fails, buffer 1 stays shown (and the end of
		// the flip asks again)
		if (flip_back(flip))
			target = 0;
	}
	if (status != B_OK) {
		// The buffer that is shown missed this frame: the next frame
		// writes it whole, and the flip ends.
		flip.lastDamage.Set(BRect(0, 0, (float)flip.width - 1,
			(float)flip.height - 1));
		if (!flip.stopping) {
			flip.stopping = true;
			flip.stopWhy = status == B_NOT_ALLOWED
				? "another screen mirrors the main screen"
				: "the accelerant refused the flip";
		}
		Damage(flip.lastDamage);
		return;
	}
	flip.shown = (uint32)target;
	flip.pending = true;
	flip.flips++;

	bigtime_t now = system_time();
	if (fDebug && now - flip.reportStart >= 10000000) {
		log_line("page flip: 10 s flips %" B_PRId64 " waited %" B_PRId64
			" (max %" B_PRId64 " us) late %" B_PRId64, flip.flips, flip.waits,
			(int64)flip.waitMax, flip.late);
		flip.flips = flip.waits = flip.late = 0;
		flip.waitMax = 0;
		flip.reportStart = now;
	}
}


/*!	Ends the page flip: the boot frame buffer is shown again (it may miss
	the last frame's damage, which the caller damages again) and buffer 1
	goes. GPU idle or the frames that use buffer 1 done.
*/
void
Compositor::_FlipFree(CompositorVulkan* vk, const char* why)
{
	if (fScanExtra == NULL)
		return;
	compositor_flip& flip = fScanExtra->flip;
	if (!flip.active)
		return;
	bool damaged = false;
	bool landed = flip_show_own(flip, &damaged);
	// The import goes; the kernel keeps the memory while app_server's own
	// handle (flip.scan, or flip.parked) holds it.
	if (flip.buffer != VK_NULL_HANDLE)
		vk->vkDestroyBuffer(vk->device, flip.buffer, NULL);
	if (flip.memory != VK_NULL_HANDLE)
		vk->vkFreeMemory(vk->device, flip.memory, NULL);
	flip.buffer = VK_NULL_HANDLE;
	flip.memory = VK_NULL_HANDLE;
	flip_release_scan(flip, landed);
	flip.active = false;
	flip.pending = false;
	flip.queued = -1;
	flip.shown = 0;
	flip.stopping = false;
	// Not again for this scanout; a new one (a mode change) tries again.
	flip.failedGeneration = vk->scanGeneration;
	log_line("page flip off: %s", why != NULL ? why : "scanout freed");
	if (damaged && flip.width > 0 && flip.height > 0) {
		Damage(BRegion(BRect(0, 0, (float)flip.width - 1,
			(float)flip.height - 1)));
	}
}


void
Compositor::HDRStarting()
{
	BAutolock composeSlot(fComposeSlot);
	if (fVulkan == NULL || fHidden || !_FlipActive())
		return;
	if (_AnySlotInFlight())
		_DrainComposeSlots();
	_FlipFree(fVulkan, "the screen goes to HDR");
}


void
Compositor::HDRChanged()
{
	{
		BAutolock composeSlot(fComposeSlot);
		CompositorVulkan* vk = fVulkan;
		if (vk != NULL && !fHidden && fScreen != NULL) {
			// a frame from before the change tells the screens nothing
			if (_AnySlotInFlight())
				_DrainComposeSlots();
			if (fScanExtra != NULL && !_FlipActive()
				&& !HDRScreen::Exists(fScreen) && !_MultiScanActive()) {
				fScanExtra->flip.failedGeneration = 0;
				_FlipStart(vk, fScreen->BackBuffer());
			}
		}
	}
	HDRScreen::DamageAll();
}


//	#pragma mark - A3: one scanout buffer per screen


void
Compositor::_MultiScanFree(CompositorVulkan* vk)
{
	if (fScanExtra == NULL)
		return;
	for (int32 i = 0; i < HWInterface::kR5MaxOutputs; i++) {
		compositor_screen_scan& screen = fScanExtra->screens[i];
		if (screen.buffer != VK_NULL_HANDLE)
			vk->vkDestroyBuffer(vk->device, screen.buffer, NULL);
		if (screen.memory != VK_NULL_HANDLE)
			vk->vkFreeMemory(vk->device, screen.memory, NULL);
		screen.buffer = VK_NULL_HANDLE;
		screen.memory = VK_NULL_HANDLE;
	}
	fScanExtra->screenCount = 0;
	fScanExtra->multiActive = false;
}


//!	All imports of A2 and A3 go (from _ScanoutFree()). GPU idle.
void
Compositor::_ScanExtraFree(CompositorVulkan* vk)
{
	if (fScanExtra == NULL || vk == NULL)
		return;
	_FlipFree(vk, NULL);
	_FlipFreeParked(100000);
	_MultiScanFree(vk);
}


/*!	_ExitVulkan() leaves the device in place (the GPU is busy or the device
	was abandoned): its objects cannot be destroyed now and stay with it.
	The display shows the boot frame buffer again, which the CPU draws from
	now on, and the imports are forgotten, so a later device never sees
	them. Buffer 1's own handle goes once the display reads buffer 0.
*/
void
Compositor::_ScanExtraForget(const char* why)
{
	if (fScanExtra == NULL)
		return;
	compositor_flip& flip = fScanExtra->flip;
	if (flip.active) {
		bool damaged = false;
		bool landed = flip_show_own(flip, &damaged);
		flip.buffer = VK_NULL_HANDLE;
		flip.memory = VK_NULL_HANDLE;
		flip_release_scan(flip, landed);
		flip.active = false;
		flip.queued = -1;
		flip.stopping = false;
		log_line("page flip off: %s", why);
		if (damaged && flip.width > 0 && flip.height > 0) {
			Damage(BRegion(BRect(0, 0, (float)flip.width - 1,
				(float)flip.height - 1)));
		}
	}
	_FlipFreeParked(100000);
	for (int32 i = 0; i < HWInterface::kR5MaxOutputs; i++) {
		fScanExtra->screens[i].buffer = VK_NULL_HANDLE;
		fScanExtra->screens[i].memory = VK_NULL_HANDLE;
	}
	fScanExtra->screenCount = 0;
	fScanExtra->multiActive = false;
}


/*!	_TurnOff(): the CPU draws into the boot frame buffer from now on, so the
	display shows it again at once, and no frame that still ends shows
	buffer 1 (_FlipAfterFence() checks cpuOff before and after its flip).
	Any thread, not with the screen's lock held.
	#5633, 29: in the compose slot, which guards the flip's fields; and only
	when a second buffer was shown. After a start that failed the hooks are
	set but the size is 0, and the display was asked for a 0 by 0 flip.
*/
void
Compositor::_FlipCpuOff()
{
	compositor_scan_extra* extra = fScanExtra;
	if (extra == NULL)
		return;
	compositor_flip& flip = extra->flip;
	atomic_set(&flip.cpuOff, 1);
	BAutolock composeSlot(fComposeSlot);
	if (!flip.active && flip.parked.handle == 0)
		return;
	if (flip.flip != NULL && flip.flip(R5_DISPLAY_MAIN_SCREEN,
			R5_DISPLAY_FLIP_OWN, flip.width, flip.height, flip.pitch) != B_OK) {
		// The end of the flip asks again (flip_show_own(), with shown 1)
		log_line("page flip: the flip back for the CPU mode failed");
	}
}


/*!	#5633, 17: the token of the buffer further screen \a index shows, when it
	is still the one of \a generation. A mode change of that screen may have
	freed the buffer since its handle was read; the kernel gives a freed
	handle's number to the next buffer. When it changed, this frame goes
	without the direct scanout; the next one sees the new generation.
*/
static bool
export_output(HWInterface* screen, int32 index, uint32 generation,
	uint8 token[16])
{
	if (!screen->LockParallelAccess())
		return false;
	R5OutputHWInterface* output = index < screen->R5CountOutputs()
		? dynamic_cast<R5OutputHWInterface*>(screen->R5OutputInterface(index))
		: NULL;
	bool ok = output != NULL && output->R5ExportScanout(generation, token);
	screen->UnlockParallelAccess();
	return ok;
}


/*!	_ScanoutPrepare() with more than one screen and gpu_multi_scanout on:
	imports the desktop back buffer, the main screen's scanout and every
	further screen's GPU buffer when one of them is new. True when the way
	changed (the whole desktop is damaged).
*/
bool
Compositor::_MultiScanPrepare(RenderingBuffer* back)
{
	CompositorVulkan* vk = fVulkan;
	compositor_scan_extra* extra = _ScanExtra();
	if (extra == NULL || vk == NULL || back == NULL)
		return false;
	if (!fWantScanout || fOnLavapipe || !vk->canImport) {
		if (!vk->scanActive)
			return false;
		if (_AnySlotInFlight())
			_DrainComposeSlots();
		_ScanoutFree(vk);
		return true;
	}

	// Where the screens are and which buffers they show, read locked.
	struct screen_now {
		GPUCopy::Scanout	scan;
		uint32				generation;
		int32				left;
		int32				top;
		bool				ok;
	} screens[HWInterface::kR5MaxOutputs];
	int32 count = 0;
	int32 mainLeft = 0;
	int32 mainTop = 0;
	uint32 mainWidth = 0;
	uint32 mainHeight = 0;
	uint32 generation = GPUCopy::Generation() * 131u;
	if (fScreen->LockParallelAccess()) {
		count = fScreen->R5CountOutputs();
		fScreen->R5MainOrigin(&mainLeft, &mainTop);
		RenderingBuffer* front = fScreen->FrontBuffer();
		if (front != NULL) {
			mainWidth = front->Width();
			mainHeight = front->Height();
		}
		for (int32 i = 0; i < count; i++) {
			screen_now& now = screens[i];
			memset(&now.scan, 0, sizeof(now.scan));
			now.generation = 0;
			now.ok = false;
			R5OutputHWInterface* output = dynamic_cast<R5OutputHWInterface*>(
				fScreen->R5OutputInterface(i));
			uint32 outputGeneration = 0;
			if (output != NULL && fScreen->R5OutputOrigin(i, &now.left,
					&now.top)) {
				now.ok = output->R5Scanout(&now.scan, &outputGeneration);
				now.generation = outputGeneration;
			}
			generation = generation * 31u + outputGeneration * 7u
				+ (uint32)now.left * 3u + (uint32)now.top;
		}
		fScreen->UnlockParallelAccess();
	}
	generation = generation * 31u + (uint32)count * 17u + (uint32)mainLeft
		* 5u + (uint32)mainTop + mainWidth * 11u + mainHeight;
	if (generation == 0)
		generation = 1;
	if (extra->multiActive && vk->scanActive
		&& extra->multiGeneration == generation)
		return false;
	if (!extra->multiActive && extra->multiFailedGeneration == generation)
		return false;

	bool was = vk->scanActive;
	if (was && _AnySlotInFlight())
		_DrainComposeSlots();
	_ScanoutFree(vk);
	const char* reason = NULL;
	uint8 backToken[16];
	uint8 scanToken[16];
	uint32 scanPitch = 0;
	uint32 copyGeneration = 0;
	if (count <= 0 || count > HWInterface::kR5MaxOutputs || mainWidth == 0)
		reason = "no screens";
	else if (!GPUCopy::ExportDesktopForCompositor(back, mainWidth,
			mainHeight, backToken, scanToken, &scanPitch, &copyGeneration))
		reason = "desktop back buffer not on the gpu";
	else if (!compositor_back_import(vk, backToken,
			(uint64)back->BytesPerRow() * back->Height(), &vk->back,
			&vk->backMemory)
		|| !compositor_scan_import(vk, scanToken,
			(uint64)scanPitch * mainHeight, &vk->scanout,
			&vk->scanoutMemory))
		reason = "import";
	for (int32 i = 0; reason == NULL && i < count; i++) {
		const screen_now& now = screens[i];
		compositor_screen_scan& screen = extra->screens[i];
		uint8 token[16];
		if (!now.ok)
			reason = "a further screen shows no gpu buffer";
		else if (!export_output(fScreen, i, now.generation, token)
			|| !compositor_scan_import(vk, token,
				(uint64)now.scan.bytesPerRow * now.scan.height,
				&screen.buffer, &screen.memory))
			reason = "import of a further screen";
		else {
			screen.pitch = now.scan.bytesPerRow;
			screen.left = now.left;
			screen.top = now.top;
			screen.width = now.scan.width;
			screen.height = now.scan.height;
			extra->screenCount = i + 1;
		}
	}
	if (reason != NULL) {
		_ScanoutFree(vk);
		extra->multiFailedGeneration = generation;
		if (!extra->multiLogged) {
			extra->multiLogged = true;
			log_line("scanout through vulkan on %" B_PRId32 " screens off: %s",
				count + 1, reason);
		}
		return was;
	}
	extra->mainLeft = mainLeft;
	extra->mainTop = mainTop;
	extra->mainWidth = mainWidth;
	extra->mainHeight = mainHeight;
	extra->multiGeneration = generation;
	extra->multiActive = true;
	vk->backPitch = back->BytesPerRow();
	vk->scanPitch = scanPitch;
	vk->scanGeneration = copyGeneration;
	vk->scanActive = true;
	log_line("scanout through vulkan on %" B_PRId32 " screens, desktop %"
		B_PRIu32 "x%" B_PRIu32 " back pitch %" B_PRIu32, count + 1,
		back->Width(), back->Height(), vk->backPitch);
	return true;
}


//!	One screen's part of copy (desktop coordinates) into its buffer.
static void
record_screen(CompositorVulkan* vk, const BRegion& copy, VkBuffer target,
	uint32 targetPitch, int32 left, int32 top, uint32 width, uint32 height,
	std::vector<VkBufferCopy>& regions)
{
	if (target == VK_NULL_HANDLE || width == 0 || height == 0)
		return;
	BRegion part(copy);
	BRegion screen(BRect((float)left, (float)top,
		(float)(left + (int32)width - 1), (float)(top + (int32)height - 1)));
	part.IntersectWith(&screen);
	regions.clear();
	for (int32 i = 0; i < part.CountRects(); i++) {
		clipping_rect r = part.RectAtInt(i);
		uint32 widthBytes = (uint32)(r.right - r.left + 1) * 4;
		for (int32 y = r.top; y <= r.bottom; y++) {
			VkBufferCopy c = {};
			c.srcOffset = (uint64)y * vk->backPitch + (uint64)r.left * 4;
			c.dstOffset = (uint64)(y - top) * targetPitch
				+ (uint64)(r.left - left) * 4;
			c.size = widthBytes;
			regions.push_back(c);
		}
	}
	if (!regions.empty()) {
		vk->vkCmdCopyBuffer(vk->commands, vk->back, target,
			(uint32)regions.size(), regions.data());
	}
}


/*!	A3: the copy of the damage from the desktop back buffer to every
	screen's buffer, in the frame's command buffer.
*/
void
Compositor::_MultiScanRecord(CompositorVulkan* vk, const BRegion& copy)
{
	compositor_scan_extra* extra = fScanExtra;
	std::vector<VkBufferCopy>& regions = vk->scratchPools->bufferCopies;
	record_screen(vk, copy, vk->scanout, vk->scanPitch, extra->mainLeft,
		extra->mainTop, extra->mainWidth, extra->mainHeight, regions);
	for (int32 i = 0; i < extra->screenCount; i++) {
		const compositor_screen_scan& screen = extra->screens[i];
		record_screen(vk, copy, screen.buffer, screen.pitch, screen.left,
			screen.top, screen.width, screen.height, regions);
	}
	regions.clear();
}


bool
Compositor::_MultiScanActive() const
{
	return fScanExtra != NULL && fScanExtra->multiActive;
}
