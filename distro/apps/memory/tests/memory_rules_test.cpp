/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of Memory's rules (docs/design/PAIRS.md, "Tests"): dealing, a
 * match, a miss, a third card over a miss, the end of a game, the moves
 * count, the pictures of a new game, the layout, also at a display scale,
 * the ring and the clock text. scripts/test-memory-rules.sh.
 */


#include "GameTime.h"
#include "GlassQuad.h"
#include "MemoryPlay.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vector>


using namespace MemoryPlay;


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


static void
deal(Game& game, uint32_t side, uint32_t seed)
{
	uint32_t faces[kMaxPairs];
	for (uint32_t i = 0; i < kMaxPairs; i++)
		faces[i] = 100 + i;
	CHECK(game.Deal(side, faces, seed));
}


// The other card with the same face, or -1.
static int32_t
partner(const Game& game, uint32_t card)
{
	for (uint32_t i = 0; i < game.CardCount(); i++) {
		if (i != card && game.Face(i) == game.Face(card))
			return (int32_t)i;
	}
	return -1;
}


// A card that does not match `card` and is not found.
static int32_t
stranger(const Game& game, uint32_t card)
{
	for (uint32_t i = 0; i < game.CardCount(); i++) {
		if (i != card && !game.IsFound(i) && game.Face(i) != game.Face(card))
			return (int32_t)i;
	}
	return -1;
}


static void
test_deal()
{
	const uint32_t sides[] = { kBeginnerSide, kIntermediateSide,
		kExpertSide };
	for (size_t s = 0; s < sizeof(sides) / sizeof(sides[0]); s++) {
		Game game;
		deal(game, sides[s], 7);
		uint32_t count = sides[s] * sides[s];
		CHECK(game.Side() == sides[s]);
		CHECK(game.CardCount() == count);
		CHECK(game.PairCount() == count / 2);
		CHECK(game.Moves() == 0);
		CHECK(game.FoundPairs() == 0);
		CHECK(!game.IsWon());
		CHECK(game.OpenCount() == 0);
		// Every face of the game on exactly two cards, all face down.
		for (uint32_t pair = 0; pair < count / 2; pair++) {
			uint32_t seen = 0;
			for (uint32_t i = 0; i < count; i++) {
				if (game.Face(i) == 100 + pair)
					seen++;
			}
			CHECK(seen == 2);
		}
		for (uint32_t i = 0; i < count; i++)
			CHECK(!game.IsOpen(i) && !game.IsFound(i));
	}

	// The same seed deals the same board, another seed another one.
	Game a;
	Game b;
	Game c;
	deal(a, kExpertSide, 42);
	deal(b, kExpertSide, 42);
	deal(c, kExpertSide, 43);
	bool same = true;
	bool differs = false;
	for (uint32_t i = 0; i < a.CardCount(); i++) {
		same = same && a.Face(i) == b.Face(i);
		differs = differs || a.Face(i) != c.Face(i);
	}
	CHECK(same);
	CHECK(differs);

	// Sizes that cannot be dealt.
	Game bad;
	uint32_t faces[kMaxPairs] = {};
	CHECK(!bad.Deal(3, faces, 1));
	CHECK(!bad.Deal(1, faces, 1));
	CHECK(!bad.Deal(10, faces, 1));
	CHECK(!bad.Deal(4, NULL, 1));
}


static void
test_match_and_miss()
{
	Game game;
	deal(game, kBeginnerSide, 3);

	// The first card opens; turning it again does nothing.
	TurnResult result = game.Turn(0);
	CHECK(result.result == kTurnFirst);
	CHECK(game.IsOpen(0));
	CHECK(game.OpenCount() == 1);
	CHECK(game.Turn(0).result == kTurnIgnored);
	CHECK(game.Moves() == 0);

	// A miss: both stay open, one move.
	int32_t wrong = stranger(game, 0);
	CHECK(wrong >= 0);
	result = game.Turn(wrong);
	CHECK(result.result == kTurnMiss);
	CHECK(result.other == 0);
	CHECK(game.Moves() == 1);
	CHECK(game.OpenCount() == 2);
	CHECK(game.IsOpen(0) && game.IsOpen(wrong));
	CHECK(!game.IsFound(0) && !game.IsFound(wrong));

	// The window turns the miss back.
	CHECK(game.CloseMiss());
	CHECK(!game.CloseMiss());
	CHECK(game.OpenCount() == 0);
	CHECK(!game.IsOpen(0) && !game.IsOpen(wrong));

	// A match: both found, one more move.
	game.Turn(0);
	int32_t twin = partner(game, 0);
	CHECK(twin >= 0);
	result = game.Turn(twin);
	CHECK(result.result == kTurnMatch);
	CHECK(result.other == 0);
	CHECK(game.Moves() == 2);
	CHECK(game.FoundPairs() == 1);
	CHECK(game.IsFound(0) && game.IsFound(twin));
	CHECK(game.IsOpen(0) && game.IsOpen(twin));
	CHECK(game.OpenCount() == 0);
	// A found card cannot be turned.
	CHECK(game.Turn(0).result == kTurnIgnored);
	CHECK(game.Moves() == 2);
}


static void
test_third_card()
{
	// A third card while a miss is open turns the miss back at once and
	// opens the new card as the first of the next move.
	Game game;
	deal(game, kBeginnerSide, 11);
	game.Turn(0);
	int32_t wrong = stranger(game, 0);
	game.Turn(wrong);
	int32_t third = -1;
	for (uint32_t i = 0; i < game.CardCount(); i++) {
		if (i != 0 && (int32_t)i != wrong) {
			third = (int32_t)i;
			break;
		}
	}
	TurnResult result = game.Turn(third);
	CHECK(result.result == kTurnFirst);
	CHECK(result.closed[0] == 0);
	CHECK(result.closed[1] == wrong);
	CHECK(!game.IsOpen(0) && !game.IsOpen(wrong));
	CHECK(game.IsOpen(third));
	CHECK(game.OpenCount() == 1);
	CHECK(game.Moves() == 1);

	// A tap on one of the miss's own cards only turns the miss back.
	int32_t other = stranger(game, third);
	game.Turn(other);
	CHECK(game.OpenCount() == 2);
	result = game.Turn(other);
	CHECK(result.result == kTurnIgnored);
	CHECK(result.closed[0] == third && result.closed[1] == other);
	CHECK(game.OpenCount() == 0);
	CHECK(!game.IsOpen(third) && !game.IsOpen(other));
	CHECK(game.Moves() == 2);
}


static void
test_win()
{
	Game game;
	deal(game, kIntermediateSide, 5);
	uint32_t pairs = 0;
	for (uint32_t card = 0; card < game.CardCount(); card++) {
		if (game.IsFound(card))
			continue;
		CHECK(game.Turn(card).result == kTurnFirst);
		CHECK(game.Turn(partner(game, card)).result == kTurnMatch);
		pairs++;
		CHECK(game.IsWon() == (pairs == game.PairCount()));
	}
	CHECK(game.IsWon());
	CHECK(game.Moves() == game.PairCount());
	CHECK(game.FoundPairs() == game.PairCount());
	// After the end nothing turns.
	CHECK(game.Turn(0).result == kTurnIgnored);
	CHECK(game.Moves() == game.PairCount());
}


static void
test_pick_faces()
{
	uint32_t faces[kMaxPairs];
	CHECK(pick_faces(40, 32, 9, faces));
	for (uint32_t i = 0; i < 32; i++) {
		CHECK(faces[i] < 40);
		for (uint32_t j = 0; j < i; j++)
			CHECK(faces[i] != faces[j]);
	}
	// Exactly as many as there are.
	CHECK(pick_faces(8, 8, 1, faces));
	CHECK(!pick_faces(7, 8, 1, faces));
	CHECK(!pick_faces(8, 8, 1, NULL));
}


static void
test_layout()
{
	Layout layout;
	layout.Set(480, 600, kBeginnerSide);
	Frame board = layout.Board();
	CHECK(board.Width() == 480 && board.Height() == 480);
	CHECK(board.left == 0 && board.top == 60);
	// The edge of 8 and the gap of 4: (480 - 16 - 12) / 4 = 113.
	CHECK(layout.CardSide() == 113);
	Frame first = layout.Card(0);
	CHECK(first.left == 8 && first.top == 68);
	Frame second = layout.Card(1);
	CHECK(second.left - first.right == 4);
	Frame last = layout.Card(15);
	CHECK(board.right - last.right == 8 && board.bottom - last.bottom == 8);
	CHECK(layout.IconSide() == 81);
		// 72 % of 113, whole pixels

	// A point in a card, in a gap and outside the board.
	CHECK(layout.CardAt(first.left + 1, first.top + 1) == 0);
	CHECK(layout.CardAt(first.right + 1, first.top + 1) == 0);
	CHECK(layout.CardAt(first.right + 3, first.top + 1) == 1);
	CHECK(layout.CardAt(last.right - 1, last.bottom - 1) == 15);
	CHECK(layout.CardAt(board.right - 1, board.bottom - 1) == 15);
	CHECK(layout.CardAt(10, 10) == -1);

	layout.Set(300, 300, kExpertSide);
	CHECK(layout.CardAt(299, 299) == 63);
	CHECK(layout.IconSide() >= 1);

	// The icons of a whole board fit in the 1024 pixel atlas at once,
	// with 1 pixel around each: 6, 5 and 3 to a row.
	CHECK(max_icon_side(32, 1024, 1) == 168);
	CHECK(max_icon_side(18, 1024, 1) == 202);
	CHECK(max_icon_side(8, 1024, 1) == 339);
	CHECK(max_icon_side(0, 1024, 1) == 1022);
	static const uint32_t kSides[] = { kBeginnerSide, kIntermediateSide,
		kExpertSide };
	for (uint32_t i = 0; i < 3; i++) {
		// A window on a very large screen.
		Layout big;
		big.SetAtlas(1024, 1);
		big.Set(3800, 3800, kSides[i]);
		uint32_t pairs = kSides[i] * kSides[i] / 2;
		int32_t cell = (int32_t)big.IconSide() + 2;
		int32_t perRow = 1024 / cell;
		int32_t rows = ((int32_t)pairs + perRow - 1) / perRow;
		CHECK(big.IconSide() < floorf(big.CardSide() * 0.72f));
		CHECK(rows * cell <= 1024);
	}
	// Without the atlas, or on a normal window, 72 % of the card.
	layout.Set(480, 600, kBeginnerSide);
	CHECK(layout.IconSide() == 81);
	layout.SetAtlas(1024, 1);
	CHECK(layout.IconSide() == 81);
}


// The board at a display scale: the picture is in pixels, the pointer in
// units (docs/design/SCALING.md).
static void
test_layout_at_scale()
{
	static const float kScales[] = { 1, 1.25f, 1.5f, 1.75f, 2, 2.5f, 3 };
	static const uint32_t kSides[] = { kBeginnerSide, kIntermediateSide,
		kExpertSide };
	for (float scale : kScales) {
		for (uint32_t side : kSides) {
			Layout layout;
			layout.SetAtlas(1024, 1, scale);
			layout.Set(480, 600, side);
			std::vector<Quad> quads;
			for (uint32_t i = 0; i < side * side; i++) {
				Frame card = layout.Card(i);
				Quad quad = {};
				quad.rect[0] = card.left;
				quad.rect[1] = card.top;
				quad.rect[2] = card.Width();
				quad.rect[3] = card.Height();
				quad.shape[1] = kQuadGlass;
				quads.push_back(quad);
			}
			scale_quads(quads, scale, 1024);
			for (uint32_t i = 0; i < side * side; i++) {
				// The pixels just inside the corners and in the middle.
				const float* rect = quads[i].rect;
				for (float share : { 0.02f, 0.5f, 0.98f }) {
					float x = (rect[0] + rect[2] * share) / scale;
					float y = (rect[1] + rect[3] * share) / scale;
					CHECK(layout.CardAt(x, y) == (int32_t)i);
				}
			}
			// The last card is as far from the edge of the surface as the
			// first: the board fills it.
			const float* first = quads.front().rect;
			const float* last = quads.back().rect;
			CHECK(fabsf(first[0] - (480 * scale - last[0] - last[2]))
				< 0.01f);

			// The same size in units for the icon at every scale, and its pixels fit
			// in the atlas with those of the whole board, also on a very
			// large screen.
			Layout usual;
			usual.Set(480, 600, side);
			CHECK(layout.IconSide() == usual.IconSide());
			layout.Set(3800 / scale, 3800 / scale, side);
			int32_t pixels = (int32_t)floorf(layout.IconSide() * scale);
			uint32_t pairs = side * side / 2;
			int32_t perRow = 1024 / (pixels + 2);
			int32_t rows = ((int32_t)pairs + perRow - 1) / perRow;
			CHECK(rows * (pixels + 2) <= 1024);
		}
	}
}


static void
test_ring()
{
	CHECK(move_ring(-1, 1, 0, 4) == 0);
	CHECK(move_ring(0, 1, 0, 4) == 1);
	CHECK(move_ring(3, 1, 0, 4) == 0);
	CHECK(move_ring(0, -1, 0, 4) == 3);
	CHECK(move_ring(0, 0, -1, 4) == 12);
	CHECK(move_ring(15, 0, 1, 4) == 3);
	CHECK(move_ring(5, 0, 0, 4) == 5);
	CHECK(move_ring(0, 1, 0, 0) == -1);
}


static void
test_time()
{
	char text[32];
	BGameKit::format_game_time(0, text, sizeof(text));
	CHECK(strcmp(text, "0:00") == 0);
	BGameKit::format_game_time(72, text, sizeof(text));
	CHECK(strcmp(text, "1:12") == 0);
	BGameKit::format_game_time(3723, text, sizeof(text));
	CHECK(strcmp(text, "1:02:03") == 0);
	BGameKit::format_game_time(-5, text, sizeof(text));
	CHECK(strcmp(text, "0:00") == 0);
	// Cut to fit, and still ended (Sudoku's old check).
	BGameKit::format_game_time(252, text, 3);
	CHECK(strlen(text) == 2);
}


int
main()
{
	test_deal();
	test_match_and_miss();
	test_third_card();
	test_win();
	test_pick_faces();
	test_layout();
	test_layout_at_scale();
	test_ring();
	test_time();
	if (sFailures != 0) {
		fprintf(stderr, "memory_rules_test: %d failed\n", sFailures);
		return 1;
	}
	printf("memory_rules_test: ok\n");
	return 0;
}
