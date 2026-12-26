/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What PhotoGrabber knows about a photo or film. Plain C++.
 */
#ifndef PHOTO_H
#define PHOTO_H


#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <string>


static const uint64_t kUnknownSize = UINT64_MAX;


struct Photo {
	std::string		name;
		// as the camera has it
	uint64_t		size = 0;
	time_t			taken = 0;
		// 0 when the camera does not say
	bool			isFilm = false;
	uint32_t		handle = 0;
		// for a camera
	std::string		path;
		// for a memory card
};


enum photo_kind {
	kOtherFile = 0,
	kPhoto,
	kFilm
};

// By the letters after the last dot.
photo_kind	kind_of_name(const std::string& name);

// A name from a camera, made safe for a file: one that has no folder in it,
// is not hidden and is not too long.
std::string	safe_file_name(const std::string& name);
// "IMG_1.JPG" and 2: "IMG_1 2.JPG".
std::string	numbered_name(const std::string& name, int number);

// "2026-12-25", the folder of a photo; "" without a time.
std::string	day_folder(time_t taken);
// Days since a fixed day, in local time, to tell one day from another.
int			day_number(time_t taken);

// One line for the list of what was copied. The camera's own number is not
// in it: that changes.
std::string	copied_key(const Photo& photo);

// The small picture that a camera puts at the start of a JPEG file. False
// when there is none in these bytes.
bool		find_exif_thumbnail(const uint8_t* data, size_t size,
				size_t* offset, size_t* length);


#endif	// PHOTO_H
