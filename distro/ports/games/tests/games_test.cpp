/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of the seven games, on the build computer.
 */


#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>

#include "../flood/FloodGame.cpp"
#include "../hexvexed/HexGame.cpp"
#include "../nonogram/NonogramGame.cpp"
#include "../peggy/PeggyGame.cpp"
#include "../rockfall/RockWorld.cpp"
#include "../snake/SnakeGame.cpp"
#include "../untangle/UntangleGame.cpp"


#define CHECK(what) \
	do { \
		if (!(what)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #what); \
			exit(1); \
		} \
	} while (0)


static void
test_flood()
{
	FloodGame game;
	CHECK(!game.Start(2, "0121"));
	CHECK(!game.Start(2, "012,3"));
	CHECK(!game.Start(2, "0191,3"));
	CHECK(game.Start(3, "011222010,3"));
	CHECK(game.CountFlooded() == 1);
	CHECK(!game.Fill(0));
	CHECK(game.Fill(1));
	CHECK(game.CountFlooded() == 3 && game.Moves() == 1);
	CHECK(game.Fill(2) && game.CountFlooded() == 6 && game.Fills() == "12");
	CHECK(game.Undo() && game.CountFlooded() == 3 && game.CanRedo());
	CHECK(game.Redo() && game.CountFlooded() == 6);
	CHECK(game.Fill(0) && !game.IsSolved() && game.IsLost());
	CHECK(!game.Fill(1));
	CHECK(game.Undo() && !game.IsLost());
	CHECK(game.Restart() && game.Moves() == 0 && !game.CanUndo());

	CHECK(game.Start(2, "0111,1") && game.Fill(1));
	CHECK(game.IsSolved() && !game.IsLost());
}


static void
test_untangle()
{
	UntangleGame game;
	CHECK(!game.Start(4, "0-4"));
	CHECK(!game.Start(4, "0-1;2-3"));
	CHECK(!game.Start(4, "1-1"));
	CHECK(game.Start(4, "0-2,1-3"));
	CHECK(game.Crossings() == 1);
	// Point 0 is at the top, 1 at the right: 1 moves over to the left.
	const UntangleGame::Place left = { 1000, 1000 };
	CHECK(game.Move(1, left) && game.IsSolved());
	CHECK(game.Undo() && !game.IsSolved() && game.Redo()
		&& game.IsSolved());

	// Touching counts, and so do two lines that lie on each other.
	CHECK(game.Start(4, "0-1,0-2"));
	std::vector<UntangleGame::Place> places(4);
	const UntangleGame::Place line[4] = { { 0, 0 }, { 100, 100 },
		{ 200, 200 }, { 5, 9 } };
	std::copy(line, line + 4, places.begin());
	CHECK(game.SetPlaces(places) && game.Crossings() == 1);
	places[2].y = 201;
	CHECK(game.SetPlaces(places) && game.IsSolved());
	CHECK(game.Start(4, "0-1,2-3"));
	const UntangleGame::Place touch[4] = { { 0, 0 }, { 100, 0 }, { 50, 0 },
		{ 50, 80 } };
	std::copy(touch, touch + 4, places.begin());
	CHECK(game.SetPlaces(places) && game.Crossings() == 1);
	places[0].x = -1;
	CHECK(!game.SetPlaces(places));
}


static void
test_nonogram()
{
	// ##.
	// .#.
	// #.#
	NonogramGame game;
	CHECK(!game.Start(3, "1.1/2/1/2/1"));
	CHECK(!game.Start(3, "1.1/2/1/2/1/2.1"));
	CHECK(game.Start(3, "1.1/2/1/2/1/1.1"));
	CHECK(game.MostNumbers(false) == 2 && game.MostNumbers(true) == 2);
	CHECK(!game.IsSolved() && !game.IsLineDone(0));
	game.Begin();
	game.Set(0, NonogramGame::kFull);
	game.Set(1, NonogramGame::kFull);
	game.Set(2, NonogramGame::kCross);
	CHECK(game.IsLineDone(3) && !game.IsSolved());
	CHECK(game.End() && game.CanUndo());
	game.Begin();
	CHECK(!game.End());
	game.Begin();
	game.Set(4, NonogramGame::kFull);
	game.Set(6, NonogramGame::kFull);
	game.Set(8, NonogramGame::kFull);
	CHECK(game.End() && game.IsSolved());
	CHECK(game.Undo() && !game.IsSolved() && game.Redo());
	CHECK(game.Restart() && game.At(0) == NonogramGame::kOpen);
	// A line without a number is done when nothing is full.
	CHECK(game.Start(2, "/2/1/1") && game.IsLineDone(0));
}


static PeggyGame::Answer
answer(const char* hidden, const char* pegs)
{
	int8_t code[4];
	int8_t row[PeggyGame::kTurns * 4];
	memset(row, PeggyGame::kEmpty, sizeof(row));
	for (int i = 0; i < 4; i++) {
		code[i] = hidden[i] - '0';
		row[i] = pegs[i] - '0';
	}
	PeggyGame game;
	CHECK(game.Restore(code, row, 0));
	CHECK(game.Check());
	return game.AnswerFor(0);
}


static void
test_peggy()
{
	PeggyGame::Answer found = answer("0123", "0123");
	CHECK(found.right == 4 && found.elsewhere == 0);
	found = answer("0123", "3210");
	CHECK(found.right == 0 && found.elsewhere == 4);
	// A color counts as often as it is hidden.
	found = answer("0012", "0001");
	CHECK(found.right == 2 && found.elsewhere == 1);
	found = answer("0011", "2200");
	CHECK(found.right == 0 && found.elsewhere == 2);
	found = answer("0123", "4444");
	CHECK(found.right == 0 && found.elsewhere == 0);

	PeggyGame game;
	game.Start(7);
	CHECK(!game.Check() && !game.IsRowFull());
	for (int turn = 0; turn < PeggyGame::kTurns; turn++) {
		CHECK(!game.IsOver() && game.Turn() == turn);
		const int wrong = (game.HiddenAt(0) + 1) % PeggyGame::kColors;
		for (int i = 0; i < 4; i++)
			CHECK(game.AddPeg(wrong) == i);
		CHECK(game.AddPeg(wrong) == -1);
		CHECK(game.SwapPegs(0, 3) && game.Check());
	}
	CHECK(game.IsLost() && !game.IsWon() && !game.SetPeg(0, 1));

	game.Start(8);
	for (int i = 0; i < 4; i++)
		CHECK(game.SetPeg(i, game.HiddenAt(i)));
	CHECK(game.Check() && game.IsWon() && game.Turn() == 1);
	int seen = 0;
	for (int seed = 0; seed < 200; seed++) {
		game.Start(seed);
		seen |= 1 << game.HiddenAt(seed % 4);
	}
	CHECK(seen == (1 << PeggyGame::kColors) - 1);
}


static bool
solve(HexGame& game, int place)
{
	const int count = game.CountTiles();
	if (place == count)
		return game.IsSolved();
	for (int i = count; i < 2 * count; i++) {
		if (!game.Move(i, place))
			continue;
		if (solve(game, place + 1))
			return true;
		CHECK(game.Undo());
	}
	return false;
}


static void
test_hexvexed()
{
	HexGame game;
	for (int side = HexGame::kMinSide; side <= HexGame::kMaxSide; side++) {
		game.Start(side, 10, side);
		for (int i = 0; i < game.CountTiles(); i++) {
			for (int j = 0; j < HexGame::kSides; j++) {
				const int beside = game.Beside(i, j);
				CHECK(beside < 0
					|| game.Beside(beside, (j + 3) % 6) == i);
			}
		}
	}
	for (int seed = 1; seed < 30; seed++) {
		game.Start(3 + seed % 2, seed % 3 == 0 ? 16 : 10, seed);
		CHECK(game.CountPlaced() == 0 && game.FreeLoosePlace() == -1);
		CHECK(solve(game, 0));
	}

	// Saved and read again, also with a tile in the wrong place.
	const int count = game.CountTiles();
	std::vector<int8_t> numbers;
	for (int i = 0; i < count; i++) {
		numbers.insert(numbers.end(), game.TileOf(i).numbers,
			game.TileOf(i).numbers + 6);
	}
	std::vector<int8_t> places = game.Places();
	HexGame other;
	CHECK(other.Restore(game.Side(), game.Base(), numbers.data(),
		numbers.size(), places.data(), places.size()));
	CHECK(other.IsSolved() && other.CanUndo());
	CHECK(other.Restart() && other.CountPlaced() == 0);
	std::swap(places[0], places[1]);
	CHECK(!other.Restore(game.Side(), game.Base(), numbers.data(),
		numbers.size(), places.data(), places.size()));
	places[0] = places[1];
	CHECK(!other.Restore(game.Side(), game.Base(), numbers.data(),
		numbers.size(), places.data(), places.size()));
}


static void
test_snake()
{
	SnakeGame game;
	game.Start(3);
	CHECK(game.Cells().size() == 3);
	CHECK(!game.Turn(SnakeGame::kLeft) && !game.Turn(SnakeGame::kRight));
	// Two quick turns both count.
	CHECK(game.Turn(SnakeGame::kUp) && game.Turn(SnakeGame::kLeft));
	CHECK(!game.Turn(SnakeGame::kRight));
	game.Step();
	CHECK(game.Heading() == SnakeGame::kUp);
	game.Step();
	CHECK(game.Heading() == SnakeGame::kLeft);
	// Off one side and back on the other.
	const SnakeGame::Cell corner = { 0, 0 };
	CHECK(SnakeGame::Beside(corner, SnakeGame::kLeft).x == 15);
	CHECK(SnakeGame::Beside(corner, SnakeGame::kUp).y == 9);

	// Goes over every square of the field until it is full: along row 0,
	// and through the rows 1 to 9 by column.
	int longest = 0;
	for (int seed = 0; seed < 20; seed++) {
		game.Start(seed);
		SnakeGame::Event event = SnakeGame::kMoved;
		for (int step = 0; step < 200000 && !game.IsOver(); step++) {
			const SnakeGame::Cell head = game.Cells().back();
			SnakeGame::Direction next;
			if (head.y == 0)
				next = head.x == 0 ? SnakeGame::kDown : SnakeGame::kLeft;
			else if (head.x % 2 == 0) {
				next = head.y < 9 ? SnakeGame::kDown : SnakeGame::kRight;
			} else if (head.x == 15)
				next = SnakeGame::kUp;
			else
				next = head.y > 1 ? SnakeGame::kUp : SnakeGame::kRight;
			game.Turn(next);
			event = game.Step();
			CHECK(game.Cells().size() == (size_t)game.Eggs() + 3);
		}
		CHECK(game.IsOver());
		if (event == SnakeGame::kFilled)
			CHECK(game.Cells().size() == 160);
		longest = std::max(longest, game.Eggs());
	}
	CHECK(longest == 157);
}


static void
test_rockfall()
{
	RockWorld world;
	RockWorld::Input input = {};
	// A window of another shape: the ship stays in the middle.
	world.Start(480, 1);
	world.SetWidth(700);
	CHECK(world.ShipPlace().x > 349 && world.ShipPlace().x < 351);
	uint32_t all = 0;
	int best = 0;
	for (int seed = 1; seed < 12; seed++) {
		world.Start(480, seed);
		CHECK(world.Rocks().size() == 4 && world.Ships() == 3);
		int points = 0;
		for (int i = 0; i < 120 * 600 && !world.IsOver(); i++) {
			// Turns around and fires all the time.
			input.turn = 0.35f;
			input.push = i % 900 < 30 ? 1 : 0;
			input.fire = true;
			if (i % 5000 == 0)
				world.SetWidth(i % 10000 == 0 ? 640 : 420);
			const uint32_t events = world.Step(1 / 120.0f, input);
			all |= events;
			CHECK(((events & RockWorld::kRockBroke) != 0)
				== (world.Points() > points));
			points = world.Points();
			CHECK(world.Shots().size() <= RockWorld::kMaxShots);
			for (size_t j = 0; j < world.Rocks().size(); j++) {
				const RockWorld::Rock& rock = world.Rocks()[j];
				const float radius = RockWorld::RadiusOf(rock);
				CHECK(rock.place.x >= -radius - 1
					&& rock.place.x <= world.Width() + radius + 1);
				CHECK(rock.place.y >= -radius - 1
					&& rock.place.y <= RockWorld::kHeight + radius + 1);
			}
		}
		CHECK(world.IsOver() && world.Ships() == 0);
		best = std::max(best, world.Wave());
	}
	CHECK(best > 1);
	CHECK((all & RockWorld::kWaveDone) != 0);
	CHECK((all & RockWorld::kShipLost) != 0);
	CHECK(world.Step(0.01f, input) == 0);
}


int
main()
{
	test_flood();
	test_untangle();
	test_nonogram();
	test_peggy();
	test_hexvexed();
	test_snake();
	test_rockfall();
	printf("games_test: ok\n");
	return 0;
}
