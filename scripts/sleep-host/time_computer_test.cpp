/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs the clock of the sound cards (TimeComputer of the multi_audio add-on)
 * with a card that starts to count from 0 again, that stands still, and both,
 * as after a sleep. The time may not jump, and the drift may never be 0 or
 * less: BTimeSource::PublishTime() then stops the media server.
 */


#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <random>

#include "TimeComputer.h"


static int sFailures = 0;


static void
check(bool good, const char* what)
{
	printf("%s %s\n", good ? "PASS" : "FAIL", what);
	if (!good)
		sFailures++;
}


struct Card {
	TimeComputer	computer;
	double			rate;
	uint64			bufferFrames;
	double			speed;		// of the card's clock, 1 is exact
	bigtime_t		now = 1000000;
	uint64			frames = 0;
	double			lowestDrift = 1;
	double			highestDrift = 1;
	bigtime_t		furthestBack = 0;
	bigtime_t		furthestAhead = 0;

	Card(double rate, uint64 bufferFrames, double speed)
		:
		rate(rate),
		bufferFrames(bufferFrames),
		speed(speed)
	{
		computer.Init(rate, now);
	}

	void Stamp()
	{
		// What a program that asks for the time now gets, before and after.
		bigtime_t before = computer.PerformanceTime()
			+ bigtime_t((now - computer.RealTime()) * computer.Drift());
		computer.AddTimeStamp(now, frames);
		bigtime_t step = computer.PerformanceTime() - before;
		furthestBack = std::min(furthestBack, step);
		furthestAhead = std::max(furthestAhead, step);
		lowestDrift = std::min(lowestDrift, computer.Drift());
		highestDrift = std::max(highestDrift, computer.Drift());
	}

	void Play(int buffers)
	{
		for (int i = 0; i < buffers; i++) {
			now += bigtime_t(bufferFrames * 1000000 / rate / speed);
			frames += bufferFrames;
			Stamp();
		}
	}

	void Clear()
	{
		lowestDrift = highestDrift = 1;
		furthestBack = furthestAhead = 0;
	}

	bool Good(double drift, bigtime_t step) const
	{
		bool good = lowestDrift > 1 - drift && highestDrift < 1 + drift
			&& furthestBack > -step && furthestAhead < step;
		if (!good) {
			printf("  drift %f to %f, the time %lld to +%lld us\n",
				lowestDrift, highestDrift, (long long)furthestBack,
				(long long)furthestAhead);
		}
		return good;
	}
};


static void
test_card(const char* name, double rate, uint64 bufferFrames, double speed)
{
	char what[200];
	const bigtime_t gap = 2900000;
		// how long the devices stand still in a sleep in QEMU

	// Short and long before the sleep: the count goes back less or more.
	for (int before : { 1, 5, 40, 400 }) {
		Card again(rate, bufferFrames, speed);
		again.Play(before);
		again.Clear();
		again.frames = 0;
		again.Play(100);
		snprintf(what, sizeof(what), "%s, %d buffers, then counts from 0",
			name, before);
		check(again.Good(0.01, 2000), what);

		Card still(rate, bufferFrames, speed);
		still.Play(before);
		still.Clear();
		still.now += gap;
		still.Play(100);
		snprintf(what, sizeof(what), "%s, %d buffers, then stands still",
			name, before);
		check(still.Good(0.01, 2000), what);

		Card both(rate, bufferFrames, speed);
		both.Play(before);
		both.Clear();
		for (int round = 0; round < 10; round++) {
			both.now += gap;
			both.frames = 0;
			both.Play(before);
		}
		both.Play(100);
		snprintf(what, sizeof(what), "%s, %d buffers, ten times both", name,
			before);
		check(both.Good(0.01, 2000), what);
	}

	// A card with a clock of its own is still followed.
	Card longer(rate, bufferFrames, speed);
	longer.Play(2000);
	double drift = longer.computer.Drift();
	snprintf(what, sizeof(what), "%s, its own speed is measured", name);
	check(drift > speed - 0.0005 && drift < speed + 0.0005, what);
}


/*!	Late interrupts, lost buffers, a count that stands still, goes on or starts
	again, in any order.
*/
static void
test_anything()
{
	std::mt19937 random(5);
	bool positive = true;
	bigtime_t furthest = 0;
	for (int run = 0; run < 2000; run++) {
		const uint64 sizes[] = { 128, 512, 2048, 6144 };
		Card card(48000, sizes[random() % 4], 1);
		const bigtime_t buffer = card.bufferFrames * 1000000 / 48000;
		for (int i = 0; i < 300; i++) {
			// MultiAudioNode passes no two that are closer than half a buffer.
			card.now += buffer / 2 + 1 + random() % buffer;
			switch (random() % 40) {
				case 0:
					card.frames = 0;
					break;
				case 1:
					card.now += random() % 5000000;
					break;
				case 2:
					card.frames += card.bufferFrames * (random() % 20);
					break;
				case 3:
					break;
				default:
					card.frames += card.bufferFrames;
			}
			card.Stamp();
			if (!(card.computer.Drift() > 0))
				positive = false;
		}
		furthest = std::max(furthest,
			std::max(card.furthestAhead, -card.furthestBack));
	}
	check(positive, "anything: the drift is always more than 0");
	// Less than 100 ms is taken for a late interrupt and corrected by half.
	printf("  the time was corrected by at most %lld us\n",
		(long long)furthest);
	check(furthest <= 50001, "anything: the time never jumps");
}


int
main()
{
	test_card("96 kHz, 6144 frames", 96000, 6144, 1);
	test_card("48 kHz, 512 frames", 48000, 512, 1.0005);
	test_card("44.1 kHz, 2048 frames", 44100, 2048, 0.9995);
	test_anything();
	if (sFailures == 0)
		printf("the clock of the sound cards: all passed\n");
	return sFailures == 0 ? 0 : 1;
}
