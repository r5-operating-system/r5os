/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Lines of one width on a scaled screen: the real
// distro/desktop/src/servers/app/R5ThinLines.h, given the drawing calls that
// the control looks, the decorators and programs make
// (docs/design/SCALING.md, "Lines of one width").
//
//   test-r5-thin-lines                 the checks
//   test-r5-thin-lines --step 125      the checks at one scale
//   test-r5-thin-lines --draw <dir>    the same drawings as PPM files

#include "R5ThinLines.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>


static int sFailed = 0;


#define CHECK(condition, ...) \
	do { \
		if (!(condition)) { \
			if (sFailed++ < 30) { \
				printf("FAIL line %d: ", __LINE__); \
				printf(__VA_ARGS__); \
				printf("\n"); \
			} \
		} \
	} while (false)


typedef uint32 color;

static const color kNothing = 0xff00ff;
static const color kPanel = 0xeef1f5;
static const color kFace = 0xf7f8fa;
static const color kWhite = 0xffffff;
static const color kLine = 0xb4bcc8;
static const color kThin = 0xd5dae2;
static const color kInk = 0x3a404c;
static const color kYellow = 0xffcb00;
static const color kSelected = 0x2f7cf6;


// #pragma mark - a small app_server


/*!	A window's buffer, drawn into as SkiaPainter does it: the same calls of
	R5ThinLines, or without it (as before) when \a even is false.
*/
class Canvas {
public:
	Canvas(int32 width, int32 height, float scale, bool even)
		:
		fEven(even)
	{
		fMap.scale = scale;
		fWidth = fMap.EdgeX(width);
		fHeight = fMap.EdgeY(height);
		fPixels.assign(fWidth * fHeight, kNothing);
		fUnits = r5_edges(0, 0, width, height);
		fLines.SetMap(fMap);
		Begin(fUnits);
	}

	//! Window::BeginUpdate(): \a dirty is drawn again.
	void Begin(const r5_edges& dirty)
	{
		fDirty = Real(dirty);
		fView = fUnits;
		fViewClip = fUnits;
		fLines.ForgetLines();
		BRegion region;
		region.Include(fDirty.Rect());
		fLines.RemovePainted(region);
		_UpdateClip();
	}

	//! What was there before is not to be trusted.
	void Spoil(const r5_edges& units)
	{
		r5_edges area = Real(units);
		for (int32 y = area.v[1]; y < area.v[3]; y++) {
			for (int32 x = area.v[0]; x < area.v[2]; x++)
				fPixels[y * fWidth + x] = kNothing;
		}
	}

	//! What is behind the window: not a part of its buffer.
	void Behind(color c) { _Put(Real(fUnits), c); }

	void Clip(const r5_edges& units)
	{
		fViewClip = units;
		_UpdateClip();
	}

	void NoClip()
	{
		fHoles.clear();
		Clip(fView);
	}

	//! The view that is drawn now; what NoClip() goes back to.
	void View(const r5_edges& units)
	{
		fView = units;
		NoClip();
	}

	//! BView::ClipToInverseRect(), until NoClip().
	void ClipOut(const r5_edges& units)
	{
		fHoles.push_back(units);
		_UpdateClip();
	}

	//! A view's background, drawn by app_server.
	void Erase(const r5_edges& units, color c)
	{
		_Put(Real(units), c);
		_Painted(Real(units));
	}

	//! A picture of one pixel per unit, as a decorator's button was.
	void Bitmap(const r5_edges& units, const std::vector<color>& bits,
		bool smooth)
	{
		r5_edges e = Real(units);
		const int32 w = units.Size(0), h = units.Size(1);
		for (int32 y = e.v[1]; y < e.v[3]; y++) {
			for (int32 x = e.v[0]; x < e.v[2]; x++) {
				float sx = (x - e.v[0] + 0.5f) * w / e.Size(0) - 0.5f;
				float sy = (y - e.v[1] + 0.5f) * h / e.Size(1) - 0.5f;
				if (!smooth) {
					sx = floorf(sx + 0.5f);
					sy = floorf(sy + 0.5f);
				}
				int32 x0 = (int32)floorf(sx), y0 = (int32)floorf(sy);
				float fx = sx - x0, fy = sy - y0;
				float sum[4] = { 0, 0, 0, 0 };
				for (int32 i = 0; i < 4; i++) {
					int32 px = min_c(max_c(x0 + (i & 1), 0), w - 1);
					int32 py = min_c(max_c(y0 + (i >> 1), 0), h - 1);
					float part = ((i & 1) ? fx : 1 - fx)
						* ((i >> 1) ? fy : 1 - fy);
					color bit = bits[py * w + px];
					if (bit == kNothing)
						continue;
					sum[3] += part;
					for (int32 k = 0; k < 3; k++)
						sum[k] += part * ((bit >> (k * 8)) & 0xff);
				}
				if (sum[3] <= 0.001f)
					continue;
				color c = 0;
				for (int32 k = 0; k < 3; k++)
					c |= (color)(sum[k] / sum[3] + 0.5f) << (k * 8);
				float alpha = fAlpha;
				fAlpha = sum[3];
				_Put(r5_edges(x, y, x + 1, y + 1), c);
				fAlpha = alpha;
			}
		}
	}

	bool Even() const { return _Active(); }

	void Line(int32 x1, int32 y1, int32 x2, int32 y2, color c)
	{
		_Line(r5_edges(min_c(x1, x2), min_c(y1, y2), max_c(x1, x2) + 1,
			max_c(y1, y2) + 1), false, c);
	}

	struct line {
		int32	x1, y1, x2, y2;
		color	c;
	};

	void LineArray(const std::vector<line>& lines)
	{
		if (_Active()) {
			for (const line& l : lines) {
				fLines.Announce(r5_edges(min_c(l.x1, l.x2), min_c(l.y1, l.y2),
					max_c(l.x1, l.x2) + 1, max_c(l.y1, l.y2) + 1));
			}
		}
		for (const line& l : lines)
			Line(l.x1, l.y1, l.x2, l.y2, l.c);
	}

	void Fill(const r5_edges& units, color c)
	{
		if (units.IsEmpty())
			return;
		if (_Active() && R5ThinLines::IsLine(units)) {
			_Line(units, true, c);
			return;
		}
		if (!_Active()) {
			_Put(Real(units), c);
			return;
		}
		r5_thin_pixels pixels;
		fLines.Fill(units, true, c, pixels);
		_Put(pixels, c);
		for (int32 i = 0; i < pixels.count; i++)
			_Painted(pixels.rects[i]);
	}

	//! A gradient: its colour is not known to the lines.
	void Gradient(const r5_edges& units, color c)
	{
		if (!_Active()) {
			_Put(Real(units), c);
			return;
		}
		r5_thin_pixels pixels;
		fLines.Fill(units, false, 0, pixels);
		_Put(pixels.rects[0], c);
		_Painted(pixels.rects[0]);
	}

	void Frame(const r5_edges& units, color c)
	{
		r5_thin_pixels pixels;
		if (_Active() && fLines.Frame(units, true, c, &fClip,
				pixels)) {
			_Put(pixels, c);
			return;
		}
		r5_edges outer = Real(units);
		r5_edges inner = Real(Inset(units, 1));
		_Put(r5_edges(outer.v[0], outer.v[1], outer.v[2], inner.v[1]), c);
		_Put(r5_edges(outer.v[0], inner.v[3], outer.v[2], outer.v[3]), c);
		_Put(r5_edges(outer.v[0], inner.v[1], inner.v[0], inner.v[3]), c);
		_Put(r5_edges(inner.v[2], inner.v[1], outer.v[2], inner.v[3]), c);
	}

	void FillRound(const r5_edges& units, float radius, color c)
	{
		r5_thin_pixels around;
		float radii[2] = { radius * fMap.scale, radius * fMap.scale };
		r5_edges pixels = _Active()
			? fLines.Round(units, R5ThinLines::kRoundRect, radii, around)
			: Real(units);
		_Put(around, c);
		_Round(pixels, r5_edges(), radii[0], 0, c);
	}

	void StrokeRound(const r5_edges& units, float radius, color c)
	{
		r5_edges outer = Real(units);
		r5_edges inner = Real(Inset(units, 1));
		float outerRadius = radius > 0 ? (radius + 0.5f) * fMap.scale : 0;
		float innerRadius = max_c(0.0f, (radius - 0.5f) * fMap.scale);
		float outerRadii[2] = { outerRadius, outerRadius };
		float innerRadii[2] = { innerRadius, innerRadius };
		if (_Active()) {
			fLines.RoundFrame(units, &fClip, outerRadii, innerRadii, outer,
				inner);
		}
		_Round(outer, inner, outerRadii[0], innerRadii[0], c);
	}

	void Ellipse(const r5_edges& units, color c)
	{
		r5_thin_pixels around;
		r5_edges pixels = _Active()
			? fLines.Round(units, R5ThinLines::kEllipse, NULL, around)
			: Real(units);
		_Put(around, c);
		_Round(pixels, r5_edges(), pixels.Size(0) / 2.0f, 0, c);
	}

	static color Mix(color a, color b, float amount)
	{
		color mixed = 0;
		for (int32 shift = 0; shift <= 16; shift += 8) {
			float from = (a >> shift) & 0xff;
			float to = (b >> shift) & 0xff;
			mixed |= (color)(from + (to - from) * amount + 0.5f) << shift;
		}
		return mixed;
	}

	static r5_edges Inset(const r5_edges& e, int32 by)
	{
		return r5_edges(e.v[0] + by, e.v[1] + by, e.v[2] - by, e.v[3] - by);
	}

	r5_edges Real(const r5_edges& units) const
	{
		return r5_edges(fMap.EdgeX(units.v[0]), fMap.EdgeY(units.v[1]),
			fMap.EdgeX(units.v[2]), fMap.EdgeY(units.v[3]));
	}

	color At(int32 x, int32 y) const { return fPixels[y * fWidth + x]; }
	color AtUnit(int32 x, int32 y) const
	{
		return At(fMap.EdgeX(x), fMap.EdgeY(y));
	}
	int32 Width() const { return fWidth; }
	int32 Height() const { return fHeight; }
	const r5_scale_map& Map() const { return fMap; }
	bool operator==(const Canvas& other) const
	{
		return fPixels == other.fPixels;
	}

	int32 Count(color c) const
	{
		int32 count = 0;
		for (color pixel : fPixels)
			count += pixel == c;
		return count;
	}

	//! How many pixels of a colour lie side by side through a unit.
	int32 Run(int32 unitX, int32 unitY, bool across, color c) const
	{
		int32 x = fMap.EdgeX(unitX);
		int32 y = fMap.EdgeY(unitY);
		// the run may begin a little before its unit, or after it (the last
		// side of a ring in a ring)
		int32 best = 0;
		for (int32 i = -2; i <= fMap.scale + 1; i++) {
			int32 px = across ? x + i : x;
			int32 py = across ? y : y + i;
			if (px < 0 || py < 0 || px >= fWidth || py >= fHeight
				|| At(px, py) != c)
				continue;
			int32 n = 1;
			for (int32 j = 1; px + j * across < fWidth
					&& py + j * !across < fHeight
					&& At(px + j * across, py + j * !across) == c; j++)
				n++;
			for (int32 j = 1; px - j * across >= 0 && py - j * !across >= 0
					&& At(px - j * across, py - j * !across) == c; j++)
				n++;
			best = max_c(best, n);
		}
		return best;
	}

	bool Write(const std::string& path) const
	{
		FILE* file = fopen(path.c_str(), "wb");
		if (file == NULL)
			return false;
		fprintf(file, "P6 %d %d 255\n", (int)fWidth, (int)fHeight);
		for (color c : fPixels) {
			uint8_t rgb[3] = { (uint8_t)(c >> 16), (uint8_t)(c >> 8),
				(uint8_t)c };
			fwrite(rgb, 3, 1, file);
		}
		return fclose(file) == 0;
	}

private:
	bool _Active() const { return fEven && fLines.IsActive(); }

	void _UpdateClip()
	{
		r5_edges clip = Real(fViewClip);
		for (int32 i = 0; i < 2; i++) {
			clip.v[i] = max_c(clip.v[i], fDirty.v[i]);
			clip.v[i + 2] = min_c(clip.v[i + 2], fDirty.v[i + 2]);
		}
		fClipEdges = clip;
		fClip = BRegion();
		if (!clip.IsEmpty())
			fClip.Include(clip.Rect());
		uint64 id = 0;
		for (int32 i = 0; i < 4; i++)
			id = id * 65537 + (uint32)fViewClip.v[i];
		for (const r5_edges& hole : fHoles) {
			BRegion out;
			out.Include(Real(hole).Rect());
			fClip.Exclude(&out);
			for (int32 i = 0; i < 4; i++)
				id = id * 65537 + (uint32)hole.v[i] + 1;
		}
		fLines.SetClipping(1, id);
	}

	void _Painted(const r5_edges& pixels)
	{
		BRegion region;
		region.Include(pixels.Rect());
		region.IntersectWith(&fClip);
		fLines.AddPainted(region);
	}

	void _Line(const r5_edges& units, bool strip, color c)
	{
		if (!_Active() || !R5ThinLines::IsLine(units)) {
			_Put(Real(units), c);
			return;
		}
		r5_thin_pixels pixels;
		fLines.Line(units, strip, true, c, &fClip, pixels);
		_Put(pixels, c);
		if (strip)
			_Painted(pixels.rects[0]);
	}

	void _Put(const r5_thin_pixels& pixels, color c)
	{
		// as SkiaPainter::_FillSpares(), before the shape itself
		for (int32 i = 0; i < pixels.spareCount; i++)
			_Put(pixels.spares[i], pixels.colors[i]);
		for (int32 i = 0; i < pixels.count; i++)
			_Put(pixels.rects[i], c);
	}

	void _Put(const r5_edges& e, color c)
	{
		for (int32 y = max_c(e.v[1], fClipEdges.v[1]);
				y < min_c(e.v[3], fClipEdges.v[3]); y++) {
			for (int32 x = max_c(e.v[0], fClipEdges.v[0]);
					x < min_c(e.v[2], fClipEdges.v[2]); x++) {
				if (_InHole(x, y))
					continue;
				color& pixel = fPixels[y * fWidth + x];
				pixel = fAlpha == 1 ? c : Mix(pixel, c, fAlpha);
			}
		}
	}

	bool _InHole(int32 x, int32 y) const
	{
		for (const r5_edges& hole : fHoles) {
			r5_edges e = Real(hole);
			if (x >= e.v[0] && x < e.v[2] && y >= e.v[1] && y < e.v[3])
				return true;
		}
		return false;
	}

	static bool _Inside(const r5_edges& e, float r, float x, float y)
	{
		if (e.IsEmpty() || x < e.v[0] || y < e.v[1] || x > e.v[2]
			|| y > e.v[3])
			return false;
		float rx = min_c(r, e.Size(0) / 2.0f);
		float ry = min_c(r, e.Size(1) / 2.0f);
		if (rx <= 0 || ry <= 0)
			return true;
		float dx = max_c(max_c(e.v[0] + rx - x, x - (e.v[2] - rx)), 0.0f) / rx;
		float dy = max_c(max_c(e.v[1] + ry - y, y - (e.v[3] - ry)), 0.0f) / ry;
		return dx * dx + dy * dy <= 1;
	}

	static bool _AtCorner(const r5_edges& e, float r, int32 x, int32 y)
	{
		return r > 0 && (x < e.v[0] + r || x + 1 > e.v[2] - r)
			&& (y < e.v[1] + r || y + 1 > e.v[3] - r);
	}

	void _Round(const r5_edges& outer, const r5_edges& inner, float r,
		float innerR, color c)
	{
		for (int32 y = max_c(outer.v[1], fClipEdges.v[1]);
				y < min_c(outer.v[3], fClipEdges.v[3]); y++) {
			for (int32 x = max_c(outer.v[0], fClipEdges.v[0]);
					x < min_c(outer.v[2], fClipEdges.v[2]); x++) {
				if (_InHole(x, y))
					continue;
				int32 hits = 0;
				// only the pixels at a corner are worth more than one look
				bool plain = !_AtCorner(outer, r, x, y)
					&& !_AtCorner(inner, innerR, x, y);
				for (int32 i = 0; i < (plain ? 1 : 64); i++) {
					float sx = x + (plain ? 0.5f : (i % 8 + 0.5f) / 8);
					float sy = y + (plain ? 0.5f : (i / 8 + 0.5f) / 8);
					hits += _Inside(outer, r, sx, sy)
						&& !_Inside(inner, innerR, sx, sy);
				}
				if (plain)
					hits *= 64;
				if (hits == 0)
					continue;
				color& pixel = fPixels[y * fWidth + x];
				color mixed = 0;
				for (int32 shift = 0; shift <= 16; shift += 8) {
					int32 from = (pixel >> shift) & 0xff;
					int32 to = (c >> shift) & 0xff;
					mixed |= (color)((from * (64 - hits) + to * hits + 32)
						/ 64) << shift;
				}
				pixel = mixed;
			}
		}
	}

	bool				fEven;
	r5_scale_map		fMap;
	R5ThinLines			fLines;
	int32				fWidth;
	int32				fHeight;
	r5_edges			fUnits;
	r5_edges			fDirty;
	r5_edges			fView;
	r5_edges			fViewClip;
	r5_edges			fClipEdges;
	std::vector<r5_edges> fHoles;
	BRegion				fClip;
	std::vector<color>	fPixels;
	float				fAlpha = 1;
};


typedef r5_edges box;


static box
at(int32 x, int32 y, int32 width, int32 height)
{
	return box(x, y, x + width, y + height);
}


// #pragma mark - the drawing calls of R5's looks (R5ModernControlLook.cpp)


enum theme {
	kR5,
	kModern,
	kClassic
};


//! _DrawFace(): \a radius 0 is the look of R5.
static void
draw_face(Canvas& c, const box& r, float radius, color fill, color line)
{
	if (radius <= 0) {
		c.Frame(r, line);
		c.Fill(Canvas::Inset(r, 1), fill);
	} else {
		c.FillRound(r, radius, line);
		c.FillRound(Canvas::Inset(r, 1), radius - 1, fill);
	}
}


//! HaikuControlLook::_DrawFrame()
static box
haiku_frame(Canvas& c, box r, color left, color top, color right,
	color bottom)
{
	int32 x1 = r.v[0], y1 = r.v[1], x2 = r.v[2] - 1, y2 = r.v[3] - 1;
	c.LineArray({ { x1, y2, x1, y1, left }, { x1 + 1, y1, x2, y1, top },
		{ x2, y1 + 1, x2, y2, right }, { x1 + 1, y2, x2 - 1, y2, bottom } });
	return Canvas::Inset(r, 1);
}


static void
draw_button(Canvas& c, theme look, const box& r)
{
	if (look == kClassic) {
		c.Clip(r);
		box in = haiku_frame(c, r, 0xe2e5e9, 0xe2e5e9, 0xfafbfc, 0xfafbfc);
		in = haiku_frame(c, in, 0x9aa0a8, 0x9aa0a8, 0x868c94, 0x868c94);
		in = haiku_frame(c, in, 0xfefefe, 0xfefefe, 0xd4d8dd, 0xd4d8dd);
		c.NoClip();
		c.Gradient(in, 0xeceff2);
		return;
	}
	c.Fill(r, kPanel);
	box face = Canvas::Inset(r, 1);
	c.Clip(face);
	draw_face(c, face, look == kModern ? 6 : 0, kFace, kLine);
	c.NoClip();
	box inside = Canvas::Inset(r, 2);
	c.Clip(inside);
	c.FillRound(inside, look == kModern ? 5 : 0, kFace);
	c.NoClip();
}


static void
draw_field(Canvas& c, theme look, const box& r, bool menu)
{
	if (look == kClassic) {
		box in = haiku_frame(c, r, 0xd8dbdf, 0xd8dbdf, 0xfafbfc, 0xfafbfc);
		in = haiku_frame(c, in, 0x9aa0a8, 0x9aa0a8, 0x9ea4ac, 0x9ea4ac);
		if (menu)
			in = haiku_frame(c, in, 0xfefefe, 0xfefefe, 0xd4d8dd, 0xd4d8dd);
		c.Fill(in, menu ? 0xeceff2 : kWhite);
	} else {
		// only where the field's own colour is not the one around it
		if (menu)
			c.Frame(r, kPanel);
		draw_face(c, Canvas::Inset(r, 1), look == kModern ? 6 : 0, kWhite,
			kLine);
	}
	if (menu) {
		int32 x = r.v[2] - 13, y = (r.v[1] + r.v[3]) / 2 - 1;
		for (int32 i = 0; i < 3; i++) {
			c.Fill(at(x + i, y + i, 1, 1), kInk);
			c.Fill(at(x + 5 - i, y + i, 1, 1), kInk);
		}
	}
}


static void
draw_box(Canvas& c, theme look, const box& r)
{
	if (look == kClassic) {
		box in = haiku_frame(c, r, 0xe6e9ed, 0xe6e9ed, 0xfcfcfd, 0xfcfcfd);
		in = haiku_frame(c, in, 0xb4b9c0, 0xb4b9c0, 0xb4b9c0, 0xb4b9c0);
		haiku_frame(c, in, 0xfcfcfd, 0xfcfcfd, 0xe6e9ed, 0xe6e9ed);
		return;
	}
	c.Clip(r);
	c.StrokeRound(box(r.v[0], r.v[1], r.v[2] - 1, r.v[3] - 1),
		look == kModern ? 8 : 0, kThin);
	c.NoClip();
}


/*!	A list in a scroll view: the frame, the list's own view with rows and a
	line, and the scroll bar.
*/
static void
draw_list(Canvas& c, theme look, const box& r)
{
	box in;
	if (look == kClassic) {
		in = haiku_frame(c, r, 0xd8dbdf, 0xd8dbdf, 0xfafbfc, 0xfafbfc);
		in = haiku_frame(c, in, 0x9aa0a8, 0x9aa0a8, 0x9aa0a8, 0x9aa0a8);
	} else {
		c.Frame(r, kPanel);
		in = Canvas::Inset(r, 1);
		c.Frame(in, kPanel);
		// only the line and the corners: DrawScrollViewFrame()
		const int32 arc = look == kModern ? 3 : 1;
		c.ClipOut(box(in.v[0] + 1, in.v[1] + arc, in.v[2] - 1,
			in.v[3] - arc));
		c.ClipOut(box(in.v[0] + arc, in.v[1] + 1, in.v[2] - arc,
			in.v[3] - 1));
		draw_face(c, in, look == kModern ? 3 : 0, kPanel, kThin);
		c.NoClip();
		c.Clip(r);
		in = Canvas::Inset(in, 1);
	}
	const int32 bar = 15;
	box list(in.v[0], in.v[1], in.v[2] - bar, in.v[3]);
	c.Clip(list);
	c.Erase(list, kWhite);
	int32 row = 13;
	for (int32 y = list.v[1], i = 0; y < list.v[3]; y += row + 1, i++) {
		box item(list.v[0], y, list.v[2], y + row);
		if (i == 1)
			c.Fill(item, kSelected);
		c.Line(list.v[0], y + row, list.v[2] - 1, y + row, kThin);
	}
	box track(list.v[2], in.v[1], in.v[2], in.v[3]);
	c.Clip(track);
	if (look == kClassic) {
		c.Frame(track, 0x9aa0a8);
		box thumb = Canvas::Inset(track, 1);
		c.Fill(thumb, 0xdcdfe3);
		thumb.v[1] += 8;
		thumb.v[3] -= 12;
		thumb = haiku_frame(c, thumb, 0xfefefe, 0xfefefe, 0xb8bdc4, 0xb8bdc4);
		c.Gradient(thumb, 0xeceff2);
		c.Line(thumb.v[0], thumb.v[1] - 2, thumb.v[2] - 1, thumb.v[1] - 2,
			0x9aa0a8);
		c.Line(thumb.v[0], thumb.v[3] + 1, thumb.v[2] - 1, thumb.v[3] + 1,
			0x9aa0a8);
	} else {
		c.Fill(track, kPanel);
		c.FillRound(Canvas::Inset(track, 1), 7, 0xe9edf3);
		c.FillRound(box(track.v[0] + 4, track.v[1] + 9, track.v[2] - 4,
			track.v[3] - 14), 4, 0xa9b1be);
	}
	c.NoClip();
}


/*!	A corner of a Classic tab: HaikuControlLook::_DrawRoundCornerLeftTop()
	and _DrawRoundCornerRightTop().
*/
static void
draw_classic_corner(Canvas& c, const box& corner, bool right, color back,
	color edge, color frame, color bevel, color face)
{
	const int32 w = corner.Size(0) - 1, h = corner.Size(1) - 1;
	box e(right ? corner.v[2] - 1 - 2 * w : corner.v[0], corner.v[1],
		right ? corner.v[2] : corner.v[0] + 2 * w + 1,
		corner.v[1] + 2 * h + 1);
	c.Clip(corner);
	c.Fill(corner, back);
	for (color ring : { edge, frame, bevel, face }) {
		c.Ellipse(e, ring);
		e = Canvas::Inset(e, 1);
	}
}


//! HaikuControlLook::DrawActiveTab(), the tab at the top.
static void
draw_classic_tab(Canvas& c, const box& r)
{
	const color edge = 0xe8ebf0, frame = 0x9aa0a8, light = 0xfefefe,
		shadow = 0xd4d8dd, face = 0xeef1f5;
	box left(r.v[0], r.v[1], r.v[0] + 5, r.v[1] + 5);
	box right(r.v[2] - 5, r.v[1], r.v[2], r.v[1] + 5);
	draw_classic_corner(c, left, false, kPanel, edge, frame, light, face);
	draw_classic_corner(c, right, true, kPanel, edge, frame, light, face);
	c.Clip(r);
	c.ClipOut(left);
	c.ClipOut(right);
	// _DrawFrame() without a bottom: edge, frame, bevel
	box in(r);
	for (color line : { edge, frame, light }) {
		int32 x2 = in.v[2] - 1, y2 = in.v[3] - 1;
		c.LineArray({ { in.v[0], y2, in.v[0], in.v[1], line },
			{ in.v[0] + 1, in.v[1], x2, in.v[1], line },
			{ x2, in.v[1] + 1, x2, y2, line == light ? shadow : line } });
		in = box(in.v[0] + 1, in.v[1] + 1, in.v[2] - 1, in.v[3]);
	}
	c.Gradient(in, face);
	c.NoClip();
}


//! The tabs of a tab view: draw_tab() and DrawTabFrame().
static void
draw_tabs(Canvas& c, theme look, const box& strip)
{
	if (look == kClassic) {
		int32 y2 = strip.v[3];
		c.Line(strip.v[0], y2 - 1, strip.v[2] - 1, y2 - 1, 0x9aa0a8);
		for (int32 i = 0; i < 2; i++) {
			box r = at(strip.v[0] + 4 + i * 38, strip.v[1] + (i ? 3 : 0), 38,
				strip.Size(1) - (i ? 3 : 0));
			if (i == 0) {
				draw_classic_tab(c, r);
				continue;
			}
			color face = 0xdcdfe3;
			c.LineArray({ { r.v[0], y2 - 1, r.v[0], r.v[1], 0x9aa0a8 },
				{ r.v[0], r.v[1], r.v[2] - 1, r.v[1], 0x9aa0a8 },
				{ r.v[2] - 1, r.v[1], r.v[2] - 1, y2 - 1, 0x9aa0a8 } });
			c.LineArray({ { r.v[0] + 1, y2 - 1 - i, r.v[0] + 1, r.v[1] + 1,
					0xfefefe },
				{ r.v[0] + 1, r.v[1] + 1, r.v[2] - 2, r.v[1] + 1, 0xfefefe },
				{ r.v[2] - 2, r.v[1] + 1, r.v[2] - 2, y2 - 1 - i,
					0xd4d8dd } });
			c.Gradient(box(r.v[0] + 2, r.v[1] + 2, r.v[2] - 2, y2 - i), face);
		}
		return;
	}
	c.Fill(strip, kPanel);
	c.Line(strip.v[0], strip.v[3] - 1, strip.v[2] - 1, strip.v[3] - 1, kThin);
	float r = look == kModern ? 8 : 0;
	for (int32 i = 0; i < 2; i++) {
		box tab = at(strip.v[0] + 4 + i * 38, strip.v[1] + i, 38,
			strip.Size(1) - i);
		c.Fill(box(tab.v[0], strip.v[1], tab.v[2], tab.v[3]), kPanel);
		box above(tab);
		// the line under an inactive tab is not a part of its face
		above.v[3] -= i;
		c.Clip(above);
		box shape(tab.v[0] + 1, tab.v[1], tab.v[2] - 2,
			tab.v[3] + (int32)r);
		c.FillRound(shape, r, kThin);
		c.FillRound(Canvas::Inset(shape, 1), max_c(r - 1, 0.0f),
			i ? 0xe2e6ec : kPanel);
		c.Clip(tab);
		if (i)
			c.Line(tab.v[0], tab.v[3] - 1, tab.v[2] - 1, tab.v[3] - 1, kThin);
		c.NoClip();
	}
}


// #pragma mark - the decorators


static const color kActiveTab[3] = { 0xffcb00, 0xffee9a, 0xc79d00 };
static const color kQuietTab[3] = { 0xe0e0e0, 0xf4f4f4, 0xc4c4c4 };


//! A row of R5 Modern's tab: R5ModernDecorator::_TabColorAt().
static color
tab_row(bool active, int32 row)
{
	return active ? kYellow - row * 0x100 : 0xe4e4e4 - row * 0x010101;
}


//! R5ModernDecorator::_DrawGlassSquare().
static void
draw_glass_square(Canvas& c, const box& s, color base, float white, bool active,
	float highlight, const box* behind, color behindFace, color behindLine)
{
	const color line = active ? 0x594700 : 0;
	const float lineAlpha = active ? 0.35f : 0.2f;
	const color face = Canvas::Mix(base, kWhite, white);
	c.Frame(s, Canvas::Mix(face, line, lineAlpha));
	box inside = Canvas::Inset(s, 1);
	c.Fill(inside, face);
	if (behind != NULL) {
		box shared(max_c(inside.v[0], behind->v[0]),
			max_c(inside.v[1], behind->v[1]),
			min_c(inside.v[2], behind->v[2]),
			min_c(inside.v[3], behind->v[3]));
		color edge = Canvas::Mix(behindLine, kWhite, white);
		c.Line(shared.v[2] - 1, shared.v[1], shared.v[2] - 1, shared.v[3] - 1,
			edge);
		c.Line(shared.v[0], shared.v[3] - 1, shared.v[2] - 1, shared.v[3] - 1,
			edge);
		shared.v[2]--;
		shared.v[3]--;
		c.Fill(shared, Canvas::Mix(behindFace, kWhite, white));
	}
	if (highlight > 0) {
		c.Line(inside.v[0], inside.v[1], inside.v[2] - 1, inside.v[1],
			Canvas::Mix(face, kWhite, highlight));
	}
}


/*!	The close or zoom button of a tab. Before, it was a picture of one pixel
	per unit; now the same drawing goes to the window.
	DefaultDecorator::_DrawBlendedRect(), R5ModernDecorator::_DrawGlassButton().
*/
static void
draw_tab_button(Canvas& c, theme look, const box& r, bool zoom, bool active,
	int32 row = 0)
{
	const int32 size = r.Size(0);
	// one or two squares: where, how large, how white
	struct {
		int32	at;
		int32	size;
		float	white;
	} squares[2] = { { 0, size, active ? 0.55f : 0.6f }, { 0, 0, 0 } };
	int32 count = 1;
	if (zoom) {
		count = 2;
		if (look == kModern) {
			squares[0] = { 0, 9, active ? 0.35f : 0.6f };
			squares[1] = { size - 12, 12, active ? 0.55f : 0.6f };
		} else {
			squares[0] = { size / 4, size - size / 4, 0 };
			squares[1] = { 0, size - (int32)(size / 2.1f), 0 };
		}
	}
	const color face = active ? 0xffe680 : 0xf2f2f2;
	const color dark = active ? 0xb08c00 : 0xaaaaaa;

	if (c.Even() && look == kModern) {
		for (int32 y = 0; y < size; y++) {
			c.Fill(at(r.v[0], r.v[1] + y, size, 1),
				tab_row(active, row + y));
		}
		box behind;
		color base = 0;
		color behindFace = 0;
		for (int32 i = 0; i < count; i++) {
			box s = at(r.v[0] + squares[i].at, r.v[1] + squares[i].at,
				squares[i].size, squares[i].size);
			base = tab_row(active, row + squares[i].at + squares[i].size / 2);
			draw_glass_square(c, s, base, squares[i].white, active,
				zoom && i == 0 ? 0 : 0.9f, i == 1 ? &behind : NULL, behindFace,
				Canvas::Mix(behindFace, active ? 0x594700 : 0,
					active ? 0.35f : 0.2f));
			behind = s;
			behindFace = Canvas::Mix(base, kWhite, squares[i].white);
		}
		return;
	}
	if (c.Even()) {
		// DefaultDecorator::_DrawBlendedRect()
		for (int32 i = 0; i < count; i++) {
			box s = at(r.v[0] + squares[i].at, r.v[1] + squares[i].at,
				squares[i].size, squares[i].size);
			c.Frame(s, dark);
			c.Gradient(Canvas::Inset(s, 1), face);
		}
		return;
	}

	std::vector<color> bits(size * size, kNothing);
	for (int32 i = 0; look == kModern && i < size * size; i++)
		bits[i] = tab_row(active, row + i / size);
	for (int32 i = 0; i < count; i++) {
		const int32 first = squares[i].at;
		const int32 last = first + squares[i].size - 1;
		for (int32 y = first; y <= last; y++) {
			for (int32 x = first; x <= last; x++) {
				color& bit = bits[y * size + x];
				bool edge = x == first || y == first || x == last
					|| y == last;
				if (look != kModern) {
					bit = edge ? dark : face;
					continue;
				}
				bit = Canvas::Mix(bit, kWhite, squares[i].white);
				if (edge) {
					bit = Canvas::Mix(bit, active ? 0x594700 : 0,
						active ? 0.35f : 0.2f);
				} else if (y == first + 1 && (!zoom || i == 1))
					bit = Canvas::Mix(bit, kWhite, 0.9f);
			}
		}
	}
	if (look == kModern) {
		// a rectangle per unit
		for (int32 y = 0; y < size; y++) {
			for (int32 x = 0; x < size; x++)
				c.Fill(at(r.v[0] + x, r.v[1] + y, 1, 1), bits[y * size + x]);
		}
	} else
		c.Bitmap(r, bits, c.Map().IsFractional());
}


//! R5Decorator, R5ModernDecorator and DefaultDecorator: \a frame is inside.
static void
draw_window(Canvas& c, theme look, const box& frame, int32 tabWidth,
	bool active = true)
{
	const color* tabColor = active ? kActiveTab : kQuietTab;
	const int32 border = look == kClassic ? 5 : 1;
	const int32 tabHeight = 17;
	box r = Canvas::Inset(frame, -border);
	int32 x1 = r.v[0], y1 = r.v[1], x2 = r.v[2] - 1, y2 = r.v[3] - 1;
	if (look == kClassic) {
		static const color kUp[5] = { 0x989898, 0xf6f6f6, 0xdcdcdc, 0xdcdcdc,
			0x8c8c8c };
		static const color kDown[5] = { 0x6c6c6c, 0xa8a8a8, 0xdcdcdc,
			0xf6f6f6, 0x989898 };
		for (int32 i = 0; i < 5; i++)
			c.Line(x1 + i, y1 + i, x2 - i, y1 + i, kUp[i]);
		c.Line(x1 + 2, y1, x1 + tabWidth - 3, y1, 0xdcdcdc);
		for (int32 i = 0; i < 5; i++)
			c.Line(x1 + i, y1 + i, x1 + i, y2 - i, kUp[i]);
		for (int32 i = 0; i < 5; i++)
			c.Line(x1 + i, y2 - i, x2 - i, y2 - i, kDown[i]);
		for (int32 i = 0; i < 5; i++)
			c.Line(x2 - i, y1 + i, x2 - i, y2 - i, kDown[i]);
	} else {
		// the spare pixels of the line are the window's panel colour
		if (c.Even())
			c.Fill(r, kPanel);
		c.Line(x1, y1, x1, y2, 0x8a8f99);
		c.Line(x1, y1, x2, y1, 0x8a8f99);
		c.Line(x2, y1, x2, y2, 0x8a8f99);
		c.Line(x1, y2, x2, y2, 0x8a8f99);
	}
	box tab = at(x1, y1 - tabHeight, tabWidth, tabHeight);
	int32 t1 = tab.v[0], u1 = tab.v[1], t2 = tab.v[2] - 1, u2 = tab.v[3] - 1;
	box close = at(t1 + 4, u1 + 3, 12, 12);
	box zoom = at(t2 - 16, u1 + 3, 13, 13);
	if (look == kModern) {
		for (int32 y = u1; y <= u2; y++)
			c.Fill(box(t1, y, t2 + 1, y + 1), tab_row(active, y - u1));
		c.Line(t1, u1, t2, u1, 0x8a8f99);
		c.Line(t1, u1, t1, u2, 0x8a8f99);
		c.Line(t2, u1, t2, u2, 0x8a8f99);
		zoom = at(t2 - 18, u1 + 1, 16, 16);
		draw_tab_button(c, look, close, false, active, 3);
		draw_tab_button(c, look, zoom, true, active, 1);
		return;
	}
	c.Line(t1, u1, t1, u2, 0x9a9a9a);
	c.Line(t1, u1, t2, u1, 0x9a9a9a);
	c.Line(t2, u1, t2, u2, 0x6c6c6c);
	c.Line(t1 + 1, u1 + 1, t1 + 1, u2, tabColor[1]);
	c.Line(t1 + 1, u1 + 1, t2 - 1, u1 + 1, tabColor[1]);
	c.Line(t2 - 1, u1 + 2, t2 - 1, u2, tabColor[2]);
	c.Gradient(box(t1 + 2, u1 + 2, t2 - 1, u2 + 1), tabColor[0]);
	draw_tab_button(c, look, close, false, active);
	draw_tab_button(c, look, zoom, true, active);
}


/*!	Everything, for the picture and for the check of a partial redraw. The
	window's edges are drawn first, as Window::_DrawBorder() does.
*/
static const color kDesktop = 0x6d93d6;
static const int32 kSceneWidth = 236;
static const int32 kSceneHeight = 176;


static void
draw_scene(Canvas& c, theme look, int32 dx, int32 dy)
{
	c.Behind(kDesktop);
	// another window that does not have the focus, next to the first one's tab
	box other = at(122 + dx, 26 + dy, 98, 30);
	box otherEdge = Canvas::Inset(other, look == kClassic ? -5 : -1);
	c.Clip(box(otherEdge.v[0], otherEdge.v[1] - 17, otherEdge.v[2],
		otherEdge.v[3]));
	draw_window(c, look, other, 90, false);
	c.NoClip();
	box frame = at(8 + dx, 26 + dy, 212, 140);
	box edge = Canvas::Inset(frame, look == kClassic ? -5 : -1);
	c.Clip(box(edge.v[0], edge.v[1] - 17, edge.v[2], edge.v[3]));
	draw_window(c, look, frame, 96);
	c.View(frame);
	c.Erase(frame, kPanel);
	int32 x = frame.v[0], y = frame.v[1];
	draw_tabs(c, look, at(x, y + 5, frame.Size(0), 18));
	draw_box(c, look, at(x + 8, y + 30, 92, 102));
	draw_button(c, look, at(x + 18, y + 40, 47, 21));
	draw_button(c, look, at(x + 18, y + 104, 70, 21));
	draw_field(c, look, at(x + 18, y + 64, 71, 17), false);
	draw_field(c, look, at(x + 18, y + 84, 70, 17), true);
	draw_list(c, look, at(x + 108, y + 30, 96, 75));
	c.Line(x + 108, y + 113, x + 203, y + 113, kThin);
	for (int32 i = 0; i < 3; i++) {
		box dot = at(x + 110 + i * 25, y + 119, 14, 14);
		c.Ellipse(dot, kLine);
		c.Ellipse(Canvas::Inset(dot, 1), kWhite);
	}
	c.View(box(0, 0, kSceneWidth, kSceneHeight));
}


// #pragma mark - the checks


static const int32 kSteps[] = { 100, 125, 150, 175, 200, 250, 300 };
static const char* const kNames[] = { "R5", "R5 Modern", "Classic" };


//! One line, one outline and one filled line at every place.
static void
test_width(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	for (int32 p = 0; p < 16; p++) {
		Canvas c(64, 64, scale, true);
		c.Erase(box(0, 0, 64, 64), kPanel);
		c.Line(p + 3, 2, p + 3, 60, kInk);
		c.Fill(box(p + 8, 2, p + 9, 60), kInk);
		c.LineArray({ { p + 12, 60, p + 12, 2, kInk } });
		for (int32 i : { 3, 8, 12 }) {
			CHECK(c.Run(p + i, 30, true, kInk) == width,
				"%d %%: line at %d is %d wide", (int)percent, (int)(p + i),
				(int)c.Run(p + i, 30, true, kInk));
		}
		Canvas h(64, 64, scale, true);
		h.Erase(box(0, 0, 64, 64), kPanel);
		h.Line(2, p + 3, 60, p + 3, kInk);
		h.Fill(box(2, p + 8, 60, p + 9), kInk);
		for (int32 i : { 3, 8 }) {
			CHECK(h.Run(30, p + i, false, kInk) == width,
				"%d %%: line at height %d is %d wide", (int)percent,
				(int)(p + i), (int)h.Run(30, p + i, false, kInk));
		}
	}
}


/*!	An outline at every place and with sixteen sizes: all sides of one width,
	and nothing between the outline and the inside.
*/
static void
test_frames(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	struct {
		const char*	name;
		std::function<void(Canvas&, const box&)> draw;
	} const ways[] = {
		{ "outline, then inside", [](Canvas& c, const box& r) {
			c.Frame(r, kInk);
			c.Fill(Canvas::Inset(r, 1), kWhite); } },
		{ "inside, then outline", [](Canvas& c, const box& r) {
			c.Fill(Canvas::Inset(r, 1), kWhite);
			c.Frame(r, kInk); } },
		{ "all, then outline", [](Canvas& c, const box& r) {
			c.Fill(r, kWhite);
			c.Frame(r, kInk); } },
		{ "all, then inside", [](Canvas& c, const box& r) {
			c.FillRound(r, 0, kInk);
			c.FillRound(Canvas::Inset(r, 1), 0, kWhite); } },
		// r5_fill_round_rect() without a radius is BView::FillRect()
		{ "all, then inside, as rectangles", [](Canvas& c, const box& r) {
			c.Fill(r, kInk);
			c.Fill(Canvas::Inset(r, 1), kWhite); } },
		{ "all, then a gradient inside", [](Canvas& c, const box& r) {
			c.Fill(r, kInk);
			c.Gradient(Canvas::Inset(r, 1), kWhite); } },
		{ "all, then two parts inside", [](Canvas& c, const box& r) {
			box in = Canvas::Inset(r, 1);
			c.Fill(r, kInk);
			c.Fill(box(in.v[0], in.v[1], in.v[2], in.v[1] + 7), kWhite);
			c.Fill(box(in.v[0], in.v[1] + 7, in.v[2], in.v[3]), kWhite); } },
		{ "three inside each other", [](Canvas& c, const box& r) {
			c.Fill(Canvas::Inset(r, -1), kPanel);
			c.Fill(r, kInk);
			c.Fill(Canvas::Inset(r, 1), kWhite); } },
		{ "four lines in an array, then inside", [](Canvas& c, const box& r) {
			haiku_frame(c, r, kInk, kInk, kInk, kInk);
			c.Fill(Canvas::Inset(r, 1), kWhite); } },
		{ "four lines, then a gradient", [](Canvas& c, const box& r) {
			int32 x1 = r.v[0], y1 = r.v[1], x2 = r.v[2] - 1, y2 = r.v[3] - 1;
			c.Line(x1, y1, x1, y2, kInk);
			c.Line(x1, y1, x2, y1, kInk);
			c.Line(x2, y1, x2, y2, kInk);
			c.Line(x1, y2, x2, y2, kInk);
			c.Gradient(Canvas::Inset(r, 1), kWhite); } },
		{ "four filled lines, then inside", [](Canvas& c, const box& r) {
			c.Fill(box(r.v[0], r.v[1], r.v[2], r.v[1] + 1), kInk);
			c.Fill(box(r.v[0], r.v[3] - 1, r.v[2], r.v[3]), kInk);
			c.Fill(box(r.v[0], r.v[1], r.v[0] + 1, r.v[3]), kInk);
			c.Fill(box(r.v[2] - 1, r.v[1], r.v[2], r.v[3]), kInk);
			c.Fill(Canvas::Inset(r, 1), kWhite); } },
		{ "sides first, then the rest", [](Canvas& c, const box& r) {
			int32 x1 = r.v[0], y1 = r.v[1], x2 = r.v[2] - 1, y2 = r.v[3] - 1;
			c.Line(x1, y1, x1, y2, kInk);
			c.Line(x2, y1, x2, y2, kInk);
			c.Line(x1, y1, x2, y1, kInk);
			c.Line(x1, y2, x2, y2, kInk);
			c.Fill(Canvas::Inset(r, 1), kWhite); } },
		{ "round outline", [](Canvas& c, const box& r) {
			c.StrokeRound(r, 0, kInk);
			c.FillRound(Canvas::Inset(r, 1), 0, kWhite); } }
	};

	for (const auto& way : ways) {
		for (int32 p = 0; p < 8; p++) {
			for (int32 size = 20; size < 36; size++) {
				Canvas c(56, 56, scale, true);
				c.Erase(box(0, 0, 56, 56), kPanel);
				box r = at(4 + p, 5 + p, size, size + 3);
				way.draw(c, r);
				int32 mx = p + 14, my = p + 15;
				int32 runs[4] = { c.Run(r.v[0], my, true, kInk),
					c.Run(mx, r.v[1], false, kInk),
					c.Run(r.v[2] - 1, my, true, kInk),
					c.Run(mx, r.v[3] - 1, false, kInk) };
				CHECK(runs[0] == width && runs[1] == width
						&& runs[2] == width && runs[3] == width,
					"%d %%, %s, at %d, size %d: sides of %d %d %d %d",
					(int)percent, way.name, (int)(4 + p), (int)size,
					(int)runs[0], (int)runs[1], (int)runs[2], (int)runs[3]);
				// across the middle: panel, line, inside, line, panel
				for (int32 across = 0; across < 2; across++) {
					std::vector<color> seen;
					for (int32 i = 0; i < c.Width(); i++) {
						color pixel = across
							? c.At(i, c.Map().EdgeY(my))
							: c.At(c.Map().EdgeX(mx), i);
						if (seen.empty() || seen.back() != pixel)
							seen.push_back(pixel);
					}
					CHECK(seen == std::vector<color>({ kPanel, kInk, kWhite,
							kInk, kPanel }),
						"%d %%, %s, at %d, size %d: a gap", (int)percent,
						way.name, (int)(4 + p), (int)size);
				}
				// the corners: nothing sticks out, nothing is missing
				int32 ink = c.Count(kInk), white = c.Count(kWhite);
				int32 w = 0, h = 0;
				for (int32 i = 0; i < c.Width(); i++) {
					w += c.At(i, c.Map().EdgeY(my)) != kPanel;
					h += c.At(c.Map().EdgeX(mx), i) != kPanel;
				}
				CHECK(ink + white == w * h
						&& white == (w - 2 * width) * (h - 2 * width),
					"%d %%, %s, at %d, size %d: a corner is wrong",
					(int)percent, way.name, (int)(4 + p), (int)size);
			}
		}
	}
}


//! BAppearanceKit::r5ui_fill_framed(), which draws the cards of libr5ui.
static void
draw_card(Canvas& c, const box& r, float radius, color line, color face,
	int32 width = 1)
{
	const box in = Canvas::Inset(r, width);
	if (radius > 0)
		c.FillRound(r, radius, line);
	else
		c.Fill(r, line);
	if (radius > width)
		c.FillRound(in, radius - width, face);
	else
		c.Fill(in, face);
}


/*!	Many fills inside each other: the first three rings have one width, no
	ring is lost, and the last one is still near its place.
*/
static void
test_rings(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	for (int32 p = 0; p < 16; p++) {
		Canvas c(64, 64, scale, true);
		c.Erase(box(0, 0, 64, 64), kPanel);
		const box r = at(p, p, 40 + p % 3, 40);
		for (int32 i = 0; i < 12; i++)
			c.Fill(Canvas::Inset(r, i), i & 1 ? kWhite : kInk);
		const box e = c.Real(r);
		const int32 y = (e.v[1] + e.v[3]) / 2;
		for (int32 side = 0; side < 2; side++) {
			std::vector<int32> runs;
			color last = kPanel;
			for (int32 i = 0; i < e.Size(0) / 2; i++) {
				color pixel = c.At(side ? e.v[2] - 1 - i : e.v[0] + i, y);
				if (pixel != last)
					runs.push_back(0);
				runs.back()++;
				last = pixel;
			}
			CHECK(runs.size() == 12, "%d %%: %d of 12 rings at %d",
				(int)percent, (int)runs.size(), (int)p);
			int32 all = 0;
			for (size_t i = 0; i + 1 < runs.size(); i++) {
				CHECK(runs[i] >= width && runs[i] <= width + 1
						&& (i > 2 || runs[i] == width),
					"%d %%: ring %d at %d is %d wide", (int)percent, (int)i,
					(int)p, (int)runs[i]);
				all += runs[i];
			}
			CHECK(fabsf(all - 11 * scale) < 4.1f,
				"%d %%: the last ring at %d is %d pixels in", (int)percent,
				(int)p, (int)all);
		}
	}
}


//! Cards as on a page of Settings, one with its ring and one with the focus.
static void
draw_cards(Canvas& c, float radius, int32 p)
{
	c.Erase(box(0, 0, 90, 150), kPanel);
	draw_card(c, at(5 + p % 5, 3 + p, 60 + p % 3, 30), radius, kInk, kWhite);
	draw_card(c, at(5 + p % 5, 38 + p, 60 + p % 3, 41), radius, kInk, kWhite,
		2);
	const box last = at(5 + p % 5, 84 + p, 60 + p % 3, 41);
	draw_card(c, last, radius, kInk, kWhite);
	draw_card(c, Canvas::Inset(last, 4), max_c(radius - 4, 0.0f), kInk,
		kWhite);
}


/*!	The cards of libr5ui, square and round: a line that is what two fills
	leave has one width at all sides. A part drawn again is the same, and at a
	whole scale nothing changes.
*/
static void
test_cards(int32 percent)
{
	const float scale = percent / 100.0f;
	// at one point a square inside a round shape
	for (float radius : { 0.0f, 1.0f, 3.0f, 8.0f }) {
		for (int32 p = 0; p < 20; p++) {
			Canvas c(90, 150, scale, true);
			draw_cards(c, radius, p);
			const int32 x = 5 + p % 5, w = 60 + p % 3;
			struct {
				box		card;
				int32	width;
			} const lines[] = {
				{ at(x, 3 + p, w, 30), 1 },
				{ at(x, 38 + p, w, 41), 2 },
				{ at(x, 84 + p, w, 41), 1 },
				{ Canvas::Inset(at(x, 84 + p, w, 41), 4), 1 }
			};
			for (const auto& line : lines) {
				const box& r = line.card;
				const int32 wanted = (int32)floorf(line.width * scale);
				const int32 mx = (r.v[0] + r.v[2]) / 2;
				const int32 my = (r.v[1] + r.v[3]) / 2;
				int32 runs[4] = { c.Run(r.v[0], my, true, kInk),
					c.Run(mx, r.v[1], false, kInk),
					c.Run(r.v[2] - 1, my, true, kInk),
					c.Run(mx, r.v[3] - 1, false, kInk) };
				for (int32 i = 0; i < 4; i++) {
					CHECK(runs[i] == wanted,
						"%d %%, card with radius %d at %d: side %d is %d, "
						"not %d", (int)percent, (int)radius, (int)p, (int)i,
						(int)runs[i], (int)wanted);
				}
			}

			srand(percent + p);
			for (int32 i = 0; i < 12; i++) {
				int32 left = rand() % 80, top = rand() % 140;
				int32 right = left + 1 + rand() % 40;
				int32 bottom = top + 1 + rand() % 40;
				box dirty(left, top, min_c(right, (int32)90),
					min_c(bottom, (int32)150));
				Canvas part(c);
				part.Spoil(dirty);
				part.Begin(dirty);
				draw_cards(part, radius, p);
				CHECK(part == c, "%d %%, cards with radius %d at %d: a part "
					"drawn again differs", (int)percent, (int)radius, (int)p);
			}
			if (percent % 100 == 0) {
				Canvas before(90, 150, scale, false);
				draw_cards(before, radius, p);
				CHECK(before == c, "%d %%, cards with radius %d at %d: a "
					"pixel changed", (int)percent, (int)radius, (int)p);
			}
		}
	}
}


/*!	A fill that leaves one unit at some sides only, and a line that was drawn
	in that unit since: the line keeps its pixels.
*/
static void
test_fill_inside(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	for (int32 p = 0; p < 16; p++) {
		Canvas c(64, 64, scale, true);
		c.Erase(box(0, 0, 64, 64), kPanel);
		// a head with a line under it
		c.Fill(box(p, p, p + 40, p + 20), kInk);
		c.Fill(box(p, p, p + 40, p + 19), kWhite);
		CHECK(c.Run(p + 20, p + 19, false, kInk) == width,
			"%d %%: the line under a head at %d is %d wide", (int)percent,
			(int)p, (int)c.Run(p + 20, p + 19, false, kInk));
		CHECK(c.Count(kInk) == width * c.Real(box(p, 0, p + 40, 1)).Size(0),
			"%d %%: more than the line under a head at %d", (int)percent,
			(int)p);
		// a short line in the unit that is left
		for (int32 bottom = 0; bottom < 2; bottom++) {
			Canvas d(64, 64, scale, true);
			d.Fill(box(0, 0, 64, 64), kPanel);
			d.Fill(box(p, p, p + 40, p + 20), kFace);
			int32 y = bottom ? p + 19 : p;
			d.Line(p + 5, y, p + 15, y, kInk);
			const int32 before = d.Count(kInk);
			d.Fill(Canvas::Inset(box(p, p, p + 40, p + 20), 1), kWhite);
			CHECK(d.Count(kInk) == before && d.Count(kNothing) == 0,
				"%d %%: a fill covers a line beside it at %d", (int)percent,
				(int)p);
		}
	}
}


/*!	Lines side by side of different colours, as in the frame of a Classic
	window: no gap, none lost, the outermost one of one width.
*/
static void
test_side_by_side(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	for (int32 p = 0; p < 8; p++) {
		for (int32 count = 2; count <= 12; count++) {
			for (int32 down = 0; down < 2; down++) {
				Canvas c(40, 40, scale, true);
				// nothing was painted here, as under a decorator
				for (int32 i = 0; i < count; i++) {
					int32 x = down ? p + 2 + count - 1 - i : p + 2 + i;
					c.Line(x, 0, x, 39, 0x101010 + x);
				}
				int32 y = 7;
				int32 first = c.Map().EdgeX(p + 2);
				int32 last = c.Map().EdgeX(p + 2 + count);
				int32 missing = 0, order = 0;
				std::vector<int32> widths(count);
				for (int32 x = first; x < last; x++) {
					color pixel = c.At(x, y);
					int32 which = (int32)(pixel - 0x101010) - (p + 2);
					if (pixel == kNothing || which < 0 || which >= count)
						missing++;
					else {
						order += x > first && c.At(x - 1, y) > pixel;
						widths[which]++;
					}
				}
				CHECK(missing == 0 && order == 0,
					"%d %%: %d lines at %d: a gap", (int)percent, (int)count,
					(int)(p + 2));
				for (int32 i = 0; i < count; i++) {
					CHECK(widths[i] >= 1, "%d %%: line %d of %d at %d is gone",
						(int)percent, (int)i, (int)count, (int)(p + 2));
				}
				int32 outer = down ? count - 1 : 0;
				CHECK(widths[outer] == width || (down && count > 1),
					"%d %%: the outermost of %d lines at %d is %d",
					(int)percent, (int)count, (int)(p + 2),
					(int)widths[outer]);
			}
		}
	}
}


/*!	The frame of a Classic window: three to five lines on nothing. Every one
	has the width of a line but the middle one.
*/
static void
test_window_frame(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	for (int32 p = 0; p < 8; p++) {
		for (int32 count = 3; count <= 5; count++) {
			Canvas c(60, 60, scale, true);
			for (int32 side = 0; side < 4; side++) {
				for (int32 i = 0; i < count; i++) {
					int32 a = p + 3 + i, b = p + 46 - i;
					int32 x = side == 3 ? b : a, y = side == 2 ? b : a;
					bool across = side == 0 || side == 2;
					c.Line(x, y, across ? b : x, across ? y : b,
						0x101010 + i);
				}
			}
			int32 mid = c.Map().EdgeX(p + 25);
			for (int32 i = 0; i < count; i++) {
				const color colorOf = 0x101010 + i;
				int32 counts[4] = { 0, 0, 0, 0 };
				for (int32 k = 0; k < c.Width(); k++) {
					counts[k < mid ? 0 : 1] += c.At(mid, k) == colorOf;
					counts[k < mid ? 2 : 3] += c.At(k, mid) == colorOf;
				}
				for (int32 side = 0; side < 4; side++) {
					CHECK(i == count / 2 ? counts[side] >= width
							: counts[side] == width,
						"%d %%: line %d of %d in side %d at %d is %d",
						(int)percent, (int)i, (int)count, (int)side,
						(int)(p + 3), (int)counts[side]);
				}
			}
			// no hole, also at the corners
			int32 holes = 0;
			int32 from = c.Map().EdgeX(p + 3), to = c.Map().EdgeX(p + 47);
			int32 inFrom = c.Map().EdgeX(p + 3 + count);
			int32 inTo = c.Map().EdgeX(p + 47 - count);
			for (int32 y = from; y < to; y++) {
				for (int32 x = from; x < to; x++) {
					if (x < inFrom || x >= inTo || y < inFrom || y >= inTo)
						holes += c.At(x, y) == kNothing;
				}
			}
			CHECK(holes == 0, "%d %%: %d holes in a frame of %d at %d",
				(int)percent, (int)holes, (int)count, (int)(p + 3));
		}
	}
}


/*!	The buttons on a tab: a square with sides of one width, whose colour is
	that of all four, for the glass ones too.
*/
static void
test_tab_buttons(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 width = R5ThinLines::Width(scale);
	for (int32 look = 0; look < 3; look++) {
		for (int32 p = 0; p < 8; p++) {
			Canvas c(40, 40, scale, true);
			c.Erase(box(0, 0, 40, 40), 0xffcb00);
			box r = at(5 + p, 6 + p, 12, 12);
			draw_tab_button(c, (theme)look, r, false, true);
			int32 mid = c.Map().EdgeX(p + 12);
			int32 row = c.Map().EdgeY(p + 13);
			box e = c.Real(r);
			// from each side inwards, and from the lower half for the sides
			int32 x = e.v[0], y = e.v[1];
			color line = c.At(x, row);
			int32 runs[4] = { 0, 0, 0, 0 };
			// a line is darker than the face, in red
			#define IS_LINE(x, y) ((c.At(x, y) >> 16) < 0xf0)
			while (IS_LINE(x + runs[0], row))
				runs[0]++;
			while (IS_LINE(mid, y + runs[1]))
				runs[1]++;
			x = e.v[2] - 1;
			y = e.v[3] - 1;
			while (IS_LINE(x - runs[2], row))
				runs[2]++;
			while (IS_LINE(mid, y - runs[3]))
				runs[3]++;
			#undef IS_LINE
			CHECK(line != 0xffcb00 && runs[0] == width && runs[1] == width
					&& runs[2] == width && runs[3] == width,
				"%d %%, %s: a button at %d has sides of %d %d %d %d",
				(int)percent, kNames[look], (int)(5 + p), (int)runs[0],
				(int)runs[1], (int)runs[2], (int)runs[3]);
		}
	}
}


/*!	How well a frame closes at a corner: the weakest pixel, in percent of the
	line, on the best way from one side to the other, diagonally too. The
	corner of \a e, seen from there inwards, \a n pixels large. \a near: how
	far the line can be from the edge.
*/
static int32
corner_strength(const Canvas& c, const box& e, int32 corner, int32 n,
	int32 near, color ink)
{
	std::vector<int32> part(n * n);
	for (int32 y = 0; y < n; y++) {
		for (int32 x = 0; x < n; x++) {
			color pixel = c.At(corner & 1 ? e.v[2] - 1 - x : e.v[0] + x,
				corner & 2 ? e.v[3] - 1 - y : e.v[1] + y);
			// in green
			int32 back = (kPanel >> 8) & 0xff;
			part[y * n + x] = (back - (int32)((pixel >> 8) & 0xff)) * 100
				/ (back - (int32)((ink >> 8) & 0xff));
		}
	}
	for (int32 strength = 100; strength > 0; strength -= 5) {
		std::vector<bool> seen(n * n);
		std::vector<int32> next;
		for (int32 x = 0; x < near; x++)
			next.push_back((n - 1) * n + x);
		while (!next.empty()) {
			int32 at = next.back();
			next.pop_back();
			if (seen[at] || part[at] < strength)
				continue;
			seen[at] = true;
			int32 x = at % n, y = at / n;
			if (x == n - 1 && y < near)
				return strength;
			for (int32 i = 0; i < 9; i++) {
				int32 px = x + i % 3 - 1, py = y + i / 3 - 1;
				if (px >= 0 && py >= 0 && px < n && py < n)
					next.push_back(py * n + px);
			}
		}
	}
	return 0;
}


/*!	Frames whose corners are cut out of straight lines close at each corner,
	as well as they do at 100 %, or for at least about a half.
*/
static void
test_corners(int32 percent)
{
	const float scale = percent / 100.0f;
	struct {
		const char*	name;
		bool		open;
		color		line;
		int32		reach;
		std::function<void(Canvas&, const box&)> draw;
	} const ways[] = {
		{ "a list in R5", false, kThin, 6, [](Canvas& c, const box& r) {
			draw_list(c, kR5, Canvas::Inset(r, -1)); } },
		{ "a list in R5 Modern", false, kThin, 6,
			[](Canvas& c, const box& r) {
				draw_list(c, kModern, Canvas::Inset(r, -1)); } },
		{ "a list in Classic", false, 0x9aa0a8, 6,
			[](Canvas& c, const box& r) {
				draw_list(c, kClassic, Canvas::Inset(r, -1)); } },
		{ "a frame, a face over it, a list", false, kThin, 6,
			[](Canvas& c, const box& r) {
				c.Frame(r, kPanel);
				draw_face(c, r, 3, kPanel, kThin);
				c.Erase(Canvas::Inset(r, 1), kWhite); } },
		{ "a frame, a round outline over it", false, kInk, 12,
			[](Canvas& c, const box& r) {
				c.Frame(r, kPanel);
				c.StrokeRound(r, 6, kInk);
				c.Fill(Canvas::Inset(r, 3), kPanel); } },
		{ "a button in R5", false, kLine, 9, [](Canvas& c, const box& r) {
			draw_button(c, kR5, Canvas::Inset(r, -1)); } },
		{ "a button in R5 Modern", false, kLine, 9,
			[](Canvas& c, const box& r) {
				draw_button(c, kModern, Canvas::Inset(r, -1)); } },
		{ "a field in R5 Modern", false, kLine, 9,
			[](Canvas& c, const box& r) {
				draw_field(c, kModern, Canvas::Inset(r, -1), false); } },
		{ "a box in R5 Modern", false, kThin, 12,
			[](Canvas& c, const box& r) { draw_box(c, kModern, r); } },
		{ "a card in R5 Modern", false, kInk, 12,
			[](Canvas& c, const box& r) {
				draw_card(c, r, 8, kInk, kPanel); } },
		{ "a chosen card in R5 Modern", false, kInk, 12,
			[](Canvas& c, const box& r) {
				draw_card(c, r, 8, kInk, kPanel, 2); } },
		{ "a tab in R5 Modern", true, kThin, 12,
			[](Canvas& c, const box& r) {
				c.Clip(r);
				box shape(r.v[0], r.v[1], r.v[2], r.v[3] + 8);
				c.FillRound(shape, 8, kThin);
				c.FillRound(Canvas::Inset(shape, 1), 7, kPanel);
				c.NoClip(); } },
		{ "a tab in Classic", true, 0x9aa0a8, 8,
			[](Canvas& c, const box& r) {
				draw_classic_tab(c, Canvas::Inset(r, -1)); } }
	};

	for (const auto& way : ways) {
		int32 wanted[4] = { 0, 0, 0, 0 };
		for (int32 p = -1; p < 16; p++) {
			// the first one is at 100 %
			const float now = p < 0 ? 1.0f : scale;
			const int32 place = max_c(p, (int32)0);
			Canvas c(90, 90, now, true);
			c.Erase(box(0, 0, 90, 90), kPanel);
			box r = at(5 + place % 8, 6 + place, 50 + place / 2,
				50 + place % 5);
			way.draw(c, r);
			// a line can start in the spare pixel of the one outside it
			const int32 more = R5ThinLines::Width(now);
			const box e = Canvas::Inset(c.Real(r), -more);
			for (int32 corner = 0; corner < (way.open ? 2 : 4); corner++) {
				int32 strength = corner_strength(c, e, corner,
					(int32)ceilf(way.reach * now) + more,
					more + (int32)ceilf(2 * now), way.line);
				if (p < 0)
					wanted[corner] = strength;
				// an arc that runs between two pixels gives each a half
				CHECK(strength >= 30
						&& strength >= min_c(wanted[corner], (int32)50) - 5,
					"%d %%, %s at %d: corner %d closes for %d %%, %d at 100",
					(int)percent, way.name, (int)p, (int)corner,
					(int)strength, (int)wanted[corner]);
			}
		}
	}
}


//! A button and two kinds of field below each other start at one pixel.
static void
test_aligned(int32 percent, theme look)
{
	const float scale = percent / 100.0f;
	for (int32 p = 0; p < 8; p++) {
		Canvas c(90, 90, scale, true);
		c.Erase(box(0, 0, 90, 90), kPanel);
		draw_button(c, look, at(5 + p, 5, 60 + p, 21));
		draw_field(c, look, at(5 + p, 32, 60 + p, 21), false);
		draw_field(c, look, at(5 + p, 60, 60 + p, 21), true);
		int32 left[3], right[3];
		for (int32 i = 0; i < 3; i++) {
			int32 y = c.Map().EdgeY(18 + i * 27);
			left[i] = 0;
			while (c.At(left[i], y) == kPanel)
				left[i]++;
			right[i] = c.Width() - 1;
			while (c.At(right[i], y) == kPanel)
				right[i]--;
		}
		CHECK(left[0] == left[1] && left[1] == left[2]
				&& right[0] == right[1] && right[1] == right[2],
			"%d %%, %s: controls at %d start at %d %d %d, end at %d %d %d",
			(int)percent, kNames[look], (int)(5 + p), (int)left[0],
			(int)left[1], (int)left[2], (int)right[0], (int)right[1],
			(int)right[2]);
	}
}


//! Rows of a gradient and rectangles beside a line keep touching.
static void
test_touching(int32 percent)
{
	const float scale = percent / 100.0f;
	for (int32 p = 0; p < 8; p++) {
		Canvas c(40, 40, scale, true);
		for (int32 y = p; y < 32; y++)
			c.Fill(box(3, y, 36, y + 1), 0x202020 + y);
		for (int32 y = c.Map().EdgeY(p); y < c.Map().EdgeY(32); y++) {
			CHECK(c.At(c.Map().EdgeX(9), y) != kNothing,
				"%d %%: a gap in rows from %d", (int)percent, (int)p);
		}

		// two fills and a line between them, in every order
		static const int32 kOrders[6][3] = { { 0, 1, 2 }, { 0, 2, 1 },
			{ 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
		for (const auto& order : kOrders) {
			Canvas r(40, 40, scale, true);
			for (int32 what : order) {
				if (what == 0)
					r.Fill(box(3, 2, 36, 8 + p), kWhite);
				else if (what == 1)
					r.Line(3, 8 + p, 35, 8 + p, kInk);
				else
					r.Fill(box(3, 9 + p, 36, 30), kFace);
			}
			int32 x = r.Map().EdgeX(9);
			int32 ink = 0;
			for (int32 y = r.Map().EdgeY(2); y < r.Map().EdgeY(30); y++) {
				CHECK(r.At(x, y) != kNothing, "%d %%: a gap at the line at %d",
					(int)percent, (int)(8 + p));
				ink += r.At(x, y) == kInk;
			}
			CHECK(ink == R5ThinLines::Width(scale),
				"%d %%: the line between two fills at %d is %d",
				(int)percent, (int)(8 + p), (int)ink);
		}
	}
}


//! A part drawn again is the same as all of it.
static void
test_partial(int32 percent, theme look)
{
	const float scale = percent / 100.0f;
	for (int32 p = 0; p < 4; p++) {
		Canvas full(kSceneWidth, kSceneHeight, scale, true);
		draw_scene(full, look, p, (p + 1) % 4);
		CHECK(full.Count(kNothing) == 0, "%d %%, %s: %d pixels not painted",
			(int)percent, kNames[look], (int)full.Count(kNothing));
		// the desktop is not seen through the window
		box window = full.Real(box(7 + p, 25 + (p + 1) % 4, 221 + p,
			167 + (p + 1) % 4));
		int32 holes = 0;
		for (int32 y = window.v[1]; y < window.v[3]; y++) {
			for (int32 x = window.v[0]; x < window.v[2]; x++)
				holes += full.At(x, y) == kDesktop;
		}
		CHECK(holes == 0, "%d %%, %s: %d holes in the window", (int)percent,
			kNames[look], (int)holes);
		srand(percent + p);
		for (int32 i = 0; i < 40; i++) {
			int32 x = rand() % (kSceneWidth - 2);
			int32 y = rand() % (kSceneHeight - 2);
			// min_c() is a macro: rand() stays out of it
			int32 right = x + 1 + rand() % 60;
			int32 bottom = y + 1 + rand() % 60;
			box dirty(x, y, min_c(kSceneWidth, right),
				min_c(kSceneHeight, bottom));
			Canvas part(full);
			part.Spoil(dirty);
			part.Begin(dirty);
			draw_scene(part, look, p, (p + 1) % 4);
			CHECK(part == full, "%d %%, %s: %d %d %d %d drawn again differs",
				(int)percent, kNames[look], (int)dirty.v[0], (int)dirty.v[1],
				(int)dirty.v[2], (int)dirty.v[3]);
		}
	}
}


//! At a whole scale nothing changes.
static void
test_whole(int32 percent, theme look)
{
	for (int32 p = 0; p < 4; p++) {
		Canvas before(kSceneWidth, kSceneHeight, percent / 100.0f, false);
		Canvas after(kSceneWidth, kSceneHeight, percent / 100.0f, true);
		draw_scene(before, look, p, p);
		draw_scene(after, look, p, p);
		CHECK(before == after, "%d %%, %s: a pixel changed", (int)percent,
			kNames[look]);
	}
}


//! Pixels that a scroll copied are known at their new place.
static void
test_copied()
{
	r5_scale_map map;
	map.scale = 1.25f;
	R5ThinLines lines;
	lines.SetMap(map);
	BRegion all;
	all.Include(box(0, 0, 100, 100).Rect());
	BRegion from;
	from.Include(box(0, 0, 40, 40).Rect());
	lines.AddPainted(from);
	lines.CopyPainted(from, 50, 50);
	// a line in the copy, one outside it
	r5_thin_pixels in;
	lines.Line(box(42, 60, 43, 70), false, true, 0, &all, in);
	r5_thin_pixels out;
	lines.Line(box(42, 10, 43, 20), false, true, 0, &all, out);
	CHECK(in.rects[0].Size(0) == 1, "a line in copied pixels is %d wide",
		(int)in.rects[0].Size(0));
	CHECK(out.rects[0].Size(0) == map.EdgeX(43) - map.EdgeX(42),
		"a line where nothing was painted is %d wide",
		(int)out.rects[0].Size(0));
}


int
main(int argc, char** argv)
{
	if (argc == 3 && strcmp(argv[1], "--draw") == 0) {
		for (int32 percent : { 125, 150, 175, 250 }) {
			for (int32 look = 0; look < 3; look++) {
				for (int32 even = 0; even < 2; even++) {
					Canvas c(kSceneWidth, kSceneHeight, percent / 100.0f,
						even != 0);
					draw_scene(c, (theme)look, 0, 0);
					char name[64];
					snprintf(name, sizeof(name), "/%d-%d-%s.ppm",
						(int)percent, (int)look, even ? "after" : "before");
					if (!c.Write(std::string(argv[2]) + name)) {
						printf("cannot write %s%s\n", argv[2], name);
						return 1;
					}
				}
			}
		}
		return 0;
	}

	int32 only = argc == 3 && strcmp(argv[1], "--step") == 0
		? atoi(argv[2]) : 0;
	for (int32 percent : kSteps) {
		if (only != 0 && percent != only)
			continue;
		test_width(percent);
		test_corners(percent);
		test_frames(percent);
		test_cards(percent);
		test_rings(percent);
		test_fill_inside(percent);
		test_side_by_side(percent);
		test_window_frame(percent);
		test_tab_buttons(percent);
		test_touching(percent);
		for (int32 look = 0; look < 3; look++) {
			test_aligned(percent, (theme)look);
			test_partial(percent, (theme)look);
			if (percent % 100 == 0)
				test_whole(percent, (theme)look);
		}
	}
	test_copied();
	if (sFailed > 0) {
		printf("%d checks failed\n", sFailed);
		return 1;
	}
	printf("r5 thin lines: all checks passed\n");
	return 0;
}
