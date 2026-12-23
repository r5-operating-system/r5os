/*
 * Copyright 2003-2010 Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Marcus Overhagen
 */
#ifndef _MIXER_INPUT_H
#define _MIXER_INPUT_H


#include <MediaNode.h>
#include <RealtimeAlloc.h>

#include "MixerCore.h"
#include "MixerDebug.h"
#include "MixerUtils.h"


class ByteSwap;
class Resampler;


class MixerInput {
public:
								MixerInput(MixerCore* core,
									const media_input& input,
									float mixFrameRate, int32 mixFrameCount);
								~MixerInput();

			int32				ID();
			media_input&		MediaInput();

			void				BufferReceived(BBuffer* buffer);

			void				UpdateResamplingAlgorithm();

	// The physical input channels
			int					GetInputChannelCount();
			int					GetInputChannelType(int channel);
			void				SetInputChannelGain(int channel, float gain);
			float				GetInputChannelGain(int channel);

	// The destinations for each channel
			void				AddInputChannelDestination(int channel,
									int destinationType);
			void				RemoveInputChannelDestination(int channel,
									int destinationType);
			bool				HasInputChannelDestination(int channel,
									int destinationType);
			int 				GetInputChannelForDestination(
									int destinationType);
				// returns -1 if not found

	// The virtual mixer channels that are generated from destinations
			int					GetMixerChannelCount();
			void				SetMixerChannelGain(int mixerChannel,
									float gain);
			float				GetMixerChannelGain(int mixerChannel);
			int					GetMixerChannelType(int mixerChannel);

			void				SetEnabled(bool enabled);
			bool				IsEnabled();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The loudest sample after the gain since the last TakePeaks(), left
	// (side 0) and right (side 1); side -1 is both, for a mono input.
	// MixerCore adds one per mixed buffer; the node's hidden level
	// parameter takes them for Media's meters (issue #5680).
			void				AddPeak(int side, float peak);
			void				TakePeaks(float* peaks);
// SPDX-SnippetEnd

	// only for use by MixerCore
			bool				GetMixerChannelInfo(int mixerChannel,
									int64 framepos, bigtime_t time,
									const float** _buffer,
									uint32* _sampleOffset, int* _type,
									float* _gain);

protected:
	friend class MixerCore;

			void				SetMixBufferFormat(int32 framerate,
									int32 frames);

private:
			void				_UpdateInputChannelDestinationMask();
			void				_UpdateInputChannelDestinations();

	struct input_chan_info {
		float*					buffer_base;
		uint32					destination_mask;	// multiple or no bits sets
		float					gain;
	};

	struct mixer_chan_info {
		float*					buffer_base;
		int						destination_type;
		float					destination_gain;
	};

private:
			MixerCore*			fCore;
			media_input			fInput;
			ByteSwap*			fInputByteSwap;
			float				fChannelTypeGain[MAX_CHANNEL_TYPES];
			bool				fEnabled;
			input_chan_info*	fInputChannelInfo; // array
			int					fInputChannelCount;
			uint32				fInputChannelMask;
			mixer_chan_info*	fMixerChannelInfo; // array
			int					fMixerChannelCount;
			float*				fMixBuffer;
			int32				fMixBufferFrameRate;
			int					fMixBufferFrameCount;
			int32				fLastDataFrameWritten;
			bigtime_t			fLastDataAvailableTime;
			double				fFractionalFrames;
			Resampler**			fResampler; // array
			rtm_pool*			fRtmPool;
			bool				fUserOverridesChannelDestinations;
			int32				fDebugMixBufferFrames;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			uid_t				fOwnerUid;
			int32*				fActiveAudioUid;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			int32				fPeak[2];
// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A peak is kept as a fixed-point int32 (1.0 is 1 << 24, capped at 4.0), so
// the mix thread and the node's control thread share it without a lock.
static const float kMixerPeakScale = 16777216.0f;


static inline void
mixer_add_peak(int32* slot, float peak)
{
	if (!(peak > 0.0f))
		return;
	if (peak > 4.0f)
		peak = 4.0f;
	int32 value = (int32)(peak * kMixerPeakScale);
	int32 old = atomic_get(slot);
	while (value > old) {
		int32 seen = atomic_test_and_set(slot, value, old);
		if (seen == old)
			break;
		old = seen;
	}
}


static inline void
mixer_take_peaks(int32* slots, float* peaks)
{
	for (int i = 0; i < 2; i++)
		peaks[i] = atomic_get_and_set(&slots[i], 0) / kMixerPeakScale;
}


inline void
MixerInput::AddPeak(int side, float peak)
{
	if (side < 0 || side == 0)
		mixer_add_peak(&fPeak[0], peak);
	if (side < 0 || side == 1)
		mixer_add_peak(&fPeak[1], peak);
}


inline void
MixerInput::TakePeaks(float* peaks)
{
	mixer_take_peaks(fPeak, peaks);
}
// SPDX-SnippetEnd


inline int
MixerInput::GetMixerChannelCount()
{
	return fMixerChannelCount;
}


inline bool
MixerInput::GetMixerChannelInfo(int mixerChannel, int64 framepos,
	bigtime_t time, const float** buffer, uint32* sampleOffset, int* type,
	float* gain)
{
	// this function should not be called if we don't have a mix buffer!
	ASSERT(fMixBuffer != NULL);
	ASSERT(mixerChannel >= 0 && mixerChannel < fMixerChannelCount);
	if (!fEnabled)
		return false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Fast user switching (Q2): mute audio of hidden person sessions while
	// keeping playback running. Single atomic read, no syscalls or locks.
	if (fOwnerUid >= 1000 && fActiveAudioUid != NULL) {
		int32 activeUid = atomic_get(fActiveAudioUid);
		if (activeUid >= 0 && static_cast<uid_t>(activeUid) != fOwnerUid)
			return false;
	}
// SPDX-SnippetEnd

#if DEBUG
	if (time < (fLastDataAvailableTime - duration_for_frames(
			fMixBufferFrameRate, fMixBufferFrameCount))
		|| (time + duration_for_frames(fMixBufferFrameRate,
			fDebugMixBufferFrames)) >= fLastDataAvailableTime) {
		// Print this error for the first channel only.
		if (mixerChannel == 0) {
			ERROR("MixerInput::GetMixerChannelInfo: reading wrong data, have %lld "
				"to %lld, reading from %lld to %lld\n",
				fLastDataAvailableTime - duration_for_frames(fMixBufferFrameRate,
					fMixBufferFrameCount), fLastDataAvailableTime, time,
				time + duration_for_frames(fMixBufferFrameRate,
				fDebugMixBufferFrames));
		}
	}
#endif

	if (time > fLastDataAvailableTime)
		return false;

	int32 offset = framepos % fMixBufferFrameCount;
	if (mixerChannel == 0) {
		PRINT(3, "GetMixerChannelInfo: frames %ld to %ld\n", offset,
			offset + fDebugMixBufferFrames - 1);
	}
	*buffer = reinterpret_cast<float*>(reinterpret_cast<char*>(
		fMixerChannelInfo[mixerChannel].buffer_base)
		+ (offset * sizeof(float) * fInputChannelCount));
	*sampleOffset = sizeof(float) * fInputChannelCount;
	*type = fMixerChannelInfo[mixerChannel].destination_type;
	*gain = fMixerChannelInfo[mixerChannel].destination_gain;
	return true;
}

#endif	// _MIXER_INPUT_H
