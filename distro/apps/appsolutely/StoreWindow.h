/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_WINDOW_H
#define STORE_WINDOW_H


#include <Locker.h>
#include <Message.h>
#include <Messenger.h>
#include <StringList.h>
#include <SupportDefs.h>
#include <Window.h>

#include <deque>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "DeskbarLink.h"
#include "InstallPlanner.h"
#include "Model.h"
#include "PackageInfoListener.h"
#include "ProcessCoordinator.h"
#include "StoreCatalog.h"


class AppPage;
class BButton;
class BCardLayout;
class BMessageRunner;
class BScrollView;
class CategoriesPage;
class CategoryPage;
class DiscoverPage;
class InstalledPage;
class SearchPage;
class UpdatesPage;

namespace BAppearanceKit {
	class BChromeMenuBar;
	class BChromeView;
	class BTextField;
	class BToolButton;
}


/*!	Appsolutely's window (docs/design/APPSOLUTELY.md, "Store look"): the
	menu bar, the page, and the bottom bar with Discover, Categories, the
	search field, Installed and Updates. The engine's processes run one at
	a time from a queue.
*/
class StoreWindow : public BWindow, public ProcessCoordinatorListener,
	public InstallPlannerListener {
public:
								StoreWindow(bool firstRun);
	virtual						~StoreWindow();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				DispatchMessage(BMessage* message, BHandler* handler);
	virtual	void				Show();
	virtual	void				FrameResized(float width, float height);

	// ProcessCoordinatorListener
	virtual	void				CoordinatorChanged(
									ProcessCoordinatorState& coordinatorState);

	// InstallPlannerListener
	virtual	void				PlansReady(const InstallPlanMap& plans, bool urgentDone);
	virtual	void				PlansOutdated();

			// From the model's threads.
			void				PackagesChanged(uint32 changes);
			void				ScreenshotCached(const ScreenshotCoordinate& coordinate);

private:
	enum page {
		PAGE_DISCOVER = 0,
		PAGE_CATEGORIES,
		PAGE_SEARCH,
		PAGE_APP,
		PAGE_INSTALLED,
		PAGE_UPDATES,
		PAGE_CATEGORY
			// one category's page, opened from a card
	};

	struct QueuedCoordinator {
		ProcessCoordinator*	coordinator;
		BString				packageName;
			// set for an install, an update and a removal
		bool				stopping;
			// Stop or a close asked it to stop; it shows "Stopping…"
		BString				busyLabel;
			// what the app's row buttons say while it runs ("Installing…")
	};

	// An app's page that another app was opened from ("More like this")
	struct AppVisit {
		BString				packageName;
		int32				tab;
		int32				screenshot;
		float				scroll;
	};

			void				_DispatchMessage(BMessage* message, BHandler* handler);
			BView*				_BuildBottomBar();
			BMenuBar*			_BuildMenuBar();
			BBitmap*			_BarIcon(int32 which, float side);

			void				_InitPreferredLanguage();
			void				_StartBulkLoad(bool force);
			void				_AddProcessCoordinator(ProcessCoordinator* coordinator,
									const BString& packageName = BString(),
									const BString& busyLabel = BString());
			void				_HandleCoordinatorChanged(BMessage* message);
			void				_WakeWindow();
			void				_TakeEngineNews();
			void				_TakePackageChanges();
			void				_PostLocal(const BMessage& message);
			bool				_FinishCoordinator(ProcessCoordinatorState& state);
			void				_StopProcessCoordinators();
			void				_ScreenshotMissing(
									const ScreenshotCoordinate& coordinate);
			bool				_IsQueued(const BString& packageName);

			void				_ShowPage(page which);
			void				_ShowCategory(const BString& code);
			void				_ShowApp(const BString& packageName);
			void				_OpenFiles(const BMessage& refs);
			void				_GoBack();
			void				_UpdateBackButton();
			void				_RebuildAll();
			void				_RebuildPage(page which);
			void				_UpdateColumns();
			void				_ScheduleRebuild();
			void				_UpdateCount();
			void				_DropOldScreenshotJobs();
			void				_FetchScreenshots(
									const std::vector<ScreenshotCoordinate>& wanted);
			void				_PopulateDetails(const PackageInfoRef& package);

			void				_Install(const BString& name, const BString& depot,
									const char* busyLabel = NULL,
									const BStringList& approvedRemovals = BStringList());
			void				_PlanInstalls();
			void				_AskUpdateAll();
			void				_UpdateAll(const BStringList& approvedRemovals);
			bool				_InstallsQueued();
			void				_SetBusy(const BString& name, const BString& label);
			void				_Update(const BString& name,
									const BStringList& approvedRemovals = BStringList());
			void				_SwitchToR5(const BString& name);
			void				_Remove(const BString& name);
			void				_Open(const BString& name);
			bool				_FindInstalledApp(const BString& name,
									std::vector<DeskbarLink>& links);
			void				_Stop(const BString& name);
			void				_ShowInTracker(const BString& name);

			void				_FetchReviews(const PackageInfoRef& package);
			void				_FetchOwnReview(const BString& name, bool write);
			void				_HandleOwnReview(BMessage* message);
			void				_OpenReviewWindow(const BString& name,
									const BMessage& review);
			void				_OpenAccount(bool asked);
			void				_SignIn(const BMessage& next);
			void				_ShowReviewError(const BMessage* answer);
			bool				_ActivateDialog(const BMessenger& dialog);

			void				_LoadNotNow();
			void				_SaveNotNow();
			void				_SetStatus(const BString& text);
			void				_UpdateSearchIcon();

private:
			Model				fModel;
			StoreCatalog		fCatalog;
			PackageInfoListenerRef
								fPackageListener;
			ModelListenerRef	fModelListener;

			BAppearanceKit::BChromeMenuBar*
								fMenuBar;
			BAppearanceKit::BChromeView*
								fBottomBar;
			BAppearanceKit::BToolButton*
								fDiscoverButton;
			BAppearanceKit::BToolButton*
								fCategoriesButton;
			BAppearanceKit::BToolButton*
								fInstalledButton;
			BAppearanceKit::BToolButton*
								fUpdatesButton;
			BAppearanceKit::BTextField*
								fSearchField;

			BCardLayout*		fPages;
			DiscoverPage*		fDiscover;
			CategoriesPage*		fCategories;
			CategoryPage*		fCategory;
			SearchPage*			fSearch;
			AppPage*			fAppPage;
			BScrollView*		fAppScroll;
			BButton*			fAppBack;
			InstalledPage*		fInstalled;
			UpdatesPage*		fUpdates;
			page				fPage;
			page				fPageBeforeApp;
			std::vector<AppVisit>
								fVisits;
				// the way back from the app shown: the apps before it, the
				// last one first; then fPageBeforeApp

			BLocker				fCoordinatorLock;
			QueuedCoordinator	fRunning;
			std::deque<QueuedCoordinator>
								fQueue;
			bool				fQuitWhenIdle;
			bool				fBulkLoadDone;
			bool				fLoadError;
				// the last load missed some app data: the hint says so
				// whenever no job has a state of its own
			int32				fChangePending;
			uint32				fPendingChanges;

			// The engine's news, taken by the window after each message it
			// handles (_TakeEngineNews()); one message at most wakes it, and
			// no thread waits on the window's port to send it.
			BLocker				fNewsLock;
			std::deque<std::pair<BString, BMessage> >
								fCoordinatorStates;
				// the latest state of each coordinator, by identifier
			std::vector<std::pair<BMessage, BitmapHolderRef> >
								fCachedScreenshots;
				// the coordinate, archived, and its picture decoded on the
				// engine's thread
			InstallPlanMap		fNewPlans;
			bool				fPlansArrived;
			bool				fUrgentPlansDone;
			int32				fWakePosted;
			std::deque<BMessage>
								fLocalMessages;
				// what the window sends itself, handled the same way
			uint32				fStalePages;
				// the pages to build again before they are shown
			int32				fColumns;
			BMessageRunner*		fRebuildRunner;
			std::set<BString>	fRequestedScreenshots;
			std::set<BString>	fRefetchedScreenshots;
				// cached files that were not a picture, downloaded once more
			std::map<BString, ScreenshotCoordinate>
								fScreenshotJobs;
				// the screenshot each fetching job is for, by the job's
				// identifier: one that fails marks the picture missing
			std::set<BString>	fRequestedDetails;
			std::set<BString>	fNotNow;
			BMessenger			fSignInWindow;
			BMessenger			fReviewWindow;
			BMessenger			fReportWindow;
			BMessenger			fAccountWindow;
			BMessenger			fTermsWindow;
			BMessage			fAfterSignIn;
				// what the person was doing; what 0 is nothing
			InstallPlanner*		fPlanner;
			bool				fPlansFresh;
				// the plans of the updates are of what is installed now
			bool				fUpdateAllWaits;
				// Update all was asked for before those plans were there
			bool				fUpdateAllAsks;
				// its question is on the screen
			BString				fStatus;
};


#endif // STORE_WINDOW_H
