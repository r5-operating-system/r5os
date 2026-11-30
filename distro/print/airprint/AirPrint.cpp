/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#include "AirPrint.h"

#include <arpa/inet.h>
#include <math.h>
#include <string.h>

#include <Bitmap.h>

#include "AirPrintCap.h"
#include "JobData.h"
#include "PrinterData.h"


static const uint32 kPwgHeaderSize = 1796;
static const uint32 kUrfHeaderSize = 32;

// PWG 5102.4 / CUPS v2 page header offsets.
enum {
	kPwgMediaClass = 0,
	kPwgDuplex = 272,
	kPwgResolutionX = 276,
	kPwgResolutionY = 280,
	kPwgNumCopies = 340,
	kPwgPageSizeX = 352,
	kPwgPageSizeY = 356,
	kPwgTumble = 368,
	kPwgWidth = 372,
	kPwgHeight = 376,
	kPwgBitsPerColor = 384,
	kPwgBitsPerPixel = 388,
	kPwgBytesPerLine = 392,
	kPwgColorOrder = 396,
	kPwgColorSpace = 400,
	kPwgNumColors = 420,
	kPwgTotalPageCount = 452,
	kPwgCrossFeedTransform = 456,
	kPwgFeedTransform = 460,
	kPwgPageSizeName = 1732
};

static const uint32 kPwgSGray = 18;
static const uint32 kPwgSRGB = 19;


static void
put_be32(uint8* p, uint32 value)
{
	uint32 be = htonl(value);
	memcpy(p, &be, 4);
}


AirPrintDriver::AirPrintDriver(BMessage* message, PrinterData* printerData,
	const PrinterCap* printerCap)
	:
	GraphicsDriver(message, printerData, printerCap),
	fUrf(false),
	fGray(false),
	fDuplex(false),
	fBytesPerPixel(3),
	fXres(300),
	fYres(300),
	fWidth(0),
	fHeight(0),
	fLeft(0),
	fTop(0),
	fBandWidth(0),
	fLinesWritten(0),
	fWroteFileHeader(false),
	fWrotePageHeader(false)
{
}


bool
AirPrintDriver::StartDocument()
{
	const AirPrintCap* cap = static_cast<const AirPrintCap*>(
		GetPrinterCap());
	fUrf = cap != NULL && cap->UsesUrf();
	fGray = GetJobData()->GetColor() == JobData::kMonochrome;
	fDuplex = GetJobData()->GetPrintStyle() == JobData::kDuplex;
	fBytesPerPixel = fGray ? 1 : 3;
	fXres = GetJobData()->GetXres() > 0 ? GetJobData()->GetXres() : 300;
	fYres = GetJobData()->GetYres() > 0 ? GetJobData()->GetYres() : 300;
	fWroteFileHeader = false;
	return true;
}


bool
AirPrintDriver::StartPage(int)
{
	fWrotePageHeader = false;
	fLinesWritten = 0;
	return true;
}


/*!	The raster covers the whole sheet; the printable area the program drew
	in sits inside it, with white around it.
*/
void
AirPrintDriver::_SetupPage(int bandWidth)
{
	BRect paper = GetJobData()->GetPaperRect();
	BRect physical = GetJobData()->GetPhysicalRect();

	fWidth = (int)lroundf(paper.Width() * fXres / 72.0f);
	fHeight = (int)lroundf(paper.Height() * fYres / 72.0f);
	fLeft = (int)lroundf((physical.left - paper.left) * fXres / 72.0f);
	fTop = (int)lroundf((physical.top - paper.top) * fYres / 72.0f);
	if (fWidth < bandWidth)
		fWidth = bandWidth;
	if (fLeft < 0)
		fLeft = 0;
	if (fLeft + bandWidth > fWidth)
		fLeft = fWidth - bandWidth;
	if (fTop < 0)
		fTop = 0;
	if (fTop + GetPageHeight() > fHeight)
		fTop = fHeight > GetPageHeight() ? fHeight - GetPageHeight() : 0;
	if (fHeight < GetPageHeight())
		fHeight = GetPageHeight();
	fBandWidth = bandWidth;
	fLine.assign((size_t)fWidth * fBytesPerPixel, 0xff);
}


void
AirPrintDriver::_WritePageHeader()
{
	if (!fWroteFileHeader) {
		if (fUrf) {
			// "UNIRAST", a NUL, and the page count (0: not known ahead).
			uint8 header[12];
			memset(header, 0, sizeof(header));
			memcpy(header, "UNIRAST", 7);
			WriteSpoolData(header, sizeof(header));
		} else
			WriteSpoolData("RaS2", 4);
		fWroteFileHeader = true;
	}

	if (fUrf) {
		uint8 header[kUrfHeaderSize];
		memset(header, 0, sizeof(header));
		header[0] = (uint8)(8 * fBytesPerPixel);
		header[1] = fGray ? 0 : 1;
			// sGray, sRGB
		header[2] = fDuplex ? 3 : 1;
			// 1 one sided, 3 two sided along the long edge
		header[3] = 4;
			// normal quality
		put_be32(header + 12, (uint32)fWidth);
		put_be32(header + 16, (uint32)fHeight);
		put_be32(header + 20, (uint32)fXres);
		WriteSpoolData(header, sizeof(header));
		return;
	}

	uint8 header[kPwgHeaderSize];
	BRect paper = GetJobData()->GetPaperRect();
	memset(header, 0, sizeof(header));
	strlcpy((char*)header + kPwgMediaClass, "PwgRaster", 64);
	put_be32(header + kPwgDuplex, fDuplex ? 1 : 0);
	put_be32(header + kPwgResolutionX, (uint32)fXres);
	put_be32(header + kPwgResolutionY, (uint32)fYres);
	put_be32(header + kPwgNumCopies, 1);
	put_be32(header + kPwgPageSizeX, (uint32)lroundf(paper.Width()));
	put_be32(header + kPwgPageSizeY, (uint32)lroundf(paper.Height()));
	put_be32(header + kPwgTumble, 0);
	put_be32(header + kPwgWidth, (uint32)fWidth);
	put_be32(header + kPwgHeight, (uint32)fHeight);
	put_be32(header + kPwgBitsPerColor, 8);
	put_be32(header + kPwgBitsPerPixel, (uint32)(8 * fBytesPerPixel));
	put_be32(header + kPwgBytesPerLine, (uint32)(fWidth * fBytesPerPixel));
	put_be32(header + kPwgColorOrder, 0);
	put_be32(header + kPwgColorSpace, fGray ? kPwgSGray : kPwgSRGB);
	put_be32(header + kPwgNumColors, (uint32)fBytesPerPixel);
	put_be32(header + kPwgTotalPageCount, 0);
	put_be32(header + kPwgCrossFeedTransform, 1);
	put_be32(header + kPwgFeedTransform, 1);
	strlcpy((char*)header + kPwgPageSizeName,
		AirPrintCap::PwgMediaName(GetJobData()->GetPaper()), 64);
	WriteSpoolData(header, sizeof(header));
}


/*!	Lines of white, up to 256 at a time with the line repeat count. */
void
AirPrintDriver::_WriteWhiteLines(int count)
{
	while (count > 0) {
		int lines = count > 256 ? 256 : count;
		fPacked.clear();
		fPacked.push_back((uint8)(lines - 1));
		for (int left = fWidth; left > 0;) {
			int run = left > 128 ? 128 : left;
			fPacked.push_back((uint8)(run - 1));
			for (int b = 0; b < fBytesPerPixel; b++)
				fPacked.push_back(0xff);
			left -= run;
		}
		WriteSpoolData(&fPacked[0], fPacked.size());
		fLinesWritten += lines;
		count -= lines;
	}
}


/*!	One line, compressed as PWG raster and Apple raster both want: a line
	repeat count, then runs of a repeated pixel (0 to 127: that pixel 1 to
	128 times) and runs of different pixels (129 to 255: 128 down to 2
	pixels follow).
*/
void
AirPrintDriver::_WriteLine(const uint8* pixels)
{
	const int bpp = fBytesPerPixel;
	fPacked.clear();
	fPacked.push_back(0);

	int i = 0;
	while (i < fWidth) {
		int j = i + 1;
		while (j < fWidth && j - i < 128
			&& memcmp(pixels + i * bpp, pixels + j * bpp, bpp) == 0) {
			j++;
		}
		if (j - i > 1) {
			fPacked.push_back((uint8)(j - i - 1));
			fPacked.insert(fPacked.end(), pixels + i * bpp,
				pixels + (i + 1) * bpp);
			i = j;
			continue;
		}

		// Different pixels, until two equal ones start a repeat.
		int k = i + 1;
		while (k < fWidth && k - i < 128
			&& !(k + 1 < fWidth && memcmp(pixels + k * bpp,
				pixels + (k + 1) * bpp, bpp) == 0)) {
			k++;
		}
		int count = k - i;
		if (count == 1)
			fPacked.push_back(0);
		else
			fPacked.push_back((uint8)(257 - count));
		fPacked.insert(fPacked.end(), pixels + i * bpp, pixels + k * bpp);
		i = k;
	}

	WriteSpoolData(&fPacked[0], fPacked.size());
	fLinesWritten++;
}


bool
AirPrintDriver::NextBand(BBitmap* bitmap, BPoint* offset)
{
	if (bitmap == NULL || offset == NULL)
		return false;

	int width = bitmap->Bounds().IntegerWidth() + 1;
	int bandHeight = bitmap->Bounds().IntegerHeight() + 1;
	int y = (int)offset->y;
	const uint8* src = (const uint8*)bitmap->Bits();
	int32 srcBpr = bitmap->BytesPerRow();

	try {
		if (!fWrotePageHeader) {
			_SetupPage(width);
			_WritePageHeader();
			fWrotePageHeader = true;
			_WriteWhiteLines(fTop);
		}

		int copy = width;
		if (fLeft + copy > fWidth)
			copy = fWidth - fLeft;
		std::vector<uint8> converted((size_t)width * fBytesPerPixel);
		for (int i = 0; i < bandHeight && fLinesWritten < fHeight; i++) {
			if (fGray) {
				ConvertToGray(src + i * srcBpr, &converted[0], width,
					bitmap->ColorSpace());
			} else {
				ConvertToRGB24(src + i * srcBpr, &converted[0], width,
					bitmap->ColorSpace());
			}
			memcpy(&fLine[(size_t)fLeft * fBytesPerPixel], &converted[0],
				(size_t)copy * fBytesPerPixel);
			_WriteLine(&fLine[0]);
		}
	} catch (...) {
		return false;
	}

	y += bandHeight;
	if (y >= GetPageHeight()) {
		offset->x = -1;
		offset->y = -1;
	} else
		offset->y = y;
	return true;
}


bool
AirPrintDriver::EndPage(int)
{
	try {
		if (!fWrotePageHeader) {
			// An empty page: a white sheet.
			_SetupPage(0);
			_WritePageHeader();
			fWrotePageHeader = true;
		}
		_WriteWhiteLines(fHeight - fLinesWritten);
	} catch (...) {
		return false;
	}
	return true;
}


bool
AirPrintDriver::EndDocument(bool)
{
	return true;
}
