/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "EpsonInkjetCap.h"


const char* EpsonInkjetCap::kMediaTypeKey = "escpr-media";
const char* EpsonInkjetCap::kQualityKey = "escpr-quality";

// The library prints 3 mm from every edge (EPS_MLID_BORDERS).
static const float kBorder = 3.0f * 72.0f / 25.4f;

#define SHEET(w, h)	BRect(0.0f, 0.0f, (w), (h))
#define INSIDE(w, h)	BRect(kBorder, kBorder, (w) - kBorder, (h) - kBorder)

static const PaperCap kA4("A4", true, JobData::kA4,
	SHEET(595.28f, 841.89f), INSIDE(595.28f, 841.89f));
static const PaperCap kLetter("Letter", false, JobData::kLetter,
	SHEET(612.0f, 792.0f), INSIDE(612.0f, 792.0f));
static const PaperCap kLegal("Legal", false, JobData::kLegal,
	SHEET(612.0f, 1008.0f), INSIDE(612.0f, 1008.0f));
static const PaperCap kA5("A5", false, JobData::kA5,
	SHEET(419.53f, 595.28f), INSIDE(419.53f, 595.28f));

static const PaperCap* kPapers[] = { &kA4, &kLetter, &kLegal, &kA5 };

static const PaperSourceCap kAutoSource("Auto", true, JobData::kAuto);
static const PaperSourceCap* kSources[] = { &kAutoSource };

static const ResolutionCap k360("360 dpi", true, 0, 360, 360);
static const ResolutionCap* kResolutions[] = { &k360 };

static const ColorCap kColor("Color", true, JobData::kColor);
static const ColorCap kGray("Black ink only", false, JobData::kMonochrome);
static const ColorCap* kColors[] = { &kColor, &kGray };


/*!	A list item whose key is the name the library knows (EscprJob.h). */
struct NamedItem : public ListItemCap {
	NamedItem(const char* label, bool isDefault, int32 id, const char* key)
		:
		ListItemCap(label, isDefault, id)
	{
		fKey = key;
	}
};

struct NamedList : public DriverSpecificCap {
	NamedList(const char* label, int32 category, const char* key)
		:
		DriverSpecificCap(label, category, kList)
	{
		fKey = key;
	}
};

// The paper types of the XP-2200 series PPD (epson-inkjet-printer-escpr).
static const NamedItem kPlain("Plain paper", true, 0, "PLAIN");
static const NamedItem kBright("Bright white paper", false, 1, "SFINE");
static const NamedItem kMatte("Matte photo paper", false, 2, "PMMATT");
static const NamedItem kPremiumGlossy("Premium glossy photo paper", false, 3,
	"PMPHOTO");
static const NamedItem kSemiGloss("Premium semi-gloss photo paper", false, 4,
	"PSGLOS");
static const NamedItem kUltraGlossy("Ultra glossy photo paper", false, 5,
	"PLATINA");
static const NamedItem kGlossy("Glossy photo paper", false, 6, "LCPP");
static const NamedItem kEnvelope("Envelope", false, 7, "ENV");

static const BaseCap* kMediaTypes[] = {
	&kPlain, &kBright, &kMatte, &kPremiumGlossy, &kSemiGloss, &kUltraGlossy,
	&kGlossy, &kEnvelope
};

static const NamedItem kStandard("Standard", true, 0, "STANDARD");
static const NamedItem kHigh("High", false, 1, "HIGH");
static const BaseCap* kQualities[] = { &kStandard, &kHigh };

static const NamedList kMediaTypeList("Paper type",
	EpsonInkjetCap::kMediaType, EpsonInkjetCap::kMediaTypeKey);
static const NamedList kQualityList("Quality", EpsonInkjetCap::kQuality,
	EpsonInkjetCap::kQualityKey);
static const BaseCap* kDriverSpecific[] = { &kMediaTypeList, &kQualityList };

#define COUNT(array)	((int)(sizeof(array) / sizeof(array[0])))


EpsonInkjetCap::EpsonInkjetCap(const PrinterData* printerData)
	:
	PrinterCap(printerData)
{
}


EpsonInkjetCap::~EpsonInkjetCap()
{
}


int
EpsonInkjetCap::CountCap(CapID capid) const
{
	switch ((int)capid) {
		case kPaper:
			return COUNT(kPapers);
		case kPaperSource:
			return COUNT(kSources);
		case kResolution:
			return COUNT(kResolutions);
		case kColor:
			return COUNT(kColors);
		case kDriverSpecificCapabilities:
			return COUNT(kDriverSpecific);
		case kMediaType:
			return COUNT(kMediaTypes);
		case kQuality:
			return COUNT(kQualities);
		default:
			return 0;
	}
}


const BaseCap**
EpsonInkjetCap::GetCaps(CapID capid) const
{
	switch ((int)capid) {
		case kPaper:
			return (const BaseCap**)kPapers;
		case kPaperSource:
			return (const BaseCap**)kSources;
		case kResolution:
			return (const BaseCap**)kResolutions;
		case kColor:
			return (const BaseCap**)kColors;
		case kDriverSpecificCapabilities:
			return kDriverSpecific;
		case kMediaType:
			return kMediaTypes;
		case kQuality:
			return kQualities;
		default:
			return NULL;
	}
}


bool
EpsonInkjetCap::Supports(CapID capid) const
{
	switch ((int)capid) {
		case kPaper:
		case kPaperSource:
		case kResolution:
		case kColor:
		case kDriverSpecificCapabilities:
		case kMediaType:
		case kQuality:
			return true;
		default:
			return false;
	}
}
