/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Display scaling, phase 1 (docs/design/SCALING.md): small pictures at
 * another size on the CPU. The pointer a program made, the picture of a drag
 * and a screen shot; everything a window draws is scaled by Skia.
 *
 * Only used at a scale other than 1.
 */
#ifndef R5_SCALE_BITS_H
#define R5_SCALE_BITS_H


#include <new>

#include <Referenceable.h>

#include "R5Scale.h"
#include "RenderingBuffer.h"
#include "ServerBitmap.h"


/*!	The average of the pixels in a part of a row and a column, as weights in
	pixels: [left, right) by [top, bottom). With \a alpha the colours count
	for as much as they are seen (B_RGBA32 is not premultiplied), so a clear
	pixel's colour does not show at an edge.
*/
static inline void
r5_average_pixel(const uint8* bits, int32 width, int32 height,
	int32 bytesPerRow, double left, double top, double right, double bottom,
	bool alpha, uint8* out)
{
	double sum[4] = { 0, 0, 0, 0 };
	double total = 0;
	for (int32 y = (int32)floor(top); y < bottom; y++) {
		if (y < 0 || y >= height)
			continue;
		double rowWeight = min_c(bottom, y + 1.0) - max_c(top, (double)y);
		const uint8* row = bits + y * bytesPerRow;
		for (int32 x = (int32)floor(left); x < right; x++) {
			if (x < 0 || x >= width)
				continue;
			double weight = rowWeight
				* (min_c(right, x + 1.0) - max_c(left, (double)x));
			const uint8* pixel = row + x * 4;
			double colour = alpha ? weight * pixel[3] : weight;
			sum[0] += pixel[0] * colour;
			sum[1] += pixel[1] * colour;
			sum[2] += pixel[2] * colour;
			sum[3] += pixel[3] * weight;
			total += weight;
		}
	}
	double colours = alpha ? sum[3] : total;
	for (int32 i = 0; i < 3; i++)
		out[i] = colours > 0 ? (uint8)(sum[i] / colours + 0.5) : 0;
	out[3] = total > 0 ? (uint8)(sum[3] / total + 0.5) : 0;
}


/*!	32 bits a pixel in and out. Smaller: every pixel is the average of the
	part it stands for. Larger: V7's filter, the nearest pixel when the size
	is a whole number of times larger, else bilinear.
*/
static inline void
r5_scale_bits(const uint8* source, int32 sourceWidth, int32 sourceHeight,
	int32 sourceBytesPerRow, uint8* target, int32 width, int32 height,
	int32 bytesPerRow, bool alpha)
{
	if (sourceWidth <= 0 || sourceHeight <= 0 || width <= 0 || height <= 0)
		return;
	double stepX = sourceWidth / (double)width;
	double stepY = sourceHeight / (double)height;
	bool nearest = width % sourceWidth == 0 && height % sourceHeight == 0;
	for (int32 y = 0; y < height; y++) {
		uint8* out = target + y * bytesPerRow;
		for (int32 x = 0; x < width; x++, out += 4) {
			if (nearest) {
				const uint8* pixel = source
					+ (y * sourceHeight / height) * sourceBytesPerRow
					+ (x * sourceWidth / width) * 4;
				memcpy(out, pixel, 4);
				continue;
			}
			// Larger: one source pixel wide around the centre, which is
			// bilinear; smaller: the whole part.
			double wide = max_c(stepX, 1.0);
			double tall = max_c(stepY, 1.0);
			double left = (x + 0.5) * stepX - wide / 2;
			double top = (y + 0.5) * stepY - tall / 2;
			r5_average_pixel(source, sourceWidth, sourceHeight,
				sourceBytesPerRow, left, top, left + wide, top + tall, alpha,
				out);
		}
	}
}


//!	A copy of \a bitmap of width by height, B_RGBA32 or B_RGB32; or NULL.
static inline UtilityBitmap*
r5_scaled_bitmap(const ServerBitmap* bitmap, int32 width, int32 height)
{
	if (bitmap == NULL || bitmap->Bits() == NULL || width <= 0 || height <= 0)
		return NULL;
	// larger: from the bitmap's sharp picture when it has one
	BReference<ServerBitmap> sharp;
	if (width > bitmap->Width())
		sharp = bitmap->Sharp();
	if (sharp.IsSet())
		bitmap = sharp;
	color_space space = bitmap->ColorSpace() == B_RGB32 ? B_RGB32 : B_RGBA32;
	BReference<UtilityBitmap> converted;
	const ServerBitmap* source = bitmap;
	if (bitmap->ColorSpace() != space) {
		converted.SetTo(new(std::nothrow) UtilityBitmap(bitmap->Bounds(),
			space, 0), true);
		if (!converted.IsSet() || !converted->IsValid()
			|| converted->ImportBits(bitmap->Bits(), bitmap->BitsLength(),
				bitmap->BytesPerRow(), bitmap->ColorSpace()) != B_OK)
			return NULL;
		source = converted.Get();
	}
	UtilityBitmap* scaled = new(std::nothrow) UtilityBitmap(
		BRect(0, 0, width - 1, height - 1), space, 0);
	if (scaled == NULL || !scaled->IsValid()) {
		if (scaled != NULL)
			scaled->ReleaseReference();
		return NULL;
	}
	r5_scale_bits(source->Bits(), source->Width(), source->Height(),
		source->BytesPerRow(), scaled->Bits(), width, height,
		scaled->BytesPerRow(), space == B_RGBA32);
	return scaled;
}


/*!	A part of the screen's pixels as width by height units at \a to in
	\a bitmap (a screen shot has the logical size: owner, 24 Dec 2026).
*/
static inline status_t
r5_import_scaled(ServerBitmap* bitmap, const RenderingBuffer* source,
	BRect real, BPoint to, int32 width, int32 height)
{
	BRect part = real & BRect(0, 0, (float)source->Width() - 1,
		(float)source->Height() - 1);
	if (!part.IsValid() || width <= 0 || height <= 0)
		return B_BAD_VALUE;
	// as many pixels as units: nothing to scale
	if (part.IntegerWidth() + 1 == width
		&& part.IntegerHeight() + 1 == height) {
		return bitmap->ImportBits(source->Bits(), source->BitsLength(),
			source->BytesPerRow(), source->ColorSpace(), part.LeftTop(), to,
			width, height);
	}
	BReference<UtilityBitmap> pixels(new(std::nothrow) UtilityBitmap(
		part.OffsetToCopy(B_ORIGIN), B_RGB32, 0), true);
	if (!pixels.IsSet() || !pixels->IsValid())
		return B_NO_MEMORY;
	status_t status = pixels->ImportBits(source->Bits(), source->BitsLength(),
		source->BytesPerRow(), source->ColorSpace(), part.LeftTop(), B_ORIGIN,
		part.IntegerWidth() + 1, part.IntegerHeight() + 1);
	if (status != B_OK)
		return status;
	BReference<UtilityBitmap> scaled(r5_scaled_bitmap(pixels.Get(), width,
		height), true);
	if (!scaled.IsSet())
		return B_NO_MEMORY;
	return bitmap->ImportBits(scaled->Bits(), scaled->BitsLength(),
		scaled->BytesPerRow(), scaled->ColorSpace(), B_ORIGIN, to, width,
		height);
}


#endif	// R5_SCALE_BITS_H
