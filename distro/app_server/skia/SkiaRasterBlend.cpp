/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * 7 Dec 2026 (Skia CPU): kR5BlendSkSL and kR5GradientSkSL (SkiaShaders.h)
 * in C++ for raster targets; SkiaRasterBlend.h says why. Function by
 * function the same as the shaders, with the same names, so the two are
 * read side by side.
 */


#include "SkiaRasterBlend.h"

#include <math.h>
#include <string.h>

#if defined(__x86_64__)
#include <immintrin.h>

#include <r5_x86_cpu.h>
#endif


namespace {


struct I4 {
	int32 r, g, b, a;
};


static inline int32
imin(int32 a, int32 b)
{
	return a < b ? a : b;
}


static inline int32
imax(int32 a, int32 b)
{
	return a > b ? a : b;
}


static inline I4
load(const uint8* p)
{
	return I4{ p[2], p[1], p[0], p[3] };
}


// floorf() is a libm call on x86_64 without SSE4.1; the gradient takes
// five per pixel. The same value for every float: |v| >= 2^23 and NaN
// are already whole (or stay NaN).
static inline float
ffloor(float v)
{
	if (!(fabsf(v) < 8388608.0f))
		return v;
	float f = (float)(int32)v;
	return f > v ? f - 1.0f : f;
}


static inline uint8
clamp8(int32 v)
{
	return (uint8)(v < 0 ? 0 : v > 255 ? 255 : v);
}


static inline void
store(uint8* p, const I4& c)
{
	p[0] = clamp8(c.b);
	p[1] = clamp8(c.g);
	p[2] = clamp8(c.r);
	p[3] = clamp8(c.a);
}


// step 5b: the sRGB curve (IEC 61966-2-1)
struct Linear {
	float table[256];

	Linear()
	{
		for (int32 i = 0; i < 256; i++) {
			float v = (float)i / 255.0f;
			table[i] = v >= 0.04045f ? powf((v + 0.055f) / 1.055f, 2.4f)
				: v / 12.92f;
		}
	}
};


static const Linear sLinear;


// toSrgb() of SkiaShaders.h for one channel, with powf()
static inline int32
to_srgb_pow(float l)
{
	l = l < 0.0f ? 0.0f : l > 1.0f ? 1.0f : l;
	float v = l >= 0.0031308f ? 1.055f * powf(l, 1.0f / 2.4f) - 0.055f
		: l * 12.92f;
	return (int32)(v * 255.0f + 0.5f);
}


/*!	14 Dec 2026 (performance audit, P6): to_srgb_pow() without a powf()
	per channel; it was three per blended pixel, nine for subpixel text.
	bound[k] is the smallest linear value to_srgb_pow() turns into k or
	more (found once by bisection over the floats), and start[i] is its
	value at i / 4096. A value starts at its bucket's entry and steps over
	the bounds inside the bucket (at most two). Within kNear of a bound
	powf() itself decides, so the result is to_srgb_pow()'s for every
	input, even where powf() is not perfectly monotonic.
*/
struct Srgb {
	static constexpr float	kNear = 0.000004f;

	float	bound[257];
	uint8	start[4097];

	Srgb()
	{
		bound[0] = 0.0f;
		for (int32 k = 1; k < 256; k++) {
			// non-negative floats sort as their bits do
			uint32 low = 0;
			float one = 1.0f;
			uint32 high;
			memcpy(&high, &one, sizeof(high));
			while (high - low > 1) {
				uint32 middle = low + (high - low) / 2;
				float value;
				memcpy(&value, &middle, sizeof(value));
				if (to_srgb_pow(value) >= k)
					high = middle;
				else
					low = middle;
			}
			memcpy(&bound[k], &high, sizeof(float));
		}
		bound[256] = HUGE_VALF;
		for (int32 i = 0; i <= 4096; i++)
			start[i] = (uint8)to_srgb_pow((float)i / 4096.0f);
	}
};


static const Srgb sSrgb;


static inline int32
to_srgb(float l)
{
	if (!(l >= 0.0f) || l > 1.0f)
		return to_srgb_pow(l);
	int32 k = sSrgb.start[(int32)(l * 4096.0f)];
	while (l >= sSrgb.bound[k + 1])
		k++;
	if (l - sSrgb.bound[k] < Srgb::kNear
		|| sSrgb.bound[k + 1] - l < Srgb::kNear)
		return to_srgb_pow(l);
	return k;
}


class Blender {
public:
	Blender(const r5_raster_blend& b)
		:
		fB(b),
		fH{ b.high[0], b.high[1], b.high[2], b.high[3] },
		fL{ b.low[0], b.low[1], b.low[2], b.low[3] }
	{
	}

	I4 BlendPixel(const I4& d, int32 cov, int32 x, int32 y,
		const uint8* src) const;

	/*!	14 Dec 2026 (performance audit, P6): subpixel text called
		BlendPixel() once per channel and kept one channel of each. A solid
		colour in the modes text is drawn with (B_OP_COPY, B_OP_OVER,
		B_OP_ERASE, B_OP_ALPHA without an AGG operator) is worked out one
		channel at a time instead, with the same arithmetic: channel k of
		BlendPixel(d, cov) for each k, the alpha of green's.
	*/
	bool LcdSupported() const
	{
		return fB.special == 0 && fB.useColors == 0 && fB.solid != 0
			&& (fB.mode == 0 || fB.mode == 1 || fB.mode == 2
				|| (fB.mode == 10 && fB.alphaKind < 4));
	}

	I4 LcdPixel(const I4& d, int32 cr, int32 cg, int32 cb) const
	{
		int32 alpha;
		int32 unused;
		I4 r;
		r.r = cr == 0 ? d.r : SolidChannel(d, 0, cr, unused);
		r.g = cg == 0 ? d.g : SolidChannel(d, 1, cg, alpha);
		r.b = cb == 0 ? d.b : SolidChannel(d, 2, cb, unused);
		r.a = cg == 0 ? d.a : alpha;
		return r;
	}

	/*!	The source of Over() for a solid B_OP_COPY, B_OP_OVER or B_OP_ERASE
		(BlendPixel(), mode 0 to 2), or false when the drawing is another
		kind or leaves every pixel as it is (the low colour of a solid
		pattern in B_OP_OVER).
	*/
	bool SolidOver(I4& source, bool& none) const
	{
		none = false;
		if (fB.special != 0 || fB.useColors != 0 || fB.solid == 0)
			return false;
		bool hi = fB.solidLow == 0;
		if (fB.mode == 0)
			source = fB.solidLow != 0 ? fL : fH;
		else if (fB.mode == 1 || fB.mode == 2) {
			none = !hi;
			source = fB.mode == 1 ? fH : fL;
		} else
			return false;
		return true;
	}

	bool Linear() const { return fB.linear != 0; }
	bool Glass() const { return fB.glass != 0; }

	inline I4 OverPixel(const I4& d, const I4& s, int32 cov) const
	{
		return Over(d, s.r, s.g, s.b, cov);
	}

private:
	static inline int32 Channel(const I4& c, int32 k)
	{
		return k == 0 ? c.r : k == 1 ? c.g : c.b;
	}

	// one channel of AlphaRGB()
	inline int32 AlphaChannel(int32 d, int32 s, int32 a) const
	{
		if (fB.linear != 0) {
			const float* t = sLinear.table;
			return to_srgb(t[d & 255] + (t[s & 255] - t[d & 255])
				* ((float)a / 255.0f));
		}
		return ((s - d) * a + d * 256) / 256;
	}

	// one channel of Alpha16(), with the alpha that call gives
	inline int32 Alpha16Channel(const I4& d, int32 k, int32 s, int32 a16,
		int32 compositeKind, int32& alpha) const
	{
		int32 dk = Channel(d, k);
		if (a16 == 0) {
			alpha = d.a;
			return dk;
		}
		if (a16 == 65025) {
			alpha = 255;
			return s;
		}
		if (compositeKind != 0) {
			// Composite()
			int32 a = a16 / 255;
			if (a == 0) {
				alpha = d.a;
				return dk;
			}
			if (d.a == 255) {
				alpha = 255;
				return AlphaChannel(dk, s, a);
			}
			if (d.a == 0) {
				alpha = a;
				return s;
			}
			int32 rest = 255 - a;
			int32 temp = 65025 - rest * (255 - d.a);
			alpha = temp / 255;
			return (dk * (d.a * rest) + s * (255 * a)) / temp;
		}
		alpha = 255;
		if (fB.linear != 0) {
			const float* t = sLinear.table;
			return to_srgb(t[dk & 255] + (t[s & 255] - t[dk & 255])
				* ((float)a16 / 65025.0f));
		}
		return ((s - dk) * a16 + dk * 65536) / 65536;
	}

	/*!	Channel k of BlendPixel(d, cov) for what LcdSupported() accepts,
		with the alpha of that call.
	*/
	int32 SolidChannel(const I4& d, int32 k, int32 cov, int32& alpha) const
	{
		const I4& H = fH;
		const I4& L = fL;
		bool hi = fB.solidLow == 0;
		const I4& rend = fB.solidLow != 0 ? L : H;
		int32 dk = Channel(d, k);
		switch (fB.mode) {
			case 0:
			case 1:
			case 2:
			{
				if (fB.mode != 0 && !hi) {
					alpha = d.a;
					return dk;
				}
				// Over()
				const I4& s = fB.mode == 0 ? rend : fB.mode == 1 ? H : L;
				alpha = 255;
				if (cov == 255)
					return Channel(s, k);
				if (fB.glass != 0 && d.a != 255) {
					I4 r = Composite(d, s.r, s.g, s.b, cov);
					alpha = r.a;
					return Channel(r, k);
				}
				return AlphaChannel(dk, Channel(s, k), cov);
			}
			default:
				break;
		}
		// mode 10, alphaKind 0 to 3, solid: c3 is rend
		int32 sk = Channel(rend, k);
		if (fB.alphaKind == 0 || fB.alphaKind == 1) {
			int32 a16 = H.a * cov;
			if (fB.alphaKind == 0 && cov == 255 && a16 != 65025 && a16 != 0) {
				int32 a = a16 / 256;
				alpha = d.a;
				return (dk * (255 - a)) / 256 + (sk * a) / 256;
			}
			int32 v = Alpha16Channel(d, k, sk, a16, fB.alphaKind, alpha);
			if (fB.alphaKind == 0 && d.a == 0 && H.a < 255)
				alpha = 0;
			return v;
		}
		int32 ca = rend.a;
		int32 a16 = ca * cov;
		if (fB.alphaKind == 2 && cov == 255 && a16 != 65025 && a16 != 0) {
			int32 a = a16 / 256;
			alpha = d.a;
			return (dk * (255 - a)) / 256 + (sk * a) / 256;
		}
		int32 v = Alpha16Channel(d, k, sk, a16, fB.alphaKind == 3 ? 1 : 0,
			alpha);
		if (fB.alphaKind == 2 && d.a == 0 && ca < 255)
			alpha = 0;
		return v;
	}

	inline void BlendRGB(const I4& d, int32 sr, int32 sg, int32 sb, int32 a,
		I4& r) const
	{
		r.r = ((sr - d.r) * a + d.r * 256) / 256;
		r.g = ((sg - d.g) * a + d.g * 256) / 256;
		r.b = ((sb - d.b) * a + d.b * 256) / 256;
	}

	inline void LinearRGB(const I4& d, int32 sr, int32 sg, int32 sb,
		float a, I4& r) const
	{
		const float* t = sLinear.table;
		r.r = to_srgb(t[d.r & 255] + (t[sr & 255] - t[d.r & 255]) * a);
		r.g = to_srgb(t[d.g & 255] + (t[sg & 255] - t[d.g & 255]) * a);
		r.b = to_srgb(t[d.b & 255] + (t[sb & 255] - t[d.b & 255]) * a);
	}

	inline void AlphaRGB(const I4& d, int32 sr, int32 sg, int32 sb, int32 a,
		I4& r) const
	{
		if (fB.linear != 0)
			LinearRGB(d, sr, sg, sb, (float)a / 255.0f, r);
		else
			BlendRGB(d, sr, sg, sb, a, r);
	}

	inline I4 Over(const I4& d, int32 sr, int32 sg, int32 sb, int32 cov) const
	{
		if (cov == 255)
			return I4{ sr, sg, sb, 255 };
		// see over() in SkiaShaders.h
		if (fB.glass != 0 && d.a != 255)
			return Composite(d, sr, sg, sb, cov);
		I4 r;
		AlphaRGB(d, sr, sg, sb, cov, r);
		r.a = 255;
		return r;
	}

	I4 Composite(const I4& d, int32 sr, int32 sg, int32 sb, int32 a) const
	{
		// 9 Dec 2026: nothing is drawn; see composite() in SkiaShaders.h
		// (the dark specks in glass text, w38)
		if (a == 0)
			return d;
		if (d.a == 255) {
			I4 r;
			AlphaRGB(d, sr, sg, sb, a, r);
			r.a = 255;
			return r;
		}
		if (d.a == 0)
			return I4{ sr, sg, sb, a };
		int32 rest = 255 - a;
		int32 temp = 65025 - rest * (255 - d.a);
		int32 dstA = d.a * rest;
		int32 srcA = 255 * a;
		return I4{ (d.r * dstA + sr * srcA) / temp,
			(d.g * dstA + sg * srcA) / temp, (d.b * dstA + sb * srcA) / temp,
			temp / 255 };
	}

	I4 Alpha16(const I4& d, int32 sr, int32 sg, int32 sb, int32 a16,
		int32 compositeKind) const
	{
		if (a16 == 0)
			return d;
		if (a16 == 65025)
			return I4{ sr, sg, sb, 255 };
		if (compositeKind != 0)
			return Composite(d, sr, sg, sb, a16 / 255);
		I4 r;
		if (fB.linear != 0)
			LinearRGB(d, sr, sg, sb, (float)a16 / 65025.0f, r);
		else {
			r.r = ((sr - d.r) * a16 + d.r * 65536) / 65536;
			r.g = ((sg - d.g) * a16 + d.g * 65536) / 65536;
			r.b = ((sb - d.b) * a16 + d.b * 65536) / 65536;
		}
		r.a = 255;
		return r;
	}

	static inline I4 ScaleBy(const I4& s, int32 cov)
	{
		return I4{ (s.r * cov + 255) / 256, (s.g * cov + 255) / 256,
			(s.b * cov + 255) / 256, (s.a * cov + 255) / 256 };
	}

	I4 CompOp(int32 op, const I4& d, I4 s, int32 cov) const;

	static inline int32 Brightness(int32 r, int32 g, int32 b)
	{
		return (308 * r + 600 * g + 116 * b) / 1024;
	}

	inline bool IsHigh(int32 x, int32 y) const
	{
		if (fB.solid != 0)
			return fB.solidLow == 0;
		// floor(f - 8 floor(f / 8)) for whole pixels
		int32 py = (y - fB.patOffsetY) & 7;
		int32 px = (x - fB.patOffsetX) & 7;
		return ((fB.pattern[py] >> (7 - px)) & 1) != 0;
	}

	I4 SelectSwap(const I4& d, const I4& h, const I4& l, int32 cov) const
	{
		if (d.r == h.r && d.g == h.g && d.b == h.b)
			return Over(d, l.r, l.g, l.b, cov);
		if (d.r == l.r && d.g == l.g && d.b == l.b)
			return Over(d, h.r, h.g, h.b, cov);
		return d;
	}

	const r5_raster_blend&	fB;
	I4						fH;
	I4						fL;
};


I4
Blender::CompOp(int32 op, const I4& d, I4 s, int32 cov) const
{
	if (op == 0 || op == 1) {
		// source in, source out
		int32 da = op == 0 ? d.a : 255 - d.a;
		I4 v{ (s.r * da + 255) / 256, (s.g * da + 255) / 256,
			(s.b * da + 255) / 256, (s.a * da + 255) / 256 };
		if (cov < 255) {
			int32 k = 255 - cov;
			return I4{ (d.r * k + 255) / 256 + (v.r * cov + 255) / 256,
				(d.g * k + 255) / 256 + (v.g * cov + 255) / 256,
				(d.b * k + 255) / 256 + (v.b * cov + 255) / 256,
				(d.a * k + 255) / 256 + (v.a * cov + 255) / 256 };
		}
		return v;
	}
	if (op == 2) {
		// source atop
		if (cov < 255)
			s = ScaleBy(s, cov);
		int32 sa = 255 - s.a;
		return I4{ (s.r * d.a + d.r * sa + 255) / 256,
			(s.g * d.a + d.g * sa + 255) / 256,
			(s.b * d.a + d.b * sa + 255) / 256, d.a };
	}
	if (op == 3) {
		// destination over
		if (cov < 255)
			s = ScaleBy(s, cov);
		int32 d1a = 255 - d.a;
		return I4{ d.r + (s.r * d1a + 255) / 256, d.g + (s.g * d1a + 255) / 256,
			d.b + (s.b * d1a + 255) / 256,
			s.a + d.a - (s.a * d.a + 255) / 256 };
	}
	if (op == 4) {
		// destination in
		int32 sa = s.a;
		if (cov < 255)
			sa = 255 - (cov * (255 - sa) + 255) / 256;
		return I4{ (d.r * sa + 255) / 256, (d.g * sa + 255) / 256,
			(d.b * sa + 255) / 256, (d.a * sa + 255) / 256 };
	}
	if (op == 5) {
		// destination out
		int32 sa = s.a;
		if (cov < 255)
			sa = (sa * cov + 255) / 256;
		sa = 255 - sa;
		return I4{ (d.r * sa + 8) / 256, (d.g * sa + 8) / 256,
			(d.b * sa + 8) / 256, (d.a * sa + 8) / 256 };
	}
	if (op == 6) {
		// destination atop
		int32 da = 255 - d.a;
		if (cov < 255) {
			int32 vr = (d.r * s.a + s.r * da + 255) / 256;
			int32 vg = (d.g * s.a + s.g * da + 255) / 256;
			int32 vb = (d.b * s.a + s.b * da + 255) / 256;
			int32 alpha = 255 - cov;
			return I4{ (d.r * alpha + 255) / 256 + (vr * cov + 255) / 256,
				(d.g * alpha + 255) / 256 + (vg * cov + 255) / 256,
				(d.b * alpha + 255) / 256 + (vb * cov + 255) / 256,
				(d.a * alpha + 255) / 256 + (s.a * cov + 255) / 256 };
		}
		return I4{ (d.r * s.a + s.r * da + 255) / 256,
			(d.g * s.a + s.g * da + 255) / 256,
			(d.b * s.a + s.b * da + 255) / 256, s.a };
	}
	if (op == 8) {
		// clear
		if (cov < 255) {
			int32 k = 255 - cov;
			return I4{ (d.r * k + 255) / 256, (d.g * k + 255) / 256,
				(d.b * k + 255) / 256, (d.a * k + 255) / 256 };
		}
		return I4{ 0, 0, 0, 0 };
	}
	if (cov < 255)
		s = ScaleBy(s, cov);
	if (s.a == 0)
		return d;
	if (op == 7) {
		// xor
		int32 s1a = 255 - s.a;
		int32 d1a = 255 - d.a;
		return I4{ (d.r * s1a + s.r * d1a + 255) / 256,
			(d.g * s1a + s.g * d1a + 255) / 256,
			(d.b * s1a + s.b * d1a + 255) / 256,
			s.a + d.a - (s.a * d.a + 127) / 128 };
	}
	int32 alpha = s.a + d.a - (s.a * d.a + 255) / 256;
	if (op == 9) {
		// difference
		int32 mr = imin(s.r * d.a, d.r * s.a);
		int32 mg = imin(s.g * d.a, d.g * s.a);
		int32 mb = imin(s.b * d.a, d.b * s.a);
		return I4{ s.r + d.r - (2 * mr + 255) / 256,
			s.g + d.g - (2 * mg + 255) / 256,
			s.b + d.b - (2 * mb + 255) / 256, alpha };
	}
	// lighten (10) and darken (11)
	int32 d1a = 255 - d.a;
	int32 s1a = 255 - s.a;
	int32 sdr = s.r * d.a, sdg = s.g * d.a, sdb = s.b * d.a;
	int32 dsr = d.r * s.a, dsg = d.g * s.a, dsb = d.b * s.a;
	int32 mr = op == 10 ? imax(sdr, dsr) : imin(sdr, dsr);
	int32 mg = op == 10 ? imax(sdg, dsg) : imin(sdg, dsg);
	int32 mb = op == 10 ? imax(sdb, dsb) : imin(sdb, dsb);
	return I4{ (mr + s.r * d1a + d.r * s1a + 255) / 256,
		(mg + s.g * d1a + d.g * s1a + 255) / 256,
		(mb + s.b * d1a + d.b * s1a + 255) / 256, alpha };
}


I4
Blender::BlendPixel(const I4& d, int32 cov, int32 x, int32 y,
	const uint8* src) const
{
	const I4& H = fH;
	const I4& L = fL;
	I4 r = d;

	if (fB.special != 0) {
		I4 c = load(src);
		switch (fB.special) {
			case 1:
				r = I4{ 255 - d.r, 255 - d.g, 255 - d.b, d.a };
				break;
			case 2:
				r = c;
				break;
			case 3:
				if (memcmp(src, &fB.magic, 4) != 0)
					r = c;
				break;
			case 4:
				if (c.a != 0)
					r = c;
				break;
			case 5:
				if (c.a == 255)
					r = c;
				else {
					AlphaRGB(d, c.r, c.g, c.b, c.a, r);
					r.a = d.a;
				}
				break;
			case 6:
				// bilinearDirectHit() is only true with sampling 3,
				// which stays with the shader
				r = I4{ c.r, c.g, c.b, d.a };
				break;
			case 7:
				if (c.a == 255)
					r = I4{ c.r, c.g, c.b, d.a };
				else {
					AlphaRGB(d, c.r, c.g, c.b, c.a, r);
					r.a = d.a;
				}
				break;
			case 8:
			{
				int32 a = fB.blendAlpha;
				r = I4{ (d.r * (255 - a)) / 256 + (H.r * a) / 256,
					(d.g * (255 - a)) / 256 + (H.g * a) / 256,
					(d.b * (255 - a)) / 256 + (H.b * a) / 256, d.a };
				break;
			}
		}
		return r;
	}

	bool hi = IsHigh(x, y);
	if (fB.useColors == 0) {
		const I4& col = hi ? H : L;
		const I4& rend = fB.solidLow != 0 ? L : H;
		switch (fB.mode) {
			case 0:
				if (fB.solid != 0)
					r = Over(d, rend.r, rend.g, rend.b, cov);
				else if (cov == 255)
					r = I4{ col.r, col.g, col.b, 255 };
				else {
					AlphaRGB(L, col.r, col.g, col.b, cov, r);
					r.a = 255;
				}
				break;
			case 1:
				if (hi)
					r = Over(d, H.r, H.g, H.b, cov);
				break;
			case 2:
				if (hi)
					r = Over(d, L.r, L.g, L.b, cov);
				break;
			case 3:
				if (hi)
					r = Over(d, 255 - d.r, 255 - d.g, 255 - d.b, cov);
				break;
			case 4:
				r = Over(d, imin(255, d.r + col.r), imin(255, d.g + col.g),
					imin(255, d.b + col.b), cov);
				break;
			case 5:
				r = Over(d, imax(0, d.r - col.r), imax(0, d.g - col.g),
					imax(0, d.b - col.b), cov);
				break;
			case 6:
				r = Over(d, (d.r + col.r) / 2, (d.g + col.g) / 2,
					(d.b + col.b) / 2, cov);
				break;
			case 7:
				if (Brightness(col.r, col.g, col.b)
						< Brightness(d.r, d.g, d.b))
					r = Over(d, col.r, col.g, col.b, cov);
				break;
			case 8:
				if (Brightness(col.r, col.g, col.b)
						> Brightness(d.r, d.g, d.b))
					r = Over(d, col.r, col.g, col.b, cov);
				break;
			case 9:
				if (hi)
					r = SelectSwap(d, H, L, cov);
				break;
			case 10:
				if (fB.alphaKind >= 4) {
					// AggCompOpAdapter: the pattern's colour at this pixel
					r = CompOp(fB.alphaKind - 4, d, col, cov);
					break;
				}
				{
					const I4& c3 = fB.solid != 0 ? rend : col;
					int32 ca = c3.a;
					if (fB.alphaKind == 0 || fB.alphaKind == 1) {
						int32 a16 = H.a * cov;
						if (fB.solid != 0 && fB.alphaKind == 0 && cov == 255
							&& a16 != 65025 && a16 != 0) {
							int32 a = a16 / 256;
							r = I4{ (d.r * (255 - a)) / 256 + (c3.r * a) / 256,
								(d.g * (255 - a)) / 256 + (c3.g * a) / 256,
								(d.b * (255 - a)) / 256 + (c3.b * a) / 256,
								d.a };
						} else {
							r = Alpha16(d, c3.r, c3.g, c3.b, a16,
								fB.alphaKind);
							if (fB.solid != 0 && fB.alphaKind == 0 && d.a == 0
								&& H.a < 255)
								r.a = 0;
						}
					} else {
						int32 a16 = ca * cov;
						if (fB.solid != 0 && fB.alphaKind == 2 && cov == 255
							&& a16 != 65025 && a16 != 0) {
							int32 a = a16 / 256;
							r = I4{ (d.r * (255 - a)) / 256 + (c3.r * a) / 256,
								(d.g * (255 - a)) / 256 + (c3.g * a) / 256,
								(d.b * (255 - a)) / 256 + (c3.b * a) / 256,
								d.a };
						} else {
							r = Alpha16(d, c3.r, c3.g, c3.b, a16,
								fB.alphaKind == 3 ? 1 : 0);
							if (fB.solid != 0 && fB.alphaKind == 2 && d.a == 0
								&& ca < 255)
								r.a = 0;
						}
					}
				}
				break;
		}
		return r;
	}

	// a colour per pixel: blend_color_hspan_*()
	I4 c = load(src);
	if (fB.mode == 0) {
		if (fB.solid != 0)
			r = Over(d, c.r, c.g, c.b, cov);
		else if (cov == 255)
			r = c;
		else {
			AlphaRGB(L, c.r, c.g, c.b, cov, r);
			r.a = 255;
		}
	} else if (fB.mode == 10 && fB.alphaKind >= 4) {
		r = CompOp(fB.alphaKind - 4, d, c, cov);
	} else if (fB.mode == 10) {
		if (fB.alphaKind == 0 || fB.alphaKind == 1)
			r = Alpha16(d, c.r, c.g, c.b, (H.a * c.a * cov) / 255,
				fB.alphaKind);
		else
			r = Alpha16(d, c.r, c.g, c.b, c.a * cov,
				fB.alphaKind == 3 ? 1 : 0);
	} else if (c.a > 0) {
		switch (fB.mode) {
			case 1:
				r = Over(d, c.r, c.g, c.b, cov);
				break;
			case 2:
				r = Over(d, L.r, L.g, L.b, cov);
				break;
			case 3:
				r = Over(d, 255 - d.r, 255 - d.g, 255 - d.b, cov);
				break;
			case 4:
				r = Over(d, imin(255, d.r + c.r), imin(255, d.g + c.g),
					imin(255, d.b + c.b), cov);
				break;
			case 5:
				r = Over(d, imax(0, d.r - c.r), imax(0, d.g - c.g),
					imax(0, d.b - c.b), cov);
				break;
			case 6:
				r = Over(d, (d.r + c.r) / 2, (d.g + c.g) / 2,
					(d.b + c.b) / 2, cov);
				break;
			case 7:
				if (Brightness(c.r, c.g, c.b) < Brightness(d.r, d.g, d.b))
					r = Over(d, c.r, c.g, c.b, cov);
				break;
			case 8:
				if (Brightness(c.r, c.g, c.b) > Brightness(d.r, d.g, d.b))
					r = Over(d, c.r, c.g, c.b, cov);
				break;
			case 9:
				r = SelectSwap(d, H, L, cov);
				break;
		}
	}
	return r;
}


static inline const uint8*
plane_pixel(const r5_raster_plane& plane, int32 x, int32 y)
{
	return plane.bits + (int64)(y - plane.top) * plane.bytesPerRow
		+ (int64)(x - plane.left) * 4;
}


// kSpecialCopy32 etc. read only the source; the coverage image is decal
static inline bool
in_plane(const r5_raster_plane& plane, int32 x, int32 y)
{
	return x >= plane.left && y >= plane.top
		&& x < plane.left + plane.width && y < plane.top + plane.height;
}


#if defined(__x86_64__)
static const bool sOverAvx = (r5_x86_cpu_flags() & R5_CPU_AVX2) != 0;


/*!	14 Dec 2026 (performance audit, P6): Over() with the 8-bit blend for 8
	pixels at a time: no coverage leaves the pixel, full coverage writes
	the source with alpha 255, the rest ((s - d) * cov + d * 256) / 256
	per channel with alpha 255. That sum is never negative (cov <= 255),
	so the shift is the division. With glass it stops before the first 8 that
	have a pixel with another alpha than 255. Returns how many pixels it did;
	the caller does the rest one by one.
*/
static int32 __attribute__((target("avx2")))
over_span_avx(uint8* row, const uint8* coverRow, int32 count, const I4& s,
	bool glass)
{
	const __m256i byteMask = _mm256_set1_epi32(0xff);
	const __m256i sr = _mm256_set1_epi32(s.r);
	const __m256i sg = _mm256_set1_epi32(s.g);
	const __m256i sb = _mm256_set1_epi32(s.b);
	const __m256i full = _mm256_set1_epi32(255);
	const __m256i zero = _mm256_setzero_si256();
	const __m256i alpha = _mm256_set1_epi32((int32)0xff000000u);
	const __m256i word = _mm256_set1_epi32((int32)((uint32)clamp8(s.b)
		| ((uint32)clamp8(s.g) << 8) | ((uint32)clamp8(s.r) << 16)
		| 0xff000000u));
	int32 i = 0;
	for (; i + 8 <= count; i += 8) {
		__m256i cover = _mm256_loadu_si256((const __m256i*)(coverRow + i * 4));
		__m256i cov = _mm256_srli_epi32(cover, 24);
		__m256i none = _mm256_cmpeq_epi32(cov, zero);
		if (_mm256_movemask_epi8(none) == -1)
			continue;
		__m256i dst = _mm256_loadu_si256((const __m256i*)(row + i * 4));
		if (glass && _mm256_movemask_epi8(_mm256_cmpeq_epi32(
				_mm256_and_si256(dst, alpha), alpha)) != -1)
			break;
		__m256i db = _mm256_and_si256(dst, byteMask);
		__m256i dg = _mm256_and_si256(_mm256_srli_epi32(dst, 8), byteMask);
		__m256i dr = _mm256_and_si256(_mm256_srli_epi32(dst, 16), byteMask);
		__m256i rb = _mm256_srli_epi32(_mm256_add_epi32(
			_mm256_mullo_epi32(_mm256_sub_epi32(sb, db), cov),
			_mm256_slli_epi32(db, 8)), 8);
		__m256i rg = _mm256_srli_epi32(_mm256_add_epi32(
			_mm256_mullo_epi32(_mm256_sub_epi32(sg, dg), cov),
			_mm256_slli_epi32(dg, 8)), 8);
		__m256i rr = _mm256_srli_epi32(_mm256_add_epi32(
			_mm256_mullo_epi32(_mm256_sub_epi32(sr, dr), cov),
			_mm256_slli_epi32(dr, 8)), 8);
		__m256i result = _mm256_or_si256(_mm256_or_si256(rb,
			_mm256_slli_epi32(rg, 8)), _mm256_or_si256(
			_mm256_slli_epi32(rr, 16), alpha));
		result = _mm256_blendv_epi8(result, word,
			_mm256_cmpeq_epi32(cov, full));
		result = _mm256_blendv_epi8(result, dst, none);
		_mm256_storeu_si256((__m256i*)(row + i * 4), result);
	}
	return i;
}


#endif


}	// namespace


/*!	14 Dec 2026 (performance audit, P22): a linear gradient (type 0) no
	longer works out the y it does not use (two ffloor() and a transform
	row per pixel), and the products with cy are taken once per span. The
	test of the type does not change inside the loop (-O3 unswitches it).
	Every value is computed with the same expression in the same order as
	before, so the colours stay the same.
*/
void
r5_raster_gradient_span(const r5_raster_gradient& g, int32 x, int32 y,
	int32 count, uint32* colors)
{
	const float cy = (float)y + 0.5f;
	const float dd = g.d2 * 16.0f;
	const float r = ffloor(g.d2 * 16.0f + 0.5f);
	// row0[1] * cy and row1[1] * cy: the same products every pixel took
	const float x1 = g.row0[1] * cy;
	const float y1 = g.row1[1] * cy;
	for (int32 i = 0; i < count; i++) {
		float cx = (float)(x + i) + 0.5f;
		float fx = g.row0[0] * cx + x1 + g.row0[2];
		// span_interpolator_linear: iround(v * 256), then >> 4
		float xs = ffloor(ffloor(fx * 256.0f + 0.5f) / 16.0f);
		float d;
		if (g.type == 0)
			d = xs;
		else {
			float fy = g.row1[0] * cx + y1 + g.row1[2];
			float ys = ffloor(ffloor(fy * 256.0f + 0.5f) / 16.0f);
			switch (g.type) {
				case 1:
					d = ffloor(sqrtf(xs * xs + ys * ys));
					break;
				case 2:
					d = fmaxf(fabsf(xs), fabsf(ys));
					break;
				case 4:
				{
					float dx = xs - g.focus[0];
					float dy = ys - g.focus[1];
					float cross = dx * g.focus[1] - dy * g.focus[0];
					float d3 = r * r * (dx * dx + dy * dy) - cross * cross;
					d = ffloor((dx * g.focus[0] + dy * g.focus[1]
						+ sqrtf(fabsf(d3))) * g.focus[2] + 0.5f);
					break;
				}
				default:
					d = ffloor(fabsf(atan2f(ys, xs)) * dd
						/ 3.14159265358979f);
					break;
			}
		}
		float index = ffloor((d * 256.0f) / dd);
		if (d * 256.0f < 0.0f)
			index = -ffloor((-d * 256.0f) / dd);
		// clamp(); a NaN takes the first entry
		int32 entry = index >= 0.0f ? (index <= 255.0f ? (int32)index : 255)
			: 0;
		colors[i] = g.ramp[entry];
	}
}


void
r5_raster_blend_rect(const r5_raster_blend& b, const r5_raster_plane& dst,
	int32 left, int32 top, int32 right, int32 bottom)
{
	if (right < left || bottom < top)
		return;
	Blender blender(b);
	int32 width = right - left + 1;
	uint32 gradientRow[256];
	static const uint8 kZero[4] = { 0, 0, 0, 0 };
	bool needSource = b.special != 0 || b.useColors != 0;

	// B_OP_COPY of a colour per pixel at full coverage (a gradient or a
	// bitmap filling a rectangle): blendPixel() gives the colour with
	// alpha 255, whatever the destination
	bool copyColors = b.special == 0 && b.useColors != 0 && b.mode == 0
		&& b.solid != 0 && b.hasCover == 0 && b.hasMask == 0;

	// 14 Dec 2026 (performance audit, P6): a solid colour drawn with
	// Over() (B_OP_COPY, B_OP_OVER, B_OP_ERASE) through its coverage, the
	// shapes and grey text of most windows, in its own loop: the same
	// arithmetic as BlendPixel(), without its tests per pixel, and 8 pixels
	// at a time with AVX2 when the blend is the 8-bit one
	I4 overSource;
	bool overNone = false;
	bool solidOver = b.hasMask == 0 && b.hasCover != 2
		&& (b.hasCover == 0 || b.readsDestination)
		&& blender.SolidOver(overSource, overNone);
	if (solidOver && overNone) {
		// BlendPixel() gives the destination as it read it
		if (b.readsDestination)
			return;
		solidOver = false;
	}
	bool lcd = b.hasCover == 2 && blender.LcdSupported();

	for (int32 y = top; y <= bottom; y++) {
		uint8* d = (uint8*)plane_pixel(dst, left, y);
		if (solidOver) {
			if (b.hasCover == 0) {
				// full coverage: Over() gives the source with alpha 255
				uint32 word = (uint32)clamp8(overSource.b)
					| ((uint32)clamp8(overSource.g) << 8)
					| ((uint32)clamp8(overSource.r) << 16) | 0xff000000u;
				uint32* row = (uint32*)d;
				for (int32 i = 0; i < width; i++)
					row[i] = word;
				continue;
			}
			// the coverage row; outside it nothing is covered and nothing
			// changes
			if (y < b.cover.top || y >= b.cover.top + b.cover.height)
				continue;
			int32 from = imax(left, b.cover.left);
			int32 to = imin(right, b.cover.left + b.cover.width - 1);
			if (from > to)
				continue;
			const uint8* coverRow = plane_pixel(b.cover, from, y);
			uint8* row = d + (int64)(from - left) * 4;
			int32 count = to - from + 1;
			int32 i = 0;
#if defined(__x86_64__)
			if (!blender.Linear() && sOverAvx) {
				i = over_span_avx(row, coverRow, count, overSource,
					blender.Glass());
			}
#endif
			for (; i < count; i++) {
				int32 cov = coverRow[i * 4 + 3];
				if (cov == 0)
					continue;
				store(row + i * 4,
					blender.OverPixel(load(row + i * 4), overSource, cov));
			}
			continue;
		}
		if (copyColors) {
			for (int32 x0 = 0; x0 < width; x0 += 256) {
				int32 count = imin(256, width - x0);
				const uint8* src = kZero;
				if (b.gradient != NULL) {
					r5_raster_gradient_span(*b.gradient, left + x0, y, count,
						gradientRow);
					src = (const uint8*)gradientRow;
				} else if (b.colors.bits != NULL)
					src = plane_pixel(b.colors, left + x0, y);
				int32 step = src == kZero ? 0 : 4;
				for (int32 i = 0; i < count; i++, d += 4, src += step) {
					d[0] = src[0];
					d[1] = src[1];
					d[2] = src[2];
					d[3] = 255;
				}
			}
			continue;
		}
		// the coverage row (decal: none outside the coverage image)
		const uint8* coverRow = NULL;
		if (b.hasCover == 1 && y >= b.cover.top
			&& y < b.cover.top + b.cover.height)
			coverRow = plane_pixel(b.cover, b.cover.left, y);
		if (b.hasCover == 1 && b.hasMask == 0 && coverRow == NULL)
			continue;
		for (int32 x0 = 0; x0 < width; x0 += 256) {
			int32 count = imin(256, width - x0);
			const uint8* srcRow = NULL;
			if (needSource) {
				if (b.gradient != NULL) {
					r5_raster_gradient_span(*b.gradient, left + x0, y, count,
						gradientRow);
					srcRow = (const uint8*)gradientRow;
				} else if (b.colors.bits != NULL)
					srcRow = plane_pixel(b.colors, left + x0, y);
			}
			for (int32 i = 0; i < count; i++, d += 4) {
				int32 x = left + x0 + i;
				const uint8* src = srcRow != NULL ? srcRow + i * 4 : kZero;
				if (b.hasCover == 2) {
					I4 dc = load(d);
					// Skia's subpixel text: black on white, one coverage
					// per channel
					I4 c = in_plane(b.cover, x, y)
						? load(plane_pixel(b.cover, x, y)) : I4{ 0, 0, 0, 0 };
					int32 cr = 255 - c.r, cg = 255 - c.g, cb = 255 - c.b;
					if (b.hasMask != 0) {
						I4 m = load(plane_pixel(b.mask, x, y));
						int32 ir = (255 + cr * m.r) / 256;
						int32 ig = (255 + cg * m.r) / 256;
						int32 ib = (255 + cb * m.r) / 256;
						cr = cr == 0 ? 0 : m.g > 0 ? m.r : ir;
						cg = cg == 0 ? 0 : m.g > 0 ? m.r : ig;
						cb = cb == 0 ? 0 : m.g > 0 ? m.r : ib;
					}
					if (cr == 0 && cg == 0 && cb == 0)
						continue;
					if (lcd) {
						I4 r = blender.LcdPixel(dc, cr, cg, cb);
						// as below: a glass pixel that stays at alpha 0
						if (dc.a == 0 && r.a == 0)
							continue;
						store(d, r);
						continue;
					}
					I4 rr = cr == 0 ? dc : blender.BlendPixel(dc, cr, x, y, src);
					I4 rg = cg == 0 ? dc : blender.BlendPixel(dc, cg, x, y, src);
					I4 rb = cb == 0 ? dc : blender.BlendPixel(dc, cb, x, y, src);
					// 9 Dec 2026: the alpha is green's; a glass pixel
					// (alpha 0) that stays at alpha 0 keeps its colour
					if (dc.a == 0 && rg.a == 0)
						continue;
					store(d, I4{ rr.r, rg.g, rb.b, rg.a });
					continue;
				}
				int32 cov = 255;
				if (b.hasCover != 0) {
					cov = coverRow != NULL && x >= b.cover.left
							&& x < b.cover.left + b.cover.width
						? coverRow[(x - b.cover.left) * 4 + 3] : 0;
					if (cov == 0 && b.hasMask == 0) {
						// nothing changes where nothing is covered
						continue;
					}
				}
				I4 dc = b.readsDestination ? load(d) : I4{ 0, 0, 0, 0 };
				if (b.hasMask != 0 && cov > 0) {
					I4 m = load(plane_pixel(b.mask, x, y));
					cov = m.g > 0 ? m.r : (255 + cov * m.r) / 256;
				}
				if (cov == 0) {
					// the shader returns the destination as it read it
					if (!b.readsDestination)
						store(d, dc);
					continue;
				}
				store(d, blender.BlendPixel(dc, cov, x, y, src));
			}
		}
	}
}
