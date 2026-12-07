/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "WindowBuffer.h"

#include <Autolock.h>
#include <OS.h>

#include <new>
#include <stdlib.h>

#include "Compositor.h"
#include "SkiaGpu.h"


WindowBuffer::WindowBuffer(Compositor* owner, void* bits, uint32 width,
	uint32 height, uint64 vulkanBuffer, uint64 vulkanMemory, uint32 generation)
	:
	fOwner(owner),
	fBits(bits),
	fWidth(width),
	fHeight(height),
	fVulkanBuffer(vulkanBuffer),
	fVulkanMemory(vulkanMemory),
	fGeneration(generation),
	fImageLock("window image"),
	fImage(NULL),
	fImageX(0),
	fImageY(0),
	fShown(0)
{
}


WindowBuffer::~WindowBuffer()
{
	if (fImage != NULL)
		fImage->ReleaseReference();
	fOwner->_FreeBuffer(this, fVulkanBuffer, fVulkanMemory);
}


void
WindowBuffer::SetImage(SkiaImage* image, int32 offsetX, int32 offsetY)
{
	if (image != NULL)
		image->AcquireReference();
	SkiaImage* old;
	{
		BAutolock _(fImageLock);
		old = fImage;
		fImage = image;
		fImageX = offsetX;
		fImageY = offsetY;
	}
	// a compose frame that samples the old one holds its own reference
	if (old != NULL)
		old->ReleaseReference();
}


SkiaImage*
WindowBuffer::AcquireImage(int32* _offsetX, int32* _offsetY)
{
	BAutolock _(fImageLock);
	if (fImage != NULL)
		fImage->AcquireReference();
	*_offsetX = fImageX;
	*_offsetY = fImageY;
	return fImage;
}


void
WindowBuffer::MarkShown()
{
	atomic_set(&fShown, 1);
}


bool
WindowBuffer::IsShown() const
{
	return atomic_get((int32*)&fShown) != 0;
}


//	#pragma mark - WindowBackBuffer


/*static*/ WindowBackBuffer*
WindowBackBuffer::Create(Compositor* owner, uint32 width, uint32 height)
{
	if (owner == NULL || width == 0 || height == 0)
		return NULL;
	size_t bytes = (size_t)width * height * 4;
	if (bytes / 4 / height != width)
		return NULL;
	if (!owner->ReserveBackBytes(bytes))
		return NULL;
	void* bits = malloc(bytes);
	WindowBackBuffer* back = bits == NULL ? NULL
		: new(std::nothrow) WindowBackBuffer(owner, bits, width, height);
	if (back == NULL) {
		free(bits);
		owner->ReturnBackBytes(bytes);
	}
	return back;
}


WindowBackBuffer::WindowBackBuffer(Compositor* owner, void* bits,
	uint32 width, uint32 height)
	:
	fOwner(owner),
	fBits(bits),
	fWidth(width),
	fHeight(height)
{
}


WindowBackBuffer::~WindowBackBuffer()
{
	free(fBits);
	fOwner->ReturnBackBytes((uint64)fWidth * fHeight * 4);
}


//	#pragma mark - WindowBufferView


WindowBufferView::WindowBufferView()
	:
	fBits(0),
	fBytesPerRow(0),
	fWidth(0),
	fHeight(0)
{
}


void
WindowBufferView::SetTo(WindowBuffer* buffer, int32 left, int32 top)
{
	if (buffer == NULL) {
		fBits = 0;
		fBytesPerRow = 0;
		fWidth = 0;
		fHeight = 0;
		return;
	}

	// M13 step 2: a buffer without memory (a window that Skia draws) has
	// no pixels for Painter; it never draws into one.
	if (buffer->Bits() == NULL) {
		fBits = 0;
		fBytesPerRow = 0;
		fWidth = 0;
		fHeight = 0;
		return;
	}

	SetTo(buffer->Bits(), buffer->Width(), buffer->Height(), left, top);
}


/*!	7 Dec 2026 (Skia CPU): a view of memory laid out as a window buffer
	(the back buffer, WindowBackBuffer).
*/
void
WindowBufferView::SetTo(void* bits, uint32 width, uint32 height, int32 left,
	int32 top)
{
	if (bits == NULL) {
		fBits = 0;
		fBytesPerRow = 0;
		fWidth = 0;
		fHeight = 0;
		return;
	}

	// The address of screen pixel (0, 0). Integer arithmetic, so the
	// compiler makes no assumption about a pointer outside the buffer.
	fBytesPerRow = width * 4;
	fBits = (uintptr_t)bits - (intptr_t)top * (intptr_t)fBytesPerRow
		- (intptr_t)left * 4;

	// Never invalid while there is a buffer: Painter ignores an invalid
	// buffer and keeps its previous one, which would then be written at the
	// new coordinates. A window entirely left of or above the screen (Deskbar
	// starts at -1000, -1000) still gets a view of at least one pixel.
	int64 right = (int64)left + width;
	int64 bottom = (int64)top + height;
	fWidth = right > 0 ? (uint32)right : 1;
	fHeight = bottom > 0 ? (uint32)bottom : 1;
}


status_t
WindowBufferView::InitCheck() const
{
	return fBits != 0 && fWidth > 0 && fHeight > 0 ? B_OK : B_NO_INIT;
}


color_space
WindowBufferView::ColorSpace() const
{
	return B_RGBA32;
}


void*
WindowBufferView::Bits() const
{
	return (void*)fBits;
}


uint32
WindowBufferView::BytesPerRow() const
{
	return fBytesPerRow;
}


uint32
WindowBufferView::Width() const
{
	return fWidth;
}


uint32
WindowBufferView::Height() const
{
	return fHeight;
}
