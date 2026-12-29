/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef APP_LIST_VIEW_H
#define APP_LIST_VIEW_H


#include <ListItem.h>
#include <ListView.h>
#include <String.h>

#include <set>
#include <vector>

#include "ScreenshotCoordinate.h"


class BBitmap;
class Model;
class StoreCatalog;


/*!	One row of the store's lists (search results, Installed, Updates,
	Versions): the app's icon, its name with the faint "Made for R5", one
	line, a few columns and buttons of its own. A row with a detail text
	opens to show it when it is chosen.

	In a table (AppListView::SetTable()) the columns sit left-aligned at
	the widths given, under a BSummaryTitleView with the same widths, and
	the buttons in a part of their own at the right (the mockup's .vtab),
	as wide as AppListView::ActionsWidth().
	With screenshots (AppListView::SetShowsScreenshots()) a row shows the
	app's first two screenshots and one button (the mockup's search).
*/
class AppRowItem : public BListItem {
public:
	enum action_style {
		ACTION_PLAIN	= 0,
		ACTION_ACCENT	= 1,
		ACTION_LINK		= 2
	};
	enum column_style {
		COLUMN_PLAIN	= 0,
		COLUMN_RATING	= 1,
		COLUMN_DOWNLOAD	= 2
			// the note is what comes with the app, read from the busy
			// source when it is drawn (StoreCatalog::RequiresNote())
	};

								AppRowItem(const char* packageName,
									const char* title, const char* line);
	virtual						~AppRowItem();

			const BString&		PackageName() const;
			void				SetDepot(const char* depot);
			const BString&		Depot() const;
			void				SetMadeForR5(bool madeForR5);
			void				SetLineNote(const char* note,
									bool accent = false);
				// a small line under the name, such as "The store's pick"
				// (accent) or "newer, not tested on R5"
			void				AddColumn(const char* text, float width);
				// width in pixels at 12 points
			void				AddColumn(const char* text, float width,
									const char* note,
									column_style style = COLUMN_PLAIN);
				// a small gray note under the text ("96 ratings"); a
				// rating is bold after HaikuDepot's blue star
			void				AddAction(const char* label, uint32 what,
									bool accent = false);
			void				AddAction(const char* label, uint32 what,
									action_style style);
			void				SetActionsEnabled(bool enabled);
				// gray buttons that send nothing, as the app page's Install
				// when its source cannot install
			void				SetActionNote(const char* note);
				// a small gray line under the buttons, at their right
				// ("Installed")
			void				SetDetail(const char* detail,
									const char* title = NULL);
				// what shows when the row opens, under a bold title
			bool				HasDetail() const;
			void				SetOpen(bool open);
			bool				IsOpen() const;
			void				SetDimmed(bool dimmed);
			// The search's words, marked in the name and the summary (the
			// mockup's <mark>); the colours of BSummaryListItem::SetMatch()
			void				SetMatch(const char* query);

			// The action under \a where (item coordinates), or -1.
			int32				ActionAt(BView* owner, BPoint where,
									BRect frame) const;
			uint32				ActionWhat(int32 index) const;
			// The room the buttons need, in pixels, with the space at both
			// sides; with \a busy also for every label the last one can
			// have while the app is busy.
			float				ActionsWidth(bool busy) const;

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

private:
	struct Column {
		BString			text;
		float			width;
		BString			note;
		column_style	style;
	};
	struct Action {
		BString			label;
		uint32			what;
		action_style	style;
	};

	static	float				_LabelWidth(const char* label, action_style style);
			float				_ActionWidth(BView* owner, int32 index) const;
			BString				_BusyLabel(BView* owner) const;
			BString				_ActionLabel(BView* owner, int32 index) const;
			float				_TextWidth(BView* owner) const;
			void				_DrawColumn(BView* owner, const Column& column,
									float left, BRect head, rgb_color text,
									rgb_color sub);
			BRect				_ActionFrame(BView* owner, BRect frame,
									int32 index) const;
			void				_LoadIcon(BView* owner);
			void				_DrawActions(BView* owner, BRect frame,
									rgb_color base);
			void				_DrawShots(BView* owner, BRect area,
									rgb_color base);
			void				_DrawDetail(BView* owner, float left,
									float top, rgb_color text,
									rgb_color sub);

			BString				fPackageName;
			BString				fDepot;
			BString				fTitle;
			BString				fLine;
			BString				fLineNote;
			bool				fLineNoteAccent;
			BString				fActionNote;
			BString				fDetail;
			BString				fDetailTitle;
			std::vector<Column>	fColumns;
			std::vector<Action>	fActions;
			BBitmap*			fIcon;
			bool				fIconTried;
			bool				fMadeForR5;
			bool				fOpen;
			bool				fDimmed;
			bool				fActionsEnabled;
			BString				fMatch;
			float				fMainHeight;
			std::vector<BString>
								fDetailLines;
			std::vector<BString>
								fLineLines;
				// the line over as many lines as it needs
				// (AppListView::SetWrapsLines())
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

			// The table look: the columns left-aligned at their widths and
			// the buttons in at least \a actionsWidth (pixels at 12 points)
			// at the right; 0 is the plain list.
			void				SetTable(float actionsWidth);
			// Keeps room for the buttons of a row like \a row, also while its
			// app is busy, so the buttons' part is as wide before an install
			// as during it. Called for each kind of row, after
			// SetBusySource() and before the width is asked for. \a extra is
			// the room, in pixels, for a text that differs per row.
			void				ReserveActions(const AppRowItem& row,
									float extra = 0);
			// The buttons' part in pixels, for the rows and the titles over
			// them: the width of SetTable(), or 90 at 12 points with
			// screenshots, and more when the reserved buttons need it.
			float				ActionsWidth() const;
			bool				IsTable() const;
			void				SetIconsShown(bool shown);
			bool				IconsShown() const;
			void				SetQuietColumns(bool quiet);
			bool				QuietColumns() const;
			// The icon's side (pixels at 12 points); 0 is 32, or 40 with
			// screenshots.
			void				SetIconSide(float side);
			float				IconSide() const;
			// In a table, the line under the name over two lines when it
			// is longer than the name column; a longer one ends in "…" on
			// the second (the category page).
			void				SetWrapsLines(bool wraps);
			bool				WrapsLines() const;
			// In a table, the room above and under a row's text (pixels at
			// 12 points); 7 when not set.
			void				SetRowInset(float inset);
			float				RowInset() const;

			// Two screenshots on every row (the search results). The rows
			// that are drawn without theirs ask for them: the list sends
			// MSG_STORE_WANT_SCREENSHOTS to its target once, and
			// WantedScreenshots() says which.
			void				SetShowsScreenshots(StoreCatalog* catalog);
			StoreCatalog*		Catalog() const;
			void				WantScreenshot(
									const ScreenshotCoordinate& coordinate);
			std::vector<ScreenshotCoordinate>
								WantedScreenshots();
			void				ScreenshotCached(
									const ScreenshotCoordinate& coordinate);

			// The catalog whose busy labels the rows show (an install
			// that waits or runs); NULL for none.
			void				SetBusySource(StoreCatalog* catalog);
			StoreCatalog*		BusySource() const;

			void				SetEmptyText(const char* text);

	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float newWidth, float newHeight);
	virtual	void				MouseDown(BPoint where);
	virtual	void				SelectionChanged();
	virtual	void				AttachedToWindow();
	virtual	status_t			Invoke(BMessage* message = NULL);

			// Removes and deletes every row.
			void				MakeEmptyAndDelete();

private:
			void				_SendAction(AppRowItem* item, uint32 what);

			Model*				fModel;
			StoreCatalog*		fCatalog;
			StoreCatalog*		fBusySource;
			bool				fContextMenu;
			bool				fOpensApp;
			float				fActionsWidth;
			float				fReservedActions;
			bool				fIconsShown;
			bool				fQuietColumns;
			float				fIconSide;
			bool				fWrapsLines;
			float				fRowInset;
			float				fMeasuredWidth;
				// the width the rows were last measured at (SetWrapsLines())
			bool				fWantPosted;
			std::vector<ScreenshotCoordinate>
								fWanted;
			std::set<BString>	fAsked;
			BString				fEmptyText;
			int32				fOpenIndex;
};


/*!	The place in a list while its rows are made again with the same
	contents (a package changed, an app was installed): the chosen row, a
	detail that is open, and how far it is scrolled. On the stack around
	the filling; it is put back when it goes.
*/
class AppListPlace {
public:
								AppListPlace(AppListView* list);
								~AppListPlace();

private:
			AppListView*		fList;
			BString				fPackageName;
			BString				fDepot;
			BPoint				fTop;
};


#endif // APP_LIST_VIEW_H
