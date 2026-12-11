/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef SENDAN_MAIN_WINDOW_H
#define SENDAN_MAIN_WINDOW_H


#include <E-mail.h>
#include <Window.h>

#include <map>
#include <set>

#include "MailStore.h"


class BBitmap;
class BMenu;
class BMenuBar;
class BMenuField;
class BMenuItem;
class BMessageRunner;
class BStringView;
class ReadingView;
class QueryRelay;

namespace BAppearanceKit {
	class BChromeMenuBar;
	class BChromeView;
	class BToolButton;
	class BSourceListView;
	class BSummaryListItem;
	class BSummaryListView;
	class BSummaryTitleView;
	class BTextField;
}


// Sendan's window: the accounts and their folders with the queries under
// them, the messages of what is chosen there, and the message that is
// chosen in the list (docs/design/MAIL.md, the main window).
class MainWindow : public BWindow {
public:
								MainWindow(const BMessage& settings);
	virtual						~MainWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MenusBeginning();
	virtual	void				Show();
	virtual	bool				QuitRequested();
			// Sendan's other windows have closed: this one may too.
			void				AllowQuit();

			void				QueryUpdate(int32 relay, BMessage* message);

private:
			BMenuBar*			_BuildMenu();
			void				_BuildToolBar();
			void				_BuildSources();
			void				_UpdateCounts();
			void				_RebuildQueriesMenu();
			void				_SelectSource(const char* id);
			void				_ShowSource(MailSource* source);
			void				_Search();
			bool				_MatchesFilter(const MailRecord* record)
									const;
			MailSource*			_FolderSourceFor(const node_ref& folder)
									const;
			MailSource*			_FolderSource(int32 account, int32 rank)
									const;
			int32				_AccountOf(const MailRecord* record) const;
			void				_FillMoveMenu(const MailRecord* record);
			void				_MoveTo(const entry_ref& ref,
									const MailSource* folder);
			void				_Junk(MailRecord* record);
			void				_FillList();
			void				_DeleteItems();
			BAppearanceKit::BSummaryListItem* _MakeItem(MailRecord* record);
			void				_ApplyLayoutTitles();
			void				_SetRowLayout(int32 layout);
			void				_AddRecords(const BMessage* batch);
			void				_UpdateItem(MailRecord* record);
			void				_RemoveRecord(const node_ref& node);
			void				_FolderChanged(BMessage* message);
			void				_UpdateStatus();
			void				_UpdateActions();
			void				_ShowSelection();
			MailRecord*			_SelectedRecord() const;
			MailRecord*			_RecordAt(int32 index) const;
			void				_MarkRead(MailRecord* record, read_flags flag);
			void				_ToggleFlag(MailRecord* record);
			void				_Trash(MailRecord* record);
			void				_Step(int32 step, bool unreadOnly);
			BString				_WhenText(time_t when) const;
			void				_SaveSettings();
			void				_UpdateGlass();
			void				_AddToolButton(uint32 command, int32 icon,
									const char* label, const char* tip,
									float side);
			void				_SetActionEnabled(uint32 command,
									bool enabled);
			void				_SetActionVisible(uint32 command,
									bool visible);

			BMenu*				fQueriesMenu;
			BMenuItem*			fRoomyItem;
			BMenuItem*			fCompactItem;
			BMenuItem*			fConversationsItem;
			BMenuItem*			fMarkReadItem;
			BMenuItem*			fMarkUnreadItem;
			BMenuItem*			fFlagItem;
			BMenu*				fMoveMenu;
			BMenuItem*			fJunkItem;
			BAppearanceKit::BTextField* fSearch;
			BMenuField*			fSearchScope;
			BMenuItem*			fSearchAllItem;
			BString				fFilter;
			MailSource			fSearchSource;
			BString				fSearchReturnId;
			BAppearanceKit::BChromeMenuBar* fMenuBar;
			BAppearanceKit::BChromeView* fToolBar;
			std::map<uint32, BAppearanceKit::BToolButton*> fToolButtons;
			BAppearanceKit::BSourceListView* fSources;
			BAppearanceKit::BSummaryTitleView* fTitles;
			BAppearanceKit::BSummaryListView* fList;
			ReadingView*		fReading;
			BStringView*		fStatus;

			BObjectList<MailSource, true> fSourceList;
			MailSource*			fSource;
			bool				fQuitAllowed;
			MailLoader*			fLoader;
			UnreadCounter*		fCounter;
			QueryRelay*			fListRelay;
			QueryRelay*			fCounterRelay;
			int32				fGeneration;
			bool				fLoading;
			std::map<node_ref, MailRecord*> fRecords;
			node_ref			fWatchedFolder;
			node_ref			fQueriesFolder;
			std::set<node_ref>	fAccountRoots;
			BBitmap*			fMailIcon;
			BBitmap*			fClipMark;
			BBitmap*			fFlagMark;
			BMessageRunner*		fReadRunner;
			BMessageRunner*		fSearchRunner;
			int32				fSortColumn;
			bool				fSortAscending;
			bool				fConversations;
			BMessage			fPrintSettings;
};


#endif	// SENDAN_MAIN_WINDOW_H
