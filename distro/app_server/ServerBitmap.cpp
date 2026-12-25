/*
 * Copyright 2001-2010, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "ServerBitmap.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static int64 sNextBitmapSerial = 0;


static uint64
next_bitmap_serial()
{
	return (uint64)atomic_add64(&sNextBitmapSerial, 1) + 1;
}
// SPDX-SnippetEnd

#include <new>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <pthread.h>
// SPDX-SnippetEnd
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Bitmap.h>
#include <PthreadMutexLocker.h>
// SPDX-SnippetEnd

#include "BitmapManager.h"
#include "ClientMemoryAllocator.h"
#include "ColorConversion.h"
#include "HWInterface.h"
#include "InterfacePrivate.h"
#include "Overlay.h"
#include "ServerApp.h"


using std::nothrow;
using namespace BPrivate;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// One sharp picture and the pixels it belongs to. It does not change after it
// was made: who draws takes a reference under the lock, and compares without.
struct ServerBitmap::SharpPicture : BReferenceable {
	BReference<ServerBitmap>	bitmap;
	uint8*						pixels;

	SharpPicture()
		:
		pixels(NULL)
	{
	}

	virtual ~SharpPicture()
	{
		free(pixels);
	}
};


static pthread_mutex_t sSharpLock = PTHREAD_MUTEX_INITIALIZER;
// SPDX-SnippetEnd


/*!	A word about memory housekeeping and why it's implemented this way:

	The reason why this looks so complicated is to optimize the most common
	path (bitmap creation from the application), and don't cause any further
	memory allocations for maintaining memory in that case.
	If a bitmap was allocated this way, both, the fAllocator and
	fAllocationCookie members are used.

	For overlays, the allocator only allocates a small piece of client memory
	for use with the overlay_client_data structure - the actual buffer will be
	placed in the graphics frame buffer and is allocated by the graphics driver.

	If the memory was allocated on the app_server heap, neither fAllocator, nor
	fAllocationCookie are used, and the buffer is just freed in that case when
	the bitmap is destructed. This method is mainly used for cursors.
*/


/*!	\brief Constructor called by the BitmapManager (only).
	\param rect Size of the bitmap.
	\param space Color space of the bitmap
	\param flags Various bitmap flags to tweak the bitmap as defined in Bitmap.h
	\param bytesperline Number of bytes in each row. -1 implies the default
		value. Any value less than the the default will less than the default
		will be overridden, but any value greater than the default will result
		in the number of bytes specified.
	\param screen Screen assigned to the bitmap.
*/
ServerBitmap::ServerBitmap(BRect rect, color_space space, uint32 flags,
		int32 bytesPerRow, screen_id screen)
	:
	fMemory(NULL),
	fOverlay(NULL),
	fBuffer(NULL),
	// WARNING: '1' is added to the width and height.
	// Same is done in FBBitmap subclass, so if you
	// modify here make sure to do the same under
	// FBBitmap::SetSize(...)
	fWidth(rect.IntegerWidth() + 1),
	fHeight(rect.IntegerHeight() + 1),
	fBytesPerRow(0),
	fSpace(space),
	fFlags(flags),
	fOwner(NULL),
	fGeneration(0),
	fSerial(next_bitmap_serial())
	// fToken is initialized (if used) by the BitmapManager
{
	fWidth = max_c(fWidth, 0);
	fHeight = max_c(fHeight, 0);

	int32 minBytesPerRow = get_bytes_per_row(space, fWidth);

	fBytesPerRow = max_c(bytesPerRow, minBytesPerRow);
}


//! Copy constructor does not copy the buffer.
ServerBitmap::ServerBitmap(const ServerBitmap* bitmap)
	:
	fMemory(NULL),
	fOverlay(NULL),
	fBuffer(NULL),
	fOwner(NULL),
	fGeneration(0),
	fSerial(next_bitmap_serial())
{
	if (bitmap) {
		fWidth = bitmap->fWidth;
		fHeight = bitmap->fHeight;
		fBytesPerRow = bitmap->fBytesPerRow;
		fSpace = bitmap->fSpace;
		fFlags = bitmap->fFlags;
	} else {
		fWidth = 0;
		fHeight = 0;
		fBytesPerRow = 0;
		fSpace = B_NO_COLOR_SPACE;
		fFlags = 0;
	}
}


ServerBitmap::~ServerBitmap()
{
	if (fMemory != NULL) {
		if (fMemory != &fClientMemory)
			delete fMemory;
	} else
		delete[] fBuffer;
}


/*!	\brief Internal function used by subclasses

	Subclasses should call this so the buffer can automagically
	be allocated on the heap.
*/
void
ServerBitmap::AllocateBuffer()
{
	uint32 length = BitsLength();
	if (length > 0) {
		delete[] fBuffer;
		fBuffer = new(std::nothrow) uint8[length];
	}
	PixelsChanged();
}


status_t
ServerBitmap::ImportBits(const void *bits, int32 bitsLength, int32 bytesPerRow,
	color_space colorSpace)
{
	if (!bits || bitsLength < 0 || bytesPerRow <= 0)
		return B_BAD_VALUE;

	status_t status = BPrivate::ConvertBits(bits, fBuffer, bitsLength,
		BitsLength(), bytesPerRow, fBytesPerRow, colorSpace, fSpace, fWidth,
		fHeight);
	if (status == B_OK)
		PixelsChanged();
	return status;
}


status_t
ServerBitmap::ImportBits(const void *bits, int32 bitsLength, int32 bytesPerRow,
	color_space colorSpace, BPoint from, BPoint to, int32 width, int32 height)
{
	if (!bits || bitsLength < 0 || bytesPerRow <= 0 || width < 0 || height < 0)
		return B_BAD_VALUE;

	status_t status = BPrivate::ConvertBits(bits, fBuffer, bitsLength,
		BitsLength(), bytesPerRow, fBytesPerRow, colorSpace, fSpace, from, to,
		width, height);
	if (status == B_OK)
		PixelsChanged();
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Gives this bitmap a sharp picture: the same picture with more pixels,
	drawn in its place on a scaled screen. NULL takes it away.

	The program shares the memory of this bitmap and may write into it at any
	time, and app_server is not told. The sharp picture would then show what
	the bitmap no longer is. So a copy of all pixels is kept, made here while
	the program waits for the reply, and Sharp() compares every byte with it
	at each drawing. No hash: two different pictures are never taken for the
	same one.
*/
status_t
ServerBitmap::SetSharp(ServerBitmap* sharp)
{
	BReference<SharpPicture> picture;
	if (sharp != NULL) {
		// The pixels of a bitmap that takes views may still be on their way
		// from the GPU (SkiaOffscreen.h). A sharp picture has none itself,
		// so bitmaps cannot keep each other alive in a circle.
		if (sharp == this || !IsValid() || !sharp->IsValid()
			|| BitsLength() == 0 || Overlay() != NULL
			|| sharp->Overlay() != NULL
			|| ((fFlags | sharp->fFlags) & B_BITMAP_ACCEPTS_VIEWS) != 0
			|| sharp->fSpace != fSpace || sharp->fWidth < fWidth
			|| sharp->fHeight < fHeight)
			return B_BAD_VALUE;
		{
			PthreadMutexLocker locker(&sSharpLock);
			if (sharp->fSharp.IsSet())
				return B_BAD_VALUE;
		}

		picture.SetTo(new(std::nothrow) SharpPicture, true);
		if (!picture.IsSet())
			return B_NO_MEMORY;
		picture->pixels = (uint8*)malloc(BitsLength());
		if (picture->pixels == NULL)
			return B_NO_MEMORY;
		memcpy(picture->pixels, fBuffer, BitsLength());
		picture->bitmap.SetTo(sharp, false);
		// libbe writes no more into it: a texture of it stays right
		sharp->PixelsChanged();
	}

	// the one before is let go after the lock
	PthreadMutexLocker locker(&sSharpLock);
	BReference<SharpPicture> before(fSharp);
	fSharp = picture;
	locker.Unlock();
	return B_OK;
}


//!	The sharp picture, or NULL when there is none or the pixels have changed.
BReference<ServerBitmap>
ServerBitmap::Sharp() const
{
	BReference<SharpPicture> picture;
	{
		PthreadMutexLocker locker(&sSharpLock);
		picture = fSharp;
	}
	if (!picture.IsSet()
		|| memcmp(picture->pixels, fBuffer, BitsLength()) != 0)
		return BReference<ServerBitmap>();
	return picture->bitmap;
}
// SPDX-SnippetEnd


area_id
ServerBitmap::Area() const
{
	if (fMemory != NULL)
		return fMemory->Area();

	return B_ERROR;
}


size_t
ServerBitmap::AreaOffset() const
{
	if (fMemory != NULL)
		return fMemory->AreaOffset();

	return 0;
}


void
ServerBitmap::SetOverlay(::Overlay* overlay)
{
	fOverlay.SetTo(overlay);
}


::Overlay*
ServerBitmap::Overlay() const
{
	return fOverlay.Get();
}


void
ServerBitmap::SetOwner(ServerApp* owner)
{
	fOwner = owner;
}


ServerApp*
ServerBitmap::Owner() const
{
	return fOwner;
}


void
ServerBitmap::PrintToStream()
{
	printf("Bitmap@%p: (%" B_PRId32 ":%" B_PRId32 "), space %" B_PRId32 ", "
		"bpr %" B_PRId32 ", buffer %p\n", this, fWidth, fHeight, (int32)fSpace,
		fBytesPerRow, fBuffer);
}


//	#pragma mark -


UtilityBitmap::UtilityBitmap(BRect rect, color_space space, uint32 flags,
		int32 bytesPerRow, screen_id screen)
	:
	ServerBitmap(rect, space, flags, bytesPerRow, screen)
{
	AllocateBuffer();
}


UtilityBitmap::UtilityBitmap(const ServerBitmap* bitmap)
	:
	ServerBitmap(bitmap)
{
	AllocateBuffer();

	if (bitmap->Bits())
		memcpy(Bits(), bitmap->Bits(), bitmap->BitsLength());
}


UtilityBitmap::UtilityBitmap(const uint8* alreadyPaddedData, uint32 width,
		uint32 height, color_space format)
	:
	ServerBitmap(BRect(0, 0, width - 1, height - 1), format, 0)
{
	AllocateBuffer();
	if (Bits())
		memcpy(Bits(), alreadyPaddedData, BitsLength());
}


UtilityBitmap::~UtilityBitmap()
{
}
