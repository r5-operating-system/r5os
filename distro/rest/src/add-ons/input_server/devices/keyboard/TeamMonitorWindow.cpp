/*
 * Copyright 2004-2020, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 *		Axel Doerfler, axeld@pinc-software.de
 *		Pawan Yerramilli, me@pawanyerramilli.com
 */

//!	Keyboard input server addon

#include "TeamMonitorWindow.h"

#include <set>
#include <stdio.h>

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <GroupLayoutBuilder.h>
#include <IconView.h>
#include <LayoutBuilder.h>
#include <LocaleRoster.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Roster.h>
#include <ScrollView.h>
#include <Screen.h>
#include <SpaceLayoutItem.h>
#include <String.h>
#include <StringFormat.h>
#include <StringView.h>

#include <syscalls.h>
#include <syscall_process_info.h>
#include <tracker_private.h>

#include "KeyboardInputDevice.h"
#include "TeamListItem.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <pwd.h>
#include <string.h>

#include <List.h>
#include <OS.h>
#include <R5Admin.h>
#include <StringList.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Team monitor"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// When the window was last shown (Enable()). A key from before then went to
// another window, maybe one of another program, which knows its id.
static bigtime_t sShownTime = 0;


// Accounts and privilege audit P1 (9 Dec 2026). Login removes the shown
// person's name from its session file on Sign in, behind the lock and while
// it switches people, so no shown person means no team monitor.
bool
team_monitor_get_session(TeamMonitorSession& session)
{
	session.shown = false;
	session.uid = (uid_t)-1;
	session.administrator = false;
	session.othersSignedIn = false;

	BString login;
	if (r5_admin_active_session(login) != B_OK || login.Length() == 0)
		return false;

	struct passwd entry;
	struct passwd* result = NULL;
	char buffer[2048];
	if (getpwnam_r(login.String(), &entry, buffer, sizeof(buffer), &result)
			!= 0 || result == NULL || result->pw_uid == 0) {
		return false;
	}

	session.uid = result->pw_uid;
	session.administrator = r5_admin_in_admin_group(login.String());

	BStringList logins;
	r5_admin_signed_in_sessions(logins);
	for (int32 i = 0; i < logins.CountStrings(); i++) {
		if (logins.StringAt(i) != login) {
			session.othersSignedIn = true;
			break;
		}
	}
	session.shown = true;
	return true;
}
// SPDX-SnippetEnd


TeamMonitorWindow* gTeamMonitorWindow = NULL;


struct TeamQuitter {
	team_id team;
	thread_id thread;
	BLooper* window;
};


status_t
QuitTeamThreadFunction(void* data)
{
	TeamQuitter* teamQuitter = reinterpret_cast<TeamQuitter*>(data);
	if (teamQuitter == NULL)
		return B_ERROR;

	status_t status;
	BMessenger messenger(NULL, teamQuitter->team, &status);
	if (status != B_OK)
		return status;

	BMessage message(B_QUIT_REQUESTED);
	BMessage reply;

	messenger.SendMessage(&message, &reply, 3000000, 3000000);

	bool result;
	if (reply.what != B_REPLY
		|| reply.FindBool("result", &result) != B_OK
		|| result == false) {
		message.what = kMsgQuitFailed;
		message.AddPointer("TeamQuitter", teamQuitter);
		message.AddInt32("error", reply.what);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The window frees the pointer: only its own thread may say so.
		r5_admin_mark_local(&message);
		// SPDX-SnippetEnd
		if (teamQuitter->window != NULL)
			teamQuitter->window->PostMessage(&message);
		return reply.what;
	}

	return B_OK;
}


filter_result
FilterLocaleChanged(BMessage* message, BHandler** target,
	BMessageFilter *filter)
{
	if (message->what == B_LOCALE_CHANGED && gTeamMonitorWindow != NULL)
		gTeamMonitorWindow->LocaleChanged();

	return B_DISPATCH_MESSAGE;
}


filter_result
FilterKeyDown(BMessage* message, BHandler** target,
	BMessageFilter *filter)
{
	if (message->what == B_KEY_DOWN && gTeamMonitorWindow != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Review A: the window is input_server's (uid 0) and its port is
		// open to every team. It takes no typing, so every key must be a
		// key input_server sent from the keyboard, with these characters,
		// since the window was shown: a sent 'k' with a team picked by sent
		// arrow keys killed a system team. Asking only whether some key with
		// that "key" was down let a program send arrows and 'k' as the
		// Control key while the administrator held it (review A follow-up).
		if (!r5_admin_event_is_real(message)
			|| message->GetInt64("when", 0) < sShownTime) {
			return B_SKIP_MESSAGE;
		}
		// SPDX-SnippetEnd
		if (gTeamMonitorWindow->HandleKeyDown(message))
			return B_SKIP_MESSAGE;
	}

	return B_DISPATCH_MESSAGE;
}


class TeamDescriptionView : public BView {
public:
							TeamDescriptionView();
	virtual					~TeamDescriptionView();

	virtual void			MessageReceived(BMessage* message);

			void			CtrlAltDelPressed(bool keyDown);

			void			SetItem(TeamListItem* item);
			TeamListItem*	Item() { return fItem; }

private:
			TeamListItem*	fItem;
			int32			fSeconds;
			BMessageRunner*	fRebootRunner;
			IconView*		fIconView;
			BCardLayout*	fLayout;
			BStringView*	fInfoTextView;

			BStringView*	fTeamName;
			BStringView*	fSysComponent;
			BStringView*	fQuitOverdue;
};


static const uint32 kMsgUpdate = 'TMup';
static const uint32 kMsgLaunchTerminal = 'TMlt';
const uint32 TM_CANCEL = 'TMca';
const uint32 TM_FORCE_REBOOT = 'TMfr';
const uint32 TM_KILL_APPLICATION = 'TMka';
const uint32 TM_QUIT_APPLICATION = 'TMqa';
const uint32 TM_RESTART_DESKTOP = 'TMrd';
const uint32 TM_SELECTED_TEAM = 'TMst';

static const uint32 kMsgRebootTick = 'TMrt';


TeamMonitorWindow::TeamMonitorWindow()
	:
	BWindow(BRect(0, 0, 350, 100), B_TRANSLATE("Team monitor"),
		B_TITLED_WINDOW_LOOK, B_MODAL_ALL_WINDOW_FEEL,
		B_NOT_MINIMIZABLE | B_NOT_ZOOMABLE | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE | B_AUTO_UPDATE_SIZE_LIMITS,
		B_ALL_WORKSPACES),
	fQuitting(false),
	fUpdateRunner(NULL)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	team_monitor_get_session(fSession);
	// SPDX-SnippetEnd

	BGroupLayout* layout = new BGroupLayout(B_VERTICAL);
	float inset = 10;
	layout->SetInsets(inset, inset, inset, inset);
	layout->SetSpacing(inset);
	SetLayout(layout);

	layout->View()->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fListView = new BOutlineListView("teams");
	fListView->SetSelectionMessage(new BMessage(TM_SELECTED_TEAM));

	BScrollView* scrollView = new BScrollView("scroll_teams", fListView,
		0, B_SUPPORTS_LAYOUT, false, true, B_FANCY_BORDER);
	scrollView->SetExplicitMinSize(BSize(B_SIZE_UNSET, 150));

	fKillButton = new BButton("kill", B_TRANSLATE("Kill application"),
		new BMessage(TM_KILL_APPLICATION));
	fKillButton->SetEnabled(false);

	fQuitButton = new BButton("quit", B_TRANSLATE("Quit application"),
		new BMessage(TM_QUIT_APPLICATION));
	fQuitButton->SetEnabled(false);

	fDescriptionView = new TeamDescriptionView;

	BButton* forceReboot = new BButton("force", B_TRANSLATE("Force reboot"),
		new BMessage(TM_FORCE_REBOOT));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fForceRebootButton = forceReboot;
	// SPDX-SnippetEnd

	fRestartButton = new BButton("restart", B_TRANSLATE("Restart the desktop"),
		new BMessage(TM_RESTART_DESKTOP));

	BButton* openTerminal = new BButton("terminal",
		B_TRANSLATE("Open Terminal"), new BMessage(kMsgLaunchTerminal));

	fCancelButton = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(TM_CANCEL));
	SetDefaultButton(fCancelButton);

	BGroupLayoutBuilder(layout)
		.Add(scrollView, 10)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(0, 0, 0, 0)
			.Add(fKillButton)
			.Add(fQuitButton)
			.AddGlue()
			.End()
		.Add(fDescriptionView)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(0, 0, 0, 0)
			.Add(forceReboot)
			.AddGlue()
			.Add(fRestartButton)
			.AddGlue(inset)
			.Add(openTerminal)
			.Add(fCancelButton);

	CenterOnScreen();

	fRestartButton->Hide();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Review A: the messages that end teams, restart, or start a program
	// carry this team's mark, and MessageReceived() drops them without
	// it; another program could post them to this uid 0 window. Only a
	// real click reaches the buttons (r5_admin_new_input_filter()).
	BMessage* terminal = new BMessage(kMsgLaunchTerminal);
	r5_admin_mark_local(terminal);
	AddShortcut('T', B_COMMAND_KEY | B_OPTION_KEY, terminal);
	r5_admin_mark_local(fKillButton->Message());
	r5_admin_mark_local(fQuitButton->Message());
	r5_admin_mark_local(forceReboot->Message());
	r5_admin_mark_local(fRestartButton->Message());
	r5_admin_mark_local(openTerminal->Message());
	AddCommonFilter(r5_admin_new_input_filter());
	// SPDX-SnippetEnd
	AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));

	gLocalizedNamePreferred
		= BLocaleRoster::Default()->IsFilesystemTranslationPreferred();

	gTeamMonitorWindow = this;

	this->AddCommonFilter(new BMessageFilter(B_ANY_DELIVERY,
		B_ANY_SOURCE, B_KEY_DOWN, FilterKeyDown));

	if (be_app->Lock()) {
		be_app->AddCommonFilter(new BMessageFilter(B_ANY_DELIVERY,
			B_ANY_SOURCE, B_LOCALE_CHANGED, FilterLocaleChanged));
		be_app->Unlock();
	}
}


TeamMonitorWindow::~TeamMonitorWindow()
{
	while (fTeamQuitterList.ItemAt(0) != NULL) {
		TeamQuitter* teamQuitter = reinterpret_cast<TeamQuitter*>
			(fTeamQuitterList.RemoveItem((int32) 0));
		if (teamQuitter != NULL) {
			status_t status;
			wait_for_thread(teamQuitter->thread, &status);
			delete teamQuitter;
		}
	}
}


void
TeamMonitorWindow::MessageReceived(BMessage* msg)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	switch (msg->what) {
		case kMsgCtrlAltDelPressed:
		case kMsgLaunchTerminal:
		case TM_FORCE_REBOOT:
		case TM_KILL_APPLICATION:
		case TM_QUIT_APPLICATION:
		case kMsgQuitFailed:
		case TM_RESTART_DESKTOP:
			if (!r5_admin_is_local(msg))
				return;
			break;
	}
	// SPDX-SnippetEnd

	switch (msg->what) {
		case SYSTEM_SHUTTING_DOWN:
			fQuitting = true;
			break;

		case kMsgUpdate:
			_UpdateList();
			break;

		case kMsgCtrlAltDelPressed:
			bool keyDown;
			if (msg->FindBool("key down", &keyDown) != B_OK)
				break;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Holding the keys restarts only for someone who may restart.
			if (!_MayForceReboot())
				keyDown = false;
			// SPDX-SnippetEnd
			fDescriptionView->CtrlAltDelPressed(keyDown);
			break;

		case kMsgDeselectAll:
			fListView->DeselectAll();
			break;

		case kMsgLaunchTerminal:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Audit P1: Login starts Terminal as the shown person. The
			// input_server is uid 0; be_roster->Launch() here gave a root
			// shell, also on Sign in and behind the lock.
			_LaunchInSession("terminal");
			// SPDX-SnippetEnd
			PostMessage(B_QUIT_REQUESTED);
			break;

		case TM_FORCE_REBOOT:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!_MayForceReboot())
				break;
			// SPDX-SnippetEnd
			_kern_shutdown(true);
			break;

		case TM_KILL_APPLICATION:
		{
			TeamListItem* item = dynamic_cast<TeamListItem*>(fListView->FullListItemAt(
				fListView->FullListCurrentSelection()));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (item != NULL && _MayEndTeam(item->GetInfo()->team)) {
			// SPDX-SnippetEnd
				kill_team(item->GetInfo()->team);
				_UpdateList();
			}
			break;
		}
		case TM_QUIT_APPLICATION:
		{
			TeamListItem* item = dynamic_cast<TeamListItem*>(fListView->FullListItemAt(
				fListView->FullListCurrentSelection()));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (item != NULL && _MayEndTeam(item->GetInfo()->team))
			// SPDX-SnippetEnd
				QuitTeam(item);
			break;
		}
		case kMsgQuitFailed:
			MarkUnquittableTeam(msg);
			break;

		case TM_RESTART_DESKTOP:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Audit P1: Login starts Tracker and Deskbar as the shown
			// person, not this uid 0 team.
			_LaunchInSession("desktop");
			// SPDX-SnippetEnd
			fRestartButton->Hide();
			SetDefaultButton(fCancelButton);
			break;
		}
		case TM_SELECTED_TEAM:
		{
			fKillButton->SetEnabled(fListView->FullListCurrentSelection() >= 0);
			TeamListItem* item = dynamic_cast<TeamListItem*>(fListView->FullListItemAt(
				fListView->FullListCurrentSelection()));
			fDescriptionView->SetItem(item);
			fQuitButton->SetEnabled(item != NULL && item->IsApplication());
			break;
		}
		case TM_CANCEL:
			PostMessage(B_QUIT_REQUESTED);
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case B_FONTS_UPDATED:
			_FontsChanged();
			BWindow::MessageReceived(msg);
			break;
		// SPDX-SnippetEnd

		default:
			BWindow::MessageReceived(msg);
			break;
	}
}


void
TeamMonitorWindow::Show()
{
	fListView->MakeFocus();
	BWindow::Show();
}


bool
TeamMonitorWindow::QuitRequested()
{
	Disable();
	return fQuitting;
}


void
TeamMonitorWindow::Enable()
{
	if (Lock()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Audit P1: never on Sign in or behind the lock.
		if (!_RefreshSession()) {
			if (!IsHidden())
				Disable();
			Unlock();
			return;
		}
		// SPDX-SnippetEnd
		if (IsHidden()) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The input_server is uid 0, so this window is on Login's own
			// desktop, not on the person's. Login shows that desktop (the
			// secure screen, as for the administrator prompt; owner's
			// choice, 9 Dec 2026) and goes back when the window closes.
			_LaunchInSession("open");
			// Keys count from here (FilterKeyDown()).
			sShownTime = system_time();
			// SPDX-SnippetEnd
			BMessage message(kMsgUpdate);
			fUpdateRunner = new BMessageRunner(this, &message, 1000000LL);

			_UpdateList();
			Show();
		}
		Unlock();
	}

	// Not sure why this is needed, but without it the layout isn't correct
	// when the window is first shown and the buttons at the bottom aren't
	// visible.
	InvalidateLayout();
}


void
TeamMonitorWindow::Disable()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool wasShown = !IsHidden();
	// SPDX-SnippetEnd
	delete fUpdateRunner;
	fUpdateRunner = NULL;
	Hide();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Back to the person's desktop (Login decides; not behind the lock).
	if (wasShown)
		_LaunchInSession("close");
	// SPDX-SnippetEnd
	fListView->DeselectAll();
	for (int32 i = 0; i < fListView->FullListCountItems(); i++) {
		TeamListItem* item = dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
		if (item != NULL)
			item->SetRefusingToQuit(false);
	}
}


void
TeamMonitorWindow::LocaleChanged()
{
	BLocaleRoster::Default()->Refresh();
	gLocalizedNamePreferred
		= BLocaleRoster::Default()->IsFilesystemTranslationPreferred();

	for (int32 i = 0; i < fListView->FullListCountItems(); i++) {
		TeamListItem* item
			= dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
		if (item != NULL)
			item->CacheLocalizedName();
	}
}


void
TeamMonitorWindow::QuitTeam(TeamListItem* item)
{
	if (item == NULL)
		return;

	TeamQuitter* teamQuitter = new TeamQuitter;
	teamQuitter->team = item->GetInfo()->team;
	teamQuitter->window = this;
	teamQuitter->thread = spawn_thread(QuitTeamThreadFunction,
		"team quitter", B_DISPLAY_PRIORITY, teamQuitter);

	if (teamQuitter->thread < 0) {
		delete teamQuitter;
		return;
	}

	fTeamQuitterList.AddItem(teamQuitter);

	if (resume_thread(teamQuitter->thread) != B_OK) {
		fTeamQuitterList.RemoveItem(teamQuitter);
		delete teamQuitter;
	}
}


void
TeamMonitorWindow::MarkUnquittableTeam(BMessage* message)
{
	if (message == NULL)
		return;

	int32 reply;
	if (message->FindInt32("error", &reply) != B_OK)
		return;

	TeamQuitter* teamQuitter;
	if (message->FindPointer("TeamQuitter",
		reinterpret_cast<void**>(&teamQuitter)) != B_OK)
		return;

	for (int32 i = 0; i < fListView->FullListCountItems(); i++) {
		TeamListItem* item
			= dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
		if (item != NULL && item->GetInfo()->team == teamQuitter->team) {
			item->SetRefusingToQuit(true);
			fListView->Select(i);
			fListView->InvalidateItem(i);
			fDescriptionView->SetItem(item);
			break;
		}
	}

	fTeamQuitterList.RemoveItem(teamQuitter);
	delete teamQuitter;
}


bool
TeamMonitorWindow::HandleKeyDown(BMessage* msg)
{
	uint32 rawChar = msg->FindInt32("raw_char");
	uint32 modifier = msg->FindInt32("modifiers");

	// Ignore the system modifier namespace
	if ((modifier & (B_CONTROL_KEY | B_COMMAND_KEY))
			== (B_CONTROL_KEY | B_COMMAND_KEY))
		return false;

	bool quit = false;
	bool kill = false;
	switch (rawChar) {
		case B_DELETE:
			if (modifier & B_SHIFT_KEY)
				kill = true;
			else
				quit = true;
			break;
		case 'q':
		case 'Q':
			quit = true;
			break;
		case 'k':
		case 'K':
			kill = true;
			break;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (quit || kill) {
		BMessage action(quit ? TM_QUIT_APPLICATION : TM_KILL_APPLICATION);
		r5_admin_mark_local(&action);
		PostMessage(&action);
		return true;
	}
	// SPDX-SnippetEnd

	return false;
}


void
TeamMonitorWindow::_UpdateList()
{
	bool changed = false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Audit P1: the screen was locked or another person is shown since the
	// last tick. Close, so nothing of this window stays over the lock.
	uid_t previousUid = fSession.uid;
	if (!_RefreshSession() || fSession.uid != previousUid) {
		Disable();
		return;
	}
	fForceRebootButton->SetEnabled(_MayForceReboot());
	// SPDX-SnippetEnd

	for (int32 i = 0; i < fListView->FullListCountItems(); i++) {
		TeamListItem* item = dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
		if (item != NULL)
			item->SetFound(false);
	}

	std::set<BString> paths;
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.team <=16)
			continue;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Audit P1 (owner's choice, 9 Dec 2026): a person sees only their
		// own programs; an administrator sees every program.
		if (!fSession.administrator && info.uid != fSession.uid)
			continue;
		// SPDX-SnippetEnd

		app_info ai;
		bool isApp = be_roster->GetRunningAppInfo(info.team, &ai) == B_OK;

		TeamListItem* item = fItemMap.Get(info.team);
		if (item != NULL && isApp == item->IsApplication()) {
			item->SetFound(true);
			paths.insert(BString(item->Path()->Path()));
			continue;
		}

		item = new TeamListItem(info);
		item->SetFound(true);

		TeamListItem* insertUnder = NULL;
		if (!isApp || paths.count(item->Path()->Path()) > 0) {
			int32 spawner_id = _kern_process_info(info.team, PARENT_ID);

			insertUnder = fItemMap.Get(spawner_id);
			while (insertUnder != NULL && !insertUnder->IsParent())
				insertUnder = dynamic_cast<TeamListItem*>(fListView->Superitem(insertUnder));

			if (insertUnder != NULL) {
				if (isApp && *insertUnder->Path() != *item->Path())
					insertUnder = NULL;
				else if (!insertUnder->Found())
					insertUnder = NULL;
			}
		}

		if (insertUnder != NULL)
			fListView->AddUnder(item, insertUnder);
		else {
			item->SetIsParent(true);
			fListView->AddItem(item,
				item->IsSystemServer() ? fListView->FullListCountItems() : 0);
			fListView->Collapse(item);
		}

		fItemMap.Put(info.team, item);
		paths.insert(BString(item->Path()->Path()));
		changed = true;
	}

	for (int32 i = fListView->FullListCountItems() - 1; i >= 0; i--) {
		TeamListItem* item = dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
		if (item != NULL && !item->Found()) {
			if (item == fDescriptionView->Item()) {
				fDescriptionView->SetItem(NULL);
				fKillButton->SetEnabled(false);
				fQuitButton->SetEnabled(false);
			}

			if (item->IsParent()) {
				for (int32 j = 0; j < fListView->CountItemsUnder(item, true); j++) {
					TeamListItem* child = dynamic_cast<TeamListItem*>(
						fListView->ItemUnderAt(item, true, j));
					if (child != NULL && !fItemMap.Get(child->GetInfo()->team)->Found())
						fItemMap.Remove(child->GetInfo()->team);
				}
			}

			if (!fItemMap.Get(item->GetInfo()->team)->Found())
				fItemMap.Remove(item->GetInfo()->team);
			delete fListView->RemoveItem(i);
			changed = true;
		}
	}

	if (changed)
		fListView->Invalidate();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Every signed-in person has a Tracker and a Deskbar: look at the
	// shown person's.
	bool desktopRunning = _SessionAppRunning(kTrackerSignature)
		&& _SessionAppRunning(kDeskbarSignature);
	// SPDX-SnippetEnd
	if (!desktopRunning && fRestartButton->IsHidden()) {
		fRestartButton->Show();
		SetDefaultButton(fRestartButton);
		fRestartButton->Parent()->Layout(true);
	}

	fRestartButton->SetEnabled(!desktopRunning);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
TeamMonitorWindow::_RefreshSession()
{
	return team_monitor_get_session(fSession);
}


//! Checked again at the moment of the click: the list may be a second old.
/*!	A system font changed (Haiku ticket 20002, R5 #3785). This window is
	made once when the input_server starts and is only hidden, never made
	again, so it follows the change here. The views already took the new
	font (BView::_R5FontsUpdated()); the list items made their icons at the
	old size (ComposeIconSize() follows the font), so they are made again.
	The selected team and the teams that refused to quit stay marked. A
	hidden window only drops its items: Enable() lists the teams again
	when it is shown.
*/
void
TeamMonitorWindow::_FontsChanged()
{
	team_id selected = -1;
	if (fDescriptionView->Item() != NULL)
		selected = fDescriptionView->Item()->GetInfo()->team;
	std::set<team_id> refusing;

	BList items;
	for (int32 i = 0; i < fListView->FullListCountItems(); i++) {
		TeamListItem* item
			= dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
		if (item == NULL)
			continue;
		if (item->IsRefusingToQuit())
			refusing.insert(item->GetInfo()->team);
		items.AddItem(item);
	}

	fDescriptionView->SetItem(NULL);
	fKillButton->SetEnabled(false);
	fQuitButton->SetEnabled(false);
	fListView->MakeEmpty();
	fItemMap.Clear();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete reinterpret_cast<TeamListItem*>(items.ItemAt(i));

	if (!IsHidden()) {
		_UpdateList();
		for (int32 i = 0; i < fListView->FullListCountItems(); i++) {
			TeamListItem* item
				= dynamic_cast<TeamListItem*>(fListView->FullListItemAt(i));
			if (item == NULL)
				continue;
			team_id team = item->GetInfo()->team;
			if (refusing.count(team) > 0)
				item->SetRefusingToQuit(true);
			if (team == selected) {
				// a child is only selectable with its parents expanded;
				// the selection shows it again (TM_SELECTED_TEAM)
				for (BListItem* parent = fListView->Superitem(item);
						parent != NULL; parent = fListView->Superitem(parent)) {
					fListView->Expand(parent);
				}
				int32 index = fListView->IndexOf(item);
				if (index >= 0)
					fListView->Select(index);
			}
		}
		fListView->Invalidate();
	}
	InvalidateLayout();
}


bool
TeamMonitorWindow::_MayEndTeam(team_id team)
{
	if (!_RefreshSession())
		return false;
	team_info info;
	if (get_team_info(team, &info) != B_OK)
		return false;
	return fSession.administrator || info.uid == fSession.uid;
}


//! An administrator may always restart; another person only when nobody
//! else is signed in, the rule of Login's own restart.
bool
TeamMonitorWindow::_MayForceReboot()
{
	if (!_RefreshSession())
		return false;
	return fSession.administrator || !fSession.othersSignedIn;
}


bool
TeamMonitorWindow::_SessionAppRunning(const char* signature) const
{
	BList teams;
	be_roster->GetAppList(signature, &teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_info info;
		if (get_team_info((team_id)(addr_t)teams.ItemAt(i), &info) == B_OK
			&& info.uid == fSession.uid) {
			return true;
		}
	}
	return false;
}


//! Login starts \a program ("terminal" or "desktop") as the person whose
//! desktop is shown. Login refuses when nobody is shown or the screen is
//! locked, and takes the request only from a uid 0 team.
void
TeamMonitorWindow::_LaunchInSession(const char* program)
{
	// "close" goes also when nobody is shown any more (the lock): Login
	// then only forgets that the team monitor was open.
	if (strcmp(program, "close") != 0 && !_RefreshSession())
		return;
	BMessenger login("application/x-vnd.Haiku-Login");
	BMessage request(kTeamMonitorLaunchRequest);
	request.AddString("program", program);
	request.AddInt32("uid", (int32)fSession.uid);
	BMessage reply;
	r5_admin_send(login, &request, &reply, 5000000LL);
}
// SPDX-SnippetEnd


//	#pragma mark -


TeamDescriptionView::TeamDescriptionView()
	:
	BView("description view", B_WILL_DRAW),
	fItem(NULL),
	fSeconds(4),
	fRebootRunner(NULL)
{
	fTeamName = new BStringView("team name", "team name");
	fTeamName->SetTruncation(B_TRUNCATE_BEGINNING);
	fTeamName->SetExplicitSize(BSize(StringWidth("x") * 60, B_SIZE_UNSET));
	fSysComponent = new BStringView("system component", B_TRANSLATE(
		"(This team is a system component)"));
	fQuitOverdue = new BStringView("quit overdue", B_TRANSLATE(
		"If the application will not quit you may have to kill it."));
	fQuitOverdue->SetFont(be_bold_font);

	fInfoTextView = new BStringView("info text", "");
	fInfoTextView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fInfoTextView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fIconView = new IconView();
	fIconView->SetExplicitAlignment(
		BAlignment(B_ALIGN_HORIZONTAL_UNSET, B_ALIGN_VERTICAL_CENTER));

	BView* teamPropertiesView = new BView("team properties", B_WILL_DRAW);
	teamPropertiesView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BGridLayout* layout = new BGridLayout();
	teamPropertiesView->SetLayout(layout);

	BLayoutBuilder::Grid<>(layout)
		.SetInsets(0)
		.SetSpacing(B_USE_ITEM_SPACING, 0)
		.AddGlue(0, 0)
		.Add(fIconView, 0, 1, 1, 3)
		.AddGlue(1, 0)
		.Add(fTeamName, 1, 2)
		.Add(fSysComponent, 1, 3)
		.Add(fQuitOverdue, 1, 4)
		.AddGlue(0, 5)
		.AddGlue(2, 1);

	fLayout = new BCardLayout();
	SetLayout(fLayout);
	fLayout->AddView(fInfoTextView);
	fLayout->AddView(teamPropertiesView);

	SetItem(NULL);
}


TeamDescriptionView::~TeamDescriptionView()
{
	delete fRebootRunner;
}


void
TeamDescriptionView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRebootTick:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Only this view's own runner counts the keys down (review A).
			if (fRebootRunner == NULL || !r5_admin_is_local(message))
				break;
			fSeconds--;
			if (fSeconds == 0) {
				BMessage reboot(TM_FORCE_REBOOT);
				r5_admin_mark_local(&reboot);
				Window()->PostMessage(&reboot);
			} else
				SetItem(fItem);
			// SPDX-SnippetEnd
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case B_FONTS_UPDATED:
			// the path field is 60 "x" wide in the new font (#3785)
			fTeamName->SetExplicitSize(BSize(StringWidth("x") * 60,
				B_SIZE_UNSET));
			BView::MessageReceived(message);
			break;
		// SPDX-SnippetEnd

		default:
			BView::MessageReceived(message);
	}
}


void
TeamDescriptionView::CtrlAltDelPressed(bool keyDown)
{
	if (!(keyDown ^ (fRebootRunner != NULL)))
		return;

	delete fRebootRunner;
	fRebootRunner = NULL;
	fSeconds = 4;

	if (keyDown) {
		Window()->PostMessage(kMsgDeselectAll);
		BMessage tick(kMsgRebootTick);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		r5_admin_mark_local(&tick);
		// SPDX-SnippetEnd
		fRebootRunner = new BMessageRunner(this, &tick, 1000000LL);
	}

	SetItem(NULL);
}


void
TeamDescriptionView::SetItem(TeamListItem* item)
{
	fItem = item;

	if (item == NULL) {
		if (fInfoTextView != NULL) {
			BFont font;
			fInfoTextView->GetFont(&font);
			font.SetFace(B_REGULAR_FACE);

			if (fRebootRunner != NULL && fSeconds < 4)
				font.SetFace(B_BOLD_FACE);

			fInfoTextView->SetFont(&font);

			static BStringFormat format(B_TRANSLATE("{0, plural,"
				"one{Hold CONTROL+ALT+DELETE for # second to reboot.}"
				"other{Hold CONTROL+ALT+DELETE for # seconds to reboot.}}"));
			BString text;
			format.Format(text, fSeconds);
			fInfoTextView->SetText(text);
		}
	} else {
		fTeamName->SetText(item->Path()->Path());

		if (item->IsSystemServer()) {
			if (fSysComponent->IsHidden(fSysComponent))
				fSysComponent->Show();
		} else {
			if (!fSysComponent->IsHidden(fSysComponent))
				fSysComponent->Hide();
		}

		if (item->IsRefusingToQuit()) {
			if (fQuitOverdue->IsHidden(fQuitOverdue))
				fQuitOverdue->Show();
		} else {
			if (!fQuitOverdue->IsHidden(fQuitOverdue))
				fQuitOverdue->Hide();
		}

		fIconView->SetIcon(item->LargeIcon());
	}

	if (fLayout == NULL)
		return;

	if (item == NULL)
		fLayout->SetVisibleItem((int32)0);
	else
		fLayout->SetVisibleItem((int32)1);

	Invalidate();
}
