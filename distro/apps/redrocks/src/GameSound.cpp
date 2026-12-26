/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Plays what the speaker of the game makes.
 */


#include "GameSound.h"

#include <AutoLocker.h>
#include <SoundPlayer.h>

#include <string.h>


static const float kVolume = 0.2f;
	// a square tone is loud


GameSound::GameSound(const std::vector<Sound>& sounds)
	:
	fSounds(sounds),
	fLock("game sound"),
	fPlayer(NULL),
	fStarted(false),
	fEnabled(true),
	fPaused(false)
{
}


GameSound::~GameSound()
{
	if (fPlayer != NULL)
		fPlayer->Stop();
	delete fPlayer;
}


void
GameSound::SetEnabled(bool enabled)
{
	fEnabled = enabled;
	if (!enabled)
		Silence();
}


void
GameSound::_Start()
{
	// At the first sound, so that a game without them needs no audio
	// device.
	fStarted = true;
	media_raw_audio_format format = media_raw_audio_format::wildcard;
	format.frame_rate = 48000;
	format.channel_count = 1;
	format.format = media_raw_audio_format::B_AUDIO_FLOAT;
	format.byte_order = B_MEDIA_HOST_ENDIAN;
	format.buffer_size = 1024 * sizeof(float);
	BSoundPlayer* player = new BSoundPlayer(&format, "Red Rocks", _Fill, NULL,
		this);
	const media_raw_audio_format given = player->Format();
	if (player->InitCheck() != B_OK || given.frame_rate <= 0
		|| given.format != media_raw_audio_format::B_AUDIO_FLOAT) {
		delete player;
		return;
	}
	fSpeaker.reset(new Speaker(fSounds, given.frame_rate));
	fPlayer = player;
	fPlayer->SetHasData(true);
	if (fPlayer->Start() != B_OK) {
		delete fPlayer;
		fPlayer = NULL;
	}
}


void
GameSound::Play(const std::vector<int>& sounds)
{
	if (!fEnabled || sounds.empty())
		return;
	if (!fStarted)
		_Start();
	if (fPlayer == NULL)
		return;
	AutoLocker<BLocker> locker(fLock);
	for (const int sound : sounds)
		fSpeaker->Play(sound);
}


void
GameSound::SetPaused(bool paused)
{
	AutoLocker<BLocker> locker(fLock);
	fPaused = paused;
}


void
GameSound::Silence()
{
	AutoLocker<BLocker> locker(fLock);
	if (fSpeaker)
		fSpeaker->Stop();
}


/*static*/ void
GameSound::_Fill(void* cookie, void* buffer, size_t size,
	const media_raw_audio_format& format)
{
	GameSound* self = (GameSound*)cookie;
	const size_t channels = format.channel_count > 0
		? format.channel_count : 1;
	const size_t frames = size / sizeof(float) / channels;
	float* samples = (float*)buffer;
	memset(buffer, 0, size);
	{
		AutoLocker<BLocker> locker(self->fLock);
		if (self->fPaused || !self->fSpeaker)
			return;
		self->fSpeaker->Render(samples, frames);
	}
	// From the last to the first, so that none is written over before it
	// is read.
	for (size_t i = frames; i-- > 0;) {
		const float sample = samples[i] * kVolume;
		for (size_t channel = 0; channel < channels; channel++)
			samples[i * channels + channel] = sample;
	}
}
