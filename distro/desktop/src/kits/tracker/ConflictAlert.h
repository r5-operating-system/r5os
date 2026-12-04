/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _TRACKER_CONFLICT_ALERT_H
#define _TRACKER_CONFLICT_ALERT_H


// The question when a file being copied or moved is already there
// (docs/design/TRACKER-2027.md, section 3c): both files with a thumbnail,
// size and date, Stop, Skip, Keep both and Replace, and "Do the same for the
// other N files". In the shape of a Haiku alert, with the icon stripe; a
// BAlert cannot hold the pictures and the checkbox.


#include <Entry.h>
#include <Window.h>


class BCheckBox;


namespace BPrivate {


enum conflict_answer {
	kConflictStop = 0,
	kConflictSkip,
	kConflictKeepBoth,
	kConflictReplace
};


class ConflictAlert : public BWindow {
public:
								ConflictAlert(const BEntry& incoming,
									const BEntry& existing,
									int32 moreConflicts);
	virtual						~ConflictAlert();

	// Blocks until a button is pressed, then quits the window. `_forAll`
	// tells whether "Do the same for the other files" was on.
			conflict_answer		Go(bool* _forAll);

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_Answer(conflict_answer answer);

			BCheckBox*			fForAll;
			sem_id				fAnswerSem;
			conflict_answer		fAnswer;
			bool				fAnswerForAll;
};


} // namespace BPrivate

using namespace BPrivate;


#endif	// _TRACKER_CONFLICT_ALERT_H
