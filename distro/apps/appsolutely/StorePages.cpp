/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StorePages.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <GridLayout.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringFormat.h>
#include <StringView.h>

#include <AccentButton.h>
#include <ActionCard.h>
#include <R5Icons.h>
#include <SegmentedControl.h>
#include <SourceListView.h>

#include <algorithm>

#include "AppListView.h"
#include "BitmapHolder.h"
#include "Model.h"
#include "PackageCategory.h"
#include "PackageLocalInfo.h"
#include "PackageLocalizedText.h"
#include "PackageScreenshotRepository.h"
#include "PackageUtils.h"
#include "StoreCatalog.h"
#include "StoreMessages.h"
#include "StoreViews.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StorePages"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BActionCard;
using BAppearanceKit::BSegmentedControl;
using BAppearanceKit::BSourceListItem;
using BAppearanceKit::BSourceListView;


static const int32 kBannerCount = 4;
static const int32 kR5Cards = 8;
static const int32 kPopularCards = 16;
static const int32 kResultLimit = 500;
static const rgb_color kR5Gold = { 201, 162, 39, 255 };

enum {
	kMsgFilter		= 'SPfl',
	kMsgWhich		= 'SPwh',
	kMsgSort		= 'SPso'
};


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static BStringView*
section_title(const char* text)
{
	BStringView* title = new BStringView(NULL, text);
	BFont font(be_bold_font);
	font.SetSize(roundf(be_plain_font->Size() * 1.25f));
	title->SetFont(&font);
	return title;
}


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


static BBitmap*
cached_screenshot(Model* model, const ScreenshotCoordinate& coordinate)
{
	if (!coordinate.IsValid())
		return NULL;
	PackageScreenshotRepository* repository = model->GetPackageScreenshotRepository();
	bool cached = false;
	BitmapHolderRef holder;
	if (repository->HasCachedScreenshot(coordinate, &cached) != B_OK || !cached
		|| repository->LoadScreenshot(coordinate, holder) != B_OK || !holder.IsSet()
		|| holder->Bitmap() == NULL) {
		return NULL;
	}
	BBitmap* copy = new(std::nothrow) BBitmap(holder->Bitmap());
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


static BActionCard*
app_card(Model* model, const StoreApp& app, bool withPicture)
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
		BBitmap* picture = cached_screenshot(model, StoreCatalog::Screenshot(app.package, 0));
		card->SetPicture(picture);
		delete picture;
	}
	// "Made for R5" faint on cards: gray text with a small gold dot (L23)
	if (app.madeForR5) {
		card->SetFaintTags(true);
		card->SetTagColor(kR5Gold);
		card->AddTag(B_TRANSLATE("Made for R5"));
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


/*!	The store's order for search and categories: the score first, R5's apps
	counting more but among the others (P4), then the name.
*/
struct ScoredApp {
	const StoreApp*	app;
	int32			score;
};


static bool
scored_before(const ScoredApp& a, const ScoredApp& b)
{
	if (a.score != b.score)
		return a.score > b.score;
	return a.app->title.ICompare(b.app->title) < 0;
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
	fContent = new BGroupView("discover", B_VERTICAL, roundf(18 * u));
	fContent->GroupLayout()->SetInsets(roundf(18 * u));
	fBanner = new StoreBanner("banner");
	GroupLayout()->AddView(0, fContent);
}


DiscoverPage::~DiscoverPage()
{
	// The banner is out of the page while it has no apps.
	if (fBanner->Parent() == NULL)
		delete fBanner;
}


BView*
DiscoverPage::_Section(const char* title, const std::vector<const StoreApp*>& apps)
{
	float u = unit();
	BGroupView* section = new BGroupView(B_VERTICAL, roundf(10 * u));
	section->AddChild(section_title(title));

	BGridView* grid = new BGridView(roundf(12 * u), roundf(12 * u));
	for (size_t i = 0; i < apps.size(); i++) {
		BActionCard* card = app_card(fModel, *apps[i], true);
		grid->GridLayout()->AddView(card, i % fColumns, i / fColumns);
		fCards[apps[i]->name].push_back(card);
		fShown.push_back(apps[i]->name);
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
	empty_group(fContent);
	fCards.clear();
	fShown.clear();

	const std::vector<StoreApp>& apps = fCatalog->Apps();
	std::vector<const StoreApp*> r5Apps;
	std::vector<const StoreApp*> popular;
	for (size_t i = 0; i < apps.size(); i++) {
		if (!apps[i].desktop)
			continue;
		if (apps[i].madeForR5)
			r5Apps.push_back(&apps[i]);
		else if (PackageUtils::IsProminent(apps[i].package))
			popular.push_back(&apps[i]);
	}

	// The banner: R5's own apps first, then popular ones (L3, S2).
	float u = unit();
	fBanner->MakeEmpty();
	std::vector<const StoreApp*> featured(r5Apps.begin(), r5Apps.end());
	featured.insert(featured.end(), popular.begin(), popular.end());
	for (int32 i = 0; i < static_cast<int32>(featured.size()) && i < kBannerCount; i++) {
		const StoreApp* app = featured[i];
		fBanner->AddApp(app->name.String(), app->title.String(), app->summary.String(),
			app->madeForR5, StoreCatalog::Icon(*fModel, app->name, roundf(64 * u)));
		BBitmap* picture = cached_screenshot(fModel, StoreCatalog::Screenshot(app->package, 0));
		if (picture != NULL) {
			fBanner->SetPicture(app->name.String(), picture);
			delete picture;
		}
		fShown.push_back(app->name);
	}
	if (fBanner->CountApps() > 0)
		fContent->AddChild(fBanner);

	if (r5Apps.size() > static_cast<size_t>(kR5Cards))
		r5Apps.resize(kR5Cards);
	if (popular.size() > static_cast<size_t>(kPopularCards))
		popular.resize(kPopularCards);

	// The front-page row keeps its title (S2).
	if (!r5Apps.empty())
		fContent->AddChild(_Section(B_TRANSLATE("Enhanced for R5 Operating System"), r5Apps));
	if (!popular.empty())
		fContent->AddChild(_Section(B_TRANSLATE("Popular apps"), popular));
	if (r5Apps.empty() && popular.empty()) {
		BStringView* empty = new BStringView(NULL, B_TRANSLATE("Loading apps…"));
		fContent->AddChild(empty);
	}
	fContent->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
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
		BBitmap* picture = cached_screenshot(fModel, coordinate);
		if (picture == NULL)
			continue;
		fBanner->SetPicture(app->name.String(), picture);
		std::vector<BActionCard*>& cards = fCards[app->name];
		for (size_t j = 0; j < cards.size(); j++)
			cards[j]->SetPicture(picture);
		delete picture;
	}
}


std::vector<ScreenshotCoordinate>
DiscoverPage::WantedScreenshots() const
{
	std::vector<ScreenshotCoordinate> wanted;
	for (size_t i = 0; i < fShown.size(); i++) {
		const StoreApp* app = fCatalog->Find(fShown[i]);
		if (app == NULL)
			continue;
		ScreenshotCoordinate coordinate = StoreCatalog::Screenshot(app->package, 0);
		bool cached = false;
		if (coordinate.IsValid()
			&& fModel->GetPackageScreenshotRepository()->HasCachedScreenshot(coordinate,
				&cached) == B_OK
			&& !cached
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
		{ "business", "application/x-vnd.Be-PEPL",
			B_TRANSLATE_MARK("Money, invoices and office work") },
		{ "development", "application/x-vnd.Haiku-Debugger",
			B_TRANSLATE_MARK("Write and test programs") },
		{ "education", "application/x-vnd.Haiku-Magnify",
			B_TRANSLATE_MARK("Learn something new") },
		{ "fonts", "application/x-vnd.Haiku-FontDemo",
			B_TRANSLATE_MARK("New letters for your documents") },
		{ "games", "application/x-vnd.Haiku-Pairs",
			B_TRANSLATE_MARK("Play alone or with friends") },
		{ "graphics", "application/x-vnd.haiku-icon_o_matic",
			B_TRANSLATE_MARK("Draw, paint and edit photos") },
		{ "internetandnetwork", "application/x-vnd.Haiku-WebPositive",
			B_TRANSLATE_MARK("Browse, mail and chat") },
		{ "productivity", "application/x-vnd.Haiku-StyledEdit",
			B_TRANSLATE_MARK("Write, plan and take notes") },
		{ "scienceandmathematics", "application/x-vnd.Haiku-DeskCalc",
			B_TRANSLATE_MARK("Calculate, measure and plot") },
		{ "systemandutilities", "application/x-vnd.Haiku-Pulse",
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


CategoriesPage::CategoriesPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("categories page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fColumns(4)
{
	float u = unit();
	fGrid = new BGroupView("category grid", B_VERTICAL, 0);
	fListTitle = section_title("");
	fList = new AppListView("category apps", model);
	BScrollView* scroll = new BScrollView("category scroll", fList, 0, false, true,
		B_NO_BORDER);

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_VERTICAL, roundf(12 * u))
			.SetInsets(roundf(18 * u), roundf(18 * u), roundf(18 * u), roundf(10 * u))
			.Add(fGrid)
			.Add(fListTitle)
		.End()
		.Add(scroll, 1.0f);
}


void
CategoriesPage::Rebuild()
{
	float u = unit();
	empty_group(fGrid);
	fCards.clear();

	std::vector<CategoryRef> categories = fModel->Categories();
	const std::vector<StoreApp>& apps = fCatalog->Apps();

	BGridView* grid = new BGridView(roundf(12 * u), roundf(12 * u));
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
		std::stable_sort(examples.begin(), examples.end(),
			[](const StoreApp* a, const StoreApp* b) {
				return a->madeForR5 && !b->madeForR5;
			});

		BMessage* message = new BMessage(MSG_STORE_SHOW_CATEGORY);
		message->AddString(STORE_KEY_CODE, category->Code());
		BActionCard* card = new BActionCard(category->Code().String(), message);
		card->SetExplicitMinSize(BSize(store_card_min_width(), B_SIZE_UNSET));
		BString title(category->Name());
		BString number;
		static BStringFormat format(B_TRANSLATE("{0, plural, one{# app} other{# apps}}"));
		format.Format(number, count);
		title << "  ·  " << number;
		card->SetTitle(title.String());
		card->SetSummary(line);
		BBitmap* icon = r5_mime_icon_bitmap(signature, roundf(32 * u));
		card->SetIcon(icon);
		delete icon;
		for (size_t j = 0; j < examples.size() && j < 3; j++)
			card->AddTag(examples[j]->title.String());
		if (!examples.empty() && examples[0]->madeForR5)
			card->SetTagColor(kR5Gold);
		card->SetHighlighted(category->Code() == fSelected);

		grid->GridLayout()->AddView(card, i % fColumns, i / fColumns);
		fCards[category->Code()] = card;
	}
	for (int32 column = 0; column < fColumns; column++)
		grid->GridLayout()->SetColumnWeight(column, 1.0f);
	fGrid->AddChild(grid);

	if (fSelected.IsEmpty() && !categories.empty())
		fSelected = categories[0]->Code();
	SelectCategory(fSelected);
}


void
CategoriesPage::SetColumns(int32 columns)
{
	fColumns = std::max(static_cast<int32>(1), columns);
}


void
CategoriesPage::SelectCategory(const BString& code)
{
	fSelected = code;
	std::map<BString, BActionCard*>::iterator it;
	for (it = fCards.begin(); it != fCards.end(); it++)
		it->second->SetHighlighted(it->first == code);
	_FillList();
}


const BString&
CategoriesPage::SelectedCategory() const
{
	return fSelected;
}


void
CategoriesPage::_FillList()
{
	fList->MakeEmptyAndDelete();

	BString name;
	std::vector<CategoryRef> categories = fModel->Categories();
	for (size_t i = 0; i < categories.size(); i++) {
		if (categories[i]->Code() == fSelected)
			name = categories[i]->Name();
	}
	fListTitle->SetText(name.String());

	std::vector<ScoredApp> scored;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		if (!apps[i].desktop || !StoreCatalog::InCategory(apps[i], fSelected))
			continue;
		ScoredApp entry;
		entry.app = &apps[i];
		entry.score = (apps[i].madeForR5 ? 25 : 0)
			+ (PackageUtils::IsProminent(apps[i].package) ? 10 : 0);
		scored.push_back(entry);
	}
	std::sort(scored.begin(), scored.end(), scored_before);
	for (size_t i = 0; i < scored.size(); i++)
		fList->AddItem(app_row(*scored[i].app));
	fList->SetEmptyText(B_TRANSLATE("No apps in this category yet."));
}


// #pragma mark - SearchPage


SearchPage::SearchPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("search page", B_HORIZONTAL, 0),
	fModel(model),
	fCatalog(catalog)
{
	float u = unit();
	fFilters = new BSourceListView("filters");
	fFilters->SetSelectionMessage(new BMessage(kMsgFilter));
	BScrollView* filterScroll = new BScrollView("filter scroll", fFilters, 0, false, true,
		B_NO_BORDER);
	filterScroll->SetExplicitSize(BSize(roundf(200 * u), B_SIZE_UNSET));

	fTitle = section_title("");
	fList = new AppListView("results", model);
	BScrollView* scroll = new BScrollView("results scroll", fList, 0, false, true,
		B_NO_BORDER);

	BLayoutBuilder::Group<>(this)
		.Add(filterScroll, 0.0f)
		.AddGroup(B_VERTICAL, roundf(10 * u), 1.0f)
			.AddGroup(B_HORIZONTAL)
				.SetInsets(roundf(18 * u), roundf(14 * u), roundf(18 * u), 0)
				.Add(fTitle)
			.End()
			.Add(scroll, 1.0f)
		.End();

	_FillFilters();
}


void
SearchPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fFilters->SetTarget(this);
}


void
SearchPage::_FillFilters()
{
	BString selected;
	if (fFilters->SelectedId() != NULL)
		selected = fFilters->SelectedId();
	if (selected.IsEmpty())
		selected = "all";

	for (int32 i = fFilters->FullListCountItems() - 1; i >= 0; i--)
		delete fFilters->FullListItemAt(i);
	fFilters->MakeEmpty();

	fFilters->AddItem(new BSourceListItem(B_TRANSLATE("All apps"), "all"));
	fFilters->AddItem(new BSourceListItem(B_TRANSLATE("Only Made for R5"), "r5"));
	fFilters->AddItem(new BSourceListItem(B_TRANSLATE("Installed"), "installed"));

	std::vector<CategoryRef> categories = fModel->Categories();
	if (!categories.empty()) {
		BSourceListItem* group = new BSourceListItem(B_TRANSLATE("Categories"), "categories",
			NULL, BAppearanceKit::B_SOURCE_LIST_GROUP);
		fFilters->AddItem(group);
		for (size_t i = 0; i < categories.size(); i++) {
			BString id("cat:");
			id << categories[i]->Code();
			fFilters->AddUnder(new BSourceListItem(categories[i]->Name().String(),
				id.String()), group);
		}
	}
	if (!fFilters->SelectId(selected.String()))
		fFilters->SelectId("all");
}


void
SearchPage::Rebuild()
{
	_FillFilters();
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


void
SearchPage::_FillList()
{
	fList->MakeEmptyAndDelete();

	BString filter;
	if (fFilters->SelectedId() != NULL)
		filter = fFilters->SelectedId();
	BString category;
	if (filter.StartsWith("cat:"))
		filter.CopyInto(category, 4, filter.Length() - 4);

	std::vector<ScoredApp> scored;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		const StoreApp& app = apps[i];
		if (filter == "r5" && !app.madeForR5)
			continue;
		if (filter == "installed" && !app.installed)
			continue;
		if (!category.IsEmpty() && !StoreCatalog::InCategory(app, category))
			continue;
		// Without a query only apps; a query finds packages too.
		if (fQuery.IsEmpty() && !app.desktop)
			continue;
		int32 score = StoreCatalog::MatchScore(app, fQuery);
		if (score < 0)
			continue;
		ScoredApp entry;
		entry.app = &app;
		entry.score = score;
		scored.push_back(entry);
	}
	std::sort(scored.begin(), scored.end(), scored_before);

	for (size_t i = 0; i < scored.size() && i < static_cast<size_t>(kResultLimit); i++)
		fList->AddItem(app_row(*scored[i].app));

	BString title;
	if (fQuery.IsEmpty())
		title = B_TRANSLATE("All apps");
	else {
		title = B_TRANSLATE("Results for \"%query%\"");
		title.ReplaceAll("%query%", fQuery);
	}
	fTitle->SetText(title.String());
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


InstalledPage::InstalledPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("installed page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog)
{
	float u = unit();
	fHeading = section_title("");

	fWhich = new BSegmentedControl("which", new BMessage(kMsgWhich));
	fWhich->AddSegment(B_TRANSLATE("Apps"));
	fWhich->AddSegment(B_TRANSLATE("Everything"));
	fWhich->SetValue(0);

	fSort = new BSegmentedControl("sort", new BMessage(kMsgSort));
	fSort->AddSegment(B_TRANSLATE("Name"));
	fSort->AddSegment(B_TRANSLATE("Size"));
	fSort->AddSegment(B_TRANSLATE("Date"));
	fSort->SetValue(0);

	fList = new AppListView("installed", model);
	fList->SetContextMenuEnabled(true);
	BScrollView* scroll = new BScrollView("installed scroll", fList, 0, false, true,
		B_NO_BORDER);

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_HORIZONTAL, roundf(12 * u))
			.SetInsets(roundf(18 * u), roundf(14 * u), roundf(18 * u), roundf(10 * u))
			.Add(fHeading)
			.AddGlue()
			.Add(fWhich)
			.Add(new BStringView(NULL, B_TRANSLATE("Sort:")))
			.Add(fSort)
		.End()
		.Add(scroll, 1.0f);
}


void
InstalledPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fWhich->SetTarget(this);
	fSort->SetTarget(this);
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


void
InstalledPage::Rebuild()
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

	switch (fSort->Value()) {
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
		AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(),
			StoreCatalog::VersionText(app.installedVersion).String());
		item->AddColumn(StoreCatalog::SizeText(app.installedSize).String(), 70);
		item->AddColumn(StoreCatalog::DateText(app.installedTime).String(), 90);

		if (app.update.IsSet()) {
			BString label(B_TRANSLATE("Update to %version%"));
			label.ReplaceAll("%version%", StoreCatalog::VersionText(app.update).String());
			item->AddAction(label.String(), MSG_STORE_UPDATE, true);
		}
		PackageLocalInfoRef localInfo = app.package->LocalInfo();
		bool system = localInfo.IsSet()
			&& (localInfo->IsSystemPackage() || localInfo->IsSystemDependency());
		if (!system)
			item->AddAction(B_TRANSLATE("Uninstall"), MSG_STORE_REMOVE);
		fList->AddItem(item);
	}

	BString count;
	static BStringFormat format(B_TRANSLATE("{0, plural, one{# app} other{# apps}}"));
	format.Format(count, static_cast<int32>(shown.size()));
	BString heading(count);
	BString size = StoreCatalog::SizeText(total);
	if (!size.IsEmpty())
		heading << "  ·  " << size;
	fHeading->SetText(heading.String());
	fList->SetEmptyText(B_TRANSLATE("Nothing installed from the store yet."));
}


void
InstalledPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgWhich:
		case kMsgSort:
			Rebuild();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - UpdatesPage


UpdatesPage::UpdatesPage(Model* model, StoreCatalog* catalog)
	:
	BGroupView("updates page", B_VERTICAL, 0),
	fModel(model),
	fCatalog(catalog),
	fShown(0)
{
	float u = unit();
	fHeading = section_title("");
	fUpdateAll = new BAccentButton("update all", B_TRANSLATE("Update all"),
		new BMessage(MSG_STORE_UPDATE_ALL));

	fList = new AppListView("updates", model);
	BScrollView* scroll = new BScrollView("updates scroll", fList, 0, false, true,
		B_NO_BORDER);

	fAlsoTitle = section_title(B_TRANSLATE("Now also from R5"));
	fAlsoList = new AppListView("also from R5", model);
	BScrollView* alsoScroll = new BScrollView("also scroll", fAlsoList, 0, false, true,
		B_NO_BORDER);
	alsoScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(140 * u)));
	alsoScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(200 * u)));
	fAlsoScroll = alsoScroll;

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_HORIZONTAL, roundf(12 * u))
			.SetInsets(roundf(18 * u), roundf(14 * u), roundf(18 * u), roundf(10 * u))
			.Add(fHeading)
			.AddGlue()
			.Add(fUpdateAll)
		.End()
		.Add(scroll, 1.0f)
		.AddGroup(B_VERTICAL, 0)
			.SetInsets(roundf(18 * u), roundf(10 * u), roundf(18 * u), roundf(6 * u))
			.Add(fAlsoTitle)
		.End()
		.Add(alsoScroll, 0.0f);
}


void
UpdatesPage::Rebuild(const std::set<BString>& notNow)
{
	fList->MakeEmptyAndDelete();
	fAlsoList->MakeEmptyAndDelete();

	int32 updates = 0;
	off_t download = 0;
	const std::vector<StoreApp>& apps = fCatalog->Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		const StoreApp& app = apps[i];
		if (app.update.IsSet()) {
			BString line(StoreCatalog::VersionText(app.installedVersion));
			line << "  →  " << StoreCatalog::VersionText(app.update);
			AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(),
				line.String());
			off_t size = PackageUtils::Size(app.update);
			item->AddColumn(StoreCatalog::SizeText(size).String(), 70);
			item->AddAction(B_TRANSLATE("Update"), MSG_STORE_UPDATE, true);
			PackageLocalizedTextRef text = app.update->LocalizedText();
			if (text.IsSet() && text->HasChangelog())
				item->SetDetail(text->Changelog().String());
			fList->AddItem(item);
			updates++;
			download += size;
		}

		// P3: an app installed from another source that R5 has now too
		if (app.alsoFromR5 && notNow.find(app.name) == notNow.end()) {
			std::vector<PackageInfoRef> versions = StoreCatalog::Versions(*fModel, app.name);
			BString r5Version;
			for (size_t j = 0; j < versions.size(); j++) {
				if (StoreCatalog::IsR5Depot(*fModel, PackageUtils::DepotName(versions[j]))) {
					r5Version = StoreCatalog::VersionText(versions[j]);
					break;
				}
			}
			BString line(B_TRANSLATE("You have %installed%; R5 has %r5%."));
			line.ReplaceAll("%installed%",
				StoreCatalog::VersionText(app.installedVersion).String());
			line.ReplaceAll("%r5%", r5Version.String());
			AppRowItem* item = new AppRowItem(app.name.String(), app.title.String(),
				line.String());
			item->SetMadeForR5(true);
			item->AddAction(B_TRANSLATE("Not now"), MSG_STORE_NOT_NOW);
			item->AddAction(B_TRANSLATE("Switch to R5"), MSG_STORE_SWITCH_TO_R5, true);
			fAlsoList->AddItem(item);
		}
	}
	fShown = updates + fAlsoList->CountItems();

	BString heading;
	if (updates == 0)
		heading = B_TRANSLATE("Your apps are up to date");
	else {
		static BStringFormat format(
			B_TRANSLATE("{0, plural, one{# update} other{# updates}}"));
		format.Format(heading, updates);
		BString size = StoreCatalog::SizeText(download);
		if (!size.IsEmpty()) {
			BString text(B_TRANSLATE("%size% to download"));
			text.ReplaceAll("%size%", size.String());
			heading << "  ·  " << text;
		}
	}
	fHeading->SetText(heading.String());
	fUpdateAll->SetEnabled(updates > 0);
	fList->SetEmptyText(B_TRANSLATE("No updates."));

	bool also = fAlsoList->CountItems() > 0;
	set_view_shown(fAlsoTitle, also);
	set_view_shown(fAlsoScroll, also);
}


int32
UpdatesPage::CountShown() const
{
	return fShown;
}
