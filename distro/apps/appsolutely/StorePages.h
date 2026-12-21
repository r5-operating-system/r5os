/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_PAGES_H
#define STORE_PAGES_H


#include <GroupView.h>
#include <String.h>

#include <map>
#include <set>
#include <vector>

#include "ScreenshotCoordinate.h"
#include "ScrollableGroupView.h"


class AppListView;
class BCheckBox;
class BMenuField;
class BPopUpMenu;
class BRadioButton;
class BStringView;
class Model;
class StoreBanner;
class StoreCatalog;
struct StoreApp;

namespace BAppearanceKit {
	class BAccentButton;
	class BActionCard;
	class BPageHeader;
	class BSegmentedControl;
}


/*!	Discover (L3, L4): the banner, the shelves (For you, Games, Create,
	Work, Internet, Develop) and rows of four cards under a heading with
	"See all". It sits in a BScrollView; only the page scrolls (L21).
*/
class DiscoverPage : public ScrollableGroupView {
public:
								DiscoverPage(Model* model, StoreCatalog* catalog);
	virtual						~DiscoverPage();

			void				Rebuild();
			// How many cards side by side (store_card_columns()); the
			// window builds the page again after a change.
			void				SetColumns(int32 columns);
			void				ScreenshotCached(const ScreenshotCoordinate& coordinate);
			void				ScreenshotMissing(const ScreenshotCoordinate& coordinate);
			std::vector<ScreenshotCoordinate>
								WantedScreenshots() const;

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			BView*				_Rail(const char* title,
									const std::vector<const StoreApp*>& apps,
									BMessage* seeAll);
			void				_FillRails();

			Model*				fModel;
			StoreCatalog*		fCatalog;
			BGroupView*			fContent;
			StoreBanner*		fBanner;
			BAppearanceKit::BSegmentedControl*
								fShelves;
			BGroupView*			fRails;
			std::map<BString, std::vector<BAppearanceKit::BActionCard*> >
								fCards;
			std::vector<BString>
								fShown;
			int32				fColumns;
};


/*!	Categories (L13): the categories as cards, three side by side, the
	chosen one in the accent colour, and its apps under them, R5's
	counting more (P4).
*/
class CategoriesPage : public BGroupView {
public:
								CategoriesPage(Model* model, StoreCatalog* catalog);

			void				Rebuild();
			// How many cards side by side (store_card_columns(), at most
			// three); the window builds the page again after a change.
			void				SetColumns(int32 columns);
			void				SelectCategory(const BString& code);
			const BString&		SelectedCategory() const;

private:
			void				_FillList();

			Model*				fModel;
			StoreCatalog*		fCatalog;
			BGroupView*			fGrid;
			std::map<BString, BAppearanceKit::BActionCard*>
								fCards;
			BString				fSelected;
			BStringView*		fListTitle;
			AppListView*		fList;
			int32				fColumns;
};


/*!	Search (L2): a card with the filters at the left (Show, Category,
	Sort) and the results at the right, two screenshots and Get or Open on
	every row, and how many were found under them.
*/
class SearchPage : public BGroupView {
public:
								SearchPage(Model* model, StoreCatalog* catalog);

			void				Rebuild();
			void				SetQuery(const BString& query);
			// "See all" of R5's own apps: only Made for R5, no category
			void				ShowMadeForR5();
			// the package of the chosen row, else of the first; empty when
			// there are no results
			BString				ChosenResult() const;
			std::vector<ScreenshotCoordinate>
								WantedScreenshots();
			void				ScreenshotCached(const ScreenshotCoordinate& coordinate);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_FillList();

			Model*				fModel;
			StoreCatalog*		fCatalog;
			BString				fQuery;
			BCheckBox*			fMadeForR5;
			BCheckBox*			fInstalled;
			BCheckBox*			fFree;
			std::vector<BCheckBox*>
								fGroups;
			BRadioButton*		fBestMatch;
			BRadioButton*		fBestRated;
			BRadioButton*		fNewest;
			AppListView*		fList;
			BStringView*		fFound;
};


/*!	Installed (L24): a header card with Apps or Everything and the sort,
	then a table of the apps on this computer: name, version, size and
	date; Uninstall, and Update to … when there is a newer one.
*/
class InstalledPage : public BGroupView {
public:
								InstalledPage(Model* model, StoreCatalog* catalog);

			void				Rebuild();

	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
	virtual	void				MessageReceived(BMessage* message);

private:
			Model*				fModel;
			StoreCatalog*		fCatalog;
			BAppearanceKit::BPageHeader*
								fHeader;
			BAppearanceKit::BSegmentedControl*
								fWhich;
			BPopUpMenu*			fSortMenu;
			BMenuField*			fSort;
			int32				fSortBy;
			AppListView*		fList;
};


/*!	Updates (L25): a header card with Update all, a table of the apps
	with a newer version that open to What's new, and "Now also from R5"
	for apps that R5 has now too (P3).
*/
class UpdatesPage : public BGroupView {
public:
								UpdatesPage(Model* model, StoreCatalog* catalog);

			void				Rebuild(const std::set<BString>& notNow);
			int32				CountShown() const;

private:
			Model*				fModel;
			StoreCatalog*		fCatalog;
			BAppearanceKit::BPageHeader*
								fHeader;
			BAppearanceKit::BAccentButton*
								fUpdateAll;
			AppListView*		fList;
			BView*				fAlsoTitle;
			AppListView*		fAlsoList;
			BView*				fAlsoCard;
			int32				fShown;
};


#endif // STORE_PAGES_H
