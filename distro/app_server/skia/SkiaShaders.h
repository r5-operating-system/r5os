/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12: the SkSL of the R5 shaders (docs/APP-SERVER-GPU-DRAWING.md,
 * part 4, "The same blending as Painter").
 *
 * The R5 blend shader (kR5BlendHead and the pieces after it) does, per
 * pixel, what the drawing_modes headers of Painter do: it reads the
 * destination (a copy of the target under the drawing), the coverage Skia
 * computed for the shape, and the source (the pattern's
 * high or low colour, or a colour per pixel from a gradient or a bitmap),
 * and writes Haiku's integer result. A Skia blender gets one source colour
 * only; Haiku's formulas need the colour, its alpha and the coverage, so
 * the destination comes in as an image and the draw uses kSrc.
 *
 * Every value is an 8-bit integer, as in Painter; the arithmetic is in
 * int, so it is exact on every driver.
 */
#ifndef SKIA_SHADERS_H
#define SKIA_SHADERS_H


enum {
	kSpecialNone			= 0,
	kSpecialInvertRect		= 1,	// Painter::_InvertRect32: rgb only
	kSpecialCopy32			= 2,	// Bgr32Copy, CMap8Copy, nearest copy
	kSpecialOver32Magic		= 3,	// Bgr32Over: skip B_TRANSPARENT_MAGIC_RGBA32
	kSpecialCopyIfAlpha		= 4,	// CMap8Over
	kSpecialAlphaBlend		= 5,	// Bgr32Alpha
	kSpecialRgbCopy			= 6,	// DrawBitmapBilinear DrawModeCopy
	kSpecialAlphaOverlayRgb	= 7,	// DrawBitmapBilinear DrawModeAlphaOverlay
	kSpecialBlendLine32		= 8		// _BlendRect32, blend_line32()
};


/*!	14 Dec 2026 (performance audit P1): kR5BlendSkSL was one shader of
	every mode, compOp, special and sampling, with blendPixel() inlined
	four times; on some drivers one pipeline took seconds to compile. The
	same text is now cut into the pieces below, and blend_effect() in
	SkiaPainter.cpp puts four shaders together from them: fills (no
	special, no Painter sampling, no compOp, no subpixel text), bitmaps
	(specials and Painter's sampling, no compOp), subpixel text in the
	solid high colour (B_OP_COPY, B_OP_OVER), and all of it for the rest.
	Every function is the old one, word for word; a piece that a shader
	never reaches is a stub, so a pixel comes out as before.
*/
static const char* kR5BlendHead = R"SKSL(
uniform shader dstImage;
uniform shader coverImage;
uniform shader srcColors;
uniform shader maskImage;

uniform int mode;
uniform int alphaKind;
uniform int solid;
uniform int solidLow;
uniform int useColors;
uniform int hasCover;
uniform int hasMask;
uniform int special;
uniform int blendAlpha;
uniform float4 high;
uniform float4 low;
uniform float4 pat0;
uniform float4 pat1;
uniform float2 patOffset;
// the bytes of B_TRANSPARENT_MAGIC_RGBA32 in memory (b, g, r, a)
uniform float4 magic;
// Painter's own scaled bitmap sampling (DrawBitmapNearestNeighbor.h,
// DrawBitmapBilinear.h): 0 Skia's, 1 nearest, 2 bilinear (BilinearDefault),
// 3 bilinear for scale 1.5, 2, 2.5 and 3 in B_OP_COPY
// (BilinearLowFilterRatio, the variant x86_64 takes, since it has no SIMD
// version). srcColors is then the bitmap in texel coordinates.
uniform int sampling;
uniform float2 destOrigin;
uniform float2 srcSize;
uniform float2 bscale;
uniform float2 srcShift;
// step 5b: translucency (source alpha) blended in linear light; 0 the
// classic 8-bit blend of Haiku
uniform int linear;
// 27 Dec 2026 (#6146): the target is a window with glass views. A pixel of
// glass has alpha 0 to 254 and shows what is behind the window.
uniform int glass;


int4 toI(half4 c) { return int4(float4(c) * 255.0 + 0.5); }
half4 toH(int4 c) { return half4(float4(c) / 255.0); }

int imin(int a, int b) { return a < b ? a : b; }
int imax(int a, int b) { return a > b ? a : b; }

int3 blendRGB(int3 d, int3 s, int a) { return ((s - d) * a + d * 256) / 256; }
int3 blend16RGB(int3 d, int3 s, int a) { return ((s - d) * a + d * 65536) / 65536; }

// step 5b: mix in linear light with the sRGB curve (IEC 61966-2-1), as
// the compositor's shaders do their own arithmetic on unpacked words; a in
// 0..1. The window buffers stay 8-bit sRGB.
float3 toLinear(int3 c) {
	float3 v = float3(c) / 255.0;
	return mix(v / 12.92, pow((v + 0.055) / 1.055, float3(2.4)),
		step(float3(0.04045), v));
}
int3 toSrgb(float3 l) {
	l = clamp(l, 0.0, 1.0);
	float3 v = mix(l * 12.92, 1.055 * pow(l, float3(1.0 / 2.4)) - 0.055,
		step(float3(0.0031308), l));
	return int3(v * 255.0 + 0.5);
}
int3 linearRGB(int3 d, int3 s, float a) {
	return toSrgb(mix(toLinear(d), toLinear(s), a));
}
int3 alphaRGB(int3 d, int3 s, int a) {
	return linear != 0 ? linearRGB(d, s, float(a) / 255.0) : blendRGB(d, s, a);
}

int4 composite(int4 d, int3 s, int a) {
	// 9 Dec 2026: nothing is drawn. Haiku's BLEND_COMPOSITE wrote the
	// source colour with alpha 0 over a transparent pixel; on a glass view
	// alpha 0 is the glass and its colour the tint (effects.comp), so the
	// faintest edge pixel of glass text showed as a dark speck (w38)
	if (a == 0)
		return d;
	if (d.a == 255)
		return int4(alphaRGB(d.rgb, s, a), 255);
	if (d.a == 0)
		return int4(s, a);
	int rest = 255 - a;
	int temp = 65025 - rest * (255 - d.a);
	int dstA = d.a * rest;
	int srcA = 255 * a;
	return int4((d.rgb * dstA + s * srcA) / temp, temp / 255);
}


int4 over(int4 d, int3 s, int cov) {
	if (cov == 255)
		return int4(s, 255);
	// the edge of a letter or a shape on glass keeps its own colour and gets
	// its coverage as alpha; mixed with the tint and opaque it was a light rim
	if (glass != 0 && d.a != 255)
		return composite(d, s, cov);
	return int4(alphaRGB(d.rgb, s, cov), 255);
}


int4 alpha16(int4 d, int3 s, int a16, int compositeKind) {
	if (a16 == 0)
		return d;
	if (a16 == 65025)
		return int4(s, 255);
	if (compositeKind != 0)
		return composite(d, s, a16 / 255);
	if (linear != 0)
		return int4(linearRGB(d.rgb, s, float(a16) / 65025.0), 255);
	return int4(blend16RGB(d.rgb, s, a16), 255);
}


)SKSL";

static const char* kR5BlendCompOp = R"SKSL(
// AGG's comp_op_rgba_* (agg_pixfmt_rgba.h) as Painter's AggCompOpAdapter
// applies them to Haiku's straight bytes; base_mask 255, base_shift 8,
// AGG's own rounding kept (also dst_out's "+ base_shift")
int4 scaleBy(int4 s, int cov) { return (s * cov + 255) / 256; }

int4 compOp(int op, int4 d, int4 s, int cov) {
	if (op == 0 || op == 1) {
		// source in, source out
		int da = op == 0 ? d.a : 255 - d.a;
		int4 v = (s * da + 255) / 256;
		if (cov < 255)
			return (d * (255 - cov) + 255) / 256 + (v * cov + 255) / 256;
		return v;
	}
	if (op == 2) {
		// source atop
		if (cov < 255)
			s = scaleBy(s, cov);
		int sa = 255 - s.a;
		return int4((s.rgb * d.a + d.rgb * sa + 255) / 256, d.a);
	}
	if (op == 3) {
		// destination over
		if (cov < 255)
			s = scaleBy(s, cov);
		int d1a = 255 - d.a;
		return int4(d.rgb + (s.rgb * d1a + 255) / 256,
			s.a + d.a - (s.a * d.a + 255) / 256);
	}
	if (op == 4) {
		// destination in
		int sa = s.a;
		if (cov < 255)
			sa = 255 - (cov * (255 - sa) + 255) / 256;
		return (d * sa + 255) / 256;
	}
	if (op == 5) {
		// destination out
		int sa = s.a;
		if (cov < 255)
			sa = (sa * cov + 255) / 256;
		sa = 255 - sa;
		return (d * sa + 8) / 256;
	}
	if (op == 6) {
		// destination atop
		int da = 255 - d.a;
		if (cov < 255) {
			int3 v = (d.rgb * s.a + s.rgb * da + 255) / 256;
			int alpha = 255 - cov;
			return int4((d.rgb * alpha + 255) / 256 + (v * cov + 255) / 256,
				(d.a * alpha + 255) / 256 + (s.a * cov + 255) / 256);
		}
		return int4((d.rgb * s.a + s.rgb * da + 255) / 256, s.a);
	}
	if (op == 8) {
		// clear
		if (cov < 255)
			return (d * (255 - cov) + 255) / 256;
		return int4(0);
	}
	if (cov < 255)
		s = scaleBy(s, cov);
	if (s.a == 0)
		return d;
	if (op == 7) {
		// xor
		int s1a = 255 - s.a;
		int d1a = 255 - d.a;
		return int4((d.rgb * s1a + s.rgb * d1a + 255) / 256,
			s.a + d.a - (s.a * d.a + 127) / 128);
	}
	int alpha = s.a + d.a - (s.a * d.a + 255) / 256;
	if (op == 9) {
		// difference
		int3 m = int3(imin(s.r * d.a, d.r * s.a), imin(s.g * d.a, d.g * s.a),
			imin(s.b * d.a, d.b * s.a));
		return int4(s.rgb + d.rgb - (2 * m + 255) / 256, alpha);
	}
	// lighten (10) and darken (11)
	int d1a = 255 - d.a;
	int s1a = 255 - s.a;
	int3 sd = s.rgb * d.a;
	int3 ds = d.rgb * s.a;
	int3 m = op == 10
		? int3(imax(sd.r, ds.r), imax(sd.g, ds.g), imax(sd.b, ds.b))
		: int3(imin(sd.r, ds.r), imin(sd.g, ds.g), imin(sd.b, ds.b));
	return int4((m + s.rgb * d1a + d.rgb * s1a + 255) / 256, alpha);
}


)SKSL";

static const char* kR5BlendCompOpNone = R"SKSL(
// not reached: the caller picks this shader only without a compOp
int4 compOp(int op, int4 d, int4 s, int cov) { return d; }


)SKSL";

static const char* kR5BlendPattern = R"SKSL(
int brightness(int3 c) { return (308 * c.r + 600 * c.g + 116 * c.b) / 1024; }

float patRow(int y) {
	if (y == 0) return pat0.x;
	if (y == 1) return pat0.y;
	if (y == 2) return pat0.z;
	if (y == 3) return pat0.w;
	if (y == 4) return pat1.x;
	if (y == 5) return pat1.y;
	if (y == 6) return pat1.z;
	return pat1.w;
}

bool isHigh(float2 px) {
	if (solid != 0)
		return solidLow == 0;
	float fy = px.y - patOffset.y;
	float fx = px.x - patOffset.x;
	int y = int(fy - 8.0 * floor(fy / 8.0));
	int x = int(fx - 8.0 * floor(fx / 8.0));
	float bit = floor(patRow(y) / exp2(float(7 - x)));
	return bit - 2.0 * floor(bit / 2.0) > 0.5;
}

int4 selectSwap(int4 d, int3 h, int3 l, int cov) {
	if (d.rgb == h)
		return over(d, l, cov);
	if (d.rgb == l)
		return over(d, h, cov);
	return d;
}


)SKSL";

static const char* kR5BlendSampling = R"SKSL(
int4 texel(float x, float y) {
	return toI(srcColors.eval(float2(x + 0.5, y + 0.5)));
}

// Painter: index = i * w / (w * scale), rounded down
int4 sampleNearest(float2 px) {
	float2 i = px - destOrigin;
	float x = floor(i.x * srcSize.x / (srcSize.x * bscale.x)) + srcShift.x;
	float y = floor(i.y * srcSize.y / (srcSize.y * bscale.y)) + srcShift.y;
	return texel(x, y);
}

// Painter: the corners of source and destination meet; 8-bit weights,
// a weight of 255 takes the one pixel
// The filter weights of DrawBitmapBilinear::Draw(): index and weight of
// the left (top) texel, 255 a direct hit.
float2 bilinearWeights(float i, float size, float scale) {
	float f = i * (size - 1.0) / (size * scale - 1.0);
	float n = floor(f);
	return float2(n, float(255 - int((f - n) * 255.0)));
}

// Whether BilinearLowFilterRatio copies the whole texel, alpha included.
bool bilinearDirectHit(float2 px) {
	float2 i = px - destOrigin;
	return sampling == 3
		&& bilinearWeights(i.x, srcSize.x, bscale.x).y == 255.0
		&& bilinearWeights(i.y, srcSize.y, bscale.y).y == 255.0;
}

int4 sampleBilinear(float2 px) {
	float2 i = px - destOrigin;
	float2 wx = bilinearWeights(i.x, srcSize.x, bscale.x);
	float2 wy = bilinearWeights(i.y, srcSize.y, bscale.y);
	int wl = int(wx.y);
	int wt = int(wy.y);
	int wr = 255 - wl;
	int wb = 255 - wt;
	float x = wx.x + srcShift.x;
	float y = wy.x + srcShift.y;
	int4 s00 = texel(x, y);
	// BilinearDefault: the last column and row of the bitmap (weight 255
	// at its last texel), the corner, and a bitmap one row high
	bool lastColumn = wl == 255 && wx.x >= srcSize.x - 1.0;
	bool lastRow = wt == 255 && wy.x >= srcSize.y - 1.0;
	if (sampling == 3) {
		// BilinearLowFilterRatio: every direct hit is special
		lastColumn = wl == 255;
		lastRow = wt == 255;
	}
	if (lastColumn && lastRow)
		return s00;
	if (lastRow || srcSize.y <= 1.0)
		return (s00 * wl + texel(x + 1.0, y) * wr) / 256;
	if (lastColumn)
		return (s00 * wt + texel(x, y + 1.0) * wb) / 256;
	int4 top = s00 * wl + texel(x + 1.0, y) * wr;
	int4 bottom = texel(x, y + 1.0) * wl + texel(x + 1.0, y + 1.0) * wr;
	// (a * wTop + b * wBottom) >> 16 in uint32, without int overflow
	return int4((float4(top) * float(wt) + float4(bottom) * float(wb))
		/ 65536.0);
}

int4 source(float2 p) {
	if (sampling == 1)
		return sampleNearest(floor(p));
	if (sampling >= 2)
		return sampleBilinear(floor(p));
	return toI(srcColors.eval(p));
}


)SKSL";

static const char* kR5BlendSamplingNone = R"SKSL(
// sampling 0 only: Skia's own sampling of the source
int4 source(float2 p) { return toI(srcColors.eval(p)); }
bool bilinearDirectHit(float2 px) { return false; }


)SKSL";

static const char* kR5BlendSpecial = R"SKSL(
int4 blendSpecial(int4 d, float2 p) {
	int4 H = int4(high);
	int4 L = int4(low);
	int4 r = d;
	int4 c = source(p);
	if (special == 1) {
		r = int4(255 - d.rgb, d.a);
	} else if (special == 2) {
		r = c;
	} else if (special == 3) {
		if (c.bgra != int4(magic))
			r = c;
	} else if (special == 4) {
		if (c.a != 0)
			r = c;
	} else if (special == 5) {
		if (c.a == 255)
			r = c;
		else
			r = int4(alphaRGB(d.rgb, c.rgb, c.a), d.a);
	} else if (special == 6) {
		r = bilinearDirectHit(floor(p)) ? c : int4(c.rgb, d.a);
	} else if (special == 7) {
		if (c.a == 255)
			r = int4(c.rgb, d.a);
		else
			r = int4(alphaRGB(d.rgb, c.rgb, c.a), d.a);
	} else if (special == 8) {
		int a = blendAlpha;
		int3 s = (H.rgb * a) / 256;
		r = int4((d.rgb * (255 - a)) / 256 + s, d.a);
	}
	return r;
}


)SKSL";

static const char* kR5BlendSpecialNone = R"SKSL(
// not reached: the caller picks this shader only for special 0
int4 blendSpecial(int4 d, float2 p) { return d; }


)SKSL";

static const char* kR5BlendPatternPixel = R"SKSL(
int4 blendPattern(int4 d, int cov, float2 px) {
	int4 H = int4(high);
	int4 L = int4(low);
	int4 r = d;
	bool hi = isHigh(px);
	int4 col = hi ? H : L;
	int4 rend = solidLow != 0 ? L : H;
	if (mode == 0) {
		if (solid != 0)
			r = over(d, rend.rgb, cov);
		else if (cov == 255)
			r = int4(col.rgb, 255);
		else
			r = int4(alphaRGB(L.rgb, col.rgb, cov), 255);
	} else if (mode == 1) {
		if (hi)
			r = over(d, H.rgb, cov);
	} else if (mode == 2) {
		if (hi)
			r = over(d, L.rgb, cov);
	} else if (mode == 3) {
		if (hi)
			r = over(d, 255 - d.rgb, cov);
	} else if (mode == 4) {
		r = over(d, int3(imin(255, d.r + col.r), imin(255, d.g + col.g),
			imin(255, d.b + col.b)), cov);
	} else if (mode == 5) {
		r = over(d, int3(imax(0, d.r - col.r), imax(0, d.g - col.g),
			imax(0, d.b - col.b)), cov);
	} else if (mode == 6) {
		r = over(d, (d.rgb + col.rgb) / 2, cov);
	} else if (mode == 7) {
		if (brightness(col.rgb) < brightness(d.rgb))
			r = over(d, col.rgb, cov);
	} else if (mode == 8) {
		if (brightness(col.rgb) > brightness(d.rgb))
			r = over(d, col.rgb, cov);
	} else if (mode == 9) {
		if (hi)
			r = selectSwap(d, H.rgb, L.rgb, cov);
	} else if (mode == 10 && alphaKind >= 4) {
		// AggCompOpAdapter: the pattern's colour at this pixel
		r = compOp(alphaKind - 4, d, col, cov);
	} else if (mode == 10) {
		int3 c3 = solid != 0 ? rend.rgb : col.rgb;
		int ca = solid != 0 ? rend.a : col.a;
		if (alphaKind == 0 || alphaKind == 1) {
			int a16 = H.a * cov;
			if (solid != 0 && alphaKind == 0 && cov == 255 && a16 != 65025
				&& a16 != 0) {
				int a = a16 / 256;
				r = int4((d.rgb * (255 - a)) / 256 + (c3 * a) / 256, d.a);
			} else {
				r = alpha16(d, c3, a16, alphaKind);
				if (solid != 0 && alphaKind == 0 && d.a == 0 && H.a < 255)
					r.a = 0;
			}
		} else {
			int a16 = ca * cov;
			if (solid != 0 && alphaKind == 2 && cov == 255 && a16 != 65025
				&& a16 != 0) {
				int a = a16 / 256;
				r = int4((d.rgb * (255 - a)) / 256 + (c3 * a) / 256, d.a);
			} else {
				r = alpha16(d, c3, a16, alphaKind == 3 ? 1 : 0);
				if (solid != 0 && alphaKind == 2 && d.a == 0 && ca < 255)
					r.a = 0;
			}
		}
	}
	return r;
}


)SKSL";

static const char* kR5BlendPatternPixelNone = R"SKSL(
// not reached: the caller picks this shader only for a colour per pixel
int4 blendPattern(int4 d, int cov, float2 px) { return d; }


)SKSL";

static const char* kR5BlendColorsPixel = R"SKSL(
int4 blendColors(int4 d, int cov, float2 p) {
	int4 H = int4(high);
	int4 L = int4(low);
	int4 r = d;
	// a colour per pixel: blend_color_hspan_*()
	int4 c = source(p);
	if (mode == 0) {
		if (solid != 0)
			r = over(d, c.rgb, cov);
		else if (cov == 255)
			r = c;
		else
			r = int4(alphaRGB(L.rgb, c.rgb, cov), 255);
	} else if (mode == 10 && alphaKind >= 4) {
		r = compOp(alphaKind - 4, d, c, cov);
	} else if (mode == 10) {
		if (alphaKind == 0 || alphaKind == 1)
			r = alpha16(d, c.rgb, (H.a * c.a * cov) / 255, alphaKind);
		else
			r = alpha16(d, c.rgb, c.a * cov, alphaKind == 3 ? 1 : 0);
	} else if (c.a > 0) {
		if (mode == 1)
			r = over(d, c.rgb, cov);
		else if (mode == 2)
			r = over(d, L.rgb, cov);
		else if (mode == 3)
			r = over(d, 255 - d.rgb, cov);
		else if (mode == 4)
			r = over(d, int3(imin(255, d.r + c.r), imin(255, d.g + c.g),
				imin(255, d.b + c.b)), cov);
		else if (mode == 5)
			r = over(d, int3(imax(0, d.r - c.r), imax(0, d.g - c.g),
				imax(0, d.b - c.b)), cov);
		else if (mode == 6)
			r = over(d, (d.rgb + c.rgb) / 2, cov);
		else if (mode == 7) {
			if (brightness(c.rgb) < brightness(d.rgb))
				r = over(d, c.rgb, cov);
		} else if (mode == 8) {
			if (brightness(c.rgb) > brightness(d.rgb))
				r = over(d, c.rgb, cov);
		} else if (mode == 9)
			r = selectSwap(d, H.rgb, L.rgb, cov);
	}
	return r;
}


)SKSL";

static const char* kR5BlendPixel = R"SKSL(
int4 blendPixel(int4 d, int cov, float2 p, float2 px) {
	if (special != 0)
		return blendSpecial(d, p);
	if (useColors == 0)
		return blendPattern(d, cov, px);
	return blendColors(d, cov, p);
}


)SKSL";

static const char* kR5BlendLcdAny = R"SKSL(
int4 lcdChannel(int4 d, int cov, float2 p, float2 px) {
	return blendPixel(d, cov, p, px);
}


)SKSL";

static const char* kR5BlendLcdSolid = R"SKSL(
// blendPixel() for special 0, the solid high colour, B_OP_COPY or
// B_OP_OVER: both are over(d, H.rgb, cov) there
int4 lcdChannel(int4 d, int cov, float2 p, float2 px) {
	return over(d, int4(high).rgb, cov);
}


)SKSL";

static const char* kR5BlendMainOpen = R"SKSL(
half4 main(float2 p) {
	float2 px = floor(p);
	half4 dstColor = dstImage.eval(p);
	int4 d = toI(dstColor);
)SKSL";

static const char* kR5BlendMainLcd = R"SKSL(
	if (hasCover == 2) {
		// Skia's subpixel text: black on white, one coverage per channel
		// (the *SUBPIX forms: each channel blended with its own coverage)
		int4 c = toI(coverImage.eval(p));
		int3 cov3 = 255 - c.rgb;
		if (hasMask != 0) {
			int4 m = toI(maskImage.eval(p));
			int3 inside = (255 + cov3 * m.r) / 256;
			cov3 = int3(cov3.r == 0 ? 0 : m.g > 0 ? m.r : inside.r,
				cov3.g == 0 ? 0 : m.g > 0 ? m.r : inside.g,
				cov3.b == 0 ? 0 : m.g > 0 ? m.r : inside.b);
		}
		if (cov3 == int3(0))
			return dstColor;
		int4 rr = cov3.r == 0 ? d : lcdChannel(d, cov3.r, p, px);
		int4 rg = cov3.g == 0 ? d : lcdChannel(d, cov3.g, p, px);
		int4 rb = cov3.b == 0 ? d : lcdChannel(d, cov3.b, p, px);
		// 9 Dec 2026: the alpha is green's; a glass pixel (alpha 0) that
		// stays at alpha 0 keeps its colour (composite())
		if (d.a == 0 && rg.a == 0)
			return dstColor;
		return toH(int4(rr.r, rg.g, rb.b, rg.a));
	}
)SKSL";

static const char* kR5BlendMainLcdOnly = R"SKSL(
	// not reached: the caller picks this shader only for subpixel text
	return dstColor;
}


)SKSL";

static const char* kR5BlendMainGrey = R"SKSL(
	int cov = 255;
	if (hasCover != 0) {
		// the alpha: shapes are drawn white, text in its own colour (so
		// Skia picks the text contrast for that colour)
		cov = toI(coverImage.eval(p)).a;
	}
	if (hasMask != 0 && cov > 0) {
		int4 m = toI(maskImage.eval(p));
		cov = m.g > 0 ? m.r : (255 + cov * m.r) / 256;
	}
	if (cov == 0)
		return dstColor;
	return toH(blendPixel(d, cov, p, px));
}
)SKSL";


/*!	AGG's gradient functions as Painter uses them: the pixel centre through
	the inverse gradient transform, the distance in 1/16 pixel
	(gradient_subpixel_shift 4), the index into the 256 colours of
	_MakeGradient().
*/
static const char* kR5GradientSkSL = R"SKSL(
uniform shader ramp;
uniform int type;
uniform float3 row0;
uniform float3 row1;
uniform float d2;
// 6 Dec 2026 (audit 4.3): two stops without a ramp image. The entry j of
// Painter::_MakeGradient(Array&): before the first stop its colour, after
// the last stop that colour, from segment.x to segment.y the colour of
// agg::rgba8::gradient() (unsigned arithmetic, so modulo 256), else 0.
uniform int twoStops;
uniform float4 color0;
uniform float4 color1;
uniform float3 stopRange;
uniform float2 segment;
// 7 Dec 2026 (audit 2.10, owner: "Juist tekenen"): type 4, a radial
// gradient with its focus where BGradientRadialFocus puts it. The function
// is agg::gradient_radial_focus (AGG 2.4, Maxim Shemanarev, modified BSD;
// followed, not copied) with focus.xy the focus in subpixels from the
// centre, focus.z its m_mul and d2 * 16 its radius. Painter passes no
// focus to it and draws every such gradient centred.
uniform float3 focus;

half4 main(float2 p) {
	float2 c = floor(p) + 0.5;
	float x = row0.x * c.x + row0.y * c.y + row0.z;
	float y = row1.x * c.x + row1.y * c.y + row1.z;
	// span_interpolator_linear: iround(v * 256), then >> 4
	float xs = floor(floor(x * 256.0 + 0.5) / 16.0);
	float ys = floor(floor(y * 256.0 + 0.5) / 16.0);
	float d;
	if (type == 0) {
		d = xs;
	} else if (type == 1) {
		d = floor(sqrt(xs * xs + ys * ys));
	} else if (type == 2) {
		d = max(abs(xs), abs(ys));
	} else if (type == 4) {
		float r = floor(d2 * 16.0 + 0.5);
		float dx = xs - focus.x;
		float dy = ys - focus.y;
		float cross = dx * focus.y - dy * focus.x;
		float d3 = r * r * (dx * dx + dy * dy) - cross * cross;
		d = floor((dx * focus.x + dy * focus.y + sqrt(abs(d3))) * focus.z
			+ 0.5);
	} else {
		d = floor(abs(atan(ys, xs)) * (d2 * 16.0) / 3.14159265358979);
	}
	float dd = d2 * 16.0;
	float index = floor((d * 256.0) / dd);
	if (d * 256.0 < 0.0)
		index = -floor((-d * 256.0) / dd);
	index = clamp(index, 0.0, 255.0);
	if (twoStops != 0) {
		float4 c = float4(0);
		if (stopRange.x > index) {
			c = color0;
		} else if (index > stopRange.y) {
			c = color1;
		} else if (index >= segment.x && index <= segment.y) {
			float f = (stopRange.y - index) / stopRange.z;
			float ik = floor(f * 256.0 + 0.5);
			c = mod(color1 + floor((color0 - color1) * ik / 256.0), 256.0);
		}
		return half4(c / 255.0);
	}
	return ramp.eval(float2(index + 0.5, 0.5));
}
)SKSL";


#endif	// SKIA_SHADERS_H
