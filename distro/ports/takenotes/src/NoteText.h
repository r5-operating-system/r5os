/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The text of a note.
 */
#ifndef NOTE_TEXT_H
#define NOTE_TEXT_H


#include <RichTextView.h>


struct NoteData;


const uint32 kMsgMenuAt = 'tnma';
	// "where": BPoint on the screen; a click with the right button


// A BRichTextView on coloured paper. It is the text in the window and the
// text on the desktop.
class NoteText : public BAppearanceKit::BRichTextView {
public:
								NoteText(const char* name);

	// The text and the paper. No text gives an empty note.
			void				SetNote(const NoteData& data);
	// Text in the old ink gets the new one; the colours that somebody chose
	// stay.
			void				SetPaper(rgb_color paper);
			rgb_color			Paper() const { return fPaper; }

	virtual	void				MouseDown(BPoint where);

private:
			void				_StartInk();

			rgb_color			fPaper;
};


#endif	// NOTE_TEXT_H
