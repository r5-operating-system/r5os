/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A field that plays by itself (Snake, Rockfall): it waits for the first
 * key, runs with the frames and stands still in a pause.
 */
#ifndef ACTION_FIELD_H
#define ACTION_FIELD_H


#include <String.h>

#include "GameField.h"


class ActionField : public GameField {
public:
								ActionField(const char* logName, float width,
									float height);

			// The texts of the sign in the middle, while the game waits
			// and while it is in a pause.
			void				SetSigns(const char* ready,
									const char* readyNote,
									const char* paused,
									const char* pausedNote);
			bool				IsRunning();
			void				Run();
			void				Pause();
			void				TogglePause();

protected:
			// With the scene locked: to the sign that says "ready", or, at
			// the end of a game, to no sign.
			void				SetReady();
			void				SetOver();
			bool				IsRunningLocked() const
									{ return fState == kRunning; }
			// Before the field is drawn: `seconds` since the last call, 0
			// after a pause.
			float				Advance(bigtime_t now);
			bool				DrawSign(float alpha, Atlas& atlas,
									std::vector<Quad>& quads);

private:
	enum State {
		kReady,
		kRunning,
		kPaused,
		kOver
	};

			State				fState;
			bigtime_t			fLast;
			float				fOverFor;
				// seconds since the game ended
			BString				fReady;
			BString				fReadyNote;
			BString				fPaused;
			BString				fPausedNote;
};


#endif	// ACTION_FIELD_H
