/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Files in the layout of the game's, with made-up contents.
 */


#include "MadeUpFiles.h"

#include <string.h>

#include <algorithm>


using namespace TinRocket;


namespace MadeUp {


namespace {


const size_t kTileTableAt = 0x1340A;
const size_t kPointsAt = 0x1538E;
const size_t kStatueTextAt = 0x15398;
const size_t kProgramSize = 0x18000;
const int32_t kTiles = TileTable::kTileCount;
const int32_t kSprites = 119;


void
add_long(ByteVector& bytes, uint32_t value)
{
	add_word(bytes, value & 0xFFFF);
	add_word(bytes, value >> 16);
}


void
set_long(ByteVector& bytes, size_t offset, uint32_t value)
{
	set_word(bytes, offset, value & 0xFFFF);
	set_word(bytes, offset + 2, value >> 16);
}


// The header of a DOS program of `headerSize` bytes before `image`.
ByteVector
with_header(const ByteVector& image, size_t headerSize)
{
	ByteVector file(headerSize, 0);
	size_t size = headerSize + image.size();
	file[0] = 'M';
	file[1] = 'Z';
	set_word(file, 2, size % 512);
	set_word(file, 4, (size + 511) / 512);
	set_word(file, 8, headerSize / 16);
	set_word(file, 14, 0x4000);
	set_word(file, 16, 0x0400);
	file.insert(file.end(), image.begin(), image.end());
	return file;
}


void
set_tile(ByteVector& image, int32_t tile, int32_t action, int32_t top,
	int32_t right, int32_t bottom, int32_t left)
{
	const int32_t values[5] = { action, top, right, bottom, left };
	for (int32_t i = 0; i < 5; i++) {
		set_word(image, kTileTableAt + ((i + 1) * kTiles + tile) * 2,
			(uint16_t)values[i]);
	}
}


// Packs without looking for strings: every byte is a code of its own. The
// reader's table grows all the same, so the codes get wider.
ByteVector
pack(const ByteVector& bytes)
{
	ByteVector packed;
	add_long(packed, bytes.size());
	add_word(packed, 12);
	uint32_t width = 9;
	uint32_t next = 258;
	uint32_t bits = 0;
	uint32_t count = 0;
	for (size_t i = 0; i < bytes.size(); i++) {
		bits = (bits << width) | bytes[i];
		count += width;
		while (count >= 8) {
			count -= 8;
			packed.push_back((uint8_t)(bits >> count));
		}
		if (i > 0 && next < 4096)
			next++;
		if (next + 1 >= (1u << width) && width < 12)
			width++;
	}
	packed.push_back((uint8_t)(bits << (8 - count)));
	return packed;
}


struct Sign {
	char		sign;
	uint16_t	tile;
	uint16_t	object;
};

const Sign kSigns[] = {
	{ '#', kSolid, 0 }, { '=', kPlatform, 0 }, { '!', kDeadly, 0 },
	{ 'D', kDoor, 0 }, { 'k', kKey, 0 }, { '$', kPoints, 0 },
	{ 'p', kPart, 0 }, { 'r', kRaygun, 0 }, { 'o', kPogo, 0 },
	{ 'E', kExit, 0 }, { 'S', kStatue, 0 }, { 'X', kSecret, 0 },
	{ 'i', kIce, 0 }, { 'f', kInFront, 0 }, { 'y', 0, 1 }, { 'g', 0, 2 },
	{ 'v', 0, 3 }, { 'b', 0, 4 }, { 't', 0, 5 }, { 'c', 0, 6 },
	{ 'j', 0, 10 }, { 'P', 0, 255 }, { 'R', 0, 20 }, { 'T', 0, 0x26 },
	{ 'B', 0, 0x8001 }, { 'x', 477, 0 }
};


}	// namespace


void
add_word(ByteVector& bytes, uint32_t value)
{
	bytes.push_back((uint8_t)value);
	bytes.push_back((uint8_t)(value >> 8));
}


void
set_word(ByteVector& bytes, size_t offset, uint32_t value)
{
	bytes[offset] = (uint8_t)value;
	bytes[offset + 1] = (uint8_t)(value >> 8);
}


ByteVector
program()
{
	ByteVector image(kProgramSize, 0);
	for (int32_t tile = 0; tile < kTiles; tile++)
		set_word(image, kTileTableAt + tile * 2, 1);
	set_word(image, kTileTableAt + kMoving * 2, 4);
	set_tile(image, kSolid, 0, 1, 1, 1, 1);
	set_tile(image, kPlatform, 0, 1, 0, 0, 0);
	set_tile(image, kDeadly, kTileDeadly, 0, 0, 0, 0);
	set_tile(image, kDoor, kTileFirstDoor, 0, 1, 0, 1);
	set_tile(image, kKey, kTileFirstKey, 0, 0, 0, 0);
	set_tile(image, kPoints, kTileFirstPoints, 0, 0, 0, 0);
	set_tile(image, kPart, kTileFirstPart, 0, 0, 0, 0);
	set_tile(image, kRaygun, kTileRaygun, 0, 0, 0, 0);
	set_tile(image, kPogo, kTilePogo, 0, 0, 0, 0);
	set_tile(image, kExit, kTileExit, 0, 0, 0, 0);
	set_tile(image, kStatue, kTileStatue, 0, 0, 0, 0);
	set_tile(image, kSecret, kTileSecret, 0, 0, 0, 0);
	set_tile(image, kIce, 0, kTopIce, 1, 1, 1);
	set_tile(image, kInFront, kTileInFront, 0, 0, 0, 0);
	set_tile(image, 477, 0, 1, 1, 1, 1);
	for (int32_t i = 0; i < 5; i++)
		set_word(image, kPointsAt + i * 2, 100 * (i + 1));

	static const char kTexts[] = "A sign\0says:  \0      \0Hello there\0"
		"and goodbye.\0Another\0sign says:\0  \0Second text.\0";
	memcpy(&image[kStatueTextAt], kTexts, sizeof(kTexts));
	return with_header(image, 512);
}


ByteVector
packed_program()
{
	static const uint8_t kStub[] = {
		0x8C, 0xC8,					// mov ax, cs
		0x05, 0x00, 0x30,			// add ax, 3000h
		0x8E, 0xC0,					// mov es, ax
		0x0E, 0x1F,					// push cs, pop ds
		0x31, 0xF6, 0x31, 0xFF,		// xor si, si, xor di, di
		0xB9, 0x80, 0x00,			// mov cx, 80h
		0xFC, 0xF3, 0xA4,			// cld, rep movsb
		0x50,						// push ax
		0xBB, 0x19, 0x00,			// mov bx, 19h
		0x53, 0xCB,					// push bx, retf
		// 19h, up in memory now: a table of ones and five points
		0x8C, 0xC8,					// mov ax, cs
		0x2D, 0xC0, 0x1C,			// sub ax, 3000h - 1340h
		0x8E, 0xC0,					// mov es, ax
		0xBF, 0x0A, 0x00,			// mov di, 0Ah
		0xB9, 0x63, 0x02,			// mov cx, 611
		0xB8, 0x01, 0x00,			// mov ax, 1
		0xF3, 0xAB,					// rep stosw
		0xBF, 0x8E, 0x1F,			// mov di, 1F8Eh
		0xB9, 0x05, 0x00,			// mov cx, 5
		0xF3, 0xAB,					// rep stosw
		0x8C, 0xC8,					// mov ax, cs
		0x2D, 0x00, 0x30,			// sub ax, 3000h
		0x50, 0x31, 0xDB, 0x53,		// push ax, xor bx, bx, push bx
		0xCB						// retf
	};
	ByteVector image(kStub, kStub + sizeof(kStub));
	image.resize(1024, 0);
	ByteVector file = with_header(image, 64);
	memcpy(&file[30], "PKLITE", 6);
	return file;
}


ByteVector
sounds()
{
	// Forty sounds of four steps: a wave, silence, a wave, the end.
	const size_t count = 40;
	const size_t data = 16 * (count + 2);
	ByteVector file(data, 0);
	memcpy(&file[0], "SND", 4);
	for (size_t i = 1; i <= count; i++) {
		set_word(file, i * 16, file.size());
		file[i * 16 + 2] = (uint8_t)i;
		file[i * 16 + 3] = 8;
		memcpy(&file[i * 16 + 4], "MADEUP", 6);
		add_word(file, 1193);
		add_word(file, 0);
		add_word(file, 2386);
		add_word(file, 0xFFFF);
	}
	return file;
}


PictureFiles
pictures(bool packed)
{
	const uint32_t letters = 128;
	const uint32_t tilesAt = letters * 8;
	const uint32_t bitmapAt = tilesAt + kTiles * 32;
	const uint32_t tilePlane = bitmapAt + 64;
	const uint32_t spritePlane = kSprites * 32;
	const uint32_t spriteTable = 80;

	PictureFiles files;
	files.head.assign(spriteTable + kSprites * 128, 0);
	set_long(files.head, 0, tilePlane);
	set_long(files.head, 4, spritePlane);
	set_long(files.head, 8, 64);
	set_long(files.head, 12, spriteTable);
	set_word(files.head, 16, letters);
	set_word(files.head, 34, kTiles);
	set_long(files.head, 36, tilesAt);
	set_word(files.head, 40, 1);
	set_long(files.head, 42, bitmapAt);
	set_word(files.head, 46, kSprites);
	set_word(files.head, 52, packed ? 3 : 0);
	set_word(files.head, 64, 8);
	set_word(files.head, 66, 8);
	for (int32_t i = 0; i < kSprites; i++) {
		// 16 by 16 pixels, of which 12 by 16 touch things; the shots
		// are flatter.
		uint32_t height = i >= 108 && i <= 111 ? 4 : 16;
		size_t entry = spriteTable + i * 128;
		set_word(files.head, entry, 2);
		set_word(files.head, entry + 2, height);
		set_word(files.head, entry + 6, i * 2);
		set_word(files.head, entry + 8, 2 << 8);
		set_word(files.head, entry + 10, 0);
		set_word(files.head, entry + 12, 13 << 8);
		set_word(files.head, entry + 14, (height - 1) << 8);
	}
	files.tiles.assign(tilePlane * 4, 0);
	for (size_t i = 0; i < files.tiles.size(); i++)
		files.tiles[i] = (uint8_t)(i * 7 + i / 256);
	files.sprites.assign(spritePlane * 5, 0);
	for (size_t i = 0; i < spritePlane * 4; i++)
		files.sprites[i] = (uint8_t)(i * 5);
	if (packed) {
		files.tiles = pack(files.tiles);
		files.sprites = pack(files.sprites);
	}
	return files;
}


ByteVector
raw_map(int32_t width, int32_t height, const std::vector<uint16_t>& tiles,
	const std::vector<uint16_t>& objects)
{
	std::vector<uint16_t> words(16, 0);
	words[0] = (uint16_t)width;
	words[1] = (uint16_t)height;
	words[7] = (uint16_t)(tiles.size() * 2);
	words.insert(words.end(), tiles.begin(), tiles.end());
	words.insert(words.end(), objects.begin(), objects.end());

	ByteVector packed;
	add_long(packed, words.size() * 2);
	for (size_t i = 0; i < words.size();) {
		size_t run = 1;
		while (i + run < words.size() && words[i + run] == words[i])
			run++;
		if (run > 3 || words[i] == 0xFEFE) {
			add_word(packed, 0xFEFE);
			add_word(packed, run);
			add_word(packed, words[i]);
		} else {
			run = 1;
			add_word(packed, words[i]);
		}
		i += run;
	}
	return packed;
}


ByteVector
map(const std::vector<std::string>& lines)
{
	size_t width = 0;
	for (size_t i = 0; i < lines.size(); i++)
		width = std::max(width, lines[i].size());
	std::vector<uint16_t> tiles(width * lines.size(), 0);
	std::vector<uint16_t> objects(width * lines.size(), 0);
	for (size_t row = 0; row < lines.size(); row++) {
		for (size_t column = 0; column < lines[row].size(); column++) {
			char sign = lines[row][column];
			size_t at = row * width + column;
			if (sign >= '1' && sign <= '9')
				objects[at] = (uint16_t)(sign - '0');
			// In a level the hero starts half a tile lower than his place.
			if (sign == 'H' && row > 0)
				objects[at - width] = 255;
			for (size_t i = 0; i < sizeof(kSigns) / sizeof(kSigns[0]); i++) {
				if (kSigns[i].sign == sign) {
					tiles[at] = kSigns[i].tile;
					objects[at] = kSigns[i].object;
				}
			}
		}
	}
	return raw_map((int32_t)width, (int32_t)lines.size(), tiles, objects);
}


bool
load(GameData& data)
{
	PictureFiles files = pictures(false);
	return data.program.Load(program())
		&& data.pictures.Load(files.head, files.tiles, files.sprites)
		&& data.tones.Load(sounds());
}


}	// namespace MadeUp
