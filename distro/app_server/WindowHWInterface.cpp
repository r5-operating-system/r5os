/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "WindowHWInterface.h"

#include <string.h>

#include <Autolock.h>

#include "Compositor.h"


WindowHWInterface::WindowHWInterface(Compositor* compositor)
	:
	HWInterface(),
	fCompositor(compositor),
	fLeft(0),
	fTop(0),
	fShowLock("window show")
{
}


WindowHWInterface::~WindowHWInterface()
{
}


status_t
WindowHWInterface::Shutdown()
{
	return B_OK;
}


status_t
WindowHWInterface::SetMode(const display_mode& mode)
{
	return B_UNSUPPORTED;
}


void
WindowHWInterface::GetMode(display_mode* mode)
{
}


status_t
WindowHWInterface::GetDeviceInfo(accelerant_device_info* info)
{
	return B_ERROR;
}


status_t
WindowHWInterface::GetModeList(display_mode** _modeList, uint32* _count)
{
	return B_ERROR;
}


status_t
WindowHWInterface::GetPixelClockLimits(display_mode* mode, uint32* _low,
	uint32* _high)
{
	return B_ERROR;
}


status_t
WindowHWInterface::GetTimingConstraints(
	display_timing_constraints* constraints)
{
	return B_ERROR;
}


status_t
WindowHWInterface::ProposeMode(display_mode* candidate,
	const display_mode* low, const display_mode* high)
{
	return B_ERROR;
}


sem_id
WindowHWInterface::RetraceSemaphore()
{
	return B_ERROR;
}


status_t
WindowHWInterface::WaitForRetrace(bigtime_t timeout)
{
	return B_ERROR;
}


status_t
WindowHWInterface::SetDPMSMode(uint32 state)
{
	return B_ERROR;
}


uint32
WindowHWInterface::DPMSMode()
{
	return 0;
}


uint32
WindowHWInterface::DPMSCapabilities()
{
	return 0;
}


status_t
WindowHWInterface::SetBrightness(float)
{
	return B_UNSUPPORTED;
}


status_t
WindowHWInterface::GetBrightness(float*)
{
	return B_UNSUPPORTED;
}


RenderingBuffer*
WindowHWInterface::FrontBuffer() const
{
	if (!fBuffer.IsSet())
		return NULL;
	return const_cast<WindowBufferView*>(&fView);
}


RenderingBuffer*
WindowHWInterface::BackBuffer() const
{
	if (!fBack.IsSet())
		return NULL;
	return const_cast<WindowBufferView*>(&fBackView);
}


bool
WindowHWInterface::IsDoubleBuffered() const
{
	return fBack.IsSet();
}


void*
WindowHWInterface::DrawingBits() const
{
	if (fBack.IsSet())
		return fBack->Bits();
	return fBuffer.IsSet() ? fBuffer->Bits() : NULL;
}


/*!	7 Dec 2026 (Skia CPU): HWInterface::_CopyBackToFront() for a window: the
	part of the region on the buffer, row by row from the back buffer into
	the buffer the compositor reads. A compose that reads the buffer
	meanwhile sees each row before or after, never a half-drawn update.
	fShowLock keeps SetBuffer() from swapping or freeing either buffer while
	this copies: an update's end (Window::EndUpdate()) comes here holding
	its window but not the parallel access lock, while the compositor may
	take the buffer away (a window that closes, an eviction).
*/
void
WindowHWInterface::_ShowBack(const BRegion& region)
{
	BAutolock _(fShowLock);
	WindowBuffer* buffer = fBuffer.Get();
	if (buffer == NULL || buffer->Bits() == NULL)
		return;
	if (fBack.IsSet() && fBack->Width() == buffer->Width()
		&& fBack->Height() == buffer->Height()) {
		const uint8* from = (const uint8*)fBack->Bits();
		uint8* to = (uint8*)buffer->Bits();
		uint32 bytesPerRow = buffer->BytesPerRow();
		int32 right = fLeft + (int32)buffer->Width() - 1;
		int32 bottom = fTop + (int32)buffer->Height() - 1;
		for (int32 i = 0; i < region.CountRects(); i++) {
			clipping_rect r = region.RectAtInt(i);
			int32 left = max_c(r.left, fLeft);
			int32 top = max_c(r.top, fTop);
			int32 rectRight = min_c(r.right, right);
			int32 rectBottom = min_c(r.bottom, bottom);
			if (left > rectRight || top > rectBottom)
				continue;
			size_t offset = (size_t)(top - fTop) * bytesPerRow
				+ (size_t)(left - fLeft) * 4;
			size_t length = (size_t)(rectRight - left + 1) * 4;
			for (int32 y = top; y <= rectBottom; y++) {
				memcpy(to + offset, from + offset, length);
				offset += bytesPerRow;
			}
		}
	}
	buffer->MarkShown();
}


status_t
WindowHWInterface::InvalidateRegion(const BRegion& region)
{
	_ShowBack(region);
	fCompositor->Damage(region, this);
	return B_OK;
}


status_t
WindowHWInterface::Invalidate(const BRect& frame)
{
	BRegion region(frame);
	_ShowBack(region);
	fCompositor->Damage(region, this);
	return B_OK;
}


status_t
WindowHWInterface::CopyBackToFront(const BRect& frame)
{
	// no cursor and no overlays in a window's buffer
	_ShowBack(BRegion(frame));
	return B_OK;
}


void
WindowHWInterface::SetBuffer(WindowBuffer* buffer, int32 left, int32 top,
	const r5_scale_map& map)
{
	// 7 Dec 2026 (Skia CPU): the back buffer that Painter or a raster
	// surface may still point into lives until they were moved to the new
	// one (_NotifyFrameBufferChanged() below)
	BReference<WindowBackBuffer> previous;
	if (WriteLock()) {
		WindowBuffer* oldBuffer = fBuffer.Get();
		int32 oldLeft = fLeft;
		int32 oldTop = fTop;
		// 7 Dec 2026 (Skia CPU): a window that draws on the CPU gets a back
		// buffer of the same size (a move keeps its own). It starts as the
		// new buffer, which has what the compositor kept of the old one,
		// and takes the old back buffer's newer pixels where both overlap
		// on screen (Compositor::ClippingChanged(): an update that has not
		// ended was not copied yet). Without memory for it the window draws
		// into the buffer as before, also when the back buffer would pass
		// the window memory budget (it counts there, as the buffer does).
		// A window that loses its buffer (hidden, evicted, a reset) loses
		// its back buffer too, so an eviction frees both. Nothing writes
		// into it after that: a window without a buffer has no drawable
		// region (Window::_ClipToBuffer()), which already protects the
		// freed buffer from Painter, which is not told about a NULL buffer;
		// a raster surface holds its own reference until
		// SkiaDrawingEngine::ReleaseBuffer(), which the eviction calls.
		BReference<WindowBackBuffer> back;
		if (buffer != NULL && buffer->Bits() != NULL) {
			if (buffer == oldBuffer)
				back = fBack;
			else {
				back.SetTo(WindowBackBuffer::Create(fCompositor,
					buffer->Width(), buffer->Height()), true);
			}
			if (back.IsSet() && buffer != oldBuffer) {
				WindowBackBuffer* oldBack = fBack.Get();
				int32 overlapLeft = max_c(left, oldLeft);
				int32 overlapTop = max_c(top, oldTop);
				int32 overlapRight = oldBack == NULL ? overlapLeft - 1
					: min_c(left + (int32)buffer->Width(),
						oldLeft + (int32)oldBack->Width()) - 1;
				int32 overlapBottom = oldBack == NULL ? overlapTop - 1
					: min_c(top + (int32)buffer->Height(),
						oldTop + (int32)oldBack->Height()) - 1;
				// 14 Dec 2026 (performance audit P20): each pixel is copied
				// once, from the new buffer or, where both overlap, from the
				// old back buffer; before, the whole new buffer was copied
				// and the overlap a second time over it
				bool overlaps = overlapLeft <= overlapRight
					&& overlapTop <= overlapBottom;
				int32 width = (int32)buffer->Width();
				for (int32 y = 0; y < (int32)buffer->Height(); y++) {
					uint8* to = (uint8*)back->Bits()
						+ (size_t)y * back->BytesPerRow();
					const uint8* from = (const uint8*)buffer->Bits()
						+ (size_t)y * buffer->BytesPerRow();
					int32 screenY = top + y;
					if (!overlaps || screenY < overlapTop
						|| screenY > overlapBottom) {
						memcpy(to, from, (size_t)width * 4);
						continue;
					}
					int32 first = overlapLeft - left;
					int32 last = overlapRight - left;
					if (first > 0)
						memcpy(to, from, (size_t)first * 4);
					memcpy(to + (size_t)first * 4,
						(const uint8*)oldBack->Bits()
							+ (size_t)(screenY - oldTop)
								* oldBack->BytesPerRow()
							+ (size_t)(overlapLeft - oldLeft) * 4,
						(size_t)(last - first + 1) * 4);
					if (last + 1 < width) {
						memcpy(to + (size_t)(last + 1) * 4,
							from + (size_t)(last + 1) * 4,
							(size_t)(width - last - 1) * 4);
					}
				}
			}
			// the compositor copied the old buffer's pixels into this one
			if (buffer != oldBuffer && oldBuffer != NULL
				&& oldBuffer->Bits() != NULL && oldBuffer->IsShown()) {
				buffer->MarkShown();
			}
		}
		fShowLock.Lock();
		previous = fBack;
		fBack = back;
		fBuffer.SetTo(buffer);
		fLeft = left;
		fTop = top;
		fMap = map;
		fShowLock.Unlock();
		fView.SetTo(buffer, left, top);
		if (fBack.IsSet()) {
			fBackView.SetTo(fBack->Bits(), fBack->Width(), fBack->Height(),
				left, top);
		} else
			fBackView.SetTo(NULL, 0, 0, 0, 0);
		WriteUnlock();
	}

	// Painter attaches to the moved view; nothing is redrawn.
	if (buffer != NULL)
		_NotifyFrameBufferChanged();
}
