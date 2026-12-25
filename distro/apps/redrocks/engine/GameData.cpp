/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Finding, reading and checking the person's files.
 */


#include "GameData.h"

#include <dirent.h>
#include <stdio.h>
#include <strings.h>

#include "Unpack.h"


namespace {


const size_t kMaxFile = 1024 * 1024;

const char* const kProgram = "KEEN1.EXE";
const size_t kProgramSize = 49684;
	// version 1.34
const size_t kPackedStart = 800;
const size_t kUnpackedSize = 100132;

// Places in the unpacked program.
const size_t kPicturesTable = 0x1340a;
const size_t kPointsTable = 0x1538e;
const size_t kPlacesTable = 0x15bf6;
const size_t kPathTables[kPathCount] = { 0x15c96, 0x15cd2, 0x15d7e };
const size_t kEndingStart = 0x15f3c;
const size_t kEndingEnd = 0x1618a;
const size_t kCreditsTable = 0x16286;
const int kCreditLines = 11;

struct MessagePlace {
	int			level;
	size_t		place;
	int			lines;
};
const MessagePlace kMessages[] = {
	{ 2, 0x15398, 7 }, { 6, 0x15432, 7 }, { 9, 0x154cc, 7 },
	{ 10, 0x15566, 7 }, { 11, 0x15600, 4 }, { 12, 0x15658, 7 },
	{ 15, 0x156f3, 7 }
};

const size_t kLongestLine = 80;
const size_t kLongestPath = 1024;

// The smallest world that fills the view inside its border.
const int kSmallestWidth = 24;
const int kSmallestHeight = 17;
const int kLargestSide = 512;


bool
read_line(ByteReader& in, std::string& line)
{
	line.clear();
	while (true) {
		const char character = (char)in.U8();
		if (!in.IsGood())
			return false;
		if (character == '\0')
			return true;
		if (line.size() == kLongestLine)
			return false;
		line += character;
	}
}


bool
read_tile_info(const Bytes& program, TileInfo* tiles)
{
	ByteReader in(program, kPicturesTable);
	for (int property = 0; property < 6; property++) {
		for (int i = 0; i < kTileCount; i++) {
			TileInfo& tile = tiles[i];
			const int value = in.S16();
			bool good = value >= 0 && value <= 1;
			switch (property) {
				case 0:
					tile.pictures = value;
					good = value == 1 || value == 2 || value == 4;
					break;
				case 1:
					tile.action = value;
					good = value >= kActionInFrontWithHoles
						&& value <= kActionLast;
					break;
				case 2:
					tile.top = value;
					good = value >= kTopOpen && value <= kTopSliding;
					break;
				case 3:
					tile.right = value;
					break;
				case 4:
					tile.bottom = value;
					break;
				case 5:
					tile.left = value;
					break;
			}
			if (!in.IsGood() || !good)
				return false;
		}
	}

	// The groups of moving tiles stand behind each other in the table.
	for (int i = 0; i < kTileCount;) {
		const int pictures = tiles[i].pictures;
		bool whole = i + pictures <= kTileCount;
		for (int j = 0; whole && j < pictures; j++)
			whole = tiles[i + j].pictures == pictures;
		const int count = whole ? pictures : 1;
		for (int j = 0; j < count; j++) {
			tiles[i + j].first = i;
			tiles[i + j].pictures = count;
		}
		i += count;
	}
	return true;
}


bool
read_texts(const Bytes& program, GameData& data)
{
	std::string line;
	for (const MessagePlace& message : kMessages) {
		ByteReader in(program, message.place);
		std::string& text = data.messages[message.level - 1];
		text.clear();
		for (int i = 0; i < message.lines; i++) {
			if (!read_line(in, line))
				return false;
			text += line + '\n';
		}
	}

	ByteReader credits(program, kCreditsTable);
	data.creditLines.clear();
	for (int i = 0; i < kCreditLines; i++) {
		if (!read_line(credits, line))
			return false;
		data.creditLines.push_back(line);
	}

	ByteReader ending(program.data(), kEndingEnd, kEndingStart);
	data.endingTexts.clear();
	line.clear();
	while (ending.Remaining() > 0) {
		const char character = (char)ending.U8();
		if (character != '\0')
			line += character;
		if ((character == '\0' || ending.Remaining() == 0)
			&& !line.empty()) {
			data.endingTexts.push_back(line);
			line.clear();
		}
	}
	return true;
}


std::string
level_name(int number)
{
	char name[32];
	snprintf(name, sizeof(name), "LEVEL%02d.CK1", number);
	return name;
}


}	// namespace


// #pragma mark - the folder


FolderSource::FolderSource(const std::string& path)
	:
	fPath(path)
{
	DIR* directory = opendir(path.c_str());
	if (directory == NULL)
		return;
	while (dirent* entry = readdir(directory))
		fNames.push_back(entry->d_name);
	closedir(directory);
}


bool
FolderSource::Read(const std::string& name, Bytes& data)
{
	for (const std::string& found : fNames) {
		if (strcasecmp(found.c_str(), name.c_str()) != 0)
			continue;
		FILE* file = fopen((fPath + "/" + found).c_str(), "rb");
		if (file == NULL)
			continue;
		data.resize(kMaxFile);
		const size_t size = fread(data.data(), 1, data.size(), file);
		const bool good = ferror(file) == 0;
		fclose(file);
		data.resize(size);
		if (good)
			return true;
	}
	return false;
}


// #pragma mark - the parts


bool
read_level(const Bytes& packed, Level& level)
{
	const size_t kHeader = 32;
	Bytes data;
	if (!unpack_words(packed, data))
		return false;
	ByteReader head(data);
	level.width = head.U16();
	level.height = head.U16();
	const uint16_t layers = head.U16();
	head.Skip(4 * 2);
	const size_t layerSize = head.U16();
	const size_t squares = (size_t)level.width * level.height;
	if (!head.IsGood() || layers != 2 || level.width < kSmallestWidth
		|| level.height < kSmallestHeight || level.width > kLargestSide
		|| level.height > kLargestSide || layerSize < squares * 2)
		return false;

	ByteReader tiles(data, kHeader);
	ByteReader objects(data, kHeader + layerSize);
	level.tiles.resize(squares);
	level.objects.resize(squares);
	for (size_t i = 0; i < squares; i++) {
		level.tiles[i] = tiles.U16();
		level.objects[i] = objects.U16();
		if (level.tiles[i] >= kTileCount)
			return false;
	}
	return tiles.IsGood() && objects.IsGood();
}


bool
read_sounds(const Bytes& file, std::vector<Sound>& sounds)
{
	const uint16_t kEnd = 0xffff;
	ByteReader head(file);
	if (head.U8() != 'S' || head.U8() != 'N' || head.U8() != 'D'
		|| head.U8() != 0)
		return false;
	head.Skip(2);
	if (head.U16() != kSoundCount)
		return false;
	head.Skip(2 + 6);

	sounds.assign(kSoundCount, Sound());
	for (int i = 0; i < kSoundCount; i++) {
		const uint16_t place = head.U16();
		sounds[i].priority = head.U8();
		head.Skip(1 + 12);
		if (!head.IsGood())
			return false;
		if (i >= kSoundKeensLeft)
			continue;
			// the rest is empty
		ByteReader in(file, place);
		while (true) {
			const uint16_t value = in.U16();
			if (!in.IsGood())
				return false;
			if (value == kEnd)
				break;
			sounds[i].values.push_back(value);
		}
	}
	return true;
}


bool
read_program(const Bytes& program, GameData& data)
{
	if (program.size() < kUnpackedSize
		|| !read_tile_info(program, data.tileInfo)
		|| !read_texts(program, data))
		return false;

	ByteReader points(program, kPointsTable);
	for (int32_t& value : data.points)
		value = points.S16();
	ByteReader places(program, kPlacesTable);
	for (TeleporterPlace& place : data.places) {
		place.x = places.S32();
		place.y = places.S32();
		place.kind = places.S16();
	}
	if (!points.IsGood() || !places.IsGood())
		return false;

	for (int i = 0; i < kPathCount; i++) {
		ByteReader in(program, kPathTables[i]);
		FlightPath& path = data.flightPaths[i];
		path.clear();
		while (true) {
			PathStep step;
			step.dx = in.S16();
			step.dy = in.S16();
			if (!in.IsGood() || path.size() == kLongestPath)
				return false;
			if (step.dx == 0 && step.dy == 0)
				break;
			path.push_back(step);
		}
	}
	return true;
}


// #pragma mark - all of them


FilesStatus
load_game_data(FileSource& source, GameData& data,
	std::vector<std::string>& names)
{
	const char* const kHead = "EGAHEAD.CK1";
	const char* const kLatch = "EGALATCH.CK1";
	const char* const kSprites = "EGASPRIT.CK1";
	const char* const kSounds = "SOUNDS.CK1";
	const char* const kFinale = "FINALE.CK1";
	names.clear();

	struct LevelFile {
		std::string	name;
		Level*		level;
	};
	std::vector<LevelFile> levels;
	for (int i = 0; i < kLevelCount; i++)
		levels.push_back({ level_name(i + 1), &data.levels[i] });
	levels.push_back({ level_name(80), &data.map });
	levels.push_back({ level_name(81), &data.flight });
	levels.push_back({ level_name(90), &data.titleWorld });

	const auto read = [&](const std::string& name) {
		Bytes file;
		if (!source.Read(name, file))
			names.push_back(name);
		return file;
	};
	const Bytes program = read(kProgram);
	const Bytes head = read(kHead);
	const Bytes latch = read(kLatch);
	const Bytes sprites = read(kSprites);
	const Bytes sounds = read(kSounds);
	std::vector<Bytes> levelFiles;
	for (const LevelFile& level : levels)
		levelFiles.push_back(read(level.name));
	const Bytes finale = read(kFinale);
	data.story = read("STORYTXT.CK1");
	data.help = read("HELPTEXT.CK1");
	data.endText = read("ENDTEXT.CK1");
	if (!names.empty())
		return kFilesMissing;

	Bytes unpacked;
	if (program.size() != kProgramSize)
		return kFilesOtherVersion;
	if (!unpack_program(program, kPackedStart, kUnpackedSize, unpacked)
		|| !read_program(unpacked, data))
		names.push_back(kProgram);
	if (!read_pictures(head, latch, sprites, data)) {
		names.push_back(kHead);
		names.push_back(kLatch);
		names.push_back(kSprites);
	}
	if (!read_sounds(sounds, data.sounds))
		names.push_back(kSounds);
	for (size_t i = 0; i < levels.size(); i++) {
		if (!read_level(levelFiles[i], *levels[i].level))
			names.push_back(levels[i].name);
	}
	if (!read_full_picture(finale, data.finale))
		names.push_back(kFinale);
	return names.empty() ? kFilesGood : kFilesDamaged;
}
