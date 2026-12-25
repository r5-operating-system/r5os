/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the rules of Tin Rocket (docs/design/TIN-ROCKET.md,
 * "Tests"), on made-up maps: walking, jumping, doors, points, shots,
 * creatures, the ways a level ends, the world map, and random maps played
 * with random keys. scripts/test-tinrocket.sh.
 */


#include "Game.h"
#include "MadeUpFiles.h"

#include <stdio.h>
#include <string.h>


using namespace TinRocket;


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


struct Sounds : public SoundListener {
	int32_t	count[64];

	Sounds()
	{
		memset(count, 0, sizeof(count));
	}

	virtual void PlaySound(SoundNumber sound)
	{
		count[sound]++;
	}
};


// A level that is being played, out of lines (MadeUp::map()).
struct Room {
	static GameData	sData;
	Sounds			sounds;
	Dice			dice;
	Progress		progress;
	std::unique_ptr<LevelPlay> play;

	Room(const std::vector<std::string>& lines, int32_t number = 1)
		:
		dice(3)
	{
		CHECK(sData.levels[number - 1].Load(MadeUp::map(lines)));
		play.reset(new LevelPlay(sData, number, progress, sounds, dice));
	}

	void Run(int32_t steps, uint32_t held = 0, uint32_t pressed = 0)
	{
		for (int32_t i = 0; i < steps; i++) {
			Input input = { held | pressed, i == 0 ? pressed : 0 };
			play->Step(Game::kStepTicks, input);
		}
	}

	int32_t Column() const
	{
		return (play->Hero().x / kPixel + 8) / 16;
	}

	int32_t Highest(int32_t steps, uint32_t held)
	{
		int32_t start = play->Hero().y;
		int32_t top = start;
		Run(1, held, kInputJump);
		for (int32_t i = 0; i < steps; i++) {
			Run(1, held);
			top = std::min(top, play->Hero().y);
		}
		return (start - top) / kPixel;
	}
};

GameData Room::sData;


static void
test_walking()
{
	Room room({ "##########", "#H       #", "##########" });
	room.Run(40);
	CHECK(room.play->Hero().state == kWalking);
	CHECK(room.play->Hero().y / kPixel == 16);
	room.Run(300, kInputRight);
	CHECK(room.Column() == 8 && room.play->Hero().speedX == 0);
	CHECK(room.sounds.count[kSoundStep] > 0);
	CHECK(room.sounds.count[kSoundBlocked] > 0);
	room.Run(300, kInputLeft);
	CHECK(room.Column() == 1);

	// On ice he does not stop by himself.
	Room ice({ "##############", "#H           #", "#iiiiiiiiiiii#" });
	ice.Run(40);
	ice.Run(120);
	CHECK(ice.Column() == 12);
}


static void
test_jumping()
{
	std::vector<std::string> lines(12, "#       #");
	lines[0] = lines[11] = "#########";
	lines[10] = "#H      #";
	Room tap(lines);
	tap.Run(40);
	int32_t low = tap.Highest(200, 0);
	Room hold(lines);
	hold.Run(40);
	int32_t high = hold.Highest(60, kInputJump);
	CHECK(low > 8 && low < 24);
	CHECK(high > 4 * 16 && high < 6 * 16);

	Room pogo(lines);
	pogo.progress.pogo = true;
	pogo.Run(40);
	pogo.Run(1, 0, kInputPogo);
	CHECK(pogo.play->Hero().state == kPogoDown);
	int32_t bounce = pogo.Highest(200, kInputJump);
	CHECK(bounce > high);

	// A platform lets him through from below and holds him from above.
	Room platform({ "######", "#    #", "#    #", "#====#", "#    #",
		"#H   #", "######" });
	platform.Run(40);
	platform.Highest(200, kInputJump);
	CHECK(platform.play->Hero().y / 4096 == 1
		|| platform.play->Hero().y / 4096 == 2);
	CHECK(platform.play->Hero().state == kWalking);
}


static void
test_things()
{
	Room room({ "#############", "#H$ k  D p E#", "#############" });
	room.Run(400, kInputRight);
	CHECK(room.progress.score == 100 + 10000);
	CHECK(room.progress.CountParts() == 1);
	CHECK(room.play->Keys() == 0);
		// it opened the door
	CHECK(room.play->Result() == kLevelDone);

	Room closed({ "########", "#H  D  #", "########" });
	closed.Run(300, kInputRight);
	CHECK(closed.Column() <= 3);

	Room secret({ "######", "#H X #", "######" });
	secret.Run(200, kInputRight);
	CHECK(secret.play->Result() == kLevelSecret);

	Room deadly({ "######", "#H ! #", "######" });
	deadly.Run(500, kInputRight);
	CHECK(deadly.play->Result() == kLevelLost);

	Room out({ "#    #", "#H   #", "#    #" });
	out.Run(500);
	CHECK(out.play->Result() == kLevelLost);
}


static void
test_statue()
{
	// Level 1 has no statue, level 2 the first and level 4 the second.
	std::vector<std::string> plain = { "#####", "#H  #", "#####" };
	std::vector<std::string> statue = { "########", "#H S   #", "########" };
	Room::sData.levels[0].Load(MadeUp::map(plain));
	Room::sData.levels[1].Load(MadeUp::map(statue));
	Room::sData.levels[2].Load(MadeUp::map(plain));
	Room room(statue, 4);
	CHECK(Room::sData.StatueIndex(1) == -1);
	CHECK(Room::sData.StatueIndex(2) == 0);
	CHECK(Room::sData.StatueIndex(4) == 1);
	std::string text;
	CHECK(!room.play->TakeStatueText(text));
	room.Run(60, kInputRight);
	CHECK(room.play->TakeStatueText(text) && text.find("Second") != text.npos);
	CHECK(!room.play->TakeStatueText(text));
}


static void
test_lives()
{
	Progress progress;
	Sounds sounds;
	progress.AddPoints(19999, sounds);
	CHECK(progress.lives == 4 && sounds.count[kSoundExtraLife] == 0);
	progress.AddPoints(20001, sounds);
	CHECK(progress.lives == 6 && sounds.count[kSoundExtraLife] == 2);
	CHECK(progress.IsValid());
	progress.lives = -1;
	CHECK(!progress.IsValid());
	progress = Progress();
	progress.levels = 1;
	CHECK(!progress.IsValid());
}


static int32_t
state_of_first(const Room& room)
{
	return room.play->Creatures()[0].state;
}


static void
test_creatures()
{
	// A shot from the raygun.
	Room garg({ "################", "#Hr         g  #", "################" });
	garg.Run(10);
	garg.Run(20, kInputRight);
	CHECK(garg.progress.shots == 5);
	garg.Run(60, 0, kInputFire);
	CHECK(garg.progress.shots == 4);
	CHECK(state_of_first(garg) == kDying);
	CHECK(garg.sounds.count[kSoundGargDies] == 1);

	Room empty({ "#####", "#H  #", "#####" });
	empty.Run(10);
	empty.Run(10, 0, kInputFire);
	CHECK(empty.sounds.count[kSoundGunEmpty] == 1);

	// A garg that is not shot.
	Room lost({ "########", "#H  g  #", "########" });
	lost.Run(1000);
	CHECK(lost.play->Result() == kLevelLost);

	// A yorp only pushes, and is stunned by a jump on its head.
	Room yorp({ "#####", "#H  #", "#   #", "#   #", "#y  #", "#####" });
	yorp.Run(60);
	CHECK(yorp.sounds.count[kSoundYorpHit] == 1);
	CHECK(state_of_first(yorp) == kStunned);
	yorp.Run(1500);
	CHECK(yorp.play->Result() == kLevelGoesOn);

	// The robots turn round and cannot be shot.
	Room butler({ "############", "#H        b#", "############" });
	butler.progress.shots = 3;
	butler.Run(10);
	butler.Run(80, 0, kInputFire);
	CHECK(state_of_first(butler) != kDying);
	butler.Run(2000);
	CHECK(butler.play->Result() == kLevelGoesOn);

	Room tank({ "####################", "#H                t#",
		"####################" });
	tank.Run(4000);
	CHECK(tank.play->Result() == kLevelLost);
	CHECK(tank.sounds.count[kSoundTankFires] > 0);

	// A cannon freezes, and that passes.
	Room cannon({ "########", "#      #", "#  H   #", "#     ##",
		"#c     #", "########" });
	cannon.Run(400);
	CHECK(cannon.sounds.count[kSoundCannon] > 0);
	CHECK(cannon.play->Result() == kLevelGoesOn);

	// The stone on its chain, and the commander under it.
	Room stone({ "#############", "#           #", "#Hr        j#",
		"##        xx#", "#           #", "#           #", "#         v #",
		"#############" }, 16);
	CHECK(stone.play->Creatures()[1].strength > 100);
	stone.Run(10);
	stone.Run(20, kInputRight);
	stone.Run(140, 0, kInputFire);
	CHECK(stone.play->Creatures()[0].state == kDead);
	CHECK(stone.play->Creatures()[1].state == kDying);
	CHECK(stone.sounds.count[kSoundVorticonDies] == 1);
}


// To the left, until he stands on `level`.
static void
walk_to_level(Game& game, int32_t level)
{
	for (int32_t i = 0; i < 2000 && game.Map()->LevelHere() != level; i++)
		game.Step(kInputLeft, 0);
	CHECK(game.Map()->LevelHere() == level);
}


static void
test_world_map()
{
	std::vector<std::string> room = { "#####", "#H E#", "#####" };
	for (int32_t i = 0; i < kLevelCount; i++)
		Room::sData.levels[i].Load(MadeUp::map(room));
	Room::sData.worldMap.Load(MadeUp::map({ "##########", "#P1 B  2R#",
		"##########" }));
	Room::sData.titleMap.Load(MadeUp::map(room));

	Sounds sounds;
	Game game(Room::sData, sounds, 9);
	Canvas canvas;
	game.Draw(canvas);
	CHECK(game.IsOnTitle() && game.Step(0, kInputFire) == kNothingHappened);
	game.Start(Progress());
	CHECK(!game.IsOnTitle() && !game.IsInLevel());
	game.Step(0, kInputJump);
	CHECK(!game.IsInLevel());
		// he does not stand on a level yet
	for (int32_t i = 0; i < 200; i++)
		game.Step(kInputRight, 0);
	CHECK(game.Map()->Hero().x / 4096 == 3);
		// the closed place stops him
	walk_to_level(game, 1);
	game.Step(0, kInputJump);
	CHECK(game.IsInLevel() && game.Level()->Number() == 1);
	game.Draw(canvas);

	GameEvent event = kNothingHappened;
	for (int32_t i = 0; i < 2000 && event == kNothingHappened; i++)
		event = game.Step(kInputRight, 0);
	CHECK(event == kBackOnMap && game.CurrentProgress().IsDone(1));
	CHECK(game.Map()->LevelHere() == 0);
	for (int32_t i = 0; i < 400; i++)
		game.Step(kInputRight, 0);
	CHECK(game.Step(0, kInputJump) == kShipNeedsParts);
	game.Draw(canvas);

	// Saving in a level keeps what there was before it.
	Progress all = game.CurrentProgress();
	all.parts = 15;
	game.Start(all);
	CHECK(game.Step(0, kInputJump) == kGameWon);
	walk_to_level(game, 2);
	game.Step(0, kInputJump);
	CHECK(game.IsInLevel());
	int32_t lives = game.CurrentProgress().lives;
	CHECK(game.GiveUpLevel() == kBackOnMap);
	CHECK(game.CurrentProgress().lives == lives - 1);
	CHECK(game.GiveUpLevel() == kNothingHappened);
	all.lives = 0;
	game.Start(all);
	walk_to_level(game, 2);
	game.Step(0, kInputJump);
	CHECK(game.ProgressToSave().lives == 0);
	CHECK(game.GiveUpLevel() == kGameLost);
}


static void
test_random_play()
{
	// Any tile and any thing, any keys: nothing may break.
	Dice dice(77);
	Sounds sounds;
	Canvas canvas;
	for (int32_t round = 0; round < 60; round++) {
		int32_t width = 1 + dice.Throw(60);
		int32_t height = 1 + dice.Throw(40);
		std::vector<uint16_t> tiles(width * height);
		std::vector<uint16_t> objects(width * height);
		for (size_t i = 0; i < tiles.size(); i++) {
			tiles[i] = (uint16_t)(dice.Throw(3) != 0 ? 0
				: dice.Throw(10) == 0 ? dice.Throw(65536) : dice.Throw(20));
			objects[i] = (uint16_t)(dice.Throw(12) != 0 ? 0
				: dice.Throw(10) == 0 ? dice.Throw(65536) : dice.Throw(12));
		}
		ByteVector map = MadeUp::raw_map(width, height, tiles, objects);
		for (int32_t i = 0; i < kLevelCount; i++)
			CHECK(Room::sData.levels[i].Load(map));
		CHECK(Room::sData.worldMap.Load(map));

		Game game(Room::sData, sounds, round + 1);
		Progress progress;
		progress.pogo = true;
		progress.shots = 100;
		progress.mapX = dice.Throw(1 << 30);
		progress.mapY = -dice.Throw(1 << 30);
		progress.onMap = round % 2 == 0;
		game.Start(progress);
		game.Step(0, kInputJump);
		LevelPlay level(Room::sData, 1 + round % kLevelCount, progress, sounds,
			dice);
		uint32_t held = 0;
		for (int32_t i = 0; i < 1500; i++) {
			uint32_t old = held;
			if (dice.Throw(10) == 0)
				held = dice.Throw(128);
			game.Step(held, held & ~old);
			Input input = { held, held & ~old };
			level.Step(Game::kStepTicks, input);
			if (i % 50 == 0) {
				game.Draw(canvas);
				level.Draw(canvas);
			}
		}
	}
}


int
main()
{
	CHECK(MadeUp::load(Room::sData));
	test_walking();
	test_jumping();
	test_things();
	test_statue();
	test_lives();
	test_creatures();
	test_world_map();
	test_random_play();
	if (sFailures != 0) {
		fprintf(stderr, "tinrocket_rules_test: %d failed\n", sFailures);
		return 1;
	}
	printf("tinrocket_rules_test: ok\n");
	return 0;
}
