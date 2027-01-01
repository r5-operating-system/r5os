/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	#5907: app_server's own Painter without a buffer (case 6: #6416, a
	transparent fill under a transform; case 7: #6416, the B_ALPHA_COMPOSITE_*
	functions in Painter, the Skia raster blend and the shader; case 8: #6506,
	drawing into a layer, whose buffer starts at an offset). FillRegion() is
	the test of DrawingEngine::FillRegion(), word for word. Run by
	scripts/test-painter-detached.sh, which links the real Painter.cpp:
	  test-painter-detached [case]
	A case that writes through a NULL row ends with SIGSEGV.
*/


// case 8 draws bitmaps the way BitmapPainter does, with fInternal
#define private public
#include "Painter.h"
#undef private
#include "RenderingBuffer.h"
#include "ServerFont.h"
#include "SkiaRasterBlend.h"
#include "SystemPalette.h"
#include "comp_op.h"

#include <GradientLinear.h>
#include <Region.h>

#include "DrawBitmapBilinear.h"
#include "DrawBitmapNearestNeighbor.h"
#include "DrawBitmapNoScale.h"


// The C library here is the host's; only calls that are the same in both.
extern "C" int printf(const char* format, ...);
extern "C" int atoi(const char* string);


// What Painter needs of the rest of app_server and libbe to be made.
const pattern B_SOLID_HIGH
	= {{ 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }};
const pattern B_SOLID_LOW = {{ 0, 0, 0, 0, 0, 0, 0, 0 }};

ServerFont::ServerFont()
{
}


ServerFont::~ServerFont()
{
}


const rgb_color*
SystemPalette()
{
	return NULL;
}


static const uint32 kWidth = 64;
static const uint32 kHeight = 48;
static uint32 sPixels[kWidth * kHeight];


class TestBuffer : public RenderingBuffer {
public:
	TestBuffer(uint32* bits, uint32 width, uint32 height)
		:
		fBits(bits),
		fWidth(width),
		fHeight(height)
	{
	}

	virtual status_t InitCheck() const
		{ return fBits != NULL ? B_OK : B_NO_INIT; }
	virtual color_space ColorSpace() const { return B_RGBA32; }
	virtual void* Bits() const { return fBits; }
	virtual uint32 BytesPerRow() const { return fWidth * 4; }
	virtual uint32 Width() const { return fWidth; }
	virtual uint32 Height() const { return fHeight; }

private:
	uint32*	fBits;
	uint32	fWidth;
	uint32	fHeight;
};


static void
FillRegion(Painter& painter, BRegion& region, const rgb_color& color)
{
	BRect frame = region.Frame();
	if (!painter.Bounds().Contains(frame))
		return;
	int32 count = region.CountRects();
	for (int32 i = 0; i < count; i++)
		painter.FillRectNoClipping(region.RectAtInt(i), color);
}


static int32
Drawn()
{
	int32 count = 0;
	for (uint32 i = 0; i < kWidth * kHeight; i++)
		count += sPixels[i] != 0;
	return count;
}


static int
Check(const char* what, bool ok)
{
	printf("%s %s\n", ok ? "ok" : "FAILED", what);
	return ok ? 0 : 1;
}


static uint32
Fill(Painter& painter, const rgb_color& color, const BAffineTransform& transform,
	int32 x, int32 y)
{
	for (uint32 i = 0; i < kWidth * kHeight; i++)
		sPixels[i] = 0xff3a7bd5;
	painter.SetTransform(transform, 0, 0);
	painter.SetHighColor(color);
	painter.SetDrawingMode(B_OP_COPY);
	painter.FillRect(BRect(4, 4, 13, 13));
	return sPixels[y * kWidth + x];
}


/*!	#6416: a rectangle in the colour (0, 0, 0, 0) with B_OP_COPY makes the
	bitmap transparent, also when the view has a transform.
*/
static int
Transparent(Painter& painter, TestBuffer& pixels)
{
	const rgb_color nothing = { 0, 0, 0, 0 };
	const rgb_color half = { 10, 20, 30, 128 };
	BRegion all(BRect(0, 0, kWidth - 1, kHeight - 1));
	painter.AttachToBuffer(&pixels);
	painter.ConstrainClipping(&all);
	painter.SetPattern(B_SOLID_HIGH);
	painter.SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	BAffineTransform none;
	BAffineTransform moved = BAffineTransform::AffineTranslation(10, 5);
	BAffineTransform scaled = BAffineTransform::AffineScaling(2);
	BAffineTransform part = BAffineTransform::AffineTranslation(0.5, 0);
	BAffineTransform turned = BAffineTransform::AffineRotation(0.1);
	int failed = Check("transparent: no transform",
		Fill(painter, nothing, none, 9, 9) == 0);
	failed += Check("transparent: moved",
		Fill(painter, nothing, moved, 19, 14) == 0);
	failed += Check("transparent: moved, beside it nothing changes",
		sPixels[4 * kWidth + 4] == 0xff3a7bd5);
	failed += Check("transparent: scaled",
		Fill(painter, nothing, scaled, 20, 20) == 0);
	failed += Check("transparent: turned",
		Fill(painter, nothing, turned, 9, 9) == 0);
	uint32 edge = Fill(painter, nothing, part, 4, 9) >> 24;
	failed += Check("transparent: half a pixel at the edge",
		edge > 110 && edge < 145);
	failed += Check("the mode is what it was",
		painter.DrawingMode() == B_OP_COPY
			&& Fill(painter, half, none, 9, 9) == 0x800a141e);
	failed += Check("another colour is drawn as before",
		Fill(painter, half, moved, 19, 14) == 0xff0a141e);
	return failed;
}


// The shader's types, as far as compOp() uses them.
struct int3 {
	int	r, g, b;

	int3(int red, int green, int blue) : r(red), g(green), b(blue) {}
	int3 operator+(const int3& o) const
		{ return int3(r + o.r, g + o.g, b + o.b); }
	int3 operator+(int i) const { return int3(r + i, g + i, b + i); }
	int3 operator*(int i) const { return int3(r * i, g * i, b * i); }
	int3 operator/(int i) const { return int3(r / i, g / i, b / i); }
};


struct int4 {
	union {
		struct {
			int	r, g, b;
		};
		int3	rgb;
	};
	int	a;

	int4(int all) : rgb(all, all, all), a(all) {}
	int4(const int3& color, int alpha) : rgb(color), a(alpha) {}
	int4(const int4& o) : rgb(o.rgb), a(o.a) {}
	int4& operator=(const int4& o) { rgb = o.rgb; a = o.a; return *this; }
};


static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

#include "shader_comp_op.h"


static bool
Near(double a, double b, double limit)
{
	return a - b <= limit && b - a <= limit;
}


/*!	The Porter-Duff and blend formulas of W3C Compositing and Blending 1, on
	premultiplied colours from 0 to 1. Returns the premultiplied result.
*/
static double
Reference(int op, double d, double da, double s, double sa)
{
	double dp = d * da;
	double sp = s * sa;
	switch (op) {
		case COMP_OP_SOURCE_IN: return sp * da;
		case COMP_OP_SOURCE_OUT: return sp * (1 - da);
		case COMP_OP_SOURCE_ATOP: return sp * da + dp * (1 - sa);
		case COMP_OP_DESTINATION_OVER: return dp + sp * (1 - da);
		case COMP_OP_DESTINATION_IN: return dp * sa;
		case COMP_OP_DESTINATION_OUT: return dp * (1 - sa);
		case COMP_OP_DESTINATION_ATOP: return dp * sa + sp * (1 - da);
		case COMP_OP_XOR: return sp * (1 - da) + dp * (1 - sa);
		case COMP_OP_CLEAR: return 0;
	}
	double high = s > d ? s : d;
	double low = s > d ? d : s;
	double mix = op == COMP_OP_DIFFERENCE ? high - low
		: op == COMP_OP_LIGHTEN ? high : low;
	return sp * (1 - da) + dp * (1 - sa) + mix * sa * da;
}


static uint32
Pack(const comp_op_pixel& c)
{
	return ((uint32)c.a << 24) | ((uint32)c.r << 16) | ((uint32)c.g << 8)
		| (uint32)c.b;
}


static uint32
RasterBlend(int op, uint32 destination, const rgb_color& source)
{
	r5_raster_blend blend;
	blend.mode = 10;
	blend.alphaKind = op + 4;
	blend.solid = 1;
	blend.high[0] = source.red;
	blend.high[1] = source.green;
	blend.high[2] = source.blue;
	blend.high[3] = source.alpha;
	uint32 row[16];
	for (int i = 0; i < 16; i++)
		row[i] = destination;
	r5_raster_plane plane;
	plane.bits = (const uint8*)row;
	plane.bytesPerRow = sizeof(row);
	plane.width = 16;
	plane.height = 1;
	r5_raster_blend_rect(blend, plane, 0, 0, 15, 0);
	return row[7];
}


static uint32
PainterBlend(Painter& painter, alpha_function function, uint32 destination,
	const rgb_color& source)
{
	for (uint32 i = 0; i < kWidth * kHeight; i++)
		sPixels[i] = destination;
	painter.SetHighColor(source);
	painter.SetDrawingMode(B_OP_ALPHA);
	painter.SetBlendingMode(B_PIXEL_ALPHA, function);
	painter.FillRect(BRect(4, 4, 13, 13));
	return sPixels[9 * kWidth + 9];
}


/*!	#6416: the B_ALPHA_COMPOSITE_* functions on straight colours, the same in
	Painter, the Skia raster blend and the shader.
*/
static int
Composite(Painter& painter, TestBuffer& pixels)
{
	static const struct {
		alpha_function	function;
		const char*		name;
	} kOps[] = {
		{ B_ALPHA_COMPOSITE_SOURCE_IN, "source in" },
		{ B_ALPHA_COMPOSITE_SOURCE_OUT, "source out" },
		{ B_ALPHA_COMPOSITE_SOURCE_ATOP, "source atop" },
		{ B_ALPHA_COMPOSITE_DESTINATION_OVER, "destination over" },
		{ B_ALPHA_COMPOSITE_DESTINATION_IN, "destination in" },
		{ B_ALPHA_COMPOSITE_DESTINATION_OUT, "destination out" },
		{ B_ALPHA_COMPOSITE_DESTINATION_ATOP, "destination atop" },
		{ B_ALPHA_COMPOSITE_XOR, "xor" },
		{ B_ALPHA_COMPOSITE_CLEAR, "clear" },
		{ B_ALPHA_COMPOSITE_DIFFERENCE, "difference" },
		{ B_ALPHA_COMPOSITE_LIGHTEN, "lighten" },
		{ B_ALPHA_COMPOSITE_DARKEN, "darken" }
	};
	static const int kValues[] = { 0, 1, 58, 127, 128, 200, 254, 255 };
	const int kCount = sizeof(kValues) / sizeof(kValues[0]);

	BRegion all(BRect(0, 0, kWidth - 1, kHeight - 1));
	painter.AttachToBuffer(&pixels);
	painter.ConstrainClipping(&all);
	painter.SetPattern(B_SOLID_HIGH);

	int failed = 0;
	for (int op = 0; op < 12; op++) {
		int formula = 0;
		int shader = 0;
		int raster = 0;
		int inPainter = 0;
		for (int i = 0; i < kCount * kCount * kCount * kCount; i++) {
			int dc = kValues[i % kCount];
			int da = kValues[i / kCount % kCount];
			int sc = kValues[i / kCount / kCount % kCount];
			int sa = kValues[i / kCount / kCount / kCount];
			comp_op_pixel d = { dc, 255 - dc, 77, da };
			comp_op_pixel s = { sc, 255 - sc, 31, sa };
			for (int cov = 0; cov < 256; cov += 51) {
				comp_op_pixel r = comp_op(op, d, s, cov);
				double c = cov / 255.0;
				double want = Reference(op, dc / 255.0, da / 255.0,
					sc / 255.0, sa / 255.0) * c + dc / 255.0 * da / 255.0
						* (1 - c);
				double wantAlpha = Reference(op, 1, da / 255.0, 1, sa / 255.0);
				if (op == COMP_OP_DIFFERENCE) {
					// two whites have no difference, the alpha is the union
					wantAlpha = (da + sa - da * sa / 255.0) / 255.0;
				}
				wantAlpha = wantAlpha * c + da / 255.0 * (1 - c);
				// rounded twice at an edge
				if (r.r < 0 || r.r > 255 || r.a < 0 || r.a > 255
					|| !Near(r.a / 255.0, wantAlpha, 1.6 / 255)
					|| !Near(r.r * r.a / 65025.0, want, 2.2 / 255))
					formula++;
				int4 g = compOp(op, int4(int3(d.r, d.g, d.b), d.a),
					int4(int3(s.r, s.g, s.b), s.a), cov);
				if (g.r != r.r || g.g != r.g || g.b != r.b || g.a != r.a)
					shader++;
			}
			uint32 want = Pack(comp_op(op, d, s, 255));
			rgb_color color = { (uint8)s.r, (uint8)s.g, (uint8)s.b,
				(uint8)s.a };
			if (RasterBlend(op, Pack(d), color) != want)
				raster++;
			if (PainterBlend(painter, kOps[op].function, Pack(d), color)
					!= want)
				inPainter++;
		}
		printf("%s %s: wrong: formula %d, shader %d, raster %d, Painter %d\n",
			formula + shader + raster + inPainter == 0 ? "ok" : "FAILED",
			kOps[op].name, formula, shader, raster, inPainter);
		failed += formula + shader + raster + inPainter;
	}

	// steps 4 and 7 of the page: half white in a blue box, blue behind it
	const rgb_color blue = { 58, 123, 213, 255 };
	const rgb_color halfWhite = { 255, 255, 255, 128 };
	uint32 r = RasterBlend(COMP_OP_SOURCE_IN, 0xff3a7bd5, halfWhite);
	uint32 p = PainterBlend(painter, B_ALPHA_COMPOSITE_SOURCE_IN, 0xff3a7bd5,
		halfWhite);
	printf("half white in the box: raster %08x, Painter %08x\n", r, p);
	failed += Check("half white in the box is ffffff, alpha 80",
		r == 0x80ffffff && p == r);
	r = RasterBlend(COMP_OP_DESTINATION_OVER, 0x80ffffff, blue);
	p = PainterBlend(painter, B_ALPHA_COMPOSITE_DESTINATION_OVER, 0x80ffffff,
		blue);
	printf("blue behind it: raster %08x, Painter %08x\n", r, p);
	failed += Check("blue behind half white is light blue",
		r == 0xff9dbdea && p == r);
	return failed != 0;
}


// The buffer of a layer: a part of the picture, from kLayerLeft, kLayerTop.
static const uint32 kLayerWidth = 40;
static const uint32 kLayerHeight = 30;
static const int32 kLayerLeft = 10;
static const int32 kLayerTop = 6;

enum layer_drawing {
	kHorizontalLine,
	kLowLine,
	kVerticalLine,
	kSlantedLine,
	kStrokedRect,
	kFilledRect,
	kFilledRectColor,
	kFilledRegion,
	kVerticalGradient,
	kInverted,
	kBlended,
	kBitmap,
	kBitmapOver,
	kBitmapNearest,
	kBitmapBilinear,
	kLayerDrawingCount
};

static const char* const kLayerDrawings[kLayerDrawingCount] = {
	"horizontal line", "line below the height of the layer", "vertical line",
	"slanted line", "stroked rectangle", "filled rectangle",
	"filled rectangle, colour", "filled region", "vertical gradient",
	"inverted rectangle", "rectangle with alpha", "bitmap", "bitmap, over",
	"scaled bitmap, nearest neighbour", "scaled bitmap, bilinear"
};


static void
DrawInLayer(Painter& painter, layer_drawing drawing)
{
	using namespace BitmapPainterPrivate;

	const rgb_color red = { 200, 40, 20, 255 };
	const rgb_color blue = { 20, 40, 200, 255 };
	const rgb_color halfRed = { 200, 40, 20, 128 };
	const BRect rect(14, 9, 45, 32);

	// 32 x 24, the size of rect; each pixel has its own colour
	static uint32 sBits[32 * 24];
	for (uint32 i = 0; i < 32 * 24; i++)
		sBits[i] = 0xff000000 | (i % 32) * 0x060000 | (i / 32) * 0x0900 | 0x11;
	agg::rendering_buffer bitmap((agg::int8u*)sBits, 32, 24, 32 * 4);
	agg::rendering_buffer half((agg::int8u*)sBits, 16, 12, 32 * 4);

	painter.SetPattern(B_SOLID_HIGH);
	painter.SetHighColor(red);
	painter.SetDrawingMode(B_OP_COPY);
	painter.SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	switch (drawing) {
		case kHorizontalLine:
			painter.StraightLine(BPoint(12, 20), BPoint(40, 20), red);
			break;
		case kLowLine:
			painter.StraightLine(BPoint(12, 33), BPoint(40, 33), red);
			break;
		case kVerticalLine:
			painter.StraightLine(BPoint(20, 8), BPoint(20, 30), red);
			break;
		case kSlantedLine:
			painter.StrokeLine(BPoint(12, 8), BPoint(40, 30));
			break;
		case kStrokedRect:
			painter.StrokeRect(rect, red);
			break;
		case kFilledRect:
			painter.FillRect(rect);
			break;
		case kFilledRectColor:
			painter.FillRect(rect, red);
			break;
		case kFilledRegion:
		{
			BRegion region(rect);
			FillRegion(painter, region, red);
			break;
		}
		case kVerticalGradient:
		{
			BGradientLinear gradient(0, 9, 0, 32);
			gradient.AddColor(red, 0);
			gradient.AddColor(blue, 255);
			painter.FillRectVerticalGradient(rect, gradient);
			break;
		}
		case kInverted:
			painter.InvertRect(rect);
			break;
		case kBlended:
			painter.SetDrawingMode(B_OP_ALPHA);
			painter.SetHighColor(halfRed);
			painter.FillRect(rect);
			break;
		case kBitmap:
		{
			DrawBitmapNoScale<Bgr32Copy> draw;
			draw.Draw(painter.fInternal, bitmap, 4, IntPoint(14, 9), rect);
			break;
		}
		case kBitmapOver:
		{
			DrawBitmapNoScale<Bgr32Alpha> draw;
			draw.Draw(painter.fInternal, bitmap, 4, IntPoint(14, 9), rect);
			break;
		}
		case kBitmapNearest:
			DrawBitmapNearestNeighborCopy::Draw(&painter, painter.fInternal,
				half, IntPoint(14, 9), 2, 2, rect);
			break;
		case kBitmapBilinear:
		{
			DrawBitmapBilinear<ColorTypeRgb, DrawModeCopy> draw;
			draw.Draw(&painter, painter.fInternal, half, IntPoint(14, 9), 2, 2,
				rect);
			break;
		}
		default:
			break;
	}
}


/*!	#6506: what is drawn into a layer is the same part of the picture as
	without a layer. The slanted line goes through AGG, which was right.
*/
static int
Layers()
{
	static uint32 sLayer[kWidth * kHeight];
		// larger than the layer, for what lands in the wrong place
	TestBuffer pixels(sPixels, kWidth, kHeight);
	TestBuffer layerPixels(sLayer, kLayerWidth, kLayerHeight);
	BRegion clipping(BRect(kLayerLeft, kLayerTop,
		kLayerLeft + kLayerWidth - 1, kLayerTop + kLayerHeight - 1));
	const uint32 kBackground = 0xff3a7bd5;

	int failed = 0;
	for (int32 i = 0; i < kLayerDrawingCount; i++) {
		for (uint32 j = 0; j < kWidth * kHeight; j++)
			sPixels[j] = sLayer[j] = kBackground;

		Painter painter;
		painter.AttachToBuffer(&pixels);
		painter.ConstrainClipping(&clipping);
		DrawInLayer(painter, (layer_drawing)i);

		Painter layer;
		layer.AttachToBuffer(&layerPixels);
		layer.SetRendererOffset(kLayerLeft, kLayerTop);
		layer.ConstrainClipping(&clipping);
		if (i == 0) {
			failed += Check("layer: the bounds are where it is",
				layer.Bounds() == clipping.Frame());
		}
		DrawInLayer(layer, (layer_drawing)i);

		int32 drawn = 0;
		int32 wrong = 0;
		for (uint32 y = 0; y < kLayerHeight; y++) {
			for (uint32 x = 0; x < kLayerWidth; x++) {
				uint32 want = sPixels[(y + kLayerTop) * kWidth + x
					+ kLayerLeft];
				drawn += want != kBackground;
				wrong += sLayer[y * kLayerWidth + x] != want;
			}
		}
		for (uint32 j = kLayerWidth * kLayerHeight; j < kWidth * kHeight; j++)
			wrong += sLayer[j] != kBackground;
		printf("%s layer: %s, %d pixels, %d wrong\n",
			drawn > 0 && wrong == 0 ? "ok" : "FAILED", kLayerDrawings[i],
			(int)drawn, (int)wrong);
		failed += drawn == 0 || wrong != 0;
	}
	return failed != 0;
}


int
main(int argc, char** argv)
{
	int test = argc > 1 ? atoi(argv[1]) : 0;
	const rgb_color white = { 255, 255, 255, 255 };
	TestBuffer pixels(sPixels, kWidth, kHeight);
	TestBuffer none(NULL, 0, 0);
	BRegion region(BRect(4, 4, 13, 13));
	Painter painter;

	switch (test) {
		case 0:
			// with a buffer it draws, and nothing outside the buffer
			painter.AttachToBuffer(&pixels);
			painter.ConstrainClipping(&region);
			FillRegion(painter, region, white);
			if (Check("attached: 100 pixels drawn", Drawn() == 100) != 0)
				return 1;
			return Check("attached: bounds 0,0,63,47",
				painter.Bounds() == BRect(0, 0, kWidth - 1, kHeight - 1));

		case 1:
			// the crash of the stick of 24 December: detached, filled
			painter.AttachToBuffer(&pixels);
			painter.DetachFromBuffer();
			FillRegion(painter, region, white);
			return Check("detached: FillRegion() draws nothing",
				Drawn() == 0);

		case 2:
			painter.DetachFromBuffer();
			return Check("detached: the bounds are not valid",
				!painter.Bounds().IsValid());

		case 3:
			// a buffer without pixels must not leave the one before
			painter.AttachToBuffer(&pixels);
			painter.ConstrainClipping(&region);
			painter.AttachToBuffer(&none);
			FillRegion(painter, region, white);
			painter.FillRect(BRect(4, 4, 13, 13), white);
			return Check("a buffer without pixels: the one before is let go",
				Drawn() == 0);

		case 4:
			// every rectangle call of the server's own drawing, detached
			painter.ConstrainClipping(&region);
			painter.FillRect(BRect(4, 4, 13, 13), white);
			painter.StraightLine(BPoint(4, 4), BPoint(4, 13), white);
			painter.StraightLine(BPoint(4, 4), BPoint(13, 4), white);
			painter.InvertRect(BRect(4, 4, 13, 13));
			painter.StrokeRect(BRect(4, 4, 13, 13), white);
			painter.FillRectNoClipping(region.RectAtInt(0), white);
			return Check("detached: no call writes", Drawn() == 0);

		case 5:
		{
			// a region set while there is no buffer counts after it, also
			// for the anti-aliased shapes (the rasterizer's clip box)
			BRegion before(BRect(0, 0, 1, 1));
			painter.AttachToBuffer(&pixels);
			painter.ConstrainClipping(&before);
			painter.DetachFromBuffer();
			painter.ConstrainClipping(&region);
			painter.AttachToBuffer(&pixels);
			painter.SetHighColor(white);
			painter.FillRoundRect(BRect(4, 4, 13, 13), 3, 3);
			return Check("the region set while detached is used", Drawn() > 40);
		}

		case 6:
			return Transparent(painter, pixels);

		case 8:
			return Layers();

		case 7:
			return Composite(painter, pixels);
	}
	return 2;
}
