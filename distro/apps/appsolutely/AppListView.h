/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef APP_LIST_VIEW_H
#define APP_LIST_VIEW_H


#include <ListItem.h>
#include <ListView.h>
#include <String.h>

#include <vector>


class BBitmap;
class Model;


/*!	One row of the store's lists (search results, Installed, Updates,
	Versions): the app's icon, its name with the faint "Made for R5", one
	line, a few columns at the right and buttons of its own. A row with a
	detail text opens to show it when it is chosen.
*/
class AppRowItem : public BListItem {
public:
								AppRowItem(const char* packageName,
									const char* title, const char* line);
	virtual						~AppRowItem();

			const BString&		PackageName() const;
			void				SetDepot(const char* depot);
			const BString&		Depot() const;
			void				SetMadeForR5(bool madeForR5);
			void				SetLineNote(const char* note);
				// a small gray line under the line, such as "newer, not
				// tested on R5"
			void				AddColumn(const char* text, float width);
			void				AddAction(const char* label, uint32 what,
									bool accent = false);
			void				SetDetail(const char* detail);
			bool				HasDetail() const;
			void				SetOpen(bool open);
			bool				IsOpen() const;
			void				SetDimmed(bool dimmed);

			// The action under \a where (item coordinates), or -1.
			int32				ActionAt(BPoint where, BRect frame) const;
			uint32				ActionWhat(int32 index) const;

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

private:
	struct Column {
		BString		text;
		float		width;
	};
	struct Action {
		BString		label;
		uint32		what;
		bool		accent;
	};

			float				_ActionWidth(const BFont& font,
									const Action& action) const;
			BRect				_ActionFrame(BRect frame, int32 index,
									const BFont& font) const;
			void				_LoadIcon(BView* owner);

			BString				fPackageName;
			BString				fDepot;
			BString				fTitle;
			BString				fLine;
			BString				fLineNote;
			BString				fDetail;
			std::vector<Column>	fColumns;
			std::vector<Action>	fActions;
			BBitmap*			fIcon;
			bool				fIconTried;
			bool				fMadeForR5;
			bool				fOpen;
			bool				fDimmed;
			std::vector<BString>
								fDetailLines;
};


/*!	The list of AppRowItems. A click on a row's button sends that
	button's message with "name" and "depot" to the target; a right click
	on an installed row offers "Show in Tracker" when asked.
*/
class AppListView : public BListView {
public:
								AppListView(const char* name, Model* model);

			Model*				StoreModel() const;
			void				SetContextMenuEnabled(bool enabled);
			// A click on a row opens its app page (a row with a detail
			// opens that first; a double click or Enter opens the page).
			// On by default; off for the versions of one app.
			void				SetOpensApp(bool opens);

			void				SetEmptyText(const char* text);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				SelectionChanged();
	virtual	void				AttachedToWindow();
	virtual	status_t			Invoke(BMessage* message = NULL);

			// Removes and deletes every row.
			void				MakeEmptyAndDelete();

private:
			void				_SendAction(AppRowItem* item, uint32 what);

			Model*				fModel;
			bool				fContextMenu;
			bool				fOpensApp;
			BString				fEmptyText;
			int32				fOpenIndex;
};


#endif // APP_LIST_VIEW_H
