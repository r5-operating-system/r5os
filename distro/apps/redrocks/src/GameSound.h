/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Plays what the speaker of the game makes.
 */
#ifndef REDROCKS_GAME_SOUND_H
#define REDROCKS_GAME_SOUND_H


#include <Locker.h>
#include <MediaDefs.h>

#include <memory>
#include <vector>

#include "Speaker.h"


class BSoundPlayer;


class GameSound {
public:
								GameSound(const std::vector<Sound>& sounds);
								~GameSound();

			void				SetEnabled(bool enabled);
			bool				IsEnabled() const { return fEnabled; }
			void				Play(const std::vector<int>& sounds);
			// Holds the sound in a pause; it goes on where it was.
			void				SetPaused(bool paused);
			void				Silence();

private:
			void				_Start();
	static	void				_Fill(void* cookie, void* buffer, size_t size,
									const media_raw_audio_format& format);

			const std::vector<Sound>& fSounds;
			BLocker				fLock;
				// for the speaker and the pause: the media thread asks
			std::unique_ptr<Speaker> fSpeaker;
			BSoundPlayer*		fPlayer;
			bool				fStarted;
			bool				fEnabled;
			bool				fPaused;
};


#endif	// REDROCKS_GAME_SOUND_H
