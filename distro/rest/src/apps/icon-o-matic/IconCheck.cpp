/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Measures an icon against the icon view rule. The measurements are those of
 * docs/design/icon-perspective/measure_icons.py, on Haiku's own renderer and
 * on the bounds of the shapes as they are drawn.
 */


#include "IconCheck.h"

#include <algorithm>
#include <math.h>
#include <string.h>

#include <Bitmap.h>
#include <GraphicsDefs.h>
#include <Point.h>
#include <Rect.h>

#include "AffineTransformer.h"
#include "Container.h"
#include "GradientTransformable.h"
#include "Icon.h"
#include "IconRenderer.h"
#include "PerspectiveTransformer.h"
#include "Shape.h"
#include "Style.h"
#include "VectorPath.h"


// The numbers of the rule: docs/ICONS.md, "The icon view". Change them there
// too. Lengths are units of the 64 grid.
static const float kMinOutline = 0.90;		// dark share of the edge at 32 px
static const float kShadowMargin = 1.0;		// further left than right
static const float kMinStrength = 0.30;
static const float kMaxStrength = 0.60;
static const float kMaxPure = 0.02;
static const float kMinAxes = 0.05;
static const int32 kMinSize = 56;

// How the measurements read a picture (measure_icons.py).
static const int32 kOutlineSize = 32;
static const int32 kFullSize = 64;
static const float kDarkEdge = 80;			// luma below which an edge is dark
static const uint8 kInsideAlpha = 160;
static const uint8 kOutsideAlpha = 60;
static const uint8 kSolidAlpha = 230;
static const uint8 kShadowMaxAlpha = 200;
static const float kShadowMaxLuma = 90;
static const uint8 kPureHigh = 250;			// 255 and 0, less the rounding of
static const uint8 kPureLow = 5;			// the renderer's gamma
static const float kStraight = 0.35;		// a control point on its point
static const float kMinEdge = 4.0;
static const float kUprightDegrees = 3.0;
static const float kAxisDegrees = 4.0;
static const float kFloorDegrees[] = { 26.57, 45.0 };


namespace {


struct Picture {
	Picture(const Icon* icon, int32 size)
		:
		fBitmap(BRect(0, 0, size - 1, size - 1), 0, B_RGBA32),
		fSize(size)
	{
		if (fBitmap.InitCheck() != B_OK)
			return;
		memset(fBitmap.Bits(), 0, fBitmap.BitsLength());
		IconRenderer renderer(&fBitmap);
		renderer.SetScale(size / 64.0);
		renderer.SetIcon(icon);
		renderer.Render(false);
		renderer.Demultiply();
	}

	status_t InitCheck() const
	{
		return fBitmap.InitCheck();
	}

	int32 Size() const
	{
		return fSize;
	}

	// blue, green, red, alpha
	const uint8* PixelAt(int32 x, int32 y) const
	{
		return (const uint8*)fBitmap.Bits() + y * fBitmap.BytesPerRow()
			+ x * 4;
	}

	uint8 AlphaAt(int32 x, int32 y) const
	{
		if (x < 0 || y < 0 || x >= fSize || y >= fSize)
			return 0;
		return PixelAt(x, y)[3];
	}

private:
	BBitmap	fBitmap;
	int32	fSize;
};


float
luma(uint8 red, uint8 green, uint8 blue)
{
	return 0.299 * red + 0.587 * green + 0.114 * blue;
}


icon_check_mark
mark_for(bool good)
{
	return good ? ICON_CHECK_GOOD : ICON_CHECK_WARNING;
}


// The share of the silhouette's edge pixels that are dark.
void
check_outline(const Picture& picture, icon_check_info* info)
{
	int32 edge = 0;
	int32 dark = 0;
	for (int32 y = 0; y < picture.Size(); y++) {
		for (int32 x = 0; x < picture.Size(); x++) {
			if (picture.AlphaAt(x, y) < kInsideAlpha)
				continue;
			if (picture.AlphaAt(x + 1, y) >= kOutsideAlpha
				&& picture.AlphaAt(x - 1, y) >= kOutsideAlpha
				&& picture.AlphaAt(x, y + 1) >= kOutsideAlpha
				&& picture.AlphaAt(x, y - 1) >= kOutsideAlpha) {
				continue;
			}
			edge++;
			const uint8* pixel = picture.PixelAt(x, y);
			if (luma(pixel[2], pixel[1], pixel[0]) < kDarkEdge)
				dark++;
		}
	}
	if (edge == 0)
		return;
	info->outline = (float)dark / edge;
	info->outline_mark = mark_for(info->outline >= kMinOutline);
}


// The longest side of the solid part, and the share of it in a color with
// one channel full and the others empty.
void
check_pixels(const Picture& picture, icon_check_info* info)
{
	int32 left = picture.Size();
	int32 top = picture.Size();
	int32 right = -1;
	int32 bottom = -1;
	int32 solid = 0;
	int32 pure = 0;
	for (int32 y = 0; y < picture.Size(); y++) {
		for (int32 x = 0; x < picture.Size(); x++) {
			if (picture.AlphaAt(x, y) < kSolidAlpha)
				continue;
			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
			solid++;

			const uint8* pixel = picture.PixelAt(x, y);
			int32 high = 0;
			int32 low = 0;
			for (int32 i = 0; i < 3; i++) {
				if (pixel[i] >= kPureHigh)
					high++;
				else if (pixel[i] <= kPureLow)
					low++;
			}
			if (high == 1 && low == 2)
				pure++;
		}
	}
	if (solid == 0)
		return;
	info->size = std::max(right - left, bottom - top) + 1;
	info->size_mark = mark_for(info->size >= kMinSize);
	info->pure = (float)pure / solid;
	info->pure_mark = mark_for(info->pure <= kMaxPure);
}


// The lowest and highest alpha and the highest luma of a style's colors.
void
style_range(const Style* style, uint8* minAlpha, uint8* maxAlpha,
	float* maxLuma)
{
	const Gradient* gradient = style->Gradient();
	int32 count = gradient != NULL ? gradient->CountColors() : 0;
	if (count == 0) {
		rgb_color color = style->Color();
		*minAlpha = *maxAlpha = color.alpha;
		*maxLuma = luma(color.red, color.green, color.blue);
		return;
	}
	*minAlpha = 255;
	*maxAlpha = 0;
	*maxLuma = 0;
	for (int32 i = 0; i < count; i++) {
		rgb_color color = gradient->ColorAtFast(i)->color;
		*minAlpha = std::min(*minAlpha, color.alpha);
		*maxAlpha = std::max(*maxAlpha, color.alpha);
		*maxLuma = std::max(*maxLuma,
			luma(color.red, color.green, color.blue));
	}
}


bool
is_drawn(const Shape* shape)
{
	// a reference image is not part of the icon
	return shape->Style() != NULL && shape->Style()->Bitmap() == NULL
		&& shape->Visible(kOutlineSize / 64.0);
}


// Which side the shadow, the dark see-through shapes, reaches past the solid
// shapes, and how strong it is.
void
check_shadow(const Icon* icon, icon_check_info* info)
{
	BRect shadow;
	BRect body;
	uint8 strength = 0;
	int32 count = icon->Shapes()->CountItems();
	for (int32 i = 0; i < count; i++) {
		const Shape* shape = icon->Shapes()->ItemAtFast(i);
		if (!is_drawn(shape))
			continue;
		BRect bounds = shape->Bounds();
		if (!bounds.IsValid())
			continue;

		uint8 minAlpha;
		uint8 maxAlpha;
		float maxLuma;
		style_range(shape->Style(), &minAlpha, &maxAlpha, &maxLuma);
		if (maxAlpha > 0 && maxAlpha <= kShadowMaxAlpha
			&& maxLuma <= kShadowMaxLuma) {
			shadow = shadow.IsValid() ? shadow | bounds : bounds;
			strength = std::max(strength, maxAlpha);
		} else if (minAlpha >= kSolidAlpha)
			body = body.IsValid() ? body | bounds : bounds;
	}

	if (!body.IsValid())
		return;
	if (!shadow.IsValid()) {
		info->shadow_mark = ICON_CHECK_WARNING;
		return;
	}

	float left = body.left - shadow.left;
	float right = shadow.right - body.right;
	if (left > kShadowMargin && left > right + kShadowMargin)
		info->shadow = ICON_SHADOW_LEFT;
	else if (right > 0)
		info->shadow = ICON_SHADOW_RIGHT;
	else
		info->shadow = ICON_SHADOW_UNDER;
	info->shadow_mark = mark_for(info->shadow != ICON_SHADOW_LEFT);
	info->strength = strength / 255.0;
	info->strength_mark = mark_for(info->strength >= kMinStrength
		&& info->strength <= kMaxStrength);
}


// `point` of a path where the shape draws it.
BPoint
drawn_point(const Shape* shape, BPoint point)
{
	double x = point.x;
	double y = point.y;
	int32 count = shape->Transformers()->CountItems();
	for (int32 i = 0; i < count; i++) {
		const Transformer* transformer
			= shape->Transformers()->ItemAtFast(i);
		const AffineTransformer* affine
			= dynamic_cast<const AffineTransformer*>(transformer);
		if (affine != NULL) {
			static_cast<const agg::trans_affine*>(affine)->transform(&x, &y);
			continue;
		}
		const PerspectiveTransformer* perspective
			= dynamic_cast<const PerspectiveTransformer*>(transformer);
		if (perspective != NULL) {
			static_cast<const StyleTransformer*>(perspective)->transform(&x,
				&y);
		}
	}
	static_cast<const StyleTransformer*>(shape)->transform(&x, &y);
	return BPoint(x, y);
}


float
distance(BPoint a, BPoint b)
{
	return hypotf(a.x - b.x, a.y - b.y);
}


// The share of the straight slanted edges that runs along a floor axis,
// either way round, by length.
void
check_axes(const Icon* icon, icon_check_info* info)
{
	float straight = 0;
	float slanted = 0;
	float onAxis = 0;
	int32 shapeCount = icon->Shapes()->CountItems();
	for (int32 i = 0; i < shapeCount; i++) {
		const Shape* shape = icon->Shapes()->ItemAtFast(i);
		if (!is_drawn(shape))
			continue;
		int32 pathCount = shape->Paths()->CountItems();
		for (int32 j = 0; j < pathCount; j++) {
			const VectorPath* path = shape->Paths()->ItemAtFast(j);
			int32 points = path->CountPoints();
			int32 segments = path->IsClosed() ? points : points - 1;
			for (int32 k = 0; k < segments; k++) {
				BPoint from, fromIn, fromOut;
				BPoint to, toIn, toOut;
				if (!path->GetPointsAt(k, from, fromIn, fromOut)
					|| !path->GetPointsAt((k + 1) % points, to, toIn, toOut)
					|| distance(from, fromOut) >= kStraight
					|| distance(to, toIn) >= kStraight) {
					continue;
				}
				BPoint a = drawn_point(shape, from);
				BPoint b = drawn_point(shape, to);
				float length = distance(a, b);
				if (length < kMinEdge)
					continue;

				straight += length;
				float degrees = atan2f(fabsf(b.y - a.y), fabsf(b.x - a.x))
					* 180.0 / M_PI;
				if (degrees <= kUprightDegrees
					|| degrees >= 90 - kUprightDegrees) {
					continue;
				}
				slanted += length;
				for (size_t l = 0; l < B_COUNT_OF(kFloorDegrees); l++) {
					if (fabsf(degrees - kFloorDegrees[l]) <= kAxisDegrees) {
						onAxis += length;
						break;
					}
				}
			}
		}
	}

	// a round object has no straight edges to judge
	if (straight == 0)
		return;
	if (slanted > 0)
		info->axes = onAxis / slanted;
	info->axes_mark = mark_for(info->axes >= kMinAxes);
}


}	// namespace


// #pragma mark -


status_t
icon_check(const Icon* icon, icon_check_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	memset(info, 0, sizeof(icon_check_info));
	if (icon == NULL)
		return B_BAD_VALUE;

	Picture small(icon, kOutlineSize);
	Picture full(icon, kFullSize);
	if (small.InitCheck() != B_OK)
		return small.InitCheck();
	if (full.InitCheck() != B_OK)
		return full.InitCheck();

	check_outline(small, info);
	check_pixels(full, info);
	check_shadow(icon, info);
	check_axes(icon, info);
	return B_OK;
}
