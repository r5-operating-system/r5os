/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Insert, Symbol…: the recently used symbols first, then every character
 * of the font by Unicode block (Haiku CharacterMap's views). A click
 * chooses a character, Insert or a double click puts it at the caret.
 */
#ifndef WRITAN_SYMBOL_WINDOW_H
#define WRITAN_SYMBOL_WINDOW_H


#include <Messenger.h>
#include <Window.h>


class BButton;
class BGroupLayout;
class BStringView;
class CharacterView;
class UnicodeBlockView;

namespace BAppearanceKit {
	class BTextField;
}


class SymbolWindow : public BWindow {
public:
								SymbolWindow(BWindow* document,
									const char* fontFamily);

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_SetFontFamily(const char* family);
			void				_Choose(uint32 character);
			void				_Insert(uint32 character);
			void				_UpdateRecent();

			BMessenger			fDocument;
			BGroupLayout*		fRecent;
			BAppearanceKit::BTextField* fFilter;
			UnicodeBlockView*	fBlocks;
			CharacterView*		fCharacters;
			BStringView*		fName;
			BButton*			fInsert;
			uint32				fChosen;
			bool				fHasChosen;
};


// The recently used symbols, newest first (at most 16), kept in Writan's
// settings.
void writan_add_recent_symbol(const char* symbol);


#endif	// WRITAN_SYMBOL_WINDOW_H
