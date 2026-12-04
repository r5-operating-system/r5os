/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SymbolWindow.h"

#include <Button.h>
#include <Catalog.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextField.h>
#include <ToolButton.h>

#include <unicode/uchar.h>

#include <stdio.h>

#include "CharacterView.h"
#include "Preferences.h"
#include "UnicodeBlockView.h"
#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SymbolWindow"


using BAppearanceKit::BTextField;
using BAppearanceKit::BToolButton;


static const uint32 kMsgBlock = 'sblk';
static const uint32 kMsgHover = 'shov';
static const uint32 kMsgChoose = 'scho';
static const uint32 kMsgInvoke = 'sinv';
static const uint32 kMsgFilter = 'sflt';
static const uint32 kMsgInsert = 'sins';
static const uint32 kMsgRecent = 'srec';	// string "text"

static const int32 kMaxRecent = 16;


void
writan_add_recent_symbol(const char* symbol)
{
	if (symbol == NULL || symbol[0] == '\0')
		return;
	WritanPreferences preferences = writan_preferences();
	BString recent = preferences.recentSymbols;
	// One UTF-8 character each: take `symbol` out, put it in front.
	BString kept(symbol);
	int32 count = 1;
	const char* c = recent.String();
	while (*c != '\0' && count < kMaxRecent) {
		const char* next = c + 1;
		while ((*next & 0xc0) == 0x80)
			next++;
		BString one(c, next - c);
		if (one != symbol) {
			kept << one;
			count++;
		}
		c = next;
	}
	preferences.recentSymbols = kept;
	writan_set_preferences(preferences);
}


SymbolWindow::SymbolWindow(BWindow* document, const char* fontFamily)
	:
	BWindow(BRect(0, 0, 620, 420), B_TRANSLATE("Symbol"),
		B_FLOATING_WINDOW_LOOK, B_FLOATING_SUBSET_WINDOW_FEEL,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fDocument(document),
	fChosen(0),
	fHasChosen(false)
{
	AddToSubset(document);

	BStringView* recentLabel = new BStringView("recent label",
		B_TRANSLATE("Recently used symbols"));
	BFont bold(be_bold_font);
	recentLabel->SetFont(&bold);
	BGroupView* recent = new BGroupView(B_HORIZONTAL, 0);
	fRecent = recent->GroupLayout();

	fFilter = new BTextField("filter", new BMessage(kMsgFilter));
	fFilter->SetPlaceholder(B_TRANSLATE("Search"));
	fFilter->SetModificationMessage(new BMessage(kMsgFilter));

	fBlocks = new UnicodeBlockView("blocks");
	fBlocks->SetSelectionMessage(new BMessage(kMsgBlock));
	BScrollView* blocksScroll = new BScrollView("blocks scroll", fBlocks, 0,
		false, true);
	// Wide enough for most block names, in the font of the list.
	blocksScroll->SetExplicitPreferredSize(BSize(
		be_plain_font->StringWidth("Supplemental arrows A") + 40,
		B_SIZE_UNSET));

	fCharacters = new CharacterView("characters");
	fCharacters->SetTarget(this, kMsgHover);
	fCharacters->SetChooseCommands(kMsgChoose, kMsgInvoke);
	BScrollView* charactersScroll = new BScrollView("characters scroll",
		fCharacters, 0, false, true);

	fName = new BStringView("name", "");
	fName->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fInsert = new BButton("insert", B_TRANSLATE("Insert"),
		new BMessage(kMsgInsert));
	fInsert->SetEnabled(false);
	BButton* close = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(recentLabel)
		.Add(recent)
		.AddGroup(B_HORIZONTAL)
			.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
				.Add(fFilter)
				.Add(blocksScroll)
			.End()
			.Add(charactersScroll, 3)
		.End()
		.AddGroup(B_HORIZONTAL)
			.Add(fName)
			.AddGlue()
			.Add(close)
			.Add(fInsert)
		.End();

	fBlocks->SetTarget(this);
	SetDefaultButton(fInsert);
	_SetFontFamily(fontFamily);
	_UpdateRecent();
	CenterIn(document->Frame());
}


bool
SymbolWindow::QuitRequested()
{
	BMessage closed(MSG_INSERT_SYMBOL);
	closed.AddBool("closed", true);
	fDocument.SendMessage(&closed);
	return true;
}


void
SymbolWindow::_SetFontFamily(const char* family)
{
	BFont font(be_plain_font);
	if (family != NULL && family[0] != '\0')
		font.SetFamilyAndStyle(family, NULL);
	font.SetSize(be_plain_font->Size() * 1.6f);
	fCharacters->SetCharacterFont(font);
	fBlocks->SetCharacterFont(font);
}


void
SymbolWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgBlock:
		{
			int32 index;
			if (message->FindInt32("index", &index) != B_OK || index < 0)
				break;
			BlockListItem* item
				= static_cast<BlockListItem*>(fBlocks->ItemAt(index));
			if (item != NULL)
				fCharacters->ScrollToBlock(item->BlockIndex());
			break;
		}
		case kMsgHover:
			break;
		case kMsgChoose:
		case kMsgInvoke:
		{
			uint32 character;
			if (message->FindInt32("character", (int32*)&character) != B_OK)
				break;
			_Choose(character);
			if (message->what == kMsgInvoke)
				_Insert(character);
			break;
		}
		case kMsgFilter:
			fBlocks->SetFilter(fFilter->Text());
			break;
		case kMsgInsert:
			if (fHasChosen)
				_Insert(fChosen);
			break;
		case kMsgRecent:
		{
			const char* text;
			if (message->FindString("text", &text) != B_OK)
				break;
			BMessage symbol(MSG_SYMBOL);
			symbol.AddString("text", text);
			fDocument.SendMessage(&symbol);
			writan_add_recent_symbol(text);
			_UpdateRecent();
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


//! Shows the chosen character with its Unicode name and number.
void
SymbolWindow::_Choose(uint32 character)
{
	fChosen = character;
	fHasChosen = true;
	char utf8[16];
	CharacterView::UnicodeToUTF8(character, utf8, sizeof(utf8));
	char name[128] = "";
	UErrorCode error = U_ZERO_ERROR;
	u_charName((UChar32)character, U_UNICODE_CHAR_NAME, name, sizeof(name),
		&error);
	if (U_FAILURE(error))
		name[0] = '\0';
	char text[200];
	snprintf(text, sizeof(text), "%s   %s   U+%04" B_PRIX32, utf8, name,
		character);
	fName->SetText(text);
	fInsert->SetEnabled(true);
	fBlocks->SelectBlockForCharacter(character);
}


void
SymbolWindow::_Insert(uint32 character)
{
	char utf8[16];
	CharacterView::UnicodeToUTF8(character, utf8, sizeof(utf8));
	BMessage symbol(MSG_SYMBOL);
	symbol.AddString("text", utf8);
	fDocument.SendMessage(&symbol);
	writan_add_recent_symbol(utf8);
	_UpdateRecent();
}


void
SymbolWindow::_UpdateRecent()
{
	while (fRecent->CountItems() > 0) {
		BLayoutItem* item = fRecent->ItemAt(0);
		BView* view = item->View();
		fRecent->RemoveItem(item);
		if (view != NULL) {
			view->RemoveSelf();
			delete view;
		}
		delete item;
	}
	BString recent = writan_preferences().recentSymbols;
	if (recent.IsEmpty()) {
		// Common symbols, until the person has used some.
		recent = "\xe2\x82\xac\xc2\xa3\xc2\xa5\xc2\xa9\xc2\xae\xe2\x84\xa2"
			"\xc2\xb1\xe2\x89\xa0\xe2\x89\xa4\xe2\x89\xa5\xc3\xb7\xc3\x97"
			"\xe2\x88\x9e\xc2\xb5\xce\xb1\xce\xb2";
	}
	const char* c = recent.String();
	for (int32 count = 0; *c != '\0' && count < kMaxRecent; count++) {
		const char* next = c + 1;
		while ((*next & 0xc0) == 0x80)
			next++;
		BString one(c, next - c);
		BMessage* message = new BMessage(kMsgRecent);
		message->AddString("text", one);
		BToolButton* button = new BToolButton("recent", one.String(),
			message);
		button->SetTarget(this);
		fRecent->AddView(button);
		c = next;
	}
	fRecent->AddItem(BSpaceLayoutItem::CreateGlue());
}
