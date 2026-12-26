/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of BeMines' rules, one case for each fault of 1.2.1 that was
 * in them. tests/run.sh builds and runs it.
 */


#include "MineGame.cpp"
	// one file, as scripts/quality/host-tests.py builds its tests

#include <stdio.h>


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


static int
count_mines(const MineGame& game)
{
	int count = 0;
	for (int y = 0; y < game.Height(); y++) {
		for (int x = 0; x < game.Width(); x++)
			count += game.IsMine(x, y) ? 1 : 0;
	}
	return count;
}


static void
restore(MineGame& game, int width, int height, const char* tiles)
{
	// '*' a closed mine, 'F' a mine with a flag, 'x' a wrong flag, 'o'
	// open, '.' closed
	std::vector<uint8_t> bytes;
	for (const char* c = tiles; *c != '\0'; c++) {
		switch (*c) {
			case '*': bytes.push_back(0x80 | kTileClosed); break;
			case 'F': bytes.push_back(0x80 | kTileFlagged); break;
			case 'x': bytes.push_back(kTileFlagged); break;
			case 'o': bytes.push_back(kTileOpen); break;
			default: bytes.push_back(kTileClosed); break;
		}
	}
	CHECK(game.Restore(width, height, bytes.data(), bytes.size(), false));
}


int
main()
{
	MineGame game;

	// The first tile has no mine, whatever the seed, and the number of
	// mines is right.
	for (uint32_t seed = 0; seed < 2000; seed++) {
		game.Start(8, 8, 10, seed);
		CHECK(game.Open(seed % 8, seed / 8 % 8));
		CHECK(!game.IsLost());
		CHECK(count_mines(game) == 10);
	}

	// As many mines as tiles, or more: it ends, and the first click wins.
	game.Start(2, 2, 400, 3);
	CHECK(game.MineCount() == 3);
	CHECK(game.Open(1, 1));
	CHECK(game.IsWon());
	game.Start(1, 500, 0, 3);
	CHECK(game.Width() == MineGame::kMinSide);
	CHECK(game.Height() == MineGame::kMaxSide);
	CHECK(game.MineCount() == 1);

	// Outside the field nothing happens.
	game.Start(8, 8, 10, 5);
	CHECK(!game.Open(-1, 0) && !game.Open(8, 0) && !game.Open(0, 8));
	CHECK(!game.Mark(8, 8) && !game.Sonar(-1, -1) && !game.IsStarted());

	// A large field with one mine opens in one click.
	game.Start(80, 80, 1, 9);
	CHECK(game.Open(40, 40));
	CHECK(!game.IsLost());

	// Sonar in each corner and on each side stays in the field and shows
	// the row below, also from the top row.
	const int kPlaces[][3] = { { 0, 0, 4 }, { 4, 0, 6 }, { 7, 0, 4 },
		{ 0, 4, 6 }, { 4, 4, 9 }, { 7, 4, 6 }, { 0, 7, 4 }, { 4, 7, 6 },
		{ 7, 7, 4 } };
	for (size_t i = 0; i < sizeof(kPlaces) / sizeof(kPlaces[0]); i++) {
		game.Start(8, 8, 10, 100 + i);
		CHECK(game.Sonar(kPlaces[i][0], kPlaces[i][1]));
		int shown = 0;
		for (int y = 0; y < 8; y++) {
			for (int x = 0; x < 8; x++) {
				TileState state = game.StateAt(x, y);
				if (state != kTileClosed)
					shown++;
				if (state == kTileFlagged)
					CHECK(game.IsMine(x, y));
			}
		}
		CHECK(shown == kPlaces[i][2]);
		CHECK(game.UsedSonar() && !game.IsLost());
		CHECK(!game.Sonar(kPlaces[i][0], kPlaces[i][1]));
	}

	// The marks go round, and a marked tile does not open.
	game.Start(8, 8, 10, 11);
	CHECK(game.Mark(3, 3) && game.StateAt(3, 3) == kTileFlagged);
	CHECK(game.CountFlags() == 1 && !game.Open(3, 3));
	CHECK(game.Mark(3, 3) && game.StateAt(3, 3) == kTileQuestion);
	CHECK(!game.Open(3, 3));
	CHECK(game.Mark(3, 3) && game.StateAt(3, 3) == kTileClosed);

	// Around a number: only with as many flags, and a wrong flag loses.
	restore(game, 3, 3, "F..o.....");
	CHECK(game.OpenAround(0, 1));
	CHECK(game.IsWon());
	restore(game, 3, 3, "*..o.....");
	CHECK(!game.OpenAround(0, 1) && !game.IsOver());
	restore(game, 3, 3, "*x.o.....");
	CHECK(game.OpenAround(0, 1));
	CHECK(game.IsLost() && game.StateAt(0, 0) == kTileHit);
	CHECK(!game.Open(2, 2) && !game.Mark(2, 2) && !game.Sonar(2, 2));
		// nothing more after the end

	// Winning puts a flag on every mine.
	restore(game, 3, 1 + 1, "*.oooo");
	CHECK(game.Open(1, 0));
	CHECK(game.IsWon() && game.StateAt(0, 0) == kTileFlagged);

	// Saved and picked up again.
	game.Start(16, 16, 40, 21);
	CHECK(game.Open(8, 8));
	game.Mark(0, 0);
	std::vector<uint8_t> tiles;
	game.Save(tiles);
	MineGame again;
	CHECK(again.Restore(16, 16, tiles.data(), tiles.size(), true));
	CHECK(again.UsedSonar() && again.IsStarted());
	for (int y = 0; y < 16; y++) {
		for (int x = 0; x < 16; x++) {
			CHECK(again.StateAt(x, y) == game.StateAt(x, y));
			CHECK(again.IsMine(x, y) == game.IsMine(x, y));
		}
	}
	// Damaged bytes are not a game.
	CHECK(!again.Restore(16, 16, tiles.data(), tiles.size() - 1, false));
	CHECK(!again.Restore(1, 256, tiles.data(), tiles.size(), false));
	tiles[5] = 0x7f;
	CHECK(!again.Restore(16, 16, tiles.data(), tiles.size(), false));
	CHECK(again.StateAt(8, 8) == game.StateAt(8, 8));

	if (sFailures == 0)
		printf("mine_game_test: ok\n");
	return sFailures == 0 ? 0 : 1;
}
