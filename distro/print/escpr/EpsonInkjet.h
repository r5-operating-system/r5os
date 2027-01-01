/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EPSON_INKJET_H
#define EPSON_INKJET_H

#include <vector>

#include "EscprJob.h"
#include "GraphicsDriver.h"

/*!	Prints on Epson inkjets that take ESC/P-R and no IPP (docs/PRINTERS.md):
	every page goes line by line to Epson's own ESC/P-R library
	(EscprJob.h), which writes the printer's commands to the transport,
	normally port 9100 of the printer.
*/
class EpsonInkjetDriver : public GraphicsDriver {
public:
					EpsonInkjetDriver(BMessage* message,
						PrinterData* printerData,
						const PrinterCap* printerCap);
	virtual			~EpsonInkjetDriver();

protected:
	virtual	bool	StartDocument();
	virtual	bool	StartPage(int page);
	virtual	bool	NextBand(BBitmap* bitmap, BPoint* offset);
	virtual	bool	EndPage(int page);
	virtual	bool	EndDocument(bool success);

private:
	static	int32_t	_Write(void* cookie, const uint8_t* data, uint32_t length);
			const char*	_Setting(const char* key, const char* fallback) const;
			int			_Setting(const char* key) const;
			bool	_WriteLine(const uint8* rgb, int sourceWidth);
			bool	_WriteWhiteLines(int count);

			bool	fJobStarted;
			bool	fPageStarted;
			int		fWidth;
				// pixels per line the library wants
			int		fHeight;
				// lines per page the library wants
			int		fLinesWritten;
			std::vector<uint8>	fSource;
			std::vector<uint8>	fLine;
};

#endif
