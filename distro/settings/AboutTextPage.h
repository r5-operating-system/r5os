/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Shared single-card document view for the About R5 sub-pages in Settings
 * (What's new, Credits, License info). Uses the Settings page scrollbar,
 * never a scroll view of its own.
 *
 * The height comes from the layout itself: a read-only BTextView reports
 * its height for a given width (BTextView::GetHeightForWidth), the BCard's
 * group layout adds its own insets, and this view's group layout passes
 * that on to PageScroller, which asks for the width it will really use.
 * Nothing here guesses an inset or a width.
 */
#ifndef R5_SETTINGS_ABOUT_TEXT_PAGE_H
#define R5_SETTINGS_ABOUT_TEXT_PAGE_H


#include "AboutContent.h"
#include "HyperTextView.h"

#include <Card.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <View.h>


typedef void (*about_fill_func)(HyperTextView* view,
	const R5About::TextColors& colors);


class AboutDocumentTextView : public HyperTextView {
public:
	AboutDocumentTextView(const char* name, about_fill_func filler)
		:
		HyperTextView(name),
		fFiller(filler),
		fColors(R5About::DefaultColors())
	{
		SetStylable(true);
		MakeEditable(false);
		SetWordWrap(true);
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		_Populate();
	}

	virtual void AttachedToWindow()
	{
		HyperTextView::AttachedToWindow();
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_COLORS_UPDATED) {
			R5About::TextColors next = R5About::DefaultColors();
			R5About::UpdateTextViewColors(this, fColors, next);
			fColors = next;
			SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
			Invalidate();
		} else if (message->what == B_FONTS_UPDATED) {
			fColors = R5About::DefaultColors();
			_Populate();
			InvalidateLayout();
		}
		HyperTextView::MessageReceived(message);
	}

private:
	void _Populate()
	{
		SetText("");
		if (fFiller != NULL)
			fFiller(this, fColors);
		// The builders end each section with empty lines. At the end of the
		// page they would leave a blank line above the card's bottom inset.
		int32 length = TextLength();
		int32 end = length;
		while (end > 0 && ByteAt(end - 1) == '\n')
			end--;
		if (end < length)
			Delete(end, length);
	}

	about_fill_func		fFiller;
	R5About::TextColors	fColors;
};


class AboutTextPageView : public BView {
public:
	AboutTextPageView(const char* name, about_fill_func filler)
		:
		BView(name, 0),
		fCard(NULL),
		fText(NULL)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		fCard = new BAppearanceKit::BCard("about-doc-card",
			BAppearanceKit::B_CARD_DOCUMENT);
		fText = new AboutDocumentTextView("about-doc-text", filler);
		BLayoutBuilder::Group<>((BGroupLayout*)fCard->GetLayout())
			.Add(fText);
		// The card keeps the height of its text. When the text is shorter
		// than the page, the space under the card stays empty.
		BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
			.Add(fCard, 0.0f)
			.AddGlue(1.0f);
	}

private:
	BAppearanceKit::BCard*	fCard;
	AboutDocumentTextView*	fText;
};


#endif
