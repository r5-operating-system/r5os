/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tests of how Red Rocks reads files: packing, damage, missing files,
 * texts, sounds. All files are made up here.
 */


#include <algorithm>
#include <math.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

#include "Canvas.h"
#include "MadeUpFiles.h"
#include "Random.h"
#include "Speaker.h"
#include "TextReader.h"
#include "Unpack.h"
#include "WindowPicture.h"


static Bytes
some_bytes(Random& random, size_t size, int kinds)
{
	Bytes data;
	while (data.size() < size) {
		const uint8_t byte = (uint8_t)random.UpTo(kinds);
		const int count = random.UpTo(127) < 100 ? 1 : random.UpTo(300) + 1;
		for (int i = 0; i < count && data.size() < size; i++)
			data.push_back(byte);
	}
	return data;
}


static void
test_packing()
{
	Random random(7);
	const size_t sizes[] = { 0, 2, 4, 100, 5000, 60000 };
	for (const size_t size : sizes) {
		for (const int kinds : { 1, 40, 255 }) {
			const Bytes data = some_bytes(random, size, kinds);
			Bytes out;
			CHECK(unpack_lzw(pack_lzw(data), out) && out == data);
			CHECK(unpack_words(pack_words(data), out) && out == data);
			CHECK(unpack_runs(pack_runs(data), out) && out == data);
			CHECK(unpack_program(pack_program(data), 0, size, out)
				&& out == data);
			CHECK(!unpack_program(pack_program(data), 0, size + 1, out));
		}
	}
	// A size that cannot be.
	const Bytes large = { 0xff, 0xff, 0xff, 0x7f, 12, 0, 1, 2, 3 };
	Bytes out;
	CHECK(!unpack_lzw(large, out));
	CHECK(!unpack_words(large, out));
	CHECK(!unpack_runs(large, out));
	CHECK(!unpack_program(large, 100, 50, out));
}


static void
test_damage()
{
	// Damaged and shortened files give an answer, never a crash; the
	// sanitizers watch.
	Random random(11);
	const MadeUpFiles good;
	const std::unique_ptr<GameData> data(new GameData);
	std::vector<std::string> names;
	for (int round = 0; round < 150; round++) {
		MadeUpFiles made = good;
		for (auto& file : made.files) {
			Bytes& bytes = file.second;
			if (bytes.empty())
				continue;
			if (round % 3 == 0 && file.first != "KEEN1.EXE")
				bytes.resize(random.UpTo((int)bytes.size() - 1));
			const int places = random.UpTo(6);
			for (int i = 0; i < places && !bytes.empty(); i++) {
				bytes[random.UpTo((int)bytes.size() - 1)]
					= (uint8_t)random.UpTo(255);
			}
		}
		load_game_data(made, *data, names);
	}
	// Values in the tables that cannot be.
	for (int round = 0; round < 200; round++) {
		Bytes program = good.program;
		for (int i = 0; i < 20; i++)
			program[0x1340a + random.UpTo(12000)] = (uint8_t)random.UpTo(255);
		read_program(program, *data);
	}
	Bytes shorter = good.program;
	shorter.resize(shorter.size() - 1);
	CHECK(!read_program(shorter, *data));
}


static void
test_loading()
{
	const std::unique_ptr<GameData> data(new GameData);
	std::vector<std::string> names;
	MadeUpFiles made;
	CHECK(load_game_data(made, *data, names) == kFilesGood && names.empty());
	CHECK(data->tileInfo[kSolid].top == 1 && data->tileInfo[kSolid].left == 1);
	CHECK(data->tileInfo[kSlidingFloor].top == kTopSliding);
	CHECK(data->tileInfo[kFrontTile].IsInFront());
	CHECK(data->tileInfo[kYellowDoor].IsDoor());
	CHECK(data->tileInfo[kMovingTile + 2].first == kMovingTile);
	CHECK(data->points[3] == 1000);
	CHECK(data->messages[1] == "A\nB\n\n\n\n\n\n");
	CHECK(data->messages[0].empty() && !data->messages[14].empty());
	CHECK(data->places[1].x == 16 * kTile && data->places[1].kind == 1);
	CHECK(data->flightPaths[kPathLeave].size() == 5);
	CHECK(data->flightPaths[kPathLast].back().dy == -3);
	CHECK(data->endingTexts.size() == 28);
	CHECK(data->endingTexts[27][0] == 'A' + 27);
	CHECK(data->creditLines.size() == 11 && data->creditLines[10] == "k");
	CHECK(data->levels[3].width == 40 && data->map.height == 60);
	CHECK(data->sounds[0].values.size() == 5);
	CHECK(data->tiles[0].pixels[0] == 1 && data->tiles[0].pixels[1] == 0);
	CHECK(data->sprites[3].picture.pixels[0] == kClear);
	CHECK(data->sprites[3].picture.pixels[16] == 4);
	CHECK(data->sprites[3].box.left == 2 * kPixel);
	CHECK(data->finale.width == kViewWidth);

	made.files.erase("LEVEL07.CK1");
	made.files.erase("SOUNDS.CK1");
	CHECK(load_game_data(made, *data, names) == kFilesMissing);
	CHECK(names.size() == 2);

	MadeUpFiles other;
	other.files["KEEN1.EXE"].push_back(0);
	CHECK(load_game_data(other, *data, names) == kFilesOtherVersion);

	MadeUpFiles damaged;
	damaged.files["LEVEL02.CK1"].resize(10);
	CHECK(load_game_data(damaged, *data, names) == kFilesDamaged);
	CHECK(names.size() == 1 && names[0] == "LEVEL02.CK1");
}


static void
test_folder()
{
	char path[] = "/tmp/redrocks-test-XXXXXX";
	CHECK(mkdtemp(path) != NULL);
	const std::string file = std::string(path) + "/keen1.Exe";
	FILE* out = fopen(file.c_str(), "wb");
	CHECK(out != NULL && fputs("abc", out) >= 0 && fclose(out) == 0);
	FolderSource source(path);
	Bytes data;
	CHECK(source.Read("KEEN1.EXE", data) && data.size() == 3);
	CHECK(!source.Read("SOUNDS.CK1", data));
	CHECK(!FolderSource("/tmp/there/is/none").Read("KEEN1.EXE", data));
	unlink(file.c_str());
	rmdir(path);
}


static void
test_text()
{
	const MadeUpFiles made;
	const std::vector<std::string> lines
		= lay_out_text(made.files.at("STORYTXT.CK1"));
	CHECK(lines.size() >= 4);
	for (const std::string& line : lines) {
		CHECK(line.size() <= 38);
		CHECK(line.find("hidden") == std::string::npos);
	}
	CHECK(((uint8_t)lines[0][0] & 128) != 0);

	Bytes longer;
	for (int i = 0; i < 40; i++) {
		longer.push_back('x');
		longer.push_back('\n');
		longer.push_back('\n');
	}
	TextReader reader;
	reader.SetText(longer);
	CHECK(reader.IsOpen() && !reader.ScrollBy(-1));
	CHECK(reader.ScrollBy(3) && reader.FirstLine() == 3);
	reader.ScrollBy(1000);
	CHECK(!reader.ScrollBy(1));
	CHECK(reader.FirstLine() + TextReader::kVisibleLines
		== reader.CountLines());
}


static void
test_speaker()
{
	std::vector<Sound> sounds(3);
	sounds[0].priority = 5;
	sounds[0].values.assign(10, 1193);
		// about 1000 Hz
	sounds[1].priority = 4;
	sounds[1].values.assign(10, 500);
	sounds[2].priority = 5;
	Speaker speaker(sounds, 48000);
	CHECK(speaker.Play(1) && speaker.IsPlaying());
	CHECK(!speaker.Play(2));
	CHECK(!speaker.Play(0) && !speaker.Play(4));
	std::vector<float> samples(48000);
	speaker.Render(samples.data(), samples.size());
	CHECK(!speaker.IsPlaying());
	int turns = 0;
	size_t last = 0;
	for (size_t i = 1; i < samples.size(); i++) {
		CHECK(fabsf(samples[i]) <= 1.2f);
		if ((samples[i] > 0) != (samples[i - 1] > 0))
			turns++;
		if (samples[i] != 0)
			last = i;
	}
	// 10 ticks of 1/145.65 s, two turns in a wave.
	CHECK(abs((int)last - 3296) < 20);
	CHECK(abs(turns - 137) <= 3);
	CHECK(speaker.Play(2));
}


static void
test_window_pictures()
{
	// A red ring with white in it and a black pixel, on white.
	Picture tile;
	tile.width = tile.height = 16;
	tile.pixels.assign(256, kColourWhite);
	for (int i = 4; i < 12; i++) {
		tile.pixels[4 * 16 + i] = tile.pixels[11 * 16 + i] = 4;
		tile.pixels[i * 16 + 4] = tile.pixels[i * 16 + 11] = 4;
	}
	tile.pixels[7 * 16 + 7] = kColourBlack;

	uint8_t background;
	const Picture cut = cut_out(tile, background);
	CHECK(background == kColourWhite);
	CHECK(cut.pixels[0] == kClear && cut.pixels[255] == kClear);
	CHECK(cut.pixels[4 * 16 + 4] == 4 && cut.pixels[5 * 16 + 5] == kColourWhite);

	const PanelColours light = { 0xd8d8d8, 0x000000 };
	const PanelColours dark = { 0x2b2b2b, 0xf0f0f0 };
	for (const PanelColours& panel : { light, dark }) {
		const int paper = panel.panel & 0xff;
		const std::vector<uint32_t> faint = window_pixels(tile, panel, true);
		CHECK(faint[0] == 0 && faint[5 * 16 + 5] == 0);
		CHECK(faint[4 * 16 + 4] >> 24 == 0xff);
		CHECK(abs((int)(faint[4 * 16 + 4] & 0xff) - paper) > 60);
		CHECK(abs((int)(faint[7 * 16 + 7] & 0xff) - paper) > 100);
	}
	// In its own colours where they are seen, else in the ink.
	CHECK(window_pixels(tile, light, false)[4 * 16 + 4] == 0xffaa0000);
	std::replace(tile.pixels.begin(), tile.pixels.end(), 4, 0);
	CHECK(window_pixels(tile, light, false)[4 * 16 + 4] == 0xff000000);
	CHECK(window_pixels(tile, dark, false)[4 * 16 + 4] == 0xfff0f0f0);

	// A sprite stays as it is; of a tile with one colour nothing is left.
	tile.pixels[0] = kClear;
	CHECK(window_pixels(tile, dark, false)[1] == 0xffffffff);
	CHECK(window_pixels(tile, dark, false)[0] == 0);
	tile.pixels.assign(256, 0);
	CHECK(window_pixels(tile, dark, true)[100] == 0);
}


int
main()
{
	test_packing();
	test_loading();
	test_folder();
	test_damage();
	test_text();
	test_speaker();
	test_window_pictures();
	printf("files_test: ok\n");
	return 0;
}
