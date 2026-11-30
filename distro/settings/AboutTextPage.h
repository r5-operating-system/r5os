/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Shared document view for the About R5 sub-pages in Settings (What's new,
 * Credits, License info): one card that fills the page under the subtitle
 * and stays in place. The text scrolls inside the card, with its scrollbar
 * inside the card's border (owner, 30 Nov 2026), so the card's edges never
 * scroll out of sight. The text takes the card's face colour, also after a
 * change of theme.
 */
#ifndef R5_SETTINGS_ABOUT_TEXT_PAGE_H
#define R5_SETTINGS_ABOUT_TEXT_PAGE_H


#include "AboutContent.h"
#include "HyperTextView.h"

#include <Card.h>
#include <ControlLook.h>
#include <Font.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <ScrollView.h>
#include <View.h>

#include <math.h>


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
		float inset = be_control_look->ComposeSpacing(B_USE_BIG_SPACING);
		SetInsets(inset, inset, inset, inset);
		_Populate();
	}

	virtual void AttachedToWindow()
	{
		HyperTextView::AttachedToWindow();
		_FollowCard();
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_COLORS_UPDATED) {
			R5About::TextColors next = R5About::DefaultColors();
			R5About::UpdateTextViewColors(this, fColors, next);
			fColors = next;
			_FollowCard();
		} else if (message->what == B_FONTS_UPDATED) {
			fColors = R5About::DefaultColors();
			_Populate();
			InvalidateLayout();
		}
		HyperTextView::MessageReceived(message);
	}

private:
	// BCard leaves text views alone when it colours its children, so the
	// text copies the face of the card around it. The card handles
	// B_COLORS_UPDATED before its children.
	void _FollowCard()
	{
		BView* card = Parent();
		while (card != NULL
			&& dynamic_cast<BAppearanceKit::BCard*>(card) == NULL) {
			card = card->Parent();
		}
		if (card == NULL) {
			SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
			SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		} else {
			float tint = B_NO_TINT;
			color_which which = card->ViewUIColor(&tint);
			if (which != B_NO_COLOR) {
				SetViewUIColor(which, tint);
				SetLowUIColor(which, tint);
			} else {
				SetViewColor(card->ViewColor());
				SetLowColor(card->ViewColor());
			}
		}
		Invalidate();
	}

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
		BScrollView* scroll = new BScrollView("about-doc-scroll", fText, 0,
			false, true, B_NO_BORDER);
		// The card's face on the light theme; BCard gives it the dark
		// theme's face when it is attached.
		scroll->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		scroll->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		// The card's 1 px border stays visible around the text and its
		// scrollbar.
		BGroupLayout* layout = (BGroupLayout*)fCard->GetLayout();
		layout->SetInsets(1, 1, 1, 1);
		BLayoutBuilder::Group<>(layout)
			.Add(scroll);
		BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
			.Add(fCard);
	}

	// The card fills the area under the subtitle; it does not make the
	// page taller, so the page scrollbar stays hidden.
	virtual BSize MinSize()
	{
		float line = be_plain_font->Size();
		return BSize(280, ceilf(line * 8));
	}

	virtual BSize PreferredSize()
	{
		return MinSize();
	}

	virtual BSize MaxSize()
	{
		return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
	}

	// PageScroller must not size the page to the full text.
	virtual bool HasHeightForWidth()
	{
		return false;
	}

private:
	BAppearanceKit::BCard*	fCard;
	AboutDocumentTextView*	fText;
};


#endif
