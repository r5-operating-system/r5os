/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _FIRST_START_WINDOW_H
#define _FIRST_START_WINDOW_H


#include <Window.h>


namespace BAppearanceKit {


class BActionCard;


// The window a program shows before it can start, because it needs something
// first, such as the folder with a game's files: the program's icon with a
// title and a line under it, a card for each way to go on, a note when
// something is wrong, and Cancel, on glass. Its height follows what is in
// it. Texts come from the program, in the language of the person.
class BFirstStartWindow : public BWindow {
public:
								BFirstStartWindow(const char* windowTitle,
									const char* title, const char* subtitle,
									const char* cancelLabel);
	virtual						~BFirstStartWindow();

			// The card belongs to the window. `iconType` is a MIME type for
			// its picture, `message` goes to this window.
			BActionCard*		AddCard(const char* name, const char* title,
									const char* summary, const char* iconType,
									BMessage* message);
			// Any other view, under what was added before.
			void				AddView(BView* view);

			// NULL or an empty text hides the note.
			void				SetNote(const char* text);
			void				SetCancelEnabled(bool enabled);

			// After a view inside changed, was shown or was hidden.
			void				FitHeight();

	// Cancel asks the window to quit; a program says in QuitRequested()
	// what that means.
	virtual	void				MessageReceived(BMessage* message);

private:
	virtual	void				_ReservedFirstStartWindow1();
	virtual	void				_ReservedFirstStartWindow2();
	virtual	void				_ReservedFirstStartWindow3();
	virtual	void				_ReservedFirstStartWindow4();

								BFirstStartWindow(const BFirstStartWindow&);
			BFirstStartWindow&	operator=(const BFirstStartWindow&);

			struct Data;
			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _FIRST_START_WINDOW_H
