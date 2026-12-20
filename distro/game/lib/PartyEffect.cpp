/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BPartyEffect (docs/LIBR5.md, "Game Kit"). The timings follow
 * docs/design/doubles-mockup/demo.html (owner, 15 Dec 2026).
 */


#include "PartyEffect.h"

#include <View.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>
#include <vector>


namespace BGameKit {


namespace {


enum piece_kind {
	kSpark,
	kConfetti
};


struct Piece {
	piece_kind	kind;
	bigtime_t	start;
		// after Start()
	bigtime_t	life;
	float		x;
	float		y;
	float		vx;
	float		vy;
	float		size;
	float		spin;
		// degrees per second
	float		sway;
		// confetti: how far it swings
	rgb_color	color;
};


const rgb_color kWaveColors[] = {
	{ 0x00, 0x84, 0xff, 255 },
	{ 0x38, 0x98, 0xff, 255 },
	{ 0x65, 0xb8, 0x91, 255 },
	{ 0xff, 0xb8, 0x00, 255 },
	{ 0xff, 0xd6, 0x33, 255 },
	{ 0xff, 0xff, 0xff, 255 }
};

// The air slows a spark: it covers 1 - 1/e of its way in 1 / kDrag
// seconds.
const float kDrag = 2.2f;


}	// namespace


struct BPartyEffect::Data {
	std::vector<Piece>		pieces;
	std::vector<rgb_color>	colors;
	float					gravity;
	uint32					random;
	bigtime_t				started;
	int32					nextColor;

	float Random()
	{
		// xorshift32, 0 to 1
		uint32 x = random;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		random = x;
		return (x & 0xffffff) / (float)0x1000000;
	}

	rgb_color NextColor()
	{
		rgb_color color = colors[nextColor % colors.size()];
		nextColor++;
		return color;
	}
};


BPartyEffect::BPartyEffect()
	:
	fData(new(std::nothrow) Data)
{
	memset(_reserved, 0, sizeof(_reserved));
	if (fData == NULL)
		return;
	fData->gravity = 160;
	fData->random = 0x2545f491;
	fData->started = 0;
	fData->nextColor = 0;
	SetColors(kWaveColors, sizeof(kWaveColors) / sizeof(kWaveColors[0]));
}


BPartyEffect::~BPartyEffect()
{
	delete fData;
}


void
BPartyEffect::SetColors(const rgb_color* colors, int32 count)
{
	if (fData == NULL || colors == NULL || count < 1)
		return;
	fData->colors.assign(colors, colors + count);
	fData->nextColor = 0;
}


void
BPartyEffect::SetGravity(float gravity)
{
	if (fData != NULL)
		fData->gravity = gravity;
}


void
BPartyEffect::SetSeed(uint32 seed)
{
	if (fData != NULL)
		fData->random = seed != 0 ? seed : 0x2545f491;
}


void
BPartyEffect::AddBurst(BPoint origin, int32 count, bigtime_t delay,
	float speed)
{
	if (fData == NULL || count < 1)
		return;
	for (int32 i = 0; i < count; i++) {
		Piece piece;
		piece.kind = kSpark;
		float angle = fData->Random() * 2 * M_PI;
		float velocity = speed * (0.26f + 0.74f * fData->Random());
		piece.start = delay;
		piece.life = 1300000 + (bigtime_t)(fData->Random() * 500000);
		piece.x = origin.x;
		piece.y = origin.y;
		// vx and vy: how far it flies before the air stops it
		piece.vx = cosf(angle) * velocity;
		piece.vy = sinf(angle) * velocity;
		// 4, 6 or 8 pixels
		piece.size = 4 + 2 * (int32)(fData->Random() * 3);
		piece.spin = 0;
		piece.sway = 0;
		piece.color = fData->NextColor();
		fData->pieces.push_back(piece);
	}
}


void
BPartyEffect::AddConfetti(BRect area, int32 count, bigtime_t delay,
	bigtime_t spread)
{
	if (fData == NULL || count < 1)
		return;
	for (int32 i = 0; i < count; i++) {
		Piece piece;
		piece.kind = kConfetti;
		piece.start = delay + (bigtime_t)(fData->Random() * spread);
		piece.life = 1800000 + (bigtime_t)(fData->Random() * 1400000);
		piece.x = area.left + fData->Random() * area.Width();
		piece.y = area.top - 20;
		piece.vx = 0;
		piece.vy = (area.Height() + 40) / (piece.life / 1000000.0f);
		piece.size = 6;
		piece.spin = 120 + fData->Random() * 360;
		piece.sway = (fData->Random() - 0.5f) * 140;
		// confetti only takes the four wave colours
		piece.color = fData->colors[i % std::min((size_t)4,
			fData->colors.size())];
		fData->pieces.push_back(piece);
	}
}


void
BPartyEffect::MakeEmpty()
{
	if (fData != NULL)
		fData->pieces.clear();
}


void
BPartyEffect::Start(bigtime_t now)
{
	if (fData != NULL)
		fData->started = now;
}


bigtime_t
BPartyEffect::Duration() const
{
	if (fData == NULL)
		return 0;
	bigtime_t end = 0;
	for (size_t i = 0; i < fData->pieces.size(); i++) {
		const Piece& piece = fData->pieces[i];
		end = std::max(end, piece.start + piece.life);
	}
	return end;
}


bool
BPartyEffect::IsRunning(bigtime_t now) const
{
	return fData != NULL && !fData->pieces.empty()
		&& now - fData->started < Duration();
}


int32
BPartyEffect::GetPieces(bigtime_t now, party_piece* pieces,
	int32 maxCount) const
{
	if (fData == NULL)
		return 0;
	int32 count = 0;
	bigtime_t elapsed = now - fData->started;
	for (size_t i = 0; i < fData->pieces.size(); i++) {
		const Piece& piece = fData->pieces[i];
		bigtime_t age = elapsed - piece.start;
		if (age < 0 || age >= piece.life)
			continue;
		float t = age / 1000000.0f;
		float share = (float)age / piece.life;
		party_piece out;
		out.size = piece.size;
		out.color = piece.color;
		if (piece.kind == kSpark) {
			// Out fast, slowed by the air, then falling; it fades in the
			// last 45 % of its life.
			float way = 1 - expf(-t * kDrag);
			out.center.x = piece.x + piece.vx * way;
			out.center.y = piece.y + piece.vy * way
				+ 0.5f * fData->gravity * t * t;
			out.angle = 0;
			float fade = share < 0.55f ? 1 : 1 - (share - 0.55f) / 0.45f;
			out.color.alpha = (uint8)(piece.color.alpha * fade);
		} else {
			// Falls faster towards the end (ease in), swinging sideways.
			out.center.x = piece.x + piece.sway * share
				+ sinf(t * 3 + piece.x) * 6;
			out.center.y = piece.y + piece.vy * piece.life / 1000000.0f
				* share * share;
			out.angle = piece.spin * t;
		}
		if (pieces != NULL && count < maxCount)
			pieces[count] = out;
		count++;
	}
	return count;
}


void
BPartyEffect::Draw(BView* view, bigtime_t now) const
{
	if (view == NULL || fData == NULL)
		return;
	int32 count = GetPieces(now, NULL, 0);
	if (count == 0)
		return;
	party_piece* pieces = new(std::nothrow) party_piece[count];
	if (pieces == NULL)
		return;
	count = std::min(count, GetPieces(now, pieces, count));

	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	for (int32 i = 0; i < count; i++) {
		const party_piece& piece = pieces[i];
		view->SetHighColor(piece.color);
		float half = piece.size / 2;
		if (piece.angle == 0) {
			view->FillRect(BRect(piece.center.x - half,
				piece.center.y - half, piece.center.x + half - 1,
				piece.center.y + half - 1));
			continue;
		}
		float radians = piece.angle * M_PI / 180;
		float c = cosf(radians) * half;
		float s = sinf(radians) * half;
		BPoint corners[4] = {
			BPoint(piece.center.x - c + s, piece.center.y - s - c),
			BPoint(piece.center.x + c + s, piece.center.y + s - c),
			BPoint(piece.center.x + c - s, piece.center.y + s + c),
			BPoint(piece.center.x - c - s, piece.center.y - s + c)
		};
		view->FillPolygon(corners, 4);
	}
	view->PopState();
	delete[] pieces;
}


}	// namespace BGameKit
