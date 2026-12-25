/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the rules of Lights Off, and of every puzzle in the packs.
 * tests/run.sh builds and runs it.
 */


#include "LightGame.cpp"
	// one file, as scripts/quality/host-tests.py builds its tests

#include <set>
#include <stdio.h>


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


static void
test_press()
{
	// The middle, a corner and an edge of a field of 3 by 3.
	CHECK(Puzzles::press_mask(3, 4) == 0272);
	CHECK(Puzzles::press_mask(3, 0) == 013);
	CHECK(Puzzles::press_mask(3, 5) == 0464);
	// The last light of the largest field, in the highest bit.
	CHECK(Puzzles::press_mask(8, 63)
		== ((uint64_t)1 << 63 | (uint64_t)1 << 62 | (uint64_t)1 << 55));

	LightGame game;
	game.Start(5, 021);
	CHECK(!game.IsSolved());
	CHECK(game.IsOn(0) && game.IsOn(4) && !game.IsOn(1));
	CHECK(!game.IsOn(-1) && !game.IsOn(25));
	CHECK(!game.Press(-1) && !game.Press(25) && game.Moves() == 0);
}


static void
test_moves()
{
	LightGame game;
	const uint64_t start = Puzzles::pack_lights(0, 0);
	game.Start(5, start);
	CHECK(!game.Undo() && !game.Redo() && !game.Restart()
		&& !game.Restore());
	CHECK(game.Press(3) && game.Press(8) && game.Press(12));
	const uint64_t lights = game.Lights();
	CHECK(game.Moves() == 3);

	// The last light again takes the move back, and it can come again.
	CHECK(game.Press(12) && game.Moves() == 2 && game.CanRedo());
	CHECK(game.Redo() && game.Lights() == lights);
	CHECK(game.Restart() && game.Lights() == start && game.Moves() == 0);
	CHECK(game.Restore() && game.Lights() == lights && game.Moves() == 3);

	// A new move after going back forgets the moves after it.
	CHECK(game.Undo() && game.Press(20) && !game.CanRedo());
	CHECK(game.AllMoves().size() == 3 && game.AllMoves()[2] == 20);

	// Nothing can be pressed in a solved puzzle.
	game.Start(3, Puzzles::press_mask(3, 4));
	CHECK(game.Press(4) && game.IsSolved() && game.Moves() == 1);
	CHECK(!game.Press(4) && !game.Press(0) && game.IsSolved());
}


static void
test_restore()
{
	LightGame game;
	game.Start(4, 0x1c7);
	game.Press(1);
	game.Press(15);
	game.Press(6);
	game.Undo();
	LightGame copy;
	const std::vector<uint8_t> moves = game.AllMoves();
	CHECK(copy.Restore(4, game.StartLights(), moves.data(), moves.size(),
		game.Moves()));
	CHECK(copy.Lights() == game.Lights() && copy.Moves() == 2
		&& copy.CanRedo());

	// A damaged file changes nothing.
	const uint8_t bad[] = { 1, 16 };
	CHECK(!copy.Restore(4, 0x1c7, bad, 2, 2));
	CHECK(!copy.Restore(4, 0x1c7, bad, 1, 2));
	CHECK(!copy.Restore(4, 0x1c7, bad, 1, -1));
	CHECK(!copy.Restore(2, 0x7, bad, 1, 1));
	CHECK(!copy.Restore(9, 0x7, bad, 1, 1));
	CHECK(!copy.Restore(4, 0x10000, bad, 1, 1));
	CHECK(!copy.Restore(4, 0, bad, 0, 0));
	CHECK(copy.Lights() == game.Lights() && copy.Moves() == 2);
}


static void
test_packs()
{
	int count = 0;
	for (int pack = 0; pack < Puzzles::kPackCount; pack++) {
		CHECK(Puzzles::pack_key(pack) != NULL);
		std::set<uint64_t> seen;
		for (int level = 0; level < Puzzles::pack_size(pack); level++) {
			const uint64_t lights = Puzzles::pack_lights(pack, level);
			CHECK(lights != 0 && lights >> 25 == 0);
			CHECK(Puzzles::fewest_moves(5, lights)
				== Puzzles::pack_moves(pack, level));
			CHECK(seen.insert(lights).second);
				// 36 puzzles of 1.1's pack of seven moves were in it twice
			count++;
		}
	}
	CHECK(count == 1050);
	// After the last level of a pack 1.1 went on to one that is not there.
	CHECK(Puzzles::pack_size(0) == 50 && Puzzles::pack_lights(0, 50) == 0
		&& Puzzles::pack_moves(0, 50) == 0);
	CHECK(Puzzles::pack_key(Puzzles::kPackCount) == NULL
		&& Puzzles::pack_size(-1) == 0 && Puzzles::pack_lights(-1, 0) == 0);
}


static void
test_random()
{
	CHECK(Puzzles::fewest_moves(5, 1) == -1);
		// one light alone cannot be turned off on a side of 5
	CHECK(Puzzles::fewest_moves(5, 0) == 0);
	CHECK(Puzzles::fewest_moves(4, 0x10000) == -1);
	CHECK(Puzzles::random_levels(2) == 0 && Puzzles::random_levels(9) == 0);
	for (int side = LightGame::kMinSide; side <= LightGame::kMaxSide;
			side++) {
		for (int moves = 1; moves <= Puzzles::random_levels(side); moves++) {
			for (int seed = 0; seed < 20; seed++) {
				const uint64_t lights = Puzzles::random_puzzle(side, moves,
					seed * 977);
				CHECK(Puzzles::fewest_moves(side, lights) == moves);
				CHECK(lights == Puzzles::random_puzzle(side, moves,
					seed * 977));
			}
		}
	}
	// A level that is not there becomes the nearest one.
	CHECK(Puzzles::fewest_moves(4, Puzzles::random_puzzle(4, 99, 1)) == 7);
	CHECK(Puzzles::fewest_moves(3, Puzzles::random_puzzle(1, 0, 1)) == 1);
}


int
main()
{
	test_press();
	test_moves();
	test_restore();
	test_packs();
	test_random();
	if (sFailures != 0) {
		fprintf(stderr, "light_game_test: %d failed\n", sFailures);
		return 1;
	}
	printf("light_game_test: ok\n");
	return 0;
}
