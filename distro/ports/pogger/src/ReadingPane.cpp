/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One article, to read.
 */


#include "ReadingPane.h"

#include <Button.h>
#include <Catalog.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextView.h>

#include "FeedParser.h"
#include "HtmlToText.h"
#include "Store.h"
#include "WindowParts.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ReadingPane"


static rgb_color
quiet(color_which background, color_which text)
{
	return mix_color(ui_color(background), ui_color(text), 150);
}


ReadingPane::ReadingPane(BMessage* open, BMessage* add)
	:
	BView("reading", 0)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fText = new BTextView("text");
	fText->MakeEditable(false);
	fText->SetStylable(true);
	fText->SetWordWrap(true);
	fText->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fText->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fText->SetInsets(px(20), px(16), px(20), px(16));
	fSheet = new BScrollView("sheet", fText, 0, false, true, B_PLAIN_BORDER);
	fOpen = new BButton("open", B_TRANSLATE("Open in browser"), open);
	fArticleBox = new BGroupView(B_VERTICAL, px(10));
	BLayoutBuilder::Group<>(fArticleBox)
		.SetInsets(px(12))
		.Add(fSheet, 1)
		.AddGroup(B_HORIZONTAL, 0, 0)
			.Add(fOpen)
			.AddGlue()
			.End();

	fEmpty = new BStringView("empty", "");
	fEmpty->SetAlignment(B_ALIGN_CENTER);
	fEmpty->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fEmpty->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	fAdd = new BButton("add", B_TRANSLATE("Add feed" B_UTF8_ELLIPSIS), add);
	fEmptyBox = new BGroupView(B_VERTICAL, px(10));
	BLayoutBuilder::Group<>(fEmptyBox)
		.SetInsets(px(12))
		.AddGlue()
		.Add(fEmpty)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fAdd)
			.AddGlue()
			.End()
		.AddGlue();

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fArticleBox)
		.Add(fEmptyBox);
	ShowEmpty("", false);
}


// Show() and Hide() count, so only when it changes.
void
ReadingPane::_SetVisible(BView* view, bool visible)
{
	if (visible && view->IsHidden(view))
		view->Show();
	else if (!visible && !view->IsHidden(view))
		view->Hide();
}


void
ReadingPane::ShowEmpty(const char* text, bool canAdd)
{
	fAddress = "";
	fTitle = "";
	fAbout = "";
	fBody = "";
	fText->SetText("");
	fEmpty->SetText(text);
	fEmpty->SetHighColor(quiet(B_PANEL_BACKGROUND_COLOR, B_PANEL_TEXT_COLOR));
	_SetVisible(fAdd, canAdd);
	_SetVisible(fArticleBox, false);
	_SetVisible(fEmptyBox, true);
}


void
ReadingPane::ShowArticle(const Article& article)
{
	fAddress = article.address;
	fTitle = article.title;
	fAbout = article.source;
	if (!fAbout.IsEmpty())
		fAbout << ", ";
	fAbout << long_when_text(article.when);
	BString html;
	if (read_article(article.ref, &html) == B_OK)
		fBody = sendan_html_to_text(html);
	else
		fBody = B_TRANSLATE("This article cannot be read.");
	fBody.Trim();
	if (fBody.IsEmpty())
		fBody = B_TRANSLATE("This feed only gives the title.");
	_SetText();
	fText->ScrollToOffset(0);
	fOpen->SetEnabled(is_web_address(article.address.String()));
	_SetVisible(fEmptyBox, false);
	_SetVisible(fArticleBox, true);
}


void
ReadingPane::_SetText()
{
	BString text(fTitle);
	text << "\n";
	const int32 about = text.Length();
	text << fAbout << "\n\n";
	const int32 body = text.Length();
	text << fBody;
	fText->SetText(text);

	const rgb_color ink = ui_color(B_DOCUMENT_TEXT_COLOR);
	const rgb_color gray = quiet(B_DOCUMENT_BACKGROUND_COLOR,
		B_DOCUMENT_TEXT_COLOR);
	BFont title(be_bold_font);
	title.SetSize(be_plain_font->Size() * 1.4f);
	fText->SetFontAndColor(0, about, &title, B_FONT_ALL, &ink);
	fText->SetFontAndColor(about, body, be_plain_font, B_FONT_ALL, &gray);
	fText->SetFontAndColor(body, text.Length(), be_plain_font, B_FONT_ALL,
		&ink);
}


void
ReadingPane::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED) {
		fEmpty->SetHighColor(quiet(B_PANEL_BACKGROUND_COLOR,
			B_PANEL_TEXT_COLOR));
		if (!fTitle.IsEmpty())
			_SetText();
	}
	BView::MessageReceived(message);
}
