/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Repositories tab of the Software update page (#5702).
 */
#ifndef R5_SETTINGS_REPOSITORIES_TAB_H
#define R5_SETTINGS_REPOSITORIES_TAB_H


#include <GroupView.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <StringList.h>

#include "RepositoriesSettings.h"


class BButton;
class BHandler;
class BColumnListView;
class BWindow;
class RepoRow;
class SettingsContext;
class TaskLooper;


// Sent to the page when the tab switched the R5 update channel, so the page
// asks the update service again at once.
static const uint32 kMsgRepositoriesChannelChanged = 'suRc';


// What the tab writes: the remembered list (Repositories_settings), the
// repository files of the computer, and the R5 update channel.
struct RepositoryState {
								RepositoryState();

			BStringList			names;
			BStringList			urls;
			BMessage			configs;
				// "name" and "data" (the file's bytes), one pair per
				// file in /boot/system/settings/package-repositories
			bool				channelKnown;
			bool				channelOn;
};


class RepositoriesTab : public BGroupView {
public:
								RepositoriesTab(SettingsContext* context,
									BHandler* page);
	virtual						~RepositoriesTab();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			// From the page's poll; NULL when the update service does not
			// answer.
			void				SetChannelStatus(const BMessage* status);
			void				UpdateControls();

			bool				IsModified() const;
			bool				CanApplyDefaults() const;
			status_t			Revert();
			status_t			ApplyDefaults();

			// A repository is being turned on or refreshed.
			bool				IsBusy() const;
			// What Revert puts back, for the tab that replaces this one.
			void				SaveOpened(BMessage* state) const;
			void				RestoreOpened(const BMessage& state);

	// True when a Settings search for "text" means this tab: the text is
	// in the tab's own search words and not in "pageWords", the words of
	// the rest of the page.
	static	bool				MatchesSearch(const char* text,
									const char* pageWords);

private:
			void				_InitList();
			RepoRow*			_AddRepo(const BString& name,
									const BString& url, bool enabled);
			void				_SaveList();
			void				_FindSiblings();
			void				_UpdateRow(RepoRow* row);
			void				_UpdateR5Row();
			void				_UpdateFromRepoConfig(RepoRow* row);
			RepoRow*			_SelectedRow() const;
			bool				_IsRow(RepoRow* row) const;
			bool				_Busy() const;

			void				_Toggle(RepoRow* row);
			void				_TurnOn(RepoRow* row);
			void				_TurnOff(RepoRow* row);
			void				_Remove(RepoRow* row);
			void				_AddManualRepository(const BString& url);
			void				_Refresh();
			void				_TaskCompleted(BMessage* message,
									bool withErrors);

			void				_Remember(const BString& name,
									const BString& url, const void* data,
									ssize_t size);
			bool				_Remembered(const BString& url,
									BString* name, const void** data,
									ssize_t* size) const;

			status_t			_ReadState(RepositoryState& state) const;
			status_t			_Apply(const RepositoryState& target);
			bool				_Same(const RepositoryState& a,
									const RepositoryState& b) const;
			void				_Changed();
			void				_Report(status_t status);

			SettingsContext*	fContext;
			BHandler*			fPage;
			BColumnListView*	fList;
			BButton*			fAdd;
			BButton*			fRemove;
			BButton*			fRefresh;
			TaskLooper*			fTaskLooper;
			BWindow*			fAddWindow;
			RepositoriesSettings fSettings;

			RepoRow*			fR5Row;
			BMessage			fChannel;
			bool				fChannelKnown;
			RepoRow*			fPendingRemove;
			BStringList			fRefreshPending;
			BMessage			fRefreshResult;
				// "name" -> bool "ok", after Refresh
			BMessage			fKnown;
				// "url", "name", "data": repository files seen, so a
				// repository that was turned off comes back without the
				// network

			bool				fModified;
			bool				fDefaultsDiffer;
			RepositoryState		fOpened;
			bool				fHaveOpened;
			RepositoryState		fDefaults;
			bool				fHaveDefaults;
};


#endif	// R5_SETTINGS_REPOSITORIES_TAB_H
