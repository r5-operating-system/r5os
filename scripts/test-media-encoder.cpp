/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The Media Kit's encoder (AVCodecEncoder.cpp) with a large buffer. The same
 * sound goes in once in one call and once in small pieces: what comes out
 * must be the same, byte for byte. FFmpeg's FIFO takes 1 MiB at most, and
 * the encoder did not look at its answer, so 3 MiB in one call was lost
 * without an error.
 *
 * test-media-encoder.sh builds and runs it with an FFmpeg for the host.
 */
#include "AVCodecEncoder.h"
#include "EncoderTable.h"
#include "gfx_util.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <string>
#include <vector>


static const int kChannels = 2;

struct Output {
	std::string	bytes;
	int			chunks;
	int			refused;
};

static Output* sOutput;
static bool sWriteFails;


status_t
Encoder::WriteChunk(const void* chunk, size_t size, media_encode_info* info)
{
	if (sWriteFails)
		return B_ERROR;
	sOutput->bytes.append((const char*)&info->start_time, sizeof(info->start_time));
	sOutput->bytes.append((const char*)chunk, size);
	sOutput->chunks++;
	return B_OK;
}


AVPixelFormat
colorspace_to_pixfmt(color_space)
{
	return AV_PIX_FMT_BGR0;
}


AVCodecID
raw_audio_codec_id_for(const media_format&)
{
	return AV_CODEC_ID_PCM_F32LE;
}


static Output
encode(AVCodecID codec, uint32 sampleFormat, const void* sound, int64 frames,
	int64 framesPerCall)
{
	Output output = {};
	sOutput = &output;

	media_format format = {};
	format.type = B_MEDIA_RAW_AUDIO;
	format.u.raw_audio.frame_rate = 48000;
	format.u.raw_audio.channel_count = kChannels;
	format.u.raw_audio.format = sampleFormat;
	format.u.raw_audio.byte_order = B_MEDIA_LITTLE_ENDIAN;

	AVCodecEncoder encoder(codec, 1);
	if (encoder.SetUp(&format) != B_OK) {
		output.refused = -1;
		return output;
	}

	size_t frameBytes = kChannels
		* (sampleFormat & media_raw_audio_format::B_AUDIO_SIZE_MASK);
	for (int64 done = 0; done < frames; done += framesPerCall) {
		media_encode_info info = {};
		if (encoder.Encode((const uint8*)sound + done * frameBytes,
				std::min(framesPerCall, frames - done), &info) != B_OK) {
			output.refused++;
		}
	}
	return output;
}


int
main()
{
	av_log_set_level(AV_LOG_ERROR);

	// 3 MiB of stereo float, and one frame that is left over. FLAC takes no
	// float; the writer of the plugin asks the program for 16 bits then.
	const int64 kFrames = 3 * 1024 * 1024 / (kChannels * sizeof(float)) + 1;
	std::vector<float> sound(kFrames * kChannels);
	std::vector<int16_t> sound16(kFrames * kChannels);
	for (int64 i = 0; i < kFrames; i++) {
		sound[i * 2] = 0.5 * sin(i * 2 * M_PI * 440 / 48000);
		sound[i * 2 + 1] = 0.5 * sin(i * 2 * M_PI * 660 / 48000);
		sound16[i * 2] = sound[i * 2] * 32767;
		sound16[i * 2 + 1] = sound[i * 2 + 1] * 32767;
	}

	const uint32 kFloat = media_raw_audio_format::B_AUDIO_FLOAT;
	const uint32 kShort = media_raw_audio_format::B_AUDIO_SHORT;
	const struct {
		const char*	name;
		AVCodecID	id;
		int			frameSize;
		uint32		sampleFormat;
		const void*	sound;
	} kCodecs[] = {
		{"aac", AV_CODEC_ID_AAC, 1024, kFloat, sound.data()},
		{"ac3", AV_CODEC_ID_AC3, 1536, kFloat, sound.data()},
		{"flac", AV_CODEC_ID_FLAC, 4608, kShort, sound16.data()},
		{"pcm", AV_CODEC_ID_PCM_F32LE, 0, kFloat, sound.data()}
	};

	int failed = 0;
	for (const auto& codec : kCodecs) {
		Output large = encode(codec.id, codec.sampleFormat, codec.sound, kFrames,
			kFrames);
		Output small = encode(codec.id, codec.sampleFormat, codec.sound, kFrames,
			1000);

		// An encoder may hold back a few frames until the end. Sound that is
		// not compressed comes out as it went in, one chunk for each call.
		bool complete = codec.frameSize == 0
			? large.bytes.size() == sizeof(bigtime_t) + sound.size() * sizeof(float)
			: large.chunks >= kFrames / codec.frameSize - 4
				&& large.bytes == small.bytes;
		bool good = complete && large.refused == 0 && small.refused == 0;
		printf("%s %s: one call %d chunks, small calls %d chunks, refused %d and %d\n",
			good ? "ok" : "FAIL", codec.name, large.chunks, small.chunks,
			large.refused, small.refused);
		failed += !good;
	}

	// An error in the middle of a large buffer reaches the program.
	sWriteFails = true;
	Output output = encode(AV_CODEC_ID_AAC, kFloat, sound.data(), kFrames,
		kFrames);
	printf("%s error: refused %d\n", output.refused == 1 ? "ok" : "FAIL", output.refused);
	failed += output.refused != 1;

	return failed != 0;
}
