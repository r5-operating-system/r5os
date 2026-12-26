/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The settings of TakeNotes, and which notes have an alarm or a program.
 */
#ifndef NOTE_INDEX_H
#define NOTE_INDEX_H


#include <Locker.h>
#include <Message.h>
#include <String.h>
#include <StringList.h>

#include <vector>


class BMenu;
class BPath;


struct IndexedNote {
								IndexedNote();

	BString		path;
	BString		title;
	int64		alarm;
		// time_t, 0 for none
	BStringList	programs;
		// signatures
};


// Two files in ~/config/settings/TakeNotes: "settings", with the names that
// TakeNotes 1.5 used, and "index". The program writes them; the Deskbar item
// only reads the index, to ring and to show the notes of a program. Every
// call locks, so each window can use them.
class NoteIndex {
public:
	static	NoteIndex&			Default();

			// Reads the settings and the index, and takes over the file
			// "config" of TakeNotes 1.5 when there is no index yet.
			void				Load();

			std::vector<IndexedNote> Notes();
			status_t			SetAlarm(const char* path, const char* title,
									int64 alarm);
			status_t			SetProgram(const char* path,
									const char* title, const char* signature,
									bool belongs);
			bool				BelongsTo(const char* path,
									const char* signature);
			bool				HasAlarms();
			status_t			Moved(const char* from, const char* to,
									const char* title);
			status_t			Remove(const char* path);

			bool				OpensLastNote();
			status_t			SetOpensLastNote(bool opens);
			BString				LastNote();
			status_t			SetLastNote(const char* path);
			rgb_color			PaperColor();
			status_t			SetPaperColor(rgb_color color);

private:
								NoteIndex();
								NoteIndex(const NoteIndex&);
			NoteIndex&			operator=(const NoteIndex&);

			void				_TakeOver();
			IndexedNote*		_Find(const char* path);
			IndexedNote*		_Add(const char* path, const char* title);
			status_t			_Save();
			status_t			_SaveSettings();

			BLocker				fLock;
			std::vector<IndexedNote> fNotes;
			BMessage			fSettings;
};


// For the Deskbar item.
status_t	index_path(BPath* path);
status_t	read_index(std::vector<IndexedNote>& notes);

// The notes in the folder Notes, the newest first, as kMsgOpenPath items.
// Returns how many there are.
int32		add_recent_notes(BMenu* menu);


#endif	// NOTE_INDEX_H
