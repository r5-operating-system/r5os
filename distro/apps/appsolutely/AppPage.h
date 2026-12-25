/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef APP_PAGE_H
#define APP_PAGE_H


#include <GroupView.h>
#include <String.h>

#include <set>
#include <vector>

#include "PackageInfo.h"
#include "ScreenshotCoordinate.h"


class AppListView;
class BButton;
class BCardLayout;
class BGridView;
class BStringView;
class BTextView;
class FactView;
class InstallButton;
class BitmapView;
class LinkView;
class Model;
class PictureView;
class RatingSummaryView;
class RatingView;
class StoreCatalog;
struct InstallPlan;
struct StoreApp;

namespace BAppearanceKit {
	class BActionCard;
	class BCard;
	class BSegmentedControl;
}


/*!	The page of one app (L9): the heading with the install block (L15,
	L16), then the tabs About, Reviews and Versions (L17). Writing a review
	is not part of it yet.
*/
class AppPage : public BGroupView {
public:
								AppPage(Model* model, StoreCatalog* catalog);
	virtual						~AppPage();

			// Starts at About and the first screenshot.
			void				SetApp(const BString& packageName);
			const BString&		PackageName() const;
			// The tab and the large screenshot: what the way back to this
			// page puts back (StoreWindow).
			int32				Tab() const;
			void				SetTab(int32 tab);
			int32				ScreenshotIndex() const;
			void				SetScreenshotIndex(int32 index);

			// Called by the window when the model or the catalog changed.
			void				Refresh();
			void				UpdateInstallState();
			// what the app requires has been worked out (StoreCatalog::Plan())
			void				UpdatePlan();
			// What the running install, update or removal of
			// \a packageName is doing; shown under the install button
			// while that app is shown. Empty when it has finished.
			void				SetActionStatus(const BString& packageName,
									const BString& status, float progress = -1.0f);
			// Whether an install, update or removal of \a packageName
			// runs or waits: Stop stays next to the button until it ends.
			void				SetActionBusy(const BString& packageName, bool busy);
			void				ScreenshotCached(const ScreenshotCoordinate& coordinate);
			// the server had no such screenshot: the card under More like
			// this loses its picture's place
			void				ScreenshotMissing(const ScreenshotCoordinate& coordinate);
			void				ShowVersions();
			// How many cards side by side (store_card_columns()); the
			// window builds the page again after a change.
			void				SetColumns(int32 columns);

			// The screenshots the window should fetch for this page.
			std::vector<ScreenshotCoordinate>
								WantedScreenshots() const;

	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
	virtual	void				MessageReceived(BMessage* message);

private:
			BView*				_BuildHeading();
			BView*				_BuildAbout();
			BView*				_BuildReviews();
			BView*				_BuildVersions();

			void				_FillHeading(const StoreApp& app);
			bool				_HasPicture(const StoreApp& app) const;
			void				_FillAbout(const StoreApp& app);
			void				_FillRequires();
			BString				_RequiresText(const InstallPlan& plan) const;
			void				_FillReviews(const StoreApp& app);
			void				_FillVersions(const StoreApp& app);
			void				_ShowScreenshot(int32 index);
			void				_MatchDescriptionColors();
			void				_LoadScreenshot(int32 index, PictureView* view);
			void				_UpdateScreenshots();
			ScreenshotCoordinate
								_Coordinate(int32 index) const;

private:
			Model*				fModel;
			StoreCatalog*		fCatalog;
			BString				fPackageName;
			PackageInfoRef		fPackage;
			BString				fActionPackage;
			BString				fActionStatus;
			float				fActionProgress;
			std::set<BString>	fBusyPackages;

			BitmapView*			fIconView;
			BStringView*		fTitleView;
			BStringView*		fSummaryView;
			BGroupView*			fFactsGroup;
			std::vector<FactView*>
								fFacts;
			BAppearanceKit::BCard*
								fInstallBlock;
			BGroupView*			fLabelsGroup;
			InstallButton*		fInstallButton;
			BButton*			fStopButton;
			LinkView*			fOtherVersions;
			BStringView*		fInstallNote;

			BAppearanceKit::BSegmentedControl*
								fTabs;
			BCardLayout*		fTabLayout;

			PictureView*		fScreenshotView;
			BGroupView*			fThumbnailGroup;
			std::vector<PictureView*>
								fThumbnails;
			int32				fScreenshotIndex;
			BTextView*			fDescriptionView;
			BView*				fAboutCard;
			BGridView*			fInfoGrid;
			BGroupView*			fRequires;
				// the card with what is installed with the app
			BStringView*		fRequiresTitle;
			BStringView*		fRequiresTotal;
			LinkView*			fRequiresAll;
			BGridView*			fRequiresGrid;
			BStringView*		fRequiresRemoved;
			bool				fRequiresOpen;
			BView*				fMoreTitle;
			BGroupView*			fMoreLikeThis;
			std::vector<BAppearanceKit::BActionCard*>
								fMoreCards;
			std::vector<BString>
								fMoreNames;

			BStringView*		fScoreView;
			RatingView*			fScoreStars;
			BStringView*		fRatingCountView;
			RatingSummaryView*	fRatingSummary;
			BGroupView*			fReviewsGroup;
			BStringView*		fNoReviewsView;

			AppListView*		fVersionsList;
			int32				fColumns;
};


#endif // APP_PAGE_H
