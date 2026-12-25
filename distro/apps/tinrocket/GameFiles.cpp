/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: finding and reading the person's own game files.
 */


#include "GameFiles.h"

#include <dirent.h>
#include <stdio.h>
#include <strings.h>
#include <sys/stat.h>


namespace TinRocket {


namespace {


const char* const kProgram = "KEEN1.EXE";
const char* const kPictureHead = "EGAHEAD.CK1";
const char* const kTilePictures = "EGALATCH.CK1";
const char* const kSpritePictures = "EGASPRIT.CK1";
const char* const kSounds = "SOUNDS.CK1";
const char* const kWorldMap = "LEVEL80.CK1";
const char* const kTitleMap = "LEVEL90.CK1";

const off_t kLargestFile = 1024 * 1024;
	// the largest one of the game is a tenth of it


std::string
level_name(int32_t level)
{
	char name[16];
	snprintf(name, sizeof(name), "LEVEL%02d.CK1", (int)level);
	return name;
}


std::vector<std::string>
needed_names()
{
	const char* const kNames[] = { kProgram, kPictureHead, kTilePictures,
		kSpritePictures, kSounds };
	std::vector<std::string> names(kNames,
		kNames + sizeof(kNames) / sizeof(kNames[0]));
	for (int32_t level = 1; level <= kLevelCount; level++)
		names.push_back(level_name(level));
	names.push_back(kWorldMap);
	names.push_back(kTitleMap);
	return names;
}


bool
read_file(const std::string& path, ByteVector& bytes)
{
	bytes.clear();
	struct stat info;
	if (stat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)
		|| info.st_size <= 0 || info.st_size > kLargestFile)
		return false;
	FILE* file = fopen(path.c_str(), "rb");
	if (file == NULL)
		return false;
	bytes.resize((size_t)info.st_size);
	size_t count = fread(&bytes[0], 1, bytes.size(), file);
	fclose(file);
	return count == bytes.size();
}


// The files of one folder, by the names the game gives them.
class Folder {
public:
	Folder(const char* path)
		:
		fPath(path),
		fOpened(false)
	{
		DIR* directory = opendir(path);
		if (directory == NULL)
			return;
		fOpened = true;
		std::vector<std::string> needed = needed_names();
		while (struct dirent* entry = readdir(directory)) {
			for (size_t i = 0; i < needed.size(); i++) {
				if (strcasecmp(entry->d_name, needed[i].c_str()) == 0) {
					fNames.push_back(needed[i]);
					fEntries.push_back(entry->d_name);
				}
			}
		}
		closedir(directory);
	}

	bool IsOpened() const
	{
		return fOpened;
	}

	std::string PathOf(const std::string& name) const
	{
		for (size_t i = 0; i < fNames.size(); i++) {
			if (fNames[i] == name)
				return fPath + "/" + fEntries[i];
		}
		return "";
	}

	bool Read(const std::string& name, ByteVector& bytes) const
	{
		return read_file(PathOf(name), bytes);
	}

private:
	std::string					fPath;
	bool						fOpened;
	std::vector<std::string>	fNames;
	std::vector<std::string>	fEntries;
};


FilesReport
failed(FilesResult result, const std::string& name)
{
	FilesReport report;
	report.result = result;
	report.names.push_back(name);
	return report;
}


}	// namespace


FilesReport
load_game_files(const char* path, GameData& data)
{
	Folder folder(path);
	if (!folder.IsOpened())
		return failed(kFilesNoFolder, path);

	FilesReport report;
	report.result = kFilesMissing;
	std::vector<std::string> needed = needed_names();
	for (size_t i = 0; i < needed.size(); i++) {
		if (folder.PathOf(needed[i]).empty())
			report.names.push_back(needed[i]);
	}
	if (!report.names.empty())
		return report;

	ByteVector file;
	if (!folder.Read(kProgram, file))
		return failed(kFilesDamaged, kProgram);
	if (!data.program.Load(file))
		return failed(kFilesOtherVersion, kProgram);

	ByteVector head;
	ByteVector tiles;
	ByteVector sprites;
	if (!folder.Read(kPictureHead, head))
		return failed(kFilesDamaged, kPictureHead);
	if (!folder.Read(kTilePictures, tiles))
		return failed(kFilesDamaged, kTilePictures);
	if (!folder.Read(kSpritePictures, sprites))
		return failed(kFilesDamaged, kSpritePictures);
	if (!data.pictures.Load(head, tiles, sprites))
		return failed(kFilesDamaged, kPictureHead);
	if (!folder.Read(kSounds, file) || !data.tones.Load(file))
		return failed(kFilesDamaged, kSounds);

	for (int32_t level = 1; level <= kLevelCount; level++) {
		std::string name = level_name(level);
		if (!folder.Read(name, file) || !data.levels[level - 1].Load(file))
			return failed(kFilesDamaged, name);
	}
	if (!folder.Read(kWorldMap, file) || !data.worldMap.Load(file))
		return failed(kFilesDamaged, kWorldMap);
	if (!folder.Read(kTitleMap, file) || !data.titleMap.Load(file))
		return failed(kFilesDamaged, kTitleMap);

	report.result = kFilesRead;
	return report;
}


}	// namespace TinRocket
