/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media's Routing page (issue #5680, step 2): Cortex's routing view
 * (MediaRoutingView, BSD-3-Clause, Eric Moon) in the page frame. A box per
 * program and device, drag from an output to an input to connect,
 * right-click a cable to disconnect, Tidy Up, and Cortex's add-ons palette.
 * Shown by default: audio programs and devices; Show All shows the rest.
 * The person's own changes are kept (RoutingStore) and put back while
 * Media runs.
 */
#ifndef ROUTING_VIEW_H
#define ROUTING_VIEW_H


#include "MediaPage.h"
#include "RoutingStore.h"


class BButton;
class BCheckBox;
class BGroupView;
class BMessageFilter;
class BMessageRunner;
class BScrollView;
class BStringView;
class BWindow;

__BEGIN_CORTEX_NAMESPACE
class MediaRoutingView;
class RouteAppNodeManager;
__END_CORTEX_NAMESPACE


class RoutingView : public MediaPage {
public:
								RoutingView();
	virtual						~RoutingView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				AllDetached();
	virtual	void				MessageReceived(BMessage* message);

	virtual	void				Shown();
	virtual	void				Hidden();
	virtual	void				MediaServicesChanged(bool running);

	virtual	bool				CanRevert() const { return true; }
	virtual	void				Revert();
	virtual	bool				HasDefaults() const { return true; }
	virtual	void				Defaults();

private:
			void				_Build();
			void				_TearDown();
			void				_ReleaseManager();
			void				_SaveViewState();
			void				_ScheduleApply();
			void				_TogglePalette();
			void				_ClosePalette();
			void				_SetShowAll(bool showAll);
			void				_MoveTo(const RoutingStore& target);

			CORTEX_NAMESPACE::RouteAppNodeManager* fManager;
			CORTEX_NAMESPACE::MediaRoutingView* fRoutingView;
			BScrollView*		fScrollView;
			BGroupView*			fHolder;
			BGroupView*			fStatusGroup;
			BStringView*		fStatus;
			BCheckBox*			fShowAllBox;
			BButton*			fAddOnsButton;
			BButton*			fTidyUpButton;
			BWindow*			fPalette;
			BMessageFilter*		fPaletteFilter;
			BMessageRunner*		fApplyRunner;
			RoutingStore		fStore;
			RoutingStore		fOpenStore;
			bool				fShown;
};


#endif	// ROUTING_VIEW_H
