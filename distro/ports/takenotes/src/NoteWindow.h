/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of one note.
 */
#ifndef NOTE_WINDOW_H
#define NOTE_WINDOW_H


#include <Messenger.h>
#include <Node.h>
#include <String.h>
#include <Window.h>

#include <vector>

#include "NoteFile.h"


class BDragger;
class BFilePanel;
class BMenu;
class BMessageRunner;
class LabelsView;
class NoteBar;
class NoteText;
class PaperButton;


enum {
	kMsgRang = 'tnrn'
		// "alarm": int64; the alarm of this note went off
};


// A sticky note: the text on coloured paper, the labels, and a bar with
// buttons. What is typed is saved by itself, in a file in the folder Notes.
class NoteWindow : public BWindow {
public:
								// path NULL for a new note
								NoteWindow(const char* path, BPoint offset,
									status_t* _status);
	virtual						~NoteWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
	virtual	void				WindowActivated(bool active);

			// Any thread, with the window locked.
			const BString&		Path() const { return fPath; }
			// For the dragger: saves first, then what a NoteView needs.
			status_t			MakeReplicant(BMessage* archive);

private:
								NoteWindow(const NoteWindow&);
			NoteWindow&			operator=(const NoteWindow&);

			void				_Build();
			void				_AddShortcuts();
			void				_FillMenu(BMenu* menu);
			BMenu*				_FontMenu();
			BMenu*				_ProgramMenu();
			void				_ShowMenu(BPoint where);

			void				_SetPaper(rgb_color paper);
			void				_UpdateBar();
			void				_UpdateLabels();
			void				_UpdateTitle();

			void				_Changed();
			status_t			_Save();
			status_t			_NameFile(const BString& wanted);
			void				_Watch();
			void				_FileMoved(const BMessage& message);
			void				_MovedTo(const char* path);
			bool				_IsOurFile() const;
			void				_TakeOverMarks();
			void				_ReadKnownMarks();
			status_t			_WriteMarks();
			void				_SaveAs(BMessage* message);
			void				_ShowSavePanel();
			void				_MoveToTrash();

			void				_SetAlarm(int64 alarm);
			void				_OpenLink();
			void				_InsertDate();
			void				_OpenSide(uint32 what);
			void				_Warn(const char* text, status_t error);

			NoteText*			fText;
			LabelsView*			fLabels;
			NoteBar*			fBar;
			BDragger*			fDragger;
			PaperButton*		fBold;
			std::vector<PaperButton*> fButtons;
			std::vector<PaperButton*> fDots;
			BMessenger			fSide;
				// the alarm, tags, link or colour window

			BString				fPath;
				// where the file is or was; "" for a note without a file
			node_ref			fNode;
			bool				fHasFile;
			BString				fFollowed;
				// the name this window gave the file; the name follows the
				// first line until somebody gives it another one
			bool				fFollows;
			NoteMarks			fMarks;
			NoteMarks			fKnownMarks;
				// what the file had when this window last read or wrote it
			int64				fRang;
			bool				fChanged;
			status_t			fSaveError;
			BMessageRunner*		fSaveRunner;
			BFilePanel*			fSavePanel;
			bool				fCloseWhenSaved;
			bool				fDiscard;
};


#endif	// NOTE_WINDOW_H
