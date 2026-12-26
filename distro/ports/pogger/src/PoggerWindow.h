/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Pogger: feeds, articles and the text.
 */
#ifndef POGGER_WINDOW_H
#define POGGER_WINDOW_H


#include <Window.h>

#include <map>
#include <set>
#include <vector>

#include "Pogger.h"
#include "Store.h"
#include "WindowParts.h"


class BMessageRunner;
class BStringView;
class ReadingPane;

namespace BAppearanceKit {
	class BChromeView;
	class BSourceListView;
	class BSummaryListItem;
	class BSummaryListView;
	class BTextField;
	class BToolButton;
}


class PoggerWindow : public BWindow {
public:
								PoggerWindow();
	virtual						~PoggerWindow();

	virtual	void				Show();
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			// building
			void				_BuildToolBar();
			void				_UpdateIcons();
			void				_RestoreFrame();
			void				_SaveFrame();

			// feeds
			void				_LoadFeeds();
			void				_ShowFeeds();
			void				_UpdateCounts();
			void				_SelectSource(const char* id);
			const Subscription*	_SelectedFeed() const;
			void				_ChangeFeed(const BMessage& message);
			void				_AskRemoveFeed();
			void				_RemoveFeed(const BMessage& message);

			// articles
			void				_LoadArticles();
			void				_ArticlesLoaded(const BMessage& message);
			void				_ShowArticles();
			void				_ShowSelection();
			void				_ShowEmpty();
			bool				_IsShown(const Article& article) const;
			Article*			_ArticleAt(int32 index);
			Article*			_SelectedArticle();
			void				_SetUnread(Article& article, bool unread,
									int32 index);
			void				_ToggleRead(int32 index);
			void				_MarkAllRead();
			void				_Trash(int32 index);
			void				_OpenInBrowser();

			// the rest
			void				_Update();
			void				_UpdateDone(const BMessage& message);
			void				_Watch();
			void				_FolderChanged();
			void				_ShowMenu();
			void				_ShowArticleMenu(BPoint where);
			void				_ShowSide(BWindow* window);

			Settings			fSettings;
			std::vector<Subscription> fFeeds;
			std::vector<Article> fArticles;
			std::set<ino_t>		fKeep;
				// read while they are in the list of what is unread
			BString				fSource;
				// the id of what is chosen at the left
			ino_t				fShown;
				// the article in the reading pane
			entry_ref			fOpenFirst;
				// one that Tracker asked for, before the list was there
			int32				fGeneration;
			bool				fLoaded;

			BAppearanceKit::BChromeView* fToolBar;
			BAppearanceKit::BToolButton* fAddButton;
			BAppearanceKit::BToolButton* fUpdateButton;
			BAppearanceKit::BToolButton* fMoreButton;
			BStringView*		fStatus;
			BAppearanceKit::BTextField* fSearch;
			BAppearanceKit::BSourceListView* fSources;
			BAppearanceKit::BSummaryListView* fList;
			ReadingPane*		fReading;
			BMessageRunner*		fReloadRunner;
			UpdaterCall			fCall;
};


#endif	// POGGER_WINDOW_H
