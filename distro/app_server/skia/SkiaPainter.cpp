/*
 * SPDX-FileCopyrightText: 2005-2014 Stephan Aßmus <superstippi@gmx.de>
 * SPDX-FileCopyrightText: 2008 Andrej Spielmann <andrej.spielmann@seh.ox.ac.uk>
 * SPDX-FileCopyrightText: 2009 Christian Packmann
 * SPDX-FileCopyrightText: 2015 Julian Harnath <julian.harnath@rwth-aachen.de>
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12 (docs/APP-SERVER-GPU-DRAWING.md, part 4): Painter's drawing calls on
 * the GPU. Each function says which Painter function it follows; the
 * geometry is that function's, the AGG rasterisation is replaced by Skia
 * coverage and the R5 shader (SkiaShaders.h).
 *
 * The geometry follows Haiku's src/servers/app/drawing/Painter/Painter.cpp,
 * Copyright 2005-2014 Stephan Aßmus, 2008 Andrej Spielmann, 2009 Christian
 * Packmann, 2015 Julian Harnath, distributed under the MIT License. The
 * code is rewritten for Skia; lines that follow that geometry closely can
 * match Painter.cpp, so its authors are listed above.
 */


#include "SkiaPainter.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#if defined(__x86_64__) && defined(__SSE4_2__)
#include <nmmintrin.h>
#endif

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Autolock.h>
// SPDX-SnippetEnd
#include <Bitmap.h>
#include <GradientConic.h>
#include <GradientDiamond.h>
#include <GradientLinear.h>
#include <GradientRadial.h>
#include <GradientRadialFocus.h>
#include <ShapePrivate.h>

#include "include/core/SkBitmap.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "include/core/SkRegion.h"
#include "include/core/SkSurface.h"
// SPDX-SnippetEnd
#include "include/effects/SkRuntimeEffect.h"
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/Image.h"
#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/Recording.h"
#include "include/gpu/graphite/Surface.h"

#include <agg_color_rgba.h>
#include <agg_trans_affine.h>

#include "AlphaMask.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "ColorConversion.h"
// SPDX-SnippetEnd
#include "DrawState.h"
#include "ServerBitmap.h"
#include "GlobalSubpixelSettings.h"
#include "drawing_support.h"

#include "SkiaGpu.h"
#include "SkiaShaders.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "SkiaRasterBlend.h"
#include "include/core/SkPixmap.h"
// SPDX-SnippetEnd


static const pattern kR5SolidHigh = { { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0xff, 0xff } };
static const pattern kR5SolidLow = { { 0, 0, 0, 0, 0, 0, 0, 0 } };


static BRegion
region_of(const clipping_rect& rect)
{
	BRegion region;
	region.Set(rect);
	return region;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#6460: between the drawing calls and R5ThinLines


static BRegion
region_of_pixels(const r5_thin_pixels& pixels)
{
	BRegion region;
	for (int32 i = 0; i < pixels.count; i++)
		region.Include(pixels.rects[i].Rect());
	return region;
}


static SkIRect
pixel_rect(const clipping_rect& r)
{
	return SkIRect::MakeLTRB(r.left, r.top, r.right + 1, r.bottom + 1);
}


//!	A coordinate of a program can be anything; far out is outside.
static int32
line_unit(float coord)
{
	const float kFar = 1 << 20;
	if (!(coord > -kFar))
		return (int32)-kFar;
	return coord < kFar ? (int32)coord : (int32)kFar;
}


//!	From the first and the last unit to edges.
static r5_edges
line_units(float left, float top, float right, float bottom)
{
	return r5_edges(line_unit(left), line_unit(top), line_unit(right) + 1,
		line_unit(bottom) + 1);
}


static uint32
pack_color(const rgb_color& color)
{
	return ((uint32)color.red << 16) | ((uint32)color.green << 8)
		| color.blue;
}


static rgb_color
unpack_color(uint32 color)
{
	return (rgb_color){ (uint8)(color >> 16), (uint8)(color >> 8),
		(uint8)color, 255 };
}
// SPDX-SnippetEnd


static bool
same_pattern(const pattern& a, const pattern& b)
{
	return memcmp(a.data, b.data, 8) == 0;
}


static SkImageInfo
target_info(int32 width, int32 height)
{
	// Haiku's bytes, as they are: Skia never converts (part 4, "Straight
	// alpha in the image").
	return SkImageInfo::Make(width, height, kBGRA_8888_SkColorType,
		kPremul_SkAlphaType, nullptr);
}


struct ScopedProfile {
	ScopedProfile(int countKey, int timeKey)
		:
		fCountKey(countKey),
		fTimeKey(timeKey),
		fStart(SkiaGpu::Debug() ? system_time() : 0)
	{
	}

	~ScopedProfile()
	{
		if (fStart != 0) {
			SkiaGpu::Profile(fCountKey);
			SkiaGpu::Profile(fTimeKey, system_time() - fStart);
		}
	}

	int			fCountKey;
	int			fTimeKey;
	bigtime_t	fStart;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! A texture from CPU memory (counted for the step 5c profile).
static sk_sp<SkImage>
upload_texture(SkiaTarget* target, sk_sp<SkImage> image)
{
	// 7 Dec 2026 (Skia CPU): a raster target draws from the CPU image
	// itself; every caller hands over an image that owns its pixels
	if (target->IsRaster())
		return image;
	SkiaGpu::Profile(SkiaGpu::kCountUpload);
	bigtime_t start = SkiaGpu::Debug() ? system_time() : 0;
	sk_sp<SkImage> result = SkImages::TextureFromImage(target->Recorder(),
		image.get());
	if (start != 0)
		SkiaGpu::Profile(SkiaGpu::kTimeUpload, system_time() - start);
	// 4 Dec 2026: the texture and its staging copy stay until the run
	if (result != nullptr) {
		target->AddPendingBytes(image->width(), image->height());
		target->AddPendingBytes(image->width(), image->height());
	}
	return result;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	14 Dec 2026 (performance audit P1): the R5 shader in four sizes, put
	together from the pieces in SkiaShaders.h. blend_variant() picks the
	smallest one that reaches every branch the uniforms of a draw take.
*/
enum {
	kBlendFill		= 0,	// no special, no Painter sampling, no compOp
	kBlendBitmap	= 1,	// specials and Painter's sampling, no compOp
	kBlendLcd		= 2,	// subpixel text in the solid high colour
	kBlendAll		= 3,	// everything (compOps, the rest)
	kBlendCount
};


static SkString
blend_text(int variant)
{
	SkString text(kR5BlendHead);
	if (variant == kBlendLcd) {
		text.append(kR5BlendLcdSolid);
		text.append(kR5BlendMainOpen);
		text.append(kR5BlendMainLcd);
		text.append(kR5BlendMainLcdOnly);
		return text;
	}
	text.append(variant == kBlendAll ? kR5BlendCompOp : kR5BlendCompOpNone);
	text.append(kR5BlendPattern);
	text.append(variant == kBlendFill
		? kR5BlendSamplingNone : kR5BlendSampling);
	text.append(variant == kBlendFill ? kR5BlendSpecialNone : kR5BlendSpecial);
	text.append(variant == kBlendBitmap
		? kR5BlendPatternPixelNone : kR5BlendPatternPixel);
	text.append(kR5BlendColorsPixel);
	text.append(kR5BlendPixel);
	if (variant == kBlendAll)
		text.append(kR5BlendLcdAny);
	text.append(kR5BlendMainOpen);
	if (variant == kBlendAll)
		text.append(kR5BlendMainLcd);
	text.append(kR5BlendMainGrey);
	return text;
}


static sk_sp<SkRuntimeEffect>
blend_effect(int variant)
{
	struct Effects {
		sk_sp<SkRuntimeEffect> effect[kBlendCount];
	};
	// SkSL is only parsed here (no pipeline is compiled), so all four at once
	static const Effects sEffects = []() {
		static const char* const kNames[kBlendCount]
			= { "fill", "bitmap", "subpixel text", "all" };
		Effects effects;
		for (int i = 0; i < kBlendCount; i++) {
			SkRuntimeEffect::Result result
				= SkRuntimeEffect::MakeForShader(blend_text(i));
			if (!result.effect) {
				fprintf(stderr, "app_server: r5 blend shader (%s): %s\n",
					kNames[i], result.errorText.c_str());
			}
			effects.effect[i] = result.effect;
		}
		return effects;
	}();
	if (variant < 0 || variant >= kBlendCount)
		variant = kBlendAll;
	return sEffects.effect[variant];
}


/*!	The shader of blend_effect() for these uniforms (_Composite()): every
	branch blendPixel() takes with them is in it.
*/
static int
blend_variant(int mode, int alphaKind, int hasCover, int special,
	int sampling, bool useColors, bool solid, bool solidLow)
{
	if (hasCover == 2) {
		if (special == 0 && !useColors && solid && !solidLow
			&& (mode == B_OP_COPY || mode == B_OP_OVER))
			return kBlendLcd;
		return kBlendAll;
	}
	if (mode == B_OP_ALPHA && alphaKind >= 4)
		return kBlendAll;
	if (special == 0 && sampling == 0)
		return kBlendFill;
	if (special != 0 || useColors)
		return kBlendBitmap;
	return kBlendAll;
}
// SPDX-SnippetEnd


/*!	A colour written as it is: an SkPaint colour is premultiplied by Skia,
	which turns the colour of an alpha 0 pixel into black; Haiku keeps it.
*/
static sk_sp<SkRuntimeEffect>
color_effect()
{
	static const sk_sp<SkRuntimeEffect> sEffect = []() {
		SkRuntimeEffect::Result result = SkRuntimeEffect::MakeForShader(
			SkString("uniform float4 color;"
				"half4 main(float2 p) { return half4(color / 255.0); }"));
		return result.effect;
	}();
	return sEffect;
}


static sk_sp<SkShader>
color_shader(const rgb_color& color)
{
	sk_sp<SkRuntimeEffect> effect = color_effect();
	if (effect == nullptr)
		return nullptr;
	SkRuntimeShaderBuilder builder(effect);
	builder.uniform("color") = SkV4{ (float)color.red, (float)color.green,
		(float)color.blue, (float)color.alpha };
	return builder.makeShader();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	6 Dec 2026: a gradient written straight into the image, as the R5
	shader writes it at full coverage without reading the destination.
	over 0 (B_OP_COPY): every colour with alpha 255. over 1 (B_OP_OVER,
	drawn with kSrcOver): a colour with alpha 0 leaves the pixel alone,
	every other colour is written with alpha 255.
*/
static sk_sp<SkRuntimeEffect>
gradient_direct_effect()
{
	static const sk_sp<SkRuntimeEffect> sEffect = []() {
		SkRuntimeEffect::Result result = SkRuntimeEffect::MakeForShader(
			SkString("uniform shader colors;"
				"uniform int over;"
				"half4 main(float2 p) {"
				"  half4 c = colors.eval(p);"
				"  if (over != 0 && c.a <= 0.0) return half4(0);"
				"  return half4(c.rgb, 1);"
				"}"));
		if (!result.effect) {
			fprintf(stderr, "app_server: r5 direct gradient shader: %s\n",
				result.errorText.c_str());
		}
		return result.effect;
	}();
	return sEffect;
}
// SPDX-SnippetEnd


static sk_sp<SkRuntimeEffect>
gradient_effect()
{
	static const sk_sp<SkRuntimeEffect> sEffect = []() {
		SkRuntimeEffect::Result result
			= SkRuntimeEffect::MakeForShader(SkString(kR5GradientSkSL));
		if (!result.effect) {
			fprintf(stderr, "app_server: r5 gradient shader: %s\n",
				result.errorText.c_str());
		}
		return result.effect;
	}();
	return sEffect;
}


static bool sClassic = false;
static bool sLinearEdges = false;


/*static*/ void
SkiaPainter::SetLinearEdges(bool linear)
{
	sLinearEdges = linear;
}


/*static*/ void
SkiaPainter::SetClassic(bool classic)
{
	sClassic = classic;
}


static bool sHardwareBlend = true;


/*static*/ void
SkiaPainter::SetHardwareBlend(bool on)
{
	sHardwareBlend = on;
}


/*static*/ bool
SkiaPainter::Classic()
{
	return sClassic;
}


/*!	The text settings of an image: classic is linear coverage as AGG's;
	otherwise Skia's own contrast and gamma for clean grayscale text.
*/
static SkSurfaceProps
text_props()
{
	SkPixelGeometry geometry = gSubpixelOrderingRGB ? kRGB_H_SkPixelGeometry
		: kBGR_H_SkPixelGeometry;
	if (sClassic)
		return SkSurfaceProps(0, geometry, 0, 1);
	// step 5b: Skia's own text gamma (1.2) with a little more contrast than
	// its default 0.2, so light-hinted grayscale text at 9 to 12 points does
	// not go pale (judged on the side-by-side sheet, 16 Nov 2026)
	return SkSurfaceProps(0, geometry, 0.4f, 1.2f);
}


//	#pragma mark - SkiaTarget


//!	M13 step 2: Graphite is done with a window image (SkiaTarget::SetSurface).
static void
release_image(void* context)
{
	((SkiaImage*)context)->ReleaseReference();
}


// M13 step 4: a resized window's VkImage grows in steps of this many
// pixels (SkiaTarget::SetSurface())
static const int32 kImageStep = 64;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SkiaTarget::SkiaTarget(SkiaGpu* gpu, bool raster)
	:
	fGpu(raster ? NULL : gpu),
// SPDX-SnippetEnd
	fLock("skia target"),
	fRecorder(NULL),
	fScratchLcdRGB(true),
	fLeft(0),
	fTop(0),
	fWidth(0),
	fHeight(0),
	fRecorded(false),
	fFirstDraw(0),
	fHeldSince(0),
	fUploadPending(false),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fOpaque(false),
	fRaster(raster),
	fRasterBits(NULL)
	// SPDX-SnippetEnd
{
	if (fGpu != NULL)
		fRecorder = (skgpu::graphite::Recorder*)fGpu->NewRecorder();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaTarget::MakeRaster()
{
	if (fRaster)
		return;
	_DropSpare();
	fSurface.reset();
	fImage.Unset();
	fScratch.reset();
	fScratchLcd.reset();
	fTextures.clear();
	fTextureBytes = 0;
	fGradients.clear();
	fDamage.MakeEmpty();
	fRecorded = false;
	fPendingBytes = 0;
	fPendingPixels = 0;
	fRasterBits = NULL;
	fWidth = 0;
	fHeight = 0;
	// review of #4939, finding 7: a raster target records nothing; the
	// recorder goes after the run that may still hold its surfaces (a
	// left device's recorder was let go before, LeakGpu())
	if (fGpu != NULL && fRecorder != NULL)
		fGpu->DeleteRecorder(fRecorder);
	fRecorder = NULL;
	fRaster = true;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaTarget::SetGpu(SkiaGpu* gpu)
{
	if (gpu == NULL) {
		MakeRaster();
		fGpu = NULL;
		return;
	}
	fRaster = false;
	fRasterBits = NULL;
	fWidth = 0;
	fHeight = 0;
	fGpu = gpu;
	fRecorder = (skgpu::graphite::Recorder*)fGpu->NewRecorder();
}
// SPDX-SnippetEnd


void
SkiaTarget::LeakGpu()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (audit A3-1): a window that went raster keeps its CPU
	// surface; only its recorder belongs to the device
	if (fRaster) {
		fRecorder = NULL;
		return;
	}
	// SPDX-SnippetEnd
	// release() drops the pointer and does not unref. The device may
	// already be gone, or about to be left in place.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A11: the spare leaks with the rest
	(void)fSpareSurface.release();
	fSpare.Detach();
	// SPDX-SnippetEnd
	(void)fSurface.release();
	(void)fScratch.release();
	(void)fScratchLcd.release();
	fImage.Detach();
	fRecorder = NULL;
	fDamage.MakeEmpty();
	fRecorded = false;
	for (size_t i = 0; i < fTextures.size(); i++)
		(void)fTextures[i].image.release();
	fTextures.clear();
	fTextureBytes = 0;
	for (size_t i = 0; i < fGradients.size(); i++)
		(void)fGradients[i].image.release();
	fGradients.clear();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fPendingBytes = 0;
	// SPDX-SnippetEnd
}


SkiaTarget::~SkiaTarget()
{
	// The owner removed this target from SkiaGpu first.
	if (fGpu != NULL && fGpu->Abandoned()) {
		LeakGpu();
		return;
	}
	fTextures.clear();
	fTextureBytes = 0;
	fGradients.clear();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_DropSpare();
	// SPDX-SnippetEnd
	fSurface.reset();
	fScratch.reset();
	fScratchLcd.reset();
	if (fGpu != NULL && fRecorder != NULL)
		fGpu->DeleteRecorder(fRecorder);
	fRecorder = NULL;
}


SkCanvas*
SkiaTarget::Canvas() const
{
	return fSurface != nullptr ? fSurface->getCanvas() : NULL;
}


bool
SkiaTarget::SetSurface(int32 width, int32 height, int32 left, int32 top,
	const uint8* initialBits, uint32 bytesPerRow)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fRaster) {
		return _SetRasterSurface(width, height, left, top, initialBits,
			bytesPerRow);
	}
	// SPDX-SnippetEnd
	if (fRecorder == NULL)
		return false;
	if (fSurface != nullptr && width == fWidth && height == fHeight) {
		SetOrigin(left, top);
		return true;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// #5587: a new image
	ForgetKnown();
	// SPDX-SnippetEnd
	// the text settings (step 5b) for text drawn straight into the image
	SkSurfaceProps props = text_props();
	sk_sp<SkSurface> surface;
	BReference<SkiaImage> image;
	// M13 step 4: the window keeps its VkImage and surface
	bool reused = false;
	if (UsesSharedImage() && fSurface != nullptr && fImage.IsSet()
		&& fGpu != NULL && width <= fImage->AllocatedWidth()
		&& height <= fImage->AllocatedHeight()
		&& fImage->AllocatedWidth() - width < 2 * kImageStep
		&& fImage->AllocatedHeight() - height < 2 * kImageStep
		// only when the origin stays: a moved origin redraws the whole
		// image, which the compositor may still be reading for the old size
		&& initialBits == NULL && left == fLeft && top == fTop) {
		// M13 step 4 (5625U stick 3: a new VkImage per size took a run
		// from 47 us to 3.3 ms during a resize): a size that still fits
		// in the VkImage, with at most two steps to spare, gets a new
		// SkiaImage of that size on the same VkImage, and the surface
		// (which wraps all of the VkImage) stays
		image.SetTo(fGpu->ShareImage(fImage.Get(), width, height), true);
		if (image.IsSet()) {
			surface = fSurface;
			reused = true;
		}
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU perf round 1, A11: a moved origin cannot shift the pixels in
	// the VkImage the compositor still shows at the old place; it draws
	// into the spare instead, the VkImage of the size before, when no
	// window buffer and no compose frame holds it any more (only the
	// spare's reference and Graphite's, through the surface)
	bool moved = left != fLeft || top != fTop;
	bool fromSpare = false;
	if (!reused && moved && fSpare.IsSet() && UsesSharedImage()
		&& fGpu != NULL && fSpareSurface != nullptr
		&& fSpare->CountReferences() == 2
		&& width <= fSpare->AllocatedWidth()
		&& height <= fSpare->AllocatedHeight()
		&& fSpare->AllocatedWidth() - width < 2 * kImageStep
		&& fSpare->AllocatedHeight() - height < 2 * kImageStep) {
		image.SetTo(fGpu->ShareImage(fSpare.Get(), width, height), true);
		if (image.IsSet()) {
			surface = fSpareSurface;
			fromSpare = true;
			SkiaGpu::Profile(SkiaGpu::kCountImagesSpare);
		}
	}
	if (reused)
		SkiaGpu::Profile(SkiaGpu::kCountImagesInPlace);
	// the spare's surface is set up below as a new image is (cleared, the
	// old pixels copied at the new place: the origin moved), so nothing
	// is made for it
	if (fromSpare)
		reused = true;
	// SPDX-SnippetEnd
	if (reused) {
		// the image's pixels stay where the window's origin stays
	} else if (UsesSharedImage()) {
		// M13 step 2: an image the compositor samples. Graphite keeps a
		// reference until its last work with it is done (the release
		// proc, also called when the wrap fails).
		// M13 step 4: a resize (the window had an image) makes the VkImage
		// larger, up to the next 64-pixel step, so the next sizes fit.
		// The compositor counts the window's own size in its window
		// memory; a window that was never resized has no spare pixels.
		int32 allocatedWidth = width;
		int32 allocatedHeight = height;
		if (fImage.IsSet()) {
			allocatedWidth = (width + kImageStep - 1) / kImageStep
				* kImageStep;
			allocatedHeight = (height + kImageStep - 1) / kImageStep
				* kImageStep;
		}
		if (fGpu != NULL) {
			image.SetTo(fGpu->NewImage(width, height, allocatedWidth,
				allocatedHeight), true);
			if (!image.IsSet() && (allocatedWidth != width
					|| allocatedHeight != height)) {
				// the larger image may be over the device's limit
				image.SetTo(fGpu->NewImage(width, height), true);
			}
		}
		if (!image.IsSet())
			return false;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		SkiaGpu::Profile(SkiaGpu::kCountImagesNew);
		// SPDX-SnippetEnd
		image->AcquireReference();
		surface = SkSurfaces::WrapBackendTexture(fRecorder,
			*(const skgpu::graphite::BackendTexture*)image->Texture(),
			kBGRA_8888_SkColorType, nullptr, &props, &release_image,
			image.Get());
	} else {
		surface = SkSurfaces::RenderTarget(fRecorder,
			target_info(width, height), skgpu::Mipmapped::kNo, &props);
	}
	if (surface == nullptr)
		return false;

	SkCanvas* canvas = surface->getCanvas();
	// M13 step 4: the reused surface still has the old origin's matrix
	canvas->resetMatrix();
	if (reused && initialBits == NULL && left == fLeft && top == fTop) {
		// M13 step 4: the pixels stay in place; only what the old size
		// did not cover is set, transparent as a new image (the pixels
		// beyond the window's size are never shown)
		SkPaint clear;
		clear.setBlendMode(SkBlendMode::kSrc);
		clear.setColor(SK_ColorTRANSPARENT);
		if (width > fWidth) {
			canvas->drawIRect(SkIRect::MakeLTRB(fWidth, 0, width, height),
				clear);
		}
		if (height > fHeight) {
			canvas->drawIRect(SkIRect::MakeLTRB(0, fHeight,
				min_c(width, fWidth), height), clear);
		}
	} else {
		// keep what was drawn where the old and the new image overlap on
		// screen, as the compositor does with the buffers. M13 step 4: the
		// old window's size only; Graphite's snapshot is a copy, so it is
		// taken before a reused surface is cleared and drawn into.
		sk_sp<SkImage> old;
		if (fSurface != nullptr && fWidth > 0 && fHeight > 0) {
			old = fSurface->makeImageSnapshot(SkIRect::MakeWH(fWidth,
				fHeight));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (old != nullptr)
				AddPendingBytes(fWidth, fHeight);
			// SPDX-SnippetEnd
		}
		if (image.IsSet() && initialBits == NULL) {
			// a new image has no defined pixels: transparent, as the
			// compositor's new buffers are
			canvas->clear(SK_ColorTRANSPARENT);
		}
		if (initialBits != NULL) {
			SkPixmap pixmap(target_info(width, height), initialBits,
				bytesPerRow);
			surface->writePixels(pixmap, 0, 0);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// 4 Dec 2026: the staging copy stays until the run
			AddPendingBytes(width, height);
			// SPDX-SnippetEnd
		}
		if (old != nullptr) {
			SkPaint copy;
			copy.setBlendMode(SkBlendMode::kSrc);
			canvas->drawImage(old, (float)(fLeft - left), (float)(fTop - top),
				SkSamplingOptions(), &copy);
		}
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A11: after a moved origin the VkImage before becomes the spare
	// (the one taken from the spare is in use now); otherwise there is
	// no spare to keep
	if (moved && (!reused || fromSpare) && UsesSharedImage()
		&& fImage.IsSet() && fSurface != nullptr && SkiaGpu::SpareImages()) {
		fSpare.SetTo(fImage->Owner());
		fSpareSurface = fSurface;
		fSpareUsed = system_time();
	} else if (!moved)
		_DropSpare();
	// SPDX-SnippetEnd
	fSurface = surface;
	fImage = image;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU performance round 1, A11: the scratch surfaces are sized by the
	// area drawn, not the window (Scratch()), so a resize that keeps the
	// VkImage keeps them as well instead of making them again on the next
	// antialiased draw.
	if (!reused) {
		fScratch.reset();
		fScratchLcd.reset();
	}
	// SPDX-SnippetEnd
	fWidth = width;
	fHeight = height;
	fLeft = left;
	fTop = top;
	canvas->resetMatrix();
	canvas->translate((float)-fLeft, (float)-fTop);
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaTarget::_DropSpare()
{
	// the surface first: its release gives Graphite's reference back
	fSpareSurface.reset();
	fSpare.Unset();
}


void
SkiaTarget::DropStaleSpare()
{
	if (fSpare.IsSet() && system_time() - fSpareUsed > 1000000)
		_DropSpare();
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	7 Dec 2026 (Skia CPU): the surface of a raster target. A target that
	WrapsBits() draws into initialBits itself (the window buffer the
	compositor reads, a bitmap's memory); any other gets memory of its own,
	set up as SetSurface() sets up a GPU image.
*/
bool
SkiaTarget::_SetRasterSurface(int32 width, int32 height, int32 left,
	int32 top, const uint8* initialBits, uint32 bytesPerRow)
{
	bool wrap = WrapsBits() && initialBits != NULL;
	if (fSurface != nullptr && width == fWidth && height == fHeight
		&& (wrap ? initialBits == fRasterBits : fRasterBits == NULL)) {
		SetOrigin(left, top);
		return true;
	}
	// review of #4939, finding 3: a failed surface leaves none on memory
	// the caller is about to free (a window's old buffer); a surface of
	// the target's own memory stays
	if (width <= 0 || height <= 0) {
		if (fRasterBits != NULL)
			ReleaseSurface();
		return false;
	}
	SkSurfaceProps props = text_props();
	sk_sp<SkSurface> surface;
	if (wrap) {
		surface = SkSurfaces::WrapPixels(target_info(width, height),
			(void*)initialBits, bytesPerRow, &props);
	} else
		surface = SkSurfaces::Raster(target_info(width, height), 0, &props);
	if (surface == nullptr) {
		if (fRasterBits != NULL)
			ReleaseSurface();
		return false;
	}
	SkCanvas* canvas = surface->getCanvas();
	if (!wrap) {
		// as a new GPU image: transparent, then the bytes it starts
		// with, then what the old surface had where both overlap
		sk_sp<SkImage> old;
		if (fSurface != nullptr && fWidth > 0 && fHeight > 0)
			old = fSurface->makeImageSnapshot();
		canvas->clear(SK_ColorTRANSPARENT);
		if (initialBits != NULL) {
			SkPixmap pixmap(target_info(width, height), initialBits,
				bytesPerRow);
			surface->writePixels(pixmap, 0, 0);
		}
		if (old != nullptr) {
			SkPaint copy;
			copy.setBlendMode(SkBlendMode::kSrc);
			canvas->drawImage(old, (float)(fLeft - left), (float)(fTop - top),
				SkSamplingOptions(), &copy);
		}
	}
	fSurface = surface;
	fImage.Unset();
	fScratch.reset();
	fScratchLcd.reset();
	fRasterBits = wrap ? initialBits : NULL;
	fWidth = width;
	fHeight = height;
	fLeft = left;
	fTop = top;
	canvas->resetMatrix();
	canvas->translate((float)-fLeft, (float)-fTop);
	return true;
}
// SPDX-SnippetEnd


bool
SkiaTarget::Upload(const uint8* bits, uint32 bytesPerRow)
{
	if (fSurface == nullptr || bits == NULL)
		return false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ForgetKnown();
	// 7 Dec 2026 (Skia CPU): a raster surface on that very memory
	if (fRaster && bits == fRasterBits)
		return true;
	// SPDX-SnippetEnd
	SkPixmap pixmap(target_info(fWidth, fHeight), bits, bytesPerRow);
	fSurface->writePixels(pixmap, 0, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 4 Dec 2026: the staging copy stays until the run
	AddPendingBytes(fWidth, fHeight);
	// SPDX-SnippetEnd
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	#5587: under the lock, when a run takes this target's drawing: the
	image it belongs to. Two runs can be on their way, so each delivery
	brings its own.
*/
uint32
SkiaTarget::ImageUploads()
{
	BAutolock _(fKnownLock);
	return fUploads;
}


//!	The image changed otherwise, or a delivery did not come.
void
SkiaTarget::ForgetKnown()
{
	BAutolock _(fKnownLock);
	fKnownRows.Forget();
	fUploads++;
}


/*!	Under the lock, after a read point. \a delivered: its Finish()
	copied all that was drawn into the memory.
*/
void
SkiaTarget::SetUploadPending(bool delivered)
{
	fUploadPending = true;
	if (!delivered)
		ForgetKnown();
}
// SPDX-SnippetEnd


void
SkiaTarget::UploadIfPending()
{
	if (!fUploadPending)
		return;
	fUploadPending = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// GPU perf round 1, A14: the memory is still what the image holds.
	// The hashes are taken before the upload reads the memory: a write in
	// between makes the next look upload again, never skip.
	const uint8* memory;
	size_t rowBytes;
	int32 rows;
	std::vector<uint64> hashes;
	bool hashed = MemorySource(&memory, &rowBytes, &rows)
		&& MemoryRows::Read(memory, rowBytes, rows, hashes);
	if (hashed) {
		BAutolock _(fKnownLock);
		if (fKnownRows.Matches(hashes)) {
			SkiaGpu::Profile(SkiaGpu::kCountOffscreenUploadsSkipped);
			return;
		}
	}
	const uint8* bits;
	uint32 bytesPerRow;
	// Upload() forgets what was known
	if (UploadSource(&bits, &bytesPerRow) && Upload(bits, bytesPerRow)) {
		// the image holds these bytes now
		SkiaGpu::Profile(SkiaGpu::kCountOffscreenUploads);
		if (hashed) {
			BAutolock _(fKnownLock);
			fKnownRows.Set(hashes);
		}
	}
	// SPDX-SnippetEnd
}


void
SkiaTarget::SetOrigin(int32 left, int32 top)
{
	// the window moved with its image: what is still to be copied out
	// moved with it
	fDamage.OffsetBy(left - fLeft, top - fTop);
	fLeft = left;
	fTop = top;
	if (fSurface != nullptr) {
		SkCanvas* canvas = fSurface->getCanvas();
		canvas->resetMatrix();
		canvas->translate((float)-fLeft, (float)-fTop);
	}
	if (fScratch != nullptr) {
		SkCanvas* canvas = fScratch->getCanvas();
		canvas->resetMatrix();
		canvas->translate((float)-fLeft, (float)-fTop);
	}
	if (fScratchLcd != nullptr) {
		SkCanvas* canvas = fScratchLcd->getCanvas();
		canvas->resetMatrix();
		canvas->translate((float)-fLeft, (float)-fTop);
	}
}


void
SkiaTarget::ReleaseSurface()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fRasterBits = NULL;
	_DropSpare();
	// SPDX-SnippetEnd
	fSurface.reset();
	fImage.Unset();
	fScratch.reset();
	fScratchLcd.reset();
	fWidth = 0;
	fHeight = 0;
}


void
SkiaTarget::DropGpu()
{
	// SkiaGpu::Shutdown(), with its lock held (BLocker is recursive):
	// nothing of Graphite outlives the device. A lost device leaks
	// instead, which LeakGpu does; Shutdown does not call this then.
	if (fGpu != NULL && fGpu->Abandoned()) {
		LeakGpu();
		return;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (audit A3-1): a window that went raster keeps drawing
	// on the CPU; only its recorder goes with the device
	if (fRaster) {
		if (fGpu != NULL && fRecorder != NULL)
			fGpu->DeleteRecorder(fRecorder);
		fRecorder = NULL;
		return;
	}
	// A11: the spare goes with the device
	_DropSpare();
	// SPDX-SnippetEnd
	fSurface.reset();
	fImage.Unset();
	fScratch.reset();
	fScratchLcd.reset();
	fDamage.MakeEmpty();
	fRecorded = false;
	fTextures.clear();
	fTextureBytes = 0;
	fGradients.clear();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fPendingBytes = 0;
	// SPDX-SnippetEnd
	if (fGpu != NULL && fRecorder != NULL)
		fGpu->DeleteRecorder(fRecorder);
	fRecorder = NULL;
}


static const size_t kTextureCount = 64;
static const size_t kTextureBytes = 96 * 1024 * 1024;
static const int32 kTextureLargest = 64 * 1024 * 1024;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// GPU performance round 1, A8: a client bitmap whose bytes changed on this
// many draws in a row is "streaming" (a video, a browser page): it is
// uploaded without the hash, which only said "changed" again. Every
// kStreamProbe-th draw is hashed, and the draw after it too, so a bitmap
// that stopped changing is found and cached again. Every upload reads the
// current bytes, so no old picture is shown (#4684).
static const uint32 kStreamAfter = 3;
static const uint32 kStreamProbe = 16;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	6 Dec 2026 (audit A2-2, A4-8): a client bitmap is hashed in full on
	every lookup, at every size. The sample of 64 words for a bitmap over
	16 MiB showed the old texture for up to 31 draws after a change
	between those words; Painter always shows the current bytes. The hash
	reads each byte once. A changed picture is uploaded anyway, which
	reads the same bytes and copies them; an unchanged one saves that
	upload. A cheaper check (a sample, a hash on another thread while the
	old texture is drawn) shows old pixels, which is the bug.
// SPDX-SnippetEnd
*/


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
sk_sp<SkImage>
SkiaTarget::FindTexture(const void* id, const uint8* bits, int32 length,
	int32 width, int32 height, int32 bytesPerRow, int32 space, bool raw,
	uint32 generation, bool owned, bool* _hasFullHash, uint64* _fullHash,
	bool* _streaming)
{
	if (_hasFullHash != NULL)
		*_hasFullHash = false;
	if (_streaming != NULL)
		*_streaming = false;
	for (Texture& texture : fTextures) {
		if (texture.id != id || texture.width != width
			|| texture.height != height || texture.bytesPerRow != bytesPerRow
			|| texture.space != space || texture.raw != raw
			|| texture.length != length || texture.owned != owned)
			continue;
		if (texture.generation != generation)
			return nullptr;
		if (owned) {
			if (generation == 0)
				return nullptr;
		} else {
			if (texture.changed >= kStreamAfter
				&& texture.skipped < kStreamProbe - 1) {
				texture.skipped++;
				if (_streaming != NULL)
					*_streaming = true;
				return nullptr;
			}
			uint64 hash = bitmap_hash(bits, length);
			if (_hasFullHash != NULL && _fullHash != NULL) {
				*_hasFullHash = true;
				*_fullHash = hash;
			}
			if (texture.hashless || texture.hash != hash)
				return nullptr;
			texture.changed = 0;
		}
		texture.used = system_time();
		return texture.image;
	}
	return nullptr;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
sk_sp<SkImage>
SkiaTarget::ScratchImage(SkSurface* scratch, const SkIRect& rect)
{
	if (scratch == NULL)
		return nullptr;
	if (fRaster) {
		SkPixmap pixels;
		SkPixmap subset;
		if (scratch->peekPixels(&pixels)
			&& pixels.extractSubset(&subset, rect)) {
			return SkImages::RasterFromPixmap(subset, nullptr, nullptr);
		}
	}
	return scratch->makeImageSnapshot(rect);
}
// SPDX-SnippetEnd


/*!	M13 step 1: FillRectVerticalGradient() and _GradientShader() made and
	uploaded a new image of their colours on every draw. The colours are
	still computed (cheap); the same colours reuse the uploaded image.
	Compared byte for byte (a ramp is 1 KB, a column a few KB).
*/
sk_sp<SkImage>
SkiaTarget::GradientImage(const SkBitmap& colors)
{
	static const size_t kGradientCount = 32;
	static const size_t kGradientLargest = 64 * 1024;
	const uint8* bits = (const uint8*)colors.getPixels();
	size_t length = colors.computeByteSize();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (bits == NULL || (fRecorder == NULL && !fRaster)
		|| length > INT32_MAX)
		return nullptr;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint64 hash = bitmap_hash(bits, (int32)length);
	for (Gradient& gradient : fGradients) {
		if (gradient.hash == hash && gradient.width == colors.width()
	// SPDX-SnippetEnd
			&& gradient.height == colors.height()
			&& gradient.bits.size() == length
			&& memcmp(gradient.bits.data(), bits, length) == 0) {
			gradient.used = system_time();
			return gradient.image;
		}
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	sk_sp<SkImage> image = upload_texture(this, colors.asImage());
	// SPDX-SnippetEnd
	if (image == nullptr || length > kGradientLargest)
		return image;
	if (fGradients.size() >= kGradientCount) {
		size_t oldest = 0;
		for (size_t i = 1; i < fGradients.size(); i++) {
			if (fGradients[i].used < fGradients[oldest].used)
				oldest = i;
		}
		fGradients.erase(fGradients.begin() + oldest);
	}
	try {
		Gradient gradient;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		gradient.hash = hash;
		// SPDX-SnippetEnd
		gradient.bits.assign(bits, bits + length);
		gradient.width = colors.width();
		gradient.height = colors.height();
		gradient.image = image;
		gradient.used = system_time();
		fGradients.push_back(std::move(gradient));
	} catch (...) {
	}
	return image;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaTarget::KeepTexture(const void* id, const uint8* bits, int32 length,
	int32 width, int32 height, int32 bytesPerRow, int32 space, bool raw,
	uint32 generation, bool owned, const sk_sp<SkImage>& image,
	bool hasFullHash, uint64 fullHash, bool streaming)
{
	if (length <= 0 || length > kTextureLargest || image == nullptr)
		return;
	bool before = false;
	uint32 beforeChanged = 0;
	uint32 beforeSkipped = 0;
	bool beforeHashless = false;
	for (size_t i = 0; i < fTextures.size(); i++) {
		if (fTextures[i].id == id && fTextures[i].raw == raw) {
			before = !fTextures[i].owned && !owned;
			beforeChanged = fTextures[i].changed;
			beforeSkipped = fTextures[i].skipped;
			beforeHashless = fTextures[i].hashless;
			fTextureBytes -= fTextures[i].length;
			fTextures.erase(fTextures.begin() + i);
			break;
		}
	}
	while (!fTextures.empty() && (fTextures.size() >= kTextureCount
			|| fTextureBytes + length > kTextureBytes)) {
		size_t oldest = 0;
		for (size_t i = 1; i < fTextures.size(); i++) {
			if (fTextures[i].used < fTextures[oldest].used)
				oldest = i;
		}
		fTextureBytes -= fTextures[oldest].length;
		fTextures.erase(fTextures.begin() + oldest);
	}
	Texture texture;
	texture.id = id;
	texture.width = width;
	texture.height = height;
	texture.bytesPerRow = bytesPerRow;
	texture.space = space;
	texture.raw = raw;
	try {
		texture.length = length;
		texture.generation = generation;
		texture.owned = owned;
		if (owned) {
			texture.sample = 0;
			texture.hash = 0;
		} else {
			uint64 hash = 0;
			if (!streaming)
				hash = hasFullHash ? fullHash : bitmap_hash(bits, length);
			texture.sample = hash;
			texture.hash = hash;
		}
		texture.hashless = !owned && streaming;
		if (owned || !before) {
			texture.changed = 0;
			texture.skipped = 0;
		} else if (streaming) {
			texture.changed = beforeChanged;
			texture.skipped = beforeSkipped;
		} else {
			// A hash after hashless uploads compared with nothing: the
			// next draw is hashed too, to see whether the bytes still
			// change.
			texture.changed = beforeChanged + 1;
			texture.skipped = beforeHashless ? kStreamProbe - 1 : 0;
		}
		texture.lookups = 0;
		texture.image = image;
		texture.used = system_time();
		fTextureBytes += length;
		fTextures.push_back(std::move(texture));
	} catch (...) {
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	7 Dec 2026 (review of #4939, finding 8): every Skia CPU window made two
	full-window scratch surfaces (8 bytes a pixel, zeroed) for its first
	antialiased shape and its first line of LCD text, a decorator tab and a
	title. A raster scratch now covers the area drawn, and grows only when
	a larger area comes; Painter itself uses a small scanline buffer.
*/
SkSurface*
SkiaTarget::Scratch(bool lcd, const SkIRect& area)
{
	// 14 Dec 2026 (performance audit P15): a GPU scratch was a full-window
	// render target (8 MB at 1080p, each) for the first antialiased shape or
	// line of text; it now covers the area drawn too, grown in steps of 128
	// pixels so a few sizes cover most draws without a new texture each time
	if (!fRaster && fRecorder == NULL)
		return NULL;
	if (lcd && fScratchLcd != nullptr
		&& fScratchLcdRGB != gSubpixelOrderingRGB)
		fScratchLcd.reset();
	SkIRect need = area;
	if (fWidth <= 0 || fHeight <= 0
		|| !need.intersect(SkIRect::MakeXYWH(fLeft, fTop, fWidth, fHeight)))
		return NULL;
	sk_sp<SkSurface>& scratch = lcd ? fScratchLcd : fScratch;
	if (scratch == nullptr || scratch->width() < need.width()
		|| scratch->height() < need.height()) {
		int32 width = need.width();
		int32 height = need.height();
		if (scratch != nullptr) {
			width = max_c(width, scratch->width());
			height = max_c(height, scratch->height());
		}
		if (!fRaster) {
			width = min_c((width + 127) & ~127, max_c(fWidth, need.width()));
			height = min_c((height + 127) & ~127, max_c(fHeight, need.height()));
		}
		SkSurfaceProps props = text_props();
		// the old one goes first, so both are never in memory at once
		scratch.reset();
		if (fRaster) {
			scratch = SkSurfaces::Raster(target_info(width, height), 0, &props);
		} else {
			scratch = SkSurfaces::RenderTarget(fRecorder,
				target_info(width, height), skgpu::Mipmapped::kNo, &props);
		}
		if (scratch == nullptr)
			return NULL;
		if (lcd)
			fScratchLcdRGB = gSubpixelOrderingRGB;
	}
	(lcd ? fScratchLcdOrigin : fScratchOrigin)
		= SkIPoint::Make(need.fLeft, need.fTop);
	SkCanvas* canvas = scratch->getCanvas();
	canvas->resetMatrix();
	canvas->translate((float)-need.fLeft, (float)-need.fTop);
	return scratch.get();
}


SkIRect
SkiaTarget::ScratchRect(const SkSurface* scratch, const SkIRect& screen) const
{
	if (scratch != NULL) {
		const SkIPoint& origin = scratch == fScratchLcd.get()
			? fScratchLcdOrigin : fScratchOrigin;
		return screen.makeOffset(-origin.fX, -origin.fY);
	}
	return screen.makeOffset(-fLeft, -fTop);
}
// SPDX-SnippetEnd


void
SkiaTarget::AddDamage(const BRegion& screen)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (Skia CPU): the engine reports a raster draw at once
	if (fRaster)
		return;
	// SPDX-SnippetEnd
	fDamage.Include(&screen);
	MarkDrawn();
}


void
SkiaTarget::AddDamage(const BRect& screen)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fRaster)
		return;
	// SPDX-SnippetEnd
	fDamage.Include(screen);
	MarkDrawn();
}


void
SkiaTarget::MarkDrawn()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fRaster)
		return;
	// SPDX-SnippetEnd
	if (!fRecorded)
		fFirstDraw = system_time();
	fRecorded = true;
}


void
SkiaTarget::SetHeld(bool held)
{
	if (!held)
		fHeldSince = 0;
	else if (fHeldSince == 0)
		fHeldSince = system_time();
}


bool
SkiaTarget::Held(bigtime_t now) const
{
	// a program that never ends its update does not stop the screen:
	// after 100 ms its drawing goes as it is
	return fHeldSince != 0 && now - fHeldSince < 100000;
}


std::unique_ptr<skgpu::graphite::Recording>
SkiaTarget::Snap(BRegion& screenDamage, bigtime_t* _firstDraw)
{
	screenDamage = fDamage;
	fDamage.MakeEmpty();
	if (_firstDraw != NULL)
		*_firstDraw = fFirstDraw;
	fRecorded = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 4 Dec 2026: what was drawn so far goes into this run
	SkiaGpu::Profile(SkiaGpu::kCountPendingBytes, (int64)fPendingBytes);
	SkiaGpu::Profile(SkiaGpu::kCountPendingPixels, fPendingPixels);
	fPendingBytes = 0;
	fPendingPixels = 0;
	fThrottleOff = false;
	// SPDX-SnippetEnd
	if (fRecorder == NULL)
		return nullptr;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026 (audit A4-9): what this window holds, for gpu_debug
	if (SkiaGpu::Debug()) {
		SkiaGpu::Profile(SkiaGpu::kCountRecorderBytes,
			(int64)fRecorder->currentBudgetedBytes());
		int64 scratch = 0;
		if (fScratch != nullptr)
			scratch += (int64)fScratch->width() * fScratch->height() * 4;
		if (fScratchLcd != nullptr)
			scratch += (int64)fScratchLcd->width() * fScratchLcd->height() * 4;
		SkiaGpu::Profile(SkiaGpu::kCountScratchBytes, scratch);
	}
	// SPDX-SnippetEnd
	return fRecorder->snap();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaTarget::AddPendingBytes(int32 width, int32 height)
{
	if (width > 0 && height > 0 && !fRaster)
		fPendingBytes += (size_t)width * (size_t)height * 4;
}


void
SkiaTarget::AddPendingPixels(int32 width, int32 height)
{
	if (width > 0 && height > 0 && !fRaster)
		fPendingPixels += (int64)width * height;
}
// SPDX-SnippetEnd


//	#pragma mark - SkiaPainter




SkiaPainter::SkiaPainter()
	:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fTarget(NULL),
	fScaled(false),
	fClippingCount(0),
	fBitmapPlace(NULL),
	fSubpixelPrecise(false),
	fIdentityTransform(true),
	fPenSize(1.0f),
	fClippingRegion(NULL),
	fLogicalClipping(NULL),
	fDrawingMode(B_OP_COPY),
	fAlphaSrcMode(B_PIXEL_ALPHA),
	fAlphaFncMode(B_ALPHA_OVERLAY),
	fLineCapMode(B_BUTT_CAP),
	fLineJoinMode(B_MITER_JOIN),
	fMiterLimit(B_DEFAULT_MITER_LIMIT),
	fFillRule(B_NONZERO),
	fPattern(kR5SolidHigh),
	fPatternX(0),
	fPatternY(0),
	fRendererX(0),
	fRendererY(0),
	fAntialiasText(true),
	fHasAlphaMask(false),
	fAlphaMask(NULL),
	fCachedMask(NULL),
	fCachedMaskTarget(NULL),
	fCachedMaskX(0),
	fCachedMaskY(0),
	fCachedMaskOrigin(0, 0),
	fCachedMaskSize(0),
	fCachedMaskOutside(0),
	fCachedMaskInverted(false),
	fCachedMaskClipped(false),
	fCachedMaskBounds(SkIRect::MakeEmpty()),
	fCachedMaskGeneration(0)
{
	fHighColor = (rgb_color){ 0, 0, 0, 255 };
	fLowColor = (rgb_color){ 255, 255, 255, 255 };
}
// SPDX-SnippetEnd


SkiaPainter::~SkiaPainter()
{
}


void
SkiaPainter::SetTarget(SkiaTarget* target)
{
	if (fTarget != target) {
		fCachedMask.Unset();
		fCachedMaskTarget = NULL;
		fCachedMaskSize = 0;
		fCachedMaskBounds = SkIRect::MakeEmpty();
		fCachedMaskShader.reset();
	}
	fTarget = target;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	ForgetLines();
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::LeakGpu()
{
	(void)fCachedMaskShader.release();
	SkiaTarget* target = fTarget;
	fTarget = NULL;
	SetTarget(target);
}
// SPDX-SnippetEnd


void
SkiaPainter::SetDrawState(const DrawState* state, int32 xOffset,
	int32 yOffset)
{
	// Painter::SetDrawState()
	SetTransform(state->CombinedTransform(), xOffset, yOffset);
	fPenSize = state->PenSize();
	SetFont(state);
	fSubpixelPrecise = state->SubPixelPrecise();
	// part 4, "Alpha masks": the mask itself is drawn by Skia in the GPU
	// mode (AlphaMask.cpp, skia_offscreen_engine()); here it only limits
	// the coverage, as Painter's masked scanline does
	AlphaMask* mask = state->GetAlphaMask();
	BPoint maskOrigin = state->Origin();
	if (mask != fCachedMask.Get() || xOffset != fCachedMaskX
		|| yOffset != fCachedMaskY || maskOrigin != fCachedMaskOrigin) {
		fCachedMask.Unset();
		fCachedMaskTarget = NULL;
		fCachedMaskOrigin = maskOrigin;
		fCachedMaskSize = 0;
		fCachedMaskBounds = SkIRect::MakeEmpty();
		fCachedMaskShader.reset();
	}
	fAlphaMask = mask;
	fHasAlphaMask = fAlphaMask != NULL;
	fDrawingMode = state->GetDrawingMode();
	fAlphaSrcMode = state->AlphaSrcMode();
	fAlphaFncMode = state->AlphaFncMode();
	fPattern = state->GetPattern().GetPattern();
	fPatternX = xOffset;
	fPatternY = yOffset;
	fLineCapMode = state->LineCapMode();
	fLineJoinMode = state->LineJoinMode();
	fMiterLimit = state->MiterLimit();
	fFillRule = state->FillRule();
	fHighColor = state->HighColor();
	fLowColor = state->LowColor();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::ConstrainClipping(const BRegion* region)
{
	fLogicalClipping = region;
	fClippingRegion = region;
	if (fScaled && region != NULL) {
		fLogicalCopy = *region;
		fRealClipping = fLogicalCopy;
		fMap.ToReal(fRealClipping);
		fClippingRegion = &fRealClipping;
	}
	// a clipping of its own, until SetLineClipping() names a known one
	fClippingCount++;
	fLines.SetClipping(~fClippingCount, 0);
}


/*!	The clipping just set belongs to \a view; \a clipping stands for what the
	program clips it to, without what has to be drawn again.
*/
void
SkiaPainter::SetLineClipping(const void* view, uint64 clipping)
{
	fLines.SetClipping((uint64)(addr_t)view, clipping);
}


//!	An update starts: \a dirty, in units, is drawn again from its background.
void
SkiaPainter::StartDrawing(const BRegion& dirty)
{
	if (!RemembersLines())
		return;
	BRegion real(dirty);
	fMap.ToReal(real);
	fLines.ForgetLines();
	fLines.RemovePainted(real);
}


//!	The pixels are others now.
void
SkiaPainter::ForgetLines()
{
	fLines.SetMap(fMap);
}


//!	A line that comes later in the same line array.
void
SkiaPainter::AnnounceLine(BPoint a, BPoint b)
{
	if (!_EvenLines() || fSubpixelPrecise || fPenSize != 1.0f)
		return;
	_Align(&a, false);
	_Align(&b, false);
	if (a.x == b.x || a.y == b.y) {
		fLines.Announce(line_units(min_c(a.x, b.x), min_c(a.y, b.y),
			max_c(a.x, b.x), max_c(a.y, b.y)));
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::SetMap(const r5_scale_map& map)
{
	if (map == fMap)
		return;
	bool wasScaled = fScaled;
	fMap = map;
	fScaled = !map.IsIdentity();
	fLines.SetMap(map);
	if (fLogicalClipping == NULL || (!fScaled && !wasScaled))
		return;
	// the caller's region may be gone by now: only the copy is read. The
	// clipping comes again before the next drawing call; without a copy
	// nothing is drawn until then.
	if (!wasScaled) {
		fClippingRegion = NULL;
		fLogicalClipping = NULL;
		return;
	}
	fLogicalClipping = &fLogicalCopy;
	fClippingRegion = &fLogicalCopy;
	if (fScaled) {
		fRealClipping = fLogicalCopy;
		fMap.ToReal(fRealClipping);
		fClippingRegion = &fRealClipping;
	}
}
// SPDX-SnippetEnd


void
SkiaPainter::SetTransform(BAffineTransform transform, int32 xOffset,
	int32 yOffset)
{
	// Painter::SetTransform(): translate(-offset), the transform,
	// translate(offset)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fIdentityTransform = transform.IsIdentity();
// SPDX-SnippetEnd
	if (fIdentityTransform) {
		fTransform.Reset();
		return;
	}
	// the same agg::trans_affine as Painter, so the numbers are its own
	agg::trans_affine combined = agg::trans_affine_translation(-xOffset,
		-yOffset);
	combined *= agg::trans_affine(transform.sx, transform.shy, transform.shx,
		transform.sy, transform.tx, transform.ty);
	combined *= agg::trans_affine_translation(xOffset, yOffset);
	// the scale of the screen is not in it: _Matrix() has it outermost
	double m[6];
	combined.store_to(m);
	fTransform = BAffineTransform(m[0], m[1], m[2], m[3], m[4], m[5]);
}


void
SkiaPainter::SetStrokeMode(cap_mode cap, join_mode join, float miterLimit)
{
	fLineCapMode = cap;
	fLineJoinMode = join;
	fMiterLimit = miterLimit;
}


void
SkiaPainter::SetBlendingMode(source_alpha src, alpha_function fnc)
{
	fAlphaSrcMode = src;
	fAlphaFncMode = fnc;
}


void
SkiaPainter::SetFont(const ServerFont& font)
{
	fFont = font;
	fAntialiasText = (font.Flags() & B_DISABLE_ANTIALIASING) == 0;
}


void
SkiaPainter::SetFont(const DrawState* state)
{
	fFont = state->Font();
	fAntialiasText = !state->ForceFontAliasing()
		&& (state->Font().Flags() & B_DISABLE_ANTIALIASING) == 0;
}


void
SkiaPainter::SetRendererOffset(int32 x, int32 y)
{
	fRendererX = x;
	fRendererY = y;
}


//	#pragma mark - geometry (Painter.h, Painter.cpp)


float
SkiaPainter::_Align(float coord, bool round, bool centerOffset) const
{
	if (round)
		coord = (int32)coord;
	if (centerOffset)
		coord += 0.5;
	return coord;
}


void
SkiaPainter::_Align(BPoint* point, bool centerOffset) const
{
	_Align(point, !fSubpixelPrecise, centerOffset);
}


void
SkiaPainter::_Align(BPoint* point, bool round, bool centerOffset) const
{
	point->x = _Align(point->x, round, centerOffset);
	point->y = _Align(point->y, round, centerOffset);
}


BRect
SkiaPainter::_Clipped(const BRect& rect) const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (rect.IsValid() && fLogicalClipping != NULL)
		return BRect(rect & fLogicalClipping->Frame());
// SPDX-SnippetEnd
	return BRect(rect);
}


BRect
SkiaPainter::_TransformBounds(const BRect& rect) const
{
	if (fIdentityTransform)
		return rect;
	// Transformable::TransformBounds(): the box around the four corners
	BPoint corners[4] = { rect.LeftTop(), rect.RightTop(), rect.LeftBottom(),
		rect.RightBottom() };
	fTransform.Apply(corners, 4);
	BRect bounds(corners[0], corners[0]);
	for (int i = 1; i < 4; i++) {
		bounds.left = min_c(bounds.left, corners[i].x);
		bounds.top = min_c(bounds.top, corners[i].y);
		bounds.right = max_c(bounds.right, corners[i].x);
		bounds.bottom = max_c(bounds.bottom, corners[i].y);
	}
	return bounds;
}


SkMatrix
SkiaPainter::_Matrix() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fScaled) {
		// the scale of the screen is the outermost matrix
		SkMatrix real = SkMatrix::MakeAll(fMap.scale, 0, fMap.ExactX(0),
			0, fMap.scale, fMap.ExactY(0), 0, 0, 1);
		if (!fIdentityTransform) {
			real.preConcat(SkMatrix::MakeAll(fTransform.sx, fTransform.shx,
				fTransform.tx, fTransform.shy, fTransform.sy, fTransform.ty,
				0, 0, 1));
		}
		return real;
	}
// SPDX-SnippetEnd
	if (fIdentityTransform)
		return SkMatrix::I();
	return SkMatrix::MakeAll(fTransform.sx, fTransform.shx, fTransform.tx,
		fTransform.shy, fTransform.sy, fTransform.ty, 0, 0, 1);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::DamageToReal(BRegion& region) const
{
	if (!fScaled)
		return;
	// a line may lie anywhere in its unit, and gives pixels to its neighbours
	const int32 reach = fMap.IsFractional() ? 3 : 1;
	BRegion real;
	for (int32 i = 0; i < region.CountRects(); i++) {
		clipping_rect r = fMap.ToReal(region.RectAtInt(i));
		r.left -= reach;
		r.top -= reach;
		r.right += reach;
		r.bottom += reach;
		real.Include(r);
	}
	// FillRegion() is not limited by the clipping; the interface keeps all
	// of it inside the buffer
	region = real;
}
// SPDX-SnippetEnd


//!	A rectangle of whole logical units as pixels.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SkIRect
SkiaPainter::_ToReal(const SkIRect& rect) const
{
	return SkIRect::MakeLTRB(fMap.EdgeX(rect.fLeft), fMap.EdgeY(rect.fTop),
		fMap.EdgeX(rect.fRight), fMap.EdgeY(rect.fBottom));
}
// SPDX-SnippetEnd


/*!	The same for edges (right and bottom are edges, not the last unit). What
	is not empty has at least one pixel.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SkRect
SkiaPainter::_ToReal(float left, float top, float right, float bottom) const
{
	int32 l = fMap.EdgeX(left);
	int32 t = fMap.EdgeY(top);
	int32 r = fMap.EdgeX(right);
	int32 b = fMap.EdgeY(bottom);
	if (r <= l && right > left)
		r = l + 1;
	if (b <= t && bottom > top)
		b = t + 1;
	return SkRect::MakeLTRB(l, t, r, b);
}
// SPDX-SnippetEnd


//!	The pen in whole pixels.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
float
SkiaPainter::_RealPen() const
{
	return max_c(1.0f, floorf(fPenSize * fMap.scale + 0.5f));
}
// SPDX-SnippetEnd


/*!	The middle of the pen at an aligned point: the pen's left top edge lies
	on a whole pixel, where the edge of a filled rectangle there lies.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BPoint
SkiaPainter::_RealPenPoint(BPoint point) const
{
	float half = _RealPen() / 2;
	return BPoint(fMap.EdgeX(point.x - fPenSize / 2) + half,
		fMap.EdgeY(point.y - fPenSize / 2) + half);
}
// SPDX-SnippetEnd


BRect
SkiaPainter::AlignRect(BRect rect) const
{
	rect.left = floorf(rect.left);
	rect.top = floorf(rect.top);
	if (fSubpixelPrecise) {
		rect.right = ceilf(rect.right);
		rect.bottom = ceilf(rect.bottom);
	} else {
		rect.right = floorf(rect.right);
		rect.bottom = floorf(rect.bottom);
	}
	return rect;
}


BRect
SkiaPainter::ClipRect(BRect rect) const
{
	rect.left = floorf(rect.left);
	rect.top = floorf(rect.top);
	rect.right = ceilf(rect.right);
	rect.bottom = ceilf(rect.bottom);
	return _Clipped(rect);
}


BRect
SkiaPainter::TransformAndClipRect(BRect rect) const
{
	rect.left = floorf(rect.left);
	rect.top = floorf(rect.top);
	rect.right = ceilf(rect.right);
	rect.bottom = ceilf(rect.bottom);
	return _Clipped(_TransformBounds(rect));
}


BRect
SkiaPainter::AlignAndClipRect(BRect rect) const
{
	return _Clipped(AlignRect(rect));
}


BRect
SkiaPainter::TransformAlignAndClipRect(BRect rect) const
{
	return _Clipped(_TransformBounds(AlignRect(rect)));
}


void
SkiaPainter::AlignEllipseRect(BRect* rect, bool filled) const
{
	if (!fSubpixelPrecise) {
		align_rect_to_pixels(rect);
		rect->right++;
		rect->bottom++;
		if (!filled && fmodf(fPenSize, 2.0) != 0.0)
			rect->InsetBy(0.5, 0.5);
	}
}


BRect
SkiaPainter::Bounds() const
{
	if (fTarget == NULL)
		return BRect(0, 0, -1, -1);
	return BRect(fTarget->Left(), fTarget->Top(),
		fTarget->Left() + fTarget->Width() - 1,
		fTarget->Top() + fTarget->Height() - 1);
}


//	#pragma mark - the composite


void
SkiaPainter::_ClipRects(const SkIRect& bounds, BRegion& _rects) const
{
	_rects.MakeEmpty();
	if (fClippingRegion == NULL)
		return;
	_rects.Set(clipping_rect{ bounds.fLeft, bounds.fTop, bounds.fRight - 1,
		bounds.fBottom - 1 });
	_rects.IntersectWith(fClippingRegion);
}


/*!	Draws the R5 shader over bounds (screen pixels), inside the clipping
	region, with the coverage image (NULL: full coverage) and the source.
*/
bool
SkiaPainter::_Composite(const SkIRect& _bounds, const sk_sp<SkImage>& coverage,
	const Source& source)
{
	if (fTarget == NULL || !fTarget->HasSurface())
		return false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 14 Dec 2026 (performance audit P1): the smallest of the four shaders
	// that has every branch these uniforms take
	bool solidHigh = source.forceSolidHigh || same_pattern(fPattern,
		kR5SolidHigh);
	bool solidLow = !source.forceSolidHigh && same_pattern(fPattern,
		kR5SolidLow);
	int alphaKind = _AlphaKind();
	int hasCover = coverage == nullptr ? 0 : source.lcd ? 2 : 1;
	sk_sp<SkRuntimeEffect> effect = blend_effect(blend_variant(
		(int)fDrawingMode, alphaKind, hasCover, source.special,
		source.sampling, source.useColors, solidHigh || solidLow, solidLow));
	// SPDX-SnippetEnd
	if (effect == nullptr)
		return false;

	SkIRect surfaceBounds = SkIRect::MakeXYWH(fTarget->Left(),
		fTarget->Top(), fTarget->Width(), fTarget->Height());
	// the coverage image was taken at the caller's bounds (review)
	SkIPoint coverageOrigin = SkIPoint::Make(_bounds.fLeft, _bounds.fTop);
	SkIRect bounds = _bounds;
	if (!bounds.intersect(surfaceBounds))
		return false;
	BRegion rects;
	_ClipRects(bounds, rects);
	if (rects.CountRects() == 0)
		return false;
	// only what is drawn needs the copy of the destination
	clipping_rect frame = rects.FrameInt();
	bounds = SkIRect::MakeLTRB(frame.left, frame.top, frame.right + 1,
		frame.bottom + 1);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026: a mask that could not be made (no memory) draws nothing,
	// not the whole shape unmasked
	sk_sp<SkShader> mask = fHasAlphaMask ? _MaskShader(bounds) : nullptr;
	if (fHasAlphaMask && mask == nullptr)
		return false;

	// 7 Dec 2026 (Skia CPU): a raster target blends in C++ (Painter's own
	// scaled bitmap sampling stays with the shader)
	if (fTarget->IsRaster() && source.sampling == 0
		&& _RasterComposite(bounds, coverageOrigin, coverage, mask, source,
			rects)) {
		SkiaGpu::Profile(SkiaGpu::kCountComposite);
		fTarget->AddDamage(rects);
		return true;
	}

	SkMatrix at = SkMatrix::Translate((float)bounds.fLeft,
		(float)bounds.fTop);
	SkSamplingOptions nearest(SkFilterMode::kNearest);
	sk_sp<SkShader> none = SkShaders::Color(SK_ColorTRANSPARENT);

	SkRuntimeShaderBuilder builder(effect);
	// 6 Dec 2026: the copy of the destination (a GPU image of the drawn
	// bounds, the whole window for a full-window fill) only when the R5
	// shader's result depends on it: an edge, a mask, or a mode that mixes
	if (coverage != nullptr || mask != nullptr || _ReadsDestination(source)) {
		SkSurface* surface = fTarget->Surface();
		sk_sp<SkImage> dst = surface->makeImageSnapshot(bounds.makeOffset(
			-fTarget->Left(), -fTarget->Top()));
		if (dst == nullptr)
			return false;
		// GPU perf round 1, A5: how many of these copies a destination
		// read would save, on glass (not opaque) and opaque targets
		SkiaGpu::Profile(fTarget->IsOpaque() ? SkiaGpu::kCountSnapshotOpaque
			: SkiaGpu::kCountSnapshotGlass);
		fTarget->AddPendingBytes(bounds.width(), bounds.height());
		builder.child("dstImage") = dst->makeShader(SkTileMode::kClamp,
			SkTileMode::kClamp, nearest, &at);
	} else {
		// no copy, but the same pixels to draw: counted as pending work, so
		// the #4917 wait still ends a run after about PendingLimit() of
		// pixels (without it one run took tens of thousands of full-window
		// gradients, minutes on Lavapipe, and memory grew without bound)
		fTarget->AddPendingBytes(bounds.width(), bounds.height());
		SkiaGpu::Profile(SkiaGpu::kCountDirect);
		builder.child("dstImage") = none;
	}
	// SPDX-SnippetEnd
	if (coverage != nullptr) {
		SkMatrix coverAt = SkMatrix::Translate((float)coverageOrigin.fX,
			(float)coverageOrigin.fY);
		builder.child("coverImage") = coverage->makeShader(SkTileMode::kDecal,
			SkTileMode::kDecal, nearest, &coverAt);
	} else
		builder.child("coverImage") = none;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// review of #4939, finding 9: a raster gradient that the C++ blend did
	// not draw gets its shader now
	sk_sp<SkShader> colors = source.colors;
	if (colors == nullptr && source.cpuGradient != nullptr
		&& source.gradient != NULL) {
		bool ok = false;
		colors = _GradientShader(*source.gradient, &ok, NULL, NULL);
		if (!ok)
			return false;
	}
	builder.child("srcColors") = colors != nullptr ? colors : none;
	// SPDX-SnippetEnd
	builder.child("maskImage") = mask != nullptr ? mask : none;

	builder.uniform("mode") = (int)fDrawingMode;
	builder.uniform("alphaKind") = alphaKind;
	builder.uniform("solid") = (solidHigh || solidLow) ? 1 : 0;
	builder.uniform("solidLow") = solidLow ? 1 : 0;
	builder.uniform("useColors") = source.useColors ? 1 : 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	builder.uniform("hasCover") = hasCover;
	// SPDX-SnippetEnd
	builder.uniform("hasMask") = mask != nullptr ? 1 : 0;
	builder.uniform("special") = source.special;
	builder.uniform("blendAlpha") = source.blendAlpha;
	rgb_color high = source.special == kSpecialBlendLine32
		? source.specialColor : fHighColor;
	builder.uniform("high") = SkV4{ (float)high.red, (float)high.green,
		(float)high.blue, (float)high.alpha };
	builder.uniform("low") = SkV4{ (float)fLowColor.red,
		(float)fLowColor.green, (float)fLowColor.blue,
		(float)fLowColor.alpha };
	const uint8* bits = fPattern.data;
	builder.uniform("pat0") = SkV4{ (float)bits[0], (float)bits[1],
		(float)bits[2], (float)bits[3] };
	builder.uniform("pat1") = SkV4{ (float)bits[4], (float)bits[5],
		(float)bits[6], (float)bits[7] };
	// PatternHandler::SetOffsets() keeps them as uint16; only & 7 counts
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	int32 patternX = fScaled ? fMap.EdgeX(fPatternX) : fPatternX;
	int32 patternY = fScaled ? fMap.EdgeY(fPatternY) : fPatternY;
	builder.uniform("patOffset") = SkV2{ (float)(patternX & 7),
		(float)(patternY & 7) };
// SPDX-SnippetEnd
	builder.uniform("sampling") = source.sampling;
	// step 5b; text keeps Skia's own text contrast and gamma instead
	builder.uniform("linear") = !sClassic && !source.text ? 1 : 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	builder.uniform("glass") = fTarget->IsGlass() ? 1 : 0;
	// SPDX-SnippetEnd
	builder.uniform("destOrigin") = SkV2{ source.destOrigin[0],
		source.destOrigin[1] };
	builder.uniform("srcSize") = SkV2{ source.srcSize[0], source.srcSize[1] };
	builder.uniform("bscale") = SkV2{ source.scale[0], source.scale[1] };
	builder.uniform("srcShift") = SkV2{ source.srcShift[0],
		source.srcShift[1] };
	const uint32 magicValue = B_TRANSPARENT_MAGIC_RGBA32;
	const uint8* magic = (const uint8*)&magicValue;
	builder.uniform("magic") = SkV4{ (float)magic[0], (float)magic[1],
		(float)magic[2], (float)magic[3] };

	sk_sp<SkShader> shader = builder.makeShader();
	if (shader == nullptr)
		return false;
	SkPaint paint;
	paint.setShader(shader);
	paint.setBlendMode(SkBlendMode::kSrc);
	paint.setAntiAlias(false);
	SkiaGpu::Profile(SkiaGpu::kCountComposite);
	if (coverage != nullptr)
		SkiaGpu::Profile(SkiaGpu::kCountCoverage);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SkCanvas* canvas = fTarget->Canvas();
	for (int32 i = 0; i < rects.CountRects(); i++) {
		clipping_rect r = rects.RectAtInt(i);
		canvas->drawIRect(SkIRect::MakeLTRB(r.left, r.top, r.right + 1,
			r.bottom + 1), paint);
		// 6 Dec 2026 (audit A4-5): work for the next run, not memory
		fTarget->AddPendingPixels(r.right - r.left + 1, r.bottom - r.top + 1);
	}
	fTarget->AddDamage(rects);
	return true;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	6 Dec 2026: whether the R5 shader reads the destination for this
	source at full coverage without a mask (the R5 shader, blendPixel()).
	B_OP_COPY writes the pattern's colour, the gradient's or the bitmap's
	colour with alpha 255 (or the colour as it is), whatever was there.
	B_OP_OVER does the same for the solid high colour and for colours that
	all have alpha 255; a colour with alpha 0 keeps the pixel. kSpecialCopy32
	copies the texel. Every other mode and special mixes with the pixel.
*/
bool
SkiaPainter::_ReadsDestination(const Source& source) const
{
	if (source.special == kSpecialCopy32)
		return false;
	if (source.special != kSpecialNone)
		return true;
	if (fDrawingMode == B_OP_COPY)
		return false;
	if (fDrawingMode == B_OP_OVER) {
		if (source.useColors)
			return !source.opaque;
		return !source.forceSolidHigh && !same_pattern(fPattern, kR5SolidHigh);
	}
	return true;
}


/*!	6 Dec 2026 (the #4917 follow-up): a gradient in B_OP_COPY or B_OP_OVER,
	without a mask and without a transform, drawn straight into the image,
	without the copy of the destination that _Composite() takes. At full
	coverage the R5 shader writes the gradient's colour with alpha 255 there
	(B_OP_OVER: not where the colour's alpha is 0), which gradient_direct_
	effect() does. edges: draw() covers part of the pixels at the shape's
	edge; there the R5 shader blends the colour over the pixel by the
	coverage, which is Skia's kSrcOver of that opaque colour on an opaque
	image, the rule _DirectColor() follows for one colour (and, as there,
	not with the linear-light edges of step 5b). Returns false when the R5
	shader has to draw it; true when it is drawn, or when the gradient has
	no colours (nothing is drawn, as before).
*/
bool
SkiaPainter::_DirectGradient(const SkIRect& bounds, const BGradient& gradient,
	const SkPaint* shapePaint, bool edges, bool onPixels,
	const std::function<void(SkCanvas*, const SkPaint&)>& draw)
{
	// the shader works in the target's pixels, so the shape must be too
	if (fTarget == NULL || !fTarget->HasSurface() || fHasAlphaMask
		|| !fIdentityTransform || (fScaled && !onPixels))
		return false;
	// 7 Dec 2026 (Skia CPU): on a raster target the gradient is a runtime
	// shader Skia interprets per pixel; _Composite()'s C++ blend draws it
	if (fTarget->IsRaster())
		return false;
	if (fDrawingMode != B_OP_COPY && fDrawingMode != B_OP_OVER)
		return false;
	if (edges && (!fTarget->IsOpaque() || (!sClassic && sLinearEdges)))
		return false;
	bool ok = false;
	bool opaque = false;
	sk_sp<SkShader> colors = _GradientShader(gradient, &ok, &opaque);
	if (!ok)
		return true;
	bool over = fDrawingMode == B_OP_OVER && !opaque;
	SkPaint paint;
	if (shapePaint != NULL)
		paint = *shapePaint;
	if (opaque)
		paint.setShader(colors);
	else {
		sk_sp<SkRuntimeEffect> effect = gradient_direct_effect();
		if (effect == nullptr)
			return false;
		SkRuntimeShaderBuilder builder(effect);
		builder.child("colors") = colors;
		builder.uniform("over") = over ? 1 : 0;
		sk_sp<SkShader> shader = builder.makeShader();
		if (shader == nullptr)
			return false;
		paint.setShader(shader);
	}
	// alpha 255 everywhere replaces the pixel: kSrc reads nothing back
	paint.setBlendMode(edges || over ? SkBlendMode::kSrcOver
		: SkBlendMode::kSrc);
	paint.setAntiAlias(edges);
	// the pixels count as pending work for the #4917 wait, as the copy
	// this draw replaces did (one colour through _DirectColor is not
	// counted, as before)
	fTarget->AddPendingBytes(bounds.width(), bounds.height());
	_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
		draw(canvas, paint);
	});
	return true;
}
// SPDX-SnippetEnd


/*!	The alpha mask over bounds, as Painter's masked scanline reads it
	(agg::clipped_alpha_mask::combine_hspan()): inside the mask's buffer a
	coverage c becomes (255 + c * m) >> 8, outside it becomes the outside
	opacity. Red is m or the outside opacity, green says "outside". The
	mask's values are data the GPU drew (AlphaMask.cpp); they are only
	uploaded here.

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	6 Dec 2026 (audit A2-1, A4-7): the copy is kept for the mask's
	generation (AlphaMask::Generation()), which changes with its bits and
	its origin; a scroll used to keep the old shape. A mask without bits
	(a layer's opacity) has one value everywhere: one colour, no image. A
	mask with bits is copied once, where its bits lie on the image plus a
	border of one pixel outside them, which the clamped sampling repeats
	over every other pixel; not again for each drawing whose bounds were
	outside the previous copy.
*/
sk_sp<SkShader>
SkiaPainter::_MaskShader(const SkIRect& _bounds)
{
	if (fAlphaMask == NULL || fAlphaMask->Mask() == NULL || fTarget == NULL)
	// SPDX-SnippetEnd
		return nullptr;
	agg::clipped_alpha_mask* mask = fAlphaMask->Mask();
	size_t maskSize = fAlphaMask->BitmapSize();
	uint8 outside = fAlphaMask->OutsideOpacity();
	bool inverted = fAlphaMask->IsInverted();
	bool clipped = fAlphaMask->IsClipped();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32 generation = fAlphaMask->Generation();
	if (fCachedMask.Get() == fAlphaMask && fCachedMaskTarget == fTarget
		&& fCachedMaskGeneration == generation
	// SPDX-SnippetEnd
		&& fCachedMaskX == fPatternX && fCachedMaskY == fPatternY
		&& fCachedMaskSize == maskSize && fCachedMaskOutside == outside
		&& fCachedMaskInverted == inverted && fCachedMaskClipped == clipped
		&& fCachedMaskShader != nullptr
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		&& fCachedMaskBounds.contains(_bounds)) {
		return fCachedMaskShader;
	}
	SkIRect surface = SkIRect::MakeXYWH(fTarget->Left(), fTarget->Top(),
		fTarget->Width(), fTarget->Height());
	SkIRect bounds = surface;
	if (!bounds.contains(_bounds))
		bounds = _bounds;
	IntRect frame = fAlphaMask->BitsFrame();
	SkIRect bits = SkIRect::MakeLTRB(frame.left - 1, frame.top - 1,
		frame.right + 2, frame.bottom + 2);
	sk_sp<SkShader> shader;
	if (fAlphaMask->IsUniform() || !frame.IsValid()
		|| !bits.intersect(bounds)) {
		// every pixel that is drawn is outside the bits: one value
		IntPoint at(bounds.fLeft, bounds.fTop);
		if (frame.IsValid()) {
			// a pixel next to the bits, outside them
			at = IntPoint(frame.left - 1, frame.top - 1);
		}
		uint8 full = 255;
		uint8 zero = 0;
		mask->combine_hspan(at.x, at.y, &full, 1);
		mask->combine_hspan(at.x, at.y, &zero, 1);
		shader = SkShaders::Color(SkColorSetARGB(255, full,
			zero != 0 ? 255 : 0, 0));
	} else
		shader = _MaskImageShader(bits);
	bounds = surface.contains(_bounds) ? surface : _bounds;
	if (shader != nullptr) {
		fCachedMask.SetTo(fAlphaMask, false);
		fCachedMaskTarget = fTarget;
		fCachedMaskGeneration = generation;
		fCachedMaskX = fPatternX;
		fCachedMaskY = fPatternY;
		fCachedMaskSize = maskSize;
		fCachedMaskOutside = outside;
		fCachedMaskInverted = inverted;
		fCachedMaskClipped = clipped;
		fCachedMaskBounds = bounds;
		fCachedMaskShader = shader;
	}
	return shader;
}


//!	The mask's values over bounds as an image (_MaskShader()).
sk_sp<SkShader>
SkiaPainter::_MaskImageShader(const SkIRect& bounds)
{
	agg::clipped_alpha_mask* mask = fAlphaMask->Mask();
		// SPDX-SnippetEnd
	int32 width = bounds.width();
	int32 height = bounds.height();
	SkBitmap pixels;
	if (!pixels.tryAllocPixels(target_info(width, height)))
		return nullptr;
	uint8* full = new(std::nothrow) uint8[width * 2];
	if (full == NULL)
		return nullptr;
	uint8* zero = full + width;
	for (int32 y = 0; y < height; y++) {
		memset(full, 255, width);
		memset(zero, 0, width);
		mask->combine_hspan(bounds.fLeft, bounds.fTop + y, full, width);
		mask->combine_hspan(bounds.fLeft, bounds.fTop + y, zero, width);
		uint8* row = (uint8*)pixels.getAddr32(0, y);
		for (int32 x = 0; x < width; x++) {
			row[x * 4 + 0] = 0;
			row[x * 4 + 1] = zero[x] != 0 ? 255 : 0;
			row[x * 4 + 2] = full[x];
			row[x * 4 + 3] = 255;
		}
	}
	delete[] full;
	pixels.setImmutable();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	sk_sp<SkImage> image = upload_texture(fTarget, pixels.asImage());
	// SPDX-SnippetEnd
	if (image == nullptr)
		return nullptr;
	SkMatrix at = SkMatrix::Translate((float)bounds.fLeft,
		(float)bounds.fTop);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
		SkSamplingOptions(SkFilterMode::kNearest), &at);
	// SPDX-SnippetEnd
}


/*!	The solid fills of Painter that write the colour straight into the
	buffer (FillRect(rect, color), StraightLine(), FillRectNoClipping()):
	kSrc, exact. The region is in the coordinates of the drawing calls.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::_FillSolid(const BRegion& region, const rgb_color& color,
	bool clip)
{
	if (fTarget == NULL || !fTarget->HasSurface())
		return;
	BRegion rects(region);
	if (fScaled)
		fMap.ToReal(rects);
	_FillSolidPixels(rects, color, clip);
	// what is left of rects was drawn
	if (RemembersLines() && (!clip || fClippingRegion != NULL))
		fLines.AddPainted(rects);
}
// SPDX-SnippetEnd


//!	_FillSolid() for a region in the target's pixels.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::_FillSolidPixels(BRegion& rects, const rgb_color& color,
	bool clip)
{
	if (clip) {
		if (fClippingRegion == NULL)
			return;
		rects.IntersectWith(fClippingRegion);
	}
	BRegion surface(BRect(fTarget->Left(), fTarget->Top(),
		fTarget->Left() + fTarget->Width() - 1,
		fTarget->Top() + fTarget->Height() - 1));
	rects.IntersectWith(&surface);
	if (rects.CountRects() == 0)
		return;

	SkPaint paint;
	paint.setBlendMode(SkBlendMode::kSrc);
	paint.setAntiAlias(false);
	if (color.alpha == 255) {
		// M13 step 1: an opaque colour is the same premultiplied and
		// straight, and an 8-bit value goes through Skia's float colour
		// unchanged, so a plain colour writes Haiku's bytes without the
		// runtime shader
		paint.setColor(SkColorSetARGB(255, color.red, color.green,
			color.blue));
	} else {
		// straight bytes, no conversion: the colour as Haiku writes it
		sk_sp<SkShader> shader = color_shader(color);
		if (shader == nullptr)
			return;
		paint.setShader(shader);
	}
	SkCanvas* canvas = fTarget->Canvas();
	for (int32 i = 0; i < rects.CountRects(); i++) {
		clipping_rect r = rects.RectAtInt(i);
		canvas->drawIRect(SkIRect::MakeLTRB(r.left, r.top, r.right + 1,
			r.bottom + 1), paint);
		// 6 Dec 2026 (audit A4-5): work for the next run, not memory
		fTarget->AddPendingPixels(r.right - r.left + 1, r.bottom - r.top + 1);
	}
	fTarget->AddDamage(rects);
}
// SPDX-SnippetEnd


/*!	B_OP_COPY and B_OP_OVER with one colour on an opaque image: Haiku's
	copy_solid and over_solid write the colour at full coverage and
	BLEND(d, c, cover) with alpha 255 at the edges, which is Skia's
	kSrcOver with that opaque colour (alpha 255 stays 255). _draw is false
	when nothing is drawn at all (B_OP_OVER with B_SOLID_LOW).
*/
bool
SkiaPainter::_DirectColor(bool forceSolidHigh, bool* _draw,
	SkColor* _color) const
{
	if (fTarget == NULL || !fTarget->IsOpaque() || fHasAlphaMask)
		return false;
	if (fDrawingMode != B_OP_COPY && fDrawingMode != B_OP_OVER)
		return false;
	bool high = forceSolidHigh || same_pattern(fPattern, kR5SolidHigh);
	bool low = !forceSolidHigh && same_pattern(fPattern, kR5SolidLow);
	if (!high && !low)
		return false;
	*_draw = true;
	rgb_color color = fHighColor;
	if (low) {
		if (fDrawingMode == B_OP_OVER) {
			*_draw = false;
			return true;
		}
		color = fLowColor;
	}
	*_color = SkColorSetARGB(255, color.red, color.green, color.blue);
	return true;
}


int
SkiaPainter::_AlphaKind() const
{
	// PixelFormat::SetDrawingMode(): overlay and composite per alpha
	// source; the other functions are comp_op.h's (pixel alpha)
	switch (fAlphaFncMode) {
		case B_ALPHA_OVERLAY:
			return fAlphaSrcMode == B_CONSTANT_ALPHA ? 0 : 2;
		case B_ALPHA_COMPOSITE:
			return fAlphaSrcMode == B_CONSTANT_ALPHA ? 1 : 3;
		case B_ALPHA_COMPOSITE_SOURCE_IN: return 4;
		case B_ALPHA_COMPOSITE_SOURCE_OUT: return 5;
		case B_ALPHA_COMPOSITE_SOURCE_ATOP: return 6;
		case B_ALPHA_COMPOSITE_DESTINATION_OVER: return 7;
		case B_ALPHA_COMPOSITE_DESTINATION_IN: return 8;
		case B_ALPHA_COMPOSITE_DESTINATION_OUT: return 9;
		case B_ALPHA_COMPOSITE_DESTINATION_ATOP: return 10;
		case B_ALPHA_COMPOSITE_XOR: return 11;
		case B_ALPHA_COMPOSITE_CLEAR: return 12;
		case B_ALPHA_COMPOSITE_DIFFERENCE: return 13;
		case B_ALPHA_COMPOSITE_LIGHTEN: return 14;
		case B_ALPHA_COMPOSITE_DARKEN: return 15;
		default:
			return 2;
	}
}


/*!	Draws straight into the target, once per clipping rectangle inside
	bounds (screen pixels), under matrix.
*/
void
SkiaPainter::_DirectDraw(const SkIRect& _bounds, const SkMatrix& matrix,
	const std::function<void(SkCanvas*)>& draw)
{
	SkIRect surfaceBounds = SkIRect::MakeXYWH(fTarget->Left(),
		fTarget->Top(), fTarget->Width(), fTarget->Height());
	SkIRect bounds = _bounds;
	if (!bounds.intersect(surfaceBounds))
		return;
	BRegion rects;
	_ClipRects(bounds, rects);
	SkiaGpu::Profile(SkiaGpu::kCountDirect);
	SkCanvas* canvas = fTarget->Canvas();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (rects.CountRects() > 1) {
		// 6 Dec 2026 (audit 4.7): the shape once, under the region, not
		// once for each of its rectangles. clipRegion() is in the image's
		// own pixels; the rectangles are on screen.
		std::vector<SkIRect> list;
		try {
			list.reserve(rects.CountRects());
			for (int32 i = 0; i < rects.CountRects(); i++) {
				clipping_rect r = rects.RectAtInt(i);
				fTarget->AddPendingPixels(r.right - r.left + 1,
					r.bottom - r.top + 1);
				list.push_back(SkIRect::MakeLTRB(r.left - fTarget->Left(),
					r.top - fTarget->Top(), r.right + 1 - fTarget->Left(),
					r.bottom + 1 - fTarget->Top()));
			}
		} catch (...) {
			list.clear();
		}
		SkRegion region;
		if (!list.empty() && region.setRects(list.data(), (int)list.size())) {
			canvas->save();
			canvas->clipRegion(region);
			canvas->concat(matrix);
			draw(canvas);
			canvas->restore();
			fTarget->AddDamage(rects);
			return;
		}
	}
	for (int32 i = 0; i < rects.CountRects(); i++) {
		clipping_rect r = rects.RectAtInt(i);
		// 6 Dec 2026 (audit A4-5): work for the next run, not memory
		fTarget->AddPendingPixels(r.right - r.left + 1, r.bottom - r.top + 1);
	// SPDX-SnippetEnd
		canvas->save();
		canvas->clipIRect(SkIRect::MakeLTRB(r.left, r.top, r.right + 1,
			r.bottom + 1));
		canvas->concat(matrix);
		draw(canvas);
		canvas->restore();
	}
	fTarget->AddDamage(rects);
}


/*!	Skia computes the coverage of the shape (white on clear, in the scratch
	image) under the current transform; the R5 shader blends it.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BRect
SkiaPainter::_DrawCoverage(const SkRect& deviceBounds, const SkPath* path,
	const SkPaint* shapePaint, const SkRRect* rrect, bool oval,
	const BGradient* gradient, bool onPixels)
{
	const SkMatrix matrix = onPixels ? SkMatrix::I() : _Matrix();
	if (fTarget == NULL || !fTarget->HasSurface())
		return BRect(0, 0, -1, -1);
	SkIRect bounds = deviceBounds.roundOut();
	bounds.outset(1, 1);
	SkIRect surfaceBounds = SkIRect::MakeXYWH(fTarget->Left(),
		fTarget->Top(), fTarget->Width(), fTarget->Height());
	if (fClippingRegion == NULL)
		return BRect(0, 0, -1, -1);
	clipping_rect clipFrame = fClippingRegion->FrameInt();
	SkIRect clip = SkIRect::MakeLTRB(clipFrame.left, clipFrame.top,
		clipFrame.right + 1, clipFrame.bottom + 1);
	if (!bounds.intersect(surfaceBounds) || !bounds.intersect(clip))
		return _Clipped(BRect(deviceBounds.fLeft, deviceBounds.fTop,
			deviceBounds.fRight, deviceBounds.fBottom));

	bool directDraw;
	SkColor directColor;
	// step 5b: the new look mixes the edges in linear light, so Skia draws
	// only the coverage there (below)
	bool linearEdges = !sClassic && sLinearEdges;
	if (!linearEdges && gradient == NULL
		&& _DirectColor(false, &directDraw, &directColor)) {
		if (directDraw) {
			SkPaint paint;
			if (shapePaint != NULL)
				paint = *shapePaint;
			paint.setColor(directColor);
			paint.setBlendMode(SkBlendMode::kSrcOver);
			paint.setAntiAlias(true);
			_DirectDraw(bounds, matrix, [&](SkCanvas* canvas) {
				if (rrect != NULL)
					canvas->drawRRect(*rrect, paint);
				else if (path != NULL)
					canvas->drawPath(*path, paint);
			});
		}
		return _Clipped(BRect(deviceBounds.fLeft, deviceBounds.fTop,
			deviceBounds.fRight, deviceBounds.fBottom));
	}
	if (gradient != NULL && (rrect != NULL || path != NULL)
		&& _DirectGradient(bounds, *gradient, shapePaint, true, onPixels,
			[&](SkCanvas* canvas, const SkPaint& paint) {
				if (rrect != NULL)
					canvas->drawRRect(*rrect, paint);
				else
					canvas->drawPath(*path, paint);
			})) {
		return _Clipped(BRect(deviceBounds.fLeft, deviceBounds.fTop,
			deviceBounds.fRight, deviceBounds.fBottom));
	}

	SkSurface* scratch = fTarget->Scratch(false, bounds);
	if (scratch == NULL)
		return BRect(0, 0, -1, -1);
	SkCanvas* canvas = scratch->getCanvas();
	canvas->save();
	canvas->clipIRect(bounds);
	canvas->clear(SK_ColorTRANSPARENT);
	canvas->concat(matrix);
	SkPaint paint;
	if (shapePaint != NULL)
		paint = *shapePaint;
	paint.setColor(SK_ColorWHITE);
	paint.setBlendMode(SkBlendMode::kSrcOver);
	paint.setAntiAlias(true);
	if (rrect != NULL)
		canvas->drawRRect(*rrect, paint);
	else if (oval && path == NULL)
		canvas->drawOval(deviceBounds, paint);
	else if (path != NULL)
		canvas->drawPath(*path, paint);
	canvas->restore();

	sk_sp<SkImage> coverage = fTarget->ScratchImage(scratch,
		fTarget->ScratchRect(scratch, bounds));
	if (coverage == nullptr)
		return BRect(0, 0, -1, -1);
	fTarget->AddPendingBytes(bounds.width(), bounds.height());

	Source source;
	if (gradient != NULL) {
		bool ok = false;
		source.colors = _GradientShader(*gradient, &ok, NULL,
			&source.cpuGradient);
		source.gradient = gradient;
		if (!ok)
			return BRect(0, 0, -1, -1);
		source.useColors = true;
		source.forceSolidHigh = true;
	}
	_Composite(bounds, coverage, source);
	return _Clipped(BRect(deviceBounds.fLeft, deviceBounds.fTop,
		deviceBounds.fRight, deviceBounds.fBottom));
}
// SPDX-SnippetEnd


static SkPaint::Cap
skia_cap(cap_mode mode)
{
	switch (mode) {
		case B_SQUARE_CAP:
			return SkPaint::kSquare_Cap;
		case B_ROUND_CAP:
			return SkPaint::kRound_Cap;
		case B_BUTT_CAP:
		default:
			return SkPaint::kButt_Cap;
	}
}


static SkPaint::Join
skia_join(join_mode mode)
{
	// Painter's agg_line_join_mode_for(): bevel, butt and square are bevel
	switch (mode) {
		case B_ROUND_JOIN:
			return SkPaint::kRound_Join;
		case B_BEVEL_JOIN:
		case B_BUTT_JOIN:
		case B_SQUARE_JOIN:
			return SkPaint::kBevel_Join;
		case B_MITER_JOIN:
		default:
			return SkPaint::kMiter_Join;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BRect
SkiaPainter::_FillPath(const SkPath& _path, const BGradient* gradient,
	bool onPixels)
{
	ScopedProfile prof(SkiaGpu::kCountPath, SkiaGpu::kTimePath);
	SkPath path(_path);
	path.setFillType(fFillRule == B_EVEN_ODD ? SkPathFillType::kEvenOdd
		: SkPathFillType::kWinding);
	SkRect bounds = onPixels ? path.getBounds()
		: _Matrix().mapRect(path.getBounds());
	SkPaint paint;
	paint.setStyle(SkPaint::kFill_Style);
	return _DrawCoverage(bounds, &path, &paint, NULL, false, gradient,
		onPixels);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BRect
SkiaPainter::_StrokePath(const SkPath& path, cap_mode cap,
	const BGradient* gradient, bool onPixels)
{
	const float pen = onPixels ? _RealPen() : fPenSize;
	ScopedProfile prof(SkiaGpu::kCountPath, SkiaGpu::kTimePath);
	SkPaint paint;
	paint.setStyle(SkPaint::kStroke_Style);
	paint.setStrokeWidth(pen);
	paint.setStrokeCap(skia_cap(cap));
	paint.setStrokeJoin(skia_join(fLineJoinMode));
	paint.setStrokeMiter(fMiterLimit);
	SkRect local = path.getBounds();
	float reach = pen / 2 * fmaxf(1.0f, fMiterLimit) + 1;
	local.outset(reach, reach);
	SkRect bounds = onPixels ? local : _Matrix().mapRect(local);
	return _DrawCoverage(bounds, &path, &paint, NULL, false, gradient,
		onPixels);
}
// SPDX-SnippetEnd


/*!	Whole pixels at full coverage with the current colour, pattern or
	gradient: the parts of a frame or a straight line on a scaled screen.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::_FillPixels(const BRegion& region, const BGradient* gradient)
{
	bool high = same_pattern(fPattern, kR5SolidHigh);
	if (gradient == NULL && !fHasAlphaMask
		&& (fDrawingMode == B_OP_COPY || fDrawingMode == B_OP_OVER)
		&& (high || same_pattern(fPattern, kR5SolidLow))) {
		rgb_color color = high ? fHighColor : fLowColor;
		color.alpha = 255;
		BRegion rects(region);
		_FillSolidPixels(rects, color, true);
		return;
	}
	Source source;
	if (gradient != NULL) {
		bool ok = false;
		source.colors = _GradientShader(*gradient, &ok, &source.opaque,
			&source.cpuGradient);
		source.gradient = gradient;
		if (!ok)
			return;
		source.useColors = true;
		source.forceSolidHigh = true;
	}
	for (int32 i = 0; i < region.CountRects(); i++) {
		clipping_rect r = region.RectAtInt(i);
		_Composite(SkIRect::MakeLTRB(r.left, r.top, r.right + 1,
			r.bottom + 1), nullptr, source);
	}
}
// SPDX-SnippetEnd


//	#pragma mark - lines of one width (#6460, R5ThinLines.h)


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
SkiaPainter::_EvenLines() const
{
	return RemembersLines() && fIdentityTransform && !fHasAlphaMask
		&& (fDrawingMode == B_OP_COPY || fDrawingMode == B_OP_OVER
			|| fDrawingMode == B_OP_ALPHA);
}


//!	Whether what is drawn now is opaque and has one colour.
bool
SkiaPainter::_LineColor(const BGradient* gradient, uint32& _color) const
{
	_color = 0;
	const bool high = same_pattern(fPattern, kR5SolidHigh);
	if (gradient != NULL || (!high && !same_pattern(fPattern, kR5SolidLow)))
		return false;
	if (fDrawingMode == B_OP_ALPHA && (fAlphaFncMode != B_ALPHA_OVERLAY
			|| fHighColor.alpha != 255 || fLowColor.alpha != 255))
		return false;
	_color = pack_color(high ? fHighColor : fLowColor);
	return true;
}


//!	Pixels beside a line, in the colour of the fill that touches it.
void
SkiaPainter::_FillSpares(const r5_thin_pixels& pixels)
{
	for (int32 i = 0; i < pixels.spareCount; i++) {
		BRegion spare(region_of(pixels.spares[i].Rect()));
		_FillSolidPixels(spare, unpack_color(pixels.colors[i]), true);
	}
}


/*!	A line in one opaque \a color, or (NULL) with the pattern or gradient.
	False when it is not a line of one unit.
*/
bool
SkiaPainter::_EvenLine(const r5_edges& units, const rgb_color* color,
	const BGradient* gradient)
{
	if (!R5ThinLines::IsLine(units))
		return false;
	uint32 packed = 0;
	const bool solid = color != NULL || _LineColor(gradient, packed);
	if (color != NULL)
		packed = pack_color(*color);
	r5_thin_pixels pixels;
	fLines.Line(units, false, solid, packed, fClippingRegion, pixels);
	_FillSpares(pixels);
	BRegion region(region_of_pixels(pixels));
	if (color != NULL)
		_FillSolidPixels(region, *color, true);
	else
		_FillPixels(region, gradient);
	return true;
}


//!	The outline of a rectangle, as _EvenLine().
bool
SkiaPainter::_EvenFrame(const r5_edges& units, const rgb_color* color,
	const BGradient* gradient)
{
	uint32 packed = 0;
	const bool solid = color != NULL || _LineColor(gradient, packed);
	if (color != NULL)
		packed = pack_color(*color);
	r5_thin_pixels pixels;
	if (!fLines.Frame(units, solid, packed, fClippingRegion, pixels))
		return false;
	_FillSpares(pixels);
	BRegion region(region_of_pixels(pixels));
	if (color != NULL)
		_FillSolidPixels(region, *color, true);
	else
		_FillPixels(region, gradient);
	return true;
}


/*!	The pixels of a filled rectangle. rects[0] is all of it; the others are
	for a fill of one colour.
*/
void
SkiaPainter::_EvenFill(const r5_edges& units, bool solid, uint32 color,
	r5_thin_pixels& _pixels)
{
	if (R5ThinLines::IsLine(units))
		fLines.Line(units, true, solid, color, fClippingRegion, _pixels);
	else
		fLines.Fill(units, solid, color, _pixels);
	_FillSpares(_pixels);
}


void
SkiaPainter::_AddPainted(const r5_thin_pixels& pixels)
{
	BRegion painted(region_of_pixels(pixels));
	painted.IntersectWith(fClippingRegion);
	fLines.AddPainted(painted);
}


//!	Something else is drawn over the lines in \a units.
void
SkiaPainter::_CoverLines(const clipping_rect& units)
{
	fLines.Cover(r5_edges(units.left, units.top, units.right + 1,
		units.bottom + 1));
}


/*!	The edges of a shape with round corners: \a outside, and for an outline
	of one unit \a inside. The points are the middle of the pen. \a outerRadii
	and \a innerRadii are the corners in pixels, NULL for an ellipse.
*/
void
SkiaPainter::_EvenRound(BPoint leftTop, BPoint rightBottom, bool filled,
	R5ThinLines::round_kind kind, SkRect& outside, SkRect& inside,
	float* outerRadii, float* innerRadii)
{
	if (!_EvenLines() || (!filled && fPenSize != 1.0f))
		return;
	const float half = filled ? 0 : 0.5f;
	r5_edges units(line_unit(floorf(leftTop.x - half)),
		line_unit(floorf(leftTop.y - half)),
		line_unit(floorf(rightBottom.x + half)),
		line_unit(floorf(rightBottom.y + half)));
	if (units.IsEmpty())
		return;
	r5_edges outer;
	if (filled) {
		r5_thin_pixels around;
		outer = fLines.Round(units, kind, outerRadii, around);
		_FillSpares(around);
	} else {
		r5_edges inner;
		if (!fLines.RoundFrame(units, fClippingRegion, outerRadii, innerRadii,
				outer, inner))
			return;
		inside = SkRect::Make(pixel_rect(inner.Rect()));
	}
	outside = SkRect::Make(pixel_rect(outer.Rect()));
}
// SPDX-SnippetEnd


/*!	A horizontal or vertical line on a scaled screen, as a rectangle of
	whole pixels. The points are aligned, not centred. False for a line the
	path draws.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
SkiaPainter::_StrokeStraight(BPoint a, BPoint b, const BGradient* gradient)
{
	if (!_Snaps() || fSubpixelPrecise || fPenSize < 1
		|| (a.x != b.x && a.y != b.y))
		return false;
	cap_mode cap = fPenSize == 1.0f ? B_SQUARE_CAP : fLineCapMode;
	if (cap == B_ROUND_CAP)
		return false;
	if (fPenSize == 1.0f && _EvenLines()
		&& _EvenLine(line_units(min_c(a.x, b.x), min_c(a.y, b.y),
			max_c(a.x, b.x), max_c(a.y, b.y)), NULL, gradient))
		return true;
	SkRect real;
	if (a == b)
		real = _ToReal(a.x, a.y, a.x + 1, a.y + 1);
	else {
		float center = fmodf(fPenSize, 2.0) != 0.0 ? 0.5f : 0.0f;
		float half = fPenSize / 2;
		float end = cap == B_SQUARE_CAP ? half : 0.0f;
		float x = a.x == b.x ? half : end;
		float y = a.x == b.x ? end : half;
		real = _ToReal(min_c(a.x, b.x) + center - x,
			min_c(a.y, b.y) + center - y, max_c(a.x, b.x) + center + x,
			max_c(a.y, b.y) + center + y);
	}
	_FillPixels(region_of(clipping_rect{ (int32)real.fLeft, (int32)real.fTop,
		(int32)real.fRight - 1, (int32)real.fBottom - 1 }), gradient);
	return true;
}
// SPDX-SnippetEnd


//	#pragma mark - drawing


#define CHECK_CLIPPING \
	if (fClippingRegion == NULL || !fClippingRegion->Frame().IsValid() \
		|| fTarget == NULL || !fTarget->HasSurface()) \
		return BRect(0, 0, -1, -1);
#define CHECK_CLIPPING_NO_RETURN \
	if (fClippingRegion == NULL || !fClippingRegion->Frame().IsValid() \
		|| fTarget == NULL || !fTarget->HasSurface()) \
		return;


//! Painter::StrokeLine(BPoint, BPoint)
void
SkiaPainter::StrokeLine(BPoint a, BPoint b)
{
	CHECK_CLIPPING_NO_RETURN

	_Align(&a, false);
	_Align(&b, false);

	if (fPenSize == 1.0 && fIdentityTransform
		&& (fDrawingMode == B_OP_COPY || fDrawingMode == B_OP_OVER)
		&& !fHasAlphaMask) {
		if (same_pattern(fPattern, kR5SolidHigh)
			&& StraightLine(a, b, fHighColor)) {
			return;
		} else if (same_pattern(fPattern, kR5SolidLow)
			&& StraightLine(a, b, fLowColor)) {
			return;
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (_StrokeStraight(a, b, NULL))
		return;
// SPDX-SnippetEnd

	if (a == b) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (fPenSize == 1.0 && !fSubpixelPrecise && fIdentityTransform
			&& !fScaled) {
			if (fClippingRegion->Contains(a)) {
				int32 x = (int32)a.x;
				int32 y = (int32)a.y;
				_Composite(SkIRect::MakeXYWH(x, y, 1, 1), nullptr, Source());
			}
		} else {
			SkPathBuilder builder;
			builder.moveTo(a.x, a.y);
			builder.lineTo(a.x + 1, a.y);
			builder.lineTo(a.x + 1, a.y + 1);
			builder.lineTo(a.x, a.y + 1);
			builder.close();
			_FillPath(builder.detach(), NULL);
		}
// SPDX-SnippetEnd
		return;
	}

	if (!fSubpixelPrecise && fmodf(fPenSize, 2.0) != 0.0) {
		_Align(&a, true);
		_Align(&b, true);
	}
	SkPathBuilder builder;
	builder.moveTo(a.x, a.y);
	builder.lineTo(b.x, b.y);
	if (!fSubpixelPrecise && fPenSize == 1.0f)
		_StrokePath(builder.detach(), B_SQUARE_CAP, NULL);
	else
		_StrokePath(builder.detach(), fLineCapMode, NULL);
}


//! Painter::StrokeLine(BPoint, BPoint, const BGradient&)
void
SkiaPainter::StrokeLine(BPoint a, BPoint b, const BGradient& gradient)
{
	CHECK_CLIPPING_NO_RETURN

	_Align(&a, false);
	_Align(&b, false);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (_StrokeStraight(a, b, &gradient))
		return;
// SPDX-SnippetEnd

	SkPathBuilder builder;
	if (a == b) {
		builder.moveTo(a.x, a.y);
		builder.lineTo(a.x + 1, a.y);
		builder.lineTo(a.x + 1, a.y + 1);
		builder.lineTo(a.x, a.y + 1);
		builder.close();
		_FillPath(builder.detach(), &gradient);
		return;
	}
	if (!fSubpixelPrecise && fmodf(fPenSize, 2.0) != 0.0) {
		_Align(&a, true);
		_Align(&b, true);
	}
	builder.moveTo(a.x, a.y);
	builder.lineTo(b.x, b.y);
	if (!fSubpixelPrecise && fPenSize == 1.0f)
		_StrokePath(builder.detach(), B_SQUARE_CAP, &gradient);
	else
		_StrokePath(builder.detach(), fLineCapMode, &gradient);
}


//! Painter::StraightLine()
bool
SkiaPainter::StraightLine(BPoint a, BPoint b, const rgb_color& c)
{
	if (fClippingRegion == NULL || !fClippingRegion->Frame().IsValid()
		|| fTarget == NULL || !fTarget->HasSurface())
		return false;

	rgb_color color = c;
	color.alpha = 255;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (RemembersLines() && (a.x == b.x || a.y == b.y)
		&& _EvenLine(line_units(min_c(a.x, b.x), min_c(a.y, b.y),
			max_c(a.x, b.x), max_c(a.y, b.y)), &color, NULL))
		return true;
// SPDX-SnippetEnd
	if (a.x == b.x) {
		int32 x = (int32)a.x;
		int32 y1 = (int32)min_c(a.y, b.y);
		int32 y2 = (int32)max_c(a.y, b.y);
		_FillSolid(region_of(clipping_rect{ x, y1, x, y2 }), color, true);
		return true;
	}
	if (a.y == b.y) {
		int32 y = (int32)a.y;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (!fScaled && (y < fTarget->Top()
				|| y >= fTarget->Top() + fTarget->Height()))
			return true;
// SPDX-SnippetEnd
		int32 x1 = (int32)min_c(a.x, b.x);
		int32 x2 = (int32)max_c(a.x, b.x);
		_FillSolid(region_of(clipping_rect{ x1, y, x2, y }), color, true);
		return true;
	}
	return false;
}


//! Painter::_DrawTriangle()
BRect
SkiaPainter::DrawTriangle(BPoint p1, BPoint p2, BPoint p3, bool fill,
	const BGradient* gradient)
{
	CHECK_CLIPPING

	_Align(&p1);
	_Align(&p2);
	_Align(&p3);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	bool onPixels = !fill && _Snaps() && !fSubpixelPrecise && fPenSize >= 1;
	if (onPixels) {
		p1 = _RealPenPoint(p1);
		p2 = _RealPenPoint(p2);
		p3 = _RealPenPoint(p3);
	}
// SPDX-SnippetEnd
	SkPathBuilder builder;
	builder.moveTo(p1.x, p1.y);
	builder.lineTo(p2.x, p2.y);
	builder.lineTo(p3.x, p3.y);
	builder.close();
	if (fill)
		return _FillPath(builder.detach(), gradient);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return _StrokePath(builder.detach(), fLineCapMode, gradient, onPixels);
// SPDX-SnippetEnd
}


//! Painter::DrawPolygon()
BRect
SkiaPainter::DrawPolygon(BPoint* p, int32 count, bool filled, bool closed,
	const BGradient* gradient)
{
	CHECK_CLIPPING

	if (count == 0)
		return BRect(0, 0, -1, -1);
	bool centerOffset = !filled && fIdentityTransform
		&& fmodf(fPenSize, 2.0) != 0.0;
	SkPathBuilder builder;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	bool onPixels = _Snaps() && !fSubpixelPrecise
		&& (filled || fPenSize >= 1);
	for (int32 i = 0; i < count; i++, p++) {
		_Align(p, centerOffset);
		BPoint point = *p;
		if (onPixels) {
			point = filled ? BPoint(fMap.EdgeX(p->x), fMap.EdgeY(p->y))
				: _RealPenPoint(*p);
		}
		if (i == 0)
			builder.moveTo(point.x, point.y);
		else
			builder.lineTo(point.x, point.y);
	}
// SPDX-SnippetEnd
	if (closed)
		builder.close();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (filled)
		return _FillPath(builder.detach(), gradient, onPixels);
	return _StrokePath(builder.detach(), fLineCapMode, gradient, onPixels);
// SPDX-SnippetEnd
}


//! Painter::DrawBezier()
BRect
SkiaPainter::DrawBezier(BPoint* p, bool filled, const BGradient* gradient)
{
	CHECK_CLIPPING

	_Align(&p[0]);
	_Align(&p[1]);
	_Align(&p[2]);
	_Align(&p[3]);
	SkPathBuilder builder;
	builder.moveTo(p[0].x, p[0].y);
	builder.cubicTo(p[1].x, p[1].y, p[2].x, p[2].y, p[3].x, p[3].y);
	if (filled) {
		builder.close();
		return _FillPath(builder.detach(), gradient);
	}
	return _StrokePath(builder.detach(), fLineCapMode, gradient);
}


//! Painter::DrawShape() and Painter::_IterateShapeData()
BRect
SkiaPainter::DrawShape(int32 opCount, const uint32* opList, int32 ptCount,
	const BPoint* points, bool filled, const BPoint& offset, float scale,
	const BGradient* gradient)
{
	CHECK_CLIPPING

	SkPathBuilder builder;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
	// The counts come from the client: do not read past the points, and a
	// bezier or arc count that is not a multiple of 3 must still end.
	const BPoint* pointsEnd = points + max_c(ptCount, 0);
// SPDX-SnippetEnd
	for (int32 i = 0; i < opCount; i++) {
		uint32 op = opList[i] & 0xFF000000;
		if ((op & OP_MOVETO) != 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			if (pointsEnd - points < 1)
				return BRect();
// SPDX-SnippetEnd
			builder.moveTo(points->x * scale + offset.x,
				points->y * scale + offset.y);
			points++;
		}
		if ((op & OP_LINETO) != 0) {
			int32 count = opList[i] & 0x00FFFFFF;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			if (pointsEnd - points < count)
				return BRect();
// SPDX-SnippetEnd
			while (count--) {
				builder.lineTo(points->x * scale + offset.x,
					points->y * scale + offset.y);
				points++;
			}
		}
		if ((op & OP_BEZIERTO) != 0) {
			int32 count = opList[i] & 0x00FFFFFF;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			if (pointsEnd - points < count)
				return BRect();
			for (int32 curves = count / 3; curves > 0; curves--) {
// SPDX-SnippetEnd
				builder.cubicTo(points[0].x * scale + offset.x,
					points[0].y * scale + offset.y,
					points[1].x * scale + offset.x,
					points[1].y * scale + offset.y,
					points[2].x * scale + offset.x,
					points[2].y * scale + offset.y);
				points += 3;
			}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			points += count % 3;
// SPDX-SnippetEnd
		}
		if ((op & OP_LARGE_ARC_TO_CW) != 0 || (op & OP_LARGE_ARC_TO_CCW) != 0
			|| (op & OP_SMALL_ARC_TO_CW) != 0
			|| (op & OP_SMALL_ARC_TO_CCW) != 0) {
			int32 count = opList[i] & 0x00FFFFFF;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			if (pointsEnd - points < count)
				return BRect();
// SPDX-SnippetEnd
			bool large = (op & (OP_LARGE_ARC_TO_CW | OP_LARGE_ARC_TO_CCW))
				!= 0;
			bool sweep = (op & (OP_SMALL_ARC_TO_CW | OP_LARGE_ARC_TO_CW))
				!= 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			while (count >= 3) {
// SPDX-SnippetEnd
				// AGG's arc_to() takes the angle in radians, Skia in degrees;
				// the SVG sweep flag 1 is Skia's clockwise
				builder.arcTo(SkPoint::Make(points[0].x * scale,
						points[0].y * scale),
					points[1].x * 180.0f / (float)M_PI,
					large ? SkPathBuilder::kLarge_ArcSize
						: SkPathBuilder::kSmall_ArcSize,
					sweep ? SkPathDirection::kCW : SkPathDirection::kCCW,
					SkPoint::Make(points[2].x * scale + offset.x,
						points[2].y * scale + offset.y));
				points += 3;
				count -= 3;
			}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			points += count;
// SPDX-SnippetEnd
		}
		if ((op & OP_CLOSE) != 0)
			builder.close();
	}
	SkPath path = builder.detach();
	if (filled)
		return _FillPath(path, gradient);
	return _StrokePath(path, fLineCapMode, gradient);
}


//! Painter::StrokeRect(const BRect&) and the gradient form
BRect
SkiaPainter::StrokeRect(const BRect& r, const BGradient* gradient)
{
	CHECK_CLIPPING

	BPoint a(r.left, r.top);
	BPoint b(r.right, r.bottom);
	_Align(&a, false);
	_Align(&b, false);

	if (gradient == NULL && fPenSize == 1.0 && fIdentityTransform
		&& (fDrawingMode == B_OP_COPY || fDrawingMode == B_OP_OVER)
		&& !fHasAlphaMask) {
		if (same_pattern(fPattern, kR5SolidHigh)) {
			BRect rect(a, b);
			StrokeRect(rect, fHighColor);
			return _Clipped(rect);
		} else if (same_pattern(fPattern, kR5SolidLow)) {
			BRect rect(a, b);
			StrokeRect(rect, fLowColor);
			return _Clipped(rect);
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (_Snaps() && !fSubpixelPrecise && fPenSize >= 1
		&& (fPenSize == 1.0f || fLineJoinMode == B_MITER_JOIN)) {
		// the frame between two rectangles on whole pixels
		float center = fmodf(fPenSize, 2.0) != 0.0 ? 0.5f : 0.0f;
		float outside = fPenSize / 2 - center;
		float inside = fPenSize / 2 + center;
		BPoint lt(min_c(a.x, b.x), min_c(a.y, b.y));
		BPoint rb(max_c(a.x, b.x), max_c(a.y, b.y));
		if (fPenSize == 1.0f && _EvenLines()
			&& _EvenFrame(line_units(lt.x, lt.y, rb.x, rb.y), NULL, gradient))
			return _Clipped(BRect(a, b));
		SkIRect outer = _ToReal(lt.x - outside, lt.y - outside, rb.x + inside,
			rb.y + inside).round();
		SkIRect inner = _ToReal(lt.x + inside, lt.y + inside, rb.x - outside,
			rb.y - outside).round();
		BRegion frame(region_of(clipping_rect{ outer.fLeft, outer.fTop,
			outer.fRight - 1, outer.fBottom - 1 }));
		if (inner.fLeft < inner.fRight && inner.fTop < inner.fBottom) {
			frame.Exclude(clipping_rect{ inner.fLeft, inner.fTop,
				inner.fRight - 1, inner.fBottom - 1 });
		}
		_FillPixels(frame, gradient);
		return _Clipped(BRect(a, b));
	}
// SPDX-SnippetEnd

	if (fIdentityTransform && fmodf(fPenSize, 2.0) != 0.0) {
		a.x += 0.5;
		a.y += 0.5;
		b.x += 0.5;
		b.y += 0.5;
	}
	SkPathBuilder builder;
	builder.moveTo(a.x, a.y);
	if (a.x == b.x || a.y == b.y) {
		builder.lineTo(b.x, b.y);
	} else {
		builder.lineTo(b.x, a.y);
		builder.lineTo(b.x, b.y);
		builder.lineTo(a.x, b.y);
	}
	builder.close();
	return _StrokePath(builder.detach(), fLineCapMode, gradient);
}


//! Painter::StrokeRect(const BRect&, const rgb_color&)
void
SkiaPainter::StrokeRect(const BRect& r, const rgb_color& c)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (RemembersLines() && fClippingRegion != NULL && fTarget != NULL
		&& fTarget->HasSurface()) {
		rgb_color color = c;
		color.alpha = 255;
		if (_EvenFrame(line_units(r.left, r.top, r.right, r.bottom), &color,
				NULL))
			return;
	}
// SPDX-SnippetEnd
	StraightLine(BPoint(r.left, r.top), BPoint(r.right - 1, r.top), c);
	StraightLine(BPoint(r.right, r.top), BPoint(r.right, r.bottom - 1), c);
	StraightLine(BPoint(r.right, r.bottom), BPoint(r.left + 1, r.bottom), c);
	StraightLine(BPoint(r.left, r.bottom), BPoint(r.left, r.top + 1), c);
}


//! Painter::FillRect(const BRect&) and the gradient form
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	6 Dec 2026 (audit 4.13): the ends and stops FillRect()'s vertical
	gradient path computes with in int32 (Painter::FillRectVerticalGradient()
	and _MakeGradient()): finite, ends under 2^24 and stops from 0 to 255,
	so no sum or cast overflows. Anything else (NaN, huge, a hostile
	client) takes the general gradient path, whose ramp clamps every value.
*/
static bool
vertical_gradient_fits(const BGradientLinear& linear)
{
	const float kLimit = 16777216.0f;
	if (!(fabsf(linear.Start().y) < kLimit)
		|| !(fabsf(linear.End().y) < kLimit))
		return false;
	for (int32 i = 0; i < linear.CountColorStops(); i++) {
		float offset = linear.ColorStopAtFast(i)->offset;
		if (!(offset >= 0.0f && offset <= 255.0f))
			return false;
	}
	return true;
}


/*!	6 Dec 2026 (audit 2.1): every stop has alpha 255. FillRect()'s column
	writes each colour's alpha as it is, as Painter's
	FillRectVerticalGradient() does; on an image with alpha (a glass view)
	that alpha is the window's transparency. There only an opaque gradient
	takes the column; any other takes the general path, which writes
	alpha 255 in B_OP_COPY and keeps the pixel for alpha 0 in B_OP_OVER.
*/
static bool
gradient_is_opaque(const BGradient& gradient)
{
	for (int32 i = 0; i < gradient.CountColorStops(); i++) {
		if (gradient.ColorStopAtFast(i)->color.alpha != 255)
			return false;
	}
	return true;
}
// SPDX-SnippetEnd


BRect
SkiaPainter::FillRect(const BRect& r, const BGradient* gradient)
{
	CHECK_CLIPPING

	BPoint a(min_c(r.left, r.right), min_c(r.top, r.bottom));
	BPoint b(max_c(r.left, r.right), max_c(r.top, r.bottom));
	_Align(&a, true, false);
	_Align(&b, true, false);

	if (gradient == NULL && (fDrawingMode == B_OP_COPY
			|| fDrawingMode == B_OP_OVER)
		&& !fHasAlphaMask && fIdentityTransform) {
		if (same_pattern(fPattern, kR5SolidHigh)) {
			BRect rect(a, b);
			FillRect(rect, fHighColor);
			return _Clipped(rect);
		} else if (same_pattern(fPattern, kR5SolidLow)) {
			BRect rect(a, b);
			FillRect(rect, fLowColor);
			return _Clipped(rect);
		}
	}

	if (gradient == NULL && fDrawingMode == B_OP_ALPHA
		&& fAlphaFncMode == B_ALPHA_OVERLAY && !fHasAlphaMask
		&& fIdentityTransform) {
		bool high = same_pattern(fPattern, kR5SolidHigh);
		bool low = same_pattern(fPattern, kR5SolidLow);
		if (high || low) {
			// Painter::_BlendRect32(): blend_line32() per row
			rgb_color c = high ? fHighColor : fLowColor;
			if (low && fAlphaSrcMode == B_CONSTANT_ALPHA)
				c.alpha = fHighColor.alpha;
			BRect rect(a, b);
			SkIRect bounds = SkIRect::MakeLTRB((int32)rect.left,
				(int32)rect.top, (int32)rect.right + 1, (int32)rect.bottom + 1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// #6460: more than one where lines touch a part of a side
			r5_thin_pixels pixels;
			if (_EvenLines()) {
				uint32 color = 0;
				bool solid = _LineColor(NULL, color);
				_EvenFill(line_units(rect.left, rect.top, rect.right,
					rect.bottom), solid, color, pixels);
				if (solid)
					_AddPainted(pixels);
			} else if (fScaled)
				bounds = _ToReal(bounds);
			BRegion parts(region_of_pixels(pixels));
			if (pixels.count == 0) {
				parts = region_of(clipping_rect{ bounds.fLeft, bounds.fTop,
					bounds.fRight - 1, bounds.fBottom - 1 });
			}
// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// 14 Dec 2026 (performance audit, P16): a translucent solid
			// rectangle (selections, hover, overlays) took a copy of the
			// destination and the R5 shader. On an opaque image in the new
			// look it is the hardware's own blend, by the rule of M13
			// option E for bitmaps above (a step of 1 at most, alpha 255
			// stays 255). The classic look, where the compare set runs,
			// keeps blend_line32().
			if (sHardwareBlend && fTarget->IsOpaque() && !sClassic) {
				SkPaint paint;
				paint.setColor(SkColorSetARGB(c.alpha, c.red, c.green,
					c.blue));
				paint.setBlendMode(SkBlendMode::kSrcOver);
				for (int32 i = 0; i < parts.CountRects(); i++) {
					bounds = pixel_rect(parts.RectAtInt(i));
					SkRect fill = SkRect::Make(bounds);
					_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
						canvas->drawRect(fill, paint);
					});
				}
				return _Clipped(rect);
			}
			// SPDX-SnippetEnd
			Source source;
			source.special = kSpecialBlendLine32;
			source.blendAlpha = c.alpha;
			source.specialColor = c;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			for (int32 i = 0; i < parts.CountRects(); i++)
				_Composite(pixel_rect(parts.RectAtInt(i)), nullptr, source);
// SPDX-SnippetEnd
			return _Clipped(rect);
		}
	}

	if (gradient != NULL && gradient->GetType() == BGradient::TYPE_LINEAR
		&& (fDrawingMode == B_OP_COPY || fDrawingMode == B_OP_OVER)
		&& !fHasAlphaMask && fIdentityTransform) {
		const BGradientLinear* linear
			= dynamic_cast<const BGradientLinear*>(gradient);
		if (linear != NULL && linear->Start().x == linear->End().x
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			&& linear->Start().y <= linear->End().y
			&& vertical_gradient_fits(*linear)
			&& (fTarget->IsOpaque() || gradient_is_opaque(*linear))) {
			// SPDX-SnippetEnd
			// Painter::FillRectVerticalGradient(): the colours of
			// _MakeGradient() straight into the rows
			BRect rect(a, b);
			int32 top = (int32)linear->Start().y;
			int32 bottom = (int32)linear->End().y;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (fScaled) {
				// one colour per row of pixels
				if (_EvenLines()) {
					r5_thin_pixels pixels;
					_EvenFill(line_units(rect.left, rect.top, rect.right,
						rect.bottom), false, 0, pixels);
					pixels.count = min_c(pixels.count, (int32)1);
					_AddPainted(pixels);
					clipping_rect r = pixels.rects[0].Rect();
					rect.Set(r.left, r.top, r.right, r.bottom);
				} else
					rect = fMap.ToReal(rect);
				top = fMap.EdgeY(top);
				bottom = fMap.EdgeY((double)bottom + 1) - 1;
			}
			rect = rect & fClippingRegion->Frame();
			int32 size = rect.IntegerHeight() + 1;
// SPDX-SnippetEnd
			int32 colorCount = bottom - top + 1;
			if (colorCount < 0 || size <= 0)
				return _Clipped(BRect(a, b));
			SkBitmap column;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// allocPixels() aborts app_server when there is no memory
			if (!column.tryAllocPixels(target_info(1, size)))
				return _Clipped(BRect(a, b));
			// SPDX-SnippetEnd
			uint32* colors = (uint32*)column.getPixels();
			memset(colors, 0, size * 4);
			// Painter::_MakeGradient(gradient, count, colors, offset, size)
			BGradient::ColorStop* from = linear->ColorStopAt(0);
			if (from != NULL) {
				int32 arrayOffset = top - (int32)rect.top;
				int32 index = (int32)floorf(colorCount * from->offset / 255
					+ 0.5) + arrayOffset;
				if (index > size)
					index = size;
				for (int32 i = 0; i < index; i++) {
					uint8* c = (uint8*)&colors[i];
					c[0] = from->color.blue;
					c[1] = from->color.green;
					c[2] = from->color.red;
					c[3] = from->color.alpha;
				}
				int32 stopCount = linear->CountColorStops();
				for (int32 i = 1; i < stopCount; i++) {
					BGradient::ColorStop* to = linear->ColorStopAtFast(i);
					int32 offset = (int32)floorf((colorCount - 1) * to->offset
						/ 255 + 0.5);
					if (offset > colorCount - 1)
						offset = colorCount - 1;
					offset += arrayOffset;
					int32 dist = offset - index;
					if (dist >= 0) {
						int32 start = max_c(index, 0);
						int32 stop = min_c(offset, size - 1);
						for (int32 j = start; j <= stop; j++) {
							uint8* c = (uint8*)&colors[j];
							float f = (float)(offset - j) / (float)(dist + 1);
							float t = 1.0 - f;
							c[0] = (uint8)floorf(from->color.blue * f
								+ to->color.blue * t + 0.5);
							c[1] = (uint8)floorf(from->color.green * f
								+ to->color.green * t + 0.5);
							c[2] = (uint8)floorf(from->color.red * f
								+ to->color.red * t + 0.5);
							c[3] = (uint8)floorf(from->color.alpha * f
								+ to->color.alpha * t + 0.5);
						}
					}
					index = offset + 1;
					from = to;
				}
				for (int32 i = max_c(index, 0); i < size; i++) {
					uint8* c = (uint8*)&colors[i];
					c[0] = from->color.blue;
					c[1] = from->color.green;
					c[2] = from->color.red;
					c[3] = from->color.alpha;
				}
			}
			column.setImmutable();
			sk_sp<SkImage> image = fTarget->GradientImage(column);
			if (image == nullptr)
				return _Clipped(BRect(a, b));
			SkMatrix at = SkMatrix::Translate((float)(int32)rect.left,
				(float)(int32)rect.top);
			// the colours as they are: kSrc (step 5c, no destination copy)
			SkPaint copy;
			copy.setBlendMode(SkBlendMode::kSrc);
			copy.setShader(image->makeShader(SkTileMode::kClamp,
				SkTileMode::kClamp, SkSamplingOptions(SkFilterMode::kNearest),
				&at));
			SkIRect bounds = SkIRect::MakeLTRB((int32)rect.left,
				(int32)rect.top, (int32)rect.right + 1, (int32)rect.bottom + 1);
			_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
				canvas->drawIRect(bounds, copy);
			});
			return _Clipped(BRect(a, b));
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// #6416: see Painter::FillRect(). An opaque image keeps alpha 255.
	if (gradient == NULL && fDrawingMode == B_OP_COPY
		&& !fTarget->IsOpaque()) {
		bool high = same_pattern(fPattern, kR5SolidHigh);
		bool low = same_pattern(fPattern, kR5SolidLow);
		const rgb_color nothing = { 0, 0, 0, 0 };
		if ((high || low) && (high ? fHighColor : fLowColor) == nothing) {
			alpha_function function = fAlphaFncMode;
			fDrawingMode = B_OP_ALPHA;
			fAlphaFncMode = B_ALPHA_COMPOSITE_CLEAR;
			BRect touched = FillRect(r, NULL);
			fDrawingMode = B_OP_COPY;
			fAlphaFncMode = function;
			return touched;
		}
	}
	// SPDX-SnippetEnd

	b.x += 1.0;
	b.y += 1.0;
	if (fIdentityTransform && !fHasAlphaMask) {
		// whole pixels: full coverage, no coverage image
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		SkIRect bounds = SkIRect::MakeLTRB((int32)a.x, (int32)a.y,
			(int32)b.x, (int32)b.y);
		if (_EvenLines()) {
			r5_thin_pixels pixels;
			_EvenFill(r5_edges(line_unit(a.x), line_unit(a.y),
				line_unit(b.x), line_unit(b.y)), false, 0, pixels);
			pixels.count = min_c(pixels.count, (int32)1);
			if (fDrawingMode != B_OP_ALPHA)
				_AddPainted(pixels);
			bounds = pixel_rect(pixels.rects[0].Rect());
		} else if (fScaled)
			bounds = _ToReal(bounds);
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (gradient != NULL && _DirectGradient(bounds, *gradient, NULL,
				false, true, [&](SkCanvas* canvas, const SkPaint& paint) {
					canvas->drawIRect(bounds, paint);
				})) {
			return _Clipped(BRect(a.x, a.y, b.x, b.y));
		}
		// SPDX-SnippetEnd
		Source source;
		if (gradient != NULL) {
			bool ok = false;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			source.colors = _GradientShader(*gradient, &ok, &source.opaque,
				&source.cpuGradient);
			source.gradient = gradient;
			// SPDX-SnippetEnd
			if (!ok)
				return BRect(0, 0, -1, -1);
			source.useColors = true;
			source.forceSolidHigh = true;
		}
		_Composite(bounds, nullptr, source);
		return _Clipped(BRect(a.x, a.y, b.x, b.y));
	}
	SkPathBuilder builder;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (_Snaps()) {
		builder.addRect(_ToReal(a.x, a.y, b.x, b.y));
		return _FillPath(builder.detach(), gradient, true);
	}
// SPDX-SnippetEnd
	builder.addRect(SkRect::MakeLTRB(a.x, a.y, b.x, b.y));
	return _FillPath(builder.detach(), gradient);
}


//! Painter::FillRect(const BRect&, const rgb_color&)
void
SkiaPainter::FillRect(const BRect& r, const rgb_color& c)
{
	if (fClippingRegion == NULL || !fClippingRegion->Frame().IsValid())
		return;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (RemembersLines() && fTarget != NULL && fTarget->HasSurface()) {
		r5_thin_pixels pixels;
		_EvenFill(line_units(r.left, r.top, r.right, r.bottom),
			c.alpha == 255, pack_color(c), pixels);
		BRegion region(region_of_pixels(pixels));
		_FillSolidPixels(region, c, true);
		fLines.AddPainted(region);
		return;
	}
// SPDX-SnippetEnd
	_FillSolid(region_of(clipping_rect{ (int32)r.left, (int32)r.top,
		(int32)r.right, (int32)r.bottom }), c, true);
}


//! Painter::FillRectNoClipping()
void
SkiaPainter::FillRectNoClipping(const clipping_rect& r, const rgb_color& c)
{
	_FillSolid(region_of(r), c, false);
}


void
SkiaPainter::FillRegionNoClipping(const BRegion& region, const rgb_color& c)
{
	_FillSolid(region, c, false);
}


//! Painter::StrokeRoundRect() and Painter::FillRoundRect()
BRect
SkiaPainter::DrawRoundRect(const BRect& r, float xRadius, float yRadius,
	bool filled, const BGradient* gradient)
{
	CHECK_CLIPPING

	BPoint lt(r.left, r.top);
	BPoint rb(r.right, r.bottom);
	if (filled) {
		_Align(&lt, false);
		_Align(&rb, false);
		rb.x += 1.0;
		rb.y += 1.0;
	} else {
		bool centerOffset = fmodf(fPenSize, 2.0) != 0.0;
		_Align(&lt, centerOffset);
		_Align(&rb, centerOffset);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (_Snaps() && !fSubpixelPrecise && (filled || (fPenSize >= 1
			&& (fLineJoinMode == B_MITER_JOIN
				|| (xRadius > 0 && yRadius > 0))))) {
		// the edges on whole pixels; an outline is what lies between two
		// round rectangles, so it touches a fill of the same rectangle
		float half = filled ? 0 : fPenSize / 2;
		float scale = fMap.scale;
		SkRect outside = _ToReal(lt.x - half, lt.y - half, rb.x + half,
			rb.y + half);
		SkRect inside = SkRect::MakeEmpty();
		if (rb.x - half > lt.x + half && rb.y - half > lt.y + half) {
			inside = _ToReal(lt.x + half, lt.y + half, rb.x - half,
				rb.y - half);
		}
		float outerRadii[2] = { xRadius > 0 ? (xRadius + half) * scale : 0,
			yRadius > 0 ? (yRadius + half) * scale : 0 };
		float innerRadii[2] = { max_c(0.0f, (xRadius - half) * scale),
			max_c(0.0f, (yRadius - half) * scale) };
		_EvenRound(lt, rb, filled, R5ThinLines::kRoundRect, outside, inside,
			outerRadii, innerRadii);
		SkRRect outer = SkRRect::MakeRectXY(outside, outerRadii[0],
			outerRadii[1]);
		SkPaint fill;
		fill.setStyle(SkPaint::kFill_Style);
		if (filled) {
			return _DrawCoverage(outside, NULL, &fill, &outer, false,
				gradient, true);
		}
		SkPathBuilder builder;
		builder.addRRect(outer);
		if (!inside.isEmpty()) {
			builder.addRRect(SkRRect::MakeRectXY(inside, innerRadii[0],
				innerRadii[1]));
		}
		builder.setFillType(SkPathFillType::kEvenOdd);
		SkPath path = builder.detach();
		return _DrawCoverage(outside, &path, &fill, NULL, false, gradient,
			true);
	}
// SPDX-SnippetEnd
	SkRRect rrect = SkRRect::MakeRectXY(SkRect::MakeLTRB(lt.x, lt.y, rb.x,
		rb.y), xRadius, yRadius);
	SkPaint paint;
	SkRect local = rrect.rect();
	if (filled)
		paint.setStyle(SkPaint::kFill_Style);
	else {
		paint.setStyle(SkPaint::kStroke_Style);
		paint.setStrokeWidth(fPenSize);
		paint.setStrokeJoin(skia_join(fLineJoinMode));
		paint.setStrokeMiter(fMiterLimit);
		local.outset(fPenSize / 2 + 1, fPenSize / 2 + 1);
	}
	return _DrawCoverage(_Matrix().mapRect(local), NULL, &paint, &rrect,
		false, gradient);
}


//! Painter::DrawEllipse()
BRect
SkiaPainter::DrawEllipse(BRect r, bool fill, const BGradient* gradient)
{
	CHECK_CLIPPING

	AlignEllipseRect(&r, fill);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (_Snaps() && !fSubpixelPrecise && (fill || fPenSize >= 1)) {
		// as DrawRoundRect(): the box on whole pixels
		float half = fill ? 0 : fPenSize / 2;
		SkRect outside = _ToReal(r.left - half, r.top - half, r.right + half,
			r.bottom + half);
		SkRect inside = SkRect::MakeEmpty();
		if (r.right - half > r.left + half && r.bottom - half > r.top + half) {
			inside = _ToReal(r.left + half, r.top + half, r.right - half,
				r.bottom - half);
		}
		_EvenRound(r.LeftTop(), r.RightBottom(), fill, R5ThinLines::kEllipse,
			outside, inside);
		SkRRect outer = SkRRect::MakeOval(outside);
		SkPaint paint;
		paint.setStyle(SkPaint::kFill_Style);
		if (fill) {
			return _DrawCoverage(outside, NULL, &paint, &outer, false,
				gradient, true);
		}
		SkPathBuilder builder;
		builder.addOval(outside);
		if (!inside.isEmpty())
			builder.addOval(inside);
		builder.setFillType(SkPathFillType::kEvenOdd);
		SkPath path = builder.detach();
		return _DrawCoverage(outside, &path, &paint, NULL, false, gradient,
			true);
	}
// SPDX-SnippetEnd
	SkRect oval = SkRect::MakeLTRB(r.left, r.top, r.right, r.bottom);
	SkPaint paint;
	SkRect local = oval;
	if (fill)
		paint.setStyle(SkPaint::kFill_Style);
	else {
		paint.setStyle(SkPaint::kStroke_Style);
		paint.setStrokeWidth(fPenSize);
		local.outset(fPenSize / 2 + 1, fPenSize / 2 + 1);
	}
	// an oval under a transform is a path; without one Skia's analytic oval
	SkRRect rrect = SkRRect::MakeOval(oval);
	return _DrawCoverage(_Matrix().mapRect(local), NULL, &paint, &rrect,
		false, gradient);
}


//! Painter::StrokeArc() and Painter::FillArc()
BRect
SkiaPainter::DrawArc(BPoint center, float xRadius, float yRadius,
	float angle, float span, bool filled, const BGradient* gradient)
{
	CHECK_CLIPPING

	_Align(&center);
	SkRect oval = SkRect::MakeLTRB(center.x - xRadius, center.y - yRadius,
		center.x + xRadius, center.y + yRadius);
	// Haiku's angles run counter-clockwise, Skia's clockwise
	SkPathBuilder builder;
	if (filled) {
		builder.moveTo(center.x, center.y);
		builder.arcTo(oval, -angle, -span, false);
		builder.close();
		return _FillPath(builder.detach(), gradient);
	}
	builder.addArc(oval, -angle, -span);
	return _StrokePath(builder.detach(), fLineCapMode, gradient);
}


//! Painter::FillRegion()
BRect
SkiaPainter::FillRegion(const BRegion* region, const BGradient* gradient)
{
	CHECK_CLIPPING

	if (region == NULL)
		return BRect(0, 0, -1, -1);
	int32 count = region->CountRects();
	if (count == 0)
		return BRect(0, 0, -1, -1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (RemembersLines()) {
		for (int32 i = 0; i < count; i++)
			_CoverLines(region->RectAtInt(i));
	}
// SPDX-SnippetEnd

	if (gradient == NULL && (fDrawingMode == B_OP_COPY
			|| fDrawingMode == B_OP_OVER)
		&& !fHasAlphaMask && fIdentityTransform) {
		if (same_pattern(fPattern, kR5SolidHigh)) {
			_FillSolid(*region, fHighColor, true);
			return _Clipped(region->Frame());
		} else if (same_pattern(fPattern, kR5SolidLow)) {
			_FillSolid(*region, fLowColor, true);
			return _Clipped(region->Frame());
		}
	}

	BRegion copy(*region);
	BRect touched = FillRect(copy.RectAt(0), gradient);
	for (int32 i = 1; i < count; i++)
		touched = touched | FillRect(copy.RectAt(i), gradient);
	return touched;
}


//! Painter::InvertRect()
BRect
SkiaPainter::InvertRect(const BRect& r)
{
	CHECK_CLIPPING

	BRegion region(r);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fScaled)
		fMap.ToReal(region);
// SPDX-SnippetEnd
	region.IntersectWith(fClippingRegion);
	Source source;
	source.special = kSpecialInvertRect;
	for (int32 i = 0; i < region.CountRects(); i++) {
		BRect rect = region.RectAt(i);
		_Composite(SkIRect::MakeLTRB((int32)rect.left, (int32)rect.top,
			(int32)rect.right + 1, (int32)rect.bottom + 1), nullptr, source);
	}
	return _Clipped(r);
}


/*!	DrawingEngine::CopyRegion(): every rectangle is copied from the image as
	it was before the call (a snapshot is a copy), so the order does not
	matter. kSrc, exact. _touched is in the target's pixels.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SkiaPainter::CopyRegion(const BRegion& _region, int32 xOffset, int32 yOffset,
	BRegion& _touched)
{
	_touched.MakeEmpty();
	if (fTarget == NULL || !fTarget->HasSurface())
		return;
	BRegion region(_region);
	if (fScaled) {
		// Window::CopyContents() only asks for a whole number of pixels
		// (r5_scale_map::IsWhole())
		fMap.ToReal(region);
		xOffset = fMap.Length(xOffset);
		yOffset = fMap.Length(yOffset);
	}
	SkIRect surface = SkIRect::MakeXYWH(fTarget->Left(), fTarget->Top(),
		fTarget->Width(), fTarget->Height());
	int32 count = region.CountRects();
	struct Copy {
		sk_sp<SkImage>	image;
		SkIRect			to;
	};
	Copy* copies = new(std::nothrow) Copy[count > 0 ? count : 1];
	if (copies == NULL)
		return;
	for (int32 i = 0; i < count; i++) {
		clipping_rect r = region.RectAtInt(i);
		SkIRect src = SkIRect::MakeLTRB(r.left, r.top, r.right + 1,
			r.bottom + 1);
		SkIRect dst = src.makeOffset(xOffset, yOffset);
		// DrawingEngine::CopyRect(): both inside the buffer
		if (!src.intersect(surface) || !dst.intersect(surface))
			continue;
		SkIRect back = dst.makeOffset(-xOffset, -yOffset);
		if (!src.intersect(back))
			continue;
		copies[i].image = fTarget->Surface()->makeImageSnapshot(
			src.makeOffset(-fTarget->Left(), -fTarget->Top()));
		if (copies[i].image != nullptr)
			fTarget->AddPendingBytes(src.width(), src.height());
		copies[i].to = src.makeOffset(xOffset, yOffset);
	}
	SkPaint paint;
	paint.setBlendMode(SkBlendMode::kSrc);
	SkCanvas* canvas = fTarget->Canvas();
	for (int32 i = 0; i < count; i++) {
		if (copies[i].image == nullptr)
			continue;
		canvas->drawImage(copies[i].image, (float)copies[i].to.fLeft,
			(float)copies[i].to.fTop, SkSamplingOptions(), &paint);
		_touched.Include(clipping_rect{ copies[i].to.fLeft,
			copies[i].to.fTop, copies[i].to.fRight - 1,
			copies[i].to.fBottom - 1 });
	}
	delete[] copies;
	fTarget->AddDamage(_touched);
	if (RemembersLines()) {
		fLines.CopyPainted(region, xOffset, yOffset);
		fLines.ForgetLines();
	}
}
// SPDX-SnippetEnd


//	#pragma mark - bitmaps


// M13, option E: defined with the gradients below
static sk_sp<SkRuntimeEffect> bitmap_over_effect();


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static sk_sp<SkRuntimeEffect> bitmap_over_linear_effect(bool strict);
static sk_sp<SkShader> bitmap_straight_linear_shader(
	const sk_sp<SkImage>& image, const SkMatrix& toImage, SkTileMode tile,
	const SkV4& limits, bool straight);
// SPDX-SnippetEnd


/*!	Painter::DrawBitmap() and Painter::BitmapPainter: the same colour-space
	conversion on the CPU (BitmapPainter::_ConvertColorSpace(), it is data,
	not drawing), one upload, and the drawing on the GPU with the variant
	Painter picks.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static bool
is_on_pixel(float edge)
{
	// what a float loses in a size of a few thousand pixels
	return fabsf(edge - roundf(edge)) < 0.001f;
}


BRect
SkiaPainter::R5DrawBitmap(const ServerBitmap* bitmap, BRect bitmapRect,
	BRect viewRect, const BRect& realRect, uint32 options)
{
	fBitmapPlace = &realRect;
	BRect touched = DrawBitmap(bitmap, bitmapRect, viewRect, options);
	fBitmapPlace = NULL;
	return touched;
}
// SPDX-SnippetEnd


BRect
SkiaPainter::DrawBitmap(const ServerBitmap* bitmap, BRect bitmapRect,
	BRect viewRect, uint32 options)
{
	CHECK_CLIPPING
	ScopedProfile prof(SkiaGpu::kCountBitmap, SkiaGpu::kTimeBitmap);

	BRect touched = TransformAlignAndClipRect(viewRect);
	if (!touched.IsValid() || bitmap == NULL || !bitmap->IsValid())
		return touched;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Phase 3 of docs/design/SCALING.md: the same picture with more pixels.
	// Sharp() compares the pixels now, after the program asked for this
	// drawing: what it wrote before that is seen. The part that is drawn has
	// to lie on whole pixels of the sharp picture.
	BReference<ServerBitmap> sharp;
	if (fScaled && (options & B_TILE_BITMAP) == 0)
		sharp = bitmap->Sharp();
	if (sharp.IsSet()) {
		if (!fSubpixelPrecise)
			align_rect_to_pixels(&bitmapRect);
		double byX = (double)sharp->Width() / bitmap->Width();
		double byY = (double)sharp->Height() / bitmap->Height();
		BRect part(bitmapRect.left * byX, bitmapRect.top * byY,
			(bitmapRect.right + 1) * byX - 1,
			(bitmapRect.bottom + 1) * byY - 1);
		if (is_on_pixel(part.left) && is_on_pixel(part.top)
			&& is_on_pixel(part.right) && is_on_pixel(part.bottom)) {
			bitmapRect.Set(roundf(part.left), roundf(part.top),
				roundf(part.right), roundf(part.bottom));
			bitmap = sharp;
		} else
			sharp.Unset();
	}
// SPDX-SnippetEnd

	// BitmapPainter::_DetermineTransform()
	BRect bitmapBounds = bitmap->Bounds();
	bitmapBounds.OffsetBy(-bitmapBounds.left, -bitmapBounds.top);
	BRect sourceRect = bitmapRect;
	if (!sourceRect.IsValid()
		|| ((options & B_TILE_BITMAP) == 0
			&& !sourceRect.Intersects(bitmapBounds))
		|| !viewRect.IsValid())
		return touched;
	BRect destinationRect = viewRect;
	if (!fSubpixelPrecise) {
		align_rect_to_pixels(&sourceRect);
		align_rect_to_pixels(&destinationRect);
	}
	double scaleX = 1.0;
	double scaleY = 1.0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const bool tile = (options & B_TILE_BITMAP) != 0;
	if (!tile) {
		scaleX = (destinationRect.Width() + 1) / (sourceRect.Width() + 1);
		scaleY = (destinationRect.Height() + 1) / (sourceRect.Height() + 1);
		if (scaleX == 0.0 || scaleY == 0.0)
			return touched;
		if (sourceRect.left < bitmapBounds.left) {
			float diff = bitmapBounds.left - sourceRect.left;
			destinationRect.left += diff * scaleX;
			sourceRect.left = bitmapBounds.left;
		}
		if (sourceRect.top < bitmapBounds.top) {
			float diff = bitmapBounds.top - sourceRect.top;
			destinationRect.top += diff * scaleY;
			sourceRect.top = bitmapBounds.top;
		}
		if (sourceRect.right > bitmapBounds.right) {
			float diff = sourceRect.right - bitmapBounds.right;
			destinationRect.right -= diff * scaleX;
			sourceRect.right = bitmapBounds.right;
		}
		if (sourceRect.bottom > bitmapBounds.bottom) {
			float diff = sourceRect.bottom - bitmapBounds.bottom;
			destinationRect.bottom -= diff * scaleY;
			sourceRect.bottom = bitmapBounds.bottom;
		}
	}
	const bool onPixels = _Snaps();
	if (onPixels) {
		// the destination on whole pixels, so a bitmap a program made at
		// the real size is drawn 1:1
		SkRect real = _ToReal(destinationRect.left, destinationRect.top,
			destinationRect.right + 1, destinationRect.bottom + 1);
		if (fBitmapPlace != NULL) {
			real = SkRect::MakeLTRB(fBitmapPlace->left, fBitmapPlace->top,
				fBitmapPlace->right + 1, fBitmapPlace->bottom + 1);
		}
		if (tile) {
			destinationRect.OffsetTo(real.fLeft, real.fTop);
			scaleX = fMap.scale;
			scaleY = fMap.scale;
		} else {
			destinationRect.Set(real.fLeft, real.fTop, real.fRight - 1,
				real.fBottom - 1);
			// A sharp picture has its size rounded down to whole pixels.
			// The place on the screen can be one pixel larger: 1:1 at its
			// left top then, not stretched by that pixel. A copy fills its
			// place.
			if (sharp.IsSet() && fDrawingMode != B_OP_COPY) {
				float spareX = destinationRect.Width() - sourceRect.Width();
				float spareY = destinationRect.Height() - sourceRect.Height();
				if (spareX >= 0 && spareX <= 1 && spareY >= 0 && spareY <= 1) {
					destinationRect.right -= spareX;
					destinationRect.bottom -= spareY;
				}
			}
			scaleX = (destinationRect.Width() + 1) / (sourceRect.Width() + 1);
			scaleY = (destinationRect.Height() + 1)
				/ (sourceRect.Height() + 1);
		}
	}
	bool hasScale = scaleX != 1.0 || scaleY != 1.0;
// SPDX-SnippetEnd
	color_space space = bitmap->ColorSpace();

	// BitmapPainter::_ConvertColorSpace()
	int32 width = bitmap->Width();
	int32 height = bitmap->Height();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026 (audit 2.2): B_OP_COPY of a B_RGB32 bitmap on an image
	// with alpha (a glass view): the fourth byte is not alpha. Painter's
	// copy writes it as it is, on a buffer whose alpha nobody shows; here
	// it would punch holes into the glass. The bitmap is imported as
	// B_RGBA32 (alpha 255), without the magic colour, which B_OP_COPY
	// does not make transparent. Its texture is kept apart from the one
	// B_OP_OVER makes of the same bytes (with the magic colour).
	bool opaqueCopy = space == B_RGB32 && fDrawingMode == B_OP_COPY
		&& !fTarget->IsOpaque();
	bool raw = !opaqueCopy && (space == B_RGBA32
		|| (space == B_RGB32 && (fDrawingMode == B_OP_COPY
			|| fDrawingMode == B_OP_ALPHA))
		|| (space == B_RGB32 && fDrawingMode == B_OP_OVER && !hasScale
			&& fIdentityTransform && !fHasAlphaMask && !tile));
	int32 textureSpace = opaqueCopy ? (int32)space | 0x40000000
		: (int32)space;
	// SPDX-SnippetEnd
	// step 5c: the texture of the same bytes, from an earlier drawing
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// nobody writes into a sharp picture: no hash of its pixels
	bool owned = bitmap->Owner() == NULL || sharp.IsSet();
// SPDX-SnippetEnd
	// The key is the bitmap's serial, not its address: a deleted bitmap's
	// address can come back for a new one of the same size (R5).
	const void* textureId = (const void*)(addr_t)bitmap->Serial();
	bool hasFullHash = false;
	uint64 fullHash = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool streaming = false;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (audit 1.15): a bitmap an offscreen window draws into on
	// the same GPU is read from that window's image, in the order RunWork
	// inserts the recordings: no wait for its pixels in memory. The
	// source stays locked until this drawing is recorded (declared before
	// the image, so it is unlocked after the image is gone).
	struct SourceLock {
		SkiaTarget* target;
		~SourceLock()
		{
			if (target != NULL)
				target->Unlock();
		}
	} sourceLock = { skia_offscreen_lock_source(bitmap, fTarget) };
	// 7 Dec 2026 (Skia CPU): on raster a bitmap in BGRA32 is drawn from its
	// own memory during this call, as Painter does: no copy, no hash, no
	// cache that could show old bytes
	sk_sp<SkImage> image;
	if (sourceLock.target != NULL) {
		image = SkSurfaces::AsImage(sk_ref_sp(sourceLock.target->Surface()));
		// the texture the memory path makes of these bytes, made on the GPU
		if (image != nullptr && !raw)
			image = skia_convert_source_image(fTarget, image,
				opaqueCopy);
	}
	if (image != nullptr) {
		// drawn from the offscreen window's image
	} else if (raw && fTarget->IsRaster()) {
		SkPixmap pixmap(target_info(width, height), bitmap->Bits(),
			bitmap->BytesPerRow());
		image = SkImages::RasterFromPixmap(pixmap, nullptr, nullptr);
		if (image == nullptr)
			return touched;
	} else {
		image = fTarget->FindTexture(textureId, bitmap->Bits(),
			bitmap->BitsLength(), width, height, bitmap->BytesPerRow(),
			textureSpace, raw, bitmap->Generation(), owned, &hasFullHash,
			&fullHash, &streaming);
	}
	// SPDX-SnippetEnd
	if (image == nullptr) {
	if (raw) {
		// Upload directly from the bitmap's BGRA32 memory without an
		// intermediate SkBitmap row copy: TextureFromImage copies into
		// Graphite's staging buffer synchronously before returning.
		SkPixmap pixmap(target_info(width, height), bitmap->Bits(),
			bitmap->BytesPerRow());
		sk_sp<SkImage> raster = SkImages::RasterFromPixmap(pixmap, nullptr,
			nullptr);
		if (raster == nullptr)
			return touched;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		image = upload_texture(fTarget, raster);
		// SPDX-SnippetEnd
	} else {
		SkBitmap pixels;
		if (!pixels.tryAllocPixels(target_info(width, height)))
			return touched;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// 14 Dec 2026 (performance audit P13): converted straight into the
		// SkBitmap, as BBitmap::ImportBits() does, instead of into a BBitmap
		// first (its own allocation) and a row copy after
		if (BPrivate::ConvertBits(bitmap->Bits(), pixels.getPixels(),
				bitmap->BitsLength(), (int32)pixels.computeByteSize(),
				bitmap->BytesPerRow(), (int32)pixels.rowBytes(), space,
				B_RGBA32, width, height) < B_OK)
			return touched;
		// SPDX-SnippetEnd
		// BitmapPainter::_TransparentMagicToAlpha()
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!opaqueCopy && (space == B_RGB32 || space == B_RGB15)) {
			for (int32 y = 0; y < height; y++) {
				const uint8* row = bitmap->Bits() + y * bitmap->BytesPerRow();
				uint32* out = pixels.getAddr32(0, y);
				for (int32 x = 0; x < width; x++) {
					bool magic = space == B_RGB32
						? ((const uint32*)row)[x] == B_TRANSPARENT_MAGIC_RGBA32
						: ((const uint16*)row)[x] == B_TRANSPARENT_MAGIC_RGBA15;
					if (magic)
						out[x] &= 0x00ffffff;
				}
			}
		}
		// SPDX-SnippetEnd
		pixels.setImmutable();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		image = upload_texture(fTarget, pixels.asImage());
		// SPDX-SnippetEnd
	}
	if (image == nullptr)
		return touched;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fTarget->KeepTexture(textureId, bitmap->Bits(), bitmap->BitsLength(), width,
		height, bitmap->BytesPerRow(), textureSpace, raw, bitmap->Generation(),
		owned, image, hasFullHash, fullHash, streaming);
	// SPDX-SnippetEnd
	}

	// bitmap pixel (sx, sy) covers screen [offset + s * scale, ...)
	float offsetX = destinationRect.left - sourceRect.left * scaleX;
	float offsetY = destinationRect.top - sourceRect.top * scaleY;
	SkMatrix place = SkMatrix::Translate(offsetX, offsetY);
	place.preScale(scaleX, scaleY);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const SkMatrix matrix = onPixels ? SkMatrix::I() : _Matrix();
	SkMatrix at = matrix;
// SPDX-SnippetEnd
	at.preConcat(place);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (RemembersLines() && fIdentityTransform && !tile) {
		clipping_rect units = { (int32)floorf(viewRect.left),
			(int32)floorf(viewRect.top), (int32)ceilf(viewRect.right),
			(int32)ceilf(viewRect.bottom) };
		if (fDrawingMode == B_OP_COPY) {
			_CoverLines(units);
			BRegion painted(region_of(fMap.ToReal(units)));
			painted.IntersectWith(fClippingRegion);
			fLines.AddPainted(painted);
		}
	}
// SPDX-SnippetEnd
	bool bilinear = (options & B_FILTER_BITMAP_BILINEAR) != 0;
	// V7 of docs/design/SCALING.md: sharp whole steps, smooth ones between
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fScaled && (fMap.IsFractional() || sharp.IsSet())
		&& (hasScale || !onPixels))
		bilinear = true;
// SPDX-SnippetEnd
	SkSamplingOptions sampling(bilinear && (hasScale || !fIdentityTransform)
		? SkFilterMode::kLinear : SkFilterMode::kNearest);
	// the scale of the screen alone must not fade a bitmap's edges
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	SkTileMode edgeMode = fScaled ? SkTileMode::kClamp : SkTileMode::kDecal;
	SkTileMode tileMode = tile ? SkTileMode::kRepeat : edgeMode;
// SPDX-SnippetEnd

	Source source;
	source.useColors = true;
	source.colors = image->makeShader(tileMode, tileMode, sampling, &at);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	SkMatrix straightToImage;
	// The filter must not take a colour from beside the part that is drawn
	// (a strip of icons): the middles of its first and last pixels. A tiled
	// bitmap repeats as a whole.
	const SkV4 limits = tile
		? SkV4{ -1.0e6f, -1.0e6f, 1.0e6f, 1.0e6f }
		: SkV4{ floorf(sourceRect.left) + 0.5f, floorf(sourceRect.top) + 0.5f,
			ceilf(sourceRect.right) + 0.5f, ceilf(sourceRect.bottom) + 0.5f };
	if (fScaled && sampling.filter == SkFilterMode::kLinear
		&& at.invert(&straightToImage)) {
		// a program's bitmap that did not ask for a filter must not get
		// dark edges next to transparent pixels
		sk_sp<SkShader> filtered = bitmap_straight_linear_shader(image,
			straightToImage, tileMode, limits, space != B_CMAP8);
		if (filtered != nullptr)
			source.colors = filtered;
	}

	SkRect dest = SkRect::MakeLTRB(destinationRect.left, destinationRect.top,
		destinationRect.right + 1, destinationRect.bottom + 1);
// SPDX-SnippetEnd
	if (fIdentityTransform && !fHasAlphaMask && !tile) {
		SkIRect bounds = dest.round();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (!hasScale) {
			if (fDrawingMode == B_OP_COPY && !fHasAlphaMask) {
				// Bgr32Copy, CMap8Copy: the bytes as they are, kSrc
				SkPaint copy;
				copy.setBlendMode(SkBlendMode::kSrc);
				copy.setShader(source.colors);
				_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
					canvas->drawRect(dest, copy);
				});
				return touched;
			}
			if (space == B_CMAP8 && fDrawingMode == B_OP_OVER)
				source.special = kSpecialCopyIfAlpha;
			else if (fDrawingMode == B_OP_COPY)
				source.special = kSpecialCopy32;
			else if (space == B_RGB32 && fDrawingMode == B_OP_OVER)
				source.special = kSpecialOver32Magic;
			else if (fDrawingMode == B_OP_OVER
				|| (fDrawingMode == B_OP_ALPHA
					&& fAlphaSrcMode == B_PIXEL_ALPHA
					&& fAlphaFncMode == B_ALPHA_OVERLAY))
				source.special = kSpecialAlphaBlend;
			// M13 (option E of docs/archive/M13-PLAN.md): on an opaque image in the
			// new look these three are the hardware's own blend over the
			// bitmap made premultiplied, with no copy of the destination.
			// B_OP_OVER on B_CMAP8 (alpha 0 or 255) writes a pixel whole
			// or not at all; B_OP_ALPHA and B_OP_OVER with an alpha channel
			// round in floating point (a step of 1 at most). B_OP_OVER on
			// B_RGB32 (the magic colour) keeps the R5 shader: done this way
			// it failed bitmap-rgb32-over/opaque in the new-look compare
			// (QEMU, 17 Nov 2026). The classic look, where the compare set
			// runs, keeps the R5 shader.
			if (sHardwareBlend && fTarget->IsOpaque() && !SkiaPainter::Classic()
				&& (source.special == kSpecialAlphaBlend
					|| source.special == kSpecialCopyIfAlpha)) {
				sk_sp<SkRuntimeEffect> effect = bitmap_over_effect();
				if (effect != nullptr) {
					SkRuntimeShaderBuilder builder(effect);
					builder.child("image") = source.colors;
					builder.uniform("mode") = source.special == kSpecialAlphaBlend
						? 0 : source.special == kSpecialOver32Magic ? 1 : 2;
					SkPaint over;
					over.setBlendMode(SkBlendMode::kSrcOver);
					over.setShader(builder.makeShader());
					_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
						canvas->drawRect(dest, over);
					});
					return touched;
				}
			}
			if (source.special != kSpecialNone) {
				// audit P13: nearest sampling at a whole-pixel offset reads
				// the bitmap's own pixels
				if (fTarget->IsRaster() && offsetX == floorf(offsetX)
					&& offsetY == floorf(offsetY)) {
					source.rasterImage = image;
					source.rasterLeft = (int32)offsetX;
					source.rasterTop = (int32)offsetY;
				}
				_Composite(bounds, nullptr, source);
				return touched;
			}
		} else if (sHardwareBlend && !SkiaPainter::Classic()
			&& fDrawingMode == B_OP_COPY) {
			// Direct hardware-sampled scaled copy (no destination snapshot or
			// uber-shader). Classic mode keeps the R5 shader below.
			SkRect src = SkRect::MakeLTRB(sourceRect.left, sourceRect.top,
				sourceRect.right + 1, sourceRect.bottom + 1);
			SkPaint copy;
			copy.setBlendMode(SkBlendMode::kSrc);
			_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
				canvas->drawImageRect(image, src, dest, sampling, &copy,
					SkCanvas::kStrict_SrcRectConstraint);
			});
			return touched;
		} else if (sHardwareBlend && fTarget->IsOpaque()
			&& !SkiaPainter::Classic()
			&& ((fDrawingMode == B_OP_ALPHA
					&& fAlphaSrcMode == B_PIXEL_ALPHA
					&& fAlphaFncMode == B_ALPHA_OVERLAY)
				|| (fDrawingMode == B_OP_OVER
					&& (space != B_RGB32 || fScaled)))) {
			// Direct hardware-sampled scaled alpha/over blend on an opaque
			// target in the new look (same bitmap_over_effect as unscaled).
			// 6 Dec 2026 (audit 2.4): bilinear filters the premultiplied
			// texels; filtering Haiku's straight-alpha bytes first gave
			// dark fringes next to transparent pixels
			SkMatrix toImage;
			bool premultiplied = bilinear && at.invert(&toImage);
			sk_sp<SkRuntimeEffect> effect = premultiplied
				? bitmap_over_linear_effect(fScaled) : bitmap_over_effect();
			if (effect != nullptr) {
				SkRuntimeShaderBuilder builder(effect);
				if (premultiplied) {
					builder.child("image") = image->makeShader(
						edgeMode, edgeMode,
						SkSamplingOptions(SkFilterMode::kNearest));
					builder.uniform("toImageX") = SkV3{ toImage.getScaleX(),
						toImage.getSkewX(), toImage.getTranslateX() };
					builder.uniform("toImageY") = SkV3{ toImage.getSkewY(),
						toImage.getScaleY(), toImage.getTranslateY() };
					if (fScaled)
						builder.uniform("limits") = limits;
				} else
					builder.child("image") = source.colors;
				builder.uniform("mode") = (space == B_CMAP8
					&& fDrawingMode == B_OP_OVER) ? 2 : 0;
				SkPaint over;
				over.setBlendMode(SkBlendMode::kSrcOver);
				over.setShader(builder.makeShader());
				_DirectDraw(bounds, SkMatrix::I(), [&](SkCanvas* canvas) {
					canvas->drawRect(dest, over);
				});
				return touched;
			}
		} else if (fDrawingMode == B_OP_COPY
			|| (fDrawingMode == B_OP_ALPHA && bilinear
				&& fAlphaSrcMode == B_PIXEL_ALPHA
				&& fAlphaFncMode == B_ALPHA_OVERLAY)) {
			// DrawBitmapNearestNeighborCopy and DrawBitmapBilinear: Painter's
			// own index and weights, on the texels as they are
			source.special = fDrawingMode == B_OP_COPY
				? (bilinear ? kSpecialRgbCopy : kSpecialCopy32)
				: kSpecialAlphaOverlayRgb;
			source.sampling = bilinear ? 2 : 1;
			// DrawBitmapBilinear::Draw(): on x86_64 the low filter ratio
			// variant for these scales in B_OP_COPY
			if (bilinear && fDrawingMode == B_OP_COPY && scaleX == scaleY
				&& (scaleX == 1.5 || scaleX == 2.0 || scaleX == 2.5
					|| scaleX == 3.0))
				source.sampling = 3;
			source.destOrigin[0] = destinationRect.left;
			source.destOrigin[1] = destinationRect.top;
			source.srcSize[0] = sourceRect.IntegerWidth() + 1;
			source.srcSize[1] = sourceRect.IntegerHeight() + 1;
			source.scale[0] = scaleX;
			source.scale[1] = scaleY;
			source.srcShift[0] = sourceRect.left;
			source.srcShift[1] = sourceRect.top;
			source.colors = image->makeShader(SkTileMode::kClamp,
				SkTileMode::kClamp, SkSamplingOptions(SkFilterMode::kNearest));
			_Composite(bounds, nullptr, source);
			return touched;
		}
// SPDX-SnippetEnd
		// DrawBitmapGeneric<Fill>: the mode's colour span, full coverage
		_Composite(bounds, nullptr, source);
		return touched;
	}

	// DrawBitmapGeneric: the destination rectangle under the transform
	SkPathBuilder builder;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (tile && onPixels) {
		builder.addRect(_ToReal(viewRect.left, viewRect.top,
			viewRect.right + 1, viewRect.bottom + 1));
	} else if (tile) {
		builder.addRect(SkRect::MakeLTRB(viewRect.left, viewRect.top,
			viewRect.right + 1, viewRect.bottom + 1));
	} else
		builder.addRect(dest);
// SPDX-SnippetEnd
	SkPath path = builder.detach();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	SkRect bounds = matrix.mapRect(path.getBounds());
// SPDX-SnippetEnd
	SkIRect ibounds = bounds.roundOut();
	ibounds.outset(1, 1);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SkSurface* scratch = fTarget->Scratch(false, ibounds);
	if (scratch == NULL)
		return touched;
	SkCanvas* canvas = scratch->getCanvas();
	// SPDX-SnippetEnd
	canvas->save();
	canvas->clipIRect(ibounds);
	canvas->clear(SK_ColorTRANSPARENT);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	canvas->concat(matrix);
// SPDX-SnippetEnd
	SkPaint paint;
	paint.setColor(SK_ColorWHITE);
	paint.setAntiAlias(true);
	canvas->drawPath(path, paint);
	canvas->restore();
	SkIRect surfaceBounds = SkIRect::MakeXYWH(fTarget->Left(),
		fTarget->Top(), fTarget->Width(), fTarget->Height());
	if (!ibounds.intersect(surfaceBounds))
		return touched;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	sk_sp<SkImage> coverage = fTarget->ScratchImage(scratch,
		fTarget->ScratchRect(scratch, ibounds));
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026: without the coverage _Composite() drew the bitmap over the
	// whole box around the transformed rectangle
	if (coverage == nullptr)
		return touched;
	fTarget->AddPendingBytes(ibounds.width(), ibounds.height());
	// SPDX-SnippetEnd
	_Composite(ibounds, coverage, source);
	return touched;
}


//	#pragma mark - gradients


/*!	Painter::_RasterizePath(path, gradient): AGG's gradient function for
	the type, on the 256 colours of Painter::_MakeGradient(array, gradient).
*/
/*!	M13, option E: Haiku's straight-alpha bitmap made premultiplied for the
	hardware's kSrcOver. mode 0: the alpha channel; 1: B_RGB32, the magic
	colour (B_TRANSPARENT_MAGIC_RGBA32 as bytes B 0x77, G 0x74, R 0x74,
	A 0x77) is transparent and every other pixel opaque; 2: alpha 0 is
	transparent and every other alpha opaque (B_CMAP8, converted).
*/
static sk_sp<SkRuntimeEffect>
bitmap_over_effect()
{
	static sk_sp<SkRuntimeEffect> sEffect = SkRuntimeEffect::MakeForShader(
		SkString(
			"uniform shader image;\n"
			"uniform int mode;\n"
			"half4 main(float2 p) {\n"
			"  half4 c = image.eval(p);\n"
			"  if (mode == 1) {\n"
			"    half3 d = abs(c.rgb - half3(116.0, 116.0, 119.0) / 255.0);\n"
			"    bool magic = max(max(d.r, d.g), d.b) < 0.5 / 255.0\n"
			"      && abs(c.a - 119.0 / 255.0) < 0.5 / 255.0;\n"
			"    return magic ? half4(0) : half4(c.rgb, 1);\n"
			"  }\n"
			"  if (mode == 2)\n"
			"    return c.a > 0.0 ? half4(c.rgb, 1) : half4(0);\n"
			"  return half4(c.rgb * c.a, c.a);\n"
			"}\n")).effect;
	return sEffect;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	6 Dec 2026 (audit 2.4): bitmap_over_effect() with bilinear filtering of
	the premultiplied texels. image is sampled nearest in its own pixels
	(decal outside, as the filtered shader was); toImageX and toImageY are
	the rows of the screen to bitmap matrix.
	strict is for display scaling only: limits (left, top, right, bottom) are
	the middles of the pixels it may read. Without it the source is as it was,
	so nothing changes at 100 %.
*/
static sk_sp<SkRuntimeEffect>
bitmap_over_linear_effect(bool strict)
{
	if (strict) {
		static sk_sp<SkRuntimeEffect> sStrict = SkRuntimeEffect::MakeForShader(
			SkString(
				"uniform shader image;\n"
				"uniform int mode;\n"
				"uniform float3 toImageX;\n"
				"uniform float3 toImageY;\n"
				"uniform float4 limits;\n"
				"half4 texel(float2 q) {\n"
				"  half4 c = image.eval(clamp(q, limits.xy, limits.zw));\n"
				"  if (mode == 2)\n"
				"    return c.a > 0.0 ? half4(c.rgb, 1) : half4(0);\n"
				"  return half4(c.rgb * c.a, c.a);\n"
				"}\n"
				"half4 main(float2 p) {\n"
				"  float2 q = float2(dot(toImageX, float3(p, 1)),\n"
				"    dot(toImageY, float3(p, 1))) - 0.5;\n"
				"  float2 b = floor(q);\n"
				"  half2 f = half2(q - b);\n"
				"  b += 0.5;\n"
				"  half4 top = mix(texel(b), texel(b + float2(1, 0)), f.x);\n"
				"  half4 bottom = mix(texel(b + float2(0, 1)),\n"
				"    texel(b + float2(1, 1)), f.x);\n"
				"  return mix(top, bottom, f.y);\n"
				"}\n")).effect;
		return sStrict;
	}
	static sk_sp<SkRuntimeEffect> sEffect = SkRuntimeEffect::MakeForShader(
		SkString(
			"uniform shader image;\n"
			"uniform int mode;\n"
			"uniform float3 toImageX;\n"
			"uniform float3 toImageY;\n"
			"half4 texel(float2 q) {\n"
			"  half4 c = image.eval(q);\n"
			"  if (mode == 2)\n"
			"    return c.a > 0.0 ? half4(c.rgb, 1) : half4(0);\n"
			"  return half4(c.rgb * c.a, c.a);\n"
			"}\n"
			"half4 main(float2 p) {\n"
			"  float2 q = float2(dot(toImageX, float3(p, 1)),\n"
			"    dot(toImageY, float3(p, 1))) - 0.5;\n"
			"  float2 b = floor(q);\n"
			"  half2 f = half2(q - b);\n"
			"  b += 0.5;\n"
			"  half4 top = mix(texel(b), texel(b + float2(1, 0)), f.x);\n"
			"  half4 bottom = mix(texel(b + float2(0, 1)),\n"
			"    texel(b + float2(1, 1)), f.x);\n"
			"  return mix(top, bottom, f.y);\n"
			"}\n")).effect;
	return sEffect;
}
// SPDX-SnippetEnd


/*!	The same filter for the R5 shader, which takes straight alpha: the
	texels are filtered premultiplied, then divided by the alpha. Without
	straight they are filtered as they are (B_CMAP8). limits: as in
	bitmap_over_linear_effect(). Only used with display scaling.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static sk_sp<SkShader>
bitmap_straight_linear_shader(const sk_sp<SkImage>& image,
	const SkMatrix& toImage, SkTileMode tile, const SkV4& limits,
	bool straight)
{
	static sk_sp<SkRuntimeEffect> sEffect = SkRuntimeEffect::MakeForShader(
		SkString(
			"uniform shader image;\n"
			"uniform float3 toImageX;\n"
			"uniform float3 toImageY;\n"
			"uniform float4 limits;\n"
			"uniform int straight;\n"
			"half4 texel(float2 q) {\n"
			"  half4 c = image.eval(clamp(q, limits.xy, limits.zw));\n"
			"  return straight != 0 ? half4(c.rgb * c.a, c.a) : c;\n"
			"}\n"
			"half4 main(float2 p) {\n"
			"  float2 q = float2(dot(toImageX, float3(p, 1)),\n"
			"    dot(toImageY, float3(p, 1))) - 0.5;\n"
			"  float2 b = floor(q);\n"
			"  half2 f = half2(q - b);\n"
			"  b += 0.5;\n"
			"  half4 top = mix(texel(b), texel(b + float2(1, 0)), f.x);\n"
			"  half4 bottom = mix(texel(b + float2(0, 1)),\n"
			"    texel(b + float2(1, 1)), f.x);\n"
			"  half4 c = mix(top, bottom, f.y);\n"
			"  if (straight == 0)\n"
			"    return c;\n"
			"  return c.a > 0.0 ? half4(c.rgb / c.a, c.a) : half4(0);\n"
			"}\n")).effect;
	if (sEffect == nullptr)
		return nullptr;
	SkRuntimeShaderBuilder builder(sEffect);
	builder.child("image") = image->makeShader(tile, tile,
		SkSamplingOptions(SkFilterMode::kNearest));
	builder.uniform("toImageX") = SkV3{ toImage.getScaleX(),
		toImage.getSkewX(), toImage.getTranslateX() };
	builder.uniform("toImageY") = SkV3{ toImage.getSkewY(),
		toImage.getScaleY(), toImage.getTranslateY() };
	builder.uniform("limits") = limits;
	builder.uniform("straight") = straight ? 1 : 0;
	return builder.makeShader();
}
// SPDX-SnippetEnd


sk_sp<SkShader>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SkiaPainter::_GradientShader(const BGradient& gradient, bool* _ok,
	bool* _opaque, std::shared_ptr<r5_raster_gradient>* _cpu)
// SPDX-SnippetEnd
{
	*_ok = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_opaque != NULL)
		*_opaque = false;
	// SPDX-SnippetEnd
	sk_sp<SkRuntimeEffect> effect = gradient_effect();
	if (effect == nullptr || fTarget == NULL)
		return nullptr;

	// the transform as Painter builds it, inverted (agg::trans_affine)
	agg::trans_affine transform;
	if (!fIdentityTransform) {
		transform = agg::trans_affine(fTransform.sx, fTransform.shy,
			fTransform.shx, fTransform.sy, fTransform.tx, fTransform.ty);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fScaled) {
		transform *= agg::trans_affine(fMap.scale, 0, 0, fMap.scale,
			fMap.ExactX(0), fMap.ExactY(0));
	}
// SPDX-SnippetEnd
	agg::trans_affine matrix;
	int type = 0;
	float d2 = 100;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BPoint focal(0, 0);
	// SPDX-SnippetEnd
	switch (gradient.GetType()) {
		case BGradient::TYPE_LINEAR:
		{
			const BGradientLinear& linear = (const BGradientLinear&)gradient;
			BPoint start = linear.Start();
			BPoint end = linear.End();
			float dx = end.x - start.x;
			float dy = end.y - start.y;
			matrix *= agg::trans_affine_scaling(sqrt(dx * dx + dy * dy) / 100);
			matrix *= agg::trans_affine_rotation(atan2(dy, dx));
			matrix *= agg::trans_affine_translation(start.x, start.y);
			type = 0;
			break;
		}
		case BGradient::TYPE_RADIAL:
		{
			const BGradientRadial& radial = (const BGradientRadial&)gradient;
			matrix *= agg::trans_affine_translation(radial.Center().x,
				radial.Center().y);
			type = 1;
			d2 = radial.Radius();
			break;
		}
		case BGradient::TYPE_RADIAL_FOCUS:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// 7 Dec 2026 (audit 2.10, owner: "Juist tekenen"): the focus
			// where the program put it. Painter gives
			// agg::gradient_radial_focus no focus and draws it centred;
			// r5-draw-compare lists that difference as deliberate.
			const BGradientRadialFocus& radial
				= (const BGradientRadialFocus&)gradient;
			matrix *= agg::trans_affine_translation(radial.Center().x,
				radial.Center().y);
			type = 4;
			d2 = radial.Radius();
			focal = radial.Focal() - radial.Center();
			// SPDX-SnippetEnd
			break;
		}
		case BGradient::TYPE_DIAMOND:
		{
			const BGradientDiamond& diamond = (const BGradientDiamond&)gradient;
			matrix *= agg::trans_affine_translation(diamond.Center().x,
				diamond.Center().y);
			type = 2;
			break;
		}
		case BGradient::TYPE_CONIC:
		{
			const BGradientConic& conic = (const BGradientConic&)gradient;
			matrix *= agg::trans_affine_translation(conic.Center().x,
				conic.Center().y);
			type = 3;
			break;
		}
		default:
			return nullptr;
	}
	matrix *= transform;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026 (audit 4.12): a NaN radius is not "<= 0"
	if (!(d2 > 0) || !isfinite(d2))
		return nullptr;
	// 6 Dec 2026 (audit 2.9): start == end, a transform of scale 0 or a NaN
	// coordinate has no inverse (agg's invert() divides by 0, and the
	// shader got NaN). Every pixel then has the last stop's colour, as
	// past the end of the gradient.
	double determinant = matrix.determinant();
	bool degenerate = !(determinant != 0.0) || !isfinite(determinant);
	if (!degenerate) {
		matrix.invert();
		double check[6];
		matrix.store_to(check);
		for (int i = 0; i < 6; i++) {
			if (!isfinite(check[i]))
				degenerate = true;
		}
	}
	if (degenerate) {
		// the linear function far past its end: entry 255 (kR5GradientSkSL)
		matrix = agg::trans_affine(0.0, 0.0, 0.0, 0.0, 1000000.0, 0.0);
		type = 0;
		d2 = 100;
	}
	// SPDX-SnippetEnd

	// Painter::_MakeGradient(Array&, gradient): agg::rgba8::gradient()
	// between the stops; entries outside the stops are left unset in
	// Painter (stack memory), here they get the nearest stop
	SkBitmap ramp;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (review of #4939, finding 9): a raster target's C++ blend
	// reads only the ramp and the uniforms (r5_raster_gradient); the ramp
	// is computed straight into it, and no ramp image and no runtime
	// shader are made. _Composite() makes the shader only when it draws
	// with it after all (Source::gradient).
	std::shared_ptr<r5_raster_gradient> cpu;
	if (_cpu != NULL && fTarget->IsRaster()) {
		try {
			cpu = std::make_shared<r5_raster_gradient>();
		} catch (...) {
		}
	}
	// 14 Dec 2026 (performance audit, P19): two stops in the new look on
	// the GPU make no ramp image (twoStops below), so their entries go into
	// memory on the stack instead of a new SkBitmap; they are still
	// computed, for "opaque"
	int32 stops = gradient.CountColorStops();
	if (stops <= 0)
		return nullptr;
	bool twoStops = !sClassic && stops == 2
		&& isfinite(gradient.ColorStopAtFast(0)->offset)
		&& isfinite(gradient.ColorStopAtFast(1)->offset);
	uint32 stackRamp[256];
	uint32* colors;
	if (cpu != nullptr)
		colors = cpu->ramp;
	else if (twoStops)
		colors = stackRamp;
	else {
		// allocPixels() aborts app_server when there is no memory
		if (!ramp.tryAllocPixels(target_info(256, 1)))
			return nullptr;
		colors = (uint32*)ramp.getPixels();
	}
	// SPDX-SnippetEnd
	memset(colors, 0, 256 * 4);
	for (int32 i = 0; i < stops - 1; i++) {
		BGradient::ColorStop* from = gradient.ColorStopAtFast(i);
		BGradient::ColorStop* to = gradient.ColorStopAtFast(i + 1);
		agg::rgba8 fromColor(from->color.red, from->color.green,
			from->color.blue, from->color.alpha);
		agg::rgba8 toColor(to->color.red, to->color.green, to->color.blue,
			to->color.alpha);
		float dist = to->offset - from->offset;
		if (dist > 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Skip a segment that lies entirely outside the ramp, including
			// NaN. Clamp each end before the cast so a huge offset is not
			// undefined, then walk only that range.
			if (!(to->offset >= 0.0f) || !(from->offset < 256.0f))
				continue;
			int start = !(from->offset > 0.0f) ? 0
				: (from->offset > 255.0f ? 255 : (int)from->offset);
			int end = !(to->offset > 0.0f) ? 0
				: (to->offset > 255.0f ? 255 : (int)to->offset);
// SPDX-SnippetEnd
			for (int j = start; j <= end; j++) {
				float f = (float)(to->offset - j) / (float)(dist + 1);
				agg::rgba8 c = toColor.gradient(fromColor, f);
				uint8* out = (uint8*)&colors[j];
				out[0] = c.b;
				out[1] = c.g;
				out[2] = c.r;
				out[3] = c.a;
			}
		}
	}
	BGradient::ColorStop* first = gradient.ColorStopAtFast(0);
	BGradient::ColorStop* last = gradient.ColorStopAtFast(stops - 1);
	for (int j = 0; j < 256; j++) {
		BGradient::ColorStop* stop = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// Compare in float. Casting a huge or NaN stop offset to int is
		// undefined, and the loop is already only the 256 ramp entries.
		if (first->offset > (float)j)
			stop = first;
		else if ((float)j > last->offset)
			stop = last;
// SPDX-SnippetEnd
		if (stop == NULL)
			continue;
		uint8* out = (uint8*)&colors[j];
		out[0] = stop->color.blue;
		out[1] = stop->color.green;
		out[2] = stop->color.red;
		out[3] = stop->color.alpha;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026: every colour the shader can take has alpha 255
	bool opaque = true;
	for (int j = 0; j < 256 && opaque; j++)
		opaque = ((const uint8*)&colors[j])[3] == 255;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 6 Dec 2026 (audit 4.3): two stops in the new look need no ramp image
	// (one upload per new gradient): kR5GradientSkSL computes the entry
	// from the stops. The classic look keeps the image: its entries are
	// Painter's to the bit, where the GPU's division may round a step
	// differently at an exact half.
	// (twoStops is set above, before the ramp's memory is chosen)
	sk_sp<SkImage> image;
	if (!twoStops && cpu == nullptr) {
		ramp.setImmutable();
		image = fTarget->GradientImage(ramp);
		if (image == nullptr)
			return nullptr;
	}
	// SPDX-SnippetEnd

	double m[6];
	matrix.store_to(m);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// 7 Dec 2026 (audit 2.10): agg::gradient_radial_focus::update_values()
	// in subpixels. A focus on or outside the circle has no gradient
	// there; it is pulled inside, to 99 % of the radius, so the function
	// stays defined (NaN-free) and the gradient reaches the far edge.
	double r = floor(d2 * 16.0 + 0.5);
	double fx = floor(focal.x * 16.0 + 0.5);
	double fy = floor(focal.y * 16.0 + 0.5);
	if (!isfinite(fx) || !isfinite(fy) || type != 4) {
		fx = 0;
		fy = 0;
	}
	double length = sqrt(fx * fx + fy * fy);
	if (length > 0.99 * r) {
		fx = floor(fx * 0.99 * r / length);
		fy = floor(fy * 0.99 * r / length);
	}
	double d = r * r - (fx * fx + fy * fy);
	if (d == 0) {
		if (fx != 0)
			fx += fx < 0 ? 1 : -1;
		if (fy != 0)
			fy += fy < 0 ? 1 : -1;
		d = r * r - (fx * fx + fy * fy);
	}
	float mul = d != 0 ? (float)(r / d) : 0.0f;
	// 7 Dec 2026 (Skia CPU): the same uniforms for the C++ blend of a
	// raster target, with Painter's ramp (also for two stops: the entries
	// are the same, computed once here)
	if (cpu != nullptr) {
		cpu->type = type;
		cpu->row0[0] = (float)m[0];
		cpu->row0[1] = (float)m[2];
		cpu->row0[2] = (float)m[4];
		cpu->row1[0] = (float)m[1];
		cpu->row1[1] = (float)m[3];
		cpu->row1[2] = (float)m[5];
		cpu->d2 = d2;
		cpu->focus[0] = (float)fx;
		cpu->focus[1] = (float)fy;
		cpu->focus[2] = mul;
		*_cpu = cpu;
		*_ok = true;
		if (_opaque != NULL)
			*_opaque = opaque;
		return nullptr;
	}
	// SPDX-SnippetEnd
	SkRuntimeShaderBuilder builder(effect);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (twoStops) {
		builder.child("ramp") = SkShaders::Color(SK_ColorTRANSPARENT);
		// the loop above for its one segment: dist, start and end
		float dist = last->offset - first->offset;
		float start = 1;
		float end = 0;
		if (dist > 0 && last->offset >= 0.0f && first->offset < 256.0f) {
			start = !(first->offset > 0.0f) ? 0
				: (first->offset > 255.0f ? 255 : (int)first->offset);
			end = !(last->offset > 0.0f) ? 0
				: (last->offset > 255.0f ? 255 : (int)last->offset);
		}
		builder.uniform("twoStops") = 1;
		builder.uniform("color0") = SkV4{ (float)first->color.red,
			(float)first->color.green, (float)first->color.blue,
			(float)first->color.alpha };
		builder.uniform("color1") = SkV4{ (float)last->color.red,
			(float)last->color.green, (float)last->color.blue,
			(float)last->color.alpha };
		builder.uniform("stopRange") = SkV3{ first->offset, last->offset,
			(float)(dist + 1) };
		builder.uniform("segment") = SkV2{ start, end };
	} else {
		builder.child("ramp") = image->makeShader(SkTileMode::kClamp,
			SkTileMode::kClamp, SkSamplingOptions(SkFilterMode::kNearest));
		builder.uniform("twoStops") = 0;
		builder.uniform("color0") = SkV4{ 0, 0, 0, 0 };
		builder.uniform("color1") = SkV4{ 0, 0, 0, 0 };
		builder.uniform("stopRange") = SkV3{ 0, 0, 1 };
		builder.uniform("segment") = SkV2{ 1, 0 };
	}
	// SPDX-SnippetEnd
	builder.uniform("type") = type;
	// store_to: sx, shy, shx, sy, tx, ty
	builder.uniform("row0") = SkV3{ (float)m[0], (float)m[2], (float)m[4] };
	builder.uniform("row1") = SkV3{ (float)m[1], (float)m[3], (float)m[5] };
	builder.uniform("d2") = d2;
	builder.uniform("focus") = SkV3{ (float)fx, (float)fy, mul };
	sk_sp<SkShader> shader = builder.makeShader();
	*_ok = shader != nullptr;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_opaque != NULL)
		*_opaque = *_ok && opaque;
	// SPDX-SnippetEnd
	return shader;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	7 Dec 2026 (Skia CPU): what a shader gives per pixel of bounds (screen
	pixels), drawn by Skia into a bitmap of that size. Skia evaluates it at
	the pixel centres, as eval() in the R5 shader does.
*/
static bool
render_shader(const sk_sp<SkShader>& shader, const SkIRect& bounds,
	SkBitmap& bitmap, r5_raster_plane& plane)
{
	if (!bitmap.tryAllocPixels(target_info(bounds.width(), bounds.height())))
		return false;
	SkCanvas canvas(bitmap);
	canvas.translate((float)-bounds.fLeft, (float)-bounds.fTop);
	SkPaint paint;
	paint.setShader(shader);
	paint.setBlendMode(SkBlendMode::kSrc);
	canvas.drawPaint(paint);
	plane.bits = (const uint8*)bitmap.getPixels();
	plane.bytesPerRow = (int32)bitmap.rowBytes();
	plane.left = bounds.fLeft;
	plane.top = bounds.fTop;
	plane.width = bounds.width();
	plane.height = bounds.height();
	return true;
}


/*!	7 Dec 2026 (Skia CPU): _Composite() on a raster target. The R5 shader
	(SkiaShaders.h) in C++ (SkiaRasterBlend.cpp), on the target's memory:
	no copy of the destination, and the gradient computed per row instead
	of interpreted per pixel. Returns false when it cannot read a plane;
	the shader draws it then.
*/
bool
SkiaPainter::_RasterComposite(const SkIRect& bounds,
	const SkIPoint& coverageOrigin, const sk_sp<SkImage>& coverage,
	const sk_sp<SkShader>& mask, const Source& source, const BRegion& rects)
{
	SkPixmap target;
	if (fTarget->Surface() == NULL || !fTarget->Surface()->peekPixels(&target))
		return false;
	r5_raster_plane dst;
	dst.bits = (const uint8*)target.addr();
	dst.bytesPerRow = (int32)target.rowBytes();
	dst.left = fTarget->Left();
	dst.top = fTarget->Top();
	dst.width = target.width();
	dst.height = target.height();

	r5_raster_blend blend;
	SkPixmap coverPixels;
	if (coverage != nullptr) {
		if (!coverage->peekPixels(&coverPixels)
			|| coverPixels.colorType() != kBGRA_8888_SkColorType)
			return false;
		blend.cover.bits = (const uint8*)coverPixels.addr();
		blend.cover.bytesPerRow = (int32)coverPixels.rowBytes();
		blend.cover.left = coverageOrigin.fX;
		blend.cover.top = coverageOrigin.fY;
		blend.cover.width = coverPixels.width();
		blend.cover.height = coverPixels.height();
		blend.hasCover = source.lcd ? 2 : 1;
	}
	SkBitmap maskBits;
	if (mask != nullptr) {
		if (!render_shader(mask, bounds, maskBits, blend.mask))
			return false;
		blend.hasMask = 1;
	}
	SkBitmap colorBits;
	// 14 Dec 2026 (performance audit P13): an unscaled bitmap in the
	// target's own format is read where it is; drawing it with kSrc into
	// colorBits gave the same bytes (target_info(): Skia never converts)
	SkPixmap imagePixels;
	bool direct = source.rasterImage != nullptr
		&& source.rasterImage->peekPixels(&imagePixels)
		&& imagePixels.colorType() == kBGRA_8888_SkColorType
		&& imagePixels.alphaType() == kPremul_SkAlphaType
		&& imagePixels.colorSpace() == nullptr
		&& SkIRect::MakeXYWH(source.rasterLeft, source.rasterTop,
			imagePixels.width(), imagePixels.height()).contains(bounds);
	if (direct) {
		blend.colors.bits = (const uint8*)imagePixels.addr();
		blend.colors.bytesPerRow = (int32)imagePixels.rowBytes();
		blend.colors.left = source.rasterLeft;
		blend.colors.top = source.rasterTop;
		blend.colors.width = imagePixels.width();
		blend.colors.height = imagePixels.height();
	} else if ((source.colors != nullptr || source.cpuGradient != nullptr)
		&& (source.useColors || source.special != 0)) {
		if (source.cpuGradient != nullptr)
			blend.gradient = source.cpuGradient.get();
		else if (!render_shader(source.colors, bounds, colorBits,
				blend.colors))
			return false;
	}

	bool solidHigh = source.forceSolidHigh || same_pattern(fPattern,
		kR5SolidHigh);
	bool solidLow = !source.forceSolidHigh && same_pattern(fPattern,
		kR5SolidLow);
	blend.mode = (int32)fDrawingMode;
	blend.alphaKind = _AlphaKind();
	blend.solid = (solidHigh || solidLow) ? 1 : 0;
	blend.solidLow = solidLow ? 1 : 0;
	blend.useColors = source.useColors ? 1 : 0;
	blend.special = source.special;
	blend.blendAlpha = source.blendAlpha;
	blend.linear = !sClassic && !source.text ? 1 : 0;
	blend.glass = fTarget->IsGlass() ? 1 : 0;
	rgb_color high = source.special == kSpecialBlendLine32
		? source.specialColor : fHighColor;
	blend.high[0] = high.red;
	blend.high[1] = high.green;
	blend.high[2] = high.blue;
	blend.high[3] = high.alpha;
	blend.low[0] = fLowColor.red;
	blend.low[1] = fLowColor.green;
	blend.low[2] = fLowColor.blue;
	blend.low[3] = fLowColor.alpha;
	memcpy(blend.pattern, fPattern.data, sizeof(blend.pattern));
	blend.patOffsetX = (fScaled ? fMap.EdgeX(fPatternX) : fPatternX) & 7;
	blend.patOffsetY = (fScaled ? fMap.EdgeY(fPatternY) : fPatternY) & 7;
	blend.magic = B_TRANSPARENT_MAGIC_RGBA32;
	blend.readsDestination = coverage != nullptr || mask != nullptr
		|| _ReadsDestination(source);

	for (int32 i = 0; i < rects.CountRects(); i++) {
		clipping_rect r = rects.RectAtInt(i);
		r5_raster_blend_rect(blend, dst, r.left, r.top, r.right, r.bottom);
	}
	return true;
}
// SPDX-SnippetEnd
