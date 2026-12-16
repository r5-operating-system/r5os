/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BWaveEffect: the pieces of a won game fly over the window in an
 * R5 wave.
 */


#include "WaveEffect.h"

#include <math.h>
#include <new>
#include <string.h>
#include <vector>


namespace BGameKit {


struct BWaveEffect::Data {
	BRect				area;
	bigtime_t			interval;
	bigtime_t			flight;
	bigtime_t			start;
	std::vector<BPoint>	pieces;

	Data()
		:
		area(0, 0, 639, 479),
		interval(55000),
		flight(1500000),
		start(0)
	{
	}
};


BWaveEffect::BWaveEffect()
	:
	fData(new(std::nothrow) Data)
{
}


BWaveEffect::~BWaveEffect()
{
	delete fData;
}


void
BWaveEffect::SetArea(BRect area)
{
	if (fData != NULL && area.IsValid())
		fData->area = area;
}


void
BWaveEffect::SetTiming(bigtime_t interval, bigtime_t flight)
{
	if (fData == NULL)
		return;
	fData->interval = interval < 0 ? 0 : interval;
	fData->flight = flight < 1000 ? 1000 : flight;
}


int32
BWaveEffect::AddPiece(BPoint center)
{
	if (fData == NULL)
		return -1;
	try {
		fData->pieces.push_back(center);
	} catch (...) {
		return -1;
	}
	return (int32)fData->pieces.size() - 1;
}


int32
BWaveEffect::CountPieces() const
{
	return fData != NULL ? (int32)fData->pieces.size() : 0;
}


void
BWaveEffect::MakeEmpty()
{
	if (fData != NULL)
		fData->pieces.clear();
}


void
BWaveEffect::Start(bigtime_t now)
{
	if (fData != NULL)
		fData->start = now;
}


bigtime_t
BWaveEffect::Duration() const
{
	if (fData == NULL || fData->pieces.empty())
		return 0;
	return fData->interval * (bigtime_t)(fData->pieces.size() - 1)
		+ fData->flight;
}


bool
BWaveEffect::IsRunning(bigtime_t now) const
{
	return fData != NULL && !fData->pieces.empty()
		&& now >= fData->start && now < fData->start + Duration();
}


status_t
BWaveEffect::GetPiece(int32 index, bigtime_t now, wave_piece* piece) const
{
	if (fData == NULL || piece == NULL)
		return B_BAD_VALUE;
	if (index < 0 || index >= (int32)fData->pieces.size())
		return B_BAD_INDEX;

	BPoint from = fData->pieces[index];
	piece->center = from;
	piece->angle = 0;
	piece->alpha = 1;
	piece->flying = false;
	memset(piece->_reserved, 0, sizeof(piece->_reserved));

	bigtime_t leaves = fData->start + fData->interval * index;
	if (now < leaves)
		return B_OK;
	float t = (float)(now - leaves) / (float)fData->flight;
	if (t >= 1) {
		piece->flying = true;
		piece->alpha = 0;
		return B_OK;
	}

	// Ease in: slow from its place, faster over the window. Every other
	// piece goes the other way; the sine makes the wave, and it sinks as
	// it goes, so the pieces leave the area at the bottom corners.
	float u = t * t * (3 - 2 * t) * 0.35f + t * t * 0.65f;
	float direction = index % 2 == 0 ? -1 : 1;
	float width = fData->area.Width();
	float height = fData->area.Height();
	piece->flying = true;
	piece->center.x = from.x + direction * u * width * 0.9f;
	piece->center.y = from.y - sinf(u * (float)M_PI * 2.5f) * height * 0.18f
		+ u * height * 0.55f;
	piece->angle = direction * u * 200;
	piece->alpha = u > 0.85f ? (1 - u) / 0.15f : 1;
	return B_OK;
}


}	// namespace BGameKit
