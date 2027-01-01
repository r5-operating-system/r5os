/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EPSON_INKJET_CAP_H
#define EPSON_INKJET_CAP_H

#include <vector>

#include "JobData.h"
#include "PrinterCap.h"

/*!	The choices of the Epson Inkjet driver: the page sizes and paper types
	of Epson's ESC/P-R PPD files, 360 dpi, colour or black ink, standard or
	high quality, and brightness, contrast and saturation. The paper type,
	the quality and those three are driver specific settings; EpsonInkjet
	reads them back under these keys.
*/
class EpsonInkjetCap : public PrinterCap {
public:
	enum {
		kMediaType = kDriverSpecificCapabilitiesBegin,
		kQuality,
		kBrightness,
		kContrast,
		kSaturation
	};

	static	const char*	kMediaTypeKey;
	static	const char*	kQualityKey;
	static	const char*	kBrightnessKey;
	static	const char*	kContrastKey;
	static	const char*	kSaturationKey;

					EpsonInkjetCap(const PrinterData* printerData);
	virtual			~EpsonInkjetCap();

	virtual	int		CountCap(CapID capid) const;
	virtual	bool	Supports(CapID capid) const;
	virtual	const BaseCap**	GetCaps(CapID capid) const;

	static	const char*	PpdPaperName(JobData::Paper paper);

private:
			std::vector<const PaperCap*>	fPapers;
};

#endif
