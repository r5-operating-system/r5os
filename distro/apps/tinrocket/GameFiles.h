/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: finding and reading the person's own game files. They are
 * only read, from the folder where they are. What is wrong with a folder is
 * told by name, so that the person can put it right.
 */
#ifndef GAME_FILES_H
#define GAME_FILES_H


#include "GameTypes.h"

#include <string>
#include <vector>


namespace TinRocket {


enum FilesResult {
	kFilesRead,
	kFilesNoFolder,
	kFilesMissing,
		// `names`: which ones
	kFilesDamaged,
		// `names`: the first one that could not be read
	kFilesOtherVersion
		// KEEN1.EXE is not the version this game knows
};

struct FilesReport {
			FilesResult			result;
			std::vector<std::string> names;
};


// Reads all files of the first episode in `folder` into `data`. The case of
// the names does not matter.
FilesReport load_game_files(const char* folder, GameData& data);


}	// namespace TinRocket


#endif	// GAME_FILES_H
