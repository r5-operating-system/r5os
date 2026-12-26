/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the fields of the games draw with, on top of GlassTiles: lines of
 * light, balls of glass, the ring of the keyboard and text.
 */
#ifndef GAME_DRAWING_H
#define GAME_DRAWING_H


#include <Font.h>
#include <Point.h>
#include <Rect.h>

#include <vector>

#include <GlassTiles.h>


class Atlas;


namespace GameDrawing {


// The colors of pegs and squares, for games that need six of them; they
// are told apart by brightness too.
extern const rgb_color kSixColors[6];

// The dark field behind light things (Lights Off's).
void					add_field(std::vector<Quad>& quads, BRect frame,
							bool dark, float alpha, float radius);

// A line with round ends from `a` to `b`, `width` thick.
void					add_line(std::vector<Quad>& quads, BPoint a,
							BPoint b, float width, rgb_color color,
							float alpha);
// The light around such a line, to `reach` beyond its edge.
void					add_line_glow(std::vector<Quad>& quads, BPoint a,
							BPoint b, float width, float reach,
							rgb_color color, float alpha);
// The part of the line that is within `area`; false when there is none.
bool					clip_line(BRect area, float corner, BPoint& a,
							BPoint& b);

// A ball of colored glass with a light spot, and light around it when
// `glow` is above 0.
void					add_ball(std::vector<Quad>& quads, BPoint center,
							float radius, rgb_color color, float alpha,
							float glow = 0);

// The ring of the keyboard and the game controller.
void					add_ring(std::vector<Quad>& quads, BRect frame,
							float corner, float alpha);

// `text` with its middle at `center`. False when the atlas is full.
bool					add_text(Atlas& atlas, std::vector<Quad>& quads,
							const char* text, const BFont& font,
							rgb_color color, BPoint center, float alpha);


}	// namespace GameDrawing


#endif	// GAME_DRAWING_H
