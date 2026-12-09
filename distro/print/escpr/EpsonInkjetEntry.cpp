/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "EpsonInkjet.h"
#include "EpsonInkjetCap.h"
#include "PrinterDriver.h"


class EpsonInkjetPrinterDriver : public PrinterDriver {
public:
	EpsonInkjetPrinterDriver(BNode* printerFolder)
		:
		PrinterDriver(printerFolder)
	{
	}

	const char* GetSignature() const
	{
		return "application/x-vnd.r5os-epson-inkjet";
	}

	const char* GetDriverName() const
	{
		return "Epson Inkjet";
	}

	const char* GetVersion() const
	{
		return "0.1";
	}

	const char* GetCopyright() const
	{
		return "Epson ESC/P-R library (C) Seiko Epson Corporation and AVASYS "
			"Corporation, GNU GPL version 2 or later.\n";
	}

	PrinterCap* InstantiatePrinterCap(PrinterData* printerData)
	{
		return new EpsonInkjetCap(printerData);
	}

	GraphicsDriver* InstantiateGraphicsDriver(BMessage* settings,
		PrinterData* printerData, PrinterCap* printerCap)
	{
		return new EpsonInkjetDriver(settings, printerData, printerCap);
	}
};


PrinterDriver*
instantiate_printer_driver(BNode* printerFolder)
{
	return new EpsonInkjetPrinterDriver(printerFolder);
}
