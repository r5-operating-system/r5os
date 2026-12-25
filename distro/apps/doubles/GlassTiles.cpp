/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The glass board and tiles of Doubles, shared with Sudoku. The colours,
 * sizes and timings are those of docs/design/DOUBLES.md and of the
 * approved sketch docs/design/doubles-mockup/demo.html (owner, 15 Dec
 * 2026).
 */


#include "GlassTiles.h"

#include <Bitmap.h>
#include <PartyEffect.h>
#include <PixelFont.h>
#include <View.h>

#include <algorithm>
#include <math.h>

#include "Atlas.h"


using BGameKit::BPartyEffect;
using BGameKit::BPixelFont;
using BGameKit::party_piece;


namespace GlassTiles {


const rgb_color kGold = { 0xff, 0xb8, 0x00, 255 };
const rgb_color kTabYellow = { 0xff, 0xd6, 0x33, 255 };
const rgb_color kR5Blue = { 0x00, 0x84, 0xff, 255 };
const rgb_color kSlate = { 0x33, 0x41, 0x55, 255 };
const rgb_color kDarkSlate = { 0x0f, 0x17, 0x2a, 255 };
const rgb_color kWhite = { 0xff, 0xff, 0xff, 255 };
const rgb_color kWrongRed = { 229, 72, 77, 255 };

const float kTileShadowAlpha = 0.18f;
const float kStretch = 0.06f;


TileLook
tile_look(int32 value, bool dark)
{
	TileLook look;
	look.text = kWhite;
	switch (value) {
		case 2:
			if (dark) {
				look.fill = make_color(203, 213, 225);
				look.alpha = 0.22f;
				look.text = make_color(0xe2, 0xe8, 0xf0);
			} else {
				look.fill = make_color(220, 235, 255);
				look.alpha = 0.85f;
				look.text = kSlate;
			}
			break;
		case 4:
			if (dark) {
				look.fill = make_color(148, 163, 184);
				look.alpha = 0.32f;
				look.text = make_color(0xf1, 0xf5, 0xf9);
			} else {
				look.fill = make_color(184, 216, 255);
				look.alpha = 0.88f;
				look.text = kSlate;
			}
			break;
		case 8:
			look.fill = make_color(120, 182, 255);
			look.alpha = 0.9f;
			break;
		case 16:
			look.fill = make_color(56, 152, 255);
			look.alpha = 0.92f;
			break;
		case 32:
			look.fill = make_color(0, 132, 255);
			look.alpha = 0.94f;
			break;
		case 64:
			look.fill = make_color(48, 150, 200);
			look.alpha = 0.94f;
			break;
		case 128:
			look.fill = make_color(101, 184, 145);
			look.alpha = 0.95f;
			break;
		case 256:
			look.fill = make_color(170, 184, 80);
			look.alpha = 0.95f;
			break;
		case 512:
			look.fill = kGold;
			look.alpha = 0.96f;
			look.text = kDarkSlate;
			break;
		case 1024:
			look.fill = make_color(240, 150, 0);
			look.alpha = 0.97f;
			look.text = kDarkSlate;
			break;
		default:
			look.fill = kDarkSlate;
			look.alpha = 1;
			look.text = kGold;
			break;
	}
	return look;
}


TileLook
wrong_tile_look()
{
	TileLook look;
	look.fill = kWrongRed;
	look.alpha = 0.9f;
	look.text = kWhite;
	return look;
}


float
ease_out(float t)
{
	t = std::min(1.0f, std::max(0.0f, t));
	return 1 - (1 - t) * (1 - t) * (1 - t);
}


float
progress(bigtime_t now, bigtime_t start, bigtime_t length)
{
	if (length <= 0)
		return 1;
	return std::min(1.0f, std::max(0.0f, (float)(now - start) / length));
}


float
keyframes(const float* frames, int32 count, float t)
{
	if (t <= frames[0])
		return frames[1];
	for (int32 i = 1; i < count; i++) {
		if (t <= frames[i * 2]) {
			float t0 = frames[(i - 1) * 2];
			float t1 = frames[i * 2];
			float share = t1 > t0 ? (t - t0) / (t1 - t0) : 1;
			// smooth between two keys
			share = share * share * (3 - 2 * share);
			return frames[(i - 1) * 2 + 1]
				+ (frames[i * 2 + 1] - frames[(i - 1) * 2 + 1]) * share;
		}
	}
	return frames[(count - 1) * 2 + 1];
}


void
set_color(Quad& quad, rgb_color color, float alpha)
{
	quad.color[0] = color.red / 255.0f;
	quad.color[1] = color.green / 255.0f;
	quad.color[2] = color.blue / 255.0f;
	quad.color[3] = std::min(1.0f, std::max(0.0f, alpha));
}


Quad
make_quad(QuadKind kind, BRect frame, rgb_color color, float alpha,
	float radius, float param)
{
	Quad quad = {};
	quad.rect[0] = frame.left;
	quad.rect[1] = frame.top;
	quad.rect[2] = frame.Width();
	quad.rect[3] = frame.Height();
	set_color(quad, color, alpha);
	quad.shape[0] = radius;
	quad.shape[1] = kind;
	quad.shape[2] = 0;
	quad.shape[3] = param;
	return quad;
}


BRect
centered(float cx, float cy, float width, float height)
{
	return BRect(cx - width / 2, cy - height / 2, cx + width / 2,
		cy + height / 2);
}


void
offset_quads(std::vector<Quad>& quads, size_t first, float dx, float dy)
{
	for (size_t i = first; i < quads.size(); i++) {
		quads[i].rect[0] += dx;
		quads[i].rect[1] += dy;
	}
}


Quad
image_quad(const Atlas& atlas, BRect source, float cx, float cy, float scale,
	float alpha)
{
	BSize size = atlas.SizeOf(source);
	Quad quad = make_quad(kQuadImage, centered(cx, cy, size.width * scale,
		size.height * scale), kWhite, alpha);
	quad.uv[0] = source.left / Atlas::kSize;
	quad.uv[1] = source.top / Atlas::kSize;
	quad.uv[2] = (source.right + 1) / Atlas::kSize;
	quad.uv[3] = (source.bottom + 1) / Atlas::kSize;
	return quad;
}


BFont
number_font(float size)
{
	BFont font(be_bold_font);
	if (font.SetFamilyAndStyle("Manrope", "ExtraBold") != B_OK)
		font = *be_bold_font;
	font.SetSize(roundf(size));
	return font;
}


void
draw_frame(BView* view, const BBitmap* frame, float scale)
{
	if (scale == 1) {
		view->DrawBitmap(frame, B_ORIGIN);
		return;
	}
	// The small part more keeps app_server's rounding on the size of the
	// frame, as for a page in Aomi.
	static const float kPart = 1.0f / 64;
	BRect bounds = frame->Bounds();
	BRect place(0, 0, (bounds.Width() + 1 + kPart) / scale - 1,
		(bounds.Height() + 1 + kPart) / scale - 1);
	const uint32 flags = view->Flags();
	view->SetFlags(flags | B_SUBPIXEL_PRECISE);
	view->DrawBitmap(frame, bounds, place);
	view->SetFlags(flags);
}


void
add_board(std::vector<Quad>& quads, BRect frame, bool dark, float alpha,
	float radius)
{
	rgb_color color = dark ? make_color(0, 0, 0) : make_color(40, 70, 120);
	quads.push_back(make_quad(kQuadFill, frame, color,
		(dark ? 0.3f : 0.14f) * alpha, radius));
}


void
add_empty_cell(std::vector<Quad>& quads, BRect frame, bool dark, float alpha,
	float radius)
{
	quads.push_back(make_quad(kQuadFill, frame, kWhite,
		(dark ? 0.05f : 0.3f) * alpha, radius));
}


void
add_tile_shadow(std::vector<Quad>& quads, BRect frame, float alpha,
	float radius, float turn)
{
	// A low, soft shadow under the glass.
	Quad shadow = make_quad(kQuadShadow, frame.OffsetByCopy(0, 1.5f),
		kDarkSlate, kTileShadowAlpha * alpha, radius, 2);
	shadow.shape[2] = turn;
	quads.push_back(shadow);
}


void
add_tile_glass(std::vector<Quad>& quads, BRect frame, const TileLook& look,
	float alpha, float radius, float turn)
{
	Quad glass = make_quad(kQuadGlass, frame, look.fill, look.alpha * alpha,
		radius, 1);
	glass.shape[2] = turn;
	quads.push_back(glass);
}


void
add_tile(std::vector<Quad>& quads, BRect frame, const TileLook& look,
	float alpha, float radius, float turn)
{
	add_tile_shadow(quads, frame, alpha, radius, turn);
	add_tile_glass(quads, frame, look, alpha, radius, turn);
}


void
add_merge_ring(std::vector<Quad>& quads, BRect frame, float strength,
	float radius)
{
	quads.push_back(make_quad(kQuadRing, frame, kTabYellow, strength, radius,
		3));
}


void
add_streak(std::vector<Quad>& quads, BRect frame, bool horizontal,
	float position, float alpha, float radius)
{
	Quad quad = make_quad(kQuadStreak, frame, kWhite, 0.55f * alpha, radius);
	quad.uv[0] = position;
	quad.uv[1] = horizontal ? 0 : 1;
	quad.uv[2] = 0.4f;
	quads.push_back(quad);
}


void
add_pixels(std::vector<Quad>& quads, const char* text, BPoint center,
	float pixel, rgb_color color, float alpha, bool shadow)
{
	BPixelFont font(pixel);
	BPoint topLeft(roundf(center.x - font.StringWidth(text) / 2),
		roundf(center.y - font.Height() / 2));
	int32 count = font.GetSquares(text, topLeft, NULL, 0);
	std::vector<BRect> squares(count);
	count = std::min(count, font.GetSquares(text, topLeft, squares.data(),
		count));
	if (shadow) {
		for (int32 i = 0; i < count; i++) {
			BRect square = squares[i].OffsetByCopy(1, 1);
			square.right += 1;
			square.bottom += 1;
			quads.push_back(make_quad(kQuadFill, square, make_color(0, 0, 0),
				0.4f * alpha));
		}
	}
	for (int32 i = 0; i < count; i++) {
		// GetSquares() gives the last pixel; a quad takes the full width.
		BRect square = squares[i];
		square.right += 1;
		square.bottom += 1;
		quads.push_back(make_quad(kQuadFill, square, color, alpha));
	}
}


void
start_party(BPartyEffect& effect, BPoint hero, BRect board, BRect area,
	bigtime_t now)
{
	// Doubles' 2048 party (docs/design/doubles-mockup/demo.html, steps 3
	// and 4): the first burst from the tile, two beside it, confetti over
	// the window.
	effect.MakeEmpty();
	effect.SetSeed((uint32)now | 1);
	float speed = board.Width() * 0.5f;
	effect.AddBurst(hero, 90, 120000, speed);
	effect.AddBurst(BPoint(board.left + board.Width() * 0.25f,
		board.top + board.Height() * 0.3f), 60, 650000, speed * 0.8f);
	effect.AddBurst(BPoint(board.left + board.Width() * 0.75f,
		board.top + board.Height() * 0.35f), 60, 950000, speed * 0.8f);
	effect.AddConfetti(area, 70, 500000, 1200000);
	effect.Start(now);
}


void
add_party(std::vector<Quad>& quads, const BPartyEffect& effect,
	bigtime_t now)
{
	int32 count = effect.GetPieces(now, NULL, 0);
	if (count <= 0)
		return;
	std::vector<party_piece> pieces(count);
	count = std::min(count, effect.GetPieces(now, pieces.data(), count));
	for (int32 i = 0; i < count; i++) {
		const party_piece& piece = pieces[i];
		Quad quad = make_quad(kQuadFill, centered(piece.center.x,
			piece.center.y, piece.size, piece.size), piece.color,
			piece.color.alpha / 255.0f);
		quad.shape[2] = piece.angle * M_PI / 180;
		quads.push_back(quad);
	}
}


}	// namespace GlassTiles
