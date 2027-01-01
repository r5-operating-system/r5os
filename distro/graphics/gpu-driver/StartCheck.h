/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef START_CHECK_H
#define START_CHECK_H


#include <StorageDefs.h>
#include <SupportDefs.h>


/*!	Decides whether a start of the computer may use the maker's core, and whether
	the start was a good one (docs/design/gpu-linux-core/START-CHECKS.md). It keeps
	that in two small files, so that it survives a computer that stops:

	<driver>_start_try		this start has not passed yet
	<driver>_screen_start	nor had the one before it: the last try

	With the second one there the core stays off, until R5 or the firmware has
	another version. Proof that the card does not work writes it at once. So does a
	start that is the only one by its settings, and there it stays.

	Another driver can have the same core and get the card after this one. Then the
	second start without a good end counts for that one too, unless only the screen
	was wrong: the fault can be in the engines, and it has one try left.

	Both files are about one card: with another one they count for nothing.

	StartWatch.cpp calls this, one call at a time. It has no part of the kernel in
	it, for the test on a PC (scripts/test-gpu-start-check.cpp).
*/
class StartCheck {
public:
	// The firmware is in "maker" in each of the firmware folders. "boot" is
	// another number for each start of the computer. All text must stay
	// where it is.
								StartCheck(const char* driver, const char* folder,
									uint16 vendor, uint16 device,
									const char* const* firmware,
									int32 firmwareCount, const char* maker,
									const char* version, int64 boot,
									const char* next = NULL);

	// Before the start. B_NOT_ALLOWED: this start must leave the card alone.
	// Another error: the files cannot be written. "once": the next start leaves
	// the card alone too, however good this one is.
			status_t			Begin(bool once = false);
	// Turned off by a person, so turning it on again is a new try.
			void				Forget();
	// The core did not get as far as the card.
			void				NothingTouched();

	// what is found out during the start
			void				Picture(bool moves);
			void				Link(bool works);
	// Somebody looked at a connector: whether it has a screen that can be used.
			void				Looked(bool hasScreen, bool builtIn);
	// and gives the screens back
			void				ScreensClosed();
			void				CheckBegins();
			void				CardRenders();
			void				WrongPicture();
			void				CardHangs();
			void				NotChecked();
	// The first picture of a desktop is there, whoever rendered it.
			void				Desktop();
			void				Person();
			void				PowerButton();

	// what ends it
			void				TimeIsUp();
			void				EndsInOrder();

	// Whether programs must not use the card any more in this start.
			bool				IsCardOff() const
									{ return fWrong || fHangs; }
			bool				IsOver() const { return !fBegan; }

private:
			void				_PassWithoutScreen();
			void				_Pass(const char* why);
			void				_Off(const char* why);
			void				_NoteReason(const char* why);
			void				_CountForNext(bool count);
			status_t			_WriteTry(const char* why);
			bool				_ReadTry(int64& _boot, char* why,
									size_t size) const;

			const char*			fDriver;
			uint16				fVendor;
			uint16				fDevice;
			const char* const*	fFirmware;
			int32				fFirmwareCount;
			const char*			fMaker;
			const char*			fVersion;
			int64				fBoot;
			char				fTryFile[B_PATH_NAME_LENGTH];
			char				fOffFile[B_PATH_NAME_LENGTH];
			// the first file of the next driver, or empty
			char				fNextFile[B_PATH_NAME_LENGTH];
			char				fText[256];

			bool				fBegan;
			// the files of this start: only one more try, or none
			bool				fLastTry;
			bool				fOnce;
			bool				fWrong;
			bool				fHangs;
			bool				fChecking;
			bool				fNoLink;
			bool				fStandsStill;
			bool				fButton;
			bool				fLooked;
			bool				fHasScreen;
			bool				fHasPanel;
			// somebody looked, found none and gave them back
			bool				fNoScreen;
			// the card did what it will be asked in this start
			bool				fWorked;
};


#endif	// START_CHECK_H
