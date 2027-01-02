/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StorePages.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <GridLayout.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>
#include <StringFormat.h>
#include <StringView.h>
#include <Window.h>

#include <AccentButton.h>
#include <ActionCard.h>
#include <Card.h>
#include <PageHeader.h>
#include <R5Icons.h>
#include <SegmentedControl.h>
#include <SummaryListView.h>

#include <algorithm>

#include "AppListView.h"
#include "BitmapHolder.h"
#include "BitmapView.h"
#include "Model.h"
#include "PackageCategory.h"
#include "PackageLocalInfo.h"
#include "PackageLocalizedText.h"
#include "PackageScreenshotInfo.h"
#include "PackageScreenshotRepository.h"
#include "PackageUserRatingInfo.h"
#include "PackageUtils.h"
#include "StoreCatalog.h"
#include "StoreMessages.h"
#include "StoreViews.h"
#include "UserRatingSummary.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StorePages"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BActionCard;
using BAppearanceKit::BCard;
using BAppearanceKit::BPageHeader;
using BAppearanceKit::BSegmentedControl;
using BAppearanceKit::BSummaryTitleView;


static const int32 kBannerCount = 4;
static const int32 kResultLimit = 500;
static const int32 kCategoryColumns = 3;
	// the mockup's .cats: repeat(3, 1fr)
static const rgb_color kTagGray = { 120, 135, 160, 255 };
	// the mockup's .tag: rgba(120, 135, 160, .12) behind gray text

enum {
	kMsgFilter		= 'SPfl',
	kMsgWhich		= 'SPwh',
	kMsgSort		= 'SPso',
	kMsgShelf		= 'SPsh',
	kMsgCategorySort	= 'SPcs'
};


/*!	The shelves of Discover and the category boxes of Search: a few of the
	server's twelve categories under one plain word.
*/
struct Shelf {
	const char*	label;
	const char*	codes[4];
};

static const Shelf kShelves[] = {
	{ B_TRANSLATE_MARK("For you"), { NULL } },
	{ B_TRANSLATE_MARK("Games"), { "games", NULL } },
	{ B_TRANSLATE_MARK("Create"), { "graphics", "audio", "video", NULL } },
	{ B_TRANSLATE_MARK("Work"), { "productivity", "business", "education", NULL } },
	{ B_TRANSLATE_MARK("Internet"), { "internetandnetwork", NULL } },
	{ B_TRANSLATE_MARK("Develop"), { "development", "scienceandmathematics", NULL } }
};
static const int32 kShelfCount = sizeof(kShelves) / sizeof(kShelves[0]);


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static bool
in_shelf(const StoreApp& app, int32 shelf)
{
	for (int32 i = 0; i < 4 && kShelves[shelf].codes[i] != NULL; i++) {
		if (StoreCatalog::InCategory(app, kShelves[shelf].codes[i]))
			return true;
	}
	return false;
}


/*!	Whether the server lists a screenshot of \a app (bulk data, known
	before any picture is fetched), and did not fail to give it.
*/
static bool
has_screenshot(const StoreCatalog* catalog, const StoreApp& app)
{
	return app.package->ScreenshotInfo().IsSet()
		&& app.package->ScreenshotInfo()->Count() > 0
		&& !catalog->PictureMissing(StoreCatalog::Screenshot(app.package, 0));
}


static BActionCard*
app_card(Model* model, StoreCatalog* catalog, const StoreApp& app, bool withPicture)
{
	float u = unit();
	BMessage* message = new BMessage(MSG_STORE_SHOW_APP);
	message->AddString(STORE_KEY_NAME, app.name);
	BActionCard* card = new BActionCard(app.name.String(), message);
	card->SetExplicitMinSize(BSize(store_card_min_width(), B_SIZE_UNSET));
	card->SetTitle(app.title.String());
	card->SetSummary(app.summary.String());
	BBitmap* icon = StoreCatalog::Icon(*model, app.name, roundf(32 * u));
	card->SetIcon(icon);
	delete icon;
	if (withPicture) {
		// the picture's place is kept while it loads, so a row of cards is
		// one height; decoded off the window's thread
		// (StoreWindow::ScreenshotCached())
		card->SetPictureArea(true);
		catalog->SetCardPicture(card, app.package);
	}
	// "Made for R5" faint on cards: gray text with a small gold dot (L23)
	if (app.madeForR5) {
		card->SetFaintTags(true);
		card->SetTagColor(kStoreR5Gold);
		card->AddTag(B_TRANSLATE("Made for R5"));
		// a click on the label opens the app as the rest of the card does:
		// BActionCard sends nothing for a tag without a tag message
		card->SetTagMessage(new BMessage(*message));
	}
	return card;
}


static AppRowItem*
app_row(const StoreApp& app)
{
	AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(),
		app.summary.String());
	item->SetMadeForR5(app.madeForR5);
	return item;
}


/*!	Keeps room in \a list for a row's one button: \a install (the accent)
	for an app that is not here, Open for one that is.
*/
static void
reserve_install_or_open(AppListView* list, const char* install)
{
	AppRowItem installRow("", "", "");
	installRow.AddAction(install, MSG_STORE_INSTALL, true);
	list->ReserveActions(installRow);
	AppRowItem openRow("", "", "");
	openRow.AddAction(B_TRANSLATE("Open"), MSG_STORE_OPEN);
	list->ReserveActions(openRow);
}


/*!	The card at the top of Categories, Installed and Updates (the mockup's
	.ph): libr5ui's BPageHeader with its eyebrow, title and subtitle; the
	page's own controls (\a right) at its right end.
*/
static BPageHeader*
page_header(const char* eyebrow, const char* title, BView* right = NULL)
{
	float u = unit();
	BPageHeader* header = new BPageHeader("page header");
	if (eyebrow != NULL) {
		// the mockup's kicker is in capitals
		header->SetEyebrow(store_capitals(eyebrow).String());
	}
	header->SetTitle(title);
	if (right != NULL) {
		// The controls sit inside the card on its own face: a group view
		// is see-through, so BCard gives its controls the card's colours;
		// the 1 pixel insets keep the card's line whole.
		if (dynamic_cast<BGroupView*>(right) != NULL) {
			right->SetFlags(right->Flags() | B_TRANSPARENT_BACKGROUND);
			right->SetViewColor(B_TRANSPARENT_COLOR);
		}
		right->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_VERTICAL_CENTER));
		BLayoutBuilder::Group<>(header, B_HORIZONTAL, 0)
			.SetInsets(1, 1, roundf(18 * u), 1)
			.AddGlue(1.0f)
			.Add(right, 0.0f)
			.End();
	}
	return header;
}


/*!	A table on a card (the mockup's .vtab, padding 6 16 12): the plain
	column titles over the list, at the same widths (pixels at 12 points),
	the buttons' part at the right, at least \a actionsWidth and as wide as
	the buttons \a list has reserved. The list scrolls inside the card.
*/
static BCard*
table_card(AppListView* list, const char* const* titles, const float* widths,
	int32 count, float actionsWidth, bool withHead = true)
{
	float u = unit();
	list->SetTable(actionsWidth);
	BScrollView* scroll = new BScrollView(NULL, list, 0, false, true, B_NO_BORDER);
	BCard* card = new BCard(NULL, BAppearanceKit::B_CARD_DOCUMENT);
	// the rows draw their own 8 at the left, so the card adds 8 to make 16
	BLayoutBuilder::Group<>(card, B_VERTICAL, 0)
		.SetInsets(roundf(8 * u) + 1, roundf(6 * u), 1, roundf(12 * u))
		.End();
	if (withHead) {
		BSummaryTitleView* head = new BSummaryTitleView(NULL);
		head->SetPlain(true);
		for (int32 i = 0; i < count; i++)
			head->AddTitle(titles[i], widths[i] > 0 ? roundf(widths[i] * u) : 0);
		// the buttons' part, and the list's scroll bar under the titles
		head->AddTitle("", list->ActionsWidth() + B_V_SCROLL_BAR_WIDTH);
		static_cast<BGroupLayout*>(card->GetLayout())->AddView(head);
	}
	static_cast<BGroupLayout*>(card->GetLayout())->AddView(scroll, 1.0f);
	return card;
}


/*!	BCard gives its face to the controls on it; a BMenuField is no BControl,
	so \a field takes \a card's colours here, the same colour the card has
	(a UI colour on the light theme), so the card keeps it in step on a
	change of theme. Called from the page's AllAttached().
*/
static void
menu_field_on_card(BMenuField* field, BView* card)
{
	float tint = B_NO_TINT;
	color_which which = card->ViewUIColor(&tint);
	if (which != B_NO_COLOR) {
		field->SetViewUIColor(which, tint);
		field->SetLowUIColor(which, tint);
	} else {
		field->SetViewColor(card->ViewColor());
		field->SetLowColor(card->ViewColor());
	}
	field->Invalidate();
}


/*!	The store's order for search and categories: the score first, R5's apps
	counting more but among the others (P4), then the name.
*/
struct ScoredApp {
	const StoreApp*	app;
	int32			score;
	float			rating;
	uint64			time;
};


static bool
scored_before(const ScoredApp& a, const ScoredApp& b)
{
	if (a.score != b.score)
		return a.score > b.score;
	return a.app->title.ICompare(b.app->title) < 0;
}


static bool
rated_before(const ScoredApp& a, const ScoredApp& b)
{
	if (a.rating != b.rating)
		return a.rating > b.rating;
	return scored_before(a, b);
}


static bool
newer_before(const ScoredApp& a, const ScoredApp& b)
{
	if (a.time != b.time)
		return a.time > b.time;
	return scored_before(a, b);
}


static float
average_rating(const PackageInfoRef& package)
{
	if (!package.IsSet())
		return -1;
	PackageUserRatingInfoRef info = package->UserRatingInfo();
	if (!info.IsSet())
		return -1;
	UserRatingSummaryRef summary = info->Summary();
	if (!summary.IsSet() || summary->RatingCount() == 0)
		return -1;
	return summary->AverageRating();
}


static uint64
version_time(const PackageInfoRef& package)
{
	if (!package.IsSet())
		return 0;
	PackageVersionRef version = PackageUtils::Version(package);
	return version.IsSet() ? version->CreateTimestamp() : 0;
}


// #pragma mark - DiscoverPage


DiscoverPage::DiscoverPage(Model* model, StoreCatalog* catalog)
	:
	ScrollableGroupView(),
	fModel(model),
	fCatalog(catalog),
	fColumns(4)
{
	float u = unit();
	// main: padding 12; the banner, 12, the shelves, then the rails
	fContent = new BGroupView("discover", B_VERTICAL, 0);
	fContent->GroupLayout()->SetInsets(roundf(12 * u));
	fBanner = new StoreBanner("banner");

	fShelves = new BSegmentedControl("shelves", new BMessage(kMsgShelf));
	for (int32 i = 0; i < kShelfCount; i++)
		fShelves->AddSegment(B_TRANSLATE_NOCOLLECT(kShelves[i].label));
	fShelves->SetValue(0);

	fRails = new BGroupView("rails", B_VERTICAL, 0);

	BLayoutBuilder::Group<>(fContent)
		.AddStrut(roundf(12 * u))
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fShelves)
			.AddGlue()
		.End()
		.Add(fRails)
		.AddGlue();
	GroupLayout()->AddView(0, fContent);
}


DiscoverPage::~DiscoverPage()
{
	// The banner is out of the page while it has no apps.
	if (fBanner->Parent() == NULL)
		delete fBanner;
}


void
DiscoverPage::AttachedToWindow()
{
	ScrollableGroupView::AttachedToWindow();
	fShelves->SetTarget(this);
}


void
DiscoverPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgShelf:
		{
			_FillRails();
			// the window asks for the new rails' screenshots
			BMessage wanted(MSG_STORE_WANT_SCREENSHOTS);
			if (Window() != NULL)
				Window()->PostMessage(&wanted);
			break;
		}
		default:
			ScrollableGroupView::MessageReceived(message);
			break;
	}
}


/*!	A heading (h2: 16 above, 8 under) with "See all", and one row of
	cards, 10 apart (the mockup's .rail).
*/
BView*
DiscoverPage::_Rail(const char* title, const std::vector<const StoreApp*>& apps,
	BMessage* seeAll)
{
	float u = unit();
	BGroupView* section = new BGroupView(B_VERTICAL, 0);
	section->GroupLayout()->AddItem(BSpaceLayoutItem::CreateVerticalStrut(roundf(16 * u)));
	section->AddChild(store_section_title(title, seeAll, Window()));
	section->GroupLayout()->AddItem(BSpaceLayoutItem::CreateVerticalStrut(roundf(8 * u)));

	// apps with a screenshot first; one without has no picture's place,
	// so no empty box is shown (the grid keeps the row one height)
	std::vector<const StoreApp*> sorted(apps);
	std::stable_partition(sorted.begin(), sorted.end(),
		[this](const StoreApp* app) { return has_screenshot(fCatalog, *app); });
	BGridView* grid = new BGridView(roundf(10 * u), roundf(10 * u));
	for (size_t i = 0; i < sorted.size() && static_cast<int32>(i) < fColumns; i++) {
		BActionCard* card = app_card(fModel, fCatalog, *sorted[i],
			has_screenshot(fCatalog, *sorted[i]));
		grid->GridLayout()->AddView(card, static_cast<int32>(i), 0);
		fCards[sorted[i]->name].push_back(card);
		fShown.push_back(sorted[i]->name);
	}
	for (int32 column = 0; column < fColumns; column++)
		grid->GridLayout()->SetColumnWeight(column, 1.0f);
	section->AddChild(grid);
	return section;
}


void
DiscoverPage::Rebuild()
{
	if (fBanner->Parent() != NULL)
		fBanner->RemoveSelf();
	fCards.clear();
	fShown.clear();

	const std::vector<StoreApp>& apps = fCatalog->Apps();
	std::vector<const StoreApp*> featured;
	std::vector<const StoreApp*> popular;
	for (size_t i = 0; i < apps.size(); i++) {
		if (!apps[i].desktop)
			continue;
		if (apps[i].madeForR5)
			featured.push_back(&apps[i]);
		else if (PackageUtils::IsProminent(apps[i].package))
			popular.push_back(&apps[i]);
	}

	// The banner: R5's own apps first, then popular ones (L3, S2). The
	// first is the app of the week; the others say their kind.
	fBanner->MakeEmpty();
	featured.insert(featured.end(), popular.begin(), popular.end());
	// only apps with a screenshot: it gives the banner its picture and its
	// background
	featured.erase(std::remove_if(featured.begin(), featured.end(),
		[this](const StoreApp* app) { return !has_screenshot(fCatalog, *app); }),
		featured.end());
	// The second page is the newest of the others, as "New" (the mockup's
	// slides: App of the week, New, then the shelf of each)
	if (featured.size() > 2) {
		std::vector<const StoreApp*>::iterator newest = std::max_element(
			featured.begin() + 1, featured.end(),
			[](const StoreApp* a, const StoreApp* b) {
				return version_time(a->package) < version_time(b->package);
			});
		std::rotate(featured.begin() + 1, newest, newest + 1);
	}
	for (int32 i = 0; i < static_cast<int32>(featured.size()) && i < kBannerCount; i++) {
		const StoreApp* app = featured[i];
		BString kicker(B_TRANSLATE("App of the week"));
		if (i == 1 && featured.size() > 2)
			kicker = B_TRANSLATE("New");
		else if (i > 0) {
			kicker = app->madeForR5 ? B_TRANSLATE("Made for R5") : B_TRANSLATE("Popular");
			for (int32 shelf = 1; shelf < kShelfCount; shelf++) {
				if (in_shelf(*app, shelf)) {
					kicker = B_TRANSLATE_NOCOLLECT(kShelves[shelf].label);
					break;
				}
			}
		}
		fBanner->AddApp(app->name.String(), kicker.String(), app->title.String(),
			app->summary.String(), app->madeForR5, app->installed, app->canOpen, app->canInstall);
		const BBitmap* picture
			= fCatalog->Picture(StoreCatalog::Screenshot(app->package, 0));
		if (picture != NULL)
			_SetBannerPicture(*app, picture);
	}
	if (fBanner->CountApps() > 0)
		fContent->GroupLayout()->AddView(0, fBanner);

	_FillRails();
}


void
DiscoverPage::_FillRails()
{
	store_empty_group(fRails);
	// the banner's apps stay asked for; the rails' cards are new
	fCards.clear();
	fShown.clear();
	for (int32 i = 0; i < fBanner->CountApps(); i++)
		fShown.push_back(fBanner->PackageNameAt(i));

	const std::vector<StoreApp>& apps = fCatalog->Apps();
	int32 shelf = std::max(static_cast<int32>(0),
		std::min(kShelfCount - 1, fShelves->Value()));

	if (shelf == 0) {
		// For you: R5's own apps, the games, then the popular ones
		std::vector<const StoreApp*> r5Apps;
		std::vector<const StoreApp*> games;
		std::vector<const StoreApp*> popular;
		for (size_t i = 0; i < apps.size(); i++) {
			if (!apps[i].desktop)
				continue;
			if (apps[i].madeForR5)
				r5Apps.push_back(&apps[i]);
			if (in_shelf(apps[i], 1))
				games.push_back(&apps[i]);
			if (!apps[i].madeForR5 && PackageUtils::IsProminent(apps[i].package))
				popular.push_back(&apps[i]);
		}
		std::stable_sort(games.begin(), games.end(),
			[](const StoreApp* a, const StoreApp* b) {
				return a->madeForR5 && !b->madeForR5;
			});
		if (!r5Apps.empty()) {
			BMessage* seeAll = new BMessage(MSG_STORE_SEE_ALL);
			seeAll->AddBool("r5", true);
			fRails->AddChild(_Rail(B_TRANSLATE("Enhanced for R5 Operating System"), r5Apps,
				seeAll));
		}
		if (!games.empty()) {
			BMessage* seeAll = new BMessage(MSG_STORE_SEE_ALL);
			seeAll->AddString(STORE_KEY_CODE, "games");
			fRails->AddChild(_Rail(B_TRANSLATE("Games"), games, seeAll));
		}
		if (!popular.empty())
			fRails->AddChild(_Rail(B_TRANSLATE("Popular apps"), popular, NULL));
	} else {
		// one rail per category of the shelf, R5's apps first
		std::vector<CategoryRef> categories = fModel->Categories();
		for (int32 c = 0; c < 4 && kShelves[shelf].codes[c] != NULL; c++) {
			BString code(kShelves[shelf].codes[c]);
			BString name(code);
			for (size_t i = 0; i < categories.size(); i++) {
				if (categories[i]->Code() == code)
					name = categories[i]->Name();
			}
			std::vector<const StoreApp*> rail;
			for (size_t i = 0; i < apps.size(); i++) {
				if (apps[i].desktop && StoreCatalog::InCategory(apps[i], code))
					rail.push_back(&apps[i]);
			}
			if (rail.empty())
				continue;
			std::stable_sort(rail.begin(), rail.end(),
				[](const StoreApp* a, const StoreApp* b) {
					if (a->madeForR5 != b->madeForR5)
						return a->madeForR5;
					return PackageUtils::IsProminent(a->package)
						&& !PackageUtils::IsProminent(b->package);
				});
			BMessage* seeAll = new BMessage(MSG_STORE_SEE_ALL);
			seeAll->AddString(STORE_KEY_CODE, code);
			fRails->AddChild(_Rail(name.String(), rail, seeAll));
		}
	}
	if (fRails->CountChildren() == 0) {
		BStringView* empty = new BStringView(NULL, apps.empty()
			? B_TRANSLATE("Loading apps…") : B_TRANSLATE("Nothing here yet."));
		// a string view is at most as wide as its text, and so would be the page
		empty->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		fRails->AddChild(empty);
	}
}


void
DiscoverPage::SetColumns(int32 columns)
{
	fColumns = std::max(static_cast<int32>(1), columns);
}


void
DiscoverPage::ScreenshotCached(const ScreenshotCoordinate& coordinate)
{
	for (size_t i = 0; i < fShown.size(); i++) {
		const StoreApp* app = fCatalog->Find(fShown[i]);
		if (app == NULL || StoreCatalog::Screenshot(app->package, 0) != coordinate)
			continue;
		const BBitmap* picture = fCatalog->Picture(coordinate);
		if (picture == NULL)
			continue;
		_SetBannerPicture(*app, picture);
		std::vector<BActionCard*>& cards = fCards[app->name];
		for (size_t j = 0; j < cards.size(); j++)
			fCatalog->SetCardPicture(cards[j], app->package);
	}
}


void
DiscoverPage::_SetBannerPicture(const StoreApp& app, const BBitmap* picture)
{
	// without a margin: the background of the banner is round the piece
	bool whole = false;
	BRect part = StoreCatalog::PicturePart(app.package, 0, picture, 0, &whole);
	fBanner->SetPicture(app.name.String(), picture, part, whole);
}


void
DiscoverPage::ScreenshotMissing(const ScreenshotCoordinate& coordinate)
{
	for (size_t i = 0; i < fShown.size(); i++) {
		const StoreApp* app = fCatalog->Find(fShown[i]);
		if (app == NULL || StoreCatalog::Screenshot(app->package, 0) != coordinate)
			continue;
		std::vector<BActionCard*>& cards = fCards[app->name];
		for (size_t j = 0; j < cards.size(); j++)
			cards[j]->SetPictureArea(false);
		// the banner shows only apps with a screenshot, as in Rebuild()
		fBanner->RemoveApp(app->name.String());
	}
	if (fBanner->CountApps() == 0 && fBanner->Parent() != NULL)
		fBanner->RemoveSelf();
}


std::vector<ScreenshotCoordinate>
DiscoverPage::WantedScreenshots() const
{
	std::vector<ScreenshotCoordinate> wanted;
	for (size_t i = 0; i < fShown.size(); i++) {
		const StoreApp* app = fCatalog->Find(fShown[i]);
		if (app == NULL)
			continue;
		// every one not decoded yet; one on disk comes through the same path
		ScreenshotCoordinate coordinate = StoreCatalog::Screenshot(app->package, 0);
		if (coordinate.IsValid()
			&& fCatalog->Picture(coordinate) == NULL
			&& std::find(wanted.begin(), wanted.end(), coordinate) == wanted.end()) {
			wanted.push_back(coordinate);
		}
	}
	return wanted;
}


// #pragma mark - CategoriesPage


/*!	A Haiku program's icon and one line for each of the server's twelve
	categories (L13).
*/
static void
category_look(const BString& code, const char*& signature, const char*& line)
{
	static const struct {
		const char*	code;
		const char*	signature;
		const char*	line;
	} kLooks[] = {
		{ "audio", "application/x-vnd.Haiku-SoundRecorder",
			B_TRANSLATE_MARK("Listen, record and make music") },
		{ "business", "application/x-vnd.Haiku-DeskCalc",
			B_TRANSLATE_MARK("Money, invoices and office work") },
		{ "development", "application/x-vnd.Haiku-Debugger",
			B_TRANSLATE_MARK("Write and test programs") },
		{ "education", "application/x-vnd.Haiku-CharacterMap",
			B_TRANSLATE_MARK("Learn something new") },
		{ "fonts", "application/x-vnd.Haiku-FontDemo",
			B_TRANSLATE_MARK("New letters for your documents") },
		{ "games", "application/x-vnd.Haiku-Sudoku",
			B_TRANSLATE_MARK("Play alone or with friends") },
		{ "graphics", "application/x-vnd.haiku-icon_o_matic",
			B_TRANSLATE_MARK("Draw, paint and edit photos") },
		{ "internetandnetwork", "application/x-vnd.Haiku-WebPositive",
			B_TRANSLATE_MARK("Browse, mail and chat") },
		{ "productivity", "application/x-vnd.Haiku-StyledEdit",
			B_TRANSLATE_MARK("Write, plan and take notes") },
		{ "scienceandmathematics", "application/x-vnd.Haiku-Mandelbrot",
			B_TRANSLATE_MARK("Calculate, measure and plot") },
		{ "systemandutilities", "application/x-vnd.Haiku-DriveSetup",
			B_TRANSLATE_MARK("Keep your computer tidy") },
		{ "video", "application/x-vnd.Haiku-MediaPlayer",
			B_TRANSLATE_MARK("Watch and edit video") }
	};

	signature = "application/x-vnd.Be-directory";
	line = "";
	for (size_t i = 0; i < sizeof(kLooks) / sizeof(kLooks[0]); i++) {
		if (code == kLooks[i].code) {
			signature = kLooks[i].signature;
			line = B_TRANSLATE_NOCOLLECT(kLooks[i].line);
			return;
		}
	}
}


/*!	The icon of category_look()'s program; a program that is not on this
	computer gives the folder type, so no category is without an icon. The
	caller deletes it.
*/
static BBitmap*
category_icon(const char* signature, float side)
{
	BBitmap* icon = r5_mime_icon_bitmap(signature, side);
	if (icon == NULL)
		icon = r5_mime_icon_bitmap("application/x-vnd.Be-directory", side);
	return icon;
}


CategoriesPage::CategoriesPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("categories page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fColumns(kCategoryColumns)
{
	float u = unit();
	BPageHeader* header = page_header(B_TRANSLATE("All apps"), B_TRANSLATE("Categories"));
	header->SetSubtitle(B_TRANSLATE("Pick a category, or search for an app below."));

	fGrid = new BGroupView("category grid", B_VERTICAL, 0);

	// only the cards: a card opens the category's page (owner, 21 Dec 2026)
	BLayoutBuilder::Group<>(this, B_VERTICAL, roundf(10 * u))
		.SetInsets(roundf(12 * u))
		.Add(header)
		.Add(fGrid);
}


void
CategoriesPage::Rebuild()
{
	float u = unit();
	store_empty_group(fGrid);

	std::vector<CategoryRef> categories = fModel->Categories();
	const std::vector<StoreApp>& apps = fCatalog->Apps();

	// .cats: three columns, 10 apart; a card at least 112 high
	int32 columns = std::min(fColumns, kCategoryColumns);
	BGridView* grid = new BGridView(roundf(10 * u), roundf(10 * u));
	int32 shown = 0;
	for (size_t i = 0; i < categories.size(); i++) {
		const CategoryRef& category = categories[i];
		const char* signature;
		const char* line;
		category_look(category->Code(), signature, line);

		// the number of apps, and a few of them, R5's own first
		int32 count = 0;
		std::vector<const StoreApp*> examples;
		for (size_t j = 0; j < apps.size(); j++) {
			if (!apps[j].desktop || !StoreCatalog::InCategory(apps[j], category->Code()))
				continue;
			count++;
			examples.push_back(&apps[j]);
		}
		// a category without apps is not shown
		if (count == 0)
			continue;
		std::stable_sort(examples.begin(), examples.end(),
			[](const StoreApp* a, const StoreApp* b) {
				return a->madeForR5 && !b->madeForR5;
			});

		BMessage* message = new BMessage(MSG_STORE_SHOW_CATEGORY);
		message->AddString(STORE_KEY_CODE, category->Code());
		BActionCard* card = new BActionCard(category->Code().String(), message);
		card->SetExplicitMinSize(BSize(store_card_min_width(), roundf(112 * u)));
		card->SetTitle(category->Name().String());
		// the number at the right end of the name's line
		BString number;
		number << count;
		card->SetTitleNote(number.String());
		card->SetSummary(line);
		BBitmap* icon = category_icon(signature, roundf(40 * u));
		card->SetIcon(icon);
		delete icon;
		// R5's own apps with the faint gold dot, the others gray (.tag)
		card->SetTagColor(kTagGray);
		// A chip opens the app it names, the rest of the card the category
		// (lead, 21 Dec 2026): BActionCard adds the chip's index as
		// "be:tag", and the window takes that name (StoreWindow).
		BMessage* tagMessage = new BMessage(MSG_STORE_SHOW_APP);
		for (size_t j = 0; j < examples.size() && j < 4; j++) {
			if (examples[j]->madeForR5)
				card->AddTag(examples[j]->title.String(), kStoreR5Gold);
			else
				card->AddTag(examples[j]->title.String());
			tagMessage->AddString(STORE_KEY_NAME, examples[j]->name);
		}
		card->SetTagMessage(tagMessage);

		grid->GridLayout()->AddView(card, shown % columns, shown / columns);
		shown++;
	}
	for (int32 column = 0; column < columns; column++)
		grid->GridLayout()->SetColumnWeight(column, 1.0f);
	fGrid->AddChild(grid);
}


void
CategoriesPage::SetColumns(int32 columns)
{
	fColumns = std::max(static_cast<int32>(1), columns);
}


// #pragma mark - CategoryPage


// The category page's columns (the mockup's .crow: 1fr 110 80 110,
// pixels at 12 points)
static const float kCategoryRating = 110;
static const float kCategorySize = 110;
	// "+13 packages" under the size
static const float kCategoryActions = 110;


CategoryPage::CategoryPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("category page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fSortBy(0)
{
	float u = unit();

	// .back: "Categories" with the back glyph, back to the cards
	fBack = new BButton("back", B_TRANSLATE("Categories"),
		new BMessage(MSG_STORE_PAGE_CATEGORIES));
	r5_button_set_glyph(fBack, R5_GLYPH_BACK);

	// .chead: the icon 48, the name 22 and the line, the number of apps
	// after a line, the sort at the right
	fIconView = new BitmapView("category icon");
	fIconView->SetScaleBitmap(false);
	fIconView->SetExplicitSize(BSize(roundf(48 * u), roundf(48 * u)));

	fNameView = new BStringView("category name", "");
	BFont nameFont = store_font(22, true);
	fNameView->SetFont(&nameFont);
	fNameView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fNameView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fLineView = new BStringView("category line", "");
	fLineView->SetExplicitMinSize(BSize(roundf(120 * u), B_SIZE_UNSET));
	fLineView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fLineView->SetTruncation(B_TRUNCATE_END);
	fLineView->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);

	// .num: the number in bold 18 over "APPS", at the right
	fCountView = new BStringView("category count", "");
	BFont countFont = store_font(18, true);
	fCountView->SetFont(&countFont);
	fCountView->SetAlignment(B_ALIGN_RIGHT);
	fCountView->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_VERTICAL_CENTER));
	fCaptionView = new BStringView("category caption", "");
	BStringView* captionView = fCaptionView;
	BFont captionFont = store_font(10.5f, false);
	captionView->SetFont(&captionFont);
	captionView->SetAlignment(B_ALIGN_RIGHT);
	captionView->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_VERTICAL_CENTER));
	captionView->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
	// the line at the number's left is as high as the number and caption
	font_height countHeight;
	font_height captionHeight;
	countFont.GetHeight(&countHeight);
	captionFont.GetHeight(&captionHeight);
	BView* countLine = new BSeparatorView(B_VERTICAL, B_PLAIN_BORDER);
	countLine->SetExplicitMaxSize(BSize(B_SIZE_UNSET,
		ceilf(countHeight.ascent + countHeight.descent + countHeight.leading)
			+ ceilf(captionHeight.ascent + captionHeight.descent
				+ captionHeight.leading)));

	// "Sort: Best match" (.sort): a menu field, as on Installed
	fSortMenu = new BPopUpMenu(B_TRANSLATE("Best match"));
	const char* sorts[] = { B_TRANSLATE("Best match"), B_TRANSLATE("Best rated"),
		B_TRANSLATE("Newest") };
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(kMsgCategorySort);
		message->AddInt32("by", i);
		BMenuItem* item = new BMenuItem(sorts[i], message);
		item->SetMarked(i == 0);
		fSortMenu->AddItem(item);
	}
	fSort = new BMenuField("category sort", B_TRANSLATE("Sort:"), fSortMenu);

	fHeader = new BCard("category header", BAppearanceKit::B_CARD_DOCUMENT);
	BLayoutBuilder::Group<>(fHeader, B_HORIZONTAL, 0)
		.SetInsets(roundf(18 * u), roundf(14 * u), roundf(18 * u), roundf(14 * u))
		.Add(fIconView, 0.0f)
		.AddStrut(roundf(16 * u))
		.AddGroup(B_VERTICAL, roundf(2 * u), 1.0f)
			.AddGlue()
			.Add(fNameView)
			.Add(fLineView)
			.AddGlue()
		.End()
		.AddStrut(roundf(16 * u))
		.AddGroup(B_HORIZONTAL, 0, 0.0f)
			.Add(countLine)
			.AddStrut(roundf(16 * u))
			.AddGroup(B_VERTICAL, 0)
				.Add(fCountView)
				.Add(captionView)
			.End()
			.AddStrut(roundf(16 * u))
		.End()
		.AddStrut(roundf(16 * u))
		.Add(fSort, 0.0f);

	// .clist: the table card, as Installed and Updates; the icon 40, the
	// line whole, 10 above and under a row
	fList = new AppListView("category apps", model);
	fList->SetBusySource(catalog);
	fList->SetIconSide(40);
	fList->SetWrapsLines(true);
	fList->SetRowInset(10);
	reserve_install_or_open(fList, B_TRANSLATE("Install"));
	const char* titles[] = { B_TRANSLATE("Name"), B_TRANSLATE("Rating"),
		B_TRANSLATE("Size") };
	const float widths[] = { 0, kCategoryRating, kCategorySize };
	BCard* table = table_card(fList, titles, widths, 3, kCategoryActions);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.SetInsets(roundf(12 * u))
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fBack)
			.AddGlue()
		.End()
		.AddStrut(roundf(10 * u))
		.Add(fHeader)
		.AddStrut(roundf(10 * u))
		.Add(table, 1.0f);
}


void
CategoryPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fSortMenu->SetTargetForItems(this);
}


void
CategoryPage::AllAttached()
{
	BGroupView::AllAttached();
	menu_field_on_card(fSort, fHeader);
}


void
CategoryPage::UpdateColors()
{
	r5_button_set_glyph(fBack, R5_GLYPH_BACK);
}


void
CategoryPage::SetCategory(const BString& code)
{
	if (code != fCode) {
		// another category starts at Best match, at the top
		fSortBy = 0;
		BMenuItem* first = fSortMenu->ItemAt(0);
		if (first != NULL)
			first->SetMarked(true);
	}
	fCode = code;
	_FillList();
	fList->ScrollTo(0, 0);
}


const BString&
CategoryPage::Category() const
{
	return fCode;
}


BString
CategoryPage::CategoryName() const
{
	return fNameView->Text();
}


void
CategoryPage::Rebuild()
{
	// the same list again: the row and the scroll position stay
	AppListPlace place(fList);
	_FillList();
}


void
CategoryPage::_FillList()
{
	float u = unit();
	fList->MakeEmptyAndDelete();

	BString name;
	std::vector<CategoryRef> categories = fModel->Categories();
	for (size_t i = 0; i < categories.size(); i++) {
		if (categories[i]->Code() == fCode)
			name = categories[i]->Name();
	}
	const char* signature;
	const char* line;
	category_look(fCode, signature, line);
	fNameView->SetText(name.String());
	fLineView->SetText(line);
	BBitmap* icon = category_icon(signature, roundf(48 * u));
	if (icon != NULL)
		fIconView->SetBitmap(BitmapHolderRef(new BitmapHolder(icon), true));
	else
		fIconView->UnsetBitmap();

	std::vector<ScoredApp> scored;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		if (!apps[i].desktop || !StoreCatalog::InCategory(apps[i], fCode))
			continue;
		ScoredApp entry;
		entry.app = &apps[i];
		entry.score = (apps[i].madeForR5 ? 25 : 0)
			+ (PackageUtils::IsProminent(apps[i].package) ? 10 : 0);
		entry.rating = average_rating(apps[i].package);
		entry.time = version_time(apps[i].package);
		scored.push_back(entry);
	}
	if (fSortBy == 1)
		std::sort(scored.begin(), scored.end(), rated_before);
	else if (fSortBy == 2)
		std::sort(scored.begin(), scored.end(), newer_before);
	else
		std::sort(scored.begin(), scored.end(), scored_before);

	// "88" over "APPS"
	BString count;
	count << static_cast<int32>(scored.size());
	fCountView->SetText(count.String());
	BString caption;
	static BStringFormat captionFormat(B_TRANSLATE("{0, plural, one{app} other{apps}}"));
	captionFormat.Format(caption, static_cast<int32>(scored.size()));
	fCaptionView->SetText(store_capitals(caption.String()).String());

	static BStringFormat ratingsFormat(B_TRANSLATE(
		"{0, plural, one{# rating} other{# ratings}}"));
	for (size_t i = 0; i < scored.size(); i++) {
		const StoreApp& app = *scored[i].app;
		AppRowItem* item = app_row(app);

		// .crate: the blue star and the average, the number of ratings
		// under it
		int32 ratings = 0;
		PackageUserRatingInfoRef info = app.package->UserRatingInfo();
		if (info.IsSet() && info->Summary().IsSet())
			ratings = info->Summary()->RatingCount();
		if (ratings > 0 && scored[i].rating >= 0) {
			BString value;
			value.SetToFormat("%.1f", scored[i].rating);
			BString note;
			ratingsFormat.Format(note, ratings);
			item->AddColumn(value.String(), kCategoryRating, note.String(),
				AppRowItem::COLUMN_RATING);
		} else
			item->AddColumn(B_TRANSLATE("No ratings"), kCategoryRating);
		item->AddColumn(StoreCatalog::SizeText(PackageUtils::Size(app.package)).String(),
			kCategorySize, NULL, AppRowItem::COLUMN_DOWNLOAD);

		// Open with "Installed" under it, or Install (.act); gray, as on the
		// app page, when the app's source cannot install
		// a package without a program has nothing to open
		if (app.canOpen) {
			item->AddAction(B_TRANSLATE("Open"), MSG_STORE_OPEN);
			item->SetActionNote(B_TRANSLATE("Installed"));
		} else if (app.installed) {
			item->AddAction(B_TRANSLATE("Installed"), MSG_STORE_OPEN);
			item->SetActionsEnabled(false);
		} else {
			item->AddAction(B_TRANSLATE("Install"), MSG_STORE_INSTALL, true);
			item->SetActionsEnabled(app.canInstall);
		}
		fList->AddItem(item);
	}
	fList->SetEmptyText(B_TRANSLATE("No apps in this category yet."));
}


void
CategoryPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgCategorySort:
		{
			int32 by;
			if (message->FindInt32("by", &by) == B_OK)
				fSortBy = by;
			_FillList();
			break;
		}
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - SearchPage


static BStringView*
filter_heading(const char* text)
{
	// .src h4: 10.5, heavy, gray, in capitals
	BStringView* heading = new BStringView(NULL, store_capitals(text).String());
	BFont font = store_font(10.5f, true);
	heading->SetFont(&font);
	heading->SetHighUIColor(B_PANEL_TEXT_COLOR, B_LIGHTEN_1_TINT);
	return heading;
}


SearchPage::SearchPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("search page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog)
{
	float u = unit();

	// The filters (.src): Show, Category and Sort on the panel's colour
	fMadeForR5 = new BCheckBox("r5", B_TRANSLATE("Only Made for R5"), new BMessage(kMsgFilter));
	fInstalled = new BCheckBox("installed", B_TRANSLATE("Installed"),
		new BMessage(kMsgFilter));
	// Every app of the store is free; the box is the mockup's, on, and
	// keeps every app either way (_FillList()).
	fFree = new BCheckBox("free", B_TRANSLATE("Free"), new BMessage(kMsgFilter));
	fFree->SetValue(B_CONTROL_ON);
	fBestMatch = new BRadioButton("best match", B_TRANSLATE("Best match"),
		new BMessage(kMsgFilter));
	fBestRated = new BRadioButton("best rated", B_TRANSLATE("Best rated"),
		new BMessage(kMsgFilter));
	fNewest = new BRadioButton("newest", B_TRANSLATE("Newest"), new BMessage(kMsgFilter));
	fBestMatch->SetValue(B_CONTROL_ON);

	BGroupView* filters = new BGroupView("filters", B_VERTICAL, roundf(3 * u));
	filters->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BGroupLayout* layout = filters->GroupLayout();
	layout->SetInsets(roundf(14 * u), roundf(8 * u), roundf(10 * u), roundf(8 * u));
	layout->AddItem(BSpaceLayoutItem::CreateVerticalStrut(roundf(4 * u)));
	layout->AddView(filter_heading(B_TRANSLATE("Show")));
	layout->AddView(fMadeForR5);
	layout->AddView(fInstalled);
	layout->AddView(fFree);
	layout->AddItem(BSpaceLayoutItem::CreateVerticalStrut(roundf(8 * u)));
	layout->AddView(filter_heading(B_TRANSLATE("Category")));
	for (int32 i = 1; i < kShelfCount; i++) {
		BCheckBox* box = new BCheckBox(NULL, B_TRANSLATE_NOCOLLECT(kShelves[i].label),
			new BMessage(kMsgFilter));
		fGroups.push_back(box);
		layout->AddView(box);
	}
	layout->AddItem(BSpaceLayoutItem::CreateVerticalStrut(roundf(8 * u)));
	layout->AddView(filter_heading(B_TRANSLATE("Sort")));
	layout->AddView(fBestMatch);
	layout->AddView(fBestRated);
	layout->AddView(fNewest);
	layout->AddItem(BSpaceLayoutItem::CreateGlue());
	filters->SetExplicitSize(BSize(roundf(200 * u) - 1, B_SIZE_UNSET));

	// The results: Name and Screenshots over the rows, then what was found
	fList = new AppListView("results", model);
	fList->SetBusySource(catalog);
	fList->SetShowsScreenshots(catalog);
	reserve_install_or_open(fList, B_TRANSLATE("Get"));
	BScrollView* scroll = new BScrollView("results scroll", fList, 0, false, true,
		B_NO_BORDER);
	BSummaryTitleView* head = new BSummaryTitleView("results head");
	head->SetPlain(true);
	head->AddTitle(B_TRANSLATE("Name"));
	head->AddTitle(B_TRANSLATE("Screenshots"), roundf(250 * u));
	head->AddTitle("", fList->ActionsWidth() + B_V_SCROLL_BAR_WIDTH);
	fFound = new BStringView("found", "");
	fFound->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
	fFound->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fFound->SetTruncation(B_TRUNCATE_END);

	BGroupView* results = new BGroupView("results part", B_VERTICAL, 0);
	BLayoutBuilder::Group<>(results)
		.Add(head)
		.Add(scroll, 1.0f)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(roundf(12 * u), roundf(8 * u), roundf(12 * u), roundf(8 * u))
			.Add(fFound)
		.End();

	// .results: one card, the filters at the left with a line beside them
	BCard* card = new BCard("results card", BAppearanceKit::B_CARD_DOCUMENT);
	BView* separator = new BView("separator", B_WILL_DRAW);
	separator->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
	separator->SetExplicitSize(BSize(0, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(card, B_HORIZONTAL, 0)
		.SetInsets(1)
		.Add(filters, 0.0f)
		.Add(separator, 0.0f)
		.Add(results, 1.0f)
		.End();

	BLayoutBuilder::Group<>(this)
		.SetInsets(roundf(12 * u))
		.Add(card, 1.0f);
}


void
SearchPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fMadeForR5->SetTarget(this);
	fInstalled->SetTarget(this);
	fFree->SetTarget(this);
	fBestMatch->SetTarget(this);
	fBestRated->SetTarget(this);
	fNewest->SetTarget(this);
	for (size_t i = 0; i < fGroups.size(); i++)
		fGroups[i]->SetTarget(this);
}


void
SearchPage::Rebuild()
{
	// the same list again: the row and the scroll position stay
	AppListPlace place(fList);
	_FillList();
}


void
SearchPage::SetQuery(const BString& query)
{
	if (query == fQuery)
		return;
	fQuery = query;
	_FillList();
}


BString
SearchPage::ChosenResult() const
{
	int32 index = fList->CurrentSelection();
	if (index < 0)
		index = 0;
	AppRowItem* item = dynamic_cast<AppRowItem*>(fList->ItemAt(index));
	return item != NULL ? BString(item->PackageName()) : BString();
}


void
SearchPage::ShowMadeForR5()
{
	fMadeForR5->SetValue(B_CONTROL_ON);
	fInstalled->SetValue(B_CONTROL_OFF);
	for (size_t i = 0; i < fGroups.size(); i++)
		fGroups[i]->SetValue(B_CONTROL_OFF);
	_FillList();
}


std::vector<ScreenshotCoordinate>
SearchPage::WantedScreenshots()
{
	return fList->WantedScreenshots();
}


void
SearchPage::ScreenshotCached(const ScreenshotCoordinate& coordinate)
{
	fList->ScreenshotCached(coordinate);
}


void
SearchPage::_FillList()
{
	fList->MakeEmptyAndDelete();

	std::vector<int32> shelves;
	for (size_t i = 0; i < fGroups.size(); i++) {
		if (fGroups[i]->Value() == B_CONTROL_ON)
			shelves.push_back(i + 1);
	}

	int32 total = 0;
	std::vector<ScoredApp> scored;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		const StoreApp& app = apps[i];
		if (fMadeForR5->Value() == B_CONTROL_ON && !app.madeForR5)
			continue;
		if (fInstalled->Value() == B_CONTROL_ON && !app.installed)
			continue;
		// Free, like the other filters, only keeps what matches when it is
		// ticked; every package is free (no price in HaikuDepot's data),
		// so it keeps every app either way
		if (!shelves.empty()) {
			bool in = false;
			for (size_t j = 0; j < shelves.size() && !in; j++)
				in = in_shelf(app, shelves[j]);
			if (!in)
				continue;
		}
		// Without a query only apps; a query finds packages too.
		if (fQuery.IsEmpty() && !app.desktop)
			continue;
		if (app.desktop)
			total++;
		int32 score = StoreCatalog::MatchScore(app, fQuery);
		if (score < 0)
			continue;
		ScoredApp entry;
		entry.app = &app;
		entry.score = score;
		entry.rating = average_rating(app.package);
		entry.time = version_time(app.package);
		scored.push_back(entry);
	}
	if (fBestRated->Value() == B_CONTROL_ON)
		std::sort(scored.begin(), scored.end(), rated_before);
	else if (fNewest->Value() == B_CONTROL_ON)
		std::sort(scored.begin(), scored.end(), newer_before);
	else
		std::sort(scored.begin(), scored.end(), scored_before);

	int32 shown = 0;
	for (size_t i = 0; i < scored.size() && i < static_cast<size_t>(kResultLimit); i++) {
		const StoreApp& app = *scored[i].app;
		AppRowItem* item = app_row(app);
		item->SetMatch(fQuery.String());
		// Get installs, Open opens what is here (.acc, .btn)
		if (app.canOpen)
			item->AddAction(B_TRANSLATE("Open"), MSG_STORE_OPEN);
		else if (app.installed) {
			item->AddAction(B_TRANSLATE("Installed"), MSG_STORE_OPEN);
			item->SetActionsEnabled(false);
		} else {
			item->AddAction(B_TRANSLATE("Get"), MSG_STORE_INSTALL, true);
			item->SetActionsEnabled(app.canInstall);
		}
		fList->AddItem(item);
		shown++;
	}

	// .found: under the results, what was found of how many
	BString found;
	if (fQuery.IsEmpty()) {
		static BStringFormat format(B_TRANSLATE("{0, plural, one{# app} other{# apps}}"));
		format.Format(found, shown);
	} else {
		found = B_TRANSLATE("Results for \"%query%\": %shown% of %total%.");
		found.ReplaceAll("%query%", fQuery.String());
		BString number;
		number << shown;
		found.ReplaceAll("%shown%", number.String());
		number = "";
		number << std::max(total, shown);
		found.ReplaceAll("%total%", number.String());
	}
	fFound->SetText(found.String());
	fList->SetEmptyText(B_TRANSLATE("Nothing found. Try other words."));
}


void
SearchPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFilter:
			_FillList();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - InstalledPage


// Installed's columns (pixels at 12 points) and its buttons' part
static const float kInstalledVersion = 110;
static const float kInstalledSize = 90;
static const float kInstalledDate = 120;
static const float kInstalledActions = 260;


/*!	The room for the version in "Update to %version%", in pixels: what the
	Version column has for its text.
*/
static float
update_version_room()
{
	return roundf(kInstalledVersion * unit()) - roundf(16 * unit());
}


static BString
update_label(const BString& version)
{
	BString shown(version);
	be_bold_font->TruncateString(&shown, B_TRUNCATE_END, update_version_room());
	BString label(B_TRANSLATE("Update to %version%"));
	label.ReplaceAll("%version%", shown.String());
	return label;
}


InstalledPage::InstalledPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("installed page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fSortBy(0)
{
	float u = unit();

	fWhich = new BSegmentedControl("which", new BMessage(kMsgWhich));
	fWhich->AddSegment(B_TRANSLATE("Apps"));
	fWhich->AddSegment(B_TRANSLATE("Everything"));
	fWhich->SetValue(0);

	// "Sort: Name" (.isrc): a menu field, as Haiku's
	fSortMenu = new BPopUpMenu(B_TRANSLATE("Name"));
	const char* sorts[] = { B_TRANSLATE("Name"), B_TRANSLATE("Size"), B_TRANSLATE("Date") };
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(kMsgSort);
		message->AddInt32("by", i);
		BMenuItem* item = new BMenuItem(sorts[i], message);
		item->SetMarked(i == 0);
		fSortMenu->AddItem(item);
	}
	fSort = new BMenuField("sort", B_TRANSLATE("Sort:"), fSortMenu);

	BGroupView* right = new BGroupView(B_HORIZONTAL, roundf(10 * u));
	right->AddChild(fWhich);
	right->AddChild(fSort);

	fHeader = page_header(NULL, B_TRANSLATE("Installed"), right);

	fList = new AppListView("installed", model);
	fList->SetBusySource(catalog);
	fList->SetContextMenuEnabled(true);
	AppRowItem row("", "", "");
	row.AddAction(update_label("").String(), MSG_STORE_UPDATE, AppRowItem::ACTION_LINK);
	row.AddAction(B_TRANSLATE("Uninstall"), MSG_STORE_REMOVE);
	fList->ReserveActions(row, update_version_room());
	const char* titles[] = { B_TRANSLATE("Name"), B_TRANSLATE("Version"),
		B_TRANSLATE("Size"), B_TRANSLATE("Installed") };
	const float widths[] = { 0, kInstalledVersion, kInstalledSize, kInstalledDate };
	BCard* table = table_card(fList, titles, widths, 4, kInstalledActions);

	BLayoutBuilder::Group<>(this, B_VERTICAL, roundf(10 * u))
		.SetInsets(roundf(12 * u))
		.Add(fHeader)
		.Add(table, 1.0f);
}


void
InstalledPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fWhich->SetTarget(this);
	fSortMenu->SetTargetForItems(this);
}


static bool
installed_by_name(const StoreApp* a, const StoreApp* b)
{
	return a->title.ICompare(b->title) < 0;
}


static bool
installed_by_size(const StoreApp* a, const StoreApp* b)
{
	if (a->installedSize != b->installedSize)
		return a->installedSize > b->installedSize;
	return installed_by_name(a, b);
}


static bool
installed_by_date(const StoreApp* a, const StoreApp* b)
{
	if (a->installedTime != b->installedTime)
		return a->installedTime > b->installedTime;
	return installed_by_name(a, b);
}


//! "Sort:" on the header card's colours (menu_field_on_card())
void
InstalledPage::AllAttached()
{
	BGroupView::AllAttached();
	menu_field_on_card(fSort, fHeader);
}


void
InstalledPage::Rebuild()
{
	// the same list again: the row and the scroll position stay
	AppListPlace place(fList);
	_FillList();
}


void
InstalledPage::_FillList()
{
	fList->MakeEmptyAndDelete();

	bool everything = fWhich->Value() == 1;
	std::vector<const StoreApp*> shown;
	off_t total = 0;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		if (!apps[i].installed || (!everything && !apps[i].desktop))
			continue;
		shown.push_back(&apps[i]);
		total += apps[i].installedSize;
	}

	switch (fSortBy) {
		case 1:
			std::sort(shown.begin(), shown.end(), installed_by_size);
			break;
		case 2:
			std::sort(shown.begin(), shown.end(), installed_by_date);
			break;
		default:
			std::sort(shown.begin(), shown.end(), installed_by_name);
			break;
	}

	// No labels and no source column (L24).
	for (size_t i = 0; i < shown.size(); i++) {
		const StoreApp& app = *shown[i];
		AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(), "");
		item->AddColumn(StoreCatalog::VersionText(app.installedVersion).String(),
			kInstalledVersion);
		item->AddColumn(StoreCatalog::SizeText(app.installedSize).String(), kInstalledSize);
		item->AddColumn(StoreCatalog::DateText(app.installedTime).String(), kInstalledDate);

		if (app.update.IsSet()) {
			// .iupd: a link in the accent colour before Uninstall
			item->AddAction(update_label(StoreCatalog::VersionText(app.update)).String(),
				MSG_STORE_UPDATE, AppRowItem::ACTION_LINK);
		}
		PackageLocalInfoRef localInfo = app.package->LocalInfo();
		bool system = localInfo.IsSet()
			&& (localInfo->IsSystemPackage() || localInfo->IsSystemDependency());
		if (!system)
			item->AddAction(B_TRANSLATE("Uninstall"), MSG_STORE_REMOVE);
		fList->AddItem(item);
	}

	// "7 apps on this computer · 575 MB"
	BString line;
	static BStringFormat format(B_TRANSLATE(
		"{0, plural, one{# app on this computer} other{# apps on this computer}}"));
	format.Format(line, static_cast<int32>(shown.size()));
	BString size = StoreCatalog::SizeText(total);
	if (!size.IsEmpty())
		line << " · " << size;
	fHeader->SetSubtitle(line.String());
	fList->SetEmptyText(B_TRANSLATE("Nothing installed from the store yet."));
}


void
InstalledPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgWhich:
			_FillList();
			break;
		case kMsgSort:
		{
			int32 by;
			if (message->FindInt32("by", &by) == B_OK)
				fSortBy = by;
			_FillList();
			break;
		}
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - UpdatesPage


// Updates' columns (pixels at 12 points) and its buttons' part
static const float kUpdateVersion = 160;
static const float kUpdateDownload = 100;
static const float kUpdateActions = 110;
static const float kAlsoLine = 260;
static const float kAlsoActions = 230;


UpdatesPage::UpdatesPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("updates page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fShown(0)
{
	float u = unit();
	fUpdateAll = new BAccentButton("update all", B_TRANSLATE("Update all"),
		new BMessage(MSG_STORE_UPDATE_ALL));
	fUpdateAll->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(32 * u)));
	fHeader = page_header(NULL, B_TRANSLATE("Updates"), fUpdateAll);

	fList = new AppListView("updates", model);
	fList->SetBusySource(catalog);
	fList->SetQuietColumns(true);
	AppRowItem updateRow("", "", "");
	updateRow.AddAction(B_TRANSLATE("Update"), MSG_STORE_UPDATE);
	fList->ReserveActions(updateRow);
	const char* titles[] = { B_TRANSLATE("Name"), B_TRANSLATE("Version"),
		B_TRANSLATE("Download") };
	const float widths[] = { 0, kUpdateVersion, kUpdateDownload };
	BCard* table = table_card(fList, titles, widths, 3, kUpdateActions);

	fAlsoTitle = store_section_title(B_TRANSLATE("Now also from R5"), NULL);
	fAlsoList = new AppListView("also from R5", model);
	fAlsoList->SetBusySource(catalog);
	fAlsoList->SetQuietColumns(true);
	AppRowItem switchRow("", "", "");
	switchRow.AddAction(B_TRANSLATE("Not now"), MSG_STORE_NOT_NOW);
	switchRow.AddAction(B_TRANSLATE("Switch to R5"), MSG_STORE_SWITCH_TO_R5);
	fAlsoList->ReserveActions(switchRow);
	BCard* alsoCard = table_card(fAlsoList, NULL, NULL, 0, kAlsoActions, false);
	alsoCard->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(80 * u)));
	alsoCard->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(200 * u)));
	fAlsoCard = alsoCard;

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.SetInsets(roundf(12 * u))
		.Add(fHeader)
		.AddStrut(roundf(10 * u))
		.Add(table, 1.0f)
		.AddStrut(roundf(16 * u))
		.Add(fAlsoTitle)
		.AddStrut(roundf(8 * u))
		.Add(alsoCard, 0.0f);
}


void
UpdatesPage::Rebuild(const std::set<BString>& notNow)
{
	// the same lists again: the rows and the scroll positions stay
	AppListPlace place(fList);
	AppListPlace alsoPlace(fAlsoList);
	_FillLists(notNow);
}


void
UpdatesPage::_FillLists(const std::set<BString>& notNow)
{
	fList->MakeEmptyAndDelete();
	fAlsoList->MakeEmptyAndDelete();

	int32 updates = 0;
	off_t download = 0;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		const StoreApp& app = apps[i];
		if (app.update.IsSet()) {
			BString version(StoreCatalog::VersionText(app.installedVersion));
			version << " → " << StoreCatalog::VersionText(app.update);
			AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(), "");
			off_t size = PackageUtils::Size(app.update);
			item->AddColumn(version.String(), kUpdateVersion);
			item->AddColumn(StoreCatalog::SizeText(size).String(), kUpdateDownload);
			// .btn.sm: a plain Update on each row; Update all is the accent
			item->AddAction(B_TRANSLATE("Update"), MSG_STORE_UPDATE);
			PackageLocalizedTextRef text = app.update->LocalizedText();
			if (text.IsSet() && text->HasChangelog()) {
				BString title(B_TRANSLATE("What's new in %version%"));
				title.ReplaceAll("%version%", StoreCatalog::VersionText(app.update).String());
				item->SetDetail(text->Changelog().String(), title.String());
			}
			fList->AddItem(item);
			updates++;
			download += size;
		}

		// P3: an app installed from another source that R5 has now too
		if (app.alsoFromR5 && notNow.find(app.name) == notNow.end()) {
			// "3.0.21 · from HaikuPorts"
			BString line(StoreCatalog::VersionText(app.installedVersion));
			if (!app.installedDepot.IsEmpty()) {
				BString from(B_TRANSLATE("from %source%"));
				from.ReplaceAll("%source%", app.installedDepot.String());
				line << " · " << from;
			}
			AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(), "");
			item->AddColumn(line.String(), kAlsoLine);
			item->AddAction(B_TRANSLATE("Not now"), MSG_STORE_NOT_NOW);
			item->AddAction(B_TRANSLATE("Switch to R5"), MSG_STORE_SWITCH_TO_R5);
			fAlsoList->AddItem(item);
		}
	}
	fShown = updates + fAlsoList->CountItems();

	// "3 updates · 55 MB"
	BString line;
	if (updates == 0)
		line = B_TRANSLATE("Your apps are up to date");
	else {
		static BStringFormat format(
			B_TRANSLATE("{0, plural, one{# update} other{# updates}}"));
		format.Format(line, updates);
		BString size = StoreCatalog::SizeText(download);
		if (!size.IsEmpty())
			line << " · " << size;
	}
	fHeader->SetSubtitle(line.String());
	fUpdateAll->SetEnabled(updates > 0);
	fList->SetEmptyText(B_TRANSLATE("No updates."));

	bool also = fAlsoList->CountItems() > 0;
	set_view_shown(fAlsoTitle, also);
	set_view_shown(fAlsoCard, also);
}


int32
UpdatesPage::CountShown() const
{
	return fShown;
}
