/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_STATE_H
#define R5_SETUP_STATE_H


#include <stdint.h>

#include <string>


/*!	R5 Setup's journal (docs/design/WINDOWS-SETUP.md, section 5, step 3):
	the folder %ProgramData%\R5 Setup, which only SYSTEM and the
	administrators can open, holds "state" (the step reached, never a
	password) and the journals of r5-room and r5-start. While it exists, a
	RunOnce entry starts R5 Setup at the next sign-in, which then offers
	Undo or Try again. Finish() removes both. A journal at STEP_DONE belongs to
	an install that finished: Complete() does the rest, and nothing is undone.

	The folder also holds the journal of an uninstall ("r5-room remove").

	Steps are the design's: 3 journal, 4 shrink, 5 partitions, 6 write R5
	and Recovery, 7 loader, 8 start entry, 9 done.
*/
class SetupState {
public:
	enum {
		STEP_JOURNAL	= 3,
		STEP_SHRINK		= 4,
		STEP_PARTITIONS	= 5,
		STEP_WRITE		= 6,
		STEP_LOADER		= 7,
		STEP_ENTRY		= 8,
		STEP_DONE		= 9
	};

								SetupState();

			// 0 when a journal was read, 1 when there is none, -1 on an
			// error (LastError()).
			int					InitCheck() const { return fInitStatus; }
			const std::string&	LastError() const { return fLastError; }

			// Makes the folder (SYSTEM and administrators only) and the
			// state at STEP_JOURNAL, copies \a program into the folder and
			// makes the RunOnce entry that starts that copy with
			// \a arguments. A folder an earlier R5 Setup left is used
			// again. Refused while a journal exists.
			int					Begin(const std::string& program,
									const std::string& arguments);
			// Only the folder, for the journal of an uninstall.
			int					PrepareFolder();
			// The folder for the download, in the journal's folder and
			// with the same rights. One that R5 Setup did not make is
			// emptied and made again.
			int					PrepareDownloadFolder();
			int					SetStep(int step);
			// The size of R5's two partitions, for Installed apps; written
			// with the next step.
			void				SetPartitionsBytes(uint64_t bytes)
									{ fPartitionsBytes = bytes; }
			// What is left after STEP_DONE: R5 into Installed apps with a
			// copy of \a program (\a _listed), then Finish().
			int					Complete(const std::string& program,
									bool& _listed);
			// RunOnce runs an entry once; R5 Setup puts it back when it
			// starts from it and the journal is still there.
			int					KeepResume();
			// The journal, its folder and the RunOnce entry go. With
			// \a keepDownload the folder stays with the download in it, for
			// another try; CleanUp() removes it later.
			int					Finish(bool keepDownload = false);
			// The folder without a journal, when R5 Setup closes.
	static	void				CleanUp();

			int					Step() const { return fStep; }
			const std::string&	Command() const { return fCommand; }
			bool				HasResume() const;

	static	std::string			Folder();
	static	std::string			DownloadFolder();
	static	std::string			RoomJournal();
	static	std::string			StartJournal();
	static	std::string			RemovalJournal();
			// An uninstall stopped half way; its journal is still there.
	static	bool				RemovalStopped();

private:
			int					_Read();
			int					_Write();
	static	bool				_FolderTrusted();
	static	bool				_Empty(bool keepDownload);
			int					_CopyProgram(const std::string& program,
									std::string& copy);
			int					_SetError(const char* what,
									unsigned long error);

private:
			int					fInitStatus;
			int					fStep;
			uint64_t			fPartitionsBytes;
			std::string			fCommand;
			std::string			fLastError;
};


#endif	// R5_SETUP_STATE_H
