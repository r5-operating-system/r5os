/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RoutingView.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <ScrollView.h>
#include <StringView.h>
#include <Window.h>

#include "DormantNodeWindow.h"
#include "MediaRoutingView.h"
#include "RouteAppNodeManager.h"
#include "RouteWindow.h"
#include "observe.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Routing page"


__USE_CORTEX_NAMESPACE


static const uint32 kMsgShowAll = 'rtSa';
static const uint32 kMsgAddOns = 'rtAo';
static const uint32 kMsgTidyUp = 'rtTu';
static const uint32 kMsgApply = 'rtAp';

// Graph changes come in bursts; the saved changes are put back once the
// burst is over.
static const bigtime_t kApplyDelay = 500000;


namespace {


// Two of Cortex's messages go to the window, where Cortex's RouteWindow
// handles them; in Media the page does: the add-ons palette asks to be
// closed (RouteWindow::M_TOGGLE_DORMANT_NODE_WINDOW), and the routing view
// reports an error (MediaRoutingView::M_SHOW_ERROR_MESSAGE, "Could not
// connect" and the reason), which the window would drop.
class PaletteFilter : public BMessageFilter {
public:
	PaletteFilter(BHandler* page)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
		fPage(page)
	{
	}

	virtual filter_result Filter(BMessage* message, BHandler** _target)
	{
		if (message->what == RouteWindow::M_TOGGLE_DORMANT_NODE_WINDOW
			|| message->what == MediaRoutingView::M_SHOW_ERROR_MESSAGE) {
			*_target = fPage;
		}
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
	fApplyRunner(NULL),
	fShown(false)
{
	fStore.Load();
	fOpenStore.SetTo(fStore);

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
	fShowAllBox->SetValue(fStore.ShowAll() ? B_CONTROL_ON : B_CONTROL_OFF);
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
	delete fApplyRunner;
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

	// Media puts the person's routing back when it starts.
	if (BMediaRoster::IsRunning())
		_Build();
	else
		_TearDown();
}


void
RoutingView::DetachedFromWindow()
{
	// The window closes: the place of the boxes is kept. The routing view
	// still has its window and its node manager here.
	_ClosePalette();
	_SaveViewState();
	if (fManager != NULL)
		remove_observer(this, fManager);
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
		case MediaRoutingView::M_ROUTING_CHANGED:
		{
			if (fManager == NULL)
				break;
			RoutingPatch patch;
			bool connected;
			if (RoutingStore::PatchFor(fManager, message, patch, connected)
					!= B_OK) {
				break;
			}
			if (connected)
				fStore.Connected(patch);
			else
				fStore.Disconnected(patch);
			fStore.Save();
			break;
		}
		case MediaRoutingView::M_ROUTING_NODE_CHANGED:
			fStore.NodeChanged(message);
			fStore.Save();
			break;

		// from the node manager (add_observer()): a program or a device
		// came, or something was connected; a saved change may be due
		case B_MEDIA_NODE_CREATED:
		case B_MEDIA_CONNECTION_MADE:
			_ScheduleApply();
			break;

		case kMsgApply:
			delete fApplyRunner;
			fApplyRunner = NULL;
			fStore.Apply(fManager);
			break;

		case kMsgShowAll:
			_SetShowAll(fShowAllBox->Value() == B_CONTROL_ON);
			fStore.Save();
			break;
		case kMsgAddOns:
		case RouteWindow::M_TOGGLE_DORMANT_NODE_WINDOW:
			_TogglePalette();
			break;
		case MediaRoutingView::M_SHOW_ERROR_MESSAGE:
		{
			const char* text;
			if (message->FindString("text", &text) != B_OK)
				break;
			BAlert* alert = new BAlert(B_TRANSLATE("Routing"), text,
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
				B_WARNING_ALERT);
			// Escape presses OK, as in Haiku's apps (the window flag
			// B_CLOSE_ON_ESCAPE did not close it in QEMU).
			alert->SetShortcut(0, B_ESCAPE);
			alert->Go(NULL);
			break;
		}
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
	_SaveViewState();
}


void
RoutingView::MediaServicesChanged(bool running)
{
	// The nodes and connections of the node manager are gone with the
	// server; a new one reads them again and the saved changes come back.
	_TearDown();
	if (running)
		_Build();
}


void
RoutingView::Revert()
{
	_MoveTo(fOpenStore);
	_SetShowAll(fOpenStore.ShowAll());
	fStore.Save();
}


void
RoutingView::Defaults()
{
	// The factory setup: none of the person's changes, audio only.
	RoutingStore none;
	_MoveTo(none);
	_SetShowAll(false);
	fStore.Save();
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
	fRoutingView->setEmbedded(BMessenger(this));
	fRoutingView->setShowAll(fStore.ShowAll());
	fRoutingView->SetExplicitMinSize(BSize(100, 100));
	fRoutingView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		B_SIZE_UNLIMITED));
	fScrollView = new BScrollView("routingScroll", fRoutingView, 0, true,
		true, B_FANCY_BORDER);

	// IsHidden(fStatusGroup): the group's own state. Plain IsHidden() is
	// also true while the page itself is hidden (another page is shown, or
	// the window is not on screen yet), and the group would stay.
	if (!fStatusGroup->IsHidden(fStatusGroup))
		fStatusGroup->Hide();
	fHolder->GroupLayout()->AddView(0, fScrollView, 1.0f);

	// The routing view tidied the boxes when it was attached; the places
	// the person left them in come back.
	if (!fStore.ViewState().IsEmpty()) {
		BMessage state(fStore.ViewState());
		fRoutingView->importState(&state);
	}
	if (fShown)
		fRoutingView->addShortcuts();

	add_observer(this, fManager);
	fShowAllBox->SetEnabled(true);
	fAddOnsButton->SetEnabled(true);
	fTidyUpButton->SetEnabled(true);

	if (!fStore.IsEmpty())
		_ScheduleApply();
}


void
RoutingView::_TearDown()
{
	delete fApplyRunner;
	fApplyRunner = NULL;
	_ClosePalette();

	if (fRoutingView != NULL) {
		_SaveViewState();
		fRoutingView->removeShortcuts();
		remove_observer(this, fManager);
		fScrollView->RemoveSelf();
		delete fScrollView;
		fScrollView = NULL;
		fRoutingView = NULL;
	}
	_ReleaseManager();

	if (fStatusGroup->IsHidden(fStatusGroup))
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
RoutingView::_SaveViewState()
{
	if (fRoutingView == NULL || fRoutingView->Window() == NULL)
		return;
	BMessage state;
	if (fRoutingView->exportState(&state) != B_OK)
		return;
	fStore.SetViewState(state);
	fStore.Save();
}


void
RoutingView::_ScheduleApply()
{
	if (fManager == NULL || fStore.IsEmpty())
		return;
	delete fApplyRunner;
	BMessage apply(kMsgApply);
	fApplyRunner = new BMessageRunner(BMessenger(this), &apply, kApplyDelay,
		1);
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
	fStore.SetShowAll(showAll);
	fShowAllBox->SetValue(showAll ? B_CONTROL_ON : B_CONTROL_OFF);
	if (fRoutingView != NULL)
		fRoutingView->setShowAll(showAll);
}


void
RoutingView::_MoveTo(const RoutingStore& target)
{
	fStore.MoveTo(target, fManager);
}
