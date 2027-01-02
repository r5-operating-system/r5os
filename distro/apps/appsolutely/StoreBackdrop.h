/*
 * SPDX-FileCopyrightText: 2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_BACKDROP_H
#define STORE_BACKDROP_H


#include <SupportDefs.h>


// The background of the banner (docs/design/APPSOLUTELY.md, L28): the piece
// of the app's screenshot, turned and blurred, with the card's face over it,
// more at the left, where the text is. Plain pixels in and out (B_RGBA32:
// blue, green, red, alpha), so it also runs without app_server.

const int32 kBackdropSide = 115;
	// the backdrop is a small square; the banner enlarges a strip of it

/*!	\a bits is the picture and \a left, top, width and height the piece of it,
	inside the picture. \a face is blue, green, red. Writes kBackdropSide by
	kBackdropSide pixels to \a out. False without memory.
*/
bool store_make_backdrop(const uint8* bits, int32 bytesPerRow, int32 left, int32 top,
	int32 width, int32 height, const uint8 face[3], bool dark, uint8* out,
	int32 outBytesPerRow);


#endif // STORE_BACKDROP_H
