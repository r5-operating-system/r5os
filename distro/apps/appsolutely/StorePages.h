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
class BMenuField;
class BStringView;
class Model;
class StoreBanner;
class StoreCatalog;
struct StoreApp;

namespace BAppearanceKit {
	class BAccentButton;
	class BActionCard;
	class BSegmentedControl;
	class BSourceListView;
}


/*!	Discover (L3, L4): the banner, R5's own apps, then popular apps, four
	cards per row. It sits in a BScrollView; only the page scrolls (L21).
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
			std::vector<ScreenshotCoordinate>
								WantedScreenshots() const;

private:
			BView*				_Section(const char* title,
									const std::vector<const StoreApp*>& apps);

			Model*				fModel;
			StoreCatalog*		fCatalog;
			BGroupView*			fContent;
			StoreBanner*		fBanner;
			std::map<BString, std::vector<BAppearanceKit::BActionCard*> >
								fCards;
			std::vector<BString>
								fShown;
			int32				fColumns;
};


/*!	Categories (L13): the twelve categories as cards, the chosen one in the
	accent colour, and its apps under them, R5's counting more (P4).
*/
class CategoriesPage : public BGroupView {
public:
								CategoriesPage(Model* model, StoreCatalog* catalog);

			void				Rebuild();
			// How many cards side by side (store_card_columns()); the
			// window builds the page again after a change.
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


/*!	Search (L2): the results of what was typed, filters at the side (Made
	for R5, Installed, a category).
*/
class SearchPage : public BGroupView {
public:
								SearchPage(Model* model, StoreCatalog* catalog);

			void				Rebuild();
			void				SetQuery(const BString& query);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_FillFilters();
			void				_FillList();

			Model*				fModel;
			StoreCatalog*		fCatalog;
			BString				fQuery;
			BAppearanceKit::BSourceListView*
								fFilters;
			BStringView*		fTitle;
			AppListView*		fList;
};


/*!	Installed (L24): the apps on this computer, or everything, with their
	size and date; Uninstall, and Update to … when there is a newer one.
*/
class InstalledPage : public BGroupView {
public:
								InstalledPage(Model* model, StoreCatalog* catalog);

			void				Rebuild();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			Model*				fModel;
			StoreCatalog*		fCatalog;
			BStringView*		fHeading;
			BAppearanceKit::BSegmentedControl*
								fWhich;
			BAppearanceKit::BSegmentedControl*
								fSort;
			AppListView*		fList;
};


/*!	Updates (L25): the apps with a newer version, Update all, and "Now
	also from R5" for apps that R5 has now too (P3).
*/
class UpdatesPage : public BGroupView {
public:
								UpdatesPage(Model* model, StoreCatalog* catalog);

			void				Rebuild(const std::set<BString>& notNow);
			int32				CountShown() const;

private:
			Model*				fModel;
			StoreCatalog*		fCatalog;
			BStringView*		fHeading;
			BAppearanceKit::BAccentButton*
								fUpdateAll;
			AppListView*		fList;
			BStringView*		fAlsoTitle;
			AppListView*		fAlsoList;
			BView*				fAlsoScroll;
			int32				fShown;
};


#endif // STORE_PAGES_H
