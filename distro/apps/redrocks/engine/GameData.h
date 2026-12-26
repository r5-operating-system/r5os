/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Everything the program needs of the person's own files, read and checked
 * once when it starts. Nothing of it is ever written to a disk.
 */
#ifndef REDROCKS_GAME_DATA_H
#define REDROCKS_GAME_DATA_H


#include <string>
#include <vector>

#include "Bytes.h"
#include "Numbers.h"


// A pixel is one of the 16 colours, or this.
static const uint8_t kClear = 255;


struct Picture {
	int						width = 0;
	int						height = 0;
	std::vector<uint8_t>	pixels;
};

// The collision box of a sprite, from its place, in 1/256 pixel.
struct Box {
	int32_t					left = 0;
	int32_t					top = 0;
	int32_t					right = 0;
	int32_t					bottom = 0;
};

struct Sprite {
	Picture					picture;
	Box						box;
};

struct TileInfo {
	int						pictures = 1;
	int						first = 0;
		// the first tile of the group of pictures that this one is in
	int						action = 0;
	int						top = 0;
	int						right = 0;
	int						bottom = 0;
	int						left = 0;

	bool IsInFront() const
	{
		return action == kActionInFront || action == kActionInFrontWithHoles;
	}
	bool IsDoor() const
	{
		return action >= kActionFirstDoor && action <= kActionLastDoor;
	}
};

struct Sound {
	int						priority = 0;
	std::vector<uint16_t>	values;
		// one for a tick: 0 is silence, else the divider of the tone
};

struct Level {
	int						width = 0;
	int						height = 0;
	std::vector<uint16_t>	tiles;
	std::vector<uint16_t>	objects;

	int Tile(int column, int row) const
	{
		return _Inside(column, row) ? tiles[row * width + column] : 0;
	}
	int Object(int column, int row) const
	{
		return _Inside(column, row) ? objects[row * width + column] : 0;
	}
	void SetTile(int column, int row, int tile)
	{
		if (_Inside(column, row))
			tiles[row * width + column] = (uint16_t)tile;
	}

private:
	bool _Inside(int column, int row) const
	{
		return column >= 0 && row >= 0 && column < width && row < height;
	}
};

// A place a teleporter leads to.
struct TeleporterPlace {
	int32_t					x = 0;
	int32_t					y = 0;
	int						kind = 0;
};

struct PathStep {
	int						dx = 0;
	int						dy = 0;
};

typedef std::vector<PathStep> FlightPath;

enum {
	kPathArrive = 0,
	kPathLast = 1,
	kPathLeave = 2,

	kPathCount = 3
};


struct GameData {
	// The pictures.
	std::vector<Picture>	characters;
	std::vector<Picture>	tiles;
	std::vector<Picture>	pictures;
	std::vector<Sprite>		sprites;
	Picture					finale;

	// The levels.
	Level					levels[kLevelCount];
	Level					map;
	Level					flight;
	Level					titleWorld;

	std::vector<Sound>		sounds;
		// sound 1 is the first

	// The texts, in the numbers of the game's own letters.
	Bytes					story;
	Bytes					help;
	Bytes					endText;

	// From the program file.
	TileInfo				tileInfo[kTileCount];
	int32_t					points[5] = {};
	std::string				messages[kLevelCount];
		// what the statue of that level says; lines end with \n
	TeleporterPlace			places[3];
	FlightPath				flightPaths[kPathCount];
	std::vector<std::string> endingTexts;
	std::vector<std::string> creditLines;
};


enum FilesStatus {
	kFilesGood = 0,
	kFilesMissing,
		// some are not there: their names
	kFilesOtherVersion,
		// KEEN1.EXE is not the one of version 1.34
	kFilesDamaged
		// they are there, but cannot be read: their names
};

// Where the files come from: a folder, or the test's own files.
class FileSource {
public:
	virtual					~FileSource() {}

	// False when there is no such file. `name` is in capitals; how it is
	// spelled in the folder does not matter.
	virtual	bool			Read(const std::string& name, Bytes& data) = 0;
};

class FolderSource : public FileSource {
public:
							FolderSource(const std::string& path);

	virtual	bool			Read(const std::string& name, Bytes& data);

private:
			std::string		fPath;
			std::vector<std::string> fNames;
};


// Reads all of them. `names` gets the files that are missing or damaged.
FilesStatus				load_game_data(FileSource& source, GameData& data,
							std::vector<std::string>& names);


// The parts of it, for the tests. Each returns false for damaged data.
bool					read_pictures(const Bytes& head, const Bytes& latch,
							const Bytes& sprites, GameData& data);
bool					read_level(const Bytes& packed, Level& level);
bool					read_sounds(const Bytes& file,
							std::vector<Sound>& sounds);
bool					read_full_picture(const Bytes& packed,
							Picture& picture);
bool					read_program(const Bytes& program, GameData& data);


#endif	// REDROCKS_GAME_DATA_H
