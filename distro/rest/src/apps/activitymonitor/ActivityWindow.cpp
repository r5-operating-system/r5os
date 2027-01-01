/*
 * Copyright 2008-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 changes are MIT, in SPDX-Snippet markers: the graphs in cards, two
 * equal columns, the chrome menu bar and glass (docs/design/GPU-SENSORS.md,
 * "Look", decisions 19 to 21).
 */


#include "ActivityWindow.h"

#include <stdio.h>

#include <Application.h>
#include <Catalog.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Path.h>
#include <Roster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Button.h>
#include <Card.h>
#include <CardLayout.h>
#include <ChromeView.h>
#include <GridLayout.h>
#include <ObjectList.h>
#include <SegmentedControl.h>
#include <SensorRoster.h>
#include <SpaceLayoutItem.h>
#include <String.h>
#include <StringView.h>
#include <WindowEffects.h>
#include <string.h>
#include <syslog.h>
// SPDX-SnippetEnd

#include "ActivityMonitor.h"
#include "ActivityView.h"
#include "DataSource.h"
#include "SettingsWindow.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "OverviewView.h"
// SPDX-SnippetEnd

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ActivityWindow"


static const uint32 kMsgAddView = 'advw';
static const uint32 kMsgAlwaysOnTop = 'alot';
static const uint32 kMsgShowSettings = 'shst';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint32 kMsgShowPage = 'shpg';
static const uint32 kMsgCopyOverview = 'cpov';

enum {
	kGraphsPage,
	kOverviewPage
};
// SPDX-SnippetEnd


ActivityWindow::ActivityWindow()
	:
	BWindow(BRect(100, 100, 500, 350), B_TRANSLATE_SYSTEM_NAME("ActivityMonitor"), B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE | B_AUTO_UPDATE_SIZE_LIMITS)
{
	BMessage settings;
	_LoadSettings(settings);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BRect frame;
	bool savedFrame = settings.FindRect("window frame", &frame) == B_OK;
	if (savedFrame) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
		MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	}

	BAppearanceKit::set_window_glass(this, true);

	BGroupLayout* layout = new BGroupLayout(B_VERTICAL, 0);
	SetLayout(layout);

	// create GUI

	BMenuBar* menuBar = new BAppearanceKit::BChromeMenuBar("menu");
	fMenuBar = menuBar;
	layout->AddView(menuBar);

	fLayout = new BGridLayout(B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING);
	fLayout->SetInsets(B_USE_WINDOW_SPACING, 0, B_USE_WINDOW_SPACING,
		B_USE_WINDOW_SPACING);

	fPageBar = new BAppearanceKit::BChromeView("pages", B_HORIZONTAL,
		B_USE_DEFAULT_SPACING);
	fPageBar->GroupLayout()->SetInsets(B_USE_WINDOW_SPACING,
		B_USE_SMALL_SPACING, B_USE_WINDOW_SPACING, B_USE_SMALL_SPACING);
	fPageControl = new BAppearanceKit::BSegmentedControl("page",
		new BMessage(kMsgShowPage));
	fPageControl->AddSegment(B_TRANSLATE("Graphs"));
	fPageControl->AddSegment(B_TRANSLATE("Overview"));
	fPageControl->SetEqualWidths(true);
	fPageControl->SetExplicitMaxSize(fPageControl->PreferredSize());
	fCopyButton = new BButton("copy", B_TRANSLATE("Copy"),
		new BMessage(kMsgCopyOverview));
	fPageBar->GroupLayout()->AddView(fPageControl);
	fPageBar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	fPageBar->GroupLayout()->AddView(fCopyButton);
	fCopyButton->Hide();
	layout->AddView(fPageBar);

	BView* top = new BView("top", 0, fLayout);
	fTop = top;
	fPageLayout = new BCardLayout();
	fPages = new BView("page", 0, fPageLayout);
	fPages->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	layout->AddView(fPages);
	fPageLayout->AddView(top);
	fOverview = new OverviewView();
	fPageLayout->AddView(fOverview);
	fPageLayout->SetVisibleItem((int32)kGraphsPage);
	top->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	BMessage viewState;
	int32 count = 0;
	for (int32 i = 0; settings.FindMessage("activity view", i, &viewState)
			== B_OK; i++) {
		ActivityView* view = new ActivityView("ActivityMonitor", &viewState);
		_AddCard(view);
		count++;
	}
	if (count == 0)
		_AddFirstViews();
	else {
		// One line per start: the graphs came from the settings file, so
		// a GPU found later gets no card of its own (Add graph adds it).
		syslog(LOG_INFO, "ActivityMonitor: %" B_PRId32 " graphs from the"
			" settings\n", count);
	}

	if (!savedFrame) {
		// The first window follows the font size (Haiku #17915): two
		// columns of cards, as many rows as there are graphs. The page
		// Overview needs the height of three rows.
		float scaling = be_plain_font->Size() / 12.0f;
		int32 rows = max_c((int32)3, _Rows(ActivityViewCount()));
		ResizeTo(720 * scaling, rows * 200 * scaling + 36 * scaling);
		CenterOnScreen();
	}
// SPDX-SnippetEnd

	// add menu

	// "File" menu
	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Add graph"),
		new BMessage(kMsgAddView)));
	menu->AddSeparatorItem();

	menu->AddItem(new BMenuItem(B_TRANSLATE("Quit"),
		new BMessage(B_QUIT_REQUESTED), 'Q'));
	menu->SetTargetForItems(this);
	menuBar->AddItem(menu);

	// "Settings" menu
	menu = new BMenu(B_TRANSLATE("Settings"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Settings" B_UTF8_ELLIPSIS),
		new BMessage(kMsgShowSettings), ','));

	menu->AddSeparatorItem();
	fAlwaysOnTop = new BMenuItem(B_TRANSLATE("Always on top"), new BMessage(kMsgAlwaysOnTop));
	_SetAlwaysOnTop(settings.GetBool("always on top", false));
	menu->AddItem(fAlwaysOnTop);

	menu->SetTargetForItems(this);
	menuBar->AddItem(menu);
}


ActivityWindow::~ActivityWindow()
{
}


void
ActivityWindow::MessageReceived(BMessage* message)
{
	if (message->WasDropped()) {
		_MessageDropped(message);
		return;
	}

	switch (message->what) {
		case B_REFS_RECEIVED:
		case B_SIMPLE_DATA:
			_MessageDropped(message);
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgAddView:
		{
#ifdef __HAIKU__
			BView* firstCard = fLayout->View()->ChildAt(0);
			int32 rows = _Rows(ActivityViewCount());

			_ShowPage(kGraphsPage);
			_AddDefaultView();

			if (firstCard != NULL && _Rows(ActivityViewCount()) > rows) {
				ResizeBy(0, firstCard->Bounds().Height()
					+ fLayout->VerticalSpacing());
			}
#endif
			break;
		}

		case kMsgRemoveView:
		{
#ifdef __HAIKU__
			BView* view;
			if (message->FindPointer("view", (void**)&view) != B_OK)
				break;

			// The graph's card goes with it.
			BView* card = view->Parent();
			if (card == NULL || card->Parent() != fLayout->View())
				break;

			int32 rows = _Rows(ActivityViewCount());
			float height = card->Bounds().Height();
			card->RemoveSelf();
			delete card;
			_PlaceCards();

			if (_Rows(ActivityViewCount()) < rows)
				ResizeBy(0, -height - fLayout->VerticalSpacing());
#endif
			break;
		}

		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			// The menu bar redraws as glass or as the panel, and what
			// renders may have changed.
			PostMessage(message, fMenuBar);
			PostMessage(message, fPageBar);
			PostMessage(message, fOverview);
			break;

		case kMsgShowPage:
			_ShowPage(fPageControl->Value());
			break;

		case kMsgCopyOverview:
			fOverview->CopyToClipboard();
			break;
// SPDX-SnippetEnd


		case kMsgShowSettings:
		{
			if (fSettingsWindow.IsValid()) {
				// Just bring the window to front (via scripting)
				BMessage toFront(B_SET_PROPERTY);
				toFront.AddSpecifier("Active");
				toFront.AddBool("data", true);
				fSettingsWindow.SendMessage(&toFront);
			} else {
				// Open new settings window
				BWindow* window = new SettingsWindow(this);
				window->Show();

				fSettingsWindow = window;
			}
			break;
		}

		case kMsgAlwaysOnTop:
		{
			_SetAlwaysOnTop(!fAlwaysOnTop->IsMarked());
			break;
		}

		case kMsgTimeIntervalUpdated:
			BroadcastToActivityViews(message);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
ActivityWindow::QuitRequested()
{
	_SaveSettings();
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


int32
ActivityWindow::ActivityViewCount() const
{
#ifdef __HAIKU__
	return fLayout->View()->CountChildren();
#else
	return 1;
#endif
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! The graph in a card.
static ActivityView*
view_in_card(BView* card)
{
	if (card == NULL)
		return NULL;

	for (int32 i = 0; i < card->CountChildren(); i++) {
		ActivityView* view = dynamic_cast<ActivityView*>(card->ChildAt(i));
		if (view != NULL)
			return view;
	}
	return NULL;
}


ActivityView*
ActivityWindow::ActivityViewAt(int32 index) const
{
	return view_in_card(fLayout->View()->ChildAt(index));
}
// SPDX-SnippetEnd



bool
ActivityWindow::IsAlwaysOnTop() const
{
	return fAlwaysOnTop->IsMarked();
}


void
ActivityWindow::BroadcastToActivityViews(BMessage* message, BView* exceptToView)
{
	BView* view;
	for (int32 i = 0; (view = ActivityViewAt(i)) != NULL; i++) {
		if (view != exceptToView)
			PostMessage(message, view);
	}
}


bigtime_t
ActivityWindow::RefreshInterval() const
{
	ActivityView* view = ActivityViewAt(0);
	if (view != 0)
		return view->RefreshInterval();

	return 100000;
}


status_t
ActivityWindow::_OpenSettings(BFile& file, uint32 mode)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return B_ERROR;

	path.Append("ActivityMonitor settings");

	return file.SetTo(path.Path(), mode);
}


status_t
ActivityWindow::_LoadSettings(BMessage& settings)
{
	BFile file;
	status_t status = _OpenSettings(file, B_READ_ONLY);
	if (status < B_OK)
		return status;

	return settings.Unflatten(&file);
}


status_t
ActivityWindow::_SaveSettings()
{
	BFile file;
	status_t status = _OpenSettings(file, B_WRITE_ONLY | B_CREATE_FILE
		| B_ERASE_FILE);
	if (status < B_OK)
		return status;

	BMessage settings('actm');
	status = settings.AddRect("window frame", Frame());
	if (status != B_OK)
		return status;

	status = settings.SetBool("always on top", fAlwaysOnTop->IsMarked());
	if (status != B_OK)
		return status;

#ifdef __HAIKU__
	BView* top = fLayout->View();
#else
	BView* top = ChildAt(0);
#endif
	int32 count = top->CountChildren();
	for (int32 i = 0; i < count; i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		ActivityView* view = view_in_card(top->ChildAt(i));
// SPDX-SnippetEnd
		if (view == NULL)
			continue;

		BMessage viewState;
		status = view->SaveState(viewState);
		if (status == B_OK)
			status = settings.AddMessage("activity view", &viewState);
		if (status != B_OK)
			break;
	}

	if (status == B_OK)
		status = settings.Flatten(&file);

	return status;
}


void
ActivityWindow::_AddDefaultView()
{
	BMessage settings;
	settings.AddInt64("refresh interval", RefreshInterval());

	ActivityView* view = new ActivityView("ActivityMonitor", &settings);

	switch (ActivityViewCount()) {
		case 0:
			// The first view defaults to memory usage
			view->AddDataSource(new UsedMemoryDataSource());
			view->AddDataSource(new CachedMemoryDataSource());
			view->AddDataSource(new SwapSpaceDataSource());
			break;
		case 2:
			// The third view defaults to network in/out
			view->AddDataSource(new NetworkUsageDataSource(true));
			view->AddDataSource(new NetworkUsageDataSource(false));
			break;
		case 3:
			view->AddDataSource(new CPUFrequencyDataSource());
			break;
		case 1:
		default:
			// Everything beyond that defaults to a CPU usage view
			view->AddDataSource(new CPUUsageDataSource());
			break;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_AddCard(view);
// SPDX-SnippetEnd
}


void
ActivityWindow::_MessageDropped(BMessage* message)
{
	entry_ref ref;
	if (message->FindRef("refs", &ref) != B_OK) {
		// TODO: If app, then launch it, and add ActivityView for this one?
	}
}


void
ActivityWindow::_SetAlwaysOnTop(bool alwaysOnTop)
{
	SetFeel(alwaysOnTop ? B_FLOATING_ALL_WINDOW_FEEL : B_NORMAL_WINDOW_FEEL);
	fAlwaysOnTop->SetMarked(alwaysOnTop);
	if (fSettingsWindow.IsValid() && alwaysOnTop) {
		// Change the settings window feel to modal (via scripting)
		BMessage toFront(B_SET_PROPERTY);
		toFront.AddSpecifier("Feel");
		toFront.AddInt32("data", B_MODAL_ALL_WINDOW_FEEL);
		fSettingsWindow.SendMessage(&toFront);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ActivityWindow::Show()
{
	BWindow::Show();

	// Glass behind the menu bar and between the cards; the cards stay
	// opaque. Without the GPU effects both are the plain panel.
	if (Lock()) {
		BAppearanceKit::set_chrome_glass(fMenuBar, true);
		BAppearanceKit::set_chrome_glass(fPageBar, true);
		BAppearanceKit::set_view_glass(fPages, true);
		BAppearanceKit::set_view_glass(fTop, true);
		BAppearanceKit::set_view_glass(fOverview, true);
		Unlock();
	}
}


void
ActivityWindow::Minimize(bool minimize)
{
	BWindow::Minimize(minimize);
	_UpdateOverview(minimize);
}


void
ActivityWindow::_ShowPage(int32 page)
{
	if (fPageControl->Value() != page)
		fPageControl->SetValue(page);
	if (fPageLayout->VisibleIndex() == page)
		return;

	fPageLayout->SetVisibleItem(page);
	if (page == kOverviewPage)
		fCopyButton->Show();
	else
		fCopyButton->Hide();
	_UpdateOverview(IsMinimized());
}


//! The page reads only while someone can see it.
void
ActivityWindow::_UpdateOverview(bool minimized)
{
	fOverview->SetActive(!minimized
		&& fPageLayout->VisibleIndex() == kOverviewPage);
}


void
ActivityWindow::_AddCard(ActivityView* view)
{
	BAppearanceKit::BCard* card = new BAppearanceKit::BCard("graph",
		BAppearanceKit::B_CARD_DOCUMENT);
	BGroupLayout* cardLayout = dynamic_cast<BGroupLayout*>(card->GetLayout());

	BStringView* title = new BStringView("title", "");
	title->SetFont(be_bold_font);
		// a box title is bold (AGENTS.md)
	title->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	if (cardLayout != NULL) {
		cardLayout->SetInsets(B_USE_SMALL_SPACING);
		cardLayout->SetSpacing(B_USE_SMALL_SPACING);
		cardLayout->AddView(title);
		cardLayout->AddItem(view->CreateHistoryLayoutItem());
		cardLayout->AddItem(view->CreateLegendLayoutItem());
	}

	int32 index = fLayout->View()->CountChildren();
	fLayout->AddView(card, index % 2, index / 2);
	view->SetTitleView(title);
}


//! Puts the cards back in order after one was removed.
void
ActivityWindow::_PlaceCards()
{
	BView* top = fLayout->View();
	BObjectList<BView> cards;
	while (top->CountChildren() > 0) {
		BView* card = top->ChildAt(0);
		card->RemoveSelf();
		cards.AddItem(card);
	}

	for (int32 i = 0; i < cards.CountItems(); i++)
		fLayout->AddView(cards.ItemAt(i), i % 2, i / 2);
}


int32
ActivityWindow::_Rows(int32 cards) const
{
	return (cards + 1) / 2;
}


//! The graphs of a first start: what this computer has.
void
ActivityWindow::_AddFirstViews()
{
	// One line per first start: what the Power Kit found, so a missing GPU
	// card can be told apart from a GPU the roster does not see.
	{
		BSensorRoster roster;
		int32 temperatures = 0;
		int32 gpuSensors = 0;
		for (int32 i = 0; i < roster.CountSensors(); i++) {
			r5_sensor_info info;
			if (roster.GetSensorInfo(i, &info) != B_OK)
				continue;
			if (info.source == B_SENSOR_SOURCE_GPU)
				gpuSensors++;
			if (info.kind == B_SENSOR_TEMPERATURE
				|| info.kind == B_SENSOR_TEMPERATURE_HOT_SPOT
				|| info.kind == B_SENSOR_TEMPERATURE_MEMORY)
				temperatures++;
		}
		BString gpus;
		for (int32 gpu = 0; gpu < roster.CountGPUs(); gpu++) {
			r5_gpu_activity_info activity;
			status_t status = roster.GetGPUActivity(gpu, &activity);
			gpus << " [" << gpu << ": ";
			if (status != B_OK)
				gpus << strerror(status);
			else {
				gpus << activity.node << " flags " << activity.flags
					<< " engines " << activity.engine_count;
			}
			gpus << "]";
		}
		syslog(LOG_INFO, "ActivityMonitor: first start, %" B_PRId32
			" sensors (%" B_PRId32 " GPU, %" B_PRId32 " temperatures), %"
			B_PRId32 " GPUs%s\n", roster.CountSensors(), gpuSensors,
			temperatures, roster.CountGPUs(), gpus.String());
	}

	// Memory, processor and network, as Haiku's own first views.
	_AddDefaultView();
	_AddDefaultView();
	_AddDefaultView();

	BMessage settings;
	settings.AddInt64("refresh interval", RefreshInterval());

	ThermalDataSource thermal;
	if (thermal.CountInstances() > 0) {
		ActivityView* view = new ActivityView("ActivityMonitor", &settings);
		view->AddDataSource(&thermal);
		_AddCard(view);
	}

	GPUEngineDataSource engine;
	if (engine.CountInstances() > 0) {
		ActivityView* view = new ActivityView("ActivityMonitor", &settings);
		view->AddDataSource(&engine);
		_AddCard(view);
	}

	GPUMemoryDataSource dedicated(false);
	if (dedicated.CountInstances() > 0) {
		ActivityView* view = new ActivityView("ActivityMonitor", &settings);
		view->AddDataSource(&dedicated);
		GPUMemoryDataSource shared(true);
		view->AddDataSource(&shared);
		_AddCard(view);
	}
}
// SPDX-SnippetEnd
