/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What PhotoGrabber knows about a photo or film. Plain C++.
 */


#include "Photo.h"

#include <stdio.h>
#include <string.h>


static const size_t kLongestName = 200;
static const size_t kLongestSuffix = 16;

static const char* const kPhotoSuffixes[] = { "jpg", "jpeg", "jpe", "heic",
	"heif", "hif", "avif", "png", "tif", "tiff", "webp", "gif", "bmp", "dng",
	"raw", "cr2", "cr3", "crw", "nef", "nrw", "arw", "sr2", "srf", "orf",
	"rw2", "raf", "pef", "srw", "x3f", "3fr", "mrw", "dcr", "kdc", "gpr" };
static const char* const kFilmSuffixes[] = { "mov", "mp4", "m4v", "avi",
	"mpg", "mpeg", "mts", "m2ts", "3gp", "wmv", "mkv", "webm" };


static size_t
suffix_start(const std::string& name)
{
	const size_t dot = name.rfind('.');
	return dot == std::string::npos || dot == 0
		|| name.size() - dot > kLongestSuffix ? name.size() : dot;
}


photo_kind
kind_of_name(const std::string& name)
{
	const size_t dot = suffix_start(name);
	// macOS puts such a file beside each photo on a card.
	if (dot == name.size() || name[0] == '.')
		return kOtherFile;
	const char* const suffix = name.c_str() + dot + 1;
	for (const char* known : kPhotoSuffixes) {
		if (strcasecmp(suffix, known) == 0)
			return kPhoto;
	}
	for (const char* known : kFilmSuffixes) {
		if (strcasecmp(suffix, known) == 0)
			return kFilm;
	}
	return kOtherFile;
}


std::string
safe_file_name(const std::string& name)
{
	std::string safe;
	for (const char letter : name) {
		const unsigned char byte = (unsigned char)letter;
		safe += byte < 0x20 || byte == 0x7f || letter == '/' || letter == '\\'
			? '_' : letter;
	}
	if (!safe.empty() && safe[0] == '.')
		safe[0] = '_';
	if (safe.size() > kLongestName) {
		const std::string suffix = safe.substr(suffix_start(safe));
		size_t length = kLongestName - suffix.size();
		// not in the middle of a letter
		while (length > 0 && ((unsigned char)safe[length] & 0xc0) == 0x80)
			length--;
		safe = safe.substr(0, length) + suffix;
	}
	return safe.empty() ? "photo" : safe;
}


std::string
numbered_name(const std::string& name, int number)
{
	if (number < 2)
		return name;
	const size_t dot = suffix_start(name);
	return name.substr(0, dot) + " " + std::to_string(number)
		+ name.substr(dot);
}


std::string
day_folder(time_t taken)
{
	struct tm parts;
	if (taken == 0 || localtime_r(&taken, &parts) == NULL)
		return "";
	char text[64];
	snprintf(text, sizeof(text), "%04d-%02d-%02d", parts.tm_year + 1900,
		parts.tm_mon + 1, parts.tm_mday);
	return text;
}


int
day_number(time_t taken)
{
	struct tm parts;
	if (taken == 0 || localtime_r(&taken, &parts) == NULL)
		return 0;
	// Larger for a later day; that is all it is used for.
	return (parts.tm_year + 1900) * 366 + parts.tm_yday;
}


std::string
copied_key(const Photo& photo)
{
	return std::to_string(photo.size) + " "
		+ std::to_string((long long)photo.taken) + " "
		+ safe_file_name(photo.name);
}


bool
find_exif_thumbnail(const uint8_t* data, size_t size, size_t* offset,
	size_t* length)
{
	// The segments of a JPEG file: ff, a letter, two bytes of length.
	if (size < 4 || data[0] != 0xff || data[1] != 0xd8)
		return false;
	size_t at = 2;
	while (at + 4 <= size && data[at] == 0xff) {
		const uint8_t kind = data[at + 1];
		const size_t whole = ((size_t)data[at + 2] << 8 | data[at + 3]) + 2;
		if (kind == 0xda || whole < 4 || whole > size - at)
			return false;
		static const size_t kHead = 10;
			// ff e1, the length, "Exif", 0, 0
		if (kind == 0xe1 && whole > kHead
			&& memcmp(data + at + 4, "Exif\0", 6) == 0) {
			const size_t end = at + whole;
			for (size_t i = at + kHead; i + 3 <= end; i++) {
				if (data[i] == 0xff && data[i + 1] == 0xd8
					&& data[i + 2] == 0xff) {
					*offset = i;
					*length = end - i;
					return true;
				}
			}
			return false;
		}
		at += whole;
	}
	return false;
}
