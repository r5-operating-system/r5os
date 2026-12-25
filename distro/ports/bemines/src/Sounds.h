/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BeMines' three sounds: a click, a win and a loss.
 */
#ifndef SOUNDS_H
#define SOUNDS_H


#include <SupportDefs.h>


class BFileGameSound;


enum GameSound {
	kSoundClick = 0,
	kSoundWin,
	kSoundLose,
	kSoundCount
};


class Sounds {
public:
								Sounds();
								~Sounds();

			void				SetEnabled(bool enabled);
			bool				IsEnabled() const { return fEnabled; }
			// Nothing happens when a sound cannot be played, as on a
			// computer without an audio device.
			void				Play(GameSound which);

private:
								Sounds(const Sounds&);
			Sounds&				operator=(const Sounds&);

			bool				fEnabled;
			bool				fLoaded;
			BFileGameSound*		fPlayers[kSoundCount];
};


#endif	// SOUNDS_H
