/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The text of a note.
 */


#include "NoteText.h"

#include <Window.h>

#include "NoteFile.h"
#include "TakeNotes.h"


NoteText::NoteText(const char* name)
	:
	BRichTextView(name),
	fPaper(kPaperColors[0])
{
	SetDoesUndo(true);
	SetInsets(px(14), px(12), px(14), px(12));
	SetViewColor(fPaper);
	SetLowColor(fPaper);
	_StartInk();
}


void
NoteText::SetNote(const NoteData& data)
{
	fPaper = data.color;
	SetViewColor(fPaper);
	SetLowColor(fPaper);
	SetContent(&data.content);
	_StartInk();
	Invalidate();
}


void
NoteText::SetPaper(rgb_color paper)
{
	const rgb_color before = ink_for(fPaper);
	const rgb_color after = ink_for(paper);
	fPaper = paper;
	SetViewColor(paper);
	SetLowColor(paper);
	if (!same_color(before, after) && TextLength() > 0) {
		text_run_array* runs = RunArray(0, TextLength());
		if (runs != NULL) {
			for (int32 i = 0; i < runs->count; i++) {
				if (same_color(runs->runs[i].color, before))
					runs->runs[i].color = after;
			}
			SetRunArray(0, TextLength(), runs);
			FreeRunArray(runs);
		}
	}
	_StartInk();
	Invalidate();
}


void
NoteText::_StartInk()
{
	// What is typed in an empty note. BTextView would take the colour of
	// the theme, which is white in the dark mode.
	if (TextLength() == 0) {
		const rgb_color ink = ink_for(fPaper);
		SetFontAndColor(be_plain_font, B_FONT_ALL, &ink);
	}
}


void
NoteText::MouseDown(BPoint where)
{
	BMessage* message = Window()->CurrentMessage();
	if (message != NULL && IsEditable()
		&& (message->GetInt32("buttons", 0) & B_SECONDARY_MOUSE_BUTTON)
			!= 0) {
		MakeFocus(true);
		BMessage menu(kMsgMenuAt);
		menu.AddPoint("where", ConvertToScreen(where));
		Window()->PostMessage(&menu);
		return;
	}
	BRichTextView::MouseDown(where);
}
