/*
 * Copyright 2014-2015, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Adrien Destugues <pulkomandy@pulkomandy.tk>
 *		Stephan Aßmus <superstippi@gmx.de>
 *		Julian Harnath <julian.harnath@rwth-aachen.de>
 */


#include "AlphaMask.h"

#include "AlphaMaskCache.h"
#include "BitmapHWInterface.h"
#include "BitmapManager.h"
#include "Canvas.h"
#include "DrawingEngine.h"
#include "PictureBoundingBoxPlayer.h"
#include "ServerBitmap.h"
#include "ServerPicture.h"
#include "Shape.h"
#include "ShapePrivate.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "SkiaOffscreen.h"
// SPDX-SnippetEnd

#include <AutoLocker.h>


// #pragma mark - AlphaMask


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	R5: unique over all masks, so a new mask never takes an old one's
	number (AlphaMask::Generation()).
*/
static int32
next_mask_generation()
{
	static int32 sGeneration = 0;
	return atomic_add(&sGeneration, 1) + 1;
}
// SPDX-SnippetEnd


AlphaMask::AlphaMask(AlphaMask* previousMask, bool inverse)
	:
	fPreviousMask(previousMask),
	fBounds(),
	fClippedToCanvas(true),
	fCanvasOrigin(),
	fCanvasBounds(),
	fInverse(inverse),
	fBackgroundOpacity(0),
	fNextMaskCount(0),
	fInCache(false),
	fIndirectCacheReferences(0),
	fBits(NULL),
	fBuffer(),
	fMask(),
	fScanline(fMask),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fGeneration(next_mask_generation())
// SPDX-SnippetEnd
{
	recursive_lock_init(&fLock, "AlphaMask");

	if (previousMask != NULL)
		atomic_add(&previousMask->fNextMaskCount, 1);

	_SetOutsideOpacity();
}


AlphaMask::AlphaMask(AlphaMask* previousMask, AlphaMask* other)
	:
	fPreviousMask(previousMask),
	fBounds(other->fBounds),
	fClippedToCanvas(other->fClippedToCanvas),
	fCanvasOrigin(other->fCanvasOrigin),
	fCanvasBounds(other->fCanvasBounds),
	fInverse(other->fInverse),
	fBackgroundOpacity(other->fBackgroundOpacity),
	fNextMaskCount(0),
	fInCache(false),
	fIndirectCacheReferences(0),
	fBits(other->fBits),
	fBuffer(other->fBuffer),
	fMask(other->fMask),
	fScanline(fMask),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fGeneration(next_mask_generation())
// SPDX-SnippetEnd
{
	recursive_lock_init(&fLock, "AlphaMask");

	fMask.attach(fBuffer);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// the same buffer at the same offsets (fMask's copy keeps them)
	fBitsFrame = other->fBitsFrame;
	fMap = other->fMap;
// SPDX-SnippetEnd

	if (previousMask != NULL)
		atomic_add(&previousMask->fNextMaskCount, 1);

	_SetOutsideOpacity();
}


AlphaMask::AlphaMask(uint8 backgroundOpacity)
	:
	fPreviousMask(),
	fBounds(),
	fClippedToCanvas(true),
	fCanvasOrigin(),
	fCanvasBounds(),
	fInverse(false),
	fBackgroundOpacity(backgroundOpacity),
	fNextMaskCount(0),
	fInCache(false),
	fIndirectCacheReferences(0),
	fBits(NULL),
	fBuffer(),
	fMask(),
	fScanline(fMask),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fGeneration(next_mask_generation())
// SPDX-SnippetEnd
{
	recursive_lock_init(&fLock, "AlphaMask");

	_SetOutsideOpacity();
}


AlphaMask::~AlphaMask()
{
	if (fPreviousMask.IsSet())
		atomic_add(&fPreviousMask->fNextMaskCount, -1);

	recursive_lock_destroy(&fLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
IntPoint
AlphaMask::SetCanvasGeometry(IntPoint origin, IntRect bounds,
	const r5_scale_map& map)
{
	RecursiveLocker locker(fLock);

	if (origin == fCanvasOrigin && bounds.Width() == fCanvasBounds.Width()
		&& bounds.Height() == fCanvasBounds.Height() && map == fMap)
		return fCanvasOrigin;

	// bits of another size
	const bool rescaled = map.scale != fMap.scale;
	fMap = map;
// SPDX-SnippetEnd

	IntPoint oldOrigin = fCanvasOrigin;
	fCanvasOrigin = origin;
	IntRect oldBounds = fCanvasBounds;
	fCanvasBounds = IntRect(0, 0, bounds.Width(), bounds.Height());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fPreviousMask != NULL)
		fPreviousMask->SetCanvasGeometry(origin, bounds, map);

	if (rescaled || (fClippedToCanvas
			&& (fCanvasBounds.Width() > oldBounds.Width()
				|| fCanvasBounds.Height() > oldBounds.Height()))) {
// SPDX-SnippetEnd
		// The canvas is now larger than before and we previously
		// drew the alpha mask clipped to the (old) bounds of the
		// canvas. So we now have to redraw the alpha mask with the
		// new size.
		_Generate();
	}

	_AttachMaskToBuffer();

	return oldOrigin;
}


size_t
AlphaMask::BitmapSize() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A UniformAlphaMask (a layer's opacity, Canvas::BlendLayer()) and a
	// mask whose shape lies outside the canvas have no bits: the Skia
	// drawing asks for the size of every mask (SkiaPainter::_MaskShader())
	if (fBits == NULL)
		return 0;
// SPDX-SnippetEnd
	return fBits->BitsLength();
}


ServerBitmap*
AlphaMask::_CreateTemporaryBitmap(BRect bounds) const
{
	BReference<UtilityBitmap> bitmap(new(std::nothrow) UtilityBitmap(bounds,
		B_RGBA32, 0), true);
	if (bitmap == NULL)
		return NULL;

	if (!bitmap->IsValid())
		return NULL;

	memset(bitmap->Bits(), fBackgroundOpacity, bitmap->BitsLength());

	return bitmap.Detach();
}


void
AlphaMask::_Generate()
{
	RecursiveLocker locker(fLock);
	RecursiveLocker previousLocker;
	if (fPreviousMask != NULL)
		previousLocker.SetTo(fPreviousMask->fLock, false);

	ServerBitmap* const bitmap = _RenderSource(fCanvasBounds);
	BReference<ServerBitmap> bitmapRef(bitmap, true);
	if (bitmap == NULL) {
		_SetNoClipping();
		return;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	IntRect pixelBounds = _PixelBounds();
	fBits.SetTo(new(std::nothrow) UtilityBitmap(pixelBounds, B_GRAY8, 0),
		true);
	// Without memory for the bits the mask's buffer still pointed at the
	// old bits, which the line above just released, and a bitmap without
	// bits was written through a NULL pointer below. The mask becomes
	// "no clipping" (only the outside opacity), as when nothing is drawn.
	if (fBits == NULL || !fBits->IsValid()) {
		fBits.Unset();
		_SetNoClipping();
		return;
	}
// SPDX-SnippetEnd

	const int32 width = fBits->Width();
	const int32 height = fBits->Height();
	uint8* source = bitmap->Bits();
	uint8* destination = fBits->Bits();
	uint32 numPixels = width * height;

	if (fPreviousMask != NULL) {
		uint8 previousOutsideOpacity = fPreviousMask->OutsideOpacity();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// a previous mask without bits (a layer's opacity, or one that
		// could not be made) has no rows to read: only its outside opacity
		const IntRect previousFrame = fPreviousMask->_PixelBounds();
		if (fPreviousMask->fBits != NULL
			&& previousFrame.Intersects(pixelBounds)) {
			IntRect previousBounds(pixelBounds.OffsetByCopy(
				-previousFrame.left, -previousFrame.top));
			if (previousBounds.right > previousFrame.Width())
				previousBounds.right = previousFrame.Width();
			if (previousBounds.bottom > previousFrame.Height())
				previousBounds.bottom = previousFrame.Height();
// SPDX-SnippetEnd

			int32 y = previousBounds.top;

			for (; y < 0; y++) {
				for (int32 x = 0; x < width; x++) {
					*destination = (fInverse ? 255 - source[3] : source[3])
						* previousOutsideOpacity / 255;
					destination++;
					source += 4;
				}
			}

			for (; y <= previousBounds.bottom; y++) {
				int32 x = previousBounds.left;
				for (; x < 0; x++) {
					*destination = (fInverse ? 255 - source[3] : source[3])
						* previousOutsideOpacity / 255;
					destination++;
					source += 4;
				}
				uint8* previousRow = fPreviousMask->fBuffer.row_ptr(y);
				for (; x <= previousBounds.right; x++) {
					uint8 sourceAlpha = fInverse ? 255 - source[3] : source[3];
					*destination = sourceAlpha * previousRow[x] / 255;
					destination++;
					source += 4;
				}
				for (; x < previousBounds.left + width; x++) {
					*destination = (fInverse ? 255 - source[3] : source[3])
						* previousOutsideOpacity / 255;
					destination++;
					source += 4;
				}
			}

			for (; y < previousBounds.top + height; y++) {
				for (int32 x = 0; x < width; x++) {
					*destination = (fInverse ? 255 - source[3] : source[3])
						* previousOutsideOpacity / 255;
					destination++;
					source += 4;
				}
			}

		} else {
			while (numPixels--) {
				*destination = (fInverse ? 255 - source[3] : source[3])
					* previousOutsideOpacity / 255;
				destination++;
				source += 4;
			}
		}
	} else {
		while (numPixels--) {
			*destination = fInverse ? 255 - source[3] : source[3];
			destination++;
			source += 4;
		}
	}

	fBuffer.attach(fBits->Bits(), width, height, width);
	_AttachMaskToBuffer();

	_AddToCache();
}


void
AlphaMask::_SetNoClipping()
{
	fBuffer.attach(NULL, 0, 0, 0);
	_AttachMaskToBuffer();
}


const IntRect&
AlphaMask::_PreviousMaskBounds() const
{
	return fPreviousMask->fBounds;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
r5_scale_map
AlphaMask::_LocalMap() const
{
	// the bits do not depend on where the canvas is
	r5_scale_map map;
	map.scale = fMap.scale;
	return map;
}


IntRect
AlphaMask::_PixelBounds() const
{
	if (fMap.scale == 1.0f || !fBounds.IsValid())
		return fBounds;
	return IntRect(_LocalMap().ToReal((BRect)fBounds));
}
// SPDX-SnippetEnd


void
AlphaMask::_AttachMaskToBuffer()
{
	const IntPoint maskOffset = _Offset();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	int32 offsetX = fBounds.left + maskOffset.x + fCanvasOrigin.x;
	int32 offsetY = fBounds.top + maskOffset.y + fCanvasOrigin.y;
	if (!fMap.IsIdentity()) {
		const IntRect pixelBounds = _PixelBounds();
		offsetX = pixelBounds.left
			+ fMap.EdgeX(maskOffset.x + fCanvasOrigin.x);
		offsetY = pixelBounds.top
			+ fMap.EdgeY(maskOffset.y + fCanvasOrigin.y);
	}
// SPDX-SnippetEnd

	fMask.attach(fBuffer, offsetX, offsetY, fOutsideOpacity);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fBitsFrame = IntRect(offsetX, offsetY,
		offsetX + (int32)fBuffer.width() - 1,
		offsetY + (int32)fBuffer.height() - 1);
	fGeneration = next_mask_generation();
// SPDX-SnippetEnd
}


void
AlphaMask::_SetOutsideOpacity()
{
	fOutsideOpacity = fInverse ? 255 - fBackgroundOpacity
		: fBackgroundOpacity;

	if (fPreviousMask != NULL) {
		fOutsideOpacity = fOutsideOpacity * fPreviousMask->OutsideOpacity()
			/ 255;
	}
}


// #pragma mark - UniformAlphaMask


UniformAlphaMask::UniformAlphaMask(uint8 opacity)
	:
	AlphaMask(opacity)
{
	fBounds.Set(0, 0, 0, 0);
	_SetNoClipping();
}


ServerBitmap*
UniformAlphaMask::_RenderSource(const IntRect&)
{
	return NULL;
}


IntPoint
UniformAlphaMask::_Offset()
{
	return IntPoint(0, 0);
}


void
UniformAlphaMask::_AddToCache()
{
}


// #pragma mark - VectorAlphaMask


template<class VectorMaskType>
VectorAlphaMask<VectorMaskType>::VectorAlphaMask(AlphaMask* previousMask,
	BPoint where, bool inverse)
	:
	AlphaMask(previousMask, inverse),
	fWhere(where)
{
}


template<class VectorMaskType>
VectorAlphaMask<VectorMaskType>::VectorAlphaMask(AlphaMask* previousMask,
	VectorAlphaMask* other)
	:
	AlphaMask(previousMask, other),
	fWhere(other->fWhere)
{
}


template<class VectorMaskType>
ServerBitmap*
VectorAlphaMask<VectorMaskType>::_RenderSource(const IntRect& canvasBounds)
{
	fBounds = static_cast<VectorMaskType*>(this)->DetermineBoundingBox();

	if (fBounds.Width() > canvasBounds.Width()
		|| fBounds.Height() > canvasBounds.Height()) {
		fBounds = fBounds & canvasBounds;
		fClippedToCanvas = true;
	} else
		fClippedToCanvas = false;

	if (fPreviousMask != NULL) {
		if (IsInverted()) {
			if (fPreviousMask->OutsideOpacity() != 0) {
				IntRect previousBounds = _PreviousMaskBounds();
				if (previousBounds.IsValid())
					fBounds = fBounds | previousBounds;
			} else
				fBounds = _PreviousMaskBounds();
			fClippedToCanvas = fClippedToCanvas || fPreviousMask->IsClipped();
		} else if (fPreviousMask->OutsideOpacity() == 0)
			fBounds = fBounds & _PreviousMaskBounds();
	}
	if (!fBounds.IsValid())
		return NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const IntRect pixelBounds = _PixelBounds();
	BReference<ServerBitmap> bitmap(_CreateTemporaryBitmap(pixelBounds), true);
// SPDX-SnippetEnd
	if (bitmap == NULL)
		return NULL;

	// Render the picture to the bitmap
	BitmapHWInterface interface(bitmap);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M12 (docs/APP-SERVER-GPU-DRAWING.md, part 4, "Alpha masks"): in the
	// GPU mode Skia draws the mask's picture or shape (decision 1); its
	// pixels are in the bitmap after the read point below. The origin is
	// the renderer offset Painter gets.
	ObjectDeleter<DrawingEngine> engine(skia_offscreen_engine(&interface,
		bitmap, pixelBounds));
	const bool gpu = engine.IsSet();
	// Painter draws at 100 % only; without Skia the desktop goes there
	if (R5Scale() != 1.0f) {
		if (!gpu)
			return NULL;
		skia_offscreen_set_map(engine.Get(), _LocalMap());
	}
	if (!gpu)
		engine.SetTo(interface.CreateDrawingEngine());
// SPDX-SnippetEnd
	if (!engine.IsSet())
		return NULL;

	if (!gpu)
		engine->SetRendererOffset(fBounds.left, fBounds.top);

	OffscreenCanvas canvas(engine.Get(),
		static_cast<VectorMaskType*>(this)->GetDrawState(), fBounds);

	DrawState* const drawState = canvas.CurrentState();
	drawState->SetDrawingMode(B_OP_ALPHA);
	drawState->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	drawState->SetDrawingModeLocked(true);
	canvas.PushState();

	canvas.ResyncDrawState();

	if (engine->LockParallelAccess()) {
		BRegion clipping;
		clipping.Set((clipping_rect)fBounds);
		engine->ConstrainClippingRegion(&clipping);
		static_cast<VectorMaskType*>(this)->DrawVectors(&canvas);
		engine->UnlockParallelAccess();
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (gpu)
		skia_offscreen_finish(engine.Get());
// SPDX-SnippetEnd

	canvas.PopState();

	return bitmap.Detach();
}


template<class VectorMaskType>
IntPoint
VectorAlphaMask<VectorMaskType>::_Offset()
{
	return fWhere;
}



// #pragma mark - PictureAlphaMask


PictureAlphaMask::PictureAlphaMask(AlphaMask* previousMask,
	ServerPicture* picture, const DrawState& drawState, BPoint where,
	bool inverse)
	:
	VectorAlphaMask<PictureAlphaMask>(previousMask, where, inverse),
	fPicture(picture),
	fDrawState(new(std::nothrow) DrawState(drawState))
{
}


PictureAlphaMask::~PictureAlphaMask()
{
}


void
PictureAlphaMask::DrawVectors(Canvas* canvas)
{
	fPicture->Play(canvas);
}


BRect
PictureAlphaMask::DetermineBoundingBox() const
{
	BRect boundingBox;
	PictureBoundingBoxPlayer::Play(fPicture, fDrawState.Get(), &boundingBox);

	if (!boundingBox.IsValid())
		return boundingBox;

	// Round up and add an additional 2 pixels on the bottom/right to
	// compensate for the various types of rounding used in Painter.
	boundingBox.left = floorf(boundingBox.left);
	boundingBox.right = ceilf(boundingBox.right) + 2;
	boundingBox.top = floorf(boundingBox.top);
	boundingBox.bottom = ceilf(boundingBox.bottom) + 2;

	return boundingBox;
}


const DrawState&
PictureAlphaMask::GetDrawState() const
{
	return *fDrawState.Get();
}


void
PictureAlphaMask::_AddToCache()
{
	// currently not implemented
}


// #pragma mark - ShapeAlphaMask


DrawState* ShapeAlphaMask::fDrawState = NULL;


ShapeAlphaMask::ShapeAlphaMask(AlphaMask* previousMask,
	const shape_data& shape, BPoint where, bool inverse)
	:
	VectorAlphaMask<ShapeAlphaMask>(previousMask, where, inverse),
	fShape(new(std::nothrow) shape_data(shape), true)
{
	if (fDrawState == NULL)
		fDrawState = new(std::nothrow) DrawState();

	fShapeBounds = fShape->DetermineBoundingBox();
}


ShapeAlphaMask::ShapeAlphaMask(AlphaMask* previousMask,
	ShapeAlphaMask* other)
	:
	VectorAlphaMask<ShapeAlphaMask>(previousMask, other),
	fShape(other->fShape),
	fShapeBounds(other->fShapeBounds)
{
}


ShapeAlphaMask::~ShapeAlphaMask()
{
}


/* static */ ShapeAlphaMask*
ShapeAlphaMask::Create(AlphaMask* previousMask, const shape_data& shape,
	BPoint where, bool inverse)
{
	// Look if we have a suitable cached mask
	BReference<ShapeAlphaMask> mask(AlphaMaskCache::Default()->Get(shape,
		previousMask, inverse), true);

	if (mask == NULL) {
		// No cached mask, create new one
		mask.SetTo(new(std::nothrow) ShapeAlphaMask(previousMask, shape,
			BPoint(0, 0), inverse), true);
	} else {
		// Create new mask which reuses the parameters and the mask bitmap
		// of the cache entry
		// TODO: don't make a new mask if the cache entry has no drawstate
		// using it anymore, because then we ca just immediately reuse it
		RecursiveLocker locker(mask->fLock);
		mask.SetTo(new(std::nothrow) ShapeAlphaMask(previousMask, mask), true);
	}

	return mask.Detach();
}


void
ShapeAlphaMask::DrawVectors(Canvas* canvas)
{
	canvas->GetDrawingEngine()->DrawShape(fBounds,
		fShape->opCount, fShape->opList,
		fShape->ptCount, fShape->ptList,
		true, BPoint(0, 0), 1.0);
}


BRect
ShapeAlphaMask::DetermineBoundingBox() const
{
	return fShapeBounds;
}


const DrawState&
ShapeAlphaMask::GetDrawState() const
{
	return *fDrawState;
}


void
ShapeAlphaMask::_AddToCache()
{
	AlphaMaskCache::Default()->Put(this);
}
