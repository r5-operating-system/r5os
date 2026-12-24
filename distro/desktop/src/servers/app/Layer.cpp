/*
 * Copyright 2015 Julian Harnath <julian.harnath@rwth-aachen.de>
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#include "Layer.h"

#include "AlphaMask.h"
#include "BitmapHWInterface.h"
#include "DrawingEngine.h"
#include "DrawState.h"
#include "IntRect.h"
#include "PictureBoundingBoxPlayer.h"
#include "ServerBitmap.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "SkiaOffscreen.h"
// SPDX-SnippetEnd
#include "View.h"


class LayerCanvas : public Canvas {
public:
	LayerCanvas(DrawingEngine* drawingEngine, DrawState* drawState,
		BRect bitmapBounds)
		:
		Canvas(),
		fDrawingEngine(drawingEngine),
		fBitmapBounds(bitmapBounds)
	{
		fDrawState.SetTo(drawState);
	}

	virtual DrawingEngine* GetDrawingEngine() const
	{
		return fDrawingEngine;
	}

	virtual ServerPicture* GetPicture(int32 token) const
	{
		return NULL;
	}

	virtual void RebuildClipping(bool)
	{
	}

	virtual void ResyncDrawState()
	{
		fDrawingEngine->SetDrawState(fDrawState.Get());
	}

	virtual void UpdateCurrentDrawingRegion()
	{
		bool hasDrawStateClipping = fDrawState->GetCombinedClippingRegion(
			&fCurrentDrawingRegion);

		BRegion bitmapRegion(fBitmapBounds);
		if (hasDrawStateClipping)
			fCurrentDrawingRegion.IntersectWith(&bitmapRegion);
		else
			fCurrentDrawingRegion = bitmapRegion;

		fDrawingEngine->ConstrainClippingRegion(&fCurrentDrawingRegion);
	}

	virtual	IntRect Bounds() const
	{
		return fBitmapBounds;
	}

protected:
	virtual void _LocalToScreenTransform(SimpleTransform&) const
	{
	}

	virtual void _ScreenToLocalTransform(SimpleTransform&) const
	{
	}

private:
	DrawingEngine*	fDrawingEngine;
	BRegion			fCurrentDrawingRegion;
	BRect			fBitmapBounds;
};


Layer::Layer(uint8 opacity)
	:
	fOpacity(opacity),
	fLeftTopOffset(0, 0)
{
}


Layer::~Layer()
{
}


void
Layer::PushLayer(Layer* layer)
{
	PushPicture(layer);
}


Layer*
Layer::PopLayer()
{
	return static_cast<Layer*>(PopPicture());
}


UtilityBitmap*
Layer::RenderToBitmap(Canvas* canvas)
{
	BRect boundingBox = _DetermineBoundingBox(canvas);
	if (!boundingBox.IsValid())
		return NULL;

	fLeftTopOffset = boundingBox.LeftTop();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Display scaling (docs/design/SCALING.md): Skia draws the layer at the
	// size it has on screen, on the same pixels, so BlendLayer() copies it
	// 1:1. The bitmap starts at pixel (0, 0). Without Skia, and at 100 %,
	// the layer has the size of its bounding box and Painter draws it.
	fR5Bounds = boundingBox;
	BReference<UtilityBitmap> layerBitmap;
	ObjectDeleter<BitmapHWInterface> layerInterface;
	ObjectDeleter<DrawingEngine> layerEngine;
	r5_scale_map layerMap = canvas->GetDrawingEngine()->R5Map();
	bool scaled = !layerMap.IsIdentity();
	if (scaled) {
		BPoint origin(0, 0);
		canvas->LocalToScreenTransform().Apply(&origin);
		layerMap.left -= (int32)origin.x;
		layerMap.top -= (int32)origin.y;
		clipping_rect pixels = layerMap.ToReal(
			(clipping_rect)IntRect(boundingBox));
		layerMap.realLeft -= pixels.left;
		layerMap.realTop -= pixels.top;
		BRect bitmapBounds(0, 0, pixels.right - pixels.left,
			pixels.bottom - pixels.top);
		layerBitmap.SetTo(_AllocateBitmap(bitmapBounds), true);
		if (layerBitmap != NULL) {
			layerInterface.SetTo(new(std::nothrow) BitmapHWInterface(
				layerBitmap));
		}
		if (layerInterface.IsSet()) {
			layerEngine.SetTo(skia_offscreen_engine(layerInterface.Get(),
				layerBitmap, IntRect(bitmapBounds)));
		}
		scaled = layerEngine.IsSet();
		if (scaled)
			skia_offscreen_set_map(layerEngine.Get(), layerMap);
	}
	if (!scaled) {
		layerInterface.Unset();
		layerBitmap.SetTo(_AllocateBitmap(boundingBox), true);
		if (layerBitmap == NULL)
			return NULL;
		layerInterface.SetTo(new(std::nothrow) BitmapHWInterface(layerBitmap));
		if (!layerInterface.IsSet())
			return NULL;
		layerEngine.SetTo(layerInterface->CreateDrawingEngine());
	}
// SPDX-SnippetEnd
	if (!layerEngine.IsSet())
		return NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (!scaled)
		layerEngine->SetRendererOffset(boundingBox.left, boundingBox.top);
// SPDX-SnippetEnd
		// Drawing commands of the layer's picture use coordinates in the
		// coordinate space of the underlying canvas. The coordinate origin
		// of the layer bitmap is at boundingBox.LeftTop(). So all the drawing
		// from the picture needs to be offset to be moved into the bitmap.
		// We use a low-level offsetting via the AGG renderer here because the
		// offset needs to be processed independently, after all other
		// transforms, even after the BAffineTransforms (which are processed in
		// Painter), to prevent this origin from being further transformed by
		// e.g. scaling.

	LayerCanvas layerCanvas(layerEngine.Get(), canvas->DetachDrawState(), boundingBox);

	AlphaMask* const mask = layerCanvas.GetAlphaMask();
	IntPoint oldOffset;
	if (mask != NULL) {
		// Move alpha mask to bitmap origin
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		oldOffset = mask->SetCanvasGeometry(IntPoint(0, 0), boundingBox,
			layerEngine->R5Map());
// SPDX-SnippetEnd
	}

	layerCanvas.CurrentState()->SetDrawingMode(B_OP_ALPHA);
	layerCanvas.CurrentState()->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	layerCanvas.ResyncDrawState();
		// Apply state to the new drawing engine of the layer canvas

	if (layerEngine->LockParallelAccess()) {
		layerCanvas.UpdateCurrentDrawingRegion();

		// Draw recorded picture into bitmap
		Play(&layerCanvas);
		layerEngine->UnlockParallelAccess();
	}

	if (mask != NULL) {
		// Move alpha mask back to its old position
		// Note: this needs to be adapted if setting alpha masks is
		// implemented as BPicture command (the mask now might be a different
		// one than before).
		layerCanvas.CurrentState()->CombinedTransform().Apply(oldOffset);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		mask->SetCanvasGeometry(oldOffset, boundingBox,
			canvas->GetDrawingEngine()->R5Map());
// SPDX-SnippetEnd
		layerCanvas.ResyncDrawState();
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (scaled)
		skia_offscreen_finish(layerEngine.Get());
// SPDX-SnippetEnd

	canvas->SetDrawState(layerCanvas.DetachDrawState());
		// Update state in canvas (the top-of-stack state could be a different
		// state instance now, if the picture commands contained push/pop
		// commands)

	return layerBitmap.Detach();
}


IntPoint
Layer::LeftTopOffset() const
{
	return fLeftTopOffset;
}


uint8
Layer::Opacity() const
{
	return fOpacity;
}


BRect
Layer::_DetermineBoundingBox(Canvas* canvas)
{
	BRect boundingBox;
	PictureBoundingBoxPlayer::Play(this, canvas->CurrentState(), &boundingBox);

	if (!boundingBox.IsValid())
		return boundingBox;

	// Round up and add an additional 2 pixels on the bottom/right to
	// compensate for the various types of rounding used in Painter.
	boundingBox.left = floorf(boundingBox.left);
	boundingBox.right = ceilf(boundingBox.right) + 2;
	boundingBox.top = floorf(boundingBox.top);
	boundingBox.bottom = ceilf(boundingBox.bottom) + 2;

	// TODO: for optimization, crop the bounding box to the underlying
	// view bounds here

	return boundingBox;
}


UtilityBitmap*
Layer::_AllocateBitmap(const BRect& bounds)
{
	BReference<UtilityBitmap> layerBitmap(new(std::nothrow) UtilityBitmap(bounds,
		B_RGBA32, 0), true);
	if (layerBitmap == NULL)
		return NULL;
	if (!layerBitmap->IsValid())
		return NULL;

	memset(layerBitmap->Bits(), 0, layerBitmap->BitsLength());

	return layerBitmap.Detach();
}
