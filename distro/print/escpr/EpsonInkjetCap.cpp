/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "EpsonInkjetCap.h"


const char* EpsonInkjetCap::kMediaTypeKey = "escpr-media";
const char* EpsonInkjetCap::kQualityKey = "escpr-quality";
const char* EpsonInkjetCap::kBrightnessKey = "escpr-brightness";
const char* EpsonInkjetCap::kContrastKey = "escpr-contrast";
const char* EpsonInkjetCap::kSaturationKey = "escpr-saturation";

// The library prints 3 mm from every edge (EPS_MLID_BORDERS).
static const float kBorder = 3.0f * 72.0f / 25.4f;

/* The page sizes of Epson's XP-2200 series PPD
   (epson-inkjet-printer-escpr 1.8.10, "*PageSize", in points), with the
   PPD name EscprJob.c turns into the library's size. libprint keeps no
   sizes of its own, only an ID per driver: the sizes JobData::Paper has
   no value for get IDs above kUserDefined, as Gutenprint uses its own. */
static const struct {
	const char*		label;
	JobData::Paper	paper;
	float			width;
	float			height;
	const char*		ppdName;
} kSizes[] = {
	{ "A4", JobData::kA4, 595.20f, 841.80f, "A4" },
	{ "Letter", JobData::kLetter, 612.00f, 792.00f, "Letter" },
	{ "Legal", JobData::kLegal, 612.00f, 1008.00f, "Legal" },
	{ "A5", JobData::kA5, 419.60f, 595.20f, "A5" },
	{ "A6", JobData::kA6, 297.60f, 419.60f, "A6" },
	{ "B5 (JIS)", JobData::kB5, 516.00f, 728.60f, "B5" },
	{ "B6 (JIS)", JobData::kB6JIS, 362.80f, 516.00f, "B6" },
	{ "16K 195 x 270 mm", (JobData::Paper)(JobData::kUserDefined + 1),
		552.80f, 765.40f, "16K" },
	{ "10 x 15 cm (4 x 6 in)", (JobData::Paper)(JobData::kUserDefined + 2),
		288.00f, 432.00f, "4X6FULL" },
	{ "13 x 18 cm (5 x 7 in)", (JobData::Paper)(JobData::kUserDefined + 3),
		360.00f, 504.40f, "2L" },
	{ "9 x 13 cm (3.5 x 5 in)", (JobData::Paper)(JobData::kUserDefined + 4),
		252.20f, 360.00f, "L" },
	{ "5 x 8 in", (JobData::Paper)(JobData::kUserDefined + 5),
		360.00f, 576.00f, "INDEX5" },
	{ "20 x 25 cm (8 x 10 in)", (JobData::Paper)(JobData::kUserDefined + 6),
		576.00f, 720.00f, "8x10" },
	{ "16:9 wide (102 x 181 mm)", (JobData::Paper)(JobData::kUserDefined + 7),
		288.00f, 512.00f, "4X7" },
	{ "Postcard 100 x 148 mm", JobData::kJapanesePostcard, 283.40f, 419.60f,
		"Postcard" },
	{ "Envelope #10", JobData::kEnv10, 297.00f, 684.00f, "ENV10" },
	{ "Envelope DL", JobData::kEnvDL, 311.80f, 623.60f, "EnvDL" },
	{ "Envelope C6", JobData::kEnvC6, 323.20f, 459.20f, "ENVC6" }
};

#define COUNT(array)	((int)(sizeof(array) / sizeof(array[0])))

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

struct NamedSetting : public DriverSpecificCap {
	NamedSetting(const char* label, int32 category, const char* key, Type type)
		:
		DriverSpecificCap(label, category, type)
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

// What the library takes for brightness, contrast and saturation
// (epson-escpr-def.h). 0 leaves the colours as they are.
static const IntRangeCap kAdjustment("", -50, 50, 0);
static const BaseCap* kAdjustments[] = { &kAdjustment };

static const NamedSetting kMediaTypeList("Paper type",
	EpsonInkjetCap::kMediaType, EpsonInkjetCap::kMediaTypeKey,
	DriverSpecificCap::kList);
static const NamedSetting kQualityList("Quality", EpsonInkjetCap::kQuality,
	EpsonInkjetCap::kQualityKey, DriverSpecificCap::kList);
static const NamedSetting kBrightnessSlider("Brightness",
	EpsonInkjetCap::kBrightness, EpsonInkjetCap::kBrightnessKey,
	DriverSpecificCap::kIntRange);
static const NamedSetting kContrastSlider("Contrast",
	EpsonInkjetCap::kContrast, EpsonInkjetCap::kContrastKey,
	DriverSpecificCap::kIntRange);
static const NamedSetting kSaturationSlider("Saturation",
	EpsonInkjetCap::kSaturation, EpsonInkjetCap::kSaturationKey,
	DriverSpecificCap::kIntRange);
static const BaseCap* kDriverSpecific[] = { &kMediaTypeList, &kQualityList,
	&kBrightnessSlider, &kContrastSlider, &kSaturationSlider };


EpsonInkjetCap::EpsonInkjetCap(const PrinterData* printerData)
	:
	PrinterCap(printerData)
{
	for (int i = 0; i < COUNT(kSizes); i++) {
		float w = kSizes[i].width;
		float h = kSizes[i].height;
		fPapers.push_back(new PaperCap(kSizes[i].label, i == 0,
			kSizes[i].paper, BRect(0.0f, 0.0f, w, h),
			BRect(kBorder, kBorder, w - kBorder, h - kBorder)));
	}
}


EpsonInkjetCap::~EpsonInkjetCap()
{
	for (size_t i = 0; i < fPapers.size(); i++)
		delete fPapers[i];
}


/*!	The page size name of Epson's PPD files for \a paper, "A4" when the
	driver does not offer it.
*/
const char*
EpsonInkjetCap::PpdPaperName(JobData::Paper paper)
{
	for (int i = 0; i < COUNT(kSizes); i++) {
		if (kSizes[i].paper == paper)
			return kSizes[i].ppdName;
	}
	return "A4";
}


int
EpsonInkjetCap::CountCap(CapID capid) const
{
	switch ((int)capid) {
		case kPaper:
			return (int)fPapers.size();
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
		case kBrightness:
		case kContrast:
		case kSaturation:
			return COUNT(kAdjustments);
		default:
			return 0;
	}
}


const BaseCap**
EpsonInkjetCap::GetCaps(CapID capid) const
{
	switch ((int)capid) {
		case kPaper:
			return (const BaseCap**)&fPapers[0];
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
		case kBrightness:
		case kContrast:
		case kSaturation:
			return kAdjustments;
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
		case kBrightness:
		case kContrast:
		case kSaturation:
			return true;
		default:
			return false;
	}
}
