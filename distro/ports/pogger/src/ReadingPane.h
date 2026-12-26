/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One article, to read.
 */
#ifndef READING_PANE_H
#define READING_PANE_H


#include <String.h>
#include <View.h>


class BButton;
class BGroupView;
class BScrollView;
class BStringView;
class BTextView;

struct Article;


class ReadingPane : public BView {
public:
								ReadingPane(BMessage* open, BMessage* add);

			void				ShowArticle(const Article& article);
			// A line in the middle, with a button to add a feed or not.
			void				ShowEmpty(const char* text, bool canAdd);
			// The web page of what is shown.
			const BString&		Address() const { return fAddress; }

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_SetVisible(BView* view, bool visible);
			void				_SetText();

			BString				fAddress;
			BString				fTitle;
			BString				fAbout;
			BString				fBody;
			BTextView*			fText;
			BScrollView*		fSheet;
			BButton*			fOpen;
			BGroupView*			fArticleBox;
			BStringView*		fEmpty;
			BButton*			fAdd;
			BGroupView*			fEmptyBox;
};


#endif	// READING_PANE_H
