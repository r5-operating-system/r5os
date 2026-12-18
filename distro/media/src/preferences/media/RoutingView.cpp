/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RoutingView.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <MessageFilter.h>
#include <ScrollView.h>
#include <StringView.h>
#include <Window.h>

#include "DormantNodeWindow.h"
#include "MediaRoutingView.h"
#include "RouteAppNodeManager.h"
#include "RouteWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Routing page"


__USE_CORTEX_NAMESPACE


static const uint32 kMsgShowAll = 'rtSa';
static const uint32 kMsgAddOns = 'rtAo';
static const uint32 kMsgTidyUp = 'rtTu';


namespace {


// Cortex's add-ons palette tells its parent window to close it
// (RouteWindow::M_TOGGLE_DORMANT_NODE_WINDOW); in Media that is the page.
class PaletteFilter : public BMessageFilter {
public:
	PaletteFilter(BHandler* page)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE,
			RouteWindow::M_TOGGLE_DORMANT_NODE_WINDOW),
		fPage(page)
	{
	}

	virtual filter_result Filter(BMessage* message, BHandler** _target)
	{
		*_target = fPage;
		return B_DISPATCH_MESSAGE;
	}

private:
	BHandler*	fPage;
};


}	// namespace


RoutingView::RoutingView()
	:
	MediaPage("routing"),
	fManager(NULL),
	fRoutingView(NULL),
	fScrollView(NULL),
	fPalette(NULL),
	fPaletteFilter(NULL),
	fShown(false)
{
	fHolder = new BGroupView("routingHolder", B_VERTICAL, 0);
	fStatus = new BStringView("status",
		B_TRANSLATE("The media server is not running."));
	fStatus->SetAlignment(B_ALIGN_CENTER);
	// Shown instead of the routing view while the server is not running.
	fStatusGroup = new BGroupView("statusGroup", B_VERTICAL, 0);
	BLayoutBuilder::Group<>(fStatusGroup)
		.AddGlue()
		.Add(fStatus)
		.AddGlue();
	BLayoutBuilder::Group<>(fHolder)
		.Add(fStatusGroup);

	BStringView* hint = new BStringView("hint",
		B_TRANSLATE("Drag from an output to an input to connect. "
			"Right-click a cable to disconnect."));
	// A longer translation is cut off, not made wider than the window.
	hint->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	hint->SetTruncation(B_TRUNCATE_END);

	fShowAllBox = new BCheckBox("showAll", B_TRANSLATE("Show All"),
		new BMessage(kMsgShowAll));
	fAddOnsButton = new BButton("addOns",
		B_TRANSLATE("Add-ons" B_UTF8_ELLIPSIS), new BMessage(kMsgAddOns));
	fTidyUpButton = new BButton("tidyUp", B_TRANSLATE("Tidy Up"),
		new BMessage(kMsgTidyUp));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.Add(fHolder, 1.0f)
		.Add(hint)
		.AddGroup(B_HORIZONTAL)
			.Add(fShowAllBox)
			.AddGlue()
			.Add(fAddOnsButton)
			.Add(fTidyUpButton)
		.End();
}


RoutingView::~RoutingView()
{
	_ReleaseManager();
}


void
RoutingView::AttachedToWindow()
{
	MediaPage::AttachedToWindow();
	fShowAllBox->SetTarget(this);
	fAddOnsButton->SetTarget(this);
	fTidyUpButton->SetTarget(this);

	fPaletteFilter = new PaletteFilter(this);
	Window()->AddCommonFilter(fPaletteFilter);

	if (BMediaRoster::IsRunning())
		_Build();
	else
		_TearDown();
}


void
RoutingView::DetachedFromWindow()
{
	_ClosePalette();
	if (fPaletteFilter != NULL) {
		Window()->RemoveCommonFilter(fPaletteFilter);
		delete fPaletteFilter;
		fPaletteFilter = NULL;
	}
	MediaPage::DetachedFromWindow();
}


void
RoutingView::AllDetached()
{
	// The routing view has let go of the node manager now.
	_ReleaseManager();
	MediaPage::AllDetached();
}


void
RoutingView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgShowAll:
			_SetShowAll(fShowAllBox->Value() == B_CONTROL_ON);
			break;
		case kMsgAddOns:
		case RouteWindow::M_TOGGLE_DORMANT_NODE_WINDOW:
			_TogglePalette();
			break;
		case kMsgTidyUp:
			if (fRoutingView != NULL) {
				BMessenger(fRoutingView).SendMessage(
					MediaRoutingView::M_CLEANUP_REQUESTED);
			}
			break;

		default:
			MediaPage::MessageReceived(message);
			break;
	}
}


void
RoutingView::Shown()
{
	fShown = true;
	if (fRoutingView != NULL)
		fRoutingView->addShortcuts();
}


void
RoutingView::Hidden()
{
	fShown = false;
	if (fRoutingView != NULL)
		fRoutingView->removeShortcuts();
	_ClosePalette();
}


void
RoutingView::MediaServicesChanged(bool running)
{
	// The nodes and connections of the node manager are gone with the
	// server; a new one reads them again.
	_TearDown();
	if (running)
		_Build();
}


void
RoutingView::Revert()
{
	// The page opens with Show All off; connections are not kept (#5691).
	_SetShowAll(false);
}


void
RoutingView::Defaults()
{
	// The factory setup: audio only.
	_SetShowAll(false);
}


void
RoutingView::_Build()
{
	if (fRoutingView != NULL)
		return;

	// With Cortex's add-on host, as Cortex: a node from the add-ons
	// palette runs there and stays when Media quits.
	fManager = new RouteAppNodeManager(true);
	fRoutingView = new MediaRoutingView(fManager, BRect(0, 0, 199, 149),
		"routingView");
	fRoutingView->setEmbedded();
	fRoutingView->setShowAll(fShowAllBox->Value() == B_CONTROL_ON);
	fRoutingView->SetExplicitMinSize(BSize(100, 100));
	fRoutingView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		B_SIZE_UNLIMITED));
	fScrollView = new BScrollView("routingScroll", fRoutingView, 0, true,
		true, B_FANCY_BORDER);

	if (!fStatusGroup->IsHidden())
		fStatusGroup->Hide();
	fHolder->GroupLayout()->AddView(0, fScrollView, 1.0f);

	if (fShown)
		fRoutingView->addShortcuts();

	fShowAllBox->SetEnabled(true);
	fAddOnsButton->SetEnabled(true);
	fTidyUpButton->SetEnabled(true);
}


void
RoutingView::_TearDown()
{
	_ClosePalette();

	if (fRoutingView != NULL) {
		fRoutingView->removeShortcuts();
		fScrollView->RemoveSelf();
		delete fScrollView;
		fScrollView = NULL;
		fRoutingView = NULL;
	}
	_ReleaseManager();

	if (fStatusGroup->IsHidden())
		fStatusGroup->Show();
	fShowAllBox->SetEnabled(false);
	fAddOnsButton->SetEnabled(false);
	fTidyUpButton->SetEnabled(false);
}


void
RoutingView::_ReleaseManager()
{
	if (fManager == NULL)
		return;
	// The node manager is a looper that quits when its last user lets go
	// (IObservable), as in Cortex's RouteApp.
	fManager->release();
	fManager = NULL;
}


void
RoutingView::_TogglePalette()
{
	if (fPalette != NULL) {
		_ClosePalette();
		return;
	}
	if (fRoutingView == NULL)
		return;
	fPalette = new DormantNodeWindow(Window());
	fPalette->Show();
}


void
RoutingView::_ClosePalette()
{
	if (fPalette == NULL)
		return;
	// DormantNodeWindow::QuitRequested() only asks its parent; Quit()
	// closes it.
	if (fPalette->Lock())
		fPalette->Quit();
	fPalette = NULL;
}


void
RoutingView::_SetShowAll(bool showAll)
{
	fShowAllBox->SetValue(showAll ? B_CONTROL_ON : B_CONTROL_OFF);
	if (fRoutingView != NULL)
		fRoutingView->setShowAll(showAll);
}
