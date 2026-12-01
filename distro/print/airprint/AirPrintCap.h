/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef AIRPRINT_CAP_H
#define AIRPRINT_CAP_H

#include <vector>

#include <Message.h>

#include "PrinterCap.h"

/*!	What the printer says it can do: print_server reads it with
	Get-Printer-Attributes and keeps it on the printer folder
	(R5_PSRV_PRINTER_ATTR_IPP, <R5PrintServer.h>). Without that (a printer
	that never answered yet) the old fixed choices are offered.
*/
class AirPrintCap : public PrinterCap {
public:
					AirPrintCap(const PrinterData* printerData);
	virtual			~AirPrintCap();

	virtual	int		CountCap(CapID capid) const;
	virtual	bool	Supports(CapID capid) const;
	virtual	const BaseCap**	GetCaps(CapID capid) const;

			// Apple raster instead of PWG raster: the printer takes
			// image/urf and not image/pwg-raster.
			bool	UsesUrf() const { return fUrf; }

	static	const char*	PwgMediaName(JobData::Paper paper);

private:
			void	_Build(const BMessage& ipp);
			const std::vector<const BaseCap*>*	_List(CapID capid) const;

			std::vector<const BaseCap*>	fPapers;
			std::vector<const BaseCap*>	fSources;
			std::vector<const BaseCap*>	fResolutions;
			std::vector<const BaseCap*>	fColors;
			std::vector<const BaseCap*>	fStyles;
			std::vector<BaseCap*>		fOwned;
			bool						fUrf;
};

#endif
