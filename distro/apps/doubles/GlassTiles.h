/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The glass board and tiles of Doubles, shared with Sudoku (docs/design/
 * DOUBLES.md, "Look"; docs/design/SUDOKU.md, "Owner's rule"). A scene is
 * a list of quads; the Vulkan renderer and the BView fallback of
 * GlassBoardView draw the same list. The colours, the board glass, the
 * empty squares, the tile glass with its thin light edge and low shadow,
 * the merge ring, the streak of light, the party and the pixel text are
 * made here once, so the games look the same from the same code. Memory
 * uses them too (docs/design/PAIRS.md).
 */
#ifndef GLASS_TILES_H
#define GLASS_TILES_H


#include <Font.h>
#include <GraphicsDefs.h>
#include <OS.h>
#include <Point.h>
#include <Rect.h>

#include <vector>


namespace BGameKit {
	class BPartyEffect;
}


enum QuadKind {
	kQuadFill = 0,
		// a rounded rectangle in one colour
	kQuadGlass = 1,
		// a tile of tinted glass: highlight over the upper half and a thin
		// light edge; param is the strength of the edge
	kQuadShadow = 2,
		// a soft shadow; param is the blur in pixels
	kQuadRing = 3,
		// a ring with a glow outside it; param is the width
	kQuadGlow = 4,
		// a soft glow that fades outside the rectangle; param is the spread
	kQuadStreak = 5,
		// a band of light across the rectangle; uv: position 0 to 1, 0
		// along x or 1 along y, the band's width as a share
	kQuadImage = 6
		// a picture of the atlas; uv: its rectangle, 0 to 1
};


// As the shaders read it: four vec4 per instance.
struct Quad {
	float				rect[4];
		// left, top, width, height in pixels of the board
	float				color[4];
		// red, green, blue, alpha, 0 to 1, not premultiplied
	float				shape[4];
		// corner radius, kind, turn in radians, param
	float				uv[4];
};


enum SceneState {
	kSceneStill = 0,
		// nothing moves: draw once and wait
	kScenePulsing,
		// only a slow light: a lower frame rate will do
	kSceneMoving
};


namespace GlassTiles {


// The R5 wave colours.
extern const rgb_color kGold;
extern const rgb_color kTabYellow;
extern const rgb_color kR5Blue;
extern const rgb_color kSlate;
extern const rgb_color kDarkSlate;
extern const rgb_color kWhite;
// The red of a wrong digit (docs/design/SUDOKU.md, "Effects").
extern const rgb_color kWrongRed;

extern const float kTileShadowAlpha;
extern const float kStretch;
	// a tile swells or stretches by at most 6 %


struct TileLook {
	rgb_color			fill;
	float				alpha;
	rgb_color			text;
};


// Doubles' tile of that value (docs/design/DOUBLES.md, choice 3): light
// tints of #0084FF, then sky blue, R5 blue, seafoam and the tab gold;
// slate text on light tiles and on gold; 2048 and above slate with gold
// numbers. In the dark theme the 2 and the 4 are translucent slate.
TileLook				tile_look(int32 value, bool dark);
// The red tile of a wrong digit, with a white digit.
TileLook				wrong_tile_look();

float					ease_out(float t);
float					progress(bigtime_t now, bigtime_t start,
							bigtime_t length);
// Keyframes: pairs of (time 0 to 1, value), smooth in between.
float					keyframes(const float* frames, int32 count,
							float t);

void					set_color(Quad& quad, rgb_color color,
							float alpha);
Quad					make_quad(QuadKind kind, BRect frame,
							rgb_color color, float alpha, float radius = 0,
							float param = 0);
// A frame of `width` by `height` around a centre.
BRect					centered(float cx, float cy, float width,
							float height);
void					offset_quads(std::vector<Quad>& quads, size_t first,
							float dx, float dy);
// An atlas picture as a quad, centred, scaled by `scale`.
Quad					image_quad(BRect source, float cx, float cy,
							float scale, float alpha);
// Manrope ExtraBold, R5's system font for the numbers; the bold system
// font when that face is not there.
BFont					number_font(float size);

// The board glass behind the squares.
void					add_board(std::vector<Quad>& quads, BRect frame,
							bool dark, float alpha, float radius);
// An empty square.
void					add_empty_cell(std::vector<Quad>& quads,
							BRect frame, bool dark, float alpha,
							float radius);
// A tile: the low soft shadow, then the glass with its light edge, turned
// by `turn` radians. add_tile() is both; a glow between them (Doubles'
// 2048) uses the two parts.
void					add_tile_shadow(std::vector<Quad>& quads,
							BRect frame, float alpha, float radius,
							float turn = 0);
void					add_tile_glass(std::vector<Quad>& quads,
							BRect frame, const TileLook& look, float alpha,
							float radius, float turn = 0);
void					add_tile(std::vector<Quad>& quads, BRect frame,
							const TileLook& look, float alpha, float radius,
							float turn = 0);
// The yellow ring of a merge, with its soft glow; `strength` 0 to 1.
void					add_merge_ring(std::vector<Quad>& quads,
							BRect frame, float strength, float radius);
// A streak of light over `frame`, at `position` (from about -0.6 to 1.6);
// `alpha` is the fade of the board.
void					add_streak(std::vector<Quad>& quads, BRect frame,
							bool horizontal, float position, float alpha,
							float radius);
// Text in the Game Kit's pixel font, centred, with an optional shadow.
void					add_pixels(std::vector<Quad>& quads,
							const char* text, BPoint center, float pixel,
							rgb_color color, float alpha, bool shadow);

// Doubles' party, shared with Memory (docs/design/DOUBLES.md, "2048";
// docs/design/PAIRS.md, "Effects"): three bursts in the R5 wave colours,
// one from `hero` and two over `board`, and confetti over `area`, from
// `now`.
void					start_party(BGameKit::BPartyEffect& effect,
							BPoint hero, BRect board, BRect area,
							bigtime_t now);
// The pieces of a party that show at `now`: squares, confetti turned.
void					add_party(std::vector<Quad>& quads,
							const BGameKit::BPartyEffect& effect,
							bigtime_t now);


}	// namespace GlassTiles


#endif	// GLASS_TILES_H
