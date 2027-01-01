/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StoreWindow.h"

#include <Alert.h>
#include <Application.h>
#include <AutoLocker.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <MessageRunner.h>
#include <OS.h>
#include <Messenger.h>
#include <Path.h>
#include <Resources.h>
#include <Roster.h>
#include <ScrollBar.h>
#include <Screen.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>
#include <StringFormat.h>
#include <TextView.h>

#include <AboutPanel.h>
#include <ChromeView.h>
#include <R5Icons.h>
#include <TextField.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>
#include <vector>

#include "AppListView.h"
#include "AppPage.h"
#include "DepotInfo.h"
#include "HaikuDepotConstants.h"
#include "Language.h"
#include "LocaleUtils.h"
#include "Logger.h"
#include "OpenPackageProcess.h"
#include "PackageAction.h"
#include "PackageLocalInfo.h"
#include "PackageLocalizedText.h"
#include "PackageManager.h"
#include "PackageUtils.h"
#include "ProcessCoordinatorFactory.h"
#include "ReviewAccount.h"
#include "ReviewServer.h"
#include "ReviewWindows.h"
#include "ScrollableGroupView.h"
#include "ServerSettings.h"
#include "StoreMessages.h"
#include "StorePages.h"
#include "StoreViews.h"
#include "WebAppInterface.h"
#include "support.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StoreWindow"


static const char* const kKeyErrorStatus = "errorStatus";
static const char* const kKeyCacheStatus = "r5:cacheStatus";
static const char* const kSettingsFolder = "Appsolutely";
static const char* const kNotNowFile = "not_now";

// Haiku's Repositories program opens Settings › Software update ›
// Repositories (S5, L26).
static const char* const kRepositoriesSignature = "application/x-vnd.Haiku-Repositories";
static const char* const kTrackerSignature = "application/x-vnd.Be-TRAK";


static const int32 kIconInstalledTab = 600;
static const bigtime_t kRebuildDelay = 400000;
static const size_t kWaitingScreenshots = 32;
	// more than any page shows at once

enum {
	kMsgEngineNews			= 'stne',
	kMsgRebuild				= 'strb',
	kMsgActionDone			= 'stad',
	kMsgAbout				= 'stab',
	kMsgOwnReview			= 'stor',
	kMsgRemoveReview		= 'strr',
	kMsgReviewRemoved		= 'strd',
	kMsgAccountKnown		= 'stak',
	kMsgUpdateAllAnswer		= 'stua'
};

enum {
	kIconDiscover = 0,
	kIconCategories,
	kIconInstalled,
	kIconUpdates
};


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static bool
modern_look()
{
	if (be_control_look == NULL)
		return false;
	float left = 0, top = 0, right = 0, bottom = 0;
	be_control_look->GetBackgroundInsets(BControlLook::B_MENU_BAR_BACKGROUND, 0,
		left, top, right, bottom);
	return left > 6;
}


/*!	Hands the model's package changes to the window, with what changed. */
class StorePackageListener : public PackageInfoListener {
public:
	StorePackageListener(StoreWindow* window)
		:
		fWindow(window)
	{
	}

	virtual void PackagesChanged(const PackageChangeEvents& events)
	{
		uint32 changes = 0;
		for (int32 i = 0; i < events.CountEvents(); i++)
			changes |= events.EventAtIndex(i).Changes();
		fWindow->PackagesChanged(changes);
	}

private:
	StoreWindow*	fWindow;
};


/*!	Hands the model's other news (a screenshot that arrived, new icons or
	categories) to the window.
*/
class StoreModelListener : public ModelListener {
public:
	StoreModelListener(StoreWindow* window)
		:
		fWindow(window)
	{
	}

	virtual void SelectedPackageChanged() {}
	virtual void AuthorizationChanged() {}
	virtual void PackageFilterChanged() {}
	virtual void PackageListViewModeChanged() {}
	virtual void CanNicknamePasswordAuthenticateChanged() {}

	virtual void CategoryListChanged()
	{
		fWindow->PackagesChanged(PKG_CHANGED_CLASSIFICATION);
	}

	virtual void IconsChanged()
	{
		fWindow->PackagesChanged(PKG_CHANGED_CLASSIFICATION);
	}

	virtual void ScreenshotCached(const ScreenshotCoordinate& coordinate)
	{
		fWindow->ScreenshotCached(coordinate);
	}

private:
	StoreWindow*	fWindow;
};


/*!	The page that scrolls as a whole: a ScrollableGroupView (Haiku's,
	HaikuDepot) in a BScrollView. Only the page scrolls; the bars stay
	(L21), and a page taller than the window never makes the window taller
	(ScrollableGroupView's least height is 80). With \a fill the page takes
	the whole height when it is lower than the window (a page with a list
	of its own at the bottom).
*/
static BScrollView*
scrolling_page(const char* name, BView* page, bool fill = false)
{
	ScrollableGroupView* holder = dynamic_cast<ScrollableGroupView*>(page);
	if (holder == NULL) {
		holder = new ScrollableGroupView();
		if (fill) {
			// the glue that keeps a short page at the top goes
			delete holder->GroupLayout()->RemoveItem(static_cast<int32>(0));
			holder->GroupLayout()->AddView(page, 1.0f);
		} else
			holder->GroupLayout()->AddView(0, page);
	}
	return new BScrollView(name, holder, 0, false, true, B_NO_BORDER);
}


/*!	The rows of every list draw what runs again (StoreCatalog::BusyLabel()). */
static void
invalidate_app_lists(BView* view)
{
	if (dynamic_cast<AppListView*>(view) != NULL)
		view->Invalidate();
	for (int32 i = 0; i < view->CountChildren(); i++)
		invalidate_app_lists(view->ChildAt(i));
}


StoreWindow::StoreWindow(bool firstRun)
	:
	BWindow(BRect(60, 60, 60 + 1100, 60 + 720), B_TRANSLATE_SYSTEM_NAME("Appsolutely"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS),
	fPage(PAGE_DISCOVER),
	fPageBeforeApp(PAGE_DISCOVER),
	fCoordinatorLock("coordinators"),
	fQuitWhenIdle(false),
	fBulkLoadDone(false),
	fLoadError(false),
	fChangePending(0),
	fPendingChanges(0),
	fNewsLock("engine news"),
	fPlansArrived(false),
	fUrgentPlansDone(false),
	fWakePosted(0),
	fStalePages(0),
	fColumns(0),
	fRebuildRunner(NULL),
	fPlanner(NULL),
	fPlansFresh(false),
	fUpdateAllWaits(false),
	fUpdateAllAsks(false)
{
	fRunning.coordinator = NULL;
	fRunning.stopping = false;

	_InitPreferredLanguage();
	_LoadNotNow();

	fPlanner = new InstallPlanner(this);
	fPlanner->Run();

	float u = unit();
	ResizeTo(roundf(1100 * u), roundf(720 * u));

	fDiscover = new DiscoverPage(&fModel, &fCatalog);
	fCategories = new CategoriesPage(&fModel, &fCatalog);
	fCategory = new CategoryPage(&fModel, &fCatalog);
	fSearch = new SearchPage(&fModel, &fCatalog);
	fAppPage = new AppPage(&fModel, &fCatalog);
	fInstalled = new InstalledPage(&fModel, &fCatalog);
	fUpdates = new UpdatesPage(&fModel, &fCatalog);

	fAppScroll = scrolling_page("app scroll", fAppPage);

	// The way back, as on a category's page: the same button at the same
	// place, over the page, which scrolls under it.
	fAppBack = new BButton("back", "", new BMessage(MSG_STORE_BACK));
	r5_button_set_glyph(fAppBack, R5_GLYPH_BACK);
	BGroupView* appView = new BGroupView("app", B_VERTICAL, 0);
	BLayoutBuilder::Group<>(appView)
		.AddGroup(B_HORIZONTAL, 0)
			.SetInsets(roundf(12 * u), roundf(12 * u), roundf(12 * u), roundf(10 * u))
			.Add(fAppBack)
			.AddGlue()
		.End()
		.Add(fAppScroll, 1.0f);

	BView* pages = new BView("pages", 0);
	fPages = new BCardLayout();
	pages->SetLayout(fPages);
	fPages->AddView(scrolling_page("discover scroll", fDiscover));	// PAGE_DISCOVER
	fPages->AddView(scrolling_page("categories scroll", fCategories));
																	// PAGE_CATEGORIES
	fPages->AddView(fSearch);										// PAGE_SEARCH
	fPages->AddView(appView);										// PAGE_APP
	fPages->AddView(fInstalled);									// PAGE_INSTALLED
	fPages->AddView(fUpdates);										// PAGE_UPDATES
	fPages->AddView(fCategory);										// PAGE_CATEGORY

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(_BuildMenuBar())
		.Add(pages, 1.0f)
		.Add(_BuildBottomBar());

	SetSizeLimits(roundf(860 * u), B_SIZE_UNLIMITED, roundf(560 * u), B_SIZE_UNLIMITED);

	fPackageListener = PackageInfoListenerRef(new StorePackageListener(this), true);
	fModel.AddPackageListener(fPackageListener);
	fModelListener = ModelListenerRef(new StoreModelListener(this), true);
	fModel.AddListener(fModelListener);

	_UpdateColumns();
	_ShowPage(PAGE_DISCOVER);
	_RebuildAll();
	_StartBulkLoad(firstRun);
}


StoreWindow::~StoreWindow()
{
	fPlanner->Stop();
	delete fRebuildRunner;
}


BMenuBar*
StoreWindow::_BuildMenuBar()
{
	// File, View, Help; the sources are in Settings (L26, S5).
	fMenuBar = new BAppearanceKit::BChromeMenuBar("menu");

	BMenu* file = new BMenu(B_TRANSLATE("File"));
	file->AddItem(new BMenuItem(B_TRANSLATE("Sources…"), new BMessage(MSG_STORE_SOURCES)));
	file->AddItem(new BMenuItem(B_TRANSLATE("Refresh"), new BMessage(MSG_STORE_REFRESH), 'R'));
	if (!ServerSettings::ReviewServerUrl().IsEmpty()) {
		file->AddItem(new BMenuItem(B_TRANSLATE("Account…"),
			new BMessage(MSG_STORE_ACCOUNT)));
	}
	file->AddSeparatorItem();
	file->AddItem(new BMenuItem(B_TRANSLATE("Quit"), new BMessage(B_QUIT_REQUESTED), 'Q'));
	fMenuBar->AddItem(file);

	BMenu* view = new BMenu(B_TRANSLATE("View"));
	view->AddItem(new BMenuItem(B_TRANSLATE("Discover"),
		new BMessage(MSG_STORE_PAGE_DISCOVER), '1'));
	view->AddItem(new BMenuItem(B_TRANSLATE("Categories"),
		new BMessage(MSG_STORE_PAGE_CATEGORIES), '2'));
	view->AddItem(new BMenuItem(B_TRANSLATE("Installed"),
		new BMessage(MSG_STORE_PAGE_INSTALLED), '3'));
	view->AddItem(new BMenuItem(B_TRANSLATE("Updates"),
		new BMessage(MSG_STORE_PAGE_UPDATES), '4'));
	view->AddSeparatorItem();
	view->AddItem(new BMenuItem(B_TRANSLATE("Search"), new BMessage(MSG_STORE_SEARCH), 'F'));
	fMenuBar->AddItem(view);

	BMenu* help = new BMenu(B_TRANSLATE("Help"));
	help->AddItem(new BMenuItem(B_TRANSLATE("About Appsolutely"), new BMessage(kMsgAbout)));
	fMenuBar->AddItem(help);

	return fMenuBar;
}


/*!	The bottom bar's icons, Haiku's own (L11): Magnify's loupe, the folder
	of the directory type, R5's closed package box, SoftwareUpdater's.
*/
BBitmap*
StoreWindow::_BarIcon(int32 which, float side)
{
	switch (which) {
		case kIconDiscover:
			return r5_mime_icon_bitmap("application/x-vnd.Haiku-Magnify", side);
		case kIconCategories:
			return r5_mime_icon_bitmap("application/x-vnd.Be-directory", side);
		case kIconUpdates:
			return r5_mime_icon_bitmap("application/x-vnd.Haiku-SoftwareUpdater", side);
		case kIconInstalled:
		{
			BResources* resources = be_app->AppResources();
			size_t size = 0;
			const void* data = resources != NULL
				? resources->LoadResource(B_VECTOR_ICON_TYPE, kIconInstalledTab, &size)
				: NULL;
			if (data == NULL)
				return NULL;
			return r5_vector_icon_bitmap(static_cast<const uint8*>(data), size, side);
		}
	}
	return NULL;
}


BView*
StoreWindow::_BuildBottomBar()
{
	// The bar of Doubles' bottom buttons across the window (L2): Discover
	// and Categories at the left, search in the middle, Installed and
	// Updates with its count at the right.
	float u = unit();
	float side = be_control_look->ComposeIconSize(22).Width() + 1;

	fBottomBar = new BAppearanceKit::BChromeView("bottom bar", B_HORIZONTAL, roundf(4 * u),
		BAppearanceKit::B_CHROME_EDGE_TOP);
	fBottomBar->GroupLayout()->SetInsets(roundf(8 * u), roundf(5 * u), roundf(8 * u),
		roundf(5 * u));

	struct {
		BAppearanceKit::BToolButton**	button;
		const char*						label;
		uint32							what;
		int32							icon;
	} buttons[] = {
		{ &fDiscoverButton, B_TRANSLATE("Discover"), MSG_STORE_PAGE_DISCOVER, kIconDiscover },
		{ &fCategoriesButton, B_TRANSLATE("Categories"), MSG_STORE_PAGE_CATEGORIES,
			kIconCategories },
		{ &fInstalledButton, B_TRANSLATE("Installed"), MSG_STORE_PAGE_INSTALLED,
			kIconInstalled },
		{ &fUpdatesButton, B_TRANSLATE("Updates"), MSG_STORE_PAGE_UPDATES, kIconUpdates }
	};
	for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
		BAppearanceKit::BToolButton* button = new BAppearanceKit::BToolButton(
			buttons[i].label, buttons[i].label, new BMessage(buttons[i].what));
		BBitmap* icon = _BarIcon(buttons[i].icon, side);
		if (icon != NULL) {
			button->SetIcon(icon, B_CREATE_DISABLED_ICON_BITMAPS);
			delete icon;
		}
		button->SetToggle(true);
		button->SetFilledWhenOn(true);
		*buttons[i].button = button;
	}

	fSearchField = new BAppearanceKit::BTextField("search", new BMessage(MSG_STORE_SEARCH));
	// the mockup's field: what it finds, and that typing anywhere searches
	fSearchField->SetPlaceholder(B_TRANSLATE("Search apps, or what you want to do"));
	fSearchField->SetRightHint(B_TRANSLATE("Type anywhere"));
	fSearchField->SetModificationMessage(new BMessage(MSG_STORE_SEARCH));
	// .field: padding 6 10, as high as the bar's buttons
	fSearchField->SetCompact(true);
	// the field takes all the room between the two lines (.field: flex 1)
	fSearchField->SetExplicitMinSize(BSize(roundf(260 * u), B_SIZE_UNSET));
	fSearchField->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	_UpdateSearchIcon();

	// .sepv: a thin line between the page buttons and the field
	BLayoutBuilder::Group<>(fBottomBar)
		.Add(fDiscoverButton)
		.Add(fCategoriesButton)
		.Add(new BSeparatorView(B_VERTICAL, B_PLAIN_BORDER))
		.Add(fSearchField, 1.0f)
		.Add(new BSeparatorView(B_VERTICAL, B_PLAIN_BORDER))
		.Add(fInstalledButton)
		.Add(fUpdatesButton);
	return fBottomBar;
}


void
StoreWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Glass behind the bars while the frosted effect is on; the page
		// stays opaque. Without the effect each is the panel (L1).
		BAppearanceKit::set_window_glass(this, true);
		BAppearanceKit::set_chrome_glass(fMenuBar, true);
		BAppearanceKit::set_chrome_glass(fBottomBar, true);
		// R5 Modern: round window corners (L12)
		if (modern_look())
			BAppearanceKit::set_window_corner_radius(this, roundf(18 * unit()));
		Unlock();
	}
}


bool
StoreWindow::QuitRequested()
{
	// The engine's processes hold the model; the window closes once they
	// have stopped.
	AutoLocker<BLocker> lock(&fCoordinatorLock);
	if (fRunning.coordinator != NULL) {
		fQuitWhenIdle = true;
		_SetStatus(B_TRANSLATE("Stopping…"));
		_StopProcessCoordinators();
		return false;
	}

	be_app->PostMessage(MSG_MAIN_WINDOW_CLOSED);
	return true;
}


void
StoreWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	_DispatchMessage(message, handler);
	// the field's magnifier is drawn in the theme's colours
	if (message->what == B_COLORS_UPDATED) {
		_UpdateSearchIcon();
		fCategory->UpdateColors();
		r5_button_set_glyph(fAppBack, R5_GLYPH_BACK);
		// the app page's labels and review lines take their colours when
		// they are made: made again in the new colours
		if (handler == this) {
			fStalePages |= 1 << PAGE_APP;
			_RebuildPage(fPage);
		}
	}
	// After every message: what the engine's threads left for the window.
	_TakeEngineNews();
}


void
StoreWindow::FrameResized(float width, float height)
{
	BWindow::FrameResized(width, height);
	_UpdateColumns();
}


void
StoreWindow::_DispatchMessage(BMessage* message, BHandler* handler)
{
	if (message->what == B_KEY_DOWN) {
		const char* bytes = NULL;
		int32 modifiers = 0;
		message->FindString("bytes", &bytes);
		message->FindInt32("modifiers", &modifiers);
		BView* focus = CurrentFocus();
		bool inText = dynamic_cast<BTextView*>(focus) != NULL;

		// Escape on an app's page goes back to where it was opened, also
		// from the search field (it keeps its text); another text field
		// keeps Escape for itself.
		bool inSearch = focus != NULL && focus == fSearchField->TextView();
		if (bytes != NULL && bytes[0] == B_ESCAPE && fPage == PAGE_APP
			&& (!inText || inSearch)) {
			_GoBack();
			return;
		}
		// and on a category's page back to the cards (the mockup's Escape)
		if (bytes != NULL && bytes[0] == B_ESCAPE && fPage == PAGE_CATEGORY
			&& (!inText || inSearch)) {
			_ShowPage(PAGE_CATEGORIES);
			return;
		}

		// Return in the search field opens the chosen or the first result.
		// The field sends its own message (the search) while the key is
		// dispatched; the open is posted after it, so the search does not
		// bring the search page back over the app (lead, 21 Dec 2026).
		if (bytes != NULL && bytes[0] == B_ENTER && inSearch) {
			BWindow::DispatchMessage(message, handler);
			PostMessage(MSG_STORE_SEARCH_OPEN);
			return;
		}

		// Typing anywhere searches (L2): a printable key outside a text
		// field goes to the search field.
		if (bytes != NULL && !inText
			&& (modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) == 0
			&& static_cast<uint8>(bytes[0]) > ' ' && bytes[0] != B_DELETE) {
			BTextView* textView = fSearchField->TextView();
			if (textView != NULL) {
				textView->MakeFocus(true);
				BWindow::DispatchMessage(message, textView);
				return;
			}
		}
	}
	BWindow::DispatchMessage(message, handler);
}


void
StoreWindow::MessageReceived(BMessage* message)
{
	BString name;
	message->FindString(STORE_KEY_NAME, &name);
	// a chip of a card (BActionCard's "be:tag"): the name of that chip
	int32 tag;
	if (message->FindInt32("be:tag", &tag) == B_OK && tag > 0)
		message->FindString(STORE_KEY_NAME, tag, &name);

	switch (message->what) {
		case kMsgEngineNews:
			// DispatchMessage() takes the news when this returns.
			atomic_set(&fWakePosted, 0);
			break;

		case MSG_BULK_LOAD_DONE:
		{
			int64 errorStatus = B_OK;
			message->FindInt64(kKeyErrorStatus, &errorStatus);
			fBulkLoadDone = true;
			fLoadError = errorStatus != B_OK;
			fStatus = "-";
				// the hint is set again even when it said nothing before
			_SetStatus("");
			_RebuildAll();
			_PlanInstalls();
			// a refresh drops the reviews the model had
			if (fPage == PAGE_APP && fCatalog.Find(fAppPage->PackageName()) != NULL) {
				_PopulateDetails(fCatalog.Find(fAppPage->PackageName())->package);
				_FetchOwnReview(fAppPage->PackageName(), false);
			}
			break;
		}

		case kMsgActionDone:
			_RebuildAll();
			_PlanInstalls();
			break;

		case MSG_PACKAGE_ACTION_DONE:
			// screenshots, ratings and the like: their changes come as
			// package changes
			break;

		case kMsgRebuild:
			delete fRebuildRunner;
			fRebuildRunner = NULL;
			_RebuildAll();
			break;

		case MSG_STORE_BACK:
			if (fPage == PAGE_APP)
				_GoBack();
			break;

		case MSG_STORE_PAGE_DISCOVER:
			_ShowPage(PAGE_DISCOVER);
			break;
		case MSG_STORE_PAGE_CATEGORIES:
			_ShowPage(PAGE_CATEGORIES);
			break;
		case MSG_STORE_PAGE_INSTALLED:
			_ShowPage(PAGE_INSTALLED);
			break;
		case MSG_STORE_PAGE_UPDATES:
			_ShowPage(PAGE_UPDATES);
			break;

		case MSG_STORE_SEARCH:
		{
			BString query(fSearchField->Text());
			query.Trim();
			fSearch->SetQuery(query);
			// the menu's Search opens the page; the field emptied when
			// another page was chosen (_ShowPage()) does not
			void* source = NULL;
			bool fromField = message->FindPointer("source", &source) == B_OK
				&& source == fSearchField;
			if (!query.IsEmpty() || (fPage != PAGE_SEARCH && !fromField))
				_ShowPage(PAGE_SEARCH);
			if (fSearchField->TextView() != NULL && !fSearchField->TextView()->IsFocus())
				fSearchField->TextView()->MakeFocus(true);
			break;
		}

		case MSG_STORE_SEARCH_OPEN:
		{
			if (fPage != PAGE_SEARCH)
				break;
			BString chosen = fSearch->ChosenResult();
			if (!chosen.IsEmpty())
				_ShowApp(chosen);
			break;
		}

		case B_REFS_RECEIVED:
			_OpenFiles(*message);
			break;

		case MSG_STORE_SHOW_APP:
			_ShowApp(name);
			break;

		case MSG_STORE_SHOW_CATEGORY:
		{
			BString code;
			if (message->FindString(STORE_KEY_CODE, &code) == B_OK)
				_ShowCategory(code);
			else
				_ShowPage(PAGE_CATEGORIES);
			break;
		}

		case MSG_STORE_SEE_ALL:
		{
			// "See all" of a rail: R5's own apps in Search, or the category
			BString code;
			if (message->GetBool("r5", false)) {
				fSearch->ShowMadeForR5();
				_ShowPage(PAGE_SEARCH);
			} else if (message->FindString(STORE_KEY_CODE, &code) == B_OK)
				_ShowCategory(code);
			break;
		}

		case MSG_STORE_WANT_SCREENSHOTS:
			// a page drew a row or a card whose picture is not here yet
			if (fPage == PAGE_DISCOVER)
				_FetchScreenshots(fDiscover->WantedScreenshots());
			_FetchScreenshots(fSearch->WantedScreenshots());
			break;

		case MSG_STORE_OTHER_VERSIONS:
			fAppPage->ShowVersions();
			break;

		case MSG_STORE_INSTALL:
		{
			BString depot;
			message->FindString(STORE_KEY_DEPOT, &depot);
			_Install(name, depot);
			break;
		}

		case MSG_STORE_UPDATE:
			_Update(name);
			break;

		case MSG_STORE_UPDATE_ALL:
			// One question for all of them, so what they remove has to be
			// known first; while installs run the last plans will do.
			if (fPlansFresh || _InstallsQueued())
				_AskUpdateAll();
			else {
				fUpdateAllWaits = true;
				_SetStatus(B_TRANSLATE("Checking the updates…"));
			}
			break;

		case kMsgUpdateAllAnswer:
		{
			fUpdateAllAsks = false;
			int32 which;
			BStringList approved;
			if (message->FindInt32("which", &which) == B_OK && which == 1
				&& message->FindStrings("approved", &approved) == B_OK) {
				_UpdateAll(approved);
			}
			break;
		}

		case MSG_STORE_SWITCH_TO_R5:
			_SwitchToR5(name);
			break;

		case MSG_STORE_NOT_NOW:
			fNotNow.insert(name);
			_SaveNotNow();
			fUpdates->Rebuild(fNotNow);
			_UpdateCount();
			break;

		case MSG_STORE_REMOVE:
			_Remove(name);
			break;

		case MSG_STORE_OPEN:
			_Open(name);
			break;

		case MSG_STORE_STOP:
			_Stop(name);
			break;

		case MSG_STORE_SHOW_IN_TRACKER:
			_ShowInTracker(name);
			break;

		case MSG_STORE_SOURCES:
			be_roster->Launch(kRepositoriesSignature);
			break;

		case MSG_STORE_REFRESH:
			// what did not come before (no network) is asked for again
			fRequestedScreenshots.clear();
			fRefetchedScreenshots.clear();
			fRequestedDetails.clear();
			fCatalog.ForgetMissingPictures();
			_StartBulkLoad(true);
			break;

		case MSG_STORE_WRITE_REVIEW:
			// first what the server has now: it can be written elsewhere
			_FetchOwnReview(name, true);
			break;

		case kMsgOwnReview:
			_HandleOwnReview(message);
			break;

		case MSG_STORE_REVIEW_CHANGED:
		{
			const StoreApp* app = fCatalog.Find(name);
			if (app != NULL)
				_FetchReviews(app->package);
			_FetchOwnReview(name, false);
			break;
		}

		case MSG_STORE_REMOVE_REVIEW:
		{
			BMessage* confirmed = new BMessage(kMsgRemoveReview);
			confirmed->AddString(STORE_KEY_NAME, name);
			confirmed->AddString(STORE_KEY_CODE, fAppPage->OwnReview().GetString("code", ""));
			BAlert* alert = new BAlert(B_TRANSLATE("Remove review"),
				B_TRANSLATE("Remove your review?"), B_TRANSLATE("Cancel"),
				B_TRANSLATE("Remove"), NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			alert->Go(new BInvoker(confirmed, this));
			break;
		}

		case kMsgRemoveReview:
		{
			if (message->GetInt32("which", 0) != 1)
				break;
			ReviewCall call("user-rating/remove-user-rating");
			call.signedIn = true;
			call.request.AddString("code", message->GetString(STORE_KEY_CODE, ""));
			BMessage answer(kMsgReviewRemoved);
			answer.AddString(STORE_KEY_NAME, name);
			ReviewServer::Start(call, this, answer);
			break;
		}

		case kMsgReviewRemoved:
		{
			int32 code = message->GetInt32("code", 0);
			if (message->GetInt32("status", B_ERROR) != B_OK
				|| (code != 0 && code != ERROR_CODE_OBJECTNOTFOUND)) {
				_ShowReviewError(message);
				break;
			}
			fAppPage->SetOwnReview(name, NULL);
			const StoreApp* app = fCatalog.Find(name);
			if (app != NULL)
				_FetchReviews(app->package);
			break;
		}

		case MSG_STORE_REPORT_REVIEW:
		{
			if (_ActivateDialog(fReportWindow))
				break;
			ReportWindow* window = new ReportWindow(this,
				message->GetString(STORE_KEY_CODE, ""), message->GetString("nickname", ""));
			fReportWindow = BMessenger(window);
			window->Show();
			break;
		}

		case MSG_STORE_ACCOUNT:
			_OpenAccount(false);
			break;

		case kMsgAccountKnown:
			_OpenAccount(true);
			break;

		case MSG_STORE_SIGN_IN:
			_SignIn(BMessage());
			break;

		case MSG_STORE_SIGNED_IN:
			_FetchOwnReview(fAppPage->PackageName(), false);
			if (fAfterSignIn.what != 0)
				PostMessage(&fAfterSignIn);
			fAfterSignIn = BMessage();
			break;

		case MSG_STORE_SIGNED_OUT:
		{
			fAppPage->SetOwnReview(fAppPage->PackageName(), NULL);
			// deleting the account deletes its reviews
			const StoreApp* app = fCatalog.Find(fAppPage->PackageName());
			if (app != NULL)
				_FetchReviews(app->package);
			break;
		}

		case MSG_STORE_SHOW_TERMS:
		{
			if (_ActivateDialog(fTermsWindow))
				break;
			TermsWindow* window = new TermsWindow(this);
			fTermsWindow = BMessenger(window);
			window->Show();
			break;
		}

		case kMsgAbout:
		{
			BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
				B_TRANSLATE_SYSTEM_NAME("Appsolutely"), "application/x-vnd.R5-Appsolutely");
			about->SetDescription(B_TRANSLATE("Apps for R5, built on HaikuDepot."));
			about->Show();
			break;
		}

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


/*!	The engine's threads, and the window's own when it starts a process,
	call PackagesChanged(), ScreenshotCached() and CoordinatorChanged(), and
	the planner's calls PlansReady().
	None of them waits on the window's port: they leave the news here and
	post one message to wake the window, without waiting. A send that waits
	on a full port hung the store in its first QEMU test (21 Dec 2026): the
	window, starting the next process, waited on its own port, which the
	processes' progress had filled while the pages were built.
*/
void
StoreWindow::PackagesChanged(uint32 changes)
{
	atomic_or(reinterpret_cast<int32*>(&fPendingChanges), static_cast<int32>(changes));
	atomic_set(&fChangePending, 1);
	_WakeWindow();
}


/*!	On the thread of the process that cached the screenshot: the picture is
	decoded here, from the disk cache, so the window only hands the finished
	bitmap to the cards. In the third QEMU test (21 Dec 2026) the window read
	each one with LoadScreenshot(), which downloads it again and reports
	that download here once more: about half a second each on the window's
	thread, and the news doubled with every batch.
*/
void
StoreWindow::ScreenshotCached(const ScreenshotCoordinate& coordinate)
{
	BMessage archive;
	if (coordinate.Archive(&archive) != B_OK)
		return;
	BitmapHolderRef picture;
	status_t status
		= fModel.GetPackageScreenshotRepository()->LoadCachedScreenshot(coordinate, picture);
	if (status != B_OK || !picture.IsSet() || picture->Bitmap() == NULL) {
		// not a picture: a file cut short, which the repository removed
		// (B_IO_ERROR), is fetched once more; anything else is a
		// screenshot that did not come
		picture.Unset();
		archive.AddInt32(kKeyCacheStatus, status == B_OK ? B_IO_ERROR : status);
	}
	{
		AutoLocker<BLocker> lock(&fNewsLock);
		fCachedScreenshots.push_back(std::make_pair(archive, picture));
	}
	_WakeWindow();
}


void
StoreWindow::CoordinatorChanged(ProcessCoordinatorState& coordinatorState)
{
	BMessage state;
	if (coordinatorState.Archive(&state, true) != B_OK) {
		HDERROR("unable to archive the state of a process coordinator");
		return;
	}
	BString identifier = coordinatorState.ProcessCoordinatorIdentifier();
	{
		// Only the latest state of a coordinator counts; the last one, when
		// it has stopped running, is never replaced.
		AutoLocker<BLocker> lock(&fNewsLock);
		bool replaced = false;
		std::deque<std::pair<BString, BMessage> >::iterator it;
		for (it = fCoordinatorStates.begin(); it != fCoordinatorStates.end(); it++) {
			if (it->first == identifier) {
				it->second = state;
				replaced = true;
				break;
			}
		}
		if (!replaced)
			fCoordinatorStates.push_back(std::make_pair(identifier, state));
	}
	_WakeWindow();
}


void
StoreWindow::PlansReady(const InstallPlanMap& plans, bool urgentDone)
{
	{
		AutoLocker<BLocker> lock(&fNewsLock);
		InstallPlanMap::const_iterator it;
		for (it = plans.begin(); it != plans.end(); it++)
			fNewPlans[it->first] = it->second;
		fPlansArrived = true;
		if (urgentDone)
			fUrgentPlansDone = true;
	}
	_WakeWindow();
}


void
StoreWindow::PlansOutdated()
{
	AutoLocker<BLocker> lock(&fNewsLock);
	fNewPlans.clear();
	fPlansArrived = false;
	fUrgentPlansDone = false;
}


/*!	At most one wake-up message waits in the window's port. When the port
	is full it is not sent; the window takes the news after the message it
	handles next anyway (DispatchMessage()).
*/
void
StoreWindow::_WakeWindow()
{
	if (atomic_get_and_set(&fWakePosted, 1) == 0 && PostMessage(kMsgEngineNews) != B_OK)
		atomic_set(&fWakePosted, 0);
}


/*!	On the window's thread, after each message: the news that is there when
	it starts, as one batch (the coordinators' states in order, the
	screenshots that arrived, the package changes, and what the window sent
	itself with _PostLocal()). News that comes meanwhile waits for the next
	wake-up message, behind the input in the window's port. Taking news
	until none was left kept the window from ever returning to its port in
	the second QEMU test (21 Dec 2026): the processes report progress all
	the time, and each one that ends starts the next.
*/
void
StoreWindow::_TakeEngineNews()
{
	std::deque<std::pair<BString, BMessage> > states;
	std::vector<std::pair<BMessage, BitmapHolderRef> > screenshots;
	InstallPlanMap plans;
	bool plansArrived;
	bool urgentPlansDone;
	{
		AutoLocker<BLocker> lock(&fNewsLock);
		states.swap(fCoordinatorStates);
		screenshots.swap(fCachedScreenshots);
		plans.swap(fNewPlans);
		plansArrived = fPlansArrived;
		urgentPlansDone = fUrgentPlansDone;
		fPlansArrived = false;
		fUrgentPlansDone = false;
	}
	std::deque<BMessage> local;
	local.swap(fLocalMessages);
	bool changes = atomic_get(&fChangePending) != 0;

	if (states.empty() && screenshots.empty() && local.empty() && !changes && !plansArrived)
		return;

	// before the rest: an install that ends below asks for new plans
	if (plansArrived) {
		if (!plans.empty()) {
			fCatalog.AddPlans(plans);
			for (int32 i = 0; i < CountChildren(); i++)
				invalidate_app_lists(ChildAt(i));
			if (fPage == PAGE_APP)
				fAppPage->UpdatePlan();
		}
		if (urgentPlansDone) {
			fPlansFresh = true;
			if (fUpdateAllWaits) {
				_SetStatus("");
				_AskUpdateAll();
			}
		}
	}

	for (size_t i = 0; i < states.size(); i++) {
		// may close the window, and then does not return
		_HandleCoordinatorChanged(&states[i].second);
	}

	for (size_t i = 0; i < screenshots.size(); i++) {
		ScreenshotCoordinate coordinate(&screenshots[i].first);
		if (screenshots[i].second.IsSet()) {
			// here now: a row or a page may ask for it again once the
			// catalog has dropped it (StoreCatalog::AddPicture())
			fRequestedScreenshots.erase(coordinate.CacheFilename());
		} else {
			// A file cut short in the cache is gone now; it is downloaded
			// once more (QEMU, 22 Dec 2026: the pictures stayed away until
			// the store was started again). A second bad one is missing.
			BString key = coordinate.CacheFilename();
			if (screenshots[i].first.GetInt32(kKeyCacheStatus, B_OK) == B_IO_ERROR
				&& fRefetchedScreenshots.find(key) == fRefetchedScreenshots.end()) {
				fRefetchedScreenshots.insert(key);
				fRequestedScreenshots.erase(key);
				_FetchScreenshots(std::vector<ScreenshotCoordinate>(1, coordinate));
				continue;
			}
			_ScreenshotMissing(coordinate);
			continue;
		}
		fCatalog.AddPicture(coordinate, screenshots[i].second);
		fDiscover->ScreenshotCached(coordinate);
		fSearch->ScreenshotCached(coordinate);
		fAppPage->ScreenshotCached(coordinate);
	}

	if (changes)
		_TakePackageChanges();

	for (size_t i = 0; i < local.size(); i++)
		MessageReceived(&local[i]);

	// What came meanwhile, or what this batch left (_PostLocal()), gets
	// its own turn.
	bool more = !fLocalMessages.empty() || atomic_get(&fChangePending) != 0;
	if (!more) {
		AutoLocker<BLocker> lock(&fNewsLock);
		more = !fCoordinatorStates.empty() || !fCachedScreenshots.empty() || fPlansArrived;
	}
	if (more)
		_WakeWindow();
}


void
StoreWindow::_TakePackageChanges()
{
	atomic_set(&fChangePending, 0);
	uint32 changes = atomic_get_and_set(reinterpret_cast<int32*>(&fPendingChanges), 0);
	if (changes == 0)
		return;
	// A download's progress changes the local info only: just the install
	// block follows it. Anything else builds the pages again.
	if (fPage == PAGE_APP)
		fAppPage->UpdateInstallState();
	if ((changes & ~static_cast<uint32>(PKG_CHANGED_LOCAL_INFO)) != 0 && fBulkLoadDone)
		_ScheduleRebuild();
}


/*!	A message the window sends itself from its own thread: handled after
	the current one, without going through the window's port.
*/
void
StoreWindow::_PostLocal(const BMessage& message)
{
	fLocalMessages.push_back(message);
}


// #pragma mark - pages


void
StoreWindow::_ShowPage(page which)
{
	if (which == PAGE_APP && fPage != PAGE_APP)
		fPageBeforeApp = fPage;
	if (which != PAGE_APP)
		fVisits.clear();
	fPage = which;
	fPages->SetVisibleItem(static_cast<int32>(which));
	// Leaving the search for a page of the bar empties the field, so the
	// next word typed starts a new search; an app opened from the results
	// and Escape back keep it.
	if (which != PAGE_SEARCH && which != PAGE_APP && fSearchField->Text()[0] != '\0')
		fSearchField->SetText("");
	_RebuildPage(which);

	// the chosen page's button is filled with the accent colour (L11)
	fDiscoverButton->SetValue(which == PAGE_DISCOVER ? B_CONTROL_ON : B_CONTROL_OFF);
	fCategoriesButton->SetValue(which == PAGE_CATEGORIES || which == PAGE_CATEGORY
		? B_CONTROL_ON : B_CONTROL_OFF);
	fInstalledButton->SetValue(which == PAGE_INSTALLED ? B_CONTROL_ON : B_CONTROL_OFF);
	fUpdatesButton->SetValue(which == PAGE_UPDATES ? B_CONTROL_ON : B_CONTROL_OFF);

	if (which == PAGE_DISCOVER)
		_FetchScreenshots(fDiscover->WantedScreenshots());
	if (which == PAGE_APP)
		_UpdateBackButton();
}


//! A category's own page, at the top, from a card or a "See all"
void
StoreWindow::_ShowCategory(const BString& code)
{
	fCategory->SetCategory(code);
	fStalePages &= ~(1 << PAGE_CATEGORY);
	_ShowPage(PAGE_CATEGORY);
}


void
StoreWindow::_ShowApp(const BString& packageName)
{
	if (fCatalog.Find(packageName) == NULL)
		return;
	if (fPage == PAGE_APP && packageName != fAppPage->PackageName()) {
		// from a card on another app's page: back goes there first
		AppVisit visit;
		visit.packageName = fAppPage->PackageName();
		visit.tab = fAppPage->Tab();
		visit.screenshot = fAppPage->ScreenshotIndex();
		visit.scroll = fAppScroll->ScrollBar(B_VERTICAL)->Value();
		fVisits.push_back(visit);
	}
	fAppPage->SetApp(packageName);
	_ShowPage(PAGE_APP);
	fAppScroll->ScrollBar(B_VERTICAL)->SetValue(0);
	_FetchScreenshots(fAppPage->WantedScreenshots());
	_PopulateDetails(fCatalog.Find(packageName)->package);
	_FetchOwnReview(packageName, false);

	// a package that is no app, or an app the planner has not reached
	PackageInfoRef planned = StoreCatalog::PlannedPackage(*fCatalog.Find(packageName));
	if (fBulkLoadDone && planned.IsSet() && fCatalog.Plan(packageName) == NULL)
		fPlanner->PlanNow(planned);
}


/*!	From an app's page to where it was opened (the back button, Escape):
	the app whose card opened it, at the same tab and place, or the page.
	The other pages keep their place themselves.
*/
/*!	Package files the person opened: each has the page of an app, where it
	can be installed.
*/
void
StoreWindow::_OpenFiles(const BMessage& refs)
{
	if (IsMinimized())
		Minimize(false);
	Activate();

	entry_ref ref;
	for (int32 i = 0; refs.FindRef("refs", i, &ref) == B_OK; i++) {
		BEntry entry(&ref, true);
		BPath path;
		status_t status = entry.GetPath(&path);
		if (status == B_OK)
			status = fCatalog.AddFile(path.Path());
		if (status == B_OK) {
			_ShowApp(path.Path());
			continue;
		}

		HDERROR("unable to read the package file [%s]: %s", ref.name, strerror(status));
		BString text(B_TRANSLATE("“%file%” can't be opened. It may be damaged, or it "
			"is not a package."));
		text.ReplaceAll("%file%", ref.name);
		BAlert* alert = new BAlert(B_TRANSLATE("Open package file"), text, B_TRANSLATE("OK"),
			NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
	}
}


void
StoreWindow::_GoBack()
{
	while (!fVisits.empty()) {
		AppVisit visit = fVisits.back();
		fVisits.pop_back();
		// removed meanwhile, or its source no longer has it
		if (fCatalog.Find(visit.packageName) == NULL)
			continue;
		fAppPage->SetApp(visit.packageName);
		fAppPage->SetTab(visit.tab);
		fAppPage->SetScreenshotIndex(visit.screenshot);
		_ShowPage(PAGE_APP);
		// the scroll bar's range is still the other app's: laid out first
		Layout(false);
		fAppScroll->ScrollBar(B_VERTICAL)->SetValue(visit.scroll);
		_FetchScreenshots(fAppPage->WantedScreenshots());
		_PopulateDetails(fCatalog.Find(visit.packageName)->package);
		_FetchOwnReview(visit.packageName, false);
		return;
	}
	_ShowPage(fPageBeforeApp);
}


//! The back button says where it goes, as "Categories" on a category's page.
void
StoreWindow::_UpdateBackButton()
{
	BString label;
	for (size_t i = fVisits.size(); i-- > 0 && label.IsEmpty();) {
		// the first one _GoBack() takes
		const StoreApp* app = fCatalog.Find(fVisits[i].packageName);
		if (app != NULL)
			label = app->title;
	}
	if (label.IsEmpty()) {
		switch (fPageBeforeApp) {
			case PAGE_CATEGORIES:
				label = B_TRANSLATE("Categories");
				break;
			case PAGE_CATEGORY:
				label = fCategory->CategoryName();
				break;
			case PAGE_SEARCH:
				label = B_TRANSLATE("Search");
				break;
			case PAGE_INSTALLED:
				label = B_TRANSLATE("Installed");
				break;
			case PAGE_UPDATES:
				label = B_TRANSLATE("Updates");
				break;
			default:
				label = B_TRANSLATE("Discover");
				break;
		}
	}
	// a long name never makes the window wider
	fAppBack->TruncateString(&label, B_TRUNCATE_END, roundf(240 * unit()));
	fAppBack->SetLabel(label.String());
}


/*!	The catalog is built again at once; of the pages only the one shown
	and Updates (for its count). The others are built when they are shown,
	so a change does not hold the window for every page.
*/
void
StoreWindow::_RebuildAll()
{
	fCatalog.Rebuild(fModel);
	fStalePages = (1 << PAGE_DISCOVER) | (1 << PAGE_CATEGORIES) | (1 << PAGE_SEARCH)
		| (1 << PAGE_APP) | (1 << PAGE_INSTALLED) | (1 << PAGE_UPDATES)
		| (1 << PAGE_CATEGORY);
	_RebuildPage(PAGE_UPDATES);
	_UpdateCount();
	// the app shown is gone (removed, or its source no longer has it)
	if (fPage == PAGE_APP && fBulkLoadDone && fCatalog.Find(fAppPage->PackageName()) == NULL)
		_GoBack();
	else {
		_RebuildPage(fPage);
		if (fPage == PAGE_APP)
			_UpdateBackButton();
	}
}


void
StoreWindow::_RebuildPage(page which)
{
	uint32 bit = 1 << which;
	if ((fStalePages & bit) == 0)
		return;
	fStalePages &= ~bit;

	switch (which) {
		case PAGE_DISCOVER:
			fDiscover->Rebuild();
			if (fBulkLoadDone)
				_FetchScreenshots(fDiscover->WantedScreenshots());
			break;
		case PAGE_CATEGORIES:
			fCategories->Rebuild();
			break;
		case PAGE_SEARCH:
			fSearch->Rebuild();
			break;
		case PAGE_APP:
			if (!fAppPage->PackageName().IsEmpty()) {
				fAppPage->Refresh();
				// cards that came with a new width or a package change
				_FetchScreenshots(fAppPage->WantedScreenshots());
			}
			break;
		case PAGE_INSTALLED:
			fInstalled->Rebuild();
			break;
		case PAGE_UPDATES:
			fUpdates->Rebuild(fNotNow);
			break;
		case PAGE_CATEGORY:
			if (!fCategory->Category().IsEmpty())
				fCategory->Rebuild();
			break;
	}

	// The window is never narrower or lower than what it holds, and never
	// larger than the screen: the pages that can be tall scroll inside the
	// window (scrolling_page()), so the bottom bar always stays in sight.
	float u = unit();
	BSize least = GetLayout()->MinSize();
	BRect screen = BScreen(this).Frame();
	BRect frame = Frame();
	BRect decorator = DecoratorFrame();
	float borderWidth = decorator.Width() - frame.Width();
	float borderHeight = decorator.Height() - frame.Height();
	float minWidth = std::min(std::max(roundf(860 * u), least.width),
		screen.Width() - borderWidth);
	float minHeight = std::min(std::max(roundf(560 * u), least.height),
		screen.Height() - borderHeight);
	SetSizeLimits(minWidth, B_SIZE_UNLIMITED, minHeight, B_SIZE_UNLIMITED);
	BRect bounds = Bounds();
	if (bounds.Width() < minWidth || bounds.Height() < minHeight)
		ResizeTo(std::max(bounds.Width(), minWidth), std::max(bounds.Height(), minHeight));
}


/*!	The cards follow the window's width: one to four side by side
	(store_card_columns()). A new number builds the card pages again.
*/
void
StoreWindow::_UpdateColumns()
{
	int32 columns = store_card_columns(Bounds().Width() + 1 - B_V_SCROLL_BAR_WIDTH);
	if (columns == fColumns)
		return;
	fColumns = columns;
	fDiscover->SetColumns(columns);
	fCategories->SetColumns(columns);
	fAppPage->SetColumns(columns);
	fStalePages |= (1 << PAGE_DISCOVER) | (1 << PAGE_CATEGORIES) | (1 << PAGE_APP);
	_RebuildPage(fPage);
}


void
StoreWindow::_ScheduleRebuild()
{
	if (fRebuildRunner != NULL)
		return;
	BMessage rebuild(kMsgRebuild);
	fRebuildRunner = new BMessageRunner(BMessenger(this), &rebuild, kRebuildDelay, 1);
}


void
StoreWindow::_UpdateCount()
{
	fUpdatesButton->SetCount(fUpdates->CountShown());
}


/*!	Asks for the screenshots a page shows, once each, after the apps are
	loaded. They arrive through the model (ScreenshotCached()).
*/
void
StoreWindow::_FetchScreenshots(const std::vector<ScreenshotCoordinate>& wanted)
{
	if (!fBulkLoadDone)
		return;
	// each goes before the screenshots that wait already
	// (_AddProcessCoordinator()), so from the last to the first
	for (size_t i = wanted.size(); i-- > 0;) {
		BString key = wanted[i].CacheFilename();
		if (fRequestedScreenshots.find(key) != fRequestedScreenshots.end())
			continue;
		fRequestedScreenshots.insert(key);
		CacheScreenshotPackageAction action("", wanted[i]);
		ProcessCoordinator* coordinator
			= ProcessCoordinatorFactory::CreateCacheScreenshotPackageActionCoordinator(&fModel,
				action);
		if (coordinator == NULL)
			continue;
		fScreenshotJobs[coordinator->Identifier()] = wanted[i];
		_AddProcessCoordinator(coordinator);
	}
	_DropOldScreenshotJobs();
}


/*!	Screenshots of rows scrolled past long ago are not fetched: the oldest
	that wait leave the queue, and are asked for again when they are drawn.
*/
void
StoreWindow::_DropOldScreenshotJobs()
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);
	// they are the end of the queue
	size_t waiting = 0;
	for (size_t i = 0; i < fQueue.size(); i++) {
		if (fScreenshotJobs.find(fQueue[i].coordinator->Identifier()) != fScreenshotJobs.end())
			waiting++;
	}
	for (; waiting > kWaitingScreenshots; waiting--) {
		ProcessCoordinator* coordinator = fQueue.back().coordinator;
		std::map<BString, ScreenshotCoordinate>::iterator job
			= fScreenshotJobs.find(coordinator->Identifier());
		if (job == fScreenshotJobs.end())
			break;
		ScreenshotCoordinate coordinate = job->second;
		fScreenshotJobs.erase(job);
		fQueue.pop_back();
		delete coordinator;
		fRequestedScreenshots.erase(coordinate.CacheFilename());
		fSearch->ScreenshotCached(coordinate);
	}
}


/*!	The reviews and What's new of an app come from Haiku's server when it
	is opened, as in HaikuDepot; R5's own source has no server for them yet
	(S6).
*/
void
StoreWindow::_PopulateDetails(const PackageInfoRef& package)
{
	if (!package.IsSet() || fRequestedDetails.find(package->Name()) != fRequestedDetails.end())
		return;
	DepotInfoRef depot = fModel.DepotForName(PackageUtils::DepotName(package));
	if (!depot.IsSet())
		return;
	bool hasApi = ServerSettings::DataServerHasApi(depot->DataServer());
	if (!hasApi && !ServerSettings::DataServerHasReviews(depot->DataServer()))
		return;
	fRequestedDetails.insert(package->Name());

	if (!PackageUtils::IsPopulatedUserRatings(package)) {
		PopulateUserRatingsPackageAction ratings(package->Name());
		_AddProcessCoordinator(
			ProcessCoordinatorFactory::CreatePopulateUserRatingsPackageActionCoordinator(
				&fModel, ratings));
	}
	if (hasApi && PackageUtils::HasChangelog(package)
		&& !PackageUtils::IsPopulatedChangelog(package)) {
		PopulateChangelogPackageAction changelog(package->Name());
		_AddProcessCoordinator(
			ProcessCoordinatorFactory::CreatePopulateChangelogPackageActionCoordinator(
				&fModel, changelog));
	}
}


// #pragma mark - actions


void
StoreWindow::_Install(const BString& name, const BString& depotName, const char* busyLabel,
	const BStringList& approvedRemovals)
{
	const StoreApp* app = fCatalog.Find(name);
	if (app == NULL || _IsQueued(name) || _IsQueued(app->package->Name()))
		return;

	// The store's pick unless a version of another source was chosen
	// (S3, L17).
	BString depot(depotName);
	if (depot.IsEmpty())
		depot = app->depot;

	InstallPackageAction action(app->package->Name(), app->title, depot);
	action.SetApprovedRemovals(approvedRemovals);
	if (!app->filePath.IsEmpty())
		action.SetPackageFile(app->package);
	_AddProcessCoordinator(
		ProcessCoordinatorFactory::CreateInstallPackageActionCoordinator(&fModel, action),
		name, busyLabel != NULL
			? busyLabel : StoreCatalog::BusyText(StoreCatalog::BUSY_INSTALLING));
	if (fPage == PAGE_APP)
		fAppPage->UpdateInstallState();
}


void
StoreWindow::_Update(const BString& name, const BStringList& approvedRemovals)
{
	const StoreApp* app = fCatalog.Find(name);
	if (app == NULL || !app->update.IsSet())
		return;
	_Install(name, PackageUtils::DepotName(app->update),
		StoreCatalog::BusyText(StoreCatalog::BUSY_UPDATING), approvedRemovals);
}


/*!	Works out what every app requires, off the window's thread: the app on
	the screen and the updates first, then the apps that can be installed.
	A package that is no app gets its plan when its page opens. While
	installs wait or run it is not done: each one changes the outcome.
*/
void
StoreWindow::_PlanInstalls()
{
	fPlansFresh = false;
	if (!fBulkLoadDone || _InstallsQueued())
		return;

	std::vector<InstallPlanner::Request> requests;
	std::vector<InstallPlanner::Request> others;
	const std::vector<StoreApp>& apps = fCatalog.Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		InstallPlanner::Request request;
		request.package = StoreCatalog::PlannedPackage(apps[i]);
		if (!request.package.IsSet())
			continue;
		bool shown = fPage == PAGE_APP && fAppPage->PackageName() == apps[i].name;
		request.urgent = shown || apps[i].installed;
		if (request.urgent)
			requests.push_back(request);
		else if (apps[i].desktop)
			others.push_back(request);
	}
	requests.insert(requests.end(), others.begin(), others.end());

	fPlanner->Plan(requests);
}


/*!	Update all: at once, or after one question when other packages go away
	for it.
*/
void
StoreWindow::_AskUpdateAll()
{
	fUpdateAllWaits = false;
	if (fUpdateAllAsks)
		return;

	std::set<BString> names;
	const std::vector<StoreApp>& apps = fCatalog.Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		const InstallPlan* plan = apps[i].update.IsSet() ? fCatalog.Plan(apps[i].name) : NULL;
		if (plan != NULL)
			names.insert(plan->removed.begin(), plan->removed.end());
	}
	if (names.empty()) {
		_UpdateAll(BStringList());
		return;
	}

	std::vector<BString> removed(names.begin(), names.end());
	BMessage* answer = new BMessage(kMsgUpdateAllAnswer);
	for (size_t i = 0; i < removed.size(); i++)
		answer->AddString("approved", removed[i]);

	BString question;
	BStringFormat format(B_TRANSLATE("{0, plural, "
		"one{Updating all apps removes another package.} "
		"other{Updating all apps removes # other packages.}}"));
	format.Format(question, static_cast<int32>(removed.size()));
	BAlert* alert = PackageManager::RemovalAlert(&fModel, B_TRANSLATE("Update all"), question,
		removed, B_TRANSLATE("Update and remove"));
	fUpdateAllAsks = true;
	alert->Go(new BInvoker(answer, this));
}


void
StoreWindow::_UpdateAll(const BStringList& approvedRemovals)
{
	const std::vector<StoreApp>& apps = fCatalog.Apps();
	for (size_t i = 0; i < apps.size(); i++) {
		// an app that goes away for another one's update is not updated
		if (apps[i].update.IsSet() && !approvedRemovals.HasString(apps[i].name))
			_Update(apps[i].name, approvedRemovals);
	}
}


//! Whether an install, an update or a removal runs or waits.
bool
StoreWindow::_InstallsQueued()
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);
	if (fRunning.coordinator != NULL && !fRunning.packageName.IsEmpty())
		return true;
	for (size_t i = 0; i < fQueue.size(); i++) {
		if (!fQueue[i].packageName.IsEmpty())
			return true;
	}
	return false;
}


void
StoreWindow::_SwitchToR5(const BString& name)
{
	// P3: only after a yes, which this is.
	std::vector<PackageInfoRef> versions = StoreCatalog::Versions(fModel, name);
	for (size_t i = 0; i < versions.size(); i++) {
		BString depot = PackageUtils::DepotName(versions[i]);
		if (StoreCatalog::IsR5Depot(fModel, depot)) {
			_Install(name, depot);
			return;
		}
	}
}


void
StoreWindow::_Remove(const BString& name)
{
	const StoreApp* app = fCatalog.Find(name);
	if (app == NULL || _IsQueued(name))
		return;

	UninstallPackageAction action(name, app->title);
	_AddProcessCoordinator(
		ProcessCoordinatorFactory::CreateUninstallPackageActionCoordinator(&fModel, action),
		name, StoreCatalog::BusyText(StoreCatalog::BUSY_REMOVING));
}


/*!	The programs in the installed package's own file. The model's package
	names the file of the store's version, which is not on this computer
	while an update waits or when another source is the store's pick.
*/
bool
StoreWindow::_FindInstalledApp(const BString& name, std::vector<DeskbarLink>& links)
{
	const StoreApp* app = fCatalog.Find(name);
	if (app == NULL || app->installedPath.IsEmpty())
		return false;
	PackageLocalInfoRef localInfo
		= PackageLocalInfoBuilder().WithLocalFilePath(app->installedPath.String()).BuildRef();
	PackageInfoRef package = PackageInfoBuilder(name).WithLocalInfo(localInfo).BuildRef();
	return OpenPackageProcess::FindAppToLaunch(package, links) && !links.empty();
}


void
StoreWindow::_Open(const BString& name)
{
	std::vector<DeskbarLink> links;
	if (!_FindInstalledApp(name, links)) {
		BAlert* alert = new BAlert(B_TRANSLATE("Open"),
			B_TRANSLATE("This package has no program to start. Look for it in Tracker."),
			B_TRANSLATE("OK"));
		alert->Go(NULL);
		return;
	}
	OpenPackageAction action(name, links[0]);
	_AddProcessCoordinator(
		ProcessCoordinatorFactory::CreateOpenPackageActionCoordinator(&fModel, action));
}


/*!	Stops an install: the running one through its coordinator (the
	download stops), a waiting one leaves the queue.
*/
void
StoreWindow::_Stop(const BString& name)
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);
	if (fRunning.coordinator != NULL && fRunning.packageName == name) {
		fRunning.coordinator->RequestStop();
		fRunning.stopping = true;
		// under the app's button, where its steps are shown
		fAppPage->SetActionStatus(name, B_TRANSLATE("Stopping…"));
		return;
	}

	std::deque<QueuedCoordinator>::iterator it;
	for (it = fQueue.begin(); it != fQueue.end(); it++) {
		if (it->packageName == name) {
			_SetBusy(name, "");
			delete it->coordinator;
			fQueue.erase(it);
			break;
		}
	}
	if (fPage == PAGE_APP)
		fAppPage->UpdateInstallState();
}


void
StoreWindow::_ShowInTracker(const BString& name)
{
	// The folder of the app's program, or the package in the system's
	// packages folder.
	BEntry target;
	std::vector<DeskbarLink> links;
	if (_FindInstalledApp(name, links)) {
		BEntry app(links[0].Path().String(), true);
		app.GetParent(&target);
	}
	if (target.InitCheck() != B_OK || !target.Exists()) {
		BPath packages;
		if (find_directory(B_SYSTEM_PACKAGES_DIRECTORY, &packages) != B_OK)
			return;
		target.SetTo(packages.Path());
	}

	entry_ref ref;
	if (target.GetRef(&ref) != B_OK)
		return;
	BMessage refs(B_REFS_RECEIVED);
	refs.AddRef("refs", &ref);
	BMessenger tracker(kTrackerSignature);
	// on the window's thread: never wait on a full port
	if (tracker.IsValid())
		tracker.SendMessage(&refs, static_cast<BHandler*>(NULL), 0);
	else
		be_roster->Launch(&ref);
}


// #pragma mark - the engine's processes


void
StoreWindow::_InitPreferredLanguage()
{
	const std::vector<LanguageRef> existingLanguages = fModel.Languages();
	LanguageRef defaultLanguage = LocaleUtils::DeriveDefaultLanguage(existingLanguages);
	std::vector<LanguageRef> languages(existingLanguages.begin(), existingLanguages.end());

	if (std::find(languages.begin(), languages.end(), defaultLanguage) == languages.end())
		languages.push_back(defaultLanguage);

	fModel.SetLanguagesAndPreferred(languages, defaultLanguage);
}


void
StoreWindow::_StartBulkLoad(bool force)
{
	fBulkLoadDone = false;
	_SetStatus(B_TRANSLATE("Loading apps…"));
	_AddProcessCoordinator(ProcessCoordinatorFactory::CreateBulkLoadCoordinator(&fModel, force));
}


bool
StoreWindow::_IsQueued(const BString& packageName)
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);
	if (fRunning.coordinator != NULL && fRunning.packageName == packageName)
		return true;
	for (size_t i = 0; i < fQueue.size(); i++) {
		if (fQueue[i].packageName == packageName)
			return true;
	}
	return false;
}


void
StoreWindow::_AddProcessCoordinator(ProcessCoordinator* coordinator, const BString& packageName,
	const BString& busyLabel)
{
	if (coordinator == NULL)
		return;

	AutoLocker<BLocker> lock(&fCoordinatorLock);

	if (fQuitWhenIdle) {
		delete coordinator;
		return;
	}

	coordinator->SetListener(this);

	QueuedCoordinator queued;
	queued.coordinator = coordinator;
	queued.packageName = packageName;
	queued.stopping = false;
	queued.busyLabel = busyLabel;

	if (fRunning.coordinator == NULL) {
		fRunning = queued;
		if (!packageName.IsEmpty())
			_SetBusy(packageName, busyLabel);
		fRunning.coordinator->Start();
	} else if (!packageName.IsEmpty()) {
		_SetBusy(packageName, StoreCatalog::BusyText(StoreCatalog::BUSY_WAITING));
		// What a person asked for goes before the screenshots and reviews
		// that wait, after the installs asked for earlier.
		std::deque<QueuedCoordinator>::iterator it = fQueue.begin();
		while (it != fQueue.end() && !it->packageName.IsEmpty())
			it++;
		fQueue.insert(it, queued);
	} else {
		// The screenshots wait at the end, the newest first: what is on the
		// screen now comes before the rows scrolled past, and an app that
		// opens or its reviews before all of them (QEMU, 22 Dec 2026: a
		// fast scroll left minutes of pictures in front of them).
		std::deque<QueuedCoordinator>::iterator it = fQueue.begin();
		while (it != fQueue.end()
			&& fScreenshotJobs.find(it->coordinator->Identifier()) == fScreenshotJobs.end()) {
			it++;
		}
		fQueue.insert(it, queued);
	}
}


void
StoreWindow::_HandleCoordinatorChanged(BMessage* message)
{
	ProcessCoordinatorState state(message);

	if (_FinishCoordinator(state)) {
		be_app->PostMessage(MSG_MAIN_WINDOW_CLOSED);
		Quit();
		return;
	}

	if (fPage == PAGE_APP)
		fAppPage->UpdateInstallState();
}


/*!	Takes in a change of the running coordinator; starts the next one when
	it has finished. Returns true when the window should close now.
*/
bool
StoreWindow::_FinishCoordinator(ProcessCoordinatorState& state)
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);

	if (fRunning.coordinator == NULL
		|| fRunning.coordinator->Identifier() != state.ProcessCoordinatorIdentifier()) {
		return false;
	}

	if (state.IsRunning()) {
		// an app's install, update or removal shows its state in the
		// app's install block, not in the search field
		if (!fRunning.packageName.IsEmpty()) {
			BString message = fRunning.stopping
				? BString(B_TRANSLATE("Stopping…")) : state.Message();
			fAppPage->SetActionStatus(fRunning.packageName, message, state.Progress());
			// started from a list or the banner: the search field says
			// what runs, as it does while the apps load
			if (fPage != PAGE_APP || fAppPage->PackageName() != fRunning.packageName)
				_SetStatus(message);
			else
				_SetStatus("");
		} else if (!fBulkLoadDone)
			_SetStatus(state.Message());
		return false;
	}

	BMessage* doneMessage = fRunning.coordinator->Message();
	if (doneMessage != NULL) {
		BMessage copy(*doneMessage);
		copy.AddInt64(kKeyErrorStatus,
			static_cast<int64>(fRunning.coordinator->ErrorStatus()));
		_PostLocal(copy);
	}
	// an install, an update or a removal changes what is installed
	if (!fRunning.packageName.IsEmpty())
		_PostLocal(BMessage(kMsgActionDone));

	// a screenshot the server did not give: its cards lose the picture's
	// place, as an app without screenshots (lead, 21 Dec 2026)
	std::map<BString, ScreenshotCoordinate>::iterator job
		= fScreenshotJobs.find(fRunning.coordinator->Identifier());
	if (job != fScreenshotJobs.end()) {
		if (fRunning.coordinator->ErrorStatus() != B_OK
			&& fCatalog.Picture(job->second) == NULL) {
			_ScreenshotMissing(job->second);
		}
		fScreenshotJobs.erase(job);
	}

	if (!fRunning.packageName.IsEmpty()) {
		fAppPage->SetActionStatus(fRunning.packageName, "");
		_SetBusy(fRunning.packageName, "");
		_SetStatus("");
	}
	delete fRunning.coordinator;
	fRunning.coordinator = NULL;
	fRunning.packageName = "";
	fRunning.stopping = false;

	if (!fQueue.empty()) {
		fRunning = fQueue.front();
		fQueue.pop_front();
		if (!fRunning.packageName.IsEmpty())
			_SetBusy(fRunning.packageName, fRunning.busyLabel);
		fRunning.coordinator->Start();
		return false;
	}

	if (fBulkLoadDone)
		_SetStatus("");
	return fQuitWhenIdle;
}


/*!	\a label is what the app's row buttons say while its job waits or runs;
	empty when it is done. The app page keeps its own busy state.
*/
void
StoreWindow::_SetBusy(const BString& name, const BString& label)
{
	fCatalog.SetBusy(name, label);
	fAppPage->SetActionBusy(name, !label.IsEmpty());
	for (int32 i = 0; i < CountChildren(); i++)
		invalidate_app_lists(ChildAt(i));
}


/*!	A screenshot that did not come: its cards lose the picture's place and
	its rows show no gray box for it, as an app without screenshots.
*/
void
StoreWindow::_ScreenshotMissing(const ScreenshotCoordinate& coordinate)
{
	fCatalog.MarkPictureMissing(coordinate);
	fDiscover->ScreenshotMissing(coordinate);
	fAppPage->ScreenshotMissing(coordinate);
	fSearch->ScreenshotCached(coordinate);
}


void
StoreWindow::_StopProcessCoordinators()
{
	while (!fQueue.empty()) {
		if (!fQueue.front().packageName.IsEmpty())
			_SetBusy(fQueue.front().packageName, "");
		delete fQueue.front().coordinator;
		fQueue.pop_front();
	}

	if (fRunning.coordinator != NULL) {
		fRunning.coordinator->RequestStop();
		fRunning.stopping = true;
		if (!fRunning.packageName.IsEmpty())
			fAppPage->SetActionStatus(fRunning.packageName, B_TRANSLATE("Stopping…"));
	}
}


// #pragma mark - settings and status


void
StoreWindow::_LoadNotNow()
{
	BMessage settings;
	if (load_settings(&settings, kNotNowFile, kSettingsFolder) != B_OK)
		return;
	BString name;
	for (int32 i = 0; settings.FindString(STORE_KEY_NAME, i, &name) == B_OK; i++)
		fNotNow.insert(name);
}


void
StoreWindow::_SaveNotNow()
{
	BMessage settings;
	std::set<BString>::const_iterator it;
	for (it = fNotNow.begin(); it != fNotNow.end(); it++)
		settings.AddString(STORE_KEY_NAME, *it);
	save_settings(&settings, kNotNowFile, kSettingsFolder);
}


/*!	The search field's magnifier (.lens: an 11 ring with a handle, about 16
	across, in the field's gray --sub): R5's search glyph, made again when
	the colours change. The glyph uses units 4 to 21 of its 24 grid; the
	empty edge is cut off so the ring starts where the mockup's does.
*/
void
StoreWindow::_UpdateSearchIcon()
{
	float u = be_plain_font->Size() / 12.0f;
	float side = roundf(22 * u);
	rgb_color color = mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 181);
	BBitmap* glyph = r5_glyph_bitmap(R5_GLYPH_SEARCH, side, color);
	BBitmap* lens = NULL;
	if (glyph != NULL && glyph->ColorSpace() == B_RGBA32) {
		int32 from = static_cast<int32>(floorf(4 * side / 24));
		int32 to = static_cast<int32>(ceilf(21 * side / 24));
		int32 size = std::min(to, static_cast<int32>(glyph->Bounds().Width())) - from + 1;
		lens = new(std::nothrow) BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
		if (lens != NULL && lens->InitCheck() == B_OK) {
			const uint8* source = static_cast<const uint8*>(glyph->Bits());
			uint8* target = static_cast<uint8*>(lens->Bits());
			for (int32 y = 0; y < size; y++) {
				memcpy(target + y * lens->BytesPerRow(),
					source + (y + from) * glyph->BytesPerRow() + from * 4, size * 4);
			}
		} else {
			delete lens;
			lens = NULL;
		}
	}
	fSearchField->SetIcon(lens != NULL ? lens : glyph);
	delete lens;
	delete glyph;
}


/*!	The store's state sits at the right end of the search field, where it
	does not take room of its own.
*/
void
StoreWindow::_SetStatus(const BString& text)
{
	if (text == fStatus)
		return;
	fStatus = text;
	// without a state the field says that typing anywhere searches, or
	// that the last load missed some app data
	if (!text.IsEmpty())
		fSearchField->SetRightHint(text.String());
	else if (fLoadError)
		fSearchField->SetRightHint(B_TRANSLATE("Some app data could not be loaded."));
	else
		fSearchField->SetRightHint(B_TRANSLATE("Type anywhere"));
}


// #pragma mark - reviews on R5's review server


/*!	Asks for the reviews again, after the person changed one. */
void
StoreWindow::_FetchReviews(const PackageInfoRef& package)
{
	if (!package.IsSet())
		return;
	DepotInfoRef depot = fModel.DepotForName(PackageUtils::DepotName(package));
	if (!depot.IsSet() || !ServerSettings::DataServerHasReviews(depot->DataServer()))
		return;
	PopulateUserRatingsPackageAction ratings(package->Name());
	_AddProcessCoordinator(
		ProcessCoordinatorFactory::CreatePopulateUserRatingsPackageActionCoordinator(
			&fModel, ratings));
}


/*!	Asks for the person's own review, which is not among the others until it
	is approved. With \a write its window opens after that. When nobody is
	signed in, ReviewServer says so without asking the server.
*/
void
StoreWindow::_FetchOwnReview(const BString& name, bool write)
{
	const StoreApp* app = fCatalog.Find(name);
	if (app == NULL)
		return;
	DepotInfoRef depot = fModel.DepotForName(PackageUtils::DepotName(app->package));
	if (!depot.IsSet() || !ServerSettings::DataServerHasReviews(depot->DataServer()))
		return;

	ReviewCall call("user-rating/get-user-rating-by-user-and-pkg-version");
	call.signedIn = true;
	call.request.AddString("repositoryCode", depot->WebAppRepositoryCode());
	call.request.AddString("repositorySourceCode", depot->WebAppRepositorySourceCode());
	call.request.AddString("pkgName", name);
	BMessage answer(kMsgOwnReview);
	answer.AddString(STORE_KEY_NAME, name);
	answer.AddBool("write", write);
	ReviewServer::Start(call, this, answer);
}


void
StoreWindow::_HandleOwnReview(BMessage* message)
{
	BString name(message->GetString(STORE_KEY_NAME, ""));
	bool write = message->GetBool("write", false);
	int32 code = message->GetInt32("code", 0);

	if (message->GetInt32("status", B_ERROR) != B_OK) {
		if (write)
			_ShowReviewError(message);
		return;
	}

	BMessage review;
	if (code == 0 && message->FindMessage("result", &review) == B_OK) {
		fAppPage->SetOwnReview(name, &review);
	} else if (code == ERROR_CODE_OBJECTNOTFOUND || code == ERROR_CODE_AUTHORIZATIONFAILURE) {
		fAppPage->SetOwnReview(name, NULL);
	} else {
		if (write)
			_ShowReviewError(message);
		return;
	}

	if (!write)
		return;
	if (code == ERROR_CODE_AUTHORIZATIONFAILURE) {
		BMessage next(MSG_STORE_WRITE_REVIEW);
		next.AddString(STORE_KEY_NAME, name);
		_SignIn(next);
	} else
		_OpenReviewWindow(name, review);
}


void
StoreWindow::_OpenReviewWindow(const BString& name, const BMessage& review)
{
	if (_ActivateDialog(fReviewWindow))
		return;
	const StoreApp* app = fCatalog.Find(name);
	if (app == NULL)
		return;
	DepotInfoRef depot = fModel.DepotForName(PackageUtils::DepotName(app->package));
	PackageVersionRef stored = PackageUtils::Version(app->package);
	if (!depot.IsSet() || !stored.IsSet())
		return;

	// the version the person has, or else the one the store shows
	BPackageKit::BPackageVersion version = *stored;
	if (app->installed && app->installedVersion.InitCheck() == B_OK)
		version = app->installedVersion;

	BMessage fields;
	fields.AddString("repositoryCode", depot->WebAppRepositoryCode());
	fields.AddString("repositorySourceCode", depot->WebAppRepositorySourceCode());
	fields.AddString("naturalLanguageCode", fModel.PreferredLanguage()->ID());
	fields.AddString("pkgName", name);
	fields.AddString("pkgVersionType", "SPECIFIC");
	fields.AddString("pkgVersionArchitectureCode", PackageUtils::Architecture(app->package));
	fields.AddString("pkgVersionMajor", version.Major());
	fields.AddString("pkgVersionMinor", version.Minor());
	fields.AddString("pkgVersionMicro", version.Micro());
	fields.AddString("pkgVersionPreRelease", version.PreRelease());
	fields.AddInt32("pkgVersionRevision", static_cast<int32>(version.Revision()));

	BMessage about(review);
	about.AddString(STORE_KEY_NAME, name);
	about.AddString("title", app->title);
	about.AddMessage("app", &fields);
	ReviewWindow* window = new ReviewWindow(this, about, ReviewAccount::Nickname());
	fReviewWindow = BMessenger(window);
	window->Show();
}


/*!	Opens the account, or signing in when there is none. The session is in
	the key store, which can ask the person something: a call reads it on a
	thread of its own, and \a asked says that it has.
*/
void
StoreWindow::_OpenAccount(bool asked)
{
	if (_ActivateDialog(fAccountWindow))
		return;
	if (ReviewAccount::Token().IsEmpty()) {
		if (asked) {
			_SignIn(BMessage(MSG_STORE_ACCOUNT));
			return;
		}
		ReviewCall call("user/get-user");
		call.signedIn = true;
		ReviewServer::Start(call, this, BMessage(kMsgAccountKnown));
		return;
	}
	AccountWindow* window = new AccountWindow(this, ReviewAccount::Nickname());
	fAccountWindow = BMessenger(window);
	window->Show();
}


/*!	Opens signing in; \a next comes back to this window after it. */
void
StoreWindow::_SignIn(const BMessage& next)
{
	fAfterSignIn = next;
	if (_ActivateDialog(fSignInWindow))
		return;
	SignInWindow* window = new SignInWindow(this);
	fSignInWindow = BMessenger(window);
	window->Show();
}


void
StoreWindow::_ShowReviewError(const BMessage* answer)
{
	BAlert* alert = new BAlert(B_TRANSLATE("Reviews"), review_error_text(answer),
		B_TRANSLATE("OK"));
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


/*!	Brings a window that is still open to the front. */
bool
StoreWindow::_ActivateDialog(const BMessenger& dialog)
{
	// one that is busy (the key store asks something) is there too
	status_t status = dialog.LockTargetWithTimeout(100000);
	if (status != B_OK)
		return status == B_TIMED_OUT;
	BLooper* looper = NULL;
	dialog.Target(&looper);
	BWindow* window = dynamic_cast<BWindow*>(looper);
	if (window != NULL)
		window->Activate();
	looper->Unlock();
	return window != NULL;
}
