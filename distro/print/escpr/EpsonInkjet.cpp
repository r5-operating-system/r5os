/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "EpsonInkjet.h"

#include <string.h>

#include <Bitmap.h>

#include "EpsonInkjetCap.h"
#include "EscprJob.h"
#include "JobData.h"


EpsonInkjetDriver::EpsonInkjetDriver(BMessage* message,
	PrinterData* printerData, const PrinterCap* printerCap)
	:
	GraphicsDriver(message, printerData, printerCap),
	fJobStarted(false),
	fPageStarted(false),
	fWidth(0),
	fHeight(0),
	fLinesWritten(0)
{
}


EpsonInkjetDriver::~EpsonInkjetDriver()
{
	// A job that was cut off still has to let go of the library.
	if (fJobStarted)
		escpr_r5_job_end(1);
}


/*!	The library's output, handed to the transport. WriteSpoolData() throws
	when the transport fails; the exception must not cross the C library.
*/
int32_t
EpsonInkjetDriver::_Write(void* cookie, const uint8_t* data, uint32_t length)
{
	EpsonInkjetDriver* driver = static_cast<EpsonInkjetDriver*>(cookie);
	try {
		driver->WriteSpoolData(data, length);
	} catch (...) {
		return -1;
	}
	return 0;
}


const char*
EpsonInkjetDriver::_Setting(const char* key, const char* fallback) const
{
	const DriverSpecificSettings& settings = GetJobData()->Settings();
	if (settings.HasString(key))
		return settings.GetString(key);
	return fallback;
}


int
EpsonInkjetDriver::_Setting(const char* key) const
{
	const DriverSpecificSettings& settings = GetJobData()->Settings();
	return settings.HasInt(key) ? settings.GetInt(key) : 0;
}


bool
EpsonInkjetDriver::StartDocument()
{
	escpr_r5_job job;
	memset(&job, 0, sizeof(job));
	job.paper = EpsonInkjetCap::PpdPaperName(GetJobData()->GetPaper());
	job.mediaType = _Setting(EpsonInkjetCap::kMediaTypeKey, "PLAIN");
	job.quality = _Setting(EpsonInkjetCap::kQualityKey, "STANDARD");
	job.grayscale = GetJobData()->GetColor() == JobData::kMonochrome;
	job.brightness = _Setting(EpsonInkjetCap::kBrightnessKey);
	job.contrast = _Setting(EpsonInkjetCap::kContrastKey);
	job.saturation = _Setting(EpsonInkjetCap::kSaturationKey);
	job.writer = _Write;
	job.cookie = this;

	uint32_t width = 0;
	uint32_t height = 0;
	if (escpr_r5_job_start(&job, &width, &height) != 0)
		return false;
	fJobStarted = true;
	fWidth = (int)width;
	fHeight = (int)height;
	fLine.assign((size_t)fWidth * 3, 0xff);
	return fWidth > 0 && fHeight > 0;
}


bool
EpsonInkjetDriver::StartPage(int)
{
	fLinesWritten = 0;
	if (escpr_r5_page_start() != 0)
		return false;
	fPageStarted = true;
	return true;
}


/*!	One line of the page, stretched or shrunk to the width the library
	prints (nearest pixel): the printable area of the paper the program
	drew in is a little different from the library's.
*/
bool
EpsonInkjetDriver::_WriteLine(const uint8* rgb, int sourceWidth)
{
	if (sourceWidth == fWidth)
		memcpy(&fLine[0], rgb, (size_t)fWidth * 3);
	else {
		for (int x = 0; x < fWidth; x++) {
			int from = (int)((int64)x * sourceWidth / fWidth);
			memcpy(&fLine[(size_t)x * 3], rgb + (size_t)from * 3, 3);
		}
	}
	if (escpr_r5_page_line(&fLine[0], (uint32_t)fWidth) != 0)
		return false;
	fLinesWritten++;
	return true;
}


bool
EpsonInkjetDriver::_WriteWhiteLines(int count)
{
	std::vector<uint8> white((size_t)fWidth * 3, 0xff);
	for (int i = 0; i < count; i++) {
		if (escpr_r5_page_line(&white[0], (uint32_t)fWidth) != 0)
			return false;
		fLinesWritten++;
	}
	return true;
}


bool
EpsonInkjetDriver::NextBand(BBitmap* bitmap, BPoint* offset)
{
	if (bitmap == NULL || offset == NULL)
		return false;

	int width = bitmap->Bounds().IntegerWidth() + 1;
	int bandHeight = bitmap->Bounds().IntegerHeight() + 1;
	int y = (int)offset->y;
	int pageHeight = GetPageHeight();
	if (pageHeight <= 0 || width <= 0)
		return false;

	const uint8* bits = (const uint8*)bitmap->Bits();
	int32 bytesPerRow = bitmap->BytesPerRow();
	fSource.resize((size_t)width * 3);

	// Page line n of the library comes from line n * pageHeight / fHeight
	// of the page the program drew; the bands arrive top to bottom.
	int converted = -1;
	while (fLinesWritten < fHeight) {
		int from = (int)((int64)fLinesWritten * pageHeight / fHeight);
		if (from >= y + bandHeight)
			break;
		int row = from - y;
		if (row < 0)
			row = 0;
		if (row != converted) {
			ConvertToRGB24(bits + (size_t)row * bytesPerRow, &fSource[0],
				width, bitmap->ColorSpace());
			converted = row;
		}
		if (!_WriteLine(&fSource[0], width))
			return false;
	}

	y += bandHeight;
	if (y >= pageHeight) {
		offset->x = -1;
		offset->y = -1;
	} else
		offset->y = y;
	return true;
}


bool
EpsonInkjetDriver::EndPage(int)
{
	if (!fPageStarted)
		return false;
	bool ok = _WriteWhiteLines(fHeight - fLinesWritten);
	fPageStarted = false;
	if (escpr_r5_page_end() != 0)
		ok = false;
	return ok;
}


bool
EpsonInkjetDriver::EndDocument(bool success)
{
	if (!fJobStarted)
		return success;
	fJobStarted = false;
	// Ends an open page too, and lets the next job use the library.
	return escpr_r5_job_end(success ? 0 : 1) == 0 && success;
}
