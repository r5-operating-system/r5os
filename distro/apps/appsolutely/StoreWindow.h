/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_WINDOW_H
#define STORE_WINDOW_H


#include <Locker.h>
#include <SupportDefs.h>
#include <Window.h>

#include <queue>

#include "Model.h"
#include "PackageInfoListener.h"
#include "ProcessCoordinator.h"


class BButton;
class BOutlineListView;
class BStringView;
class StoreAppItem;


/*!	Round 1 of Appsolutely (docs/design/APPSOLUTELY.md): a plain window that
	lists the apps per source, R5's first, and installs or removes one. The
	face of the design comes in the next round.
*/
class StoreWindow : public BWindow, public ProcessCoordinatorListener {
public:
								StoreWindow(bool firstRun);
	virtual						~StoreWindow();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

	// ProcessCoordinatorListener
	virtual	void				CoordinatorChanged(
									ProcessCoordinatorState& coordinatorState);

			void				PackagesChanged();

private:
			void				_InitPreferredLanguage();
			void				_StartBulkLoad(bool force);
			void				_AddProcessCoordinator(ProcessCoordinator* coordinator);
			void				_HandleCoordinatorChanged(BMessage* message);
			bool				_FinishCoordinator(ProcessCoordinatorState& state);
			void				_StopProcessCoordinators();

			void				_RebuildList();
			StoreAppItem*		_SelectedApp() const;
			void				_UpdateButtons();
			void				_Install();
			void				_Remove();
			void				_SetStatus(const BString& text);

private:
			Model				fModel;
			PackageInfoListenerRef
								fPackageListener;

			BOutlineListView*	fListView;
			BButton*			fInstallButton;
			BButton*			fRemoveButton;
			BButton*			fRefreshButton;
			BStringView*		fStatusView;

			BLocker				fCoordinatorLock;
			ProcessCoordinator*	fCoordinator;
			std::queue<ProcessCoordinator*>
								fCoordinatorQueue;
			bool				fQuitWhenIdle;
			bool				fBulkLoadDone;
			int32				fRebuildPending;
};


#endif // STORE_WINDOW_H
