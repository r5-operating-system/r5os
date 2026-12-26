/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Lights Off.
 */


#include "LightsScene.h"

#include <Font.h>
#include <InterfaceDefs.h>

#include <math.h>

#include <algorithm>

#include <Atlas.h>


using namespace GlassTiles;


namespace {


const bigtime_t kSwitchTime = 140000;
	// a light goes on or off
const bigtime_t kPressTime = 160000;
const bigtime_t kOpeningStep = 22000;
	// between two lights of a new puzzle
const bigtime_t kFadeTime = 180000;
	// as the other games

const rgb_color kLit = make_color(255, 212, 64);
const rgb_color kLitCentre = make_color(255, 250, 222);
const rgb_color kHalo = make_color(255, 200, 56);
const rgb_color kUnlit = make_color(52, 84, 138);
const rgb_color kUnlitDark = make_color(44, 68, 110);


}	// namespace


LightsScene::LightsScene()
	:
	fWidth(0),
	fHeight(0),
	fDark(false),
	fBoardCorner(0),
	fLightCorner(0),
	fLightSide(0),
	fGap(0),
	fSide(5),
	fLights(0),
	fPressed(-1),
	fPressedAt(0),
	fCursor(-1),
	fPartying(false),
	fFadeOut(false),
	fFadeStart(0)
{
	std::fill(fChanged, fChanged + sizeof(fChanged) / sizeof(fChanged[0]),
		(bigtime_t)0);
}


void
LightsScene::SetSize(float width, float height)
{
	fWidth = width;
	fHeight = height;
	_Layout();
}


void
LightsScene::SetLook(bool dark, float boardCorner, float lightCorner)
{
	fDark = dark;
	fBoardCorner = boardCorner;
	fLightCorner = lightCorner;
	fCard.SetLook(dark, boardCorner, lightCorner);
}


void
LightsScene::_Layout()
{
	const float side = floorf(std::min(fWidth, fHeight));
	fBoard.Set(0, 0, side, side);
	fBoard.OffsetTo(floorf((fWidth - side) / 2),
		floorf((fHeight - side) / 2));
	const float padding = std::max(4.0f, roundf(side * 0.03f));
	fGap = std::max(3.0f, roundf(side * 0.08f / fSide));
	// Whole units; what is left goes around the lights.
	fLightSide = std::max(1.0f, floorf((side - 2 * padding
		- fGap * (fSide - 1)) / fSide));
}


BRect
LightsScene::_LightFrame(int32 index) const
{
	const float used = fLightSide * fSide + fGap * (fSide - 1);
	const float left = fBoard.left + floorf((fBoard.Width() - used) / 2)
		+ (index % fSide) * (fLightSide + fGap);
	const float top = fBoard.top + floorf((fBoard.Height() - used) / 2)
		+ (index / fSide) * (fLightSide + fGap);
	return BRect(left, top, left + fLightSide, top + fLightSide);
}


int32
LightsScene::LightAt(float x, float y) const
{
	// The gap belongs to the nearest light, so a finger does not miss.
	const float used = fLightSide * fSide + fGap * (fSide - 1);
	const float left = fBoard.left + floorf((fBoard.Width() - used) / 2);
	const float top = fBoard.top + floorf((fBoard.Height() - used) / 2);
	const float step = fLightSide + fGap;
	const int32 column = (int32)floorf((x - left + fGap / 2) / step);
	const int32 row = (int32)floorf((y - top + fGap / 2) / step);
	if (column < 0 || row < 0 || column >= fSide || row >= fSide)
		return -1;
	return row * fSide + column;
}


void
LightsScene::SetLights(int32 side, uint64 lights, bool opening,
	bigtime_t now)
{
	if (side != fSide) {
		fSide = side;
		opening = true;
		_Layout();
	}
	bigtime_t start = now;
	for (int32 i = 0; i < fSide * fSide; i++) {
		if (opening) {
			const bool on = (lights >> i & 1) != 0;
			fChanged[i] = on ? start : 0;
			if (on)
				start += kOpeningStep;
		} else if (((lights ^ fLights) >> i & 1) != 0)
			fChanged[i] = now;
	}
	fLights = lights;
	if (opening) {
		fPressed = -1;
		fPartying = false;
		fParty.MakeEmpty();
	}
}


void
LightsScene::SetPressed(int32 index, bigtime_t now)
{
	fPressed = index;
	fPressedAt = now;
}


void
LightsScene::SetCursor(int32 index)
{
	fCursor = index;
}


void
LightsScene::StartParty(int32 index, bigtime_t now)
{
	const BRect frame = _LightFrame(std::max((int32)0,
		std::min(index, fSide * fSide - 1)));
	start_party(fParty, BPoint((frame.left + frame.right) / 2,
		(frame.top + frame.bottom) / 2), fBoard,
		BRect(0, 0, fWidth, fHeight), now);
	fPartying = true;
}


void
LightsScene::Fade(bool out, bigtime_t now)
{
	fFadeOut = out;
	fFadeStart = now;
}


float
LightsScene::_Glow(int32 index, bigtime_t now, SceneState& state) const
{
	const bool on = (fLights >> index & 1) != 0;
	const bigtime_t start = fChanged[index];
	if (start == 0 || now >= start + kSwitchTime)
		return on ? 1 : 0;
	state = kSceneMoving;
	const float t = now <= start ? 0
		: ease_out(progress(now, start, kSwitchTime));
	return on ? t : 1 - t;
}


SceneState
LightsScene::Build(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	SceneState state = kSceneStill;
	if (!_Build(now, atlas, quads, state)) {
		// The atlas was full of texts of other sizes: again, with only
		// what this frame needs.
		atlas.Reset();
		state = kSceneStill;
		_Build(now, atlas, quads, state);
	}
	return state;
}


bool
LightsScene::_Build(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads,
	SceneState& state)
{
	quads.clear();
	if (fWidth < 1 || fHeight < 1)
		return true;

	float alpha = 1;
	if (fFadeStart != 0) {
		const float t = progress(now, fFadeStart, kFadeTime);
		alpha = fFadeOut ? 1 - t : t;
		if (t < 1)
			state = kSceneMoving;
	}
	if (alpha > 0) {
		// Darker than the board of the other games: the lights are what
		// there is to see.
		quads.push_back(make_quad(kQuadFill, fBoard,
			fDark ? make_color(0, 0, 0) : make_color(12, 22, 48),
			(fDark ? 0.42f : 0.62f) * alpha, fBoardCorner));

		const float corner = std::min(fLightCorner, fLightSide / 4);
		const int32 count = fSide * fSide;
		BRect frames[LightGame::kMaxSide * LightGame::kMaxSide];
		float glow[LightGame::kMaxSide * LightGame::kMaxSide];
		TileLook unlit = { fDark ? kUnlitDark : kUnlit, 1, kWhite };
		for (int32 i = 0; i < count; i++) {
			frames[i] = _LightFrame(i);
			glow[i] = _Glow(i, now, state);
			if (i == fPressed) {
				const float t = progress(now, fPressedAt, kPressTime);
				if (t < 1) {
					state = kSceneMoving;
					const float inset = fLightSide * 0.05f
						* sinf(M_PI * t);
					frames[i].InsetBy(inset, inset);
				}
			}
			if (glow[i] < 1)
				add_tile(quads, frames[i], unlit, alpha, corner);
		}
		// The light falls on the dark ones beside it, so all halos come
		// before the lit ones themselves. A halo ends at the edge of the
		// board. kQuadGlow never quite ends: it went past the round corners
		// and was cut off square at the edge of the view. kQuadShadow ends
		// where its blur ends.
		const float used = fLightSide * fSide + fGap * (fSide - 1);
		const float reach = floorf((fBoard.Width() - used) / 2) / 2;
		for (int32 i = 0; i < count; i++) {
			if (glow[i] > 0) {
				BRect halo(frames[i]);
				halo.InsetBy(-reach, -reach);
				quads.push_back(make_quad(kQuadShadow, halo, kHalo,
					0.6f * glow[i] * alpha, corner + reach, reach));
			}
		}
		TileLook lit = { kLit, 1, kDarkSlate };
		for (int32 i = 0; i < count; i++) {
			if (glow[i] <= 0)
				continue;
			add_tile_glass(quads, frames[i], lit, glow[i] * alpha, corner);
			BRect centre(frames[i]);
			centre.InsetBy(fLightSide * 0.36f, fLightSide * 0.36f);
			quads.push_back(make_quad(kQuadGlow, centre, kLitCentre,
				0.7f * glow[i] * alpha, centre.Width() / 2,
				fLightSide * 0.13f));
		}

		if (fCursor >= 0 && fCursor < count && !fCard.IsSet()) {
			// White: the yellow ring of the other games would be lost on
			// a yellow light.
			BRect ring = _LightFrame(fCursor);
			ring.InsetBy(-1, -1);
			quads.push_back(make_quad(kQuadRing, ring, kWhite, alpha,
				corner > 0 ? corner + 1 : 0, 2));
		}
	}

	if (fPartying) {
		if (fParty.IsRunning(now)) {
			state = kSceneMoving;
			add_party(quads, fParty, now);
		} else
			fPartying = false;
	}

	return fCard.Add(fBoard, now, alpha, atlas, quads, state);
}
