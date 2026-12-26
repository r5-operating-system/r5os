/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * TakeNotes in the Deskbar: new notes, and the alarms.
 */
#ifndef DESKBAR_ITEM_H
#define DESKBAR_ITEM_H


#include <String.h>
#include <View.h>

#include <map>
#include <vector>

#include <R5UI.h>

#include "NoteIndex.h"


class BBitmap;
class BMessageRunner;


// Lives in Deskbar, which starts it again after every sign in. So it is the
// part that looks at the clock: it starts TakeNotes when an alarm is due.
class DeskbarItem : public BView {
public:
								DeskbarItem(BRect frame);
								DeskbarItem(BMessage* archive);
	virtual						~DeskbarItem();

	static	_EXPORT BArchivable* Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);

private:
								DeskbarItem(const DeskbarItem&);
			DeskbarItem&		operator=(const DeskbarItem&);

			void				_ReadIndex();
			void				_Ring();
			void				_ShowMenu(BPoint where);
			void				_Remove();

			r5_tray_look		fLook;
			BBitmap*			fIcon;
			BMessageRunner*		fRunner;
			std::vector<IndexedNote> fNotes;
			timespec			fIndexTime;
			ino_t				fIndexNode;
			std::map<BString, bigtime_t> fRung;
				// when TakeNotes was asked to ring for this note
};


bool		is_in_deskbar();
status_t	put_in_deskbar();
status_t	take_out_of_deskbar();


// What Deskbar looks up in the program.
extern "C" _EXPORT BView* instantiate_deskbar_item(float maxWidth,
	float maxHeight);


#endif	// DESKBAR_ITEM_H
