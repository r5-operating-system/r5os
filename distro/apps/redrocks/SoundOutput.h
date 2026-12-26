/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: plays the sounds of the game. Without a sound card the game
 * is silent and works as well.
 */
#ifndef SOUND_OUTPUT_H
#define SOUND_OUTPUT_H


#include <Locker.h>
#include <MediaDefs.h>

#include "GameTypes.h"
#include "ToneMixer.h"


class BSoundPlayer;


class SoundOutput : public RedRocks::SoundListener {
public:
								SoundOutput(const RedRocks::ToneSet& tones);
	virtual						~SoundOutput();

	virtual	void				PlaySound(RedRocks::SoundNumber sound);

			void				SetEnabled(bool enabled);
			bool				IsEnabled() const { return fEnabled; }
			void				Stop();

private:
								SoundOutput(const SoundOutput&);
			SoundOutput&		operator=(const SoundOutput&);

	static	void				_FillBuffer(void* self, void* buffer,
									size_t size,
									const media_raw_audio_format& format);

			const RedRocks::ToneSet& fTones;
			RedRocks::ToneMixer fMixer;
			BLocker				fLock;
				// the media thread fills while the window plays
			BSoundPlayer*		fPlayer;
			bool				fEnabled;
};


#endif	// SOUND_OUTPUT_H
