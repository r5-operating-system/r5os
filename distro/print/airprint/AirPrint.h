/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef AIRPRINT_H
#define AIRPRINT_H

#include <vector>

#include "GraphicsDriver.h"

/*!	Printing without a printer's own driver (docs/PRINTERS.md): PWG raster
	(IPP Everywhere, PWG 5102.4) or Apple raster (AirPrint), in colour or
	grey, one or two sided, on the paper and at the resolution the printer
	reported. The IPP transport sends it with the matching document-format.
*/
class AirPrintDriver : public GraphicsDriver {
public:
					AirPrintDriver(BMessage* message, PrinterData* printerData,
						const PrinterCap* printerCap);

protected:
	virtual	bool	StartDocument();
	virtual	bool	StartPage(int page);
	virtual	bool	NextBand(BBitmap* bitmap, BPoint* offset);
	virtual	bool	EndPage(int page);
	virtual	bool	EndDocument(bool success);

private:
			void	_SetupPage(int bandWidth);
			void	_WritePageHeader();
			void	_WriteWhiteLines(int count);
			void	_WriteLine(const uint8* pixels);

			bool	fUrf;
			bool	fGray;
			bool	fDuplex;
			int		fBytesPerPixel;
			int		fXres;
			int		fYres;
			int		fWidth;
				// pixels across the whole sheet
			int		fHeight;
			int		fLeft;
				// white pixels left of the printable area
			int		fTop;
			int		fBandWidth;
			int		fLinesWritten;
			bool	fWroteFileHeader;
			bool	fWrotePageHeader;
			std::vector<uint8>	fLine;
			std::vector<uint8>	fPacked;
};

#endif
