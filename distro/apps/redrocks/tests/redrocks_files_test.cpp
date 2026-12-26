/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of how Red Rocks reads the person's game files
 * (docs/design/RED-ROCKS.md, "Tests"): made-up files are read right, and
 * damaged ones are refused or read without touching memory that is not
 * theirs. scripts/test-redrocks.sh.
 */


#include "Game.h"
#include "GameFiles.h"
#include "MadeUpFiles.h"
#include "ToneMixer.h"
#include "Unpack.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


using namespace RedRocks;


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


static void
test_words()
{
	ByteVector packed;
	std::vector<uint16_t> words;
	CHECK(!unpack_words(packed, 100, words));
	MadeUp::add_word(packed, 10);
	MadeUp::add_word(packed, 0);
	MadeUp::add_word(packed, 7);
	MadeUp::add_word(packed, 0xFEFE);
	MadeUp::add_word(packed, 4);
	MadeUp::add_word(packed, 9);
	CHECK(unpack_words(packed, 100, words) && words.size() == 5
		&& words[0] == 7 && words[4] == 9);
	CHECK(!unpack_words(packed, 4, words));
	MadeUp::set_word(packed, 8, 5);
		// one more than there is room for
	CHECK(!unpack_words(packed, 100, words));
	packed.pop_back();
	CHECK(!unpack_words(packed, 100, words));
}


static void
test_program()
{
	ProgramFile program;
	CHECK(program.Load(MadeUp::program()));
	const TileTable& tiles = program.Tiles();
	CHECK(tiles.Action(MadeUp::kExit) == kTileExit);
	CHECK(tiles.Action(-1) == 0 && tiles.Action(100000) == 0);
	CHECK(tiles.Side(kSideTop, MadeUp::kIce) == kTopIce);
	CHECK(!tiles.IsOpen(MadeUp::kSolid) && tiles.IsOpen(MadeUp::kEmpty));
	CHECK(!tiles.IsOpen(-1));
	CHECK(tiles.Picture(MadeUp::kMoving + 3, 2) == MadeUp::kMoving + 1);
	CHECK(program.PointsFor(kTileFirstPoints + 1) == 200);
	CHECK(program.PointsFor(3) == 0);
	CHECK(program.StatueText(0)
		== "A sign\nsays:\n\nHello there\nand goodbye.");
	CHECK(program.StatueText(1) == "Another\nsign says:\n\nSecond text.");
	CHECK(program.StatueText(99).empty() && program.StatueText(-1).empty());

	ProgramFile packed;
	CHECK(packed.Load(MadeUp::packed_program()));
	CHECK(packed.PointsFor(kTileFirstPoints) == 1);
	CHECK(packed.Tiles().IsOpen(MadeUp::kSolid));

	// A stub that never ends, and one with an instruction it cannot have.
	ByteVector endless = MadeUp::packed_program();
	endless[64] = 0xEB;
	endless[65] = 0xFE;
	CHECK(!packed.Load(endless));
	endless[64] = 0xE4;
	CHECK(!packed.Load(endless));
	CHECK(!packed.Load(ByteVector()));
}


static void
test_pictures()
{
	MadeUp::PictureFiles files = MadeUp::pictures(false);
	MadeUp::PictureFiles packed = MadeUp::pictures(true);
	PictureSet plain;
	PictureSet unpacked;
	CHECK(plain.Load(files.head, files.tiles, files.sprites));
	CHECK(unpacked.Load(packed.head, packed.tiles, packed.sprites));
	CHECK(plain.Tile(610) != NULL && plain.Tile(611) == NULL);
	CHECK(plain.Tile(-1) == NULL && plain.Sprite(118) != NULL);
	CHECK(plain.Tile(610)->pixels == unpacked.Tile(610)->pixels);
	CHECK(plain.Sprite(118)->pixels == unpacked.Sprite(118)->pixels);
	CHECK(plain.Sprite(3)->left == 2 && plain.Sprite(3)->right == 13);

	Canvas canvas;
	canvas.Draw(NULL, 0, 0);
	canvas.Draw(plain.Bitmap(0), -60, 196);
	canvas.Draw(plain.Bitmap(0), 316, -5);
	canvas.Draw(plain.Bitmap(0), 5000, 5000);
	canvas.Draw(plain.Bitmap(0), -5000, -5000);
}


static void
test_tones()
{
	ToneSet tones;
	CHECK(tones.Load(MadeUp::sounds()));
	CHECK(tones.ToneAt(0) == NULL && tones.ToneAt(41) == NULL);
	CHECK(tones.ToneAt(40) != NULL && tones.ToneAt(40)->steps.size() == 3);

	ToneMixer mixer;
	std::vector<float> samples(44100, 5);
	mixer.Fill(&samples[0], 100, 44100);
	CHECK(samples[0] == 0 && samples[99] == 0);
	mixer.Play(tones.ToneAt(20));
	mixer.Play(tones.ToneAt(3));
		// less important, so 20 plays on
	mixer.Fill(&samples[0], samples.size(), 44100);
	CHECK(samples[0] != 0 && !mixer.IsPlaying());
	CHECK(samples[400] == 0 && samples[700] != 0 && samples[1000] == 0);
		// 315 samples a step: a wave, silence, a wave, the end
	mixer.Play(tones.ToneAt(3));
	CHECK(mixer.IsPlaying());
	mixer.Stop();
	CHECK(!mixer.IsPlaying());
	mixer.Fill(&samples[0], 10, 0);
}


static bool
write_file(const std::string& path, const ByteVector& bytes)
{
	FILE* file = fopen(path.c_str(), "wb");
	if (file == NULL)
		return false;
	size_t count = bytes.empty() ? 0 : fwrite(&bytes[0], 1, bytes.size(), file);
	return fclose(file) == 0 && count == bytes.size();
}


static void
test_folder()
{
	char folder[] = "/tmp/redrocks-test-XXXXXX";
	bool haveFolder = mkdtemp(folder) != NULL;
	CHECK(haveFolder);
	if (!haveFolder)
		return;
	std::string root = std::string(folder) + "/";
	std::unique_ptr<GameData> data(new GameData());

	CHECK(load_game_files("/does/not/exist", *data).result == kFilesNoFolder);
	FilesReport report = load_game_files(folder, *data);
	CHECK(report.result == kFilesMissing && report.names.size() == 23);

	MadeUp::PictureFiles pictures = MadeUp::pictures(true);
	ByteVector map = MadeUp::map({ "#######", "#H    #", "#######" });
	std::vector<std::string> made;
	#define WRITE(name, bytes) \
		do { \
			made.push_back(root + name); \
			CHECK(write_file(made.back(), bytes)); \
		} while (0)
	WRITE("keen1.exe", MadeUp::program());
	WRITE("EgaHead.ck1", pictures.head);
	WRITE("EGALATCH.CK1", pictures.tiles);
	WRITE("EGASPRIT.CK1", pictures.sprites);
	WRITE("SOUNDS.CK1", MadeUp::sounds());
	for (int32_t i = 1; i <= kLevelCount; i++) {
		char name[32];
		snprintf(name, sizeof(name), "level%02d.CK1", (int)i);
		WRITE(name, map);
	}
	WRITE("LEVEL80.CK1", map);
	report = load_game_files(folder, *data);
	CHECK(report.result == kFilesMissing && report.names.size() == 1
		&& report.names[0] == "LEVEL90.CK1");
	WRITE("LEVEL90.CK1", map);
	CHECK(load_game_files(folder, *data).result == kFilesRead);
	CHECK(data->levels[15].Width() == 7);

	CHECK(write_file(root + "level07.CK1", ByteVector(3, 1)));
	report = load_game_files(folder, *data);
	CHECK(report.result == kFilesDamaged && report.names[0] == "LEVEL07.CK1");
	CHECK(write_file(root + "keen1.exe", ByteVector(4000, 'M')));
	CHECK(load_game_files(folder, *data).result == kFilesOtherVersion);

	for (size_t i = 0; i < made.size(); i++)
		unlink(made[i].c_str());
	CHECK(rmdir(folder) == 0);
}


// #pragma mark - damaged files


static void
damage(ByteVector& bytes, Dice& dice)
{
	if (bytes.empty())
		return;
	if (dice.Throw(3) == 0)
		bytes.resize(dice.Throw((int32_t)bytes.size()));
	int32_t changes = 1 + dice.Throw(8);
	// Half of them in the first bytes, where the lengths are.
	for (int32_t i = 0; i < changes && !bytes.empty(); i++) {
		int32_t size = (int32_t)bytes.size();
		int32_t at = dice.Throw(2) == 0 ? dice.Throw(size)
			: dice.Throw(std::min(size, (int32_t)96));
		bytes[at] = (uint8_t)(dice.Throw(3) == 0 ? 0xFF : dice.Throw(256));
	}
}


static void
test_damaged()
{
	Dice dice(20261225);
	const MadeUp::PictureFiles pictures = MadeUp::pictures(true);
	const ByteVector sounds = MadeUp::sounds();
	const ByteVector map = MadeUp::map({ "#####", "#H ##", "#####" });
	for (int32_t i = 0; i < 400; i++) {
		MadeUp::PictureFiles files = pictures;
		damage(i % 3 == 0 ? files.head : i % 3 == 1 ? files.tiles
			: files.sprites, dice);
		PictureSet set;
		set.Load(files.head, files.tiles, files.sprites);
	}
	for (int32_t i = 0; i < 20000; i++) {
		ByteVector bytes = sounds;
		damage(bytes, dice);
		ToneSet tones;
		tones.Load(bytes);
		bytes = map;
		damage(bytes, dice);
		LevelMap level;
		level.Load(bytes);
	}

	const ByteVector stub = MadeUp::packed_program();
	const ByteVector plain = MadeUp::program();
	for (int32_t i = 0; i < 100; i++) {
		// The stub's own code, where every byte is an instruction.
		ByteVector bytes = i % 10 == 0 ? plain : stub;
		damage(bytes, dice);
		if (bytes.size() > 160) {
			for (int32_t j = 0; j < 4; j++)
				bytes[64 + dice.Throw(80)] = (uint8_t)dice.Throw(256);
		}
		ProgramFile program;
		program.Load(bytes);
	}
}


int
main()
{
	test_words();
	test_program();
	test_pictures();
	test_tones();
	test_folder();
	test_damaged();
	if (sFailures != 0) {
		fprintf(stderr, "redrocks_files_test: %d failed\n", sFailures);
		return 1;
	}
	printf("redrocks_files_test: ok\n");
	return 0;
}
