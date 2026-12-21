/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_WINDOW_H
#define STORE_WINDOW_H


#include <Locker.h>
#include <SupportDefs.h>
#include <Window.h>

#include <deque>
#include <set>

#include "Model.h"
#include "PackageInfoListener.h"
#include "ProcessCoordinator.h"
#include "StoreCatalog.h"


class AppPage;
class BCardLayout;
class BMessageRunner;
class BScrollView;
class CategoriesPage;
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
class StoreWindow : public BWindow, public ProcessCoordinatorListener {
public:
								StoreWindow(bool firstRun);
	virtual						~StoreWindow();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				DispatchMessage(BMessage* message, BHandler* handler);
	virtual	void				Show();

	// ProcessCoordinatorListener
	virtual	void				CoordinatorChanged(
									ProcessCoordinatorState& coordinatorState);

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
		PAGE_UPDATES
	};

	struct QueuedCoordinator {
		ProcessCoordinator*	coordinator;
		BString				packageName;
			// set for an install, an update and a removal
	};

			BView*				_BuildBottomBar();
			BMenuBar*			_BuildMenuBar();
			BBitmap*			_BarIcon(int32 which, float side);

			void				_InitPreferredLanguage();
			void				_StartBulkLoad(bool force);
			void				_AddProcessCoordinator(ProcessCoordinator* coordinator,
									const BString& packageName = BString());
			void				_HandleCoordinatorChanged(BMessage* message);
			bool				_FinishCoordinator(ProcessCoordinatorState& state);
			void				_StopProcessCoordinators();
			bool				_IsQueued(const BString& packageName);

			void				_ShowPage(page which);
			void				_ShowApp(const BString& packageName);
			void				_RebuildAll();
			void				_ScheduleRebuild();
			void				_UpdateCount();
			void				_FetchScreenshots(
									const std::vector<ScreenshotCoordinate>& wanted);
			void				_PopulateDetails(const PackageInfoRef& package);

			void				_Install(const BString& name, const BString& depot);
			void				_Update(const BString& name);
			void				_SwitchToR5(const BString& name);
			void				_Remove(const BString& name);
			void				_Open(const BString& name);
			void				_Stop(const BString& name);
			void				_ShowInTracker(const BString& name);

			void				_LoadNotNow();
			void				_SaveNotNow();
			void				_SetStatus(const BString& text);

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
			SearchPage*			fSearch;
			AppPage*			fAppPage;
			BScrollView*		fAppScroll;
			InstalledPage*		fInstalled;
			UpdatesPage*		fUpdates;
			page				fPage;
			page				fPageBeforeApp;

			BLocker				fCoordinatorLock;
			QueuedCoordinator	fRunning;
			std::deque<QueuedCoordinator>
								fQueue;
			bool				fQuitWhenIdle;
			bool				fBulkLoadDone;
			int32				fChangePending;
			uint32				fPendingChanges;
			BMessageRunner*		fRebuildRunner;
			std::set<BString>	fRequestedScreenshots;
			std::set<BString>	fRequestedDetails;
			std::set<BString>	fNotNow;
			BString				fStatus;
};


#endif // STORE_WINDOW_H
