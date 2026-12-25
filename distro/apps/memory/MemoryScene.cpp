/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the board as glass quads. The look is that of docs/design/
 * PAIRS.md and of the approved sketch docs/design/pairs-mockup/demo.html
 * (owner, 16 Dec 2026); the pieces are Doubles' own (GlassTiles).
 */


#include "MemoryScene.h"

#include <Bitmap.h>
#include <R5Icons.h>
#include <String.h>

#include <algorithm>
#include <math.h>
#include <string.h>

#include "Atlas.h"
#include "MemoryIcons.h"


using namespace GlassTiles;
using MemoryPlay::Frame;


namespace {

// Timings, in microseconds, as Doubles' where Doubles has the same effect
// (docs/design/PAIRS.md, "Back" and "Effects").
const bigtime_t kFlipTime = 160000;
	// a card narrows to nothing and opens again with the other side
const bigtime_t kSwellTime = 200000;
	// a pair swells like a Doubles merge
const bigtime_t kStreakTime = 320000;
	// Doubles' streak of light
const bigtime_t kDimTime = 200000;
	// a found pair becomes a little lighter after the swell
const bigtime_t kShakeTime = 320000;
	// a miss shakes (the sketch's .32 s)
const bigtime_t kBoardFade = 180000;
const bigtime_t kPartyTime = 2650000;
	// as Doubles' party

const float kFoundAlpha = 0.6f;
	// a found card, as in the sketch
const int32 kCardTile = 2;
	// Doubles' light tile, front and back (docs/design/PAIRS.md, choice 2)


BRect
to_rect(const Frame& frame)
{
	return BRect(frame.left, frame.top, frame.right, frame.bottom);
}


}	// namespace


MemoryScene::MemoryScene()
	:
	fIcons(NULL),
	fWidth(0),
	fHeight(0),
	fDark(false),
	fPartying(false),
	fPartyStart(0),
	fFadeOut(false),
	fFadeStart(0)
{
	memset(&fSnapshot, 0, sizeof(fSnapshot));
	fSnapshot.side = MemoryPlay::kBeginnerSide;
	fSnapshot.ring = -1;
	memset(fFlipStart, 0, sizeof(fFlipStart));
	fLayout.Set(0, 0, fSnapshot.side);
	fLayout.SetAtlas(Atlas::kSize, Atlas::kPadding);
}


void
MemoryScene::SetIcons(const MemoryIcons* icons)
{
	fIcons = icons;
}


void
MemoryScene::SetSize(float width, float height)
{
	fWidth = width;
	fHeight = height;
	fLayout.Set(width, height, fSnapshot.side);
}


void
MemoryScene::SetDark(bool dark)
{
	fDark = dark;
}


void
MemoryScene::SetSnapshot(const MemorySnapshot& snapshot, bool animate,
	bigtime_t now)
{
	uint32 side = std::min(std::max(snapshot.side,
		(uint32)MemoryPlay::kMinSide), (uint32)MemoryPlay::kMaxSide);
	if (!animate || side != fSnapshot.side) {
		memset(fFlipStart, 0, sizeof(fFlipStart));
		fMatches.clear();
		fMisses.clear();
		fPartying = false;
		fParty.MakeEmpty();
	} else {
		for (uint32 i = 0; i < side * side; i++) {
			if (((snapshot.flags[i] ^ fSnapshot.flags[i]) & kCardOpen) != 0)
				fFlipStart[i] = now;
		}
	}
	bool resized = side != fSnapshot.side;
	fSnapshot = snapshot;
	fSnapshot.side = side;
	if (resized)
		fLayout.Set(fWidth, fHeight, side);
}


void
MemoryScene::Match(int32 first, int32 second, bigtime_t now)
{
	// After the second card has turned over (the sketch waits as long).
	Effect effect = { { first, second }, now + kFlipTime };
	fMatches.push_back(effect);
}


void
MemoryScene::Miss(int32 first, int32 second, bigtime_t now)
{
	Effect effect = { { first, second }, now + kFlipTime };
	fMisses.push_back(effect);
}


void
MemoryScene::StartParty(int32 card, bigtime_t now)
{
	uint32 count = fSnapshot.side * fSnapshot.side;
	if (card < 0 || (uint32)card >= count)
		card = 0;
	Frame frame = fLayout.Card(card);
	BPoint hero((frame.left + frame.right) / 2,
		(frame.top + frame.bottom) / 2);
	// After the last card has turned over.
	fPartyStart = now + kFlipTime;
	start_party(fParty, hero, to_rect(fLayout.Board()),
		BRect(0, 0, fWidth, fHeight), fPartyStart);
	fPartying = true;
}


void
MemoryScene::FadeBoard(bool out, bigtime_t now)
{
	fFadeOut = out;
	fFadeStart = now;
}


SceneState
MemoryScene::Build(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	fLayout.SetAtlas(Atlas::kSize, Atlas::kPadding, atlas.Scale());
	SceneState state = kSceneStill;
	if (!_BuildAll(now, atlas, quads, state, false)) {
		// The atlas was full: start it again with what this frame needs
		// (after a resize, the icons of the old size). IconSide() keeps a
		// whole board's icons small enough to fit, so the last try draws
		// every card; should one still not fit, it stays without its
		// icon and the rest of the board is drawn.
		atlas.Reset();
		state = kSceneStill;
		_BuildAll(now, atlas, quads, state, true);
	}
	return state;
}


float
MemoryScene::_EffectProgress(const std::vector<Effect>& effects, uint32 card,
	bigtime_t now, bigtime_t length) const
{
	// -1 when the card has no such effect, else 0 to 1 (0 while it waits
	// for its start).
	for (size_t i = 0; i < effects.size(); i++) {
		const Effect& effect = effects[i];
		if (effect.cards[0] != (int32)card && effect.cards[1] != (int32)card)
			continue;
		if (now < effect.start)
			return 0;
		return progress(now, effect.start, length);
	}
	return -1;
}


bool
MemoryScene::_BuildAll(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads,
	SceneState& state, bool lastTry)
{
	quads.clear();
	if (fWidth < 1 || fHeight < 1)
		return true;

	// The fade for the best times: the list stands straight on the
	// window's glass, without the board glass (docs/design/PAIRS.md,
	// choice 3).
	float alpha = 1;
	if (fFadeStart != 0) {
		float t = progress(now, fFadeStart, kBoardFade);
		alpha = fFadeOut ? 1 - t : t;
		if (t < 1)
			state = kSceneMoving;
	}

	if (alpha > 0) {
		add_board(quads, to_rect(fLayout.Board()), fDark, alpha,
			fLayout.BoardRadius());
		uint32 count = fSnapshot.side * fSnapshot.side;
		for (uint32 card = 0; card < count; card++) {
			if (!_AddCard(card, now, alpha, atlas, quads, state, lastTry))
				return false;
		}

		// A streak of light over each card of a new pair.
		float radius = fLayout.CardRadius();
		for (size_t i = 0; i < fMatches.size(); i++) {
			const Effect& match = fMatches[i];
			if (now < match.start) {
				state = kSceneMoving;
				continue;
			}
			float t = progress(now, match.start, kStreakTime);
			if (t >= 1)
				continue;
			state = kSceneMoving;
			for (int32 j = 0; j < 2; j++) {
				add_streak(quads, to_rect(fLayout.Card(match.cards[j])), true,
					-0.6f + 2.2f * ease_out(t), alpha, radius);
			}
		}

		// The yellow ring of the keyboard or a controller.
		if (fSnapshot.ring >= 0 && (uint32)fSnapshot.ring < count) {
			BRect frame = to_rect(fLayout.Card(fSnapshot.ring));
			frame.InsetBy(-1, -1);
			quads.push_back(make_quad(kQuadRing, frame, kTabYellow, alpha,
				radius + 1, 2));
		}
	}

	// Doubles' party over the whole window.
	if (fPartying) {
		if (fParty.IsRunning(now) || now < fPartyStart + kPartyTime) {
			state = kSceneMoving;
			add_party(quads, fParty, now);
		} else
			fPartying = false;
	}

	// Drop what is over.
	std::vector<Effect> kept;
	for (size_t i = 0; i < fMatches.size(); i++) {
		if (now < fMatches[i].start + std::max(kStreakTime,
				kSwellTime + kDimTime))
			kept.push_back(fMatches[i]);
	}
	fMatches.swap(kept);
	kept.clear();
	for (size_t i = 0; i < fMisses.size(); i++) {
		if (now < fMisses[i].start + kShakeTime)
			kept.push_back(fMisses[i]);
	}
	fMisses.swap(kept);
	return true;
}


bool
MemoryScene::_AddCard(uint32 card, bigtime_t now, float boardAlpha,
	Atlas& atlas, std::vector<Quad>& quads, SceneState& state, bool lastTry)
{
	Frame frame = fLayout.Card(card);
	float side = fLayout.CardSide();
	float radius = fLayout.CardRadius();
	float cx = (frame.left + frame.right) / 2;
	float cy = (frame.top + frame.bottom) / 2;
	bool open = (fSnapshot.flags[card] & kCardOpen) != 0;
	bool found = (fSnapshot.flags[card] & kCardFound) != 0;

	// The flip: the card narrows to nothing with the side it had and
	// opens again with the other one.
	bool showFace = open;
	float narrow = 1;
	if (fFlipStart[card] != 0) {
		float t = progress(now, fFlipStart[card], kFlipTime);
		if (t < 1) {
			state = kSceneMoving;
			narrow = fabsf(cosf(M_PI * t));
			if (t < 0.5f)
				showFace = !open;
		} else
			fFlipStart[card] = 0;
	}

	// A pair swells, then becomes a little lighter.
	float scale = 1;
	float alpha = boardAlpha;
	if (found) {
		float t = _EffectProgress(fMatches, card, now, kSwellTime);
		float dim = kFoundAlpha;
		if (t >= 0) {
			state = kSceneMoving;
			if (t < 1)
				scale = 1 + kStretch * sinf(M_PI * t);
			float d = _EffectProgress(fMatches, card, now,
				kSwellTime + kDimTime);
			float share = (float)kSwellTime / (kSwellTime + kDimTime);
			d = d <= share ? 0 : (d - share) / (1 - share);
			dim = 1 - (1 - kFoundAlpha) * ease_out(d);
		}
		alpha *= dim;
	}

	// A miss shakes.
	float dx = 0;
	float shake = _EffectProgress(fMisses, card, now, kShakeTime);
	if (shake >= 0 && shake < 1) {
		static const float kShake[] = { 0, 0, 0.2f, -4, 0.4f, 4,
			0.6f, -3, 0.8f, 2, 1, 0 };
		dx = keyframes(kShake, 6, shake);
		state = kSceneMoving;
	}

	TileLook look = tile_look(kCardTile, fDark);
	float width = std::max(1.0f, side * scale * narrow);
	BRect tile = centered(cx + dx, cy, width, side * scale);
	add_tile(quads, tile, look, alpha, std::min(radius, width / 2));

	if (!showFace)
		return true;
	BRect source;
	status_t status = _IconSource(fSnapshot.faces[card], atlas, source);
	if (status == B_NO_MEMORY && !lastTry)
		return false;
	if (status != B_OK)
		return true;
	Quad icon = image_quad(atlas, source, cx + dx, cy, scale, alpha);
	if (scale == 1 && narrow == 1 && dx == 0) {
		// On whole pixels, so the icon is drawn 1:1 and sharp.
		icon.rect[0] = roundf(icon.rect[0]);
		icon.rect[1] = roundf(icon.rect[1]);
	} else {
		float iconWidth = icon.rect[2] * narrow;
		icon.rect[0] = cx + dx - iconWidth / 2;
		icon.rect[2] = iconWidth;
	}
	quads.push_back(icon);
	return true;
}


status_t
MemoryScene::_IconSource(uint32 face, Atlas& atlas, BRect& source)
{
	if (fIcons == NULL)
		return B_NO_INIT;
	// In the pixels of the screen.
	int32 side = (int32)floorf(fLayout.IconSide() * atlas.Scale());
	BString key;
	key.SetToFormat("I|%u|%d", (unsigned)face, (int)side);
	source = atlas.Find(key.String());
	if (source.IsValid())
		return B_OK;

	size_t size;
	const uint8* data = fIcons->IconData(face, &size);
	if (data == NULL)
		return B_BAD_INDEX;
	// At the size it is shown (docs/design/PAIRS.md, choice 1).
	BBitmap* bitmap = r5_vector_icon_bitmap(data, size, side);
	if (bitmap == NULL)
		return B_ERROR;
	source = atlas.AddPicture(key.String(), bitmap);
	delete bitmap;
	return source.IsValid() ? B_OK : B_NO_MEMORY;
}
