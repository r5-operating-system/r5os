/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host unit test of the rules of Doubles (docs/design/DOUBLES.md, "Tests"):
 * slide and merge in all four directions, no double merge in one move, the
 * score, game over, undo, the 5 x 5 board, a saved game, and the board at a
 * display scale (GlassQuad.h). Board.cpp and GlassQuad.cpp only need the C++
 * standard library; scripts/test-doubles-rules.sh builds them
 * with AddressSanitizer and UBSan. Prints "doubles_rules_test: ok" or
 * every failure.
 */


#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "Board.h"
#include "GlassQuad.h"


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("doubles_rules_test: FAIL line %d: %s\n", __LINE__, \
				#condition); \
			sFailures++; \
		} \
	} while (0)


// A board from rows written top to bottom.
static Board
make_board(int32_t size, const int32_t* values, int64_t score = 0)
{
	Board board(size, 7);
	bool restored = board.Restore(size, values, score, false, false);
	CHECK(restored);
	return board;
}


static bool
rows_are(const Board& board, const int32_t* expected)
{
	int32_t values[Board::kMaxCells];
	board.GetValues(values);
	int32_t count = board.Size() * board.Size();
	for (int32_t i = 0; i < count; i++) {
		if (values[i] != expected[i]) {
			printf("doubles_rules_test: square %d is %d, expected %d\n",
				(int)i, (int)values[i], (int)expected[i]);
			return false;
		}
	}
	return true;
}


static void
test_four_directions()
{
	const int32_t start[16] = {
		2, 2, 0, 4,
		0, 4, 4, 4,
		8, 0, 0, 8,
		2, 4, 8, 16
	};

	{
		Board board = make_board(4, start);
		Board::MoveResult result;
		CHECK(board.Move(kDirectionLeft, &result));
		const int32_t left[16] = {
			4, 4, 0, 0,
			8, 4, 0, 0,
			16, 0, 0, 0,
			2, 4, 8, 16
		};
		CHECK(rows_are(board, left));
		CHECK(result.points == 4 + 8 + 16);
		CHECK(board.Score() == 28);
		CHECK(result.mergeCount == 3);
		CHECK(result.movedLines == 0x7);
			// the last row did not move
	}
	{
		Board board = make_board(4, start);
		CHECK(board.Move(kDirectionRight));
		const int32_t right[16] = {
			0, 0, 4, 4,
			0, 0, 4, 8,
			0, 0, 0, 16,
			2, 4, 8, 16
		};
		CHECK(rows_are(board, right));
		CHECK(board.Score() == 28);
	}
	{
		Board board = make_board(4, start);
		CHECK(board.Move(kDirectionUp));
		const int32_t up[16] = {
			2, 2, 4, 8,
			8, 8, 8, 8,
			2, 0, 0, 16,
			0, 0, 0, 0
		};
		// The 8 made from 4 + 4 does not merge with the 8 under it.
		CHECK(rows_are(board, up));
		CHECK(board.Score() == 8 + 8);
	}
	{
		Board board = make_board(4, start);
		CHECK(board.Move(kDirectionDown));
		const int32_t down[16] = {
			0, 0, 0, 0,
			2, 0, 0, 8,
			8, 2, 4, 8,
			2, 8, 8, 16
		};
		CHECK(rows_are(board, down));
		CHECK(board.Score() == 8 + 8);
	}
}


static void
test_no_double_merge()
{
	// 2 2 4 . to the left is 4 4 . ., not 8.
	const int32_t start[16] = {
		2, 2, 4, 0,
		2, 2, 2, 2,
		4, 4, 8, 0,
		0, 0, 0, 0
	};
	Board board = make_board(4, start);
	Board::MoveResult result;
	CHECK(board.Move(kDirectionLeft, &result));
	const int32_t left[16] = {
		4, 4, 0, 0,
		4, 4, 0, 0,
		8, 8, 0, 0,
		0, 0, 0, 0
	};
	CHECK(rows_are(board, left));
	CHECK(result.points == 4 + 4 + 4 + 8);
	CHECK(result.mergeCount == 4);

	// The merged tile has a new id; the two old ones point to it.
	int32_t mergedInto = 0;
	for (int32_t i = 0; i < result.moveCount; i++) {
		if (result.moves[i].mergedInto == result.merges[0].id)
			mergedInto++;
	}
	CHECK(mergedInto == 2);
	CHECK(board.IdAt(0, 0) == result.merges[0].id);

	// Three equal tiles: the two at the far side merge.
	const int32_t three[16] = {
		0, 2, 2, 2,
		0, 0, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0
	};
	Board other = make_board(4, three);
	CHECK(other.Move(kDirectionRight));
	const int32_t right[16] = {
		0, 0, 2, 4,
		0, 0, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0
	};
	CHECK(rows_are(other, right));
}


static void
test_no_move()
{
	const int32_t start[16] = {
		2, 4, 0, 0,
		4, 2, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0
	};
	Board board = make_board(4, start, 10);
	CHECK(!board.CanMove(kDirectionLeft));
	CHECK(!board.CanMove(kDirectionUp));
	CHECK(board.CanMove(kDirectionRight));
	CHECK(board.CanMove(kDirectionDown));
	CHECK(!board.Move(kDirectionLeft));
	CHECK(rows_are(board, start));
	CHECK(board.Score() == 10);
	CHECK(!board.CanUndo());
}


static void
test_game_over()
{
	const int32_t full[16] = {
		2, 4, 2, 4,
		4, 2, 4, 2,
		2, 4, 2, 4,
		4, 2, 4, 2
	};
	Board board = make_board(4, full);
	CHECK(!board.CanMove());
	CHECK(!board.AddTile());

	// One pair left, at the lower right: not over yet.
	const int32_t almost[16] = {
		2, 4, 2, 4,
		4, 2, 4, 2,
		2, 4, 2, 4,
		4, 2, 4, 4
	};
	Board other = make_board(4, almost);
	CHECK(other.CanMove());
	CHECK(other.CanMove(kDirectionLeft));
	CHECK(other.CanMove(kDirectionUp));
	CHECK(other.CanMove(kDirectionDown));
	CHECK(other.Move(kDirectionLeft));
	CHECK(other.ValueAt(2, 3) == 8);
}


static void
test_win()
{
	const int32_t start[16] = {
		1024, 1024, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0
	};
	Board board = make_board(4, start);
	Board::MoveResult result;
	CHECK(board.Move(kDirectionLeft, &result));
	CHECK(result.reachedWin);
	CHECK(board.HasWon());
	CHECK(board.HighestTile() == 2048);

	// A second 2048 is no new win.
	const int32_t again[16] = {
		2048, 1024, 1024, 0,
		0, 0, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0
	};
	Board other(4, 3);
	CHECK(other.Restore(4, again, 0, true, true));
	CHECK(other.Move(kDirectionLeft, &result));
	CHECK(!result.reachedWin);
	CHECK(other.KeepsGoing());
}


static void
test_undo()
{
	const int32_t start[16] = {
		2, 2, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 4
	};
	Board board = make_board(4, start, 100);
	CHECK(!board.CanUndo());
	CHECK(board.Move(kDirectionLeft));
	CHECK(board.AddTile());
	CHECK(board.CountTiles() == 3);
	CHECK(board.Score() == 104);
	CHECK(board.CanUndo());
	CHECK(board.Undo());
	CHECK(rows_are(board, start));
	CHECK(board.Score() == 100);
	// One move back only.
	CHECK(!board.CanUndo());
	CHECK(!board.Undo());

	// Undo also takes back the win.
	const int32_t win[16] = {
		1024, 1024, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0,
		0, 0, 0, 0
	};
	Board other = make_board(4, win);
	CHECK(other.Move(kDirectionRight));
	CHECK(other.HasWon());
	CHECK(other.Undo());
	CHECK(!other.HasWon());
}


static void
test_five_by_five()
{
	const int32_t start[25] = {
		2, 2, 2, 2, 2,
		0, 0, 0, 0, 8,
		4, 0, 4, 0, 4,
		0, 0, 0, 0, 0,
		16, 16, 32, 32, 64
	};
	Board board = make_board(5, start);
	CHECK(board.Size() == 5);
	Board::MoveResult result;
	CHECK(board.Move(kDirectionLeft, &result));
	const int32_t left[25] = {
		4, 4, 2, 0, 0,
		8, 0, 0, 0, 0,
		8, 4, 0, 0, 0,
		0, 0, 0, 0, 0,
		32, 64, 64, 0, 0
	};
	CHECK(rows_are(board, left));
	CHECK(result.points == 4 + 4 + 8 + 32 + 64);
	CHECK(board.Move(kDirectionDown));
	const int32_t down[25] = {
		0, 0, 0, 0, 0,
		0, 0, 0, 0, 0,
		4, 0, 0, 0, 0,
		16, 8, 2, 0, 0,
		32, 64, 64, 0, 0
	};
	CHECK(rows_are(board, down));

	// A new game of 5 x 5 has two tiles of 2 or 4.
	Board fresh(5, 42);
	CHECK(fresh.Size() == 5);
	CHECK(fresh.CountTiles() == 2);
	CHECK(fresh.Score() == 0);
	for (int32_t y = 0; y < 5; y++) {
		for (int32_t x = 0; x < 5; x++) {
			int32_t value = fresh.ValueAt(x, y);
			CHECK(value == 0 || value == 2 || value == 4);
		}
	}
	// A full 5 x 5 board fills up to 25 tiles.
	for (int32_t i = 0; i < 23; i++)
		CHECK(fresh.AddTile());
	CHECK(fresh.CountTiles() == 25);
	CHECK(!fresh.AddTile());
}


static void
test_restore_checks()
{
	Board board;
	const int32_t bad[16] = { 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	CHECK(!board.Restore(4, bad, 0, false, false));
	const int32_t one[16] = { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	CHECK(!board.Restore(4, one, 0, false, false));
	CHECK(!board.Restore(6, bad, 0, false, false));
	CHECK(!board.Restore(4, bad, -1, false, false));
	CHECK(board.Size() == 4);
}


static void
test_spawn_values()
{
	// Nine in ten new tiles are a 2, the rest a 4; never anything else.
	Board board(4, 12345);
	int32_t twos = 0;
	int32_t fours = 0;
	for (int32_t round = 0; round < 2000; round++) {
		board.NewGame(4);
		for (int32_t y = 0; y < 4; y++) {
			for (int32_t x = 0; x < 4; x++) {
				int32_t value = board.ValueAt(x, y);
				if (value == 2)
					twos++;
				else if (value == 4)
					fours++;
				else
					CHECK(value == 0);
			}
		}
	}
	CHECK(twos + fours == 4000);
	CHECK(fours > 200 && fours < 700);
}


// The steps of R5's display scale.
static const float kScales[] = { 1, 1.25f, 1.5f, 1.75f, 2, 2.5f, 3 };
static const int32_t kAtlasSize = 1024;


static Quad
make_test_quad(QuadKind kind, float left, float top, float width,
	float height, float radius, float param)
{
	Quad quad = {};
	quad.rect[0] = left;
	quad.rect[1] = top;
	quad.rect[2] = width;
	quad.rect[3] = height;
	quad.color[3] = 1;
	quad.shape[0] = radius;
	quad.shape[1] = kind;
	quad.shape[3] = param;
	return quad;
}


// A picture of `pixels` square at (1, 1) in the atlas, centred on a place.
static Quad
make_test_picture(float cx, float cy, int32_t pixels, float scale)
{
	float side = pixels / scale;
	Quad quad = make_test_quad(kQuadImage, cx - side / 2, cy - side / 2,
		side, side, 0, 0);
	quad.uv[0] = quad.uv[1] = 1.0f / kAtlasSize;
	quad.uv[2] = quad.uv[3] = (float)(1 + pixels) / kAtlasSize;
	return quad;
}


static void
test_board_scale()
{
	// A view of any size and place, with its edges on whole pixels as
	// app_server puts them.
	for (float scale : kScales) {
		for (int32_t size = 240; size < 1100; size += 7) {
			for (int32_t left = 0; left < 9; left++) {
				uint32_t width = (uint32_t)(floorf((left + size) * scale
					+ 0.5f) - floorf(left * scale + 0.5f));
				uint32_t height = (uint32_t)floorf((size + 3) * scale + 0.5f);
				CHECK(board_scale(width, height, size, size + 3, 0) == scale);
			}
		}
	}
	// The surface still has the size from before a resize, or none yet: the
	// scale stays what it was.
	CHECK(board_scale(550, 550, 600, 600, 1.25f) == 1.25f);
	CHECK(board_scale(550, 700, 440, 440, 1.5f) == 1.5f);
	CHECK(board_scale(300, 300, 440, 440, 2) == 2);
	CHECK(board_scale(0, 0, 440, 440, 1) == 1);
	CHECK(board_scale(440, 440, 0, 0, 1) == 1);
}


static void
test_scale_quads()
{
	std::vector<Quad> units;
	units.push_back(make_test_quad(kQuadFill, 0, 0, 439, 439, 8, 0));
	units.push_back(make_test_quad(kQuadGlass, 8, 8, 99.75f, 99.75f, 6, 1));
	units.push_back(make_test_quad(kQuadShadow, 8, 9.5f, 99.75f, 99.75f, 6,
		2));
	units.push_back(make_test_quad(kQuadRing, 7, 7, 102, 102, 7, 3));
	units.push_back(make_test_quad(kQuadGlow, 8, 8, 100, 100, 6, 10));
	units.push_back(make_test_quad(kQuadStreak, 8, 8, 400, 100, 6, 0));
	units.back().uv[0] = 0.3f;
	units.back().uv[2] = 0.4f;
	units.push_back(make_test_picture(57.875f, 57.875f, 37, 1));

	// 100 %: not one byte changes.
	std::vector<Quad> quads(units);
	scale_quads(quads, 1, kAtlasSize);
	CHECK(memcmp(quads.data(), units.data(), units.size() * sizeof(Quad))
		== 0);

	for (float scale : kScales) {
		if (scale == 1)
			continue;
		quads = units;
		quads.back() = make_test_picture(57.875f, 57.875f, 37, scale);
		scale_quads(quads, scale, kAtlasSize);
		for (size_t i = 0; i + 1 < quads.size(); i++) {
			for (int32_t j = 0; j < 4; j++) {
				CHECK(quads[i].rect[j] == units[i].rect[j] * scale);
				CHECK(quads[i].color[j] == units[i].color[j]);
			}
			CHECK(quads[i].shape[0] == units[i].shape[0] * scale);
			CHECK(quads[i].shape[1] == units[i].shape[1]);
		}
		// The board fills its surface.
		CHECK(quads[0].rect[2] == 439 * scale);
		// The strength of the light edge is no length; its width is.
		CHECK(quads[1].shape[3] == 1 && quads[1].uv[0] == scale);
		CHECK(quads[2].shape[3] == 2 * scale);
		CHECK(quads[3].shape[3] == 3 * scale);
		CHECK(quads[4].shape[3] == 10 * scale);
		// The band of light is a share of the row.
		CHECK(quads[5].uv[0] == 0.3f && quads[5].uv[2] == 0.4f);

		// A picture has its own pixels, on whole pixels, less than one
		// pixel from its place.
		const Quad& picture = quads.back();
		CHECK(picture.rect[2] == 37 && picture.rect[3] == 37);
		CHECK(picture.rect[0] == floorf(picture.rect[0]));
		CHECK(picture.rect[1] == floorf(picture.rect[1]));
		CHECK(fabsf(picture.rect[0] + 18.5f - 57.875f * scale) < 1);

		// One that swells, narrows or turns goes where it is.
		quads.assign(2, make_test_picture(57.875f, 57.875f, 37, scale));
		quads[0].rect[2] *= 1.06f;
		quads[1].shape[2] = 0.05f;
		float width = quads[0].rect[2];
		float left = quads[1].rect[0];
		scale_quads(quads, scale, kAtlasSize);
		CHECK(quads[0].rect[2] == width * scale);
		CHECK(quads[1].rect[0] == left * scale);
	}
}


int
main()
{
	test_four_directions();
	test_no_double_merge();
	test_no_move();
	test_game_over();
	test_win();
	test_undo();
	test_five_by_five();
	test_restore_checks();
	test_spawn_values();
	test_board_scale();
	test_scale_quads();
	if (sFailures != 0) {
		printf("doubles_rules_test: %d failures\n", sFailures);
		return 1;
	}
	printf("doubles_rules_test: ok\n");
	return 0;
}
