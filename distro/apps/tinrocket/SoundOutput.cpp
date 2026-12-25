/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: plays the sounds of the game.
 */


#include "SoundOutput.h"

#include <SoundPlayer.h>

#include <AutoLocker.h>


static const float kRate = 44100;
static const size_t kBufferSamples = 512;
	// 12 ms, so that a sound comes with what it belongs to


SoundOutput::SoundOutput(const TinRocket::ToneSet& tones)
	:
	fTones(tones),
	fLock("tin rocket sound"),
	fPlayer(NULL),
	fEnabled(true)
{
	media_raw_audio_format format = media_raw_audio_format::wildcard;
	format.frame_rate = kRate;
	format.channel_count = 1;
	format.format = media_raw_audio_format::B_AUDIO_FLOAT;
	format.byte_order = B_MEDIA_HOST_ENDIAN;
	format.buffer_size = kBufferSamples * sizeof(float);
	fPlayer = new BSoundPlayer(&format, "Tin Rocket", &_FillBuffer, NULL,
		this);
	if (fPlayer->InitCheck() != B_OK || fPlayer->Start() != B_OK) {
		delete fPlayer;
		fPlayer = NULL;
		return;
	}
	fPlayer->SetHasData(true);
}


SoundOutput::~SoundOutput()
{
	if (fPlayer != NULL)
		fPlayer->Stop();
	delete fPlayer;
}


void
SoundOutput::PlaySound(TinRocket::SoundNumber sound)
{
	if (!fEnabled || fPlayer == NULL)
		return;
	AutoLocker<BLocker> locker(fLock);
	fMixer.Play(fTones.ToneAt(sound));
}


void
SoundOutput::SetEnabled(bool enabled)
{
	fEnabled = enabled;
	if (!enabled)
		Stop();
}


void
SoundOutput::Stop()
{
	AutoLocker<BLocker> locker(fLock);
	fMixer.Stop();
}


/*static*/ void
SoundOutput::_FillBuffer(void* self, void* buffer, size_t size,
	const media_raw_audio_format& format)
{
	SoundOutput* output = (SoundOutput*)self;
	if (format.format != media_raw_audio_format::B_AUDIO_FLOAT
		|| format.channel_count == 0)
		return;
	const size_t channels = format.channel_count;
	const size_t count = size / sizeof(float) / channels;
	float* samples = (float*)buffer;
	{
		AutoLocker<BLocker> locker(output->fLock);
		output->fMixer.Fill(samples, count, format.frame_rate);
	}
	// Every channel gets the same, from the last sample to the first, as
	// they lie in the same buffer.
	for (size_t i = count; channels > 1 && i-- > 0;) {
		const float sample = samples[i];
		for (size_t channel = 0; channel < channels; channel++)
			samples[i * channels + channel] = sample;
	}
}
