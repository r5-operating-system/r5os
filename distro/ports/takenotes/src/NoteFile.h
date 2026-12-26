/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads and writes the file of a note.
 */
#ifndef NOTE_FILE_H
#define NOTE_FILE_H


#include <GraphicsDefs.h>
#include <Message.h>
#include <Rect.h>
#include <String.h>


class BNode;
class BPath;


const int32 kTagCount = 3;


// What is in the file: a flattened BMessage. Files of TakeNotes 1.5, which
// hold a whole archived view, can be read as well.
struct NoteData {
	BMessage	content;
		// BRichTextView::GetContent()
	rgb_color	color;
};

// What is beside it, in attributes. The tags have the names they had in
// TakeNotes 1.5, so Tracker still finds the notes that have them.
struct NoteMarks {
								NoteMarks();

	BString		tags[kTagCount];
	int64		alarm;
		// time_t, 0 for none
	BRect		frame;
		// of the window; not valid when it is not known
};


// The archived view of TakeNotes 1.5, from a file or from the desktop.
status_t	read_old_archive(const BMessage& archive, NoteData* data);
status_t	read_note(const char* path, NoteData* data, NoteMarks* marks);
// Replaces the file in one step, and keeps the attributes it had.
status_t	write_note(const char* path, const NoteData& data,
				const NoteMarks& marks);
void		read_marks(BNode& node, NoteMarks* marks);
status_t	write_marks(BNode& node, const NoteMarks& marks);

// "Notes" in the person's Documents.
status_t	notes_folder(BPath* path, bool create);

// Moves the file to the Trash, so that Tracker can put it back.
status_t	move_to_trash(const char* path);
bool		is_in_trash(const char* path);


#endif	// NOTE_FILE_H
