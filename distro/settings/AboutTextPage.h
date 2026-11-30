/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Shared single-card document view for the About R5 sub-pages in Settings
 * (What's new, Credits, License info). Uses the Settings page scrollbar,
 * never a scroll view of its own.
 */
#ifndef R5_SETTINGS_ABOUT_TEXT_PAGE_H
#define R5_SETTINGS_ABOUT_TEXT_PAGE_H


#include "AboutContent.h"
#include "HyperTextView.h"

#include <Card.h>
#include <ControlLook.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <Message.h>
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
		SetFlags(Flags() | B_FRAME_EVENTS);
		SetStylable(true);
		MakeEditable(false);
		SetWordWrap(true);
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
		_Populate();
	}

	virtual void AttachedToWindow()
	{
		HyperTextView::AttachedToWindow();
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		_SyncTextRect(Bounds().Width() > 40.0f ? Bounds().Width() : 600.0f);
		BView* v = this;
		for (int32 i = 0; i < 4 && v != NULL; i++) {
			v->InvalidateLayout();
			v = v->Parent();
		}
	}

	virtual void FrameResized(float width, float height)
	{
		HyperTextView::FrameResized(width, height);
		_SyncTextRect(width);
	}

	virtual BSize MinSize()
	{
		return BSize(120.0f, HeightForWidth(
			Bounds().Width() > 40.0f ? Bounds().Width() : 600.0f));
	}

	virtual BSize PreferredSize()
	{
		return MinSize();
	}

	virtual BSize MaxSize()
	{
		return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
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
			_SyncTextRect(Bounds().Width());
			InvalidateLayout();
		}
		HyperTextView::MessageReceived(message);
	}

	float HeightForWidth(float width)
	{
		if (width < 40.0f)
			width = 40.0f;
		_SyncTextRect(width);
		int32 lines = CountLines();
		float height = lines > 0 ? TextHeight(0, lines - 1) : 20.0f;
		return ceilf(height) + 4.0f;
	}

private:
	void _Populate()
	{
		SetText("");
		if (fFiller != NULL)
			fFiller(this, fColors);
	}

	void _SyncTextRect(float width)
	{
		if (width < 40.0f)
			width = 40.0f;
		BRect current = TextRect();
		if (fabsf(current.Width() - width) > 0.5f || current.left != 0.0f
			|| current.top != 0.0f) {
			SetTextRect(BRect(0.0f, 0.0f, width, 100000.0f));
		}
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
			.Add(fText, 1.0f);
		BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
			.Add(fCard, 1.0f);
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		if (Window() != NULL)
			Window()->PostMessage('r5ly', this);
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == 'r5ly') {
			if (Parent() != NULL)
				Parent()->Layout(true);
			return;
		}
		if (message->what == B_FONTS_UPDATED && Window() != NULL)
			Window()->PostMessage('r5ly', this);
		BView::MessageReceived(message);
	}

	virtual bool HasHeightForWidth()
	{
		return true;
	}

	virtual void GetHeightForWidth(float width, float* min, float* max,
		float* preferred)
	{
		float inset = be_control_look->DefaultItemSpacing() * 2.0f;
		float innerWidth = width - inset * 2.0f;
		if (innerWidth < 120.0f)
			innerWidth = 120.0f;
		float textHeight = fText != NULL ? fText->HeightForWidth(innerWidth)
			: 200.0f;
		float total = textHeight + inset * 2.0f + 4.0f;
		if (total > 99000.0f)
			total = 99000.0f;
		if (min != NULL)
			*min = total;
		if (preferred != NULL)
			*preferred = total;
		if (max != NULL)
			*max = B_SIZE_UNLIMITED;
	}

private:
	BAppearanceKit::BCard*	fCard;
	AboutDocumentTextView*	fText;
};


#endif
