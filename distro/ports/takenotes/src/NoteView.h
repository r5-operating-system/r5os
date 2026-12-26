/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A note that somebody dragged to the desktop.
 */
#ifndef NOTE_VIEW_H
#define NOTE_VIEW_H


#include <Node.h>
#include <String.h>
#include <View.h>


struct NoteData;
class NoteText;


// Lives in Tracker. It shows the file and follows its changes; a double
// click opens the note. It has the class name that the view of TakeNotes 1.5
// had, so the notes that were on the desktop already keep showing.
class NoteView : public BView {
public:
								NoteView(BMessage* archive);
	virtual						~NoteView();

	static	_EXPORT BArchivable* Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

	// What a dragger on another view gives, to make a NoteView later.
	static	status_t			MakeArchive(BMessage* archive,
									const char* path, const NoteData& data,
									BRect frame);

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

private:
	class	Text;

								NoteView(const NoteView&);
			NoteView&			operator=(const NoteView&);

			void				_Load();
			void				_Watch();

			BString				fPath;
			node_ref			fNode;
			NoteText*			fText;
};


#endif	// NOTE_VIEW_H
