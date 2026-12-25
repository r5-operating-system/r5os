/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Software update, the fourth page under About R5 in Settings (owner, 13 Dec
 * 2026; docs/SETTINGS.md, docs/design/INSTALL-UPDATE.md). It shows the R5
 * update service (libr5update, <R5Update.h>): the build that runs, the
 * channel, the last check, the changed packages of a new build with their
 * sizes, "Install and restart", and the earlier states with "Go back to
 * before <date>". It never installs anything itself: every change is a
 * request on the service's admin port (r5_admin_send() inside libr5update),
 * where the kernel names the sender and the service checks the
 * administrator's Yes. The page is gray until the lock is open
 * (RequiresAdmin()).
 *
 * The status is fetched by a thread of the page, every two seconds, so the
 * window never waits for the service.
 *
 * The third tab, Repositories (#5702, owner 19 Dec 2026), is
 * RepositoriesTab.cpp: the R5 update channel and the Package Kit
 * repositories, with Revert and Defaults. A Settings search for its words
 * opens the page on that tab ("--search" in the page arguments), and
 * "--tab repositories" does so from a program.
 */


#include "RepositoriesTab.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <AccentButton.h>
#include <AdminLock.h>
#include <Alert.h>
#include <Button.h>
#include <Card.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <DateTimeFormat.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Message.h>
#include <Messenger.h>
#include <Note.h>
#include <OS.h>
#include <OverlayScrollView.h>
#include <R5Update.h>
#include <ScrollView.h>
#include <SegmentedControl.h>
#include <String.h>
#include <StringForSize.h>
#include <StringItem.h>
#include <StringList.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <system/r5_os_version.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Software update"


using namespace BAppearanceKit;


static const uint32 kMsgUpdateStatus = 'suSt';
static const uint32 kMsgUpdateTab = 'suTb';
static const uint32 kMsgUpdateCheckNow = 'suCk';
static const uint32 kMsgUpdateInstall = 'suIn';
static const uint32 kMsgUpdateChannel = 'suCh';
static const uint32 kMsgUpdateStateSelected = 'suSs';
static const uint32 kMsgUpdateGoBack = 'suGb';
static const uint32 kMsgUpdateGoBackAnswer = 'suGa';

enum {
	kTabAvailable = 0,
	kTabInstalled,
	kTabRepositories
};

static const bigtime_t kPollInterval = 2000000;
static const int32 kHistoryEvery = 5;
	// polls; and at once after a change


static float
px(float pixels)
{
	return roundf(pixels * (be_plain_font->Size() > 9.0f
		? be_plain_font->Size() : 9.0f) / 12.0f);
}


static BString
size_text(int64 bytes)
{
	char buffer[64];
	BPrivate::string_for_size((double)bytes, buffer, sizeof(buffer));
	return BString(buffer);
}


static BString
time_text(time_t when)
{
	BString text;
	if (BDateTimeFormat().Format(text, when, B_MEDIUM_DATE_FORMAT,
			B_SHORT_TIME_FORMAT) != B_OK) {
		text.SetToFormat("%ld", (long)when);
	}
	return text;
}


/*!	What the service is doing, in words. */
static const char*
state_text(const char* state)
{
	if (strcmp(state, R5_UPDATE_STATE_IDLE) == 0)
		return B_TRANSLATE("R5 is up to date.");
	if (strcmp(state, R5_UPDATE_STATE_CHECKING) == 0)
		return B_TRANSLATE("Checking for updates…");
	if (strcmp(state, R5_UPDATE_STATE_DOWNLOADING) == 0)
		return B_TRANSLATE("Downloading…");
	if (strcmp(state, R5_UPDATE_STATE_READY) == 0)
		return B_TRANSLATE("Ready to install.");
	if (strcmp(state, R5_UPDATE_STATE_INSTALLING) == 0)
		return B_TRANSLATE("Installing…");
	if (strcmp(state, R5_UPDATE_STATE_RESTARTING) == 0)
		return B_TRANSLATE("Restarting…");
	if (strcmp(state, R5_UPDATE_STATE_FAILED) == 0)
		return B_TRANSLATE("The last check did not work.");
	return B_TRANSLATE("Updates are off.");
}


// A line of the info card that wraps instead of being cut off.
static BTextView*
info_text(const char* name)
{
	BTextView* view = new BTextView(name);
	view->MakeEditable(false);
	view->MakeSelectable(false);
	view->SetWordWrap(true);
	view->SetInsets(0, 0, 0, 0);
	view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);
	view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);
	rgb_color textColor = ui_color(B_PANEL_TEXT_COLOR);
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &textColor);
	view->SetExplicitMinSize(BSize(px(120), B_SIZE_UNSET));
	return view;
}


//	#pragma mark - the poll thread


struct PollData {
	BMessenger	target;
	sem_id		wake;
	int32		historyWanted;
};


static status_t
poll_thread(void* cookie)
{
	PollData* data = static_cast<PollData*>(cookie);
	int32 polls = 0;
	while (true) {
		BMessage update(kMsgUpdateStatus);
		BMessage status;
		status_t error = r5_update_get_status(&status);
		update.AddInt32("error", error);
		if (error == B_OK)
			update.AddMessage("status", &status);

		if (atomic_get_and_set(&data->historyWanted, 0) != 0
			|| polls % kHistoryEvery == 0) {
			BMessage history;
			if (r5_update_get_history(&history) == B_OK)
				update.AddMessage("history", &history);
		}
		polls++;

		status_t sent = data->target.SendMessage(&update, (BHandler*)NULL,
			500000);
		if (sent != B_OK && sent != B_TIMED_OUT && sent != B_WOULD_BLOCK)
			break;
				// the page is gone

		status_t wait = acquire_sem_etc(data->wake, 1, B_RELATIVE_TIMEOUT,
			kPollInterval);
		if (wait != B_OK && wait != B_TIMED_OUT)
			break;
				// the semaphore was deleted: the page quits
	}
	return B_OK;
}


//	#pragma mark - the page


class SoftwareUpdateView : public BView {
public:
								SoftwareUpdateView(SettingsContext* context,
									SoftwareUpdateView** owner,
									const char* pageWords);
	virtual						~SoftwareUpdateView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			RepositoriesTab*	Repositories() const { return fRepositories; }

private:
			void				_StartPolling();
			void				_SelectTab(int32 tab);
			void				_StopPolling();
			void				_Poke(bool history);
			void				_ShowStatus(const BMessage& update);
			void				_ShowHistory(const BMessage& history);
			void				_UpdateControls();
			void				_Report(status_t status);
			BString				_SelectedState(BString* when) const;

			SettingsContext*	fContext;
			SoftwareUpdateView**	fOwner;
			BString				fPageWords;
			RepositoriesTab*	fRepositories;
			BTextView*			fInstalled;
			BTextView*			fChannel;
			BCheckBox*			fTestChannel;
			BTextView*			fLastCheck;
			BSegmentedControl*	fTabs;
			BCardLayout*		fPages;
			BNote*				fNote;
			BStringView*		fSummary;
			BListView*			fPackages;
			BButton*			fCheckNow;
			BAccentButton*		fInstall;
			BListView*			fStates;
			BButton*			fGoBack;

			BMessage			fStatus;
			bool				fHaveStatus;
			BMessage			fHistory;
			BString				fActionError;
			PollData			fPoll;
			thread_id			fPollThread;
};


SoftwareUpdateView::SoftwareUpdateView(SettingsContext* context,
	SoftwareUpdateView** owner, const char* pageWords)
	:
	BView("software-update", B_WILL_DRAW),
	fContext(context),
	fOwner(owner),
	fPageWords(pageWords),
	fHaveStatus(false),
	fPollThread(-1)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fPoll.wake = -1;
	fPoll.historyWanted = 1;

	BString version;
	version.SetToFormat(B_TRANSLATE("R5 %s • Build %d"), R5_OS_VERSION,
		(int)R5_OS_BUILD);
	fInstalled = info_text("installed");
	fInstalled->SetText(version.String());
	fChannel = info_text("channel");
	fLastCheck = info_text("last check");
	fTestChannel = new BCheckBox("test channel",
		B_TRANSLATE("Test channel"), new BMessage(kMsgUpdateChannel));

	BCard* summary = new BCard("summary", B_CARD_PANEL);
	BLayoutBuilder::Group<>(summary, B_VERTICAL, 0)
		.SetInsets(px(14), px(10), px(14), px(10))
		.AddGrid(px(16), px(6))
			.Add(r5_settings_box_title(B_TRANSLATE("Installed")), 0, 0)
			.Add(fInstalled, 1, 0, 2)
			.Add(r5_settings_box_title(B_TRANSLATE("Channel")), 0, 1)
			.Add(fChannel, 1, 1)
			.Add(fTestChannel, 2, 1)
			.Add(r5_settings_box_title(B_TRANSLATE("Last check")), 0, 2)
			.Add(fLastCheck, 1, 2, 2)
			.SetColumnWeight(1, 1.0f)
		.End();

	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgUpdateTab));
	fTabs->AddSegment(B_TRANSLATE("Available"));
	fTabs->AddSegment(B_TRANSLATE("Installed"));
	fTabs->AddSegment(B_TRANSLATE("Repositories"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(0);

	// Available: the new build's changes.
	fNote = new BNote("");
	fNote->SetKind(B_NOTE_ERROR);
	fSummary = new BStringView("summary text", "");
	fPackages = new BListView("packages", B_SINGLE_SELECTION_LIST);
	BScrollView* packagesScroll = new BOverlayScrollView("packages scroll",
		fPackages);
	packagesScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, px(90)));
	fCheckNow = new BButton("check now", B_TRANSLATE("Check now"),
		new BMessage(kMsgUpdateCheckNow));
	fInstall = new BAccentButton("install", B_TRANSLATE("Install and restart"),
		new BMessage(kMsgUpdateInstall));

	BGroupView* available = new BGroupView(B_VERTICAL, px(8));
	BLayoutBuilder::Group<>(available)
		.Add(fNote)
		.Add(fSummary)
		.Add(packagesScroll, 1.0f)
		.AddGroup(B_HORIZONTAL, px(8))
			.AddGlue()
			.Add(fCheckNow)
			.Add(fInstall)
		.End();

	// Installed: the earlier states.
	fStates = new BListView("states", B_SINGLE_SELECTION_LIST);
	fStates->SetSelectionMessage(new BMessage(kMsgUpdateStateSelected));
	BScrollView* statesScroll = new BOverlayScrollView("states scroll",
		fStates);
	statesScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, px(90)));
	fGoBack = new BButton("go back", B_TRANSLATE("Go back…"),
		new BMessage(kMsgUpdateGoBack));

	BGroupView* installed = new BGroupView(B_VERTICAL, px(8));
	BLayoutBuilder::Group<>(installed)
		.Add(new BStringView("states title",
			B_TRANSLATE("Updates installed on this computer, newest first")))
		.Add(statesScroll, 1.0f)
		.AddGroup(B_HORIZONTAL, px(8))
			.AddGlue()
			.Add(fGoBack)
		.End();

	BView* pages = new BView("pages", 0);
	pages->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fPages = new BCardLayout();
	pages->SetLayout(fPages);
	fPages->AddView(available);
	fPages->AddView(installed);
	fRepositories = new RepositoriesTab(context, this);
	fPages->AddView(fRepositories);
	fPages->SetVisibleItem((int32)0);

	BLayoutBuilder::Group<>(this, B_VERTICAL, px(12))
		.Add(summary)
		.AddGroup(B_HORIZONTAL)
			.Add(fTabs)
			.AddGlue()
		.End()
		.Add(pages, 1.0f);

	fNote->Hide();
	fTestChannel->Hide();
	_UpdateControls();
}


SoftwareUpdateView::~SoftwareUpdateView()
{
	_StopPolling();
	if (fOwner != NULL && *fOwner == this)
		*fOwner = NULL;
}


void
SoftwareUpdateView::AttachedToWindow()
{
	BView::AttachedToWindow();
	fTabs->SetTarget(this);
	fCheckNow->SetTarget(this);
	fInstall->SetTarget(this);
	fTestChannel->SetTarget(this);
	fStates->SetTarget(this);
	fGoBack->SetTarget(this);
	_StartPolling();
}


void
SoftwareUpdateView::DetachedFromWindow()
{
	_StopPolling();
	BView::DetachedFromWindow();
}


void
SoftwareUpdateView::_StartPolling()
{
	if (fPollThread >= 0)
		return;
	fPoll.target = BMessenger(this);
	fPoll.wake = create_sem(0, "software update poll");
	if (fPoll.wake < 0)
		return;
	fPollThread = spawn_thread(poll_thread, "software update poll",
		B_LOW_PRIORITY, &fPoll);
	if (fPollThread < 0) {
		delete_sem(fPoll.wake);
		fPoll.wake = -1;
		return;
	}
	resume_thread(fPollThread);
}


void
SoftwareUpdateView::_StopPolling()
{
	if (fPollThread < 0)
		return;
	delete_sem(fPoll.wake);
		// wakes the thread, which then ends
	fPoll.wake = -1;
	status_t dummy;
	wait_for_thread(fPollThread, &dummy);
	fPollThread = -1;
}


void
SoftwareUpdateView::_Poke(bool history)
{
	if (history)
		atomic_set(&fPoll.historyWanted, 1);
	if (fPoll.wake >= 0)
		release_sem(fPoll.wake);
}


void
SoftwareUpdateView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgUpdateStatus:
			_ShowStatus(*message);
			break;

		case kMsgRefreshPage:
			// The lock opened or closed.
			_UpdateControls();
			break;

		case kMsgUpdateTab:
			fPages->SetVisibleItem(fTabs->Value());
			if (Window() != NULL)
				Window()->PostMessage(kMsgAdminLockedParts);
			break;

		case kMsgRepositoriesChannelChanged:
			_Poke(false);
			break;

		case kMsgPageArguments:
		{
			// "--tab available|installed|repositories" from a program;
			// "--search <text>" from Settings' search, which opens the
			// Repositories tab when the text is one of its words.
			BStringList arguments;
			message->FindStrings("args", &arguments);
			for (int32 i = 0; i + 1 < arguments.CountStrings(); i++) {
				const BString& name = arguments.StringAt(i);
				const BString& value = arguments.StringAt(i + 1);
				if (name == "--tab") {
					if (value == "available")
						_SelectTab(kTabAvailable);
					else if (value == "installed")
						_SelectTab(kTabInstalled);
					else if (value == "repositories")
						_SelectTab(kTabRepositories);
				} else if (name == "--search"
					&& RepositoriesTab::MatchesSearch(value.String(),
						fPageWords.String())) {
					_SelectTab(kTabRepositories);
				}
			}
			break;
		}

		case kMsgUpdateCheckNow:
			_Report(r5_update_check_now());
			_Poke(false);
			break;

		case kMsgUpdateInstall:
			_Report(r5_update_install());
			_Poke(false);
			break;

		case kMsgUpdateChannel:
			_Report(r5_update_set_channel(
				fTestChannel->Value() == B_CONTROL_ON));
			_Poke(false);
			break;

		case kMsgUpdateStateSelected:
			_UpdateControls();
			break;

		case kMsgUpdateGoBack:
		{
			BString when;
			BString state = _SelectedState(&when);
			if (state.IsEmpty())
				break;
			BString text;
			text.SetToFormat(B_TRANSLATE("R5 restarts with the system as it "
				"was before %s. Your files stay, and so do programs you "
				"installed since."), when.String());
			BAlert* alert = new BAlert(B_TRANSLATE("Go back"), text.String(),
				B_TRANSLATE("Go back and restart"), B_TRANSLATE("Cancel"),
				NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(1, B_ESCAPE);
			BMessage* answer = new BMessage(kMsgUpdateGoBackAnswer);
			answer->AddString("state", state);
			alert->Go(new BInvoker(answer, this));
			break;
		}

		case kMsgUpdateGoBackAnswer:
		{
			int32 which = message->GetInt32("which", 1);
			const char* state = message->GetString("state", NULL);
			if (which == 0 && state != NULL) {
				_Report(r5_update_go_back(state));
				_Poke(true);
			}
			break;
		}

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
SoftwareUpdateView::_SelectTab(int32 tab)
{
	fTabs->SetValue(tab);
	fPages->SetVisibleItem(tab);
}


void
SoftwareUpdateView::_Report(status_t status)
{
	if (status == B_OK)
		fActionError.Truncate(0);
	else if (status == B_NOT_ALLOWED)
		fActionError = B_TRANSLATE("Only an administrator can do that.");
	else if (status == B_NAME_NOT_FOUND)
		fActionError = B_TRANSLATE("The update service is not running.");
	else if (status == B_ENTRY_NOT_FOUND)
		fActionError = B_TRANSLATE("There is nothing to install.");
	else {
		fActionError.SetToFormat(B_TRANSLATE("That did not work: %s"),
			strerror(status));
	}
	_UpdateControls();
}


void
SoftwareUpdateView::_ShowStatus(const BMessage& update)
{
	BMessage history;
	if (update.FindMessage("history", &history) == B_OK)
		_ShowHistory(history);

	status_t error = update.GetInt32("error", B_ERROR);
	fHaveStatus = error == B_OK && update.FindMessage("status", &fStatus)
		== B_OK;

	const char* state = fHaveStatus
		? fStatus.GetString("state", R5_UPDATE_STATE_OFF) : R5_UPDATE_STATE_OFF;

	// Installed: the build that runs.
	BString installed;
	installed.SetToFormat(B_TRANSLATE("R5 %s • Build %d"), R5_OS_VERSION,
		(int)R5_OS_BUILD);
	const char* runningId = fHaveStatus
		? fStatus.GetString("running build id", "") : "";
	if (runningId[0] != '\0' && fStatus.GetBool("test", false))
		installed << " • " << runningId;
	const char* packageState = fHaveStatus
		? fStatus.GetString("package state", NULL) : NULL;
	if (packageState != NULL)
		installed << " • " << B_TRANSLATE("an earlier state");
	fInstalled->SetText(installed.String());

	// Channel.
	const char* file = fHaveStatus
		? fStatus.GetString("channel file", "none") : "none";
	BString channel;
	bool testKnown = false;
	bool testOn = false;
	if (!fHaveStatus)
		channel = B_TRANSLATE("Service not running");
	else if (strcmp(file, "on") == 0) {
		const char* url = fStatus.GetString("channel", NULL);
		if (fStatus.GetBool("test", false)) {
			channel.SetToFormat(B_TRANSLATE("Test channel, %s"),
				url != NULL ? url : "");
			testKnown = testOn = true;
		} else if (url != NULL)
			channel.SetToFormat(B_TRANSLATE("R5 updates, %s"), url);
		else
			channel = B_TRANSLATE("Set, but not in use");
	} else if (strcmp(file, "off") == 0) {
		testKnown = fStatus.GetBool("off test", false);
		channel = testKnown ? B_TRANSLATE("Test channel, off")
			: B_TRANSLATE("Off");
	} else
		channel = B_TRANSLATE("None");
	fChannel->SetText(channel.String());
	if (testKnown) {
		fTestChannel->SetValue(testOn ? B_CONTROL_ON : B_CONTROL_OFF);
		if (fTestChannel->IsHidden(fTestChannel))
			fTestChannel->Show();
	} else if (!fTestChannel->IsHidden(fTestChannel))
		fTestChannel->Hide();

	// Last check.
	time_t lastCheck = fHaveStatus
		? (time_t)fStatus.GetInt64("last check", 0) : 0;
	BString checked;
	if (lastCheck > 0) {
		checked.SetToFormat("%s · %s", time_text(lastCheck).String(),
			state_text(state));
	} else
		checked = state_text(state);
	fLastCheck->SetText(checked.String());

	// Available: the changed packages of a new build.
	fPackages->MakeEmpty();
	int64 total = 0;
	const char* name;
	for (int32 i = 0; fHaveStatus
			&& fStatus.FindString("package", i, &name) == B_OK; i++) {
		int64 size = fStatus.GetInt64("package size", i, 0);
		total += size;
		BString row;
		row.SetToFormat("%s — %s", name, size_text(size).String());
		fPackages->AddItem(new BStringItem(row.String()));
	}
	BString summary;
	const char* readyId = fHaveStatus
		? fStatus.GetString("ready build id", NULL) : NULL;
	if (readyId != NULL) {
		summary.SetToFormat(B_TRANSLATE("Build %d: %d changed packages, %s. "
			"%s"), (int)fStatus.GetInt32("ready build", 0),
			(int)fPackages->CountItems(), size_text(total).String(),
			state_text(state));
	} else
		summary = state_text(state);
	fSummary->SetText(summary.String());

	fRepositories->SetChannelStatus(fHaveStatus ? &fStatus : NULL);
	_UpdateControls();
}


void
SoftwareUpdateView::_ShowHistory(const BMessage& history)
{
	BString selected = _SelectedState(NULL);
	fHistory = history;
	fStates->MakeEmpty();
	const char* running = fHistory.GetString("running", NULL);
	const char* state;
	for (int32 i = 0; fHistory.FindString("state", i, &state) == B_OK; i++) {
		BString row;
		row.SetToFormat(B_TRANSLATE("%s — %s, %s"),
			time_text((time_t)fHistory.GetInt64("time", i, 0)).String(),
			fHistory.GetString("packages", i, ""),
			size_text(fHistory.GetInt64("size", i, 0)).String());
		if (running != NULL && strcmp(running, state) == 0)
			row << " " << B_TRANSLATE("(runs now)");
		fStates->AddItem(new BStringItem(row.String()));
		if (selected == state)
			fStates->Select(i);
	}
}


BString
SoftwareUpdateView::_SelectedState(BString* when) const
{
	int32 index = fStates->CurrentSelection();
	const char* state;
	if (index < 0 || fHistory.FindString("state", index, &state) != B_OK)
		return BString();
	if (when != NULL)
		*when = time_text((time_t)fHistory.GetInt64("time", index, 0));
	return BString(state);
}


void
SoftwareUpdateView::_UpdateControls()
{
	bool admin = fContext != NULL && fContext->AdminChangeAllowed();
	const char* state = fHaveStatus
		? fStatus.GetString("state", R5_UPDATE_STATE_OFF) : R5_UPDATE_STATE_OFF;
	bool channelOn = fHaveStatus
		&& strcmp(fStatus.GetString("channel file", ""), "on") == 0;
	bool test = fHaveStatus && fStatus.GetBool("test", false);
	bool busy = strcmp(state, R5_UPDATE_STATE_CHECKING) == 0
		|| strcmp(state, R5_UPDATE_STATE_DOWNLOADING) == 0
		|| strcmp(state, R5_UPDATE_STATE_INSTALLING) == 0
		|| strcmp(state, R5_UPDATE_STATE_RESTARTING) == 0;

	r5_admin_enable_locked(fCheckNow, channelOn && !busy, admin);
	// The test channel installs at once; elsewhere the build waits for
	// this button (docs/design/INSTALL-UPDATE.md).
	r5_admin_enable_locked(fInstall, !test
		&& strcmp(state, R5_UPDATE_STATE_READY) == 0, admin);
	r5_admin_enable_locked(fTestChannel, !busy, admin);

	BString when;
	BString selected = _SelectedState(&when);
	const char* running = fHistory.GetString("running", NULL);
	bool runsNow = running != NULL && selected == running;
	if (selected.IsEmpty())
		fGoBack->SetLabel(B_TRANSLATE("Go back…"));
	else {
		BString label;
		label.SetToFormat(B_TRANSLATE("Go back to before %s…"), when.String());
		fGoBack->SetLabel(label.String());
	}
	r5_admin_enable_locked(fGoBack, !selected.IsEmpty() && !runsNow && !busy,
		admin);

	fRepositories->UpdateControls();

	// One red note: what an action answered, else why the last check failed.
	BString problem = fActionError;
	if (problem.IsEmpty() && fHaveStatus
		&& strcmp(state, R5_UPDATE_STATE_FAILED) == 0) {
		problem = fStatus.GetString("error", "");
	}
	if (problem.IsEmpty()) {
		if (!fNote->IsHidden(fNote))
			fNote->Hide();
	} else {
		fNote->SetText(problem.String());
		if (fNote->IsHidden(fNote))
			fNote->Show();
	}
}


//	#pragma mark - the module


class SoftwareUpdateModule : public SettingsModule,
	public SettingsRemadePage {
public:
								SoftwareUpdateModule()
									:
									fView(NULL)
								{
									// The page's own words. Search finds
									// the Repositories tab by the rest
									// (RepositoriesTab::MatchesSearch()).
									fPageWords = B_TRANSLATE_COMMENT(
										"update updates software install "
										"restart build channel test version "
										"go back earlier state",
										"Search words, separated by spaces. "
										"Keep the English words and add words "
										"in your language.");
									fKeywords = fPageWords;
									fKeywords << " " << B_TRANSLATE_COMMENT(
										"repositories repository package "
										"sources software sources pkgman",
										"Search words of the Repositories tab, "
										"separated by spaces. Keep the English "
										"words and add words in your "
										"language.");
								}

	virtual	const char*			Identifier() const { return "softwareupdate"; }
	virtual	const char*			Name() const
		{ return B_TRANSLATE("Software update"); }
	virtual	const char*			Category() const { return "about"; }
	virtual	const char*			Description() const
		{ return B_TRANSLATE("Updates, earlier versions and repositories"); }
	virtual	const char*			Keywords() const
		{ return fKeywords.String(); }
	virtual	bool				RequiresAdmin() const { return true; }
	// Every change is written at once; Revert and Defaults are the
	// Repositories tab's (#5702).
	virtual	bool				CanSave() const { return true; }

	virtual	BView*				CreateView(SettingsContext* context, BRect)
	{
		BString words(Name());
		words << " " << fPageWords;
		fView = new SoftwareUpdateView(context, &fView, words.String());
		return fView;
	}

	virtual	status_t			LoadSettings(SettingsContext*) { return B_OK; }
	virtual	status_t			SaveSettings(SettingsContext*) { return B_OK; }
	virtual	status_t			RevertSettings(SettingsContext*)
	{
		if (fView == NULL)
			return B_OK;
		return fView->Repositories()->Revert();
	}
	virtual	bool				IsModified() const
	{
		return fView != NULL && fView->Repositories()->IsModified();
	}
	virtual	bool				CanApplyDefaults() const
	{
		return fView != NULL && fView->Repositories()->CanApplyDefaults();
	}
	virtual	status_t			ApplyDefaults(SettingsContext*)
	{
		if (fView == NULL)
			return B_OK;
		return fView->Repositories()->ApplyDefaults();
	}
	virtual	bool				CanRemakePage(BView* page) const
	{
		(void)page;
		return fView == NULL || !fView->Repositories()->IsBusy();
	}
	virtual	void				SavePageState(BView* page,
									BMessage* state) const
	{
		(void)page;
		if (fView != NULL)
			fView->Repositories()->SaveOpened(state);
	}
	virtual	void				RestorePageState(BView* page,
									const BMessage& state)
	{
		(void)page;
		if (fView != NULL)
			fView->Repositories()->RestoreOpened(state);
	}

private:
			SoftwareUpdateView*	fView;
			BString				fPageWords;
			BString				fKeywords;
};


extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new SoftwareUpdateModule();
}
