/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host fuzz harness for the ALAC decoder of airplay_server
 * (distro/airplay/third_party/alac.c), built with AddressSanitizer and
 * UBSan by scripts/fuzz-airplay.sh. N2 of the network audit (Dec 2026).
 * Every frame lives in a heap buffer of exactly its length, and the output
 * buffer is a heap buffer of exactly the capacity passed, as
 * AirPlayPlayer::PushRtpPayload() passes it. Checked besides "no fault":
 *  - alac_allocate_buffers() refuses a frame size of 0, 0x40000001 and
 *    more than 16384 samples, and allocates for 1 to 16384;
 *  - a decoded size is never negative and never more than the capacity;
 *  - a frame with "hassize" and a sample count larger than the frame size,
 *    and a frame with uncompressed bytes that leave no sample bits, give 0;
 *  - a frame cut short gives 0 or a size within the capacity.
 * Usage: airplay-alac-fuzz <seconds>
 * Prints "alac_fuzz: <seconds>s 0 crashes" when it ends.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "alac.h"


static uint64_t gState = 0x9e3779b97f4a7c15ULL;


static uint32_t
next_random(void)
{
	gState ^= gState << 13;
	gState ^= gState >> 7;
	gState ^= gState << 17;
	return (uint32_t)(gState >> 16);
}


static int gFailures = 0;


static void
fail(const char* what)
{
	// stdout: fuzz-airplay.sh drops stderr (the decoder's FIXME lines).
	printf("alac_fuzz: FAIL %s\n", what);
	gFailures++;
}


static alac_file*
make_decoder(uint32_t frameSize, int kmodifier)
{
	alac_file* alac = alac_create(16, 2);
	if (alac == NULL)
		return NULL;
	alac->setinfo_max_samples_per_frame = frameSize;
	alac->setinfo_7a = 0;
	alac->setinfo_sample_size = 16;
	alac->setinfo_rice_historymult = 40;
	alac->setinfo_rice_initialhistory = 10;
	alac->setinfo_rice_kmodifier = (uint8_t)kmodifier;
	alac->setinfo_7f = 2;
	alac->setinfo_80 = 255;
	alac->setinfo_82 = 0;
	alac->setinfo_86 = 0;
	alac->setinfo_8a_rate = 44100;
	if (alac_allocate_buffers(alac) != 0) {
		alac_free(alac);
		return NULL;
	}
	return alac;
}


// Writes bits MSB first, as the decoder reads them.
struct bit_writer {
	uint8_t*	data;
	size_t		capacity;
	size_t		bit;
};


static void
put_bits(struct bit_writer* w, uint32_t value, int bits)
{
	for (int i = bits - 1; i >= 0; i--) {
		size_t byte = w->bit / 8;
		if (byte >= w->capacity)
			return;
		if ((value >> i) & 1)
			w->data[byte] |= (uint8_t)(0x80 >> (w->bit % 8));
		w->bit++;
	}
}


static int
decode(alac_file* alac, const uint8_t* frame, size_t length, int capacity)
{
	// Exactly the frame and exactly the capacity: ASan sees one byte more.
	uint8_t* in = (uint8_t*)malloc(length > 0 ? length : 1);
	uint8_t* out = (uint8_t*)malloc((size_t)capacity);
	if (in == NULL || out == NULL) {
		free(in);
		free(out);
		return -1;
	}
	memcpy(in, frame, length);
	int size = capacity;
	alac_decode_frame(alac, in, (int)length, out, &size);
	free(in);
	free(out);
	if (size < 0 || size > capacity)
		fail("decoded size outside the capacity");
	return size;
}


static void
fixed_cases(void)
{
	static const uint32_t refused[] = { 0, 0x40000001u, 16385, 0xffffffffu };
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		alac_file* alac = make_decoder(refused[i], 14);
		if (alac != NULL) {
			fail("frame size not refused");
			alac_free(alac);
		}
	}

	alac_file* alac = make_decoder(352, 14);
	if (alac == NULL) {
		fail("frame size 352 refused");
		return;
	}

	// Stereo, hassize, 0x10000 samples (more than the 352 of the frame).
	uint8_t frame[64];
	struct bit_writer w = { frame, sizeof(frame), 0 };
	memset(frame, 0, sizeof(frame));
	put_bits(&w, 1, 3);			// two channels
	put_bits(&w, 0, 4);
	put_bits(&w, 0, 12);
	put_bits(&w, 1, 1);			// hassize
	put_bits(&w, 0, 2);			// uncompressed bytes
	put_bits(&w, 1, 1);			// not compressed
	put_bits(&w, 0x10000, 32);	// sample count
	if (decode(alac, frame, sizeof(frame), 2048 * 4) != 0)
		fail("oversized sample count not refused");

	// Stereo, compressed, three uncompressed bytes: no sample bits left.
	memset(frame, 0, sizeof(frame));
	w.bit = 0;
	put_bits(&w, 1, 3);
	put_bits(&w, 0, 4);
	put_bits(&w, 0, 12);
	put_bits(&w, 0, 1);
	put_bits(&w, 3, 2);
	put_bits(&w, 0, 1);
	if (decode(alac, frame, sizeof(frame), 2048 * 4) != 0)
		fail("negative read sample size not refused");

	// A capacity smaller than one frame.
	memset(frame, 0, sizeof(frame));
	w.bit = 0;
	put_bits(&w, 1, 3);
	put_bits(&w, 0, 4);
	put_bits(&w, 0, 12);
	put_bits(&w, 0, 1);
	put_bits(&w, 0, 2);
	put_bits(&w, 1, 1);
	if (decode(alac, frame, sizeof(frame), 64) != 0)
		fail("frame larger than the capacity not refused");

	alac_free(alac);

	// Every frame size from 1 to 64 allocates; the predictor still has its
	// 32 warm-up samples.
	for (uint32_t size = 1; size <= 64; size++) {
		alac = make_decoder(size, 14);
		if (alac == NULL) {
			fail("small frame size refused");
			continue;
		}
		uint8_t random[256];
		for (size_t i = 0; i < sizeof(random); i++)
			random[i] = (uint8_t)next_random();
		decode(alac, random, sizeof(random), (int)size * 4);
		alac_free(alac);
	}
}


int
main(int argc, char** argv)
{
	int seconds = argc > 1 ? atoi(argv[1]) : 60;
	if (seconds <= 0)
		seconds = 60;

	fixed_cases();

	static const uint32_t sizes[] = { 1, 31, 32, 352, 1024, 2048, 4096 };
	static const int kmodifiers[] = { 0, 1, 14, 30, 31, 255 };
	const time_t end = time(NULL) + seconds;
	unsigned long frames = 0;
	while (time(NULL) < end && gFailures == 0) {
		uint32_t size = sizes[next_random() % (sizeof(sizes) / sizeof(sizes[0]))];
		int kmod = kmodifiers[next_random()
			% (sizeof(kmodifiers) / sizeof(kmodifiers[0]))];
		alac_file* alac = make_decoder(size, kmod);
		if (alac == NULL) {
			fail("frame size refused");
			break;
		}
		alac->setinfo_rice_historymult = (uint8_t)next_random();
		alac->setinfo_rice_initialhistory = (uint8_t)next_random();
		for (int i = 0; i < 64; i++) {
			uint8_t frame[2048];
			size_t length = next_random() % sizeof(frame);
			for (size_t j = 0; j < length; j++)
				frame[j] = (uint8_t)next_random();
			// Often a valid-looking start: two channels, sometimes hassize.
			if (length > 0 && (next_random() & 1) != 0)
				frame[0] = (uint8_t)((frame[0] & 0x1f) | 0x20);
			int capacity = 1 + (int)(next_random() % (2048 * 4));
			if ((next_random() & 3) == 0)
				capacity = 2048 * 4;
			decode(alac, frame, length, capacity);
			frames++;
		}
		alac_free(alac);
	}

	printf("alac_fuzz: %lu frames\n", frames);
	printf("alac_fuzz: %ds %d crashes\n", seconds, gFailures);
	return gFailures == 0 ? 0 : 1;
}
