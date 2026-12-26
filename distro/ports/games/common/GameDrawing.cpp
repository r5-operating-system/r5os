/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the fields of the games draw with.
 */


#include "GameDrawing.h"

#include <math.h>

#include <algorithm>

#include <Atlas.h>


using namespace GlassTiles;


namespace GameDrawing {


const rgb_color kSixColors[6] = {
	{ 229, 72, 77, 255 }, { 255, 194, 26, 255 }, { 70, 167, 88, 255 },
	{ 0, 132, 255, 255 }, { 164, 95, 224, 255 }, { 255, 138, 61, 255 }
};


void
add_field(std::vector<Quad>& quads, BRect frame, bool dark, float alpha,
	float radius)
{
	quads.push_back(make_quad(kQuadFill, frame,
		dark ? make_color(0, 0, 0) : make_color(12, 22, 48),
		(dark ? 0.42f : 0.62f) * alpha, radius));
}


// The rectangle from `a` to `b`, turned; `wider` is added on every side.
static Quad
line_quad(QuadKind kind, BPoint a, BPoint b, float width, float wider,
	rgb_color color, float alpha, float param)
{
	const float length = hypotf(b.x - a.x, b.y - a.y);
	Quad quad = make_quad(kind, centered((a.x + b.x) / 2, (a.y + b.y) / 2,
		length + width + 2 * wider, width + 2 * wider), color, alpha,
		width / 2 + wider, param);
	quad.shape[2] = atan2f(b.y - a.y, b.x - a.x);
	return quad;
}


void
add_line(std::vector<Quad>& quads, BPoint a, BPoint b, float width,
	rgb_color color, float alpha)
{
	quads.push_back(line_quad(kQuadFill, a, b, width, 0, color, alpha, 0));
}


void
add_line_glow(std::vector<Quad>& quads, BPoint a, BPoint b, float width,
	float reach, rgb_color color, float alpha)
{
	// kQuadShadow ends where its blur ends; kQuadGlow never quite does.
	quads.push_back(line_quad(kQuadShadow, a, b, width, reach / 2, color,
		alpha, reach / 2));
}


bool
clip_line(BRect area, float corner, BPoint& a, BPoint& b)
{
	// Against every edge of the field; a round corner is four short ones.
	static const int32 kSteps = 4;
	const BPoint middles[4] = {
		BPoint(area.right - corner, area.bottom - corner),
		BPoint(area.left + corner, area.bottom - corner),
		BPoint(area.left + corner, area.top + corner),
		BPoint(area.right - corner, area.top + corner) };
	float from = 0;
	float to = 1;
	const BPoint start = a;
	const BPoint way = b - a;
	for (int32 i = 0; i < 4; i++) {
		for (int32 j = 0; j <= kSteps; j++) {
			// This edge touches the corner's circle at `angle`.
			const float angle = (i + (float)j / kSteps) * M_PI / 2;
			const float nx = cosf(angle);
			const float ny = sinf(angle);
			const float outside = (start.x - middles[i].x) * nx
				+ (start.y - middles[i].y) * ny - corner;
			const float speed = way.x * nx + way.y * ny;
			if (fabsf(speed) < 0.0001f) {
				if (outside > 0)
					return false;
			} else if (speed > 0)
				to = std::min(to, -outside / speed);
			else
				from = std::max(from, -outside / speed);
		}
	}
	if (from >= to)
		return false;
	a.Set(start.x + way.x * from, start.y + way.y * from);
	b.Set(start.x + way.x * to, start.y + way.y * to);
	return true;
}


void
add_ball(std::vector<Quad>& quads, BPoint center, float radius,
	rgb_color color, float alpha, float glow)
{
	const BRect frame = centered(center.x, center.y, 2 * radius,
		2 * radius);
	if (glow > 0) {
		const float reach = radius * 0.8f;
		BRect light(frame);
		light.InsetBy(-reach / 2, -reach / 2);
		quads.push_back(make_quad(kQuadShadow, light, color, glow * alpha,
			radius + reach / 2, reach / 2));
	}
	const TileLook look = { color, 1, kWhite };
	add_tile(quads, frame, look, alpha, radius);
	// The light spot, at the left top.
	const float spot = radius * 0.62f;
	quads.push_back(make_quad(kQuadShadow, centered(
		center.x - radius * 0.28f, center.y - radius * 0.36f, spot, spot),
		kWhite, 0.75f * alpha, spot / 2, spot * 0.42f));
}


void
add_ring(std::vector<Quad>& quads, BRect frame, float corner, float alpha)
{
	// White: a yellow one would be lost on a yellow square.
	frame.InsetBy(-1, -1);
	quads.push_back(make_quad(kQuadRing, frame, kWhite, alpha,
		corner > 0 ? corner + 1 : 0, 2));
}


bool
add_text(Atlas& atlas, std::vector<Quad>& quads, const char* text,
	const BFont& font, rgb_color color, BPoint center, float alpha)
{
	const BRect source = atlas.Text(text, font, color);
	if (!source.IsValid())
		return false;
	quads.push_back(image_quad(atlas, source, center.x, center.y, 1, alpha));
	return true;
}


}	// namespace GameDrawing
