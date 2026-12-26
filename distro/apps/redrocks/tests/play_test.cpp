/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tests of the game of Red Rocks: how Keen moves, the things, the
 * creatures, the map, the whole way from the title to the end. The levels
 * are made up here.
 */


#include <algorithm>
#include <functional>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>

#include "Creatures.h"
#include "MadeUpFiles.h"
#include "Session.h"
#include "Shots.h"
#include "TouchPad.h"


static GameData sData;


struct SoundList : public SoundSink {
	std::vector<int>	list;

	virtual void PlaySound(int number) { list.push_back(number); }
	int Count(int number) const
	{
		return (int)std::count(list.begin(), list.end(), number);
	}
};


// A level that is being played, with a room of our own.
struct Play {
	Level						saved;
	int							number;
	Progress					game;
	SoundList					sounds;
	std::unique_ptr<class Stage> stage;
	Input						input;

	Play(const Level& level, int levelNumber = 1)
		:
		saved(sData.levels[levelNumber - 1]),
		number(levelNumber)
	{
		sData.levels[number - 1] = level;
		Start();
	}

	~Play() { sData.levels[number - 1] = saved; }

	void Start(uint32_t seed = 1)
	{
		stage.reset(new class Stage(sData, number, game, sounds, seed));
	}

	void Run(int updates)
	{
		for (int i = 0; i < updates; i++)
			stage->Update(input, kTicksPerUpdate);
	}

	bool RunUntil(const std::function<bool()>& done, int updates = 2000)
	{
		for (int i = 0; i < updates; i++) {
			if (done())
				return true;
			Run(1);
		}
		return done();
	}

	const Body& Keen() const { return stage->Keen().Place(); }
	int Column() const { return square_of(Keen().x); }
	double PixelY() const { return Keen().y / (double)kPixel; }

	// Down to the floor, with no key held.
	void Settle()
	{
		input = Input();
		Run(30);
		sounds.list.clear();
	}
};


// The room is `width` wide, its floor at row 17, Keen in `column`.
static Level
room(int column = 5, int width = 40)
{
	Level level = make_room(width, 20);
	level.objects[15 * width + column] = kObjectStart;
	return level;
}


static void
put_object(Level& level, int column, int row, int object)
{
	level.objects[row * level.width + column] = (uint16_t)object;
}


// #pragma mark - Keen


static void
test_walking()
{
	Play play(room(5, 100));
	play.Settle();
	const double floor = play.PixelY();
	CHECK(fabs(floor - (17 * 16 - 24)) < 0.01);
	play.input.right = true;
	play.Run(30);
	int32_t before = play.Keen().x;
	play.Run(10);
	CHECK(fabs((play.Keen().x - before) / 2560.0 - 5.16) < 0.05);
	CHECK(play.sounds.Count(kSoundStep) > 0);
	CHECK(play.sounds.Count(kSoundOtherStep) > 0);
	play.input.right = false;
	play.Run(10);
	before = play.Keen().x;
	play.Run(5);
	CHECK(play.Keen().x == before && play.PixelY() == floor);
	// To the wall at the left.
	play.input.left = true;
	play.Run(200);
	CHECK(play.Keen().x == 2 * kTile);
	CHECK(play.sounds.Count(kSoundWall) > 0);
}


// How high he comes, in pixels, when `keys` says what is held.
static double
height_of(Play& play, const std::function<void(int, Input&)>& keys,
	int updates = 60)
{
	play.Settle();
	const double floor = play.PixelY();
	double top = floor;
	for (int i = 0; i < updates; i++) {
		play.input = Input();
		keys(i, play.input);
		play.Run(1);
		top = std::min(top, play.PixelY());
	}
	return floor - top;
}


static void
test_jumping()
{
	Play play(room());
	const double full = height_of(play, [](int i, Input& input) {
		input.jump = i < 10;
	});
	CHECK(fabs(full - 53) < 1);
	CHECK(play.sounds.Count(kSoundJump) == 1);
	CHECK(play.sounds.Count(kSoundLand) == 1);
	const double tap = height_of(play, [](int i, Input& input) {
		input.jump = i < 1;
	});
	CHECK(fabs(tap - 5) < 1);

	// Without the stick the key does nothing.
	const double without = height_of(play, [](int i, Input& input) {
		input.pogo = i == 0;
	});
	CHECK(without == 0);
	play.game.pogo = true;
	const double low = height_of(play, [](int i, Input& input) {
		input.pogo = i == 0;
	}, 36);
	CHECK(fabs(low - 45) < 1.5);
	play.Start();
	const double high = height_of(play, [](int i, Input& input) {
		input.pogo = i == 0;
		input.jump = i > 1;
	}, 45);
	CHECK(fabs(high - 69) < 1.5);
}


static void
test_floors()
{
	// Up through a platform, and down on it.
	Level level = room();
	for (int column = 2; column < 20; column++)
		level.SetTile(column, 14, kPlatform);
	Play platform(level);
	const double height = height_of(platform, [](int i, Input& input) {
		input.jump = i < 10;
	}, 80);
	CHECK(height > 47);
	CHECK(platform.Keen().area.bottom == 14 * kTile - 1);

	// Slippery: he does not stop by himself.
	level = room(5, 100);
	for (int column = 2; column < 98; column++)
		level.SetTile(column, 17, kSlipperyFloor);
	Play slippery(level);
	slippery.Settle();
	slippery.input.right = true;
	slippery.Run(10);
	slippery.input.right = false;
	slippery.Run(5);
	int32_t before = slippery.Keen().x;
	slippery.Run(10);
	CHECK(slippery.Keen().x == before + 10 * 6 * 120);

	// Sliding: always on, whatever is held.
	for (int column = 2; column < 98; column++)
		level.SetTile(column, 17, kSlidingFloor);
	Play sliding(level);
	sliding.Run(12);
	before = sliding.Keen().x;
	sliding.input.left = true;
	sliding.Run(10);
	CHECK(sliding.Keen().x == before + 10 * 6 * 180);

	// A ceiling stops him.
	level = room();
	for (int column = 2; column < 38; column++)
		level.SetTile(column, 13, kSolid);
	Play low(level);
	CHECK(height_of(low, [](int i, Input& input) { input.jump = i < 10; })
		== 24);
	CHECK(low.sounds.Count(kSoundCeiling) == 1);

	// Out of the level: the sound, and then the life.
	level = room();
	for (int column = 2; column < 38; column++) {
		for (int row = 17; row < 20; row++)
			level.SetTile(column, row, kTileEmpty);
	}
	Play hole(level);
	CHECK(hole.RunUntil([&]() {
		return hole.stage->Result() == kStageLost;
	}));
	CHECK(hole.sounds.Count(kSoundFall) >= 1);
	CHECK(hole.sounds.Count(kSoundDie) == 0);
}


static void
test_shooting()
{
	Play play(room(5, 28));
	play.Settle();
	play.input.jump = play.input.pogo = true;
	play.Run(20);
	CHECK(play.sounds.Count(kSoundNoShots) == 1);
	CHECK(play.stage->Actors().empty());
	play.input = Input();
	play.Run(10);
	play.game.shots = 2;
	play.input.shoot = true;
	play.Run(3);
	CHECK(play.game.shots == 1 && play.stage->Actors().size() == 1);
	const int32_t down = play.stage->Actors()[0]->Place().y - play.Keen().y;
	CHECK(down == 9 * kPixel);
	play.Run(60);
	CHECK(play.game.shots == 1 && play.sounds.Count(kSoundHit) == 1);
	CHECK(play.stage->Actors().empty());

	// Against a wall it hits at once.
	play.input = Input();
	play.input.left = true;
	play.Run(60);
	play.input = Input();
	play.Run(2);
	play.sounds.list.clear();
	play.input.shoot = true;
	play.Run(1);
	play.Run(1);
	CHECK(play.sounds.Count(kSoundShot) == 1);
	CHECK(play.sounds.Count(kSoundHit) == 1);

	// It starts where he is, to both sides.
	Play middle(room(12, 28));
	middle.Settle();
	for (const int direction : { -1, 1 }) {
		Shot::Fire(*middle.stage, middle.Keen(), direction, 9 * kPixel, false);
		CHECK(middle.stage->Actors().back()->Place().x == middle.Keen().x);
	}

	// From the pogo stick on the ground: the speed is lost, and he walks.
	middle.game.pogo = true;
	middle.game.shots = 1;
	middle.input.pogo = true;
	middle.Run(1);
	middle.input = Input();
	middle.input.right = true;
	CHECK(middle.RunUntil([&]() { return middle.Keen().vx > 40; }));
	CHECK(middle.RunUntil([&]() {
		return middle.Keen().sprite == kSpritePogoRight + 1;
	}));
	middle.input = Input();
	middle.input.shoot = true;
	middle.Run(1);
	CHECK(middle.Keen().vx == 0);
	middle.input = Input();
	middle.Run(20);
	CHECK(middle.Keen().sprite == kSpriteWalkRight);
}


// #pragma mark - things


static void
test_things()
{
	Level level = room();
	const int things[] = { kPoints1000, kJoystick, kBattery, kVacuum,
		kEverclear, kRaygunTile, kPogoTile, kDarkPoints };
	for (int i = 0; i < 8; i++)
		level.SetTile(8 + 2 * i, 16, things[i]);
	Play play(level);
	play.input.right = true;
	play.Run(100);
	CHECK(play.game.score == 41100 && play.game.HasAllParts());
	CHECK(play.game.keens == 6 && play.sounds.Count(kSoundExtraKeen) == 2);
	CHECK(play.game.shots == 5 && play.game.pogo);
	CHECK(play.stage->World().Tile(8, 16) == kTileEmpty);
	CHECK(play.stage->World().Tile(22, 16) == kTileEmptyDark);

	// A part is lost only where it is found.
	play.stage->Finish(kStageLost);
	CHECK(play.game.HasAllParts());
	const int levels[] = { 4, 3, 8, 16 };
	for (int i = 0; i < kPartCount; i++) {
		Play other(room(), levels[i]);
		std::fill(other.game.parts, other.game.parts + kPartCount, true);
		other.stage->Finish(kStageLost);
		CHECK(!other.game.parts[i] && !other.game.HasAllParts());
		other.game.parts[i] = true;
		CHECK(other.game.HasAllParts());
	}
}


static void
test_doors()
{
	Level level = room();
	level.SetTile(12, 15, kYellowDoor);
	level.SetTile(12, 16, kYellowDoorLow);
	Play closed(level);
	closed.input.right = true;
	closed.Run(100);
	CHECK(closed.Keen().area.right == 12 * kTile - 1);

	level.SetTile(8, 16, kYellowKey);
	level.SetTile(20, 15, kYellowDoor);
	level.SetTile(20, 16, kYellowDoorLow);
	Play open(level);
	open.input.right = true;
	open.RunUntil([&]() { return open.stage->Keys()[0]; });
	CHECK(open.sounds.Count(kSoundKey) == 1);
	open.RunUntil([&]() { return open.sounds.Count(kSoundDoor) == 1; });
	CHECK(!open.stage->Keys()[0]);
	CHECK(open.stage->World().Tile(12, 15) == kTileEmpty);
	CHECK(open.stage->World().Tile(12, 16) == kTileEmpty);
	Canvas canvas;
	open.stage->Draw(canvas);
	open.Run(100);
	// The second door needs a key of its own.
	CHECK(open.Keen().area.right == 20 * kTile - 1);
}


static void
test_statue_and_ways_out()
{
	Level level = room();
	level.SetTile(8, 16, kStatueTile);
	for (const int number : { 2, 11 }) {
		Play play(level, number);
		play.input.right = true;
		CHECK(play.RunUntil([&]() { return play.stage->TakeMessage(); },
			60));
		CHECK(play.stage->World().Tile(8, 16)
			== (number == 11 ? kTileStatueDoneDark : kTileStatueDone));
		play.Run(60);
		CHECK(!play.stage->TakeMessage());
	}

	level = room();
	level.SetTile(12, 16, kExitTile);
	level.SetTile(12, 15, kExitTile);
	Play out(level);
	out.input.right = true;
	CHECK(out.RunUntil([&]() {
		return out.sounds.Count(kSoundLevelDone) == 1;
	}));
	const View view = out.stage->Seen();
	Canvas canvas;
	CHECK(out.RunUntil([&]() {
		out.stage->Draw(canvas);
		return out.stage->Result() == kStageDone;
	}));
	CHECK(out.Column() == 14 && out.stage->Seen().x == view.x);

	level.SetTile(12, 16, kSecretTile);
	level.SetTile(12, 15, kSecretTile);
	Play secret(level);
	secret.input.right = true;
	CHECK(secret.RunUntil([&]() {
		return secret.stage->Result() == kStageSecret;
	}));

	level.SetTile(12, 15, kTileEmpty);
	level.SetTile(12, 16, kSpikes);
	Play spikes(level);
	spikes.game.keens = 2;
	spikes.input.right = true;
	int updates = 0;
	CHECK(spikes.RunUntil([&]() {
		updates++;
		return spikes.stage->Result() != kStagePlaying;
	}));
	CHECK(spikes.stage->Result() == kStageLost);
	CHECK(spikes.sounds.Count(kSoundDie) == 1 && updates > 200 / 6);
}


// #pragma mark - creatures


static void
test_yorp()
{
	Level level = room(5);
	put_object(level, 12, 15, kObjectYorp);
	Play play(level);
	CHECK(play.RunUntil([&]() {
		return play.sounds.Count(kSoundPushed) > 0;
	}));
	CHECK(play.stage->Keen().IsInPlay());

	// He falls on it.
	level = room(10);
	put_object(level, 10, 15, kObjectYorp);
	put_object(level, 10, 15, kObjectYorp);
	level.objects[15 * 40 + 10] = kObjectYorp;
	put_object(level, 10, 8, kObjectStart);
	Play falls(level);
	falls.RunUntil([&]() { return falls.sounds.Count(kSoundStunned) > 0
		|| falls.sounds.Count(kSoundPushed) > 0
		|| falls.sounds.Count(kSoundLand) > 0; });
	CHECK(falls.sounds.Count(kSoundStunned) == 1);
	const Body& yorp = falls.stage->Actors()[0]->Place();
	falls.Run(2);
	CHECK(yorp.sprite == kSpriteYorpStunned
		|| yorp.sprite == kSpriteYorpStunned + 1);

	level = room(5);
	put_object(level, 12, 15, kObjectYorp);
	Play shot(level);
	shot.game.shots = 9;
	shot.Run(3);
	shot.input.shoot = true;
	CHECK(shot.RunUntil([&]() {
		return shot.sounds.Count(kSoundYorpDies) == 1;
	}, 40));
	shot.Run(20);
	CHECK(shot.stage->Actors()[0]->Place().sprite == kSpriteYorpDead + 1);
	CHECK(shot.sounds.Count(kSoundPushed) == 0);
}


static void
test_garg()
{
	Level level = room(5);
	put_object(level, 14, 15, kObjectGarg);
	Play play(level);
	CHECK(play.RunUntil([&]() {
		return play.stage->Result() == kStageLost;
	}));
	CHECK(play.sounds.Count(kSoundDie) == 1);

	// It charges at almost four times the speed when he stands as high.
	Play charge(level);
	charge.Run(16);
	const Body& garg = charge.stage->Actors()[0]->Place();
	const int32_t before = garg.x;
	charge.Run(3);
	CHECK(before - garg.x == 3 * 6 * 220);
}


static void
test_vorticon()
{
	for (const int number : { 1, 16 }) {
		Level level = room(5);
		put_object(level, 20, 15, kObjectVorticon);
		Play play(level, number);
		class Stage& stage = *play.stage;
		Actor& vorticon = *stage.Actors()[0];
		for (int i = 1; i < (number == 16 ? 105 : 4); i++) {
			CHECK(vorticon.Hit(stage, false));
			CHECK(play.sounds.Count(kSoundVorticonDies) == 0);
		}
		CHECK(vorticon.Hit(stage, false));
		CHECK(play.sounds.Count(kSoundVorticonDies) == 1);
		CHECK(!vorticon.Hit(stage, false));
		play.Run(1);
		CHECK(stage.BorderColour() == kColourCyan);
		play.Run(11);
		CHECK(stage.BorderColour() == kColourBrown);
		play.Run(60);
		CHECK(stage.BorderColour() == kColourBlack);
		CHECK(vorticon.Place().sprite == kSpriteVorticonDying + 5);
	}
}


static void
test_robots()
{
	// Between two edges, on a shelf.
	Level level = room(5);
	for (int column = 14; column < 20; column++)
		level.SetTile(column, 13, kSolid);
	put_object(level, 16, 11, kObjectButler);
	Play play(level);
	int least = 100;
	int most = 0;
	int turns = 0;
	for (int i = 0; i < 1000; i++) {
		play.Run(1);
		const Body& butler = play.stage->Actors()[0]->Place();
		least = std::min(least, square_of(butler.area.left));
		most = std::max(most, square_of(butler.area.right));
		turns += butler.sprite == kSpriteButlerTurn;
		if (i > 20)
			CHECK(butler.area.bottom == 13 * kTile - 1);
	}
	CHECK(least == 14 && most == 19 && turns > 10);
	CHECK(play.stage->Actors()[0]->Hit(*play.stage, false));
	play.Run(1);
	CHECK(play.stage->Actors().size() == 1);

	// The tank shoots him some time.
	level = room(5);
	put_object(level, 20, 15, kObjectTank);
	Play tank(level);
	CHECK(tank.RunUntil([&]() {
		return tank.sounds.Count(kSoundDie) == 1;
	}, 20000));
	CHECK(tank.sounds.Count(kSoundTankShot) > 0);
	// After a shot it turns round before it goes on.
	Play waiting(level);
	CHECK(waiting.RunUntil([&]() {
		return waiting.sounds.Count(kSoundTankShot) == 1;
	}, 20000));
	waiting.Run(8);
	for (int i = 0; i < 6; i++) {
		waiting.Run(1);
		const int sprite = waiting.stage->Actors()[0]->Place().sprite;
		CHECK(sprite == kSpriteTankTurn || sprite == kSpriteTankTurn + 1);
	}
	CHECK(!tank.stage->Actors()[0]->Hit(*tank.stage, true));
}


static void
test_ice()
{
	Level level = room(10);
	put_object(level, 10, 6, kObjectCannonDown);
	Play play(level);
	CHECK(play.RunUntil([&]() {
		return play.sounds.Count(kSoundFrozen) == 1;
	}));
	CHECK(play.sounds.Count(kSoundCannon) >= 1);
	CHECK(play.stage->Keen().IsInPlay());
	// A tank shot frees him and does not kill.
	play.stage->Keen().Shoot(*play.stage);
	play.Run(1);
	CHECK(play.stage->Keen().IsInPlay());
	play.stage->Keen().Shoot(*play.stage);
	CHECK(!play.stage->Keen().IsInPlay());

	// A block breaks in four, and they are gone after a while.
	level = room(5);
	put_object(level, 12, 14, kObjectCannonUpRight);
	Play breaks(level);
	CHECK(breaks.RunUntil([&]() {
		return breaks.sounds.Count(kSoundIceBreaks) == 1;
	}));
	int pieces = 0;
	for (const auto& actor : breaks.stage->Actors())
		pieces += actor->Place().sprite == kSpriteIcePiece;
	CHECK(pieces == 4);
	breaks.Run(11);
	pieces = 0;
	for (const auto& actor : breaks.stage->Actors())
		pieces += actor->Place().sprite == kSpriteIcePiece;
	CHECK(pieces == 0);
}


static void
test_stone()
{
	Level level = room(5);
	put_object(level, 3, 3, kObjectVorticon);
	put_object(level, 15, 4, kObjectVorticon);
	put_object(level, 16, 6, kObjectChain);
	put_object(level, 20, 14, kObjectVorticon);
	Play play(level, 16);
	class Stage& stage = *play.stage;
	CHECK(stage.Actors().size() == 4);
	Actor* second = stage.Actors()[1].get();
	CHECK(stage.Actors()[2]->Hit(stage, false));
	CHECK(play.sounds.Count(kSoundVorticonDies) == 1);
	CHECK(!second->Hit(stage, false));
	play.Run(30);
	CHECK(stage.World().Tile(12, 7) == kTileFallen);
	CHECK(stage.World().Tile(20, 10) == kTileFallen);
	CHECK(stage.World().Tile(12, 11) == 476);
	CHECK(stage.World().Tile(16, 11) == 477);
	CHECK(stage.World().Tile(20, 11) == 478);
	CHECK(stage.World().Tile(12, 12) == 489);
	CHECK(stage.World().Tile(20, 12) == 491);
	CHECK(stage.World().Tile(21, 11) == kTileEmpty);
}


static void
test_sleep_and_view()
{
	Level level = room(5, 200);
	put_object(level, 60, 15, kObjectYorp);
	Play play(level);
	CHECK(play.stage->Seen().x == 2 * kTile);
	const Body& yorp = play.stage->Actors()[0]->Place();
	const int32_t start = yorp.x;
	play.Run(100);
	CHECK(yorp.x == start && !play.stage->Actors()[0]->IsAwake());
	play.input.right = true;
	play.RunUntil([&]() { return play.stage->Actors()[0]->IsAwake(); });
	// 22 tiles from the edge of the view.
	CHECK(abs(square_of(start) - square_of(play.stage->Seen().x) - 22) <= 1);
	const int32_t place = play.Keen().x - play.stage->Seen().x;
	CHECK(abs(place - 11 * kTile) < 6 * kPixel);
}


// #pragma mark - the map


static void
test_map()
{
	Level map = make_room(60, 60);
	put_object(map, 6, 6, kObjectStart);
	put_object(map, 9, 6, 1);
	put_object(map, 13, 6, 0x8000 | 3);
	for (int i = 0; i < 4; i++)
		put_object(map, 20 + i % 2, 10 + i / 2, 0x8000 | 5);
	const Level saved = sData.map;
	sData.map = map;

	Progress game;
	SoundList sounds;
	std::unique_ptr<MapPlay> play(new MapPlay(sData, game, sounds));
	Input input;
	input.right = true;
	const int32_t before = play->Place().x;
	play->Update(input, 6);
	CHECK(play->Place().x == before + 4 * kPixel);
	for (int i = 0; i < 100; i++)
		play->Update(input, 6);
	// The way is closed at level 3, not at level 1.
	CHECK(play->Place().area.right == 13 * kTile - 1);
	CHECK(sounds.Count(kSoundMapBlocked) > 0);
	CHECK(sounds.Count(kSoundMapStep) > 0);
	CHECK(play->TakeLevel() == 0);
	input = Input();
	input.pogo = true;
	play->Update(input, 6);
	CHECK(play->TakeLevel() == 3 && sounds.Count(kSoundEnterLevel) == 1);

	// Done: open, marked, and he is where he was.
	game.done[2] = game.done[4] = true;
	const int32_t place = play->Place().x;
	play.reset(new MapPlay(sData, game, sounds));
	CHECK(play->Place().x == place);
	CHECK(play->World().Tile(13, 6) == kTileDone);
	CHECK(play->World().Tile(20, 10) == 78 && play->World().Tile(21, 10) == 79);
	CHECK(play->World().Tile(20, 11) == 80 && play->World().Tile(21, 11) == 81);
	play->Update(input, 6);
	CHECK(play->TakeLevel() == 0);
	input = Input();
	input.right = input.down = true;
	for (int i = 0; i < 10; i++)
		play->Update(input, 6);
	CHECK(play->Place().x == place + 40 * kPixel);
	Canvas canvas;
	play->Draw(canvas);

	// Teleporters: from place 1 to place 2 of the table, and the ship.
	map = make_room(60, 60);
	put_object(map, 6, 7, kObjectStart);
	put_object(map, 6, 8, 0x20 | 2 | 1 << 2);
	put_object(map, 16, 9, kMapShip);
	sData.map = map;
	game = Progress();
	play.reset(new MapPlay(sData, game, sounds));
	input = Input();
	play->Update(input, 6);
	input.jump = true;
	play->Update(input, 6);
	CHECK(sounds.Count(kSoundTeleport) == 1);
	play->Update(input, 6);
	CHECK(play->World().Tile(6, 8) == 342);
	for (int i = 0; i < 16; i++)
		play->Update(input, 6);
	CHECK(play->World().Tile(6, 8) == 325);
	CHECK(sounds.Count(kSoundTeleport) == 2 && square_of(play->Place().x) == 16);
	for (int i = 0; i < 40; i++)
		play->Update(input, 6);
	CHECK(play->World().Tile(16, 8) == 99 && !play->TakeShip());
	input.jump = false;
	play->Update(input, 6);
	input.jump = true;
	play->Update(input, 6);
	CHECK(play->TakeShip() && !play->TakeShip());
	sData.map = saved;
}


// #pragma mark - the whole game


static void
test_session()
{
	Level map = make_room(60, 60);
	put_object(map, 6, 6, kObjectStart);
	put_object(map, 6, 7, 1);
	put_object(map, 40, 6, kMapShip);
	const Level savedMap = sData.map;
	const Level savedLevel = sData.levels[0];
	sData.map = map;
	sData.levels[0] = room();
	sData.levels[0].SetTile(8, 16, kSpikes);
	sData.levels[0].SetTile(6, 16, kPoints1000);

	Session session(sData, 5);
	Canvas canvas;
	Input none;
	Input right;
	right.right = true;
	Input jump;
	jump.jump = true;
	CHECK(!session.IsPlaying() && session.Card() == kNoCard);
	for (int i = 0; i < 900; i++) {
		session.Update(none, false, 6);
		if (i % 100 == 0)
			session.Draw(canvas);
	}
	CHECK(session.TakeSounds().empty());

	// Five tries.
	session.NewGame();
	CHECK(session.IsPlaying());
	for (int life = 0; life < 5; life++) {
		CHECK(session.Game().keens == 4 - life);
		CHECK(session.Game().score == 1000 * life);
		const std::vector<int> sounds = session.TakeSounds();
		CHECK(std::count(sounds.begin(), sounds.end(), kSoundKeensLeft) == 1);
		session.Draw(canvas);
		for (int i = 0; i < 40; i++)
			session.Update(none, false, 6);
		CHECK(session.Keys() == NULL);
		session.Update(jump, true, 6);
		CHECK(session.Keys() != NULL);
		int updates = 0;
		while (session.Keys() != NULL && session.Card() == kNoCard) {
			session.Update(right, false, 6);
			// What is saved has nothing of this try.
			if (session.Keys() != NULL)
				CHECK(session.Saved().score == 1000 * life);
			CHECK(++updates < 1000);
		}
		CHECK(session.TakeSaveNow() == (life < 4));
	}
	CHECK(session.Card() == kGameOverCard && !session.IsPlaying());
	CHECK(session.Game().score == 5000);
	session.Draw(canvas);
	session.CloseCard();
	CHECK(session.Card() == kNoCard);

	// With all parts, a level that is done brings the end.
	sData.levels[0] = room();
	sData.levels[0].SetTile(8, 16, kExitTile);
	sData.levels[0].SetTile(8, 15, kExitTile);
	sData.levels[0].SetTile(6, 16, kBattery);
	for (const bool impatient : { false, true }) {
		Progress game;
		game.parts[kPartJoystick] = game.parts[kPartVacuum]
			= game.parts[kPartEverclear] = true;
		session.Continue(game);
		session.Update(none, true, 6);
		session.Update(none, false, 6);
		session.Update(jump, true, 6);
		session.Update(none, false, 6);
		int updates = 0;
		while (session.Keys() != NULL) {
			session.Update(right, false, 6);
			CHECK(++updates < 1000);
		}
		CHECK(session.Game().done[0] && session.IsPlaying());
		while (!session.IsReading()) {
			session.Update(none, impatient && updates % 8 == 0, 6);
			if (updates % 7 == 0)
				session.Draw(canvas);
			CHECK(++updates < 20000);
		}
		CHECK(session.Game().HasAllParts());
		session.Draw(canvas);
		session.Update(none, true, 6);
		CHECK(session.Card() == kEndCard && !session.IsPlaying());
		session.CloseCard();
	}

	// The texts, over what is on.
	session.OpenText(kStoryText);
	CHECK(session.IsReading());
	session.Draw(canvas);
	session.Update(none, true, 6);
	CHECK(!session.IsReading());

	sData.map = savedMap;
	sData.levels[0] = savedLevel;
}


static void
test_ending()
{
	std::vector<uint8_t> last;
	for (const bool impatient : { false, true }) {
		SoundList sounds;
		Ending ending(sData, sounds);
		Canvas canvas;
		int updates = 0;
		while (!ending.IsDone()) {
			ending.Update(impatient && updates % 5 == 4, 6);
			CHECK(++updates < 20000);
		}
		// The light changes five times; the last sound comes at the end.
		CHECK(sounds.Count(kSoundClick) == 5);
		CHECK(sounds.Count(kSoundKeensLeft) == 1);
		// The waits alone are more than 40 seconds.
		CHECK(impatient ? updates < 400 : updates > 40 * 24);
		// The ship is in the same place, whether the flight was seen or
		// not.
		ending.Draw(canvas);
		if (last.empty())
			last = canvas.Pixels();
		else
			CHECK(last == canvas.Pixels());
	}
}


static void
test_progress()
{
	Progress game;
	CHECK(game.NextKeenAt() == 20000 && game.AddPoints(19999) == 0);
	CHECK(game.AddPoints(1) == 1 && game.keens == 5);
	CHECK(game.NextKeenAt() == 40000);
	game.shots = 12;
	game.pogo = true;
	game.parts[2] = true;
	game.done[15] = true;
	game.placed = true;
	game.mapX = 12345;
	const Bytes data = game.Save();
	Progress back;
	CHECK(back.Restore(data.data(), data.size()));
	CHECK(back.Save() == data && back.shots == 12 && back.done[15]);
	for (size_t size = 0; size < data.size(); size++)
		CHECK(!back.Restore(data.data(), size));
	Bytes bad = data;
	bad[0]++;
	CHECK(!back.Restore(bad.data(), bad.size()));
	bad = data;
	bad[8] = 0xff;
		// fewer than no Keens
	CHECK(!back.Restore(bad.data(), bad.size()) && back.Save() == data);
}


static void
test_touch_pad()
{
	TouchPad pad;
	Input input;
	CHECK(!pad.Down(1, 0, 0));
	pad.SetSize(640, 400, 60);
	const TouchPad::Circle& circle = pad.PartAt(kTouchDirections);
	const TouchPad::Circle& jump = pad.PartAt(kTouchJump);
	const TouchPad::Circle& pogo = pad.PartAt(kTouchPogo);
	CHECK(!pad.Down(1, 320, 100));
	CHECK(pad.Down(1, circle.x + circle.radius * 0.8f, circle.y));
	CHECK(pad.Down(2, jump.x, jump.y));
	pad.AddTo(input);
	CHECK(input.right && !input.left && !input.up && !input.down);
	CHECK(input.jump && !input.pogo && !input.shoot);
	// Out of the circle it goes on; diagonally it is two directions.
	pad.Move(1, circle.x - circle.radius * 2, circle.y - circle.radius * 2);
	pad.Move(2, pogo.x, pogo.y);
	input = Input();
	pad.AddTo(input);
	CHECK(input.left && input.up && !input.right && !input.jump
		&& input.pogo);
	pad.Up(1);
	pad.AllUp();
	input = Input();
	pad.AddTo(input);
	CHECK(!input.left && !input.pogo);
	// In the smallest picture too, a button is as large as a finger needs.
	pad.SetSize(320, 200, 44);
	CHECK(pad.PartAt(kTouchJump).radius >= 22);
	pad.SetSize(640, 400, 60);
	for (int i = 0; i < kTouchPartCount; i++) {
		const TouchPad::Circle& part = pad.PartAt(i);
		CHECK(part.x - part.radius >= 0 && part.x + part.radius <= 640);
		CHECK(part.y - part.radius >= 0 && part.y + part.radius <= 400);
		for (int j = 0; j < i; j++) {
			const TouchPad::Circle& other = pad.PartAt(j);
			CHECK(hypotf(part.x - other.x, part.y - other.y)
				> part.radius + other.radius);
		}
	}
}


// Worlds of chance, played by chance: nothing may break.
static void
test_chaos()
{
	Random random(3);
	const Level savedMap = sData.map;
	Canvas canvas;
	const int seconds = getenv("LONG_TEST") != NULL ? 600 : 40;
	for (int round = 0; round < seconds; round++) {
		Level level;
		level.width = 24 + random.UpTo(60);
		level.height = 17 + random.UpTo(40);
		const int squares = level.width * level.height;
		const bool wild = round % 4 == 0;
		for (int i = 0; i < squares; i++) {
			const int tile = random.UpTo(255);
			level.tiles.push_back((uint16_t)(wild ? random.UpTo(610)
				: tile < 24 ? tile : tile < 60 ? (int)kSolid : (int)kTileEmpty));
			const int object = random.UpTo(255);
			level.objects.push_back((uint16_t)(object < 14 ? object
				: object == 100 ? kObjectStart : 0));
		}
		const int number = 1 + round % kLevelCount;
		Play play(level, number);
		play.game.pogo = true;
		play.game.shots = 1000;
		sData.map = level;
		for (uint16_t& object : sData.map.objects) {
			if (object != 0 && random.Chance(100))
				object = (uint16_t)(object | (random.Chance(128)
					? 0x8000 : 0x20));
		}
		Progress mapGame;
		MapPlay map(sData, mapGame, play.sounds);
		for (int i = 0; i < 1500; i++) {
			if (i % 8 == 0) {
				play.input.left = random.Chance(100);
				play.input.right = random.Chance(150);
				play.input.up = random.Chance(100);
				play.input.down = random.Chance(100);
				play.input.jump = random.Chance(100);
				play.input.pogo = random.Chance(60);
				play.input.shoot = random.Chance(60);
			}
			play.stage->Update(play.input, 1 + random.UpTo(14));
			map.Update(play.input, 6);
			if (i % 50 == 0) {
				play.stage->Draw(canvas);
				map.Draw(canvas);
			}
			if (play.stage->Result() != kStagePlaying)
				play.Start(random.UpTo(30000));
		}
	}
	sData.map = savedMap;
}


int
main()
{
	MadeUpFiles files;
	std::vector<std::string> names;
	CHECK(load_game_data(files, sData, names) == kFilesGood);
	test_walking();
	test_jumping();
	test_floors();
	test_shooting();
	test_things();
	test_doors();
	test_statue_and_ways_out();
	test_yorp();
	test_garg();
	test_vorticon();
	test_robots();
	test_ice();
	test_stone();
	test_sleep_and_view();
	test_map();
	test_session();
	test_ending();
	test_progress();
	test_touch_pad();
	test_chaos();
	printf("play_test: ok\n");
	return 0;
}
