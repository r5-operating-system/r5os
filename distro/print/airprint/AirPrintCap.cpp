/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#include "AirPrintCap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fs_attr.h>

#include <Node.h>
#include <String.h>
#include <StringList.h>

#include <new>

#include <R5PrintServer.h>

#include "PrinterData.h"


// Paper sizes in points; the printable rectangle keeps a sixth of an inch
// (12 points) free, which every AirPrint printer can print in. The driver
// pads the raster to the whole sheet.
struct PaperInfo {
	const char*		label;
	const char*		pwgName;
	JobData::Paper	paper;
	float			width;
	float			height;
};

static const PaperInfo kPapers[] = {
	{ "A4", "iso_a4_210x297mm", JobData::kA4, 595.28f, 841.89f },
	{ "Letter", "na_letter_8.5x11in", JobData::kLetter, 612.0f, 792.0f },
	{ "Legal", "na_legal_8.5x14in", JobData::kLegal, 612.0f, 1008.0f },
	{ "A5", "iso_a5_148x210mm", JobData::kA5, 419.53f, 595.28f },
};

static const float kMargin = 12.0f;


static bool
has_value(const BMessage& ipp, const char* name, const char* value)
{
	const char* item;
	for (int32 i = 0; ipp.FindString(name, i, &item) == B_OK; i++) {
		if (strcasecmp(item, value) == 0)
			return true;
	}
	return false;
}


/*!	"urf-supported" holds tokens such as "RS300-600", "W8", "SRGB24",
	"DM1". True when one starts with \a prefix; \a rest gets what follows.
*/
static bool
urf_token(const BMessage& ipp, const char* prefix, BString* rest = NULL)
{
	const char* item;
	size_t length = strlen(prefix);
	for (int32 i = 0; ipp.FindString("urf-supported", i, &item) == B_OK;
			i++) {
		if (strncasecmp(item, prefix, length) == 0) {
			if (rest != NULL)
				rest->SetTo(item + length);
			return true;
		}
	}
	return false;
}


/*static*/ const char*
AirPrintCap::PwgMediaName(JobData::Paper paper)
{
	for (size_t i = 0; i < sizeof(kPapers) / sizeof(kPapers[0]); i++) {
		if (kPapers[i].paper == paper)
			return kPapers[i].pwgName;
	}
	return "iso_a4_210x297mm";
}


AirPrintCap::AirPrintCap(const PrinterData* printerData)
	:
	PrinterCap(printerData),
	fUrf(false)
{
	BMessage ipp;
	string path;
	if (printerData != NULL && printerData->GetPath(path)) {
		BNode node(path.c_str());
		attr_info info;
		if (node.GetAttrInfo(R5_PSRV_PRINTER_ATTR_IPP, &info) == B_OK
			&& info.size > 0 && info.size < 1024 * 1024) {
			char* buffer = new(std::nothrow) char[info.size];
			if (buffer != NULL
				&& node.ReadAttr(R5_PSRV_PRINTER_ATTR_IPP, B_MESSAGE_TYPE, 0,
					buffer, info.size) == info.size) {
				ipp.Unflatten(buffer, info.size);
			}
			delete[] buffer;
		}
	}
	_Build(ipp);
}


AirPrintCap::~AirPrintCap()
{
	for (size_t i = 0; i < fOwned.size(); i++)
		delete fOwned[i];
}


void
AirPrintCap::_Build(const BMessage& ipp)
{
	bool known = !ipp.IsEmpty();

	fUrf = known && !has_value(ipp, "document-format-supported",
			"image/pwg-raster")
		&& has_value(ipp, "document-format-supported", "image/urf");

	// Paper: what the printer lists, its default first.
	BString mediaDefault = ipp.GetString("media-default", "");
	bool anyDefault = false;
	for (size_t i = 0; i < sizeof(kPapers) / sizeof(kPapers[0]); i++) {
		const PaperInfo& info = kPapers[i];
		if (known && !has_value(ipp, "media-supported", info.pwgName))
			continue;
		bool isDefault = known ? mediaDefault == info.pwgName
			: info.paper == JobData::kA4;
		anyDefault |= isDefault;
		PaperCap* cap = new PaperCap(info.label, isDefault, info.paper,
			BRect(0, 0, info.width, info.height),
			BRect(kMargin, kMargin, info.width - kMargin,
				info.height - kMargin));
		fOwned.push_back(cap);
		fPapers.push_back(cap);
	}
	if (fPapers.empty()) {
		// It reported no size R5 knows: offer A4 and Letter.
		for (size_t i = 0; i < 2; i++) {
			const PaperInfo& info = kPapers[i];
			PaperCap* cap = new PaperCap(info.label, i == 0, info.paper,
				BRect(0, 0, info.width, info.height),
				BRect(kMargin, kMargin, info.width - kMargin,
					info.height - kMargin));
			fOwned.push_back(cap);
			fPapers.push_back(cap);
		}
		anyDefault = true;
	}
	if (!anyDefault)
		((PaperCap*)fPapers[0])->fIsDefault = true;

	PaperSourceCap* source = new PaperSourceCap("Auto", true, JobData::kAuto);
	fOwned.push_back(source);
	fSources.push_back(source);

	// Resolution: PWG lists "300x300dpi"; URF lists "RS300-600".
	std::vector<int> dpis;
	const char* item;
	for (int32 i = 0; !fUrf && ipp.FindString(
			"pwg-raster-document-resolution-supported", i, &item) == B_OK;
			i++) {
		BString text(item);
		text.RemoveAll("dpi");
		BStringList parts;
		if (!text.Split("x", true, parts) || parts.CountStrings() != 2)
			continue;
		int x = atoi(parts.StringAt(0).String());
		int y = atoi(parts.StringAt(1).String());
		if (x == y && x > 0)
			dpis.push_back(x);
	}
	BString urfResolutions;
	if (fUrf && urf_token(ipp, "RS", &urfResolutions)) {
		BString value;
		for (int32 start = 0; start < urfResolutions.Length();) {
			int32 dash = urfResolutions.FindFirst('-', start);
			if (dash < 0)
				dash = urfResolutions.Length();
			urfResolutions.CopyInto(value, start, dash - start);
			int dpi = atoi(value.String());
			if (dpi > 0)
				dpis.push_back(dpi);
			start = dash + 1;
		}
	}
	if (dpis.empty()) {
		dpis.push_back(300);
		dpis.push_back(600);
	}
	// The default: 300 dpi when offered, else the lowest above it, else the
	// highest.
	size_t defaultIndex = 0;
	int best = -1;
	for (size_t i = 0; i < dpis.size(); i++) {
		if (dpis[i] >= 300 && (best < 0 || dpis[i] < best)) {
			best = dpis[i];
			defaultIndex = i;
		}
	}
	if (best < 0) {
		for (size_t i = 0; i < dpis.size(); i++) {
			if (dpis[i] > dpis[defaultIndex])
				defaultIndex = i;
		}
	}
	for (size_t i = 0; i < dpis.size(); i++) {
		char label[32];
		snprintf(label, sizeof(label), "%ddpi", dpis[i]);
		ResolutionCap* cap = new ResolutionCap(label, i == defaultIndex,
			(int32)(i + 1), dpis[i], dpis[i]);
		fOwned.push_back(cap);
		fResolutions.push_back(cap);
	}

	// Colour: what the printer takes.
	bool color = !known
		|| has_value(ipp, "print-color-mode-supported", "color")
		|| has_value(ipp, "pwg-raster-document-type-supported", "srgb_8")
		|| (fUrf && urf_token(ipp, "SRGB24"));
	bool gray = !known
		|| has_value(ipp, "print-color-mode-supported", "monochrome")
		|| has_value(ipp, "pwg-raster-document-type-supported", "sgray_8")
		|| (fUrf && urf_token(ipp, "W8"));
	if (!color && !gray)
		color = gray = true;
	bool grayDefault = !color || ipp.GetString("print-color-mode-default", "")
		== BString("monochrome");
	if (color) {
		ColorCap* cap = new ColorCap("Color", !grayDefault, JobData::kColor);
		fOwned.push_back(cap);
		fColors.push_back(cap);
	}
	if (gray) {
		ColorCap* cap = new ColorCap("Shades of Gray", grayDefault,
			JobData::kMonochrome);
		fOwned.push_back(cap);
		fColors.push_back(cap);
	}

	// Two-sided, when the printer has it.
	PrintStyleCap* simplex = new PrintStyleCap("Simplex", true,
		JobData::kSimplex);
	fOwned.push_back(simplex);
	fStyles.push_back(simplex);
	bool duplex = has_value(ipp, "sides-supported", "two-sided-long-edge")
		|| (fUrf && (urf_token(ipp, "DM1") || urf_token(ipp, "DM3")));
	if (duplex) {
		PrintStyleCap* cap = new PrintStyleCap("Duplex", false,
			JobData::kDuplex);
		fOwned.push_back(cap);
		fStyles.push_back(cap);
	}
}


const std::vector<const BaseCap*>*
AirPrintCap::_List(CapID capid) const
{
	switch (capid) {
		case kPaper:
			return &fPapers;
		case kPaperSource:
			return &fSources;
		case kResolution:
			return &fResolutions;
		case kColor:
			return &fColors;
		case kPrintStyle:
			return &fStyles;
		default:
			return NULL;
	}
}


int
AirPrintCap::CountCap(CapID capid) const
{
	const std::vector<const BaseCap*>* list = _List(capid);
	return list != NULL ? (int)list->size() : 0;
}


const BaseCap**
AirPrintCap::GetCaps(CapID capid) const
{
	const std::vector<const BaseCap*>* list = _List(capid);
	if (list == NULL || list->empty())
		return NULL;
	return (const BaseCap**)&(*list)[0];
}


bool
AirPrintCap::Supports(CapID capid) const
{
	return _List(capid) != NULL;
}
