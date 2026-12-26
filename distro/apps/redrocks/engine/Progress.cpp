/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a person has in a game, and how it is saved.
 */


#include "Progress.h"

#include <algorithm>


static const int32_t kPointsPerKeen = 20000;
static const int32_t kMostPoints = 999999999;
static const int32_t kMostThings = 9999;
static const uint8_t kFormat = 1;


int
Progress::CountDone() const
{
	return (int)std::count(done, done + kLevelCount, true);
}


bool
Progress::HasAllParts() const
{
	return std::count(parts, parts + kPartCount, true) == kPartCount;
}


int32_t
Progress::NextKeenAt() const
{
	return (score / kPointsPerKeen + 1) * kPointsPerKeen;
}


int
Progress::AddPoints(int32_t points)
{
	const int before = score / kPointsPerKeen;
	score = std::max(0, std::min(kMostPoints - points, score) + points);
	const int more = std::max(0, score / kPointsPerKeen - before);
	keens += more;
	return more;
}


Bytes
Progress::Save() const
{
	Bytes data;
	const auto put = [&](int32_t value) {
		for (int shift = 0; shift < 32; shift += 8)
			data.push_back((uint8_t)((uint32_t)value >> shift));
	};
	data.push_back(kFormat);
	put(score);
	put(keens);
	put(shots);
	put(mapX);
	put(mapY);
	data.push_back(pogo);
	data.push_back(placed);
	data.insert(data.end(), parts, parts + kPartCount);
	data.insert(data.end(), done, done + kLevelCount);
	return data;
}


bool
Progress::Restore(const uint8_t* data, size_t size)
{
	ByteReader in(data, size);
	Progress saved;
	bool good = in.U8() == kFormat;
	const auto flag = [&]() {
		const uint8_t value = in.U8();
		good = good && value <= 1;
		return value == 1;
	};
	saved.score = in.S32();
	saved.keens = in.S32();
	saved.shots = in.S32();
	saved.mapX = in.S32();
	saved.mapY = in.S32();
	saved.pogo = flag();
	saved.placed = flag();
	for (bool& part : saved.parts)
		part = flag();
	for (bool& level : saved.done)
		level = flag();
	if (!good || !in.IsGood() || in.Remaining() != 0
		|| saved.score < 0 || saved.score > kMostPoints
		|| saved.keens < 0 || saved.keens > kMostThings
		|| saved.shots < 0 || saved.shots > kMostThings)
		return false;
	*this = saved;
	return true;
}
