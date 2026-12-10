/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#include "AirPlayPlayer.h"
#include "AirPlayCrypto.h"

#include <Autolock.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>


static const int kRingFrames = 44100 * 2;
// One RTP packet decodes into a stack buffer of this many stereo frames.
// The frame size comes from the sender's SDP (352 for AirPlay 1); a larger
// one is refused instead of trusted.
static const int kMaxFrameSamples = 2048;


AirPlayPlayer::AirPlayPlayer()
	:
	fLock("airplay-player"),
	fPlayer(NULL),
	fAlac(NULL),
	fEncrypted(false),
	fPcm(false),
	fFrameBytes(0),
	fGain(1.0f),
	fRing(NULL),
	fRingBytes(0),
	fRead(0),
	fWrite(0),
	fAvail(0)
{
	memset(fAesKey, 0, sizeof(fAesKey));
	memset(fAesIv, 0, sizeof(fAesIv));
}


AirPlayPlayer::~AirPlayPlayer()
{
	Stop();
}


status_t
AirPlayPlayer::Configure(const int32* fmtp, const uint8_t* aesKey,
	const uint8_t* aesIv, bool encrypted)
{
	int frameSize = fmtp != NULL ? fmtp[1] : 352;
	int sampleSize = fmtp != NULL ? fmtp[3] : 16;
	int rate = fmtp != NULL ? fmtp[11] : 44100;

	if (frameSize <= 0)
		frameSize = 352;
	if (sampleSize != 16)
		sampleSize = 16;
	if (rate <= 0)
		rate = 44100;

	Stop();

	// The fmtp values come from the network (RTSP ANNOUNCE): a frame larger
	// than the decode buffer, or a rate the sound player cannot use, is
	// refused (N2 of the network audit, Dec 2026).
	if (frameSize > kMaxFrameSamples || rate > 192000)
		return B_BAD_VALUE;

	const bool pcm = (fmtp == NULL || fmtp[0] == 0);
	alac_file* alac = NULL;
	if (!pcm) {
		if (fmtp[6] < 0 || fmtp[6] > 30)
			return B_BAD_VALUE;
		alac = alac_create(sampleSize, 2);
		if (alac == NULL)
			return B_NO_MEMORY;
		alac->setinfo_max_samples_per_frame = (uint32_t)frameSize;
		alac->setinfo_7a = (uint8_t)fmtp[2];
		alac->setinfo_sample_size = (uint8_t)sampleSize;
		alac->setinfo_rice_historymult = (uint8_t)fmtp[4];
		alac->setinfo_rice_initialhistory = (uint8_t)fmtp[5];
		alac->setinfo_rice_kmodifier = (uint8_t)fmtp[6];
		alac->setinfo_7f = (uint8_t)fmtp[7];
		alac->setinfo_80 = (uint16_t)fmtp[8];
		alac->setinfo_82 = (uint32_t)fmtp[9];
		alac->setinfo_86 = (uint32_t)fmtp[10];
		alac->setinfo_8a_rate = (uint32_t)rate;
		if (alac_allocate_buffers(alac) != 0) {
			alac_free(alac);
			return B_NO_MEMORY;
		}
	}

	uint8_t* ring = (uint8_t*)malloc((size_t)kRingFrames * 4);
	if (ring == NULL) {
		if (alac != NULL)
			alac_free(alac);
		return B_NO_MEMORY;
	}

	// The RTP thread reads these under fLock (PushRtpPayload()).
	fLock.Lock();
	fEncrypted = encrypted;
	fPcm = pcm;
	fFrameBytes = frameSize * 2 * (sampleSize / 8);
	if (aesKey != NULL)
		memcpy(fAesKey, aesKey, 16);
	if (aesIv != NULL)
		memcpy(fAesIv, aesIv, 16);
	fAlac = alac;
	fRing = ring;
	fRingBytes = kRingFrames * 4;
	fRead = fWrite = fAvail = 0;
	fLock.Unlock();

	media_raw_audio_format format = media_raw_audio_format::wildcard;
	format.frame_rate = (float)rate;
	format.channel_count = 2;
	format.format = media_raw_audio_format::B_AUDIO_SHORT;
	format.byte_order = B_MEDIA_LITTLE_ENDIAN;
	format.buffer_size = 4096;

	fPlayer = new BSoundPlayer(&format, "AirPlay", _PlayBuffer, NULL, this);
	if (fPlayer->InitCheck() != B_OK) {
		status_t err = fPlayer->InitCheck();
		delete fPlayer;
		fPlayer = NULL;
		return err;
	}
	fPlayer->SetHasData(true);
	return B_OK;
}


status_t
AirPlayPlayer::Start()
{
	if (fPlayer == NULL)
		return B_NO_INIT;
	return fPlayer->Start();
}


void
AirPlayPlayer::Stop()
{
	// The sound player first, outside fLock: its Stop() waits for _Fill(),
	// which takes fLock.
	if (fPlayer != NULL) {
		fPlayer->Stop();
		delete fPlayer;
		fPlayer = NULL;
	}

	// Under fLock, so an RTP packet that is being decoded finishes before
	// its decoder and ring go (N3 of the network audit, Dec 2026).
	fLock.Lock();
	alac_file* alac = fAlac;
	uint8_t* ring = fRing;
	fAlac = NULL;
	fRing = NULL;
	fRingBytes = 0;
	fRead = fWrite = fAvail = 0;
	fLock.Unlock();

	if (alac != NULL)
		alac_free(alac);
	free(ring);
}


void
AirPlayPlayer::SetVolumeDb(float db)
{
	if (db > 0)
		db = 0;
	if (db < -30)
		db = -30;
	fGain = powf(10.0f, db / 20.0f);
	if (fPlayer != NULL)
		fPlayer->SetVolume(fGain);
}


void
AirPlayPlayer::PushRtpPayload(const uint8_t* data, int len)
{
	uint8_t packet[2048];
	int16_t pcm[kMaxFrameSamples * 2];
	const uint8_t* payload;
	int payloadLen;
	int outBytes;

	if (len <= 12)
		return;

	payload = data + 12;
	payloadLen = len - 12;
	if (payloadLen > (int)sizeof(packet))
		payloadLen = (int)sizeof(packet);
	memcpy(packet, payload, (size_t)payloadLen);

	// fLock from here: Stop() and Configure() may not free the decoder or
	// the ring while this packet uses them.
	BAutolock locker(fLock);
	if (fRing == NULL)
		return;

	if (fEncrypted)
		r5_aes_cbc_decrypt(fAesKey, fAesIv, packet, payloadLen);

	if (fPcm || fAlac == NULL) {
		outBytes = payloadLen;
		if (outBytes > (int)sizeof(pcm))
			outBytes = (int)sizeof(pcm);
		memcpy(pcm, packet, (size_t)outBytes);
	} else {
		// The capacity goes in, the bytes written come out; a frame that
		// does not fit or is malformed gives 0 (N2).
		int outsize = (int)sizeof(pcm);
		alac_decode_frame(fAlac, packet, payloadLen, pcm, &outsize);
		outBytes = outsize;
		if (outBytes < 0 || outBytes > (int)sizeof(pcm))
			outBytes = 0;
	}

	int off = 0;
	while (off < outBytes && fAvail < fRingBytes) {
		int chunk = outBytes - off;
		int space = fRingBytes - fWrite;
		int room = fRingBytes - fAvail;
		if (chunk > space)
			chunk = space;
		if (chunk > room)
			chunk = room;
		if (chunk <= 0)
			break;
		memcpy(fRing + fWrite, (uint8_t*)pcm + off, (size_t)chunk);
		fWrite = (fWrite + chunk) % fRingBytes;
		fAvail += chunk;
		off += chunk;
	}
}


void
AirPlayPlayer::_PlayBuffer(void* cookie, void* buffer, size_t size,
	const media_raw_audio_format& /*format*/)
{
	static_cast<AirPlayPlayer*>(cookie)->_Fill(buffer, size);
}


void
AirPlayPlayer::_Fill(void* buffer, size_t size)
{
	uint8_t* out = (uint8_t*)buffer;
	size_t filled = 0;

	fLock.Lock();
	while (filled < size && fAvail > 0) {
		int chunk = (int)(size - filled);
		int contig = fRingBytes - fRead;
		if (chunk > contig)
			chunk = contig;
		if (chunk > fAvail)
			chunk = fAvail;
		memcpy(out + filled, fRing + fRead, (size_t)chunk);
		fRead = (fRead + chunk) % fRingBytes;
		fAvail -= chunk;
		filled += (size_t)chunk;
	}
	fLock.Unlock();

	if (filled < size)
		memset(out + filled, 0, size - filled);
}
