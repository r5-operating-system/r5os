/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "AppPage.h"

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <LayoutUtils.h>
#include <Resources.h>
#include <Messenger.h>
#include <Path.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <ActionCard.h>
#include <Card.h>
#include <R5Icons.h>
#include <SegmentedControl.h>
#include <SummaryListView.h>

#include <algorithm>

#include "AppListView.h"
#include "BitmapHolder.h"
#include "BitmapView.h"
#include "HaikuDepotConstants.h"
#include "LinkView.h"
#include "LocaleUtils.h"
#include "Model.h"
#include "PackageClassificationInfo.h"
#include "PackageCoreInfo.h"
#include "PackageLocalizedText.h"
#include "PackagePublisherInfo.h"
#include "PackageScreenshotInfo.h"
#include "PackageScreenshotRepository.h"
#include "PackageUserRatingInfo.h"
#include "PackageUtils.h"
#include "RatingView.h"
#include "RatingViews.h"
#include "ScreenshotInfo.h"
#include "ServerSettings.h"
#include "SharedIcons.h"
#include "StoreCatalog.h"
#include "StoreMessages.h"
#include "StoreViews.h"
#include "UserRating.h"
#include "UserRatingSummary.h"

// The NVMe drive icon of the size fact (L15): the generator's header that
// Tracker's IconCache.cpp uses (scripts/generate-nvme-icon.py), by its path
// in the tree, so the bytes are not copied. Tracker's folder is not put on
// the include path: its Model.h would hide the engine's.
#include "../../kits/tracker/r5_nvme_drive_icon.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AppPage"


using BAppearanceKit::BActionCard;
using BAppearanceKit::BCard;
using BAppearanceKit::BSegmentedControl;


enum {
	kMsgTab				= 'APtb',
	kMsgThumbnail		= 'APth',
	kMsgMatchColors		= 'APmc',
	kMsgRequiresAll		= 'APra',
	kTabAbout			= 0,
	kTabReviews			= 1,
	kTabVersions		= 2
};

static const int32 kThumbnailCount = 4;
static const int32 kMoreLikeThisCount = 4;
static const int32 kRequiresColumns = 3;
static const size_t kRequiresShown = 15;
	// the packages under "This app requires the following packages" before
	// "Show all"

// the mockup's tinted .made in the install block
static const rgb_color kR5LabelFill = { 255, 246, 209, 255 };
static const rgb_color kR5LabelLine = { 240, 220, 138, 255 };
static const rgb_color kR5LabelText = { 138, 106, 0, 255 };
static const rgb_color kR5LabelDot = { 224, 180, 0, 255 };
// .dark .made: the gold 12 % behind, 28 % as the line, a light gold text
static const rgb_color kR5LabelGold = { 255, 214, 51, 255 };
static const rgb_color kR5LabelDarkText = { 243, 211, 107, 255 };

// the Versions table's columns (pixels at 12 points) and its buttons
static const float kVersionSource = 150;
static const float kVersionDate = 110;
static const float kVersionSize = 80;
static const float kVersionActions = 110;


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


/*!	One fact of the heading (L15, the mockup's .facts): a 24 pixel Haiku
	icon, the value in bold 14 over a small gray caption in capitals; a
	thin line and 18 pixels between two facts. Without room for all five a
	long one is cut, so opening an app does not make the window wider.
*/
class FactView : public BView {
public:
	FactView(const char* name)
		:
		BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fIcon(NULL),
		fMessage(NULL),
		fFirst(false),
		fIsNumber(false)
	{
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
	}

	virtual ~FactView()
	{
		delete fIcon;
		delete fMessage;
	}

	void Set(BBitmap* icon, const char* value, const char* caption, bool first)
	{
		delete fIcon;
		fIcon = icon;
		fValue = value;
		fCaption = store_capitals(caption);
		fFirst = first;
		InvalidateLayout();
		Invalidate();
	}

	void SetMessage(BMessage* message)
	{
		delete fMessage;
		fMessage = message;
	}

	//! The rating, the version and the size: not cut before the others.
	void SetIsNumber(bool isNumber)
	{
		fIsNumber = isNumber;
		InvalidateLayout();
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect updateRect)
	{
		float u = unit();
		float side = roundf(24 * u);
		float left = fFirst ? 0 : roundf(18 * u);
		BRect bounds = Bounds();
		rgb_color face = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color ink = ui_color(B_DOCUMENT_TEXT_COLOR);
		if (!fFirst) {
			SetHighColor(mix_color(face, ink, 60));
			StrokeLine(BPoint(0, bounds.top), BPoint(0, bounds.bottom));
		}
		if (fIcon != NULL) {
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			float top = roundf((bounds.Height() - side) / 2);
			DrawBitmap(fIcon, fIcon->Bounds(),
				BRect(left, top, left + side - 1, top + side - 1), B_FILTER_BITMAP_BILINEAR);
		}
		SetDrawingMode(B_OP_OVER);
		BFont valueFont = store_font(14, true);
		BFont captionFont = store_font(10.5f, false);
		font_height valueHeight;
		font_height captionHeight;
		valueFont.GetHeight(&valueHeight);
		captionFont.GetHeight(&captionHeight);
		float textHeight = ceilf(valueHeight.ascent + valueHeight.descent)
			+ ceilf(captionHeight.ascent + captionHeight.descent);
		float top = roundf((bounds.Height() - textHeight) / 2);
		float x = left + side + roundf(8 * u);
		float room = std::max(0.0f, bounds.right - roundf(18 * u) - x + 1);
		BString value(fValue);
		BString caption(fCaption);
		valueFont.TruncateString(&value, B_TRUNCATE_END, room);
		captionFont.TruncateString(&caption, B_TRUNCATE_END, room);
		SetFont(&valueFont);
		// in the text colour, clickable or not (.facts b)
		SetHighColor(ink);
		DrawString(value.String(), BPoint(x, top + valueHeight.ascent));
		SetFont(&captionFont);
		SetHighColor(mix_color(face, ink, 150));
		DrawString(caption.String(), BPoint(x, top + ceilf(valueHeight.ascent
			+ valueHeight.descent) + captionHeight.ascent));
	}

	virtual void MouseDown(BPoint where)
	{
		if (fMessage != NULL && Parent() != NULL) {
			BMessage copy(*fMessage);
			Window()->PostMessage(&copy);
		}
	}

	virtual BSize MinSize()
	{
		// A number has to stay whole; a category or a license is words, and is
		// on the Information card too (#6010).
		return _Size(roundf((fIsNumber ? 80 : 36) * unit()));
	}

	virtual BSize MaxSize()
	{
		return _Size(B_SIZE_UNLIMITED);
	}

	virtual BSize PreferredSize()
	{
		return MaxSize();
	}

private:
	//! The size with the text whole, or no wider than \a most.
	BSize _Size(float most) const
	{
		float u = unit();
		BFont valueFont = store_font(14, true);
		BFont captionFont = store_font(10.5f, false);
		font_height valueHeight;
		font_height captionHeight;
		valueFont.GetHeight(&valueHeight);
		captionFont.GetHeight(&captionHeight);
		float text = std::max(valueFont.StringWidth(fValue.String()),
			captionFont.StringWidth(fCaption.String()));
		return BSize((fFirst ? 0 : roundf(18 * u)) + roundf(24 * u) + roundf(8 * u)
				+ std::min(ceilf(text) + 1, most) + roundf(18 * u),
			std::max(roundf(24 * u), ceilf(valueHeight.ascent + valueHeight.descent)
				+ ceilf(captionHeight.ascent + captionHeight.descent)));
	}

private:
	BBitmap*	fIcon;
	BString		fValue;
	BString		fCaption;
	BMessage*	fMessage;
	bool		fFirst;
	bool		fIsNumber;
};


/*!	A label of the install block (L16, L19, the mockup's .made and .pick):
	"Made for R5" pale yellow with a gold dot and a gold line, "Editor's
	pick" in the accent colour with a star. Round in every theme
	(store_pill_radius()).
*/
class LabelPill : public BView {
public:
	LabelPill(const char* text, rgb_color fill, rgb_color line, rgb_color textColor,
		rgb_color dot, BBitmap* icon = NULL)
		:
		BView("label", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fText(text),
		fFill(fill),
		fLine(line),
		fTextColor(textColor),
		fDot(dot),
		fIcon(icon)
	{
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
		BFont font = store_font(10.5f, true);
		SetFont(&font);
	}

	virtual ~LabelPill()
	{
		delete fIcon;
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect updateRect)
	{
		float u = unit();
		BRect bounds = Bounds();
		float radius = store_pill_radius(bounds.Height() + 1);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(fFill);
		FillRoundRect(bounds, radius, radius);
		SetHighColor(fLine);
		StrokeRoundRect(bounds, radius, radius);
		float x = roundf(5 * u);
		float side = roundf(11 * u);
		float middle = bounds.top + (bounds.Height() + 1) / 2;
		if (fIcon != NULL) {
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			float top = roundf(middle - side / 2);
			DrawBitmap(fIcon, fIcon->Bounds(), BRect(x, top, x + side - 1, top + side - 1),
				B_FILTER_BITMAP_BILINEAR);
			SetDrawingMode(B_OP_OVER);
			x += side + roundf(3 * u);
		} else if (fDot.alpha != 0) {
			float dot = roundf(6 * u);
			BRect frame(x, roundf(middle - dot / 2), x + dot - 1, roundf(middle - dot / 2) + dot - 1);
			SetHighColor(fDot);
			FillEllipse(frame);
			x += dot + roundf(4 * u);
		} else
			x = roundf(8 * u);
		SetHighColor(fTextColor);
		font_height height;
		GetFontHeight(&height);
		DrawString(fText.String(), BPoint(x,
			roundf((bounds.Height() - height.ascent - height.descent) / 2 + height.ascent)));
	}

	virtual BSize MinSize()
	{
		float u = unit();
		font_height height;
		GetFontHeight(&height);
		float lead = fIcon != NULL ? roundf(5 * u) + roundf(11 * u) + roundf(3 * u)
			: fDot.alpha != 0 ? roundf(5 * u) + roundf(6 * u) + roundf(4 * u) : roundf(8 * u);
		return BSize(lead + ceilf(StringWidth(fText.String())) + roundf(8 * u),
			ceilf(height.ascent + height.descent) + roundf(4 * u));
	}

	virtual BSize MaxSize()
	{
		return MinSize();
	}

	virtual BSize PreferredSize()
	{
		return MinSize();
	}

private:
	BString		fText;
	rgb_color	fFill;
	rgb_color	fLine;
	rgb_color	fTextColor;
	rgb_color	fDot;
	BBitmap*	fIcon;
};


/*!	The tabs' pages: as high as the one shown. BCardLayout takes the
	highest of all its pages, and a long list of reviews made About as high
	as itself, its cards stretched to fill it.
*/
class TabLayout : public BCardLayout {
public:
	virtual BSize BaseMinSize()
	{
		BSize size = BCardLayout::BaseMinSize();
		if (VisibleItem() != NULL)
			size.height = VisibleItem()->MinSize().height;
		return size;
	}

	virtual bool HasHeightForWidth()
	{
		return VisibleItem() != NULL && VisibleItem()->HasHeightForWidth();
	}

	virtual void GetHeightForWidth(float width, float* min, float* max, float* preferred)
	{
		if (VisibleItem() != NULL)
			VisibleItem()->GetHeightForWidth(width, min, max, preferred);
		else
			BCardLayout::GetHeightForWidth(width, min, max, preferred);
	}

protected:
	virtual void DoLayout()
	{
		// BCardLayout gives a page at least the height of the highest one
		if (VisibleItem() != NULL)
			VisibleItem()->AlignInFrame(LayoutArea());
	}
};


/*!	HaikuDepot's blue star from the program's own resources, at \a side. */
static BBitmap*
star_icon(float side)
{
	BResources* resources = BApplication::AppResources();
	if (resources == NULL)
		return NULL;
	size_t size = 0;
	const void* data = resources->LoadResource(B_VECTOR_ICON_TYPE, RSRC_STAR_BLUE, &size);
	if (data == NULL || size == 0)
		return NULL;
	return r5_vector_icon_bitmap(static_cast<const uint8*>(data), size, side);
}


static BString
category_name(const PackageInfoRef& package)
{
	PackageClassificationInfoRef classification = package->PackageClassificationInfo();
	if (!classification.IsSet() || classification->CountCategories() == 0)
		return BString();
	CategoryRef category = classification->CategoryAtIndex(0);
	if (!category.IsSet())
		return BString();
	return category->Name();
}


static BString
category_code(const PackageInfoRef& package)
{
	PackageClassificationInfoRef classification = package->PackageClassificationInfo();
	if (!classification.IsSet() || classification->CountCategories() == 0)
		return BString();
	CategoryRef category = classification->CategoryAtIndex(0);
	if (!category.IsSet())
		return BString();
	return category->Code();
}


static BString
rating_count_text(int count)
{
	BString text;
	static BStringFormat format(B_TRANSLATE("{0, plural, one{# rating} other{# ratings}}"));
	format.Format(text, count);
	return text;
}


// #pragma mark - AppPage


AppPage::AppPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("app page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fActionProgress(-1.0f),
	fScreenshotIndex(0),
	fRequiresOpen(false),
	fColumns(kMoreLikeThisCount)
{
	float u = unit();

	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetChosenFont(be_bold_font);
	fTabs->AddSegment(B_TRANSLATE("About"));
	fTabs->AddSegment(B_TRANSLATE("Reviews"));
	fTabs->AddSegment(B_TRANSLATE("Versions"));
	fTabs->SetEqualWidths(true);
	// .pills span: 26 pixels beside each name
	fTabs->SetExplicitMinSize(BSize(3 * (be_bold_font->StringWidth(B_TRANSLATE("Versions"))
		+ roundf(52 * u)), B_SIZE_UNSET));
	fTabs->SetValue(kTabAbout);

	// the tabs over a BCardLayout, as the Tracker page in Settings
	fTabLayout = new TabLayout();
	BView* tabPages = new BView("tab pages", 0, fTabLayout);
	// edge to edge, with Discover's 12 margin (the page's insets)
	tabPages->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	tabPages->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fTabLayout->AddView(_BuildAbout());
	fTabLayout->AddView(_BuildReviews());
	fTabLayout->AddView(_BuildVersions());
	fTabLayout->SetVisibleItem(static_cast<int32>(kTabAbout));

	// main: padding 12; the heading card has its own 18. Above it is the
	// row with the back button, which does not scroll (StoreWindow).
	BLayoutBuilder::Group<>(this)
		.SetInsets(roundf(12 * u), 0, roundf(12 * u), roundf(12 * u))
		.Add(_BuildHeading())
		.AddStrut(roundf(12 * u))
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
		.End()
		.AddStrut(roundf(12 * u))
		.Add(tabPages);
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
}


AppPage::~AppPage()
{
}


void
AppPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fTabs->SetTarget(this);
	fOtherVersions->SetTarget(this);
	fRequiresAll->SetTarget(this);
	if (LinkView* seeAll = dynamic_cast<LinkView*>(fMoreTitle->FindView("see all")))
		seeAll->SetTarget(NULL, Window());
	fInstallButton->SetTarget(Window());
	fStopButton->SetTarget(Window());
	fWriteReview->SetTarget(Window());
	for (size_t i = 0; i < fThumbnails.size(); i++)
		fThumbnails[i]->SetTarget(this);
}


void
AppPage::AllAttached()
{
	BGroupView::AllAttached();
	_MatchDescriptionColors();
	_MatchReviewColors();
}


//! Gives \a view and its children the colour of the card they are on.
static void
set_face(BView* view, rgb_color face)
{
	view->SetViewColor(face);
	view->SetLowColor(face);
	view->Invalidate();
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		set_face(child, face);
}


/*!	BCard leaves a BTextView's colours alone, and on the dark theme the
	card's face is a colour of its own: the About text takes the card's
	face so it shows no box of its own (lead, 21 Dec 2026).
*/
void
AppPage::_MatchDescriptionColors()
{
	rgb_color face = fAboutCard->ViewColor();
	fDescriptionView->SetViewColor(face);
	fDescriptionView->SetLowColor(face);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	fDescriptionView->SetFontAndColor(NULL, B_FONT_ALL, &text);
	fDescriptionView->Invalidate();

	// the same for Information and the packages: a grid view keeps the
	// panel's colour, a gray box on the card (QEMU, 22 Dec 2026)
	set_face(fInfoGrid, face);
	set_face(fRequiresGrid, face);
	set_face(fRequiresAll, face);
}


BView*
AppPage::_BuildHeading()
{
	float u = unit();

	fIconView = new BitmapView("icon");
	fIconView->SetScaleBitmap(true);
	fIconView->SetExplicitSize(BSize(roundf(112 * u), roundf(112 * u)));

	fTitleView = new BStringView("title", "");
	BFont titleFont = store_font(22, true);
	fTitleView->SetFont(&titleFont);
	fTitleView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fTitleView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fSummaryView = new BStringView("summary", "");
	fSummaryView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fSummaryView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fSummaryView->SetTruncation(B_TRUNCATE_END);
	fSummaryView->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);

	fFactsGroup = new BGroupView("facts", B_HORIZONTAL, 0);
	// the card shows through: no band of the panel colour behind the facts
	fFactsGroup->SetFlags(fFactsGroup->Flags() | B_TRANSPARENT_BACKGROUND);
	fFactsGroup->SetViewColor(B_TRANSPARENT_COLOR);
	// rating, version, size, category, licence (.facts)
	for (int32 i = 0; i < 5; i++) {
		FactView* fact = new FactView("fact");
		fFacts.push_back(fact);
		fFactsGroup->AddChild(fact);
	}
	// next to no weight: the facts take the room their text needs first
	fFactsGroup->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue(), 0.01f);

	// The install block (L16): the labels at the top, Install low, the
	// link to the other versions under it.
	fLabelsGroup = new BGroupView("labels", B_HORIZONTAL, roundf(6 * u));
	fLabelsGroup->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(18 * u)));
	fInstallButton = new InstallButton("install", B_TRANSLATE("Install"),
		new BMessage(MSG_STORE_INSTALL));
	fStopButton = new BButton("stop", B_TRANSLATE("Stop"), new BMessage(MSG_STORE_STOP));
	fOtherVersions = new LinkView("other versions", B_TRANSLATE("Install other version…"),
		new BMessage(MSG_STORE_OTHER_VERSIONS));
	BFont linkFont = store_font(11.5f, false);
	fOtherVersions->SetFont(&linkFont);
	BSize linkSize(ceilf(linkFont.StringWidth(B_TRANSLATE("Install other version…"))) + 1,
		B_SIZE_UNSET);
	fOtherVersions->SetExplicitMinSize(linkSize);
	fOtherVersions->SetExplicitMaxSize(linkSize);
	fOtherVersions->SetExplicitAlignment(BAlignment(B_ALIGN_HORIZONTAL_CENTER,
		B_ALIGN_VERTICAL_CENTER));
	fInstallNote = new BStringView("note", "");
	BFont small(be_plain_font);
	small.SetSize(roundf(be_plain_font->Size() * 0.9f));
	fInstallNote->SetFont(&small);
	fInstallNote->SetAlignment(B_ALIGN_CENTER);
	// the engine's step texts can be long ("Preparing the installation
	// of …"): cut at the end rather than widen the block
	fInstallNote->SetTruncation(B_TRUNCATE_END);
	fInstallNote->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	// .ib: Install is 32 high across the block
	fInstallButton->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(32 * u)));
	fInstallButton->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(32 * u)));

	// .hr: 250 by 112, padding 9 14 6; the labels at the top, Install
	// and the link under them
	fInstallBlock = new BCard("install block", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(fInstallBlock, B_VERTICAL, roundf(3 * u))
		.SetInsets(roundf(14 * u), roundf(9 * u), roundf(14 * u), roundf(6 * u))
		.Add(fLabelsGroup)
		.AddGlue()
		.AddGroup(B_HORIZONTAL, roundf(6 * u))
			.Add(fInstallButton, 1.0f)
			.Add(fStopButton, 0.0f)
		.End()
		.Add(fOtherVersions)
		.Add(fInstallNote)
		// with labels they sit at the top; without, the button and the link
		// are centred in the block (the glue above and below)
		.AddGlue();
	fInstallBlock->SetExplicitSize(BSize(roundf(250 * u), roundf(112 * u)));
	fStopButton->Hide();

	BCard* heading = new BCard("heading", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(heading, B_HORIZONTAL, roundf(18 * u))
		.SetInsets(roundf(18 * u))
		.Add(fIconView, 0.0f)
		.AddGroup(B_VERTICAL, roundf(4 * u), 1.0f)
			.Add(fTitleView)
			.Add(fSummaryView)
			.AddGlue()
			// .facts: a line over them, 10 under it
			.Add(new BSeparatorView(B_HORIZONTAL, B_PLAIN_BORDER))
			.AddStrut(roundf(6 * u))
			.Add(fFactsGroup)
		.End()
		.Add(fInstallBlock, 0.0f);
	return heading;
}


BView*
AppPage::_BuildAbout()
{
	float u = unit();

	// .viewer: the large picture 372 high, a strip of 180 at the right
	fScreenshotView = new PictureView("screenshot");
	fScreenshotView->SetCover(true);
	fScreenshotView->SetFit(true);
	fScreenshotView->SetExplicitMinSize(BSize(roundf(360 * u), roundf(372 * u)));
	fScreenshotView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(372 * u)));

	fThumbnailGroup = new BGroupView("thumbnails", B_VERTICAL, roundf(8 * u));
	for (int32 i = 0; i < kThumbnailCount; i++) {
		PictureView* thumbnail = new PictureView("thumbnail");
		thumbnail->SetCover(true);
		// the whole screenshot, scaled into the thumbnail (.strip img)
		thumbnail->SetFit(true);
		thumbnail->SetExplicitSize(BSize(roundf(180 * u), roundf(87 * u)));
		BMessage* message = new BMessage(kMsgThumbnail);
		message->AddInt32("index", i);
		thumbnail->SetMessage(message);
		fThumbnails.push_back(thumbnail);
		fThumbnailGroup->AddChild(thumbnail);
	}
	fThumbnailGroup->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	fDescriptionView = new BTextView("description");
	fDescriptionView->MakeEditable(false);
	fDescriptionView->SetWordWrap(true);
	fDescriptionView->SetStylable(false);
	fDescriptionView->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fDescriptionView->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fDescriptionView->SetExplicitMinSize(BSize(roundf(240 * u), B_SIZE_UNSET));
	// a short text starts under the title, not halfway down the card
	fDescriptionView->SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));

	// Information: a 90 pixel column of gray names, the values in bold
	fInfoGrid = new BGridView("information", roundf(8 * u), roundf(4 * u));

	BFont headFont = store_font(13, true);
	BStringView* aboutTitle = new BStringView("about title", B_TRANSLATE("About"));
	aboutTitle->SetFont(&headFont);
	BStringView* infoTitle = new BStringView("info title", B_TRANSLATE("Information"));
	infoTitle->SetFont(&headFont);
	// A string view is at most as wide as its text, and a vertical group at
	// most as wide as its narrowest child (Haiku's OneElementLayouter): the
	// titles would make the page a narrow centred column (lead, 21 Dec 2026)
	aboutTitle->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	infoTitle->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BView* infoLine = new BSeparatorView(B_VERTICAL, B_PLAIN_BORDER);

	// .about2: one card, About 1.3 and Information 1, 20 apart, a line
	// before Information
	BCard* aboutCard = new BCard("about card", BAppearanceKit::B_CARD_DOCUMENT);
	fAboutCard = aboutCard;
	BLayoutBuilder::Group<>(aboutCard, B_HORIZONTAL, roundf(10 * u))
		.SetInsets(roundf(16 * u), roundf(14 * u), roundf(16 * u), roundf(14 * u))
		.AddGroup(B_VERTICAL, roundf(6 * u), 1.3f)
			.Add(aboutTitle)
			.Add(fDescriptionView, 1.0f)
		.End()
		.Add(infoLine, 0.0f)
		.AddGroup(B_VERTICAL, roundf(6 * u), 1.0f)
			.Add(infoTitle)
			.Add(fInfoGrid)
			.AddGlue()
		.End();

	// What is installed with the app: the names and sizes in three columns
	// under a heading (docs/design/appsolutely/dependencies-mockup.html).
	// The 10 above the card belong to it, so without it no gap is left.
	fRequiresTitle = new BStringView("requires title", "");
	fRequiresTitle->SetFont(&headFont);
	fRequiresTitle->SetTruncation(B_TRUNCATE_END);
	BFont smallFont = store_font(11.5f, false);
	fRequiresTotal = new BStringView("requires total", "");
	fRequiresTotal->SetFont(&smallFont);
	fRequiresTotal->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
	fRequiresAll = new LinkView("requires all", "", new BMessage(kMsgRequiresAll));
	fRequiresAll->SetFont(&smallFont);
	fRequiresGrid = new BGridView("requires grid", 0, roundf(3 * u));
	fRequiresRemoved = new BStringView("requires removed", "");
	fRequiresRemoved->SetTruncation(B_TRUNCATE_END);
	fRequiresRemoved->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fRequiresRemoved->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BCard* requiresCard = new BCard("requires card", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(requiresCard, B_VERTICAL, roundf(6 * u))
		.SetInsets(roundf(16 * u), roundf(14 * u), roundf(16 * u), roundf(14 * u))
		.AddGroup(B_HORIZONTAL, roundf(10 * u))
			.Add(fRequiresTitle, 0.0f)
			.Add(fRequiresTotal, 0.0f)
			.AddGlue()
			.Add(fRequiresAll, 0.0f)
		.End()
		.Add(fRequiresGrid)
		.Add(fRequiresRemoved);
	fRequires = new BGroupView("requires", B_VERTICAL, 0);
	fRequires->GroupLayout()->SetInsets(0, roundf(10 * u), 0, 0);
	fRequires->AddChild(requiresCard);
	fRequires->Hide();

	// More like this: a heading with See all, a row of cards (.rail)
	fMoreTitle = store_section_title(B_TRANSLATE("More like this"),
		new BMessage(MSG_STORE_SEE_ALL));
	fMoreLikeThis = new BGroupView("more like this", B_HORIZONTAL, roundf(10 * u));

	BGroupView* about = new BGroupView("about", B_VERTICAL, 0);
	BLayoutBuilder::Group<>(about)
		.AddGroup(B_HORIZONTAL, roundf(8 * u))
			.Add(fScreenshotView, 1.0f)
			.Add(fThumbnailGroup, 0.0f)
		.End()
		.AddStrut(roundf(10 * u))
		.Add(aboutCard, 0.0f)
		.Add(fRequires, 0.0f)
		.AddStrut(roundf(16 * u))
		.Add(fMoreTitle)
		.AddStrut(roundf(8 * u))
		.Add(fMoreLikeThis, 0.0f)
		// room left over stays empty under the cards
		.AddGlue();
	about->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return about;
}


BView*
AppPage::_BuildReviews()
{
	float u = unit();

	fScoreView = new BStringView("score", "");
	BFont scoreFont(be_bold_font);
	scoreFont.SetSize(roundf(be_plain_font->Size() * 3));
	fScoreView->SetFont(&scoreFont);
	fScoreStars = new RatingView("score stars");
	fRatingCountView = new BStringView("rating count", "");
	fRatingSummary = new RatingSummaryView();

	fReviewsGroup = new BGroupView("reviews list", B_VERTICAL, roundf(14 * u));
	fNoReviewsView = new BStringView("no reviews", B_TRANSLATE("No reviews yet."));
	fNoReviewsView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fReviewsGroup->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fWriteReview = new BButton("write review", B_TRANSLATE("Write a review"),
		new BMessage(MSG_STORE_WRITE_REVIEW));
	fWriteReview->Hide();

	BGroupView* reviews = new BGroupView("reviews", B_VERTICAL, roundf(16 * u));
	BLayoutBuilder::Group<>(reviews)
		.AddGroup(B_HORIZONTAL, roundf(24 * u))
			.AddGroup(B_VERTICAL, roundf(4 * u), 0.0f)
				.Add(fScoreView)
				.Add(fScoreStars)
				.Add(fRatingCountView)
			.End()
			.Add(fRatingSummary, 0.0f)
			.AddGlue()
			.AddGroup(B_VERTICAL, 0, 0.0f)
				.Add(fWriteReview)
				.AddGlue()
			.End()
		.End()
		.Add(fNoReviewsView)
		.Add(fReviewsGroup);
	reviews->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	// With a review server the reviews are on a card, as the other tabs
	// (sketch of 23 Dec 2026); without one the tab stays as it was.
	fReviewsCard = NULL;
	if (ServerSettings::ReviewServerUrl().IsEmpty())
		return reviews;
	fReviewsCard = new BCard("reviews card", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(fReviewsCard, B_VERTICAL, 0)
		.SetInsets(roundf(16 * u), roundf(14 * u), roundf(16 * u), roundf(14 * u))
		.Add(reviews);
	return fReviewsCard;
}


BView*
AppPage::_BuildVersions()
{
	float u = unit();
	// .vtab: Version, Source, Date, Size and the button, on a card
	fVersionsList = new AppListView("versions", fModel);
	fVersionsList->SetOpensApp(false);
	fVersionsList->SetIconsShown(false);
	fVersionsList->SetQuietColumns(true);
	fVersionsList->SetTable(kVersionActions);
	AppRowItem installRow("", "", "");
	installRow.AddAction(B_TRANSLATE("Install"), MSG_STORE_INSTALL, true);
	fVersionsList->ReserveActions(installRow);
	AppRowItem openRow("", "", "");
	openRow.AddAction(B_TRANSLATE("Open"), MSG_STORE_OPEN);
	fVersionsList->ReserveActions(openRow);
	BScrollView* scroll = new BScrollView(NULL, fVersionsList, 0, false, true, B_NO_BORDER);

	BAppearanceKit::BSummaryTitleView* head
		= new BAppearanceKit::BSummaryTitleView("versions head");
	head->SetPlain(true);
	head->AddTitle(B_TRANSLATE("Version"));
	head->AddTitle(B_TRANSLATE("Source"), roundf(kVersionSource * u));
	head->AddTitle(B_TRANSLATE("Date"), roundf(kVersionDate * u));
	head->AddTitle(B_TRANSLATE("Size"), roundf(kVersionSize * u));
	head->AddTitle("", fVersionsList->ActionsWidth() + B_V_SCROLL_BAR_WIDTH);

	BCard* card = new BCard("versions scroll", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(card, B_VERTICAL, 0)
		.SetInsets(roundf(8 * u) + 1, roundf(6 * u), 1, roundf(12 * u))
		.Add(head)
		.Add(scroll, 1.0f);
	card->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(320 * u)));
	return card;
}


const BString&
AppPage::PackageName() const
{
	return fPackageName;
}


void
AppPage::SetApp(const BString& packageName)
{
	fPackageName = packageName;
	SetTab(kTabAbout);
	fScreenshotIndex = 0;
	fRequiresOpen = false;
	fOwnReview.MakeEmpty();
	// Refresh() keeps the place in Versions; an app that opens starts at
	// the top
	fVersionsList->MakeEmptyAndDelete();
	Refresh();
	ScrollTo(0, 0);
}


int32
AppPage::Tab() const
{
	return fTabs->Value();
}


void
AppPage::SetTab(int32 tab)
{
	fTabs->SetValue(tab);
	BMessage message(kMsgTab);
	MessageReceived(&message);
}


int32
AppPage::ScreenshotIndex() const
{
	return fScreenshotIndex;
}


void
AppPage::SetScreenshotIndex(int32 index)
{
	fScreenshotIndex = index;
	// the first one when this one is no longer there
	_UpdateScreenshots();
}


void
AppPage::Refresh()
{
	const StoreApp* app = fCatalog->Find(fPackageName);
	if (app == NULL)
		return;
	fPackage = app->package;

	_FillHeading(*app);
	_FillAbout(*app);
	_FillRequires();
	_FillReviews(*app);
	{
		AppListPlace place(fVersionsList);
		_FillVersions(*app);
	}
	UpdateInstallState();
}


void
AppPage::_FillHeading(const StoreApp& app)
{
	float u = unit();

	// BitmapHolder takes the icon over
	BBitmap* icon = StoreCatalog::Icon(*fModel, app.package->Name(), roundf(112 * u));
	if (icon != NULL)
		fIconView->SetBitmap(BitmapHolderRef(new BitmapHolder(icon), true));
	else
		fIconView->UnsetBitmap();

	fTitleView->SetText(app.title.String());
	fSummaryView->SetText(app.summary.String());

	float side = roundf(24 * u);
	int32 fact = 0;

	// the rating (HaikuDepot's star) over "212 ratings", when there is one
	PackageUserRatingInfoRef ratingInfo = app.package->UserRatingInfo();
	UserRatingSummaryRef summary;
	if (ratingInfo.IsSet())
		summary = ratingInfo->Summary();
	if (summary.IsSet() && summary->RatingCount() > 0) {
		BString text;
		text.SetToFormat("%.1f", summary->AverageRating());
		BBitmap* star = star_icon(side);
		BitmapHolderRef blueStar = SharedIcons::IconStarBlue16Scaled();
		if (star == NULL && blueStar.IsSet())
			star = store_copy_bitmap(blueStar->Bitmap());
		fFacts[fact]->Set(star, text.String(),
			rating_count_text(summary->RatingCount()).String(), fact == 0);
		fFacts[fact]->SetIsNumber(true);
		fFacts[fact]->SetMessage(NULL);
		set_view_shown(fFacts[fact++], true);
	}

	// the version (the package type)
	BString version = StoreCatalog::VersionText(app.package);
	if (!version.IsEmpty()) {
		fFacts[fact]->Set(r5_mime_icon_bitmap("application/x-vnd.haiku-package", side),
			version.String(), B_TRANSLATE("Version"), fact == 0);
		fFacts[fact]->SetIsNumber(true);
		fFacts[fact]->SetMessage(NULL);
		set_view_shown(fFacts[fact++], true);
	}

	// the size, which opens the versions with their source (L16)
	BString size = StoreCatalog::SizeText(PackageUtils::Size(app.package));
	if (!size.IsEmpty()) {
		fFacts[fact]->Set(r5_vector_icon_bitmap(kR5NVMeDriveIcon, sizeof(kR5NVMeDriveIcon),
			side), size.String(), B_TRANSLATE("Size"), fact == 0);
		fFacts[fact]->SetIsNumber(true);
		fFacts[fact]->SetMessage(new BMessage(MSG_STORE_OTHER_VERSIONS));
		set_view_shown(fFacts[fact++], true);
	}

	// the category (the folder type)
	BString category = category_name(app.package);
	if (!category.IsEmpty()) {
		fFacts[fact]->Set(r5_mime_icon_bitmap("application/x-vnd.Be-directory", side),
			category.String(), B_TRANSLATE("Category"), fact == 0);
		fFacts[fact]->SetIsNumber(false);
		BMessage* message = new BMessage(MSG_STORE_SHOW_CATEGORY);
		message->AddString(STORE_KEY_CODE, category_code(app.package));
		fFacts[fact]->SetMessage(message);
		set_view_shown(fFacts[fact++], true);
	}

	// the licence (plain text), the first the package lists; all of them
	// in Information
	BString license;
	if (app.package->CoreInfo().IsSet())
		license = app.package->CoreInfo()->License();
	int32 comma = license.FindFirst(", ");
	if (comma >= 0)
		license.Truncate(comma);
	// always shown, as the mockup's five facts; a package that lists no
	// licence says so rather than leaving a gap
	if (license.IsEmpty())
		license = B_TRANSLATE("Not listed");
	fFacts[fact]->Set(r5_mime_icon_bitmap("text/plain", side), license.String(),
		B_TRANSLATE("License"), fact == 0);
	fFacts[fact]->SetIsNumber(false);
	fFacts[fact]->SetMessage(NULL);
	set_view_shown(fFacts[fact++], true);

	for (; fact < static_cast<int32>(fFacts.size()); fact++) {
		set_view_shown(fFacts[fact], false);
	}

	// the labels sit only here on the app page (L23)
	store_empty_group(fLabelsGroup);
	fLabelsGroup->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	if (app.madeForR5) {
		rgb_color face = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		if (face.IsDark()) {
			fLabelsGroup->AddChild(new LabelPill(B_TRANSLATE("Made for R5"),
				mix_color(face, kR5LabelGold, 31), mix_color(face, kR5LabelGold, 71),
				kR5LabelDarkText, kR5LabelDot));
		} else {
			fLabelsGroup->AddChild(new LabelPill(B_TRANSLATE("Made for R5"), kR5LabelFill,
				kR5LabelLine, kR5LabelText, kR5LabelDot));
		}
	}
	if (PackageUtils::IsProminent(app.package)) {
		// .pick: the accent colour 9 % behind, 22 % as the line
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		rgb_color face = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color none = { 0, 0, 0, 0 };
		fLabelsGroup->AddChild(new LabelPill(B_TRANSLATE("Editor's pick"),
			mix_color(face, accent, 23), mix_color(face, accent, 56), accent, none,
			star_icon(roundf(11 * u))));
	}
	fLabelsGroup->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	// no labels: no empty row above the button
	set_view_shown(fLabelsGroup, app.madeForR5 || PackageUtils::IsProminent(app.package));
}


void
AppPage::SetActionBusy(const BString& packageName, bool busy)
{
	bool changed = busy ? fBusyPackages.insert(packageName).second
		: fBusyPackages.erase(packageName) > 0;
	if (changed && packageName == fPackageName)
		UpdateInstallState();
}


void
AppPage::SetActionStatus(const BString& packageName, const BString& status,
	float progress)
{
	if (fActionPackage == packageName && fActionStatus == status
		&& fActionProgress == progress) {
		return;
	}
	fActionPackage = status.IsEmpty() ? BString() : packageName;
	fActionStatus = status;
	fActionProgress = progress;
	if (packageName == fPackageName)
		UpdateInstallState();
}


void
AppPage::UpdateInstallState()
{
	const StoreApp* app = fCatalog->Find(fPackageName);
	if (app == NULL)
		return;

	// the model's package has the download state (InstallPackageProcess)
	PackageInfoRef package = fModel->PackageForName(fPackageName);
	if (!package.IsSet())
		package = app->package;
	PackageState state = PackageUtils::State(package);

	BMessage* message = NULL;
	BString label;
	BString note;
	bool enabled = true;
	// the package's own state only covers its own download; the job runs
	// on while the other packages download and install (lead, 21 Dec 2026)
	bool busy = state == PENDING || state == DOWNLOADING
		|| fBusyPackages.find(fPackageName) != fBusyPackages.end();

	if (busy) {
		// the whole job (every package it downloads, by size) when the
		// window has it; else this package's own download
		float progress = state == DOWNLOADING ? PackageUtils::DownloadProgress(package) : 0.0f;
		if (fActionPackage == fPackageName && fActionProgress >= 0)
			progress = fActionProgress;
		fInstallButton->SetProgress(progress);
	} else
		fInstallButton->SetProgress(-1);

	if (app->installed && app->update.IsSet()) {
		label = B_TRANSLATE("Update");
		message = new BMessage(MSG_STORE_UPDATE);
		// the page is of the store's pick; the update comes from the app's
		// own source, which can be another
		BString source = PackageUtils::DepotName(app->update);
		if (source != app->depot) {
			note = B_TRANSLATE("%version% from %source%");
			note.ReplaceAll("%version%", StoreCatalog::VersionText(app->update));
			note.ReplaceAll("%source%", source);
		}
	} else if (app->installed || (!busy && (state == ACTIVATED || state == INSTALLED))) {
		// a package without a program has nothing to open
		enabled = app->canOpen || !app->installed;
		label = enabled ? B_TRANSLATE("Open") : B_TRANSLATE("Installed");
		message = new BMessage(MSG_STORE_OPEN);
	} else {
		label = B_TRANSLATE("Install");
		message = new BMessage(MSG_STORE_INSTALL);
		if (!app->filePath.IsEmpty() && app->installedVersion.InitCheck() == B_OK) {
			// another version than the one of this file
			note = B_TRANSLATE("Version %version% is installed.");
			note.ReplaceAll("%version%", StoreCatalog::VersionText(app->installedVersion));
		}
		if (!app->canInstall) {
			enabled = false;
			note = B_TRANSLATE("This source cannot install apps yet.");
		}
	}
	message->AddString(STORE_KEY_NAME, fPackageName);
	fInstallButton->SetMessage(message);
	fInstallButton->SetLabel(label.String());
	fInstallButton->SetEnabled(enabled && !busy);
	if (Window() != NULL)
		fInstallButton->SetTarget(Window());

	set_view_shown(fStopButton, busy);
	BMessage* stop = new BMessage(MSG_STORE_STOP);
	stop->AddString(STORE_KEY_NAME, fPackageName);
	fStopButton->SetMessage(stop);
	if (Window() != NULL)
		fStopButton->SetTarget(Window());

	// what comes with it, unless there is something else to say
	const InstallPlan* plan = busy ? NULL : fCatalog->Plan(fPackageName);
	if (note.IsEmpty() && plan != NULL && !plan->packages.empty())
		note = _RequiresText(*plan);
	if (!fActionStatus.IsEmpty() && fActionPackage == fPackageName)
		note = fActionStatus;
	fInstallNote->SetText(note.String());
	// an empty note takes no line, so the button stays in the middle
	set_view_shown(fInstallNote, !note.IsEmpty());
	// a package file is not one of the versions of the sources
	size_t own = app->filePath.IsEmpty() ? 1 : 0;
	bool otherVersions
		= StoreCatalog::Versions(*fModel, app->package->Name()).size() > own;
	set_view_shown(fOtherVersions, otherVersions);
}


ScreenshotCoordinate
AppPage::_Coordinate(int32 index) const
{
	// the large picture's size; the thumbnails are scaled from it
	return StoreCatalog::Screenshot(fPackage, index);
}


std::vector<ScreenshotCoordinate>
AppPage::WantedScreenshots() const
{
	std::vector<ScreenshotCoordinate> wanted;
	if (!fPackage.IsSet())
		return wanted;
	int32 count = fPackage->ScreenshotInfo().IsSet()
		? std::min(fPackage->ScreenshotInfo()->Count(), kThumbnailCount) : 0;
	for (int32 i = 0; i < count; i++) {
		// every one not decoded yet; one on disk comes through the same path
		ScreenshotCoordinate coordinate = _Coordinate(i);
		if (coordinate.IsValid() && fCatalog->Picture(coordinate) == NULL)
			wanted.push_back(coordinate);
	}
	// the first picture of each card under More like this
	for (size_t i = 0; i < fMoreNames.size(); i++) {
		const StoreApp* app = fCatalog->Find(fMoreNames[i]);
		if (app == NULL)
			continue;
		ScreenshotCoordinate coordinate = StoreCatalog::Screenshot(app->package, 0);
		if (coordinate.IsValid() && fCatalog->Picture(coordinate) == NULL
			&& std::find(wanted.begin(), wanted.end(), coordinate) == wanted.end()) {
			wanted.push_back(coordinate);
		}
	}
	return wanted;
}


void
AppPage::_LoadScreenshot(int32 index, PictureView* view)
{
	// decoded off the window's thread (StoreWindow::ScreenshotCached());
	// NULL until it arrives
	view->SetPicture(fCatalog->Picture(_Coordinate(index)));
}


void
AppPage::_ShowScreenshot(int32 index)
{
	fScreenshotIndex = index;
	_LoadScreenshot(index, fScreenshotView);
	for (int32 i = 0; i < static_cast<int32>(fThumbnails.size()); i++)
		fThumbnails[i]->SetMarked(i == index);
}


void
AppPage::ScreenshotCached(const ScreenshotCoordinate& coordinate)
{
	if (!fPackage.IsSet())
		return;
	for (size_t i = 0; i < fMoreNames.size(); i++) {
		const StoreApp* app = fCatalog->Find(fMoreNames[i]);
		if (app != NULL && StoreCatalog::Screenshot(app->package, 0) == coordinate)
			fMoreCards[i]->SetPicture(fCatalog->Picture(coordinate));
	}
	for (int32 i = 0; i < static_cast<int32>(fThumbnails.size()); i++) {
		if (_Coordinate(i) == coordinate) {
			_LoadScreenshot(i, fThumbnails[i]);
			if (i == fScreenshotIndex)
				_LoadScreenshot(i, fScreenshotView);
		}
	}
}


void
AppPage::ScreenshotMissing(const ScreenshotCoordinate& coordinate)
{
	for (size_t i = 0; i < fMoreNames.size(); i++) {
		const StoreApp* app = fCatalog->Find(fMoreNames[i]);
		if (app != NULL && StoreCatalog::Screenshot(app->package, 0) == coordinate)
			fMoreCards[i]->SetPictureArea(false);
	}
	for (int32 i = 0; i < static_cast<int32>(fThumbnails.size()); i++) {
		if (_Coordinate(i) == coordinate) {
			_UpdateScreenshots();
			break;
		}
	}
}


/*!	The large picture and the strip: every screenshot the server lists and
	did not fail to give. Without one the area is left out: About and
	Information move up, no large empty box (lead, 21 Dec 2026).
*/
void
AppPage::_UpdateScreenshots()
{
	int32 first = -1;
	bool chosenShown = false;
	for (int32 i = 0; i < static_cast<int32>(fThumbnails.size()); i++) {
		ScreenshotCoordinate coordinate = _Coordinate(i);
		bool show = coordinate.IsValid() && !fCatalog->PictureMissing(coordinate);
		if (show) {
			_LoadScreenshot(i, fThumbnails[i]);
			if (first < 0)
				first = i;
			if (i == fScreenshotIndex)
				chosenShown = true;
		}
		set_view_shown(fThumbnails[i], show);
	}
	set_view_shown(fScreenshotView, first >= 0);
	set_view_shown(fThumbnailGroup, first >= 0);
	_ShowScreenshot(chosenShown ? fScreenshotIndex : std::max(first, static_cast<int32>(0)));
}


/*!	Whether a card of \a app has a picture: the server lists one and did
	not fail to give it (the rule of Discover's rails).
*/
bool
AppPage::_HasPicture(const StoreApp& app) const
{
	return app.package->ScreenshotInfo().IsSet()
		&& app.package->ScreenshotInfo()->Count() > 0
		&& !fCatalog->PictureMissing(StoreCatalog::Screenshot(app.package, 0));
}


void
AppPage::_FillAbout(const StoreApp& app)
{
	float u = unit();

	// screenshots: the program's own content (L10); more in a column
	fScreenshotView->SetEmptyText(B_TRANSLATE("Loading screenshot…"));
	_UpdateScreenshots();

	BString description;
	PackageLocalizedTextRef text = app.package->LocalizedText();
	if (text.IsSet())
		description = text->Description();
	if (description.IsEmpty())
		description = app.summary;
	fDescriptionView->SetText(description.String());

	// Information: version, source, size, developer, website, licence
	store_empty_group(fInfoGrid);
	struct {
		const char*	label;
		BString		value;
	} rows[] = {
		{ B_TRANSLATE("Version"), StoreCatalog::VersionText(app.package) },
		// of an installed app where it came from, else where it would
		{ B_TRANSLATE("Source"), app.installedDepot.IsEmpty() ? app.depot : app.installedDepot },
		{ B_TRANSLATE("File"), app.filePath.IsEmpty() ? BString() : BString(
			BPath(app.filePath.String()).Leaf()) },
		{ B_TRANSLATE("Size"), StoreCatalog::SizeText(PackageUtils::Size(app.package)) },
		{ B_TRANSLATE("Developer"), PackageUtils::PublisherName(app.package) },
		{ B_TRANSLATE("Website"), BString() },
		{ B_TRANSLATE("License"), BString() }
	};
	PackageCoreInfoRef core = app.package->CoreInfo();
	if (core.IsSet() && core->Publisher().IsSet())
		rows[5].value = core->Publisher()->Website();
	if (core.IsSet())
		rows[6].value = core->License();

	int32 row = 0;
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		if (rows[i].value.IsEmpty())
			continue;
		BStringView* label = new BStringView(NULL, rows[i].label);
		label->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
		label->SetExplicitSize(BSize(roundf(90 * u) - roundf(8 * u), B_SIZE_UNSET));
		label->SetTruncation(B_TRUNCATE_END);
		BStringView* value = new BStringView(NULL, rows[i].value.String());
		value->SetFont(be_bold_font);
		value->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		value->SetTruncation(B_TRUNCATE_MIDDLE);
		value->SetExplicitMinSize(BSize(roundf(100 * u), B_SIZE_UNSET));
		fInfoGrid->GridLayout()->AddView(label, 0, row);
		fInfoGrid->GridLayout()->AddView(value, 1, row);
		row++;
	}

	// More like this: apps of the same category, R5's own first (P4)
	store_empty_group(fMoreLikeThis);
	fMoreCards.clear();
	fMoreNames.clear();
	BString code = category_code(app.package);
	// "See all" opens the category; there is none without one
	LinkView* seeAll = dynamic_cast<LinkView*>(fMoreTitle->FindView("see all"));
	if (seeAll != NULL) {
		BMessage* message = new BMessage(MSG_STORE_SEE_ALL);
		message->AddString(STORE_KEY_CODE, code);
		seeAll->SetMessage(message);
		set_view_shown(seeAll, !code.IsEmpty());
	}
	std::vector<const StoreApp*> similar;
	if (!code.IsEmpty()) {
		const std::vector<StoreApp>& apps = fCatalog->Apps();
		for (size_t i = 0; i < apps.size(); i++) {
			if (apps[i].name == app.name || !apps[i].desktop
				|| !StoreCatalog::InCategory(apps[i], code)) {
				continue;
			}
			similar.push_back(&apps[i]);
		}
		std::stable_sort(similar.begin(), similar.end(),
			[](const StoreApp* a, const StoreApp* b) {
				return a->madeForR5 && !b->madeForR5;
			});
		// apps with a screenshot first, as on Discover's rails
		std::stable_partition(similar.begin(), similar.end(),
			[this](const StoreApp* app) { return _HasPicture(*app); });
	}
	for (int32 i = 0; i < static_cast<int32>(similar.size())
			&& i < std::min(kMoreLikeThisCount, fColumns); i++) {
		BMessage* message = new BMessage(MSG_STORE_SHOW_APP);
		message->AddString(STORE_KEY_NAME, similar[i]->name);
		BActionCard* card = new BActionCard(similar[i]->name.String(), message);
		card->SetExplicitMinSize(BSize(store_card_min_width(), B_SIZE_UNSET));
		card->SetTitle(similar[i]->title.String());
		card->SetSummary(similar[i]->summary.String());
		BBitmap* icon = StoreCatalog::Icon(*fModel, similar[i]->name, roundf(32 * u));
		card->SetIcon(icon);
		delete icon;
		// the same card as Discover's rails (.app), its picture on top; an
		// app without screenshots has no picture's place (no empty box)
		if (_HasPicture(*similar[i])) {
			card->SetPictureArea(true);
			card->SetPicture(fCatalog->Picture(
				StoreCatalog::Screenshot(similar[i]->package, 0)));
		}
		if (similar[i]->madeForR5) {
			card->SetFaintTags(true);
			card->SetTagColor(kStoreR5Gold);
			card->AddTag(B_TRANSLATE("Made for R5"));
			// the label opens the app, as the rest of the card
			card->SetTagMessage(new BMessage(*message));
		}
		fMoreLikeThis->AddChild(card);
		fMoreCards.push_back(card);
		fMoreNames.push_back(similar[i]->name);
	}
	if (similar.empty())
		fMoreLikeThis->AddChild(new BStringView(NULL, B_TRANSLATE("Nothing like it yet.")));
	// the cards fill the row, as Discover's; places without a card stay empty
	int32 empty = std::min(kMoreLikeThisCount, fColumns)
		- static_cast<int32>(fMoreCards.size());
	if (empty > 0)
		fMoreLikeThis->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue(), empty);
}


void
AppPage::UpdatePlan()
{
	_FillRequires();
	UpdateInstallState();
}


//! "Requires 13 packages, 18 MB"; without the size when one is not known
BString
AppPage::_RequiresText(const InstallPlan& plan) const
{
	BString text;
	static BStringFormat format(B_TRANSLATE(
		"{0, plural, one{Requires # package} other{Requires # packages}}"));
	format.Format(text, static_cast<int32>(plan.packages.size()));
	BString size = StoreCatalog::SizeText(StoreCatalog::PlanSize(*fModel, plan));
	if (!size.IsEmpty())
		text << ", " << size;
	return text;
}


/*!	The card with the packages that are installed with the app; no card when
	there are none, for an app that is up to date, and while that is not
	known. What is on the computer already is not in it.
*/
void
AppPage::_FillRequires()
{
	float u = unit();
	store_empty_group(fRequiresGrid);
	const InstallPlan* plan = fCatalog->Plan(fPackageName);
	if (plan == NULL || (plan->packages.empty() && plan->removed.empty())) {
		set_view_shown(fRequires, false);
		return;
	}

	size_t count = plan->packages.size();
	fRequiresTitle->SetText(count == 0 ? B_TRANSLATE("This app replaces other packages")
		: count == 1 ? B_TRANSLATE("This app requires the following package")
		: B_TRANSLATE("This app requires the following packages"));
	// The row gives a view no more than its minimum: the whole heading, and
	// only a very long translation is cut off.
	BFont titleFont;
	fRequiresTitle->GetFont(&titleFont);
	fRequiresTitle->SetExplicitMinSize(BSize(std::min(roundf(400 * u),
		ceilf(titleFont.StringWidth(fRequiresTitle->Text())) + 1), B_SIZE_UNSET));

	// "13 to install, 18 MB"
	BString total;
	if (count > 0) {
		static BStringFormat format(B_TRANSLATE(
			"{0, plural, one{# to install} other{# to install}}"));
		format.Format(total, static_cast<int32>(count));
		BString size = StoreCatalog::SizeText(StoreCatalog::PlanSize(*fModel, *plan));
		if (!size.IsEmpty())
			total << ", " << size;
	}
	fRequiresTotal->SetText(total.String());

	BString link;
	if (count > kRequiresShown) {
		if (fRequiresOpen)
			link = B_TRANSLATE("Show less");
		else {
			link = B_TRANSLATE("Show all %count%");
			BString number;
			number << static_cast<int32>(count);
			link.ReplaceAll("%count%", number);
		}
		BFont font;
		fRequiresAll->GetFont(&font);
		BSize size(ceilf(font.StringWidth(link.String())) + 1, B_SIZE_UNSET);
		fRequiresAll->SetText(link.String());
		fRequiresAll->SetExplicitMinSize(size);
		fRequiresAll->SetExplicitMaxSize(size);
	}
	set_view_shown(fRequiresAll, !link.IsEmpty());

	// a name, its size and a gap for each column, always three columns, so
	// one package does not take the whole width
	BGridLayout* grid = fRequiresGrid->GridLayout();
	for (int32 i = 0; i < kRequiresColumns; i++) {
		grid->SetColumnWeight(i * 3, 1.0f);
		grid->SetMinColumnWidth(i * 3, roundf(120 * u));
		grid->SetColumnWeight(i * 3 + 1, 0.0f);
		grid->SetMinColumnWidth(i * 3 + 1, roundf(60 * u));
		if (i > 0) {
			grid->SetColumnWeight(i * 3 - 1, 0.0f);
			grid->SetMinColumnWidth(i * 3 - 1, roundf(28 * u));
		}
	}

	size_t shown = fRequiresOpen ? count : std::min(count, kRequiresShown);
	int32 lastRow = (static_cast<int32>(shown) - 1) / kRequiresColumns * 2;
	BFont smallFont = store_font(11.5f, false);
	for (size_t i = 0; i < shown; i++) {
		const InstallPlan::Package& package = plan->packages[i];
		BString name;
		switch (package.change) {
			case InstallPlan::PACKAGE_UPDATED:
				name = B_TRANSLATE("%package% (update)");
				break;
			case InstallPlan::PACKAGE_OLDER:
				name = B_TRANSLATE("%package% (older version)");
				break;
			case InstallPlan::PACKAGE_MOVED:
				name = B_TRANSLATE("%package% (from %source%)");
				break;
			default:
				name = "%package%";
				break;
		}
		name.ReplaceAll("%package%", package.name);
		name.ReplaceAll("%source%", package.depot);

		BStringView* nameView = new BStringView(NULL, name.String());
		nameView->SetFont(be_bold_font);
		nameView->SetTruncation(B_TRUNCATE_END);
		nameView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
		nameView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

		PackageInfoRef info = fModel->PackageForNameAndDepot(package.name, package.depot);
		BString size;
		if (info.IsSet())
			size = StoreCatalog::SizeText(PackageUtils::Size(info));
		BStringView* sizeView = new BStringView(NULL, size.String());
		sizeView->SetFont(&smallFont);
		sizeView->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
		sizeView->SetAlignment(B_ALIGN_RIGHT);
		sizeView->SetExplicitMinSize(BSize(roundf(60 * u), B_SIZE_UNSET));
		sizeView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

		int32 column = static_cast<int32>(i) % kRequiresColumns;
		int32 row = static_cast<int32>(i) / kRequiresColumns * 2;
		grid->AddView(nameView, column * 3, row);
		grid->AddView(sizeView, column * 3 + 1, row);
		// a thin line under every row but the last, in two parts: with a view
		// over two columns the grid does not look at the column weights
		if (row < lastRow) {
			grid->AddView(new BSeparatorView(B_HORIZONTAL, B_PLAIN_BORDER), column * 3, row + 1);
			grid->AddView(new BSeparatorView(B_HORIZONTAL, B_PLAIN_BORDER), column * 3 + 1,
				row + 1);
		}
	}
	// a first row that is not full: glue holds the empty columns open
	for (int32 i = static_cast<int32>(shown); shown > 0 && i < kRequiresColumns; i++) {
		grid->AddItem(BSpaceLayoutItem::CreateGlue(), i * 3, 0);
		grid->AddItem(BSpaceLayoutItem::CreateHorizontalStrut(roundf(60 * u)), i * 3 + 1, 0);
	}
	set_view_shown(fRequiresGrid, count > 0);

	BString removed;
	for (size_t i = 0; i < plan->removed.size(); i++) {
		const StoreApp* app = fCatalog->Find(plan->removed[i]);
		if (i > 0)
			removed << ", ";
		removed << (app != NULL ? app->title : plan->removed[i]);
	}
	if (!removed.IsEmpty()) {
		BString names(removed);
		removed = B_TRANSLATE("The following will be removed:");
		removed << " " << names;
	}
	fRequiresRemoved->SetText(removed.String());
	set_view_shown(fRequiresRemoved, !removed.IsEmpty());

	set_view_shown(fRequires, true);
	if (Window() != NULL)
		_MatchDescriptionColors();
	fTabLayout->InvalidateLayout();
}


void
AppPage::_FillReviews(const StoreApp& app)
{
	PackageUserRatingInfoRef info = app.package->UserRatingInfo();
	UserRatingSummaryRef summary;
	if (info.IsSet())
		summary = info->Summary();

	// "212 ratings", without naming the server (L22)
	if (summary.IsSet() && summary->RatingCount() > 0) {
		BString score;
		score.SetToFormat("%.1f", summary->AverageRating());
		fScoreView->SetText(score.String());
		fScoreStars->SetRating(summary->AverageRating());
		fRatingCountView->SetText(rating_count_text(summary->RatingCount()).String());
	} else {
		fScoreView->SetText("–");
		fScoreStars->SetRating(RATING_MISSING);
		fRatingCountView->SetText(rating_count_text(0).String());
	}
	fRatingSummary->SetToSummary(summary);

	store_empty_group(fReviewsGroup);

	DepotInfoRef depot = fModel->DepotForName(PackageUtils::DepotName(app.package));
	bool canWrite = depot.IsSet() && ServerSettings::DataServerHasReviews(depot->DataServer());
	BString ownCode(fOwnReview.GetString("code", ""));
	bool none = true;

	BMessage write(MSG_STORE_WRITE_REVIEW);
	write.AddString(STORE_KEY_NAME, fPackageName);
	fWriteReview->SetMessage(new BMessage(write));
	set_view_shown(fWriteReview, canWrite && ownCode.IsEmpty());

	if (canWrite && !ownCode.IsEmpty()) {
		// the person's own review first, also while others do not see it
		std::vector<BView*> links;
		links.push_back(_ReviewLink(B_TRANSLATE("Edit"), MSG_STORE_WRITE_REVIEW));
		links.push_back(_ReviewLink(B_TRANSLATE("Remove"), MSG_STORE_REMOVE_REVIEW));

		BView* label = NULL;
		BString state(fOwnReview.GetString("state", ""));
		if (state != "shown") {
			const char* text = state == "pending" ? B_TRANSLATE("Waiting for approval")
				: B_TRANSLATE("Not shown to others");
			rgb_color face = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
			rgb_color noDot = { 0, 0, 0, 0 };
			if (face.IsDark()) {
				label = new LabelPill(text, mix_color(face, kR5LabelGold, 31),
					mix_color(face, kR5LabelGold, 71), kR5LabelDarkText, noDot);
			} else
				label = new LabelPill(text, kR5LabelFill, kR5LabelLine, kR5LabelText, noDot);
		}
		fReviewsGroup->AddChild(_ReviewRow(B_TRANSLATE("Your review"),
			fOwnReview.GetDouble("rating", RATING_MISSING), NULL,
			fOwnReview.GetString("comment", ""), links, label));
		none = false;
	}

	int32 count = info.IsSet() ? info->CountUserRatings() : 0;
	for (int32 i = 0; i < count; i++) {
		UserRatingRef rating = info->UserRatingAtIndex(i);
		if (!rating.IsSet() || (canWrite && !ownCode.IsEmpty() && rating->Code() == ownCode))
			continue;

		BString context(B_TRANSLATE("%date% (version %version%)"));
		context.ReplaceAll("%date%",
			LocaleUtils::TimestampToDateString(rating->CreateTimestamp()));
		context.ReplaceAll("%version%", rating->PackageVersion());

		std::vector<BView*> links;
		if (canWrite) {
			LinkView* report = _ReviewLink(B_TRANSLATE("Report"), MSG_STORE_REPORT_REVIEW);
			report->Message()->AddString(STORE_KEY_CODE, rating->Code());
			report->Message()->AddString("nickname", rating->User().NickName());
			links.push_back(report);
		}
		if (canWrite && !none)
			fReviewsGroup->AddChild(new BSeparatorView(B_HORIZONTAL));
		fReviewsGroup->AddChild(_ReviewRow(rating->User().NickName(), rating->Rating(),
			context, rating->Comment(), links));
		none = false;
	}

	set_view_shown(fNoReviewsView, none);
	_MatchReviewColors();
}


/*!	One review: who, the stars, \a label, \a context and at the right the
	views of \a atEnd, over the text.
*/
BView*
AppPage::_ReviewRow(const char* nickname, float rating, const char* context,
	const char* comment, const std::vector<BView*>& atEnd, BView* label)
{
	float u = unit();

	BStringView* nicknameView = new BStringView(NULL, nickname);
	nicknameView->SetFont(be_bold_font);

	BGroupView* review = new BGroupView(B_VERTICAL, roundf(4 * u));
	BGroupView* line = new BGroupView(B_HORIZONTAL, roundf(10 * u));
	line->AddChild(nicknameView);
	if (rating >= 0) {
		RatingView* stars = new RatingView("stars");
		stars->SetRating(rating);
		line->AddChild(stars);
	}
	if (label != NULL)
		line->AddChild(label);
	if (context != NULL) {
		BStringView* contextView = new BStringView(NULL, context);
		contextView->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			ui_color(B_PANEL_TEXT_COLOR), 150));
		line->AddChild(contextView);
	}
	line->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	for (size_t i = 0; i < atEnd.size(); i++)
		line->AddChild(atEnd[i]);
	review->AddChild(line);

	if (comment[0] != '\0') {
		BTextView* commentView = new BTextView("comment");
		commentView->MakeEditable(false);
		commentView->SetWordWrap(true);
		commentView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		commentView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
		commentView->SetText(comment);
		review->AddChild(commentView);
	}
	return review;
}


/*!	A link of a review; its message to the window names the app. */
LinkView*
AppPage::_ReviewLink(const char* text, uint32 what)
{
	BMessage* message = new BMessage(what);
	message->AddString(STORE_KEY_NAME, fPackageName);
	LinkView* link = new LinkView("review link", text, message);
	BSize size(ceilf(link->StringWidth(text)) + 1, B_SIZE_UNSET);
	link->SetExplicitMinSize(size);
	link->SetExplicitMaxSize(size);
	link->SetTarget(NULL, Window());
	return link;
}


static void
take_card_face(BView* parent, rgb_color face)
{
	for (int32 i = 0; BView* child = parent->ChildAt(i); i++) {
		if (dynamic_cast<LabelPill*>(child) != NULL)
			continue;
		child->SetViewColor(face);
		child->SetLowColor(face);
		if (BTextView* text = dynamic_cast<BTextView*>(child)) {
			rgb_color color = ui_color(B_DOCUMENT_TEXT_COLOR);
			text->SetFontAndColor(NULL, B_FONT_ALL, &color);
		}
		child->Invalidate();
		take_card_face(child, face);
	}
}


/*!	The reviews' views take the face of the card they are on, as About's. */
void
AppPage::_MatchReviewColors()
{
	if (fReviewsCard != NULL)
		take_card_face(fReviewsCard, fReviewsCard->ViewColor());
}


void
AppPage::SetOwnReview(const BString& packageName, const BMessage* review)
{
	if (packageName != fPackageName)
		return;
	fOwnReview.MakeEmpty();
	if (review != NULL)
		fOwnReview = *review;
	const StoreApp* app = fCatalog->Find(fPackageName);
	if (app != NULL)
		_FillReviews(*app);
}


const BMessage&
AppPage::OwnReview() const
{
	return fOwnReview;
}


void
AppPage::_FillVersions(const StoreApp& app)
{
	// One row per source (L17): Version, Source, Date, Size and Install;
	// the store's pick first and marked, What's new when it opens.
	fVersionsList->MakeEmptyAndDelete();

	const BString& name = app.package->Name();
		// not the app's name here when it is a package file
	std::vector<PackageInfoRef> versions = StoreCatalog::Versions(*fModel, name);
	PackageVersionRef r5Version;
	for (size_t i = 0; i < versions.size(); i++) {
		if (StoreCatalog::IsR5Depot(*fModel, PackageUtils::DepotName(versions[i]))) {
			r5Version = PackageUtils::Version(versions[i]);
			break;
		}
	}

	for (size_t i = 0; i < versions.size(); i++) {
		const PackageInfoRef& package = versions[i];
		BString depot = PackageUtils::DepotName(package);
		BString version = StoreCatalog::VersionText(package);
		bool isR5 = StoreCatalog::IsR5Depot(*fModel, depot);

		AppRowItem* item = new AppRowItem(name.String(), version.String(), "");
		item->SetDepot(depot.String());
		item->AddColumn(depot.String(), kVersionSource);

		PackageVersionRef packageVersion = PackageUtils::Version(package);
		if (i == 0)
			item->SetLineNote(B_TRANSLATE("The store's pick"), true);
		else if (!isR5 && r5Version.IsSet() && packageVersion.IsSet()
			&& *packageVersion > *r5Version) {
			// P2: shown only here
			item->SetLineNote(B_TRANSLATE("Newer, not tested on R5"));
		}

		uint64 timestamp = packageVersion.IsSet() ? packageVersion->CreateTimestamp() : 0;
		item->AddColumn(timestamp > 0
			? LocaleUtils::TimestampToDateString(timestamp).String() : "", kVersionDate);
		item->AddColumn(StoreCatalog::SizeText(PackageUtils::Size(package)).String(),
			kVersionSize);

		// two sources can have the same version: only the one it came from
		// is the installed one
		DepotInfoRef source = fModel->DepotForName(depot);
		bool installedThis = app.installed && packageVersion.IsSet()
			&& packageVersion->Compare(app.installedVersion) == 0
			&& (app.installedSourceId.IsEmpty() || !source.IsSet()
				|| source->Identifier() == app.installedSourceId
				|| source->Identifier() == LOCAL_DEPOT_IDENTIFIER);
		bool canInstall = StoreCatalog::CanInstallFrom(*fModel, depot);
		if (installedThis) {
			item->AddAction(app.canOpen ? B_TRANSLATE("Open")
				: B_TRANSLATE("Installed"), MSG_STORE_OPEN);
			item->SetActionsEnabled(app.canOpen);
		} else if (canInstall)
			item->AddAction(B_TRANSLATE("Install"), MSG_STORE_INSTALL, i == 0);

		if (i == 0) {
			PackageLocalizedTextRef text = package->LocalizedText();
			if (text.IsSet() && text->HasChangelog()) {
				BString title(B_TRANSLATE("What's new in %version%"));
				title.ReplaceAll("%version%", version.String());
				item->SetDetail(text->Changelog().String(), title.String());
			}
		}
		fVersionsList->AddItem(item);
	}

	// the store's pick is open at the start (L17)
	if (fVersionsList->CountItems() > 0)
		fVersionsList->Select(0);
}


void
AppPage::ShowVersions()
{
	SetTab(kTabVersions);
}


void
AppPage::SetColumns(int32 columns)
{
	fColumns = std::max(static_cast<int32>(1), columns);
}


void
AppPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
		{
			fTabLayout->SetVisibleItem(fTabs->Value());
			fTabLayout->InvalidateLayout();
			break;
		}

		case B_COLORS_UPDATED:
			// the card takes its new face in its own turn; follow it after
			if (Looper() != NULL)
				Looper()->PostMessage(kMsgMatchColors, this);
			BGroupView::MessageReceived(message);
			break;

		case kMsgMatchColors:
			_MatchDescriptionColors();
			_MatchReviewColors();
			break;

		case MSG_STORE_OTHER_VERSIONS:
			ShowVersions();
			break;

		case kMsgRequiresAll:
			fRequiresOpen = !fRequiresOpen;
			_FillRequires();
			break;

		case kMsgThumbnail:
		{
			int32 index;
			if (message->FindInt32("index", &index) == B_OK)
				_ShowScreenshot(index);
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}
