/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Makes the files of the made-up game, with packers of its own.
 */


#include "MadeUpFiles.h"

#include <algorithm>
#include <string.h>
#include <utility>


void
put16(Bytes& out, int value)
{
	out.push_back((uint8_t)value);
	out.push_back((uint8_t)(value >> 8));
}


void
put32(Bytes& out, uint32_t value)
{
	put16(out, (int)(value & 0xffff));
	put16(out, (int)(value >> 16));
}


// #pragma mark - packers


Bytes
pack_lzw(const Bytes& data)
{
	Bytes out;
	put32(out, (uint32_t)data.size());
	put16(out, 12);
	uint32_t bits = 0;
	int count = 0;
	int width = 9;
	const auto put = [&](int code) {
		bits = bits << width | (uint32_t)code;
		count += width;
		while (count >= 8) {
			count -= 8;
			out.push_back((uint8_t)(bits >> count));
		}
	};
	std::map<std::pair<int, int>, int> strings;
	int next = 258;
	int readerNext = 257;
	int code = -1;
	const auto written = [&]() {
		// What the reader has after this code.
		if (readerNext < 4096)
			readerNext++;
		if (width < 12 && readerNext == (1 << width) - 1)
			width++;
	};
	for (const uint8_t byte : data) {
		if (code < 0) {
			code = byte;
			continue;
		}
		const auto found = strings.find({ code, byte });
		if (found != strings.end()) {
			code = found->second;
			continue;
		}
		put(code);
		written();
		if (next < 4096)
			strings[{ code, byte }] = next++;
		code = byte;
	}
	if (code >= 0) {
		put(code);
		written();
	}
	put(257);
	if (count > 0)
		out.push_back((uint8_t)(bits << (8 - count)));
	return out;
}


Bytes
pack_words(const Bytes& data)
{
	Bytes out;
	put32(out, (uint32_t)data.size());
	const auto word = [&](size_t at) {
		return data[at] | data[at + 1] << 8;
	};
	for (size_t i = 0; i < data.size();) {
		size_t count = 1;
		while (i + 2 * count < data.size() && word(i + 2 * count) == word(i)
			&& count < 0xffff)
			count++;
		if (count > 3 || word(i) == 0xfefe) {
			put16(out, 0xfefe);
			put16(out, (int)count);
			put16(out, word(i));
			i += 2 * count;
		} else {
			put16(out, word(i));
			i += 2;
		}
	}
	return out;
}


Bytes
pack_runs(const Bytes& data)
{
	Bytes out;
	put32(out, (uint32_t)data.size());
	for (size_t i = 0; i < data.size();) {
		size_t count = 1;
		while (i + count < data.size() && data[i + count] == data[i]
			&& count < 130)
			count++;
		if (count >= 3) {
			out.push_back((uint8_t)(count - 3));
			out.push_back(data[i]);
		} else {
			out.push_back((uint8_t)(127 + count));
			out.insert(out.end(), data.begin() + i, data.begin() + i + count);
		}
		i += count;
	}
	return out;
}


namespace {


// The codes as the published description writes them.
std::string
binary(int value, int width)
{
	std::string text;
	for (int i = width - 1; i >= 0; i--)
		text += (value >> i & 1) != 0 ? '1' : '0';
	return text;
}


std::string
length_code(int length)
{
	static const char* const kCodes[] = { "10", "11", "000", "0010", "0011",
		"0100", "01010", "01011", "01100", "011010", "011011", "0111010",
		"0111011", "0111100", "01111010", "01111011", "01111100" };
	if (length <= 18)
		return kCodes[length - 2];
	return binary(0xfa + length - 19, 9);
}


std::string
distance_code(int high)
{
	if (high == 0)
		return "1";
	if (high <= 2)
		return binary(high - 1, 4);
	if (high <= 6)
		return binary(4 + high - 3, 5);
	if (high <= 13)
		return binary(16 + high - 7, 6);
	return binary(0x2e + high - 14, 7);
}


class ProgramPacker {
public:
	ProgramPacker() { _NewWord(); }

	void Bits(const std::string& bits)
	{
		for (const char bit : bits) {
			if (bit == '1')
				out[fWord + fUsed / 8] |= 1 << fUsed % 8;
			if (++fUsed == 16)
				_NewWord();
		}
	}

	Bytes	out;

private:
	void _NewWord()
	{
		fWord = out.size();
		fUsed = 0;
		put16(out, 0);
	}

	size_t	fWord;
	int		fUsed;
};


}	// namespace


Bytes
pack_program(const Bytes& data)
{
	ProgramPacker packer;
	std::map<uint32_t, size_t> places;
	const auto key = [&](size_t at) {
		return (uint32_t)(data[at] | data[at + 1] << 8 | data[at + 2] << 16);
	};
	// "Nothing" may stand anywhere.
	packer.Bits("1011100");
	packer.out.push_back(254);
	for (size_t i = 0; i < data.size();) {
		size_t length = 0;
		size_t distance = 0;
		if (i + 3 <= data.size()) {
			const auto found = places.find(key(i));
			if (found != places.end() && i - found->second < 32 * 256) {
				distance = i - found->second;
				while (i + length < data.size() && length < 278
					&& data[i + length] == data[i + length - distance])
					length++;
			}
		}
		if (length < 3 && i >= 1 && i + 2 <= data.size()
			&& data[i] == data[i - 1] && data[i + 1] == data[i]) {
			length = 2;
			distance = 1;
		}
		const size_t end = i + std::max((size_t)1, length);
		if (length == 0) {
			packer.Bits("0");
			packer.out.push_back(data[i]);
		} else {
			packer.Bits("1");
			if (length > 24) {
				packer.Bits("011100");
				packer.out.push_back((uint8_t)(length - 25));
			} else
				packer.Bits(length_code((int)length));
			if (length != 2)
				packer.Bits(distance_code((int)(distance >> 8)));
			packer.out.push_back((uint8_t)distance);
		}
		for (; i < end; i++) {
			if (i + 3 <= data.size())
				places[key(i)] = i;
		}
	}
	packer.Bits("1011100");
	packer.out.push_back(255);
	return packer.out;
}


// #pragma mark - levels


Level
make_room(int width, int height)
{
	Level level;
	level.width = width;
	level.height = height;
	level.tiles.assign(width * height, kTileEmpty);
	level.objects.assign(width * height, 0);
	for (int row = 0; row < height; row++) {
		for (int column = 0; column < width; column++) {
			if (row < 2 || column < 2 || row >= height - 3
				|| column >= width - 2)
				level.SetTile(column, row, kSolid);
		}
	}
	return level;
}


Bytes
level_file(const Level& level)
{
	Bytes data;
	const int squares = level.width * level.height;
	const int layer = (squares * 2 + 15) / 16 * 16;
	put16(data, level.width);
	put16(data, level.height);
	put16(data, 2);
	for (int i = 0; i < 4; i++)
		put16(data, 0);
	put16(data, layer);
	data.resize(32);
	for (const uint16_t tile : level.tiles)
		put16(data, tile);
	data.resize(32 + layer);
	for (const uint16_t object : level.objects)
		put16(data, object);
	data.resize(32 + 2 * layer);
	return pack_words(data);
}


// #pragma mark - the pictures


namespace {


const int kPictureWidth = 4;
	// bytes
const int kPictureHeight = 10;
const int kSpriteHeight = 24;


// A picture in one colour, in planes.
void
paint(Bytes& planes, size_t planeSize, size_t place, size_t size, int colour)
{
	for (int plane = 0; plane < 4; plane++) {
		if ((colour >> plane & 1) != 0)
			memset(&planes[plane * planeSize + place], 0xff, size);
	}
}


void
make_pictures(MadeUpFiles& made)
{
	const size_t characters = 0;
	const size_t tiles = 256 * 8;
	const size_t pictures = tiles + kTileCount * 32;
	const size_t pictureSize = kPictureWidth * kPictureHeight;
	const size_t latchPlane = pictures + kPictureCount * pictureSize;
	Bytes latch(latchPlane * 4);
	for (int i = 0; i < 256; i++)
		paint(latch, latchPlane, characters + i * 8, 8, i == ' ' ? 15 : i % 7);
	for (int i = 0; i < kTileCount; i++)
		paint(latch, latchPlane, tiles + i * 32, 32, i % 16);
	for (int i = 0; i < kPictureCount; i++)
		paint(latch, latchPlane, pictures + i * pictureSize, pictureSize, i % 16);
	// Something that is not one colour.
	latch[tiles] = 0xa5;

	const size_t spriteSize = 2 * kSpriteHeight;
	const size_t spriteStep = (spriteSize + 15) / 16 * 16;
	const size_t spritePlane = kSpriteCount * spriteStep;
	Bytes sprites(spritePlane * 5);
	for (int i = 0; i < kSpriteCount; i++) {
		paint(sprites, spritePlane, i * spriteStep, spriteSize, 1 + i % 15);
		// The first row is clear.
		sprites[4 * spritePlane + i * spriteStep] = 0xff;
		sprites[4 * spritePlane + i * spriteStep + 1] = 0xff;
	}

	Bytes head;
	const size_t headSize = 4 * 4 + 5 * 6 + 6 * 1 + 2;
	const size_t pictureList = 64;
	const size_t spriteList = pictureList + kPictureCount * 16;
	put32(head, (uint32_t)latchPlane);
	put32(head, (uint32_t)spritePlane);
	put32(head, (uint32_t)pictureList);
	put32(head, (uint32_t)spriteList);
	put16(head, 256);
	put32(head, (uint32_t)characters);
	for (int i = 0; i < 2; i++) {
		put16(head, 0);
		put32(head, 0);
	}
	put16(head, kTileCount);
	put32(head, (uint32_t)tiles);
	put16(head, kPictureCount);
	put32(head, (uint32_t)pictures);
	put16(head, kSpriteCount);
	put32(head, 0);
	put16(head, 3);
	CHECK(head.size() <= headSize && headSize <= pictureList);
	head.resize(pictureList);
	for (int i = 0; i < kPictureCount; i++) {
		put16(head, kPictureWidth);
		put16(head, kPictureHeight);
		put32(head, (uint32_t)(i * pictureSize));
		head.resize(head.size() + 8);
	}
	for (int i = 0; i < kSpriteCount; i++) {
		// The box: 12 pixels wide, and down to the last row; that of the
		// things that fly is lower.
		const bool small = i >= kSpriteShot && i <= kSpriteIcePiece;
		const size_t start = head.size();
		put16(head, 2);
		put16(head, kSpriteHeight);
		put16(head, 0);
		put16(head, (int)(i * spriteStep / 16));
		put16(head, 2 * kPixel);
		put16(head, 0);
		put16(head, 14 * kPixel - 1);
		put16(head, (small ? 8 : kSpriteHeight) * kPixel - 1);
		head.resize(start + 4 * 32);
	}
	made.files["EGAHEAD.CK1"] = head;
	made.files["EGALATCH.CK1"] = pack_lzw(latch);
	made.files["EGASPRIT.CK1"] = pack_lzw(sprites);
}


// #pragma mark - the program and the sounds


void
make_program(MadeUpFiles& made)
{
	struct Kind {
		int		tile;
		int		action;
		int		top;
		int		others;
	};
	const Kind kinds[] = {
		{ kSolid, 0, 1, 1 }, { kPlatform, 0, 1, 0 },
		{ kSlipperyFloor, 0, 2, 1 }, { kSlidingFloor, 0, 3, 1 },
		{ kSpikes, 1, 0, 0 }, { kYellowDoor, 2, 1, 1 },
		{ kYellowDoorLow, 2, 1, 1 }, { kPoints1000, 9, 0, 0 },
		{ kJoystick, 11, 0, 0 }, { kBattery, 12, 0, 0 },
		{ kVacuum, 13, 0, 0 }, { kEverclear, 14, 0, 0 },
		{ kRaygunTile, 15, 0, 0 }, { kPogoTile, 16, 0, 0 },
		{ kExitTile, 17, 0, 0 }, { kYellowKey, 18, 0, 0 },
		{ kStatueTile, 22, 0, 0 }, { kSecretTile, 24, 0, 0 },
		{ kFrontTile, -1, 0, 0 }, { kDarkPoints, 7, 0, 0 },
		{ kTileStoneTop, 0, 1, 1 }, { kTileStoneTop + 1, 0, 1, 1 }
	};
	Bytes& program = made.program;
	program.assign(100132, 0);
	const auto set = [&](size_t place, int value) {
		program[place] = (uint8_t)value;
		program[place + 1] = (uint8_t)(value >> 8);
	};
	const size_t tables = 0x1340a;
	const size_t table = kTileCount * 2;
	for (int i = 0; i < kTileCount; i++) {
		const bool moves = i >= kMovingTile && i < kMovingTile + 4;
		set(tables + i * 2, moves ? 4 : 1);
	}
	for (const Kind& kind : kinds) {
		set(tables + table + kind.tile * 2, kind.action);
		set(tables + 2 * table + kind.tile * 2, kind.top);
		for (int i = 3; i < 6; i++)
			set(tables + i * table + kind.tile * 2, kind.others);
	}
	const int points[] = { 500, 100, 200, 1000, 5000 };
	for (int i = 0; i < 5; i++)
		set(0x1538e + i * 2, points[i]);
	for (const size_t place : { 0x15398, 0x15432, 0x154cc, 0x15566, 0x15600,
			0x15658, 0x156f3 })
		memcpy(&program[place], "A\0B", 3);
	// Teleporters: column, row, kind.
	for (int i = 0; i < 3; i++) {
		set(0x15bf6 + i * 10 + 1, (6 + 10 * i) * 16);
		set(0x15bf6 + i * 10 + 4 + 1, 8 * 16);
		set(0x15bf6 + i * 10 + 8, i % 2);
	}
	for (const size_t place : { 0x15c96, 0x15cd2, 0x15d7e }) {
		for (int i = 0; i < 5; i++) {
			set(place + i * 4, 3);
			set(place + i * 4 + 2, i < 4 ? i : -3);
		}
		// One after the last: it is not used.
		set(place + 20, 9);
	}
	// The 28 pieces of the ending: "A one\n", "B one\n" and so on.
	for (int i = 0; i < 28; i++) {
		const char piece[] = { (char)('A' + i), ' ', 'o', 'n', 'e', '\n', 0 };
		memcpy(&program[0x15f3c + i * sizeof(piece)], piece, sizeof(piece));
	}
	for (int i = 0; i < 11; i++)
		program[0x16286 + 2 * i] = (uint8_t)('a' + i);

	Bytes file(800, 0x5a);
	const Bytes packed = pack_program(program);
	file.insert(file.end(), packed.begin(), packed.end());
	CHECK(file.size() <= 49684);
	file.resize(49684);
	made.files["KEEN1.EXE"] = file;
}


void
make_sounds(MadeUpFiles& made)
{
	Bytes file = { 'S', 'N', 'D', 0 };
	put16(file, 0);
	put16(file, kSoundCount);
	file.resize(16);
	const size_t values = 16 + kSoundCount * 16;
	for (int i = 0; i < kSoundCount; i++) {
		put16(file, (int)(values + (i < 41 ? i * 12 : 0)));
		file.push_back((uint8_t)(i + 1));
		file.resize(16 + (i + 1) * 16);
	}
	for (int i = 0; i < 41; i++) {
		for (int j = 0; j < 5; j++)
			put16(file, j == 2 ? 0 : 1000 + 100 * i);
		put16(file, 0xffff);
	}
	made.files["SOUNDS.CK1"] = file;
}


}	// namespace


MadeUpFiles::MadeUpFiles()
{
	make_program(*this);
	make_pictures(*this);
	make_sounds(*this);

	Level level = make_room(40, 20);
	level.objects[14 * 40 + 5] = kObjectStart;
	char name[32];
	for (int i = 1; i <= kLevelCount; i++) {
		snprintf(name, sizeof(name), "LEVEL%02d.CK1", i);
		files[name] = level_file(level);
	}
	Level map = make_room(60, 60);
	map.objects[4 * 60 + 4] = kObjectStart;
	files["LEVEL80.CK1"] = level_file(map);
	files["LEVEL81.CK1"] = level_file(make_room(100, 40));
	files["LEVEL90.CK1"] = level_file(make_room(130, 20));

	Bytes finale(4 * 8192);
	for (size_t i = 0; i < 2000; i++)
		finale[i * 7] = (uint8_t)i;
	files["FINALE.CK1"] = pack_runs(finale);
	const auto text = [](const char* string) {
		return Bytes(string, string + strlen(string));
	};
	files["STORYTXT.CK1"] = text("~A head\r\n\r\nSome words that go on for"
		" more than one line of the page, so\r\nthey are laid out again."
		"\x1a hidden");
	files["HELPTEXT.CK1"] = text("Help");
	files["ENDTEXT.CK1"] = text("The end");
}


bool
MadeUpFiles::Read(const std::string& name, Bytes& data)
{
	const auto found = files.find(name);
	if (found == files.end())
		return false;
	data = found->second;
	return true;
}
