/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "AppPage.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <LayoutUtils.h>
#include <Messenger.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <ActionCard.h>
#include <Card.h>
#include <R5Icons.h>
#include <SegmentedControl.h>

#include <algorithm>

#include "AppListView.h"
#include "BitmapHolder.h"
#include "HaikuDepotConstants.h"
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
	kTabAbout			= 0,
	kTabReviews			= 1,
	kTabVersions		= 2
};

static const int32 kThumbnailCount = 4;
static const int32 kMoreLikeThisCount = 4;

static const rgb_color kR5LabelFill = { 255, 243, 196, 255 };
static const rgb_color kR5LabelText = { 122, 90, 0, 255 };


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


/*!	One fact of the heading (L15): a small Haiku icon and a text. */
class FactView : public BView {
public:
	FactView(const char* name)
		:
		BView(name, B_WILL_DRAW),
		fIcon(NULL),
		fMessage(NULL)
	{
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
	}

	virtual ~FactView()
	{
		delete fIcon;
		delete fMessage;
	}

	void Set(BBitmap* icon, const char* text)
	{
		delete fIcon;
		fIcon = icon;
		fText = text;
		InvalidateLayout();
		Invalidate();
	}

	void SetMessage(BMessage* message)
	{
		delete fMessage;
		fMessage = message;
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect updateRect)
	{
		float u = unit();
		float side = roundf(16 * u);
		BRect bounds = Bounds();
		if (fIcon != NULL) {
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			float top = roundf((bounds.Height() - side) / 2);
			DrawBitmap(fIcon, fIcon->Bounds(), BRect(0, top, side - 1, top + side - 1),
				B_FILTER_BITMAP_BILINEAR);
		}
		SetDrawingMode(B_OP_OVER);
		rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
		SetHighColor(fMessage != NULL ? ui_color(B_LINK_TEXT_COLOR)
			: mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), text, 200));
		font_height height;
		GetFontHeight(&height);
		DrawString(fText.String(), BPoint(side + roundf(5 * u),
			roundf((bounds.Height() - height.ascent - height.descent) / 2 + height.ascent)));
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
		float u = unit();
		font_height height;
		GetFontHeight(&height);
		return BSize(roundf(16 * u) + roundf(5 * u) + ceilf(StringWidth(fText.String())),
			std::max(roundf(16 * u), ceilf(height.ascent + height.descent)));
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
	BBitmap*	fIcon;
	BString		fText;
	BMessage*	fMessage;
};


/*!	A soft label of the install block (L16, L19): "Made for R5" in pale
	yellow with dark gold text.
*/
class LabelPill : public BView {
public:
	LabelPill(const char* text, rgb_color fill, rgb_color textColor)
		:
		BView("label", B_WILL_DRAW),
		fText(text),
		fFill(fill),
		fTextColor(textColor)
	{
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
		BFont font(be_plain_font);
		font.SetSize(roundf(be_plain_font->Size() * 0.9f));
		SetFont(&font);
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect updateRect)
	{
		BRect bounds = Bounds();
		float radius = 0;
		float left = 0, top = 0, right = 0, bottom = 0;
		be_control_look->GetBackgroundInsets(BControlLook::B_MENU_BAR_BACKGROUND, 0,
			left, top, right, bottom);
		if (left > 6)
			radius = roundf(bounds.Height() / 2);
		SetHighColor(fFill);
		FillRoundRect(bounds, radius, radius);
		SetHighColor(fTextColor);
		SetDrawingMode(B_OP_OVER);
		font_height height;
		GetFontHeight(&height);
		DrawString(fText.String(), BPoint(roundf(8 * unit()),
			roundf((bounds.Height() - height.ascent - height.descent) / 2 + height.ascent)));
	}

	virtual BSize MinSize()
	{
		float u = unit();
		font_height height;
		GetFontHeight(&height);
		return BSize(ceilf(StringWidth(fText.String())) + roundf(16 * u),
			ceilf(height.ascent + height.descent) + roundf(6 * u));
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
	rgb_color	fTextColor;
};


static BBitmap*
copy_bitmap(const BitmapHolderRef& holder)
{
	if (!holder.IsSet() || holder->Bitmap() == NULL)
		return NULL;
	BBitmap* copy = new(std::nothrow) BBitmap(holder->Bitmap());
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


/*!	Removes and deletes the views and the spacers of \a group. */
static void
empty_group(BView* group)
{
	while (BView* child = group->ChildAt(0)) {
		group->RemoveChild(child);
		delete child;
	}
	BLayout* layout = group->GetLayout();
	if (layout == NULL)
		return;
	for (int32 i = layout->CountItems() - 1; i >= 0; i--)
		delete layout->RemoveItem(i);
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
	fScreenshotIndex(0),
	fColumns(kMoreLikeThisCount)
{
	float u = unit();

	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetChosenFont(be_bold_font);
	fTabs->AddSegment(B_TRANSLATE("About"));
	fTabs->AddSegment(B_TRANSLATE("Reviews"));
	fTabs->AddSegment(B_TRANSLATE("Versions"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(kTabAbout);

	BView* about = _BuildAbout();
	BView* reviews = _BuildReviews();
	BView* versions = _BuildVersions();

	BLayoutBuilder::Group<>(this)
		.SetInsets(roundf(18 * u))
		.Add(_BuildHeading())
		.AddStrut(roundf(14 * u))
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
		.End()
		.AddStrut(roundf(14 * u))
		.Add(about)
		.Add(reviews)
		.Add(versions);

	// The tabs show one of the three; a hidden view takes no room.
	reviews->Hide();
	versions->Hide();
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
	fInstallButton->SetTarget(Window());
	fStopButton->SetTarget(Window());
	for (size_t i = 0; i < fThumbnails.size(); i++)
		fThumbnails[i]->SetTarget(this);
}


BView*
AppPage::_BuildHeading()
{
	float u = unit();

	fIconView = new PictureView("icon");
	fIconView->SetExplicitSize(BSize(roundf(112 * u), roundf(112 * u)));

	fTitleView = new BStringView("title", "");
	BFont titleFont(be_bold_font);
	titleFont.SetSize(roundf(be_plain_font->Size() * 1.75f));
	fTitleView->SetFont(&titleFont);
	fTitleView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fTitleView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fSummaryView = new BStringView("summary", "");
	fSummaryView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fSummaryView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fSummaryView->SetTruncation(B_TRUNCATE_END);

	fFactsGroup = new BGroupView("facts", B_HORIZONTAL, roundf(16 * u));
	for (int32 i = 0; i < 4; i++) {
		FactView* fact = new FactView("fact");
		fFacts.push_back(fact);
		fFactsGroup->AddChild(fact);
	}
	fFactsGroup->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	// The install block (L16): the labels at the top, Install low, the
	// link to the other versions under it.
	fLabelsGroup = new BGroupView("labels", B_HORIZONTAL, roundf(6 * u));
	fInstallButton = new InstallButton("install", B_TRANSLATE("Install"),
		new BMessage(MSG_STORE_INSTALL));
	fStopButton = new BButton("stop", B_TRANSLATE("Stop"), new BMessage(MSG_STORE_STOP));
	fOtherVersions = new LinkLabel("other versions", B_TRANSLATE("Install other version…"),
		new BMessage(MSG_STORE_OTHER_VERSIONS));
	fInstallNote = new BStringView("note", "");
	BFont small(be_plain_font);
	small.SetSize(roundf(be_plain_font->Size() * 0.9f));
	fInstallNote->SetFont(&small);
	fInstallNote->SetAlignment(B_ALIGN_CENTER);
	// the engine's step texts can be long ("Preparing the installation
	// of …"): cut at the end rather than widen the block
	fInstallNote->SetTruncation(B_TRUNCATE_END);
	fInstallNote->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fInstallBlock = new BCard("install block", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(fInstallBlock, B_VERTICAL, roundf(6 * u))
		.SetInsets(roundf(12 * u))
		.Add(fLabelsGroup)
		.AddGlue()
		.AddGroup(B_HORIZONTAL, roundf(6 * u))
			.Add(fInstallButton, 1.0f)
			.Add(fStopButton, 0.0f)
		.End()
		.Add(fOtherVersions)
		.Add(fInstallNote);
	fInstallBlock->SetExplicitSize(BSize(roundf(230 * u), roundf(112 * u)));
	fStopButton->Hide();

	BCard* heading = new BCard("heading", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(heading, B_HORIZONTAL, roundf(18 * u))
		.SetInsets(roundf(18 * u))
		.Add(fIconView, 0.0f)
		.AddGroup(B_VERTICAL, roundf(6 * u), 1.0f)
			.AddGlue()
			.Add(fTitleView)
			.Add(fSummaryView)
			.AddStrut(roundf(4 * u))
			.Add(fFactsGroup)
			.AddGlue()
		.End()
		.Add(fInstallBlock, 0.0f);
	return heading;
}


BView*
AppPage::_BuildAbout()
{
	float u = unit();

	fScreenshotView = new PictureView("screenshot");
	fScreenshotView->SetExplicitMinSize(BSize(roundf(360 * u), roundf(240 * u)));
	fScreenshotView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(360 * u)));

	fThumbnailGroup = new BGroupView("thumbnails", B_VERTICAL, roundf(8 * u));
	for (int32 i = 0; i < kThumbnailCount; i++) {
		PictureView* thumbnail = new PictureView("thumbnail");
		thumbnail->SetExplicitSize(BSize(roundf(120 * u), roundf(76 * u)));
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
	fDescriptionView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fDescriptionView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fDescriptionView->SetExplicitMinSize(BSize(roundf(240 * u), B_SIZE_UNSET));

	fInfoGrid = new BGridView("information", roundf(12 * u), roundf(4 * u));

	BStringView* infoTitle = new BStringView("info title", B_TRANSLATE("Information"));
	infoTitle->SetFont(be_bold_font);

	BCard* infoCard = new BCard("info card", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(infoCard, B_VERTICAL, roundf(8 * u))
		.SetInsets(roundf(12 * u))
		.Add(infoTitle)
		.Add(fInfoGrid)
		.AddGlue();
	infoCard->SetExplicitMinSize(BSize(roundf(240 * u), B_SIZE_UNSET));
	infoCard->SetExplicitMaxSize(BSize(roundf(300 * u), B_SIZE_UNLIMITED));

	BStringView* moreTitle = new BStringView("more title", B_TRANSLATE("More like this"));
	moreTitle->SetFont(be_bold_font);
	fMoreLikeThis = new BGroupView("more like this", B_HORIZONTAL, roundf(12 * u));

	BGroupView* about = new BGroupView("about", B_VERTICAL, roundf(16 * u));
	BLayoutBuilder::Group<>(about)
		.AddGroup(B_HORIZONTAL, roundf(12 * u))
			.Add(fScreenshotView, 1.0f)
			.Add(fThumbnailGroup, 0.0f)
		.End()
		.AddGroup(B_HORIZONTAL, roundf(18 * u))
			.Add(fDescriptionView, 1.0f)
			.Add(infoCard, 0.0f)
		.End()
		.Add(moreTitle)
		.Add(fMoreLikeThis);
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
		.End()
		.Add(fNoReviewsView)
		.Add(fReviewsGroup);
	return reviews;
}


BView*
AppPage::_BuildVersions()
{
	float u = unit();
	fVersionsList = new AppListView("versions", fModel);
	fVersionsList->SetOpensApp(false);
	BScrollView* scroll = new BScrollView("versions scroll", fVersionsList, 0, false, true,
		B_FANCY_BORDER);
	scroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(320 * u)));
	return scroll;
}


const BString&
AppPage::PackageName() const
{
	return fPackageName;
}


void
AppPage::SetApp(const BString& packageName)
{
	bool other = packageName != fPackageName;
	fPackageName = packageName;
	if (other) {
		fTabs->SetValue(kTabAbout);
		BMessage tab(kMsgTab);
		MessageReceived(&tab);
		fScreenshotIndex = 0;
	}
	Refresh();
	ScrollTo(0, 0);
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
	_FillReviews(*app);
	_FillVersions(*app);
	UpdateInstallState();
}


void
AppPage::_FillHeading(const StoreApp& app)
{
	float u = unit();

	BBitmap* icon = StoreCatalog::Icon(*fModel, app.name, roundf(112 * u));
	fIconView->SetPicture(icon);
	delete icon;

	fTitleView->SetText(app.title.String());
	fSummaryView->SetText(app.summary.String());

	float side = roundf(16 * u);
	int32 fact = 0;

	// the rating (HaikuDepot's star), when there is one
	PackageUserRatingInfoRef ratingInfo = app.package->UserRatingInfo();
	UserRatingSummaryRef summary;
	if (ratingInfo.IsSet())
		summary = ratingInfo->Summary();
	if (summary.IsSet() && summary->RatingCount() > 0) {
		BString text;
		text.SetToFormat("%.1f", summary->AverageRating());
		fFacts[fact]->Set(copy_bitmap(SharedIcons::IconStarBlue16Scaled()), text.String());
		fFacts[fact]->SetMessage(NULL);
		set_view_shown(fFacts[fact++], true);
	}

	// the version (the package type)
	BString version = StoreCatalog::VersionText(app.package);
	if (!version.IsEmpty()) {
		fFacts[fact]->Set(r5_mime_icon_bitmap("application/x-vnd.haiku-package", side),
			version.String());
		fFacts[fact]->SetMessage(NULL);
		set_view_shown(fFacts[fact++], true);
	}

	// the size, which opens the versions with their source (L16)
	BString size = StoreCatalog::SizeText(PackageUtils::Size(app.package));
	if (!size.IsEmpty()) {
		fFacts[fact]->Set(r5_vector_icon_bitmap(kR5NVMeDriveIcon, sizeof(kR5NVMeDriveIcon),
			side), size.String());
		fFacts[fact]->SetMessage(new BMessage(MSG_STORE_OTHER_VERSIONS));
		set_view_shown(fFacts[fact++], true);
	}

	// the category (the folder type)
	BString category = category_name(app.package);
	if (!category.IsEmpty()) {
		fFacts[fact]->Set(r5_mime_icon_bitmap("application/x-vnd.Be-directory", side),
			category.String());
		BMessage* message = new BMessage(MSG_STORE_SHOW_CATEGORY);
		message->AddString(STORE_KEY_CODE, category_code(app.package));
		fFacts[fact]->SetMessage(message);
		set_view_shown(fFacts[fact++], true);
	}

	for (; fact < static_cast<int32>(fFacts.size()); fact++) {
		set_view_shown(fFacts[fact], false);
	}

	// the labels sit only here on the app page (L23)
	empty_group(fLabelsGroup);
	if (app.madeForR5) {
		fLabelsGroup->AddChild(new LabelPill(B_TRANSLATE("Made for R5"), kR5LabelFill,
			kR5LabelText));
	}
	fLabelsGroup->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
}


void
AppPage::SetActionStatus(const BString& packageName, const BString& status)
{
	if (fActionPackage == packageName && fActionStatus == status)
		return;
	fActionPackage = status.IsEmpty() ? BString() : packageName;
	fActionStatus = status;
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
	bool busy = state == PENDING || state == DOWNLOADING;

	if (busy) {
		fInstallButton->SetProgress(state == DOWNLOADING
			? PackageUtils::DownloadProgress(package) : 0.0f);
	} else
		fInstallButton->SetProgress(-1);

	if (app->installed && app->update.IsSet()) {
		label = B_TRANSLATE("Update");
		message = new BMessage(MSG_STORE_UPDATE);
	} else if (app->installed || state == ACTIVATED || state == INSTALLED) {
		label = B_TRANSLATE("Open");
		message = new BMessage(MSG_STORE_OPEN);
	} else {
		label = B_TRANSLATE("Install");
		message = new BMessage(MSG_STORE_INSTALL);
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

	if (!fActionStatus.IsEmpty() && fActionPackage == fPackageName)
		note = fActionStatus;
	fInstallNote->SetText(note.String());
	bool manyVersions = StoreCatalog::Versions(*fModel, fPackageName).size() > 1;
	set_view_shown(fOtherVersions, manyVersions);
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
	if (!fPackage.IsSet() || !fPackage->ScreenshotInfo().IsSet())
		return wanted;
	int32 count = std::min(fPackage->ScreenshotInfo()->Count(), kThumbnailCount);
	for (int32 i = 0; i < count; i++) {
		// every one not decoded yet; one on disk comes through the same path
		ScreenshotCoordinate coordinate = _Coordinate(i);
		if (coordinate.IsValid() && fCatalog->Picture(coordinate) == NULL)
			wanted.push_back(coordinate);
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
}


void
AppPage::ScreenshotCached(const ScreenshotCoordinate& coordinate)
{
	if (!fPackage.IsSet())
		return;
	for (int32 i = 0; i < static_cast<int32>(fThumbnails.size()); i++) {
		if (_Coordinate(i) == coordinate) {
			_LoadScreenshot(i, fThumbnails[i]);
			if (i == fScreenshotIndex)
				_LoadScreenshot(i, fScreenshotView);
		}
	}
}


void
AppPage::_FillAbout(const StoreApp& app)
{
	float u = unit();

	// screenshots: the program's own content (L10); more in a column
	int32 count = 0;
	if (app.package->ScreenshotInfo().IsSet())
		count = app.package->ScreenshotInfo()->Count();
	fScreenshotView->SetEmptyText(count == 0 ? B_TRANSLATE("No screenshots")
		: B_TRANSLATE("Loading screenshot…"));
	if (fScreenshotIndex >= count)
		fScreenshotIndex = 0;
	_ShowScreenshot(fScreenshotIndex);
	for (int32 i = 0; i < static_cast<int32>(fThumbnails.size()); i++) {
		bool show = count > 1 && i < count;
		if (show)
			_LoadScreenshot(i, fThumbnails[i]);
		set_view_shown(fThumbnails[i], show);
	}

	BString description;
	PackageLocalizedTextRef text = app.package->LocalizedText();
	if (text.IsSet())
		description = text->Description();
	if (description.IsEmpty())
		description = app.summary;
	fDescriptionView->SetText(description.String());

	// Information: version, source, size, developer, website
	empty_group(fInfoGrid);
	struct {
		const char*	label;
		BString		value;
	} rows[] = {
		{ B_TRANSLATE("Version"), StoreCatalog::VersionText(app.package) },
		{ B_TRANSLATE("Source"), app.depot },
		{ B_TRANSLATE("Size"), StoreCatalog::SizeText(PackageUtils::Size(app.package)) },
		{ B_TRANSLATE("Developer"), PackageUtils::PublisherName(app.package) },
		{ B_TRANSLATE("Website"), BString() }
	};
	PackageCoreInfoRef core = app.package->CoreInfo();
	if (core.IsSet() && core->Publisher().IsSet())
		rows[4].value = core->Publisher()->Website();

	int32 row = 0;
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		if (rows[i].value.IsEmpty())
			continue;
		BStringView* label = new BStringView(NULL, rows[i].label);
		label->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			ui_color(B_PANEL_TEXT_COLOR), 150));
		BStringView* value = new BStringView(NULL, rows[i].value.String());
		value->SetTruncation(B_TRUNCATE_MIDDLE);
		value->SetExplicitMinSize(BSize(roundf(100 * u), B_SIZE_UNSET));
		fInfoGrid->GridLayout()->AddView(label, 0, row);
		fInfoGrid->GridLayout()->AddView(value, 1, row);
		row++;
	}

	// More like this: apps of the same category, R5's own first (P4)
	empty_group(fMoreLikeThis);
	BString code = category_code(app.package);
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
		if (similar[i]->madeForR5) {
			card->SetFaintTags(true);
			card->SetTagColor(make_color(201, 162, 39));
			card->AddTag(B_TRANSLATE("Made for R5"));
		}
		fMoreLikeThis->AddChild(card);
	}
	if (similar.empty())
		fMoreLikeThis->AddChild(new BStringView(NULL, B_TRANSLATE("Nothing like it yet.")));
	fMoreLikeThis->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
}


void
AppPage::_FillReviews(const StoreApp& app)
{
	float u = unit();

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

	empty_group(fReviewsGroup);

	int32 count = info.IsSet() ? info->CountUserRatings() : 0;
	for (int32 i = 0; i < count; i++) {
		UserRatingRef rating = info->UserRatingAtIndex(i);
		if (!rating.IsSet())
			continue;

		BStringView* nickname = new BStringView(NULL, rating->User().NickName());
		nickname->SetFont(be_bold_font);

		BString context(B_TRANSLATE("%date% (version %version%)"));
		context.ReplaceAll("%date%",
			LocaleUtils::TimestampToDateString(rating->CreateTimestamp()));
		context.ReplaceAll("%version%", rating->PackageVersion());
		BStringView* contextView = new BStringView(NULL, context.String());
		contextView->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			ui_color(B_PANEL_TEXT_COLOR), 150));

		BGroupView* review = new BGroupView(B_VERTICAL, roundf(4 * u));
		BGroupView* line = new BGroupView(B_HORIZONTAL, roundf(10 * u));
		line->AddChild(nickname);
		if (rating->Rating() >= 0) {
			RatingView* stars = new RatingView("stars");
			stars->SetRating(rating->Rating());
			line->AddChild(stars);
		}
		line->AddChild(contextView);
		line->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
		review->AddChild(line);

		if (!rating->Comment().IsEmpty()) {
			BTextView* comment = new BTextView("comment");
			comment->MakeEditable(false);
			comment->SetWordWrap(true);
			comment->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
			comment->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
			comment->SetText(rating->Comment().String());
			review->AddChild(comment);
		}
		fReviewsGroup->AddChild(review);
	}

	bool none = count == 0;
	set_view_shown(fNoReviewsView, none);
}


void
AppPage::_FillVersions(const StoreApp& app)
{
	// One row per source (L17): Version, Source, Date, Size and Install;
	// the store's pick first and marked, What's new when it opens.
	fVersionsList->MakeEmptyAndDelete();

	std::vector<PackageInfoRef> versions = StoreCatalog::Versions(*fModel, app.name);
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

		AppRowItem* item = new AppRowItem(app.name.String(), version.String(),
			depot.String());
		item->SetDepot(depot.String());

		PackageVersionRef packageVersion = PackageUtils::Version(package);
		if (i == 0)
			item->SetLineNote(B_TRANSLATE("The store's pick"));
		else if (!isR5 && r5Version.IsSet() && packageVersion.IsSet()
			&& *packageVersion > *r5Version) {
			// P2: shown only here
			item->SetLineNote(B_TRANSLATE("Newer, not tested on R5"));
		}

		uint64 timestamp = packageVersion.IsSet() ? packageVersion->CreateTimestamp() : 0;
		item->AddColumn(timestamp > 0
			? LocaleUtils::TimestampToDateString(timestamp).String() : "", 90);
		item->AddColumn(StoreCatalog::SizeText(PackageUtils::Size(package)).String(), 70);

		bool installedThis = app.installed && packageVersion.IsSet()
			&& packageVersion->Compare(app.installedVersion) == 0;
		DepotInfoRef depotInfo = fModel->DepotForName(depot);
		bool canInstall = depotInfo.IsSet() && !depotInfo->IsListedWithoutRepository();
		if (installedThis)
			item->AddColumn(B_TRANSLATE("Installed"), 70);
		else if (canInstall)
			item->AddAction(B_TRANSLATE("Install"), MSG_STORE_INSTALL, i == 0);

		if (i == 0) {
			PackageLocalizedTextRef text = package->LocalizedText();
			if (text.IsSet() && text->HasChangelog())
				item->SetDetail(text->Changelog().String());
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
	fTabs->SetValue(kTabVersions);
	BMessage tab(kMsgTab);
	MessageReceived(&tab);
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
			BView* tabs[] = {
				FindView("about"),
				FindView("reviews"),
				FindView("versions scroll")
			};
			for (int32 i = 0; i < 3; i++) {
				if (tabs[i] == NULL)
					continue;
				set_view_shown(tabs[i], i == fTabs->Value());
			}
			break;
		}

		case MSG_STORE_OTHER_VERSIONS:
			ShowVersions();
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
