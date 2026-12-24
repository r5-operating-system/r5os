/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The HWInterface of one window in the GPU mode. Like BitmapHWInterface,
 * but its drawing buffer is the window buffer, and an invalidate reports
 * damage to the compositor instead of copying to the screen. A window that
 * draws on the CPU is double buffered (7 Dec 2026): it draws into a back
 * buffer, and an invalidate first copies that part into the window buffer.
 */
#ifndef WINDOW_HW_INTERFACE_H
#define WINDOW_HW_INTERFACE_H


#include <Locker.h>
#include <Referenceable.h>

#include <Region.h>

#include "HWInterface.h"
#include "R5Scale.h"
#include "WindowBuffer.h"


class Compositor;


class WindowHWInterface : public HWInterface {
public:
								WindowHWInterface(Compositor* compositor);
	virtual						~WindowHWInterface();

	virtual	status_t			Shutdown();

	virtual	status_t			SetMode(const display_mode& mode);
	virtual	void				GetMode(display_mode* mode);
	virtual status_t			GetDeviceInfo(accelerant_device_info* info);
	virtual status_t			GetModeList(display_mode** _modeList,
									uint32* _count);
	virtual status_t			GetPixelClockLimits(display_mode* mode,
									uint32* _low, uint32* _high);
	virtual status_t			GetTimingConstraints(display_timing_constraints*
									constraints);
	virtual status_t			ProposeMode(display_mode* candidate,
									const display_mode* low,
									const display_mode* high);
	virtual sem_id				RetraceSemaphore();
	virtual status_t			WaitForRetrace(
									bigtime_t timeout = B_INFINITE_TIMEOUT);
	virtual status_t			SetDPMSMode(uint32 state);
	virtual uint32				DPMSMode();
	virtual uint32				DPMSCapabilities();
	virtual status_t			SetBrightness(float);
	virtual status_t			GetBrightness(float*);

	virtual	RenderingBuffer*	FrontBuffer() const;
	virtual	RenderingBuffer*	BackBuffer() const;
	virtual	bool				IsDoubleBuffered() const;

	virtual	status_t			InvalidateRegion(const BRegion& region);
	virtual	status_t			Invalidate(const BRect& frame);
	virtual	status_t			CopyBackToFront(const BRect& frame);

	// Desktop thread, with all windows locked.
	// Everything in this interface is in the pixels of the screen. map is
	// how the window's drawing gets there (R5Scale.h), the identity on a
	// screen without scaling.
			void				SetBuffer(WindowBuffer* buffer, int32 left,
									int32 top, const r5_scale_map& map);
			const r5_scale_map&	Map() const { return fMap; }
			WindowBuffer*		Buffer() const { return fBuffer.Get(); }
	// 7 Dec 2026 (Skia CPU): the memory a CPU window draws into (the back
	// buffer, else the buffer itself), with the buffer's layout; NULL for a
	// window that Skia draws on the GPU. Under the parallel access lock.
			WindowBackBuffer*	Back() const { return fBack.Get(); }
			void*				DrawingBits() const;
			int32				Left() const { return fLeft; }
			int32				Top() const { return fTop; }

	// M11 step 4: what this window changed since the last compose, for
	// the glass of the windows above it. Under the compositor's damage
	// lock.
			BRegion&			ContentDamage() { return fContentDamage; }

private:
			void				_ShowBack(const BRegion& region);

			Compositor*			fCompositor;
			BReference<WindowBuffer> fBuffer;
			int32				fLeft;
			int32				fTop;
			r5_scale_map		fMap;
			WindowBufferView	fView;
			BReference<WindowBackBuffer> fBack;
			WindowBufferView	fBackView;
			// 7 Dec 2026: held while _ShowBack() writes the buffer, and while
			// SetBuffer() swaps fBuffer, fBack, fLeft and fTop. An update's end
			// (Window::EndUpdate()) holds only its window, not the parallel
			// access lock, so it could copy into a buffer SetBuffer() frees.
			BLocker				fShowLock;
			BRegion				fContentDamage;
};


#endif	// WINDOW_HW_INTERFACE_H
