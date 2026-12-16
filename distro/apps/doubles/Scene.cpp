/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: what the board shows at a given moment. The colours, sizes and
 * timings are those of docs/design/DOUBLES.md and of the approved sketch
 * docs/design/doubles-mockup/demo.html (owner, 15 Dec 2026).
 */


#include "Scene.h"

#include <Font.h>

#include <PixelFont.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>

#include "Atlas.h"


using BGameKit::BPixelFont;
using BGameKit::party_piece;


namespace {


// Timings, in microseconds.
const bigtime_t kMoveTime = 100000;
	// the slide, ease-out
const bigtime_t kSpringTime = 140000;
	// the stretch springs back after the slide
const bigtime_t kPopTime = 200000;
	// a merged tile swells to 106 % and back
const bigtime_t kGrowTime = 160000;
	// a new tile fades and grows in
const bigtime_t kFloatTime = 800000;
	// "+128" rises and fades
const bigtime_t kStreakTime = 320000;
const bigtime_t kNudgeTime = 180000;
const bigtime_t kPulsePeriod = 2000000;
	// the slow light of 2048 and above
const bigtime_t kCardFade = 200000;
const bigtime_t kBoardFade = 180000;
const bigtime_t kPartyTime = 2650000;

const float kStretch = 0.06f;
	// at most 6 % longer while sliding
const float kNudgeDistance = 4;
const float kFloatRise = 46;

const float kTileAlphaShadow = 0.18f;

// The R5 wave colours.
const rgb_color kGold = { 0xff, 0xb8, 0x00, 255 };
const rgb_color kTabYellow = { 0xff, 0xd6, 0x33, 255 };
const rgb_color kR5Blue = { 0x00, 0x84, 0xff, 255 };
const rgb_color kSlate = { 0x33, 0x41, 0x55, 255 };
const rgb_color kDarkSlate = { 0x0f, 0x17, 0x2a, 255 };
const rgb_color kWhite = { 0xff, 0xff, 0xff, 255 };


struct TileLook {
	rgb_color	fill;
	float		alpha;
	rgb_color	text;
};


// docs/design/DOUBLES.md, choice 3: light tints of #0084FF, then sky blue,
// R5 blue, seafoam and the tab gold; slate text on light tiles and on gold;
// 2048 and above slate with gold numbers. In the dark theme the 2 and the 4
// are translucent slate.
TileLook
tile_look(int32 value, bool dark)
{
	TileLook look;
	look.text = kWhite;
	switch (value) {
		case 2:
			if (dark) {
				look.fill = make_color(203, 213, 225);
				look.alpha = 0.22f;
				look.text = make_color(0xe2, 0xe8, 0xf0);
			} else {
				look.fill = make_color(220, 235, 255);
				look.alpha = 0.85f;
				look.text = kSlate;
			}
			break;
		case 4:
			if (dark) {
				look.fill = make_color(148, 163, 184);
				look.alpha = 0.32f;
				look.text = make_color(0xf1, 0xf5, 0xf9);
			} else {
				look.fill = make_color(184, 216, 255);
				look.alpha = 0.88f;
				look.text = kSlate;
			}
			break;
		case 8:
			look.fill = make_color(120, 182, 255);
			look.alpha = 0.9f;
			break;
		case 16:
			look.fill = make_color(56, 152, 255);
			look.alpha = 0.92f;
			break;
		case 32:
			look.fill = make_color(0, 132, 255);
			look.alpha = 0.94f;
			break;
		case 64:
			look.fill = make_color(48, 150, 200);
			look.alpha = 0.94f;
			break;
		case 128:
			look.fill = make_color(101, 184, 145);
			look.alpha = 0.95f;
			break;
		case 256:
			look.fill = make_color(170, 184, 80);
			look.alpha = 0.95f;
			break;
		case 512:
			look.fill = kGold;
			look.alpha = 0.96f;
			look.text = kDarkSlate;
			break;
		case 1024:
			look.fill = make_color(240, 150, 0);
			look.alpha = 0.97f;
			look.text = kDarkSlate;
			break;
		default:
			look.fill = kDarkSlate;
			look.alpha = 1;
			look.text = kGold;
			break;
	}
	return look;
}


float
ease_out(float t)
{
	t = std::min(1.0f, std::max(0.0f, t));
	return 1 - (1 - t) * (1 - t) * (1 - t);
}


float
progress(bigtime_t now, bigtime_t start, bigtime_t length)
{
	if (length <= 0)
		return 1;
	return std::min(1.0f, std::max(0.0f, (float)(now - start) / length));
}


// Keyframes: pairs of (time 0 to 1, value), linear in between.
float
keyframes(const float* frames, int32 count, float t)
{
	if (t <= frames[0])
		return frames[1];
	for (int32 i = 1; i < count; i++) {
		if (t <= frames[i * 2]) {
			float t0 = frames[(i - 1) * 2];
			float t1 = frames[i * 2];
			float share = t1 > t0 ? (t - t0) / (t1 - t0) : 1;
			// smooth between two keys
			share = share * share * (3 - 2 * share);
			return frames[(i - 1) * 2 + 1]
				+ (frames[i * 2 + 1] - frames[(i - 1) * 2 + 1]) * share;
		}
	}
	return frames[(count - 1) * 2 + 1];
}


void
set_color(Quad& quad, rgb_color color, float alpha)
{
	quad.color[0] = color.red / 255.0f;
	quad.color[1] = color.green / 255.0f;
	quad.color[2] = color.blue / 255.0f;
	quad.color[3] = std::min(1.0f, std::max(0.0f, alpha));
}


Quad
make_quad(QuadKind kind, BRect frame, rgb_color color, float alpha,
	float radius = 0, float param = 0)
{
	Quad quad = {};
	quad.rect[0] = frame.left;
	quad.rect[1] = frame.top;
	quad.rect[2] = frame.Width();
	quad.rect[3] = frame.Height();
	set_color(quad, color, alpha);
	quad.shape[0] = radius;
	quad.shape[1] = kind;
	quad.shape[2] = 0;
	quad.shape[3] = param;
	return quad;
}


// A frame of `width` by `height` around a centre.
BRect
centered(float cx, float cy, float width, float height)
{
	return BRect(cx - width / 2, cy - height / 2, cx + width / 2,
		cy + height / 2);
}


void
offset_quads(std::vector<Quad>& quads, size_t first, float dx, float dy)
{
	for (size_t i = first; i < quads.size(); i++) {
		quads[i].rect[0] += dx;
		quads[i].rect[1] += dy;
	}
}


// An atlas picture as a quad, centred, scaled by `scale`.
Quad
image_quad(BRect source, float cx, float cy, float scale, float alpha)
{
	float width = (source.Width() + 1) * scale;
	float height = (source.Height() + 1) * scale;
	Quad quad = make_quad(kQuadImage, centered(cx, cy, width, height), kWhite,
		alpha);
	quad.uv[0] = source.left / Atlas::kSize;
	quad.uv[1] = source.top / Atlas::kSize;
	quad.uv[2] = (source.right + 1) / Atlas::kSize;
	quad.uv[3] = (source.bottom + 1) / Atlas::kSize;
	return quad;
}


BFont
number_font(float size)
{
	// The tile numbers are Manrope ExtraBold, R5's system font; the bold
	// system font when that face is not there.
	BFont font(be_bold_font);
	if (font.SetFamilyAndStyle("Manrope", "ExtraBold") != B_OK)
		font = *be_bold_font;
	font.SetSize(roundf(size));
	return font;
}


}	// namespace


BoardScene::BoardScene()
	:
	fWidth(0),
	fHeight(0),
	fDark(false),
	fPanel(make_color(246, 249, 253)),
	fSize(4),
	fNudgeDirection(kDirectionLeft),
	fNudgeStart(0),
	fParty(false),
	fPartyStart(0),
	fPartyX(0),
	fPartyY(0),
	fPartyValue(0),
	fCard(kCardNone),
	fCardStart(0),
	fCardSelection(0),
	fFadeOut(false),
	fFadeStart(0)
{
}


BoardScene::~BoardScene()
{
}


void
BoardScene::SetSize(float width, float height)
{
	fWidth = width;
	fHeight = height;
}


void
BoardScene::SetDark(bool dark, rgb_color panel)
{
	fDark = dark;
	fPanel = panel;
}


rgb_color
BoardScene::ClearColor() const
{
	return fPanel;
}


float
BoardScene::_Gap() const
{
	return std::max(4.0f, roundf(std::min(fWidth, fHeight) * 0.018f));
}


float
BoardScene::_TileSide() const
{
	float side = std::min(fWidth, fHeight);
	return std::max(1.0f, (side - (fSize + 1) * _Gap()) / fSize);
}


float
BoardScene::_CellLeft(float x) const
{
	float side = std::min(fWidth, fHeight);
	return roundf((fWidth - side) / 2) + _Gap() + x * (_TileSide() + _Gap());
}


float
BoardScene::_CellTop(float y) const
{
	float side = std::min(fWidth, fHeight);
	return roundf((fHeight - side) / 2) + _Gap() + y * (_TileSide() + _Gap());
}


float
BoardScene::_Radius() const
{
	// Small corners: 6 pixels at 4 x 4 on the board of the sketch (440
	// wide), a little less at 5 x 5.
	float side = std::min(fWidth, fHeight);
	float radius = (fSize == 4 ? 6.0f : 5.0f) * side / 440;
	return std::min(10.0f, std::max(3.0f, roundf(radius)));
}


BoardScene::TileVisual*
BoardScene::_Find(uint32 id)
{
	for (size_t i = 0; i < fTiles.size(); i++) {
		if (fTiles[i].id == id)
			return fTiles.data() + i;
	}
	return NULL;
}


void
BoardScene::ShowBoard(const Board& board)
{
	fSize = board.Size();
	fTiles.clear();
	fFloaters.clear();
	fRings.clear();
	fStreaks.clear();
	fParty = false;
	fPartyEffect.MakeEmpty();
	fNudgeStart = 0;
	for (int32 y = 0; y < fSize; y++) {
		for (int32 x = 0; x < fSize; x++) {
			if (board.ValueAt(x, y) == 0)
				continue;
			TileVisual tile = {};
			tile.id = board.IdAt(x, y);
			tile.value = board.ValueAt(x, y);
			tile.fromX = tile.toX = x;
			tile.fromY = tile.toY = y;
			fTiles.push_back(tile);
		}
	}
}


void
BoardScene::AnimateMove(const Board& board, Direction direction,
	const Board::MoveResult& result, const TileSpawn* spawn, bigtime_t now)
{
	fSize = board.Size();
	// What still moved from an earlier move lands at once.
	for (size_t i = 0; i < fTiles.size(); i++) {
		fTiles[i].fromX = fTiles[i].toX;
		fTiles[i].fromY = fTiles[i].toY;
	}
	std::vector<TileVisual> kept;
	for (size_t i = 0; i < fTiles.size(); i++) {
		if (fTiles[i].hideAt == 0 || fTiles[i].hideAt > now)
			kept.push_back(fTiles[i]);
	}
	fTiles.swap(kept);

	bigtime_t landed = now + kMoveTime;
	for (int32 i = 0; i < result.moveCount; i++) {
		const TileMove& move = result.moves[i];
		TileVisual* tile = _Find(move.id);
		if (tile == NULL) {
			TileVisual added = {};
			added.id = move.id;
			added.value = move.value;
			fTiles.push_back(added);
			tile = &fTiles.back();
		}
		tile->fromX = move.fromX;
		tile->fromY = move.fromY;
		tile->toX = move.toX;
		tile->toY = move.toY;
		tile->direction = direction;
		tile->moveStart = move.fromX != move.toX || move.fromY != move.toY
			? now : 0;
		tile->grow = 0;
		tile->pop = 0;
		if (move.mergedInto != 0)
			tile->hideAt = landed;
	}

	for (int32 i = 0; i < result.mergeCount; i++) {
		const TileMerge& merge = result.merges[i];
		TileVisual tile = {};
		tile.id = merge.id;
		tile.value = merge.value;
		tile.fromX = tile.toX = merge.x;
		tile.fromY = tile.toY = merge.y;
		tile.showAt = landed;
		tile.pop = landed;
		fTiles.push_back(tile);

		Floater floater;
		floater.text.SetToFormat("+%d", (int)merge.value);
		floater.x = merge.x;
		floater.y = merge.y;
		floater.start = landed;
		fFloaters.push_back(floater);

		Ring ring;
		ring.x = merge.x;
		ring.y = merge.y;
		ring.start = landed;
		fRings.push_back(ring);
	}

	if (spawn != NULL) {
		TileVisual tile = {};
		tile.id = spawn->id;
		tile.value = spawn->value;
		tile.fromX = tile.toX = spawn->x;
		tile.fromY = tile.toY = spawn->y;
		tile.showAt = landed;
		tile.grow = landed;
		fTiles.push_back(tile);
	}

	for (int32 line = 0; line < fSize; line++) {
		if ((result.movedLines & (1u << line)) == 0)
			continue;
		Streak streak;
		streak.line = line;
		streak.direction = direction;
		streak.start = now;
		fStreaks.push_back(streak);
	}
}


void
BoardScene::Nudge(Direction direction, bigtime_t now)
{
	fNudgeDirection = direction;
	fNudgeStart = now;
}


void
BoardScene::StartParty(int32 x, int32 y, int32 value, bigtime_t now)
{
	fParty = true;
	fPartyStart = now;
	fPartyX = x;
	fPartyY = y;
	fPartyValue = value;

	// Three bursts in the R5 wave colours, one from the tile and two beside
	// it, and confetti over the board (demo.html, steps 3 and 4).
	float side = _TileSide();
	BPoint hero(_CellLeft(x) + side / 2, _CellTop(y) + side / 2);
	float boardSide = std::min(fWidth, fHeight);
	BRect board(_CellLeft(0) - _Gap(), _CellTop(0) - _Gap(),
		_CellLeft(0) - _Gap() + boardSide, _CellTop(0) - _Gap() + boardSide);
	fPartyEffect.MakeEmpty();
	fPartyEffect.SetSeed((uint32)now | 1);
	float speed = boardSide * 0.5f;
	fPartyEffect.AddBurst(hero, 90, 120000, speed);
	fPartyEffect.AddBurst(BPoint(board.left + board.Width() * 0.25f,
		board.top + board.Height() * 0.3f), 60, 650000, speed * 0.8f);
	fPartyEffect.AddBurst(BPoint(board.left + board.Width() * 0.75f,
		board.top + board.Height() * 0.35f), 60, 950000, speed * 0.8f);
	fPartyEffect.AddConfetti(BRect(0, 0, fWidth, fHeight), 70, 500000,
		1200000);
	fPartyEffect.Start(now);
}


bool
BoardScene::IsPartying(bigtime_t now) const
{
	return fParty && (now - fPartyStart < kPartyTime
		|| fPartyEffect.IsRunning(now));
}


void
BoardScene::SetCardTexts(const char* won, const char* lost,
	const char* fromR5, const char* keepGoing, const char* newGame)
{
	fWonText = won;
	fLostText = lost;
	fFromR5Text = fromR5;
	fKeepGoingText = keepGoing;
	fNewGameText = newGame;
}


void
BoardScene::ShowCard(CardKind kind, bigtime_t now)
{
	fCard = kind;
	fCardStart = now;
	// "Keep going" first on the win card; "New game" on the other.
	fCardSelection = 0;
	fCardButtons[0] = BRect();
	fCardButtons[1] = BRect();
}


int32
BoardScene::CountCardButtons() const
{
	switch (fCard) {
		case kCardWon:
			return 2;
		case kCardLost:
			return 1;
		default:
			return 0;
	}
}


void
BoardScene::SetCardSelection(int32 selection)
{
	int32 count = CountCardButtons();
	if (count == 0)
		return;
	fCardSelection = (selection % count + count) % count;
}


int32
BoardScene::CardButtonAt(BPoint where) const
{
	for (int32 i = 0; i < CountCardButtons(); i++) {
		if (fCardButtons[i].IsValid() && fCardButtons[i].Contains(where))
			return i;
	}
	return -1;
}


void
BoardScene::FadeBoard(bool out, bigtime_t now)
{
	fFadeOut = out;
	fFadeStart = now;
}


bool
BoardScene::IsFadedOut(bigtime_t now) const
{
	return fFadeOut && now - fFadeStart >= kBoardFade;
}


void
BoardScene::_PartyOffset(bigtime_t now, float& dx, float& dy) const
{
	dx = 0;
	dy = 0;
	if (!fParty)
		return;
	// The short shake of the board (demo.html, step 1).
	float t = progress(now, fPartyStart, 320000);
	if (t >= 1)
		return;
	static const float kShakeX[] = { 0, 0, 0.25f, -5, 0.5f, 5, 0.75f, -3,
		1, 0 };
	static const float kShakeY[] = { 0, 0, 0.25f, 3, 0.5f, -3, 0.75f, -2,
		1, 0 };
	dx = keyframes(kShakeX, 5, t);
	dy = keyframes(kShakeY, 5, t);
}


SceneState
BoardScene::Build(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	SceneState state = kSceneStill;
	if (!_BuildAll(now, atlas, quads, state)) {
		// The atlas was full: start it again with what this frame needs.
		atlas.Reset();
		state = kSceneStill;
		_BuildAll(now, atlas, quads, state);
	}
	return state;
}


bool
BoardScene::_BuildAll(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads,
	SceneState& state)
{
	quads.clear();
	if (fWidth < 1 || fHeight < 1)
		return true;

	bool atlasFull = false;
	float boardSide = std::min(fWidth, fHeight);
	float side = _TileSide();
	float radius = _Radius();
	float gap = _Gap();

	// The fade for the high score list: the whole board, cells and tiles.
	float boardAlpha = 1;
	if (fFadeStart != 0) {
		float t = progress(now, fFadeStart, kBoardFade);
		boardAlpha = fFadeOut ? 1 - t : t;
		if (t < 1)
			state = kSceneMoving;
	}

	// Where the board is pushed: a nudge, or the shake of the party.
	float offsetX = 0;
	float offsetY = 0;
	if (fNudgeStart != 0) {
		float t = progress(now, fNudgeStart, kNudgeTime);
		if (t < 1) {
			static const float kBump[] = { 0, 0, 0.4f, 1, 1, 0 };
			float amount = keyframes(kBump, 3, t) * kNudgeDistance;
			switch (fNudgeDirection) {
				case kDirectionLeft:
					offsetX = -amount;
					break;
				case kDirectionRight:
					offsetX = amount;
					break;
				case kDirectionUp:
					offsetY = -amount;
					break;
				case kDirectionDown:
					offsetY = amount;
					break;
			}
			state = kSceneMoving;
		} else
			fNudgeStart = 0;
	}
	float shakeX;
	float shakeY;
	_PartyOffset(now, shakeX, shakeY);
	offsetX += shakeX;
	offsetY += shakeY;

	size_t first = quads.size();

	// The board and its empty squares.
	BRect boardFrame(_CellLeft(0) - gap, _CellTop(0) - gap,
		_CellLeft(0) - gap + boardSide - 1, _CellTop(0) - gap + boardSide - 1);
	rgb_color boardColor = fDark ? make_color(0, 0, 0)
		: make_color(40, 70, 120);
	quads.push_back(make_quad(kQuadFill, boardFrame, boardColor,
		(fDark ? 0.3f : 0.14f) * boardAlpha, radius + 2));
	for (int32 y = 0; y < fSize; y++) {
		for (int32 x = 0; x < fSize; x++) {
			BRect cell(_CellLeft(x), _CellTop(y), _CellLeft(x) + side,
				_CellTop(y) + side);
			quads.push_back(make_quad(kQuadFill, cell, kWhite,
				(fDark ? 0.05f : 0.3f) * boardAlpha, radius));
		}
	}

	// A streak of light over each row or column that moved.
	for (size_t i = 0; i < fStreaks.size(); i++) {
		const Streak& streak = fStreaks[i];
		float t = progress(now, streak.start, kStreakTime);
		if (t >= 1)
			continue;
		state = kSceneMoving;
		bool horizontal = streak.direction == kDirectionLeft
			|| streak.direction == kDirectionRight;
		BRect frame;
		if (horizontal) {
			frame.Set(_CellLeft(0), _CellTop(streak.line),
				_CellLeft(fSize - 1) + side, _CellTop(streak.line) + side);
		} else {
			frame.Set(_CellLeft(streak.line), _CellTop(0),
				_CellLeft(streak.line) + side, _CellTop(fSize - 1) + side);
		}
		// From beyond one end to beyond the other, the way the tiles go.
		float from = 1.6f;
		float to = -0.6f;
		if (streak.direction == kDirectionRight
			|| streak.direction == kDirectionDown) {
			from = -0.6f;
			to = 1.6f;
		}
		Quad quad = make_quad(kQuadStreak, frame, kWhite,
			0.55f * boardAlpha, radius);
		quad.uv[0] = from + (to - from) * ease_out(t);
		quad.uv[1] = horizontal ? 0 : 1;
		quad.uv[2] = 0.4f;
		quads.push_back(quad);
	}

	// The tiles: those that do not move first, so a sliding tile is on top.
	size_t tilesFirst = quads.size();
	for (int32 pass = 0; pass < 2; pass++) {
		for (size_t i = 0; i < fTiles.size(); i++) {
			const TileVisual& tile = fTiles[i];
			bool moving = tile.moveStart != 0
				&& now < tile.moveStart + kMoveTime + kSpringTime;
			if ((pass == 0) == moving)
				continue;
			_AddTile(tile, now, atlas, quads, state, atlasFull);
		}
	}
	if (boardAlpha < 1) {
		for (size_t i = tilesFirst; i < quads.size(); i++)
			quads[i].color[3] *= boardAlpha;
	}

	// The yellow ring of a merge, and its points floating up.
	for (size_t i = 0; i < fRings.size(); i++) {
		const Ring& ring = fRings[i];
		if (now < ring.start) {
			state = kSceneMoving;
			continue;
		}
		float t = progress(now, ring.start, kPopTime);
		if (t >= 1)
			continue;
		state = kSceneMoving;
		float scale = 1 + kStretch * sinf(M_PI * t);
		float cx = _CellLeft(ring.x) + side / 2;
		float cy = _CellTop(ring.y) + side / 2;
		quads.push_back(make_quad(kQuadRing,
			centered(cx, cy, side * scale + 2, side * scale + 2), kTabYellow,
			sinf(M_PI * t) * boardAlpha, radius + 1, 3));
	}
	float pixel = std::max(2.0f, roundf(side / 33));
	for (size_t i = 0; i < fFloaters.size(); i++) {
		const Floater& floater = fFloaters[i];
		if (now < floater.start) {
			state = kSceneMoving;
			continue;
		}
		float t = progress(now, floater.start, kFloatTime);
		if (t >= 1)
			continue;
		state = kSceneMoving;
		float cx = _CellLeft(floater.x) + side / 2;
		float cy = _CellTop(floater.y) + 4 + pixel * 3.5f
			- kFloatRise * ease_out(t);
		_AddPixels(floater.text.String(), BPoint(cx, cy), pixel, kTabYellow,
			(1 - t) * boardAlpha, true, quads);
	}

	// The 2048 party (demo.html): the gold light from the tile, the
	// fireworks and the confetti, "2048!" in large gold pixels.
	if (fParty) {
		bigtime_t elapsed = now - fPartyStart;
		if (elapsed < kPartyTime || fPartyEffect.IsRunning(now))
			state = kSceneMoving;
		float cx = _CellLeft(fPartyX) + side / 2;
		float cy = _CellTop(fPartyY) + side / 2;
		float t = progress(now, fPartyStart, 900000);
		if (t < 1) {
			static const float kFlash[] = { 0, 0, 0.2f, 1, 1, 0 };
			quads.push_back(make_quad(kQuadGlow,
				centered(cx, cy, side * 0.6f, side * 0.6f), kTabYellow,
				0.75f * keyframes(kFlash, 3, t), side * 0.3f,
				boardSide * 0.25f));
		}

		int32 count = fPartyEffect.GetPieces(now, NULL, 0);
		std::vector<party_piece> pieces(count);
		count = std::min(count,
			fPartyEffect.GetPieces(now, pieces.data(), count));
		for (int32 i = 0; i < count; i++) {
			const party_piece& piece = pieces[i];
			Quad quad = make_quad(kQuadFill, centered(piece.center.x,
				piece.center.y, piece.size, piece.size), piece.color,
				piece.color.alpha / 255.0f);
			quad.shape[2] = piece.angle * M_PI / 180;
			quads.push_back(quad);
		}

		t = progress(now, fPartyStart + 250000, 2400000);
		if (now >= fPartyStart + 250000 && t < 1) {
			static const float kGrow[] = { 0, 0.2f, 0.25f, 1.15f, 0.35f, 1,
				0.8f, 1, 1, 1.1f };
			static const float kAlpha[] = { 0, 0, 0.25f, 1, 0.8f, 1, 1, 0 };
			float scale = keyframes(kGrow, 5, t);
			float alpha = keyframes(kAlpha, 4, t);
			BString text;
			text.SetToFormat("%d!", (int)fPartyValue);
			float big = std::max(6.0f, floorf(boardSide / 52)) * scale;
			BPixelFont font(big);
			float width = font.StringWidth(text.String());
			float centerX = boardFrame.left + boardSide / 2;
			float centerY = boardFrame.top + boardSide / 2;
			quads.push_back(make_quad(kQuadGlow, centered(centerX, centerY,
				width, font.Height()), kGold, 0.55f * alpha, 4, 14));
			_AddPixels(text.String(), BPoint(centerX, centerY), big, kGold,
				alpha, false, quads);
		}
		if (elapsed >= kPartyTime && !fPartyEffect.IsRunning(now))
			fParty = false;
	}

	offset_quads(quads, first, offsetX, offsetY);

	_AddCard(now, atlas, quads, atlasFull);

	// Drop what is over.
	std::vector<Floater> floaters;
	for (size_t i = 0; i < fFloaters.size(); i++) {
		if (now < fFloaters[i].start + kFloatTime)
			floaters.push_back(fFloaters[i]);
	}
	fFloaters.swap(floaters);
	std::vector<Ring> rings;
	for (size_t i = 0; i < fRings.size(); i++) {
		if (now < fRings[i].start + kPopTime)
			rings.push_back(fRings[i]);
	}
	fRings.swap(rings);
	std::vector<Streak> streaks;
	for (size_t i = 0; i < fStreaks.size(); i++) {
		if (now < fStreaks[i].start + kStreakTime)
			streaks.push_back(fStreaks[i]);
	}
	fStreaks.swap(streaks);

	return !atlasFull;
}


void
BoardScene::_AddTile(const TileVisual& tile, bigtime_t now, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& state, bool& atlasFull)
{
	if (now < tile.showAt) {
		state = kSceneMoving;
		return;
	}
	if (tile.hideAt != 0 && now >= tile.hideAt)
		return;

	float side = _TileSide();
	float radius = _Radius();

	// Where it is: sliding with ease-out, stretched a little in the
	// direction of the move, and springing back when it stops.
	float x = tile.toX;
	float y = tile.toY;
	float stretch = 1;
	if (tile.moveStart != 0) {
		float t = progress(now, tile.moveStart, kMoveTime);
		if (t < 1) {
			float eased = ease_out(t);
			x = tile.fromX + (tile.toX - tile.fromX) * eased;
			y = tile.fromY + (tile.toY - tile.fromY) * eased;
			stretch = 1 + kStretch * sinf(M_PI * t);
			state = kSceneMoving;
		} else {
			float spring = progress(now, tile.moveStart + kMoveTime,
				kSpringTime);
			if (spring < 1) {
				stretch = 1 - kStretch / 2 * sinf(M_PI * spring);
				state = kSceneMoving;
			}
		}
	}
	bool horizontal = tile.direction == kDirectionLeft
		|| tile.direction == kDirectionRight;
	float scaleX = horizontal ? stretch : 2 - stretch;
	float scaleY = horizontal ? 2 - stretch : stretch;

	float alpha = 1;
	if (tile.grow != 0) {
		float t = progress(now, tile.grow, kGrowTime);
		if (t < 1) {
			float eased = ease_out(t);
			scaleX *= 0.2f + 0.8f * eased;
			scaleY *= 0.2f + 0.8f * eased;
			alpha = eased;
			state = kSceneMoving;
		}
	}
	if (tile.pop != 0) {
		float t = progress(now, tile.pop, kPopTime);
		if (t < 1) {
			float pop = 1 + kStretch * sinf(M_PI * t);
			scaleX *= pop;
			scaleY *= pop;
			state = kSceneMoving;
		}
	}

	float cx = _CellLeft(x) + side / 2;
	float cy = _CellTop(y) + side / 2;
	float turn = 0;
	float glow = 0;

	// The party: the 2048 tile jumps out with a gold glow; the others ride
	// two ripples that run out from it (demo.html, steps 1 and 2).
	if (fParty) {
		bigtime_t elapsed = now - fPartyStart;
		bool hero = (int32)tile.toX == fPartyX && (int32)tile.toY == fPartyY
			&& tile.value == fPartyValue;
		if (hero) {
			float t = progress(now, fPartyStart, 650000);
			if (t < 1) {
				static const float kJump[] = { 0, 1, 0.35f, 1.45f, 1, 1 };
				static const float kTurn[] = { 0, 0, 0.35f, -4, 1, 0 };
				float jump = keyframes(kJump, 3, t);
				scaleX *= jump;
				scaleY *= jump;
				turn = keyframes(kTurn, 3, t) * M_PI / 180;
				glow = (jump - 1) / 0.45f;
			}
		} else {
			float distance = hypotf(tile.toX - fPartyX, tile.toY - fPartyY);
			for (int32 ripple = 0; ripple < 2; ripple++) {
				bigtime_t start = (ripple == 0 ? 200000 : 580000)
					+ (bigtime_t)(distance * 90000);
				if (elapsed < start || elapsed >= start + 520000)
					continue;
				float t = (float)(elapsed - start) / 520000;
				static const float kLift[] = { 0, 0, 0.4f, 1, 1, 0 };
				float lift = keyframes(kLift, 3, t);
				cy -= side * 0.14f * lift;
				scaleX *= 1 + 0.14f * lift;
				scaleY *= 1 + 0.14f * lift;
				turn = ((int32)(tile.toX + tile.toY) % 2 != 0 ? 4 : -4)
					* lift * M_PI / 180;
			}
		}
	}

	TileLook look = tile_look(tile.value, fDark);
	float width = side * scaleX;
	float height = side * scaleY;
	BRect frame = centered(cx, cy, width, height);

	// A low, soft shadow under the glass.
	Quad shadow = make_quad(kQuadShadow, frame.OffsetByCopy(0, 1.5f),
		kDarkSlate, kTileAlphaShadow * alpha, radius, 2);
	shadow.shape[2] = turn;
	quads.push_back(shadow);

	// 2048 and above glow gold and pulse slowly with light.
	if (tile.value >= Board::kWinValue) {
		float pulse = 0.5f + 0.5f * sinf((float)(now % kPulsePeriod)
			/ kPulsePeriod * 2 * M_PI);
		Quad halo = make_quad(kQuadGlow, frame, kGold,
			(0.35f + 0.25f * pulse + 0.4f * glow) * alpha, radius,
			6 + 4 * pulse + 20 * glow);
		halo.shape[2] = turn;
		quads.push_back(halo);
		if (state == kSceneStill)
			state = kScenePulsing;
	} else if (glow > 0) {
		Quad halo = make_quad(kQuadGlow, frame, kGold, 0.8f * glow * alpha,
			radius, 20 * glow);
		halo.shape[2] = turn;
		quads.push_back(halo);
	}

	Quad glass = make_quad(kQuadGlass, frame, look.fill, look.alpha * alpha,
		radius, 1);
	glass.shape[2] = turn;
	quads.push_back(glass);
	if (tile.value >= Board::kWinValue) {
		Quad edge = make_quad(kQuadRing, frame, kGold, 0.8f * alpha, radius,
			1);
		edge.shape[2] = turn;
		quads.push_back(edge);
	}

	// The number, from the atlas, in its colour.
	float factor = tile.value < 100 ? 0.5f : tile.value < 1000 ? 0.42f
		: tile.value < 10000 ? 0.34f : 0.28f;
	BFont font = number_font(side * factor);
	char text[16];
	snprintf(text, sizeof(text), "%d", (int)tile.value);
	BRect source = atlas.Text(text, font, look.text);
	if (!source.IsValid()) {
		atlasFull = true;
		return;
	}
	float scale = std::min(scaleX, scaleY);
	Quad number = image_quad(source, cx, cy, scale, alpha);
	number.shape[2] = turn;
	quads.push_back(number);
}


void
BoardScene::_AddPixels(const char* text, BPoint center, float pixel,
	rgb_color color, float alpha, bool shadow, std::vector<Quad>& quads)
{
	BPixelFont font(pixel);
	BPoint topLeft(roundf(center.x - font.StringWidth(text) / 2),
		roundf(center.y - font.Height() / 2));
	int32 count = font.GetSquares(text, topLeft, NULL, 0);
	std::vector<BRect> squares(count);
	count = std::min(count, font.GetSquares(text, topLeft, squares.data(),
		count));
	if (shadow) {
		for (int32 i = 0; i < count; i++) {
			BRect square = squares[i].OffsetByCopy(1, 1);
			square.right += 1;
			square.bottom += 1;
			quads.push_back(make_quad(kQuadFill, square, make_color(0, 0, 0),
				0.4f * alpha));
		}
	}
	for (int32 i = 0; i < count; i++) {
		// GetSquares() gives the last pixel; a quad takes the full width.
		BRect square = squares[i];
		square.right += 1;
		square.bottom += 1;
		quads.push_back(make_quad(kQuadFill, square, color, alpha));
	}
}


void
BoardScene::_AddCard(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads,
	bool& atlasFull)
{
	if (fCard == kCardNone)
		return;

	float alpha = progress(now, fCardStart, kCardFade);
	float boardSide = std::min(fWidth, fHeight);
	float cx = fWidth / 2;
	float cy = fHeight / 2;

	// The board steps back a little behind the card.
	quads.push_back(make_quad(kQuadFill, BRect(0, 0, fWidth, fHeight),
		fPanel, 0.35f * alpha));

	// A glass card over the board.
	BRect card = centered(cx, cy, roundf(boardSide * 0.8f),
		roundf(boardSide * 0.52f));
	quads.push_back(make_quad(kQuadShadow, card.OffsetByCopy(0, 4),
		kDarkSlate, 0.25f * alpha, 10, 10));
	quads.push_back(make_quad(kQuadGlass, card,
		fDark ? make_color(30, 41, 59) : kWhite,
		(fDark ? 0.86f : 0.8f) * alpha, 10, 1));

	rgb_color ink = fDark ? make_color(0xe8, 0xed, 0xf5)
		: make_color(0x1c, 0x24, 0x30);

	BFont title(be_bold_font);
	title.SetSize(roundf(std::max(16.0f, boardSide / 14)));
	const char* titleText = fCard == kCardWon ? fWonText.String()
		: fLostText.String();
	BRect source = atlas.Text(titleText, title, ink);
	if (!source.IsValid()) {
		atlasFull = true;
		return;
	}
	float top = card.top + card.Height() * 0.24f;
	quads.push_back(image_quad(source, cx, top, 1, alpha));

	// The R5 pebble beside "Doubles, from R5", at the size it is shown;
	// it only fades in (docs/design/DOUBLES.md, "From R5").
	BFont small(be_plain_font);
	small.SetSize(roundf(std::max(11.0f, boardSide / 32)));
	BRect from = atlas.Text(fFromR5Text.String(), small, ink);
	float pebbleSide = roundf(small.Size() * 1.6f);
	BRect pebble = atlas.Pebble(pebbleSide);
	if (!from.IsValid() || !pebble.IsValid()) {
		atlasFull = true;
		return;
	}
	float rowWidth = pebbleSide + 6 + from.Width() + 1;
	float rowY = card.top + card.Height() * 0.48f;
	float pebbleX = roundf(cx - rowWidth / 2 + pebbleSide / 2);
	quads.push_back(image_quad(pebble, pebbleX, roundf(rowY), 1, alpha));
	quads.push_back(image_quad(from, cx - rowWidth / 2 + pebbleSide + 6
		+ (from.Width() + 1) / 2, rowY, 1, alpha * 0.8f));

	// The buttons; the highlighted one is the accent, Enter takes it.
	BFont label(be_bold_font);
	label.SetSize(roundf(std::max(12.0f, boardSide / 30)));
	int32 count = CountCardButtons();
	float buttonHeight = roundf(label.Size() * 2.6f);
	float buttonY = card.bottom - card.Height() * 0.12f - buttonHeight / 2;
	float spacing = 10;
	const char* labels[2];
	if (fCard == kCardWon) {
		labels[0] = fKeepGoingText.String();
		labels[1] = fNewGameText.String();
	} else
		labels[0] = fNewGameText.String();
	float widths[2] = { 0, 0 };
	float total = 0;
	for (int32 i = 0; i < count; i++) {
		widths[i] = roundf(std::max(label.StringWidth(labels[i]) + 32,
			buttonHeight * 2.5f));
		total += widths[i];
	}
	total += spacing * (count - 1);
	float left = roundf(cx - total / 2);
	for (int32 i = 0; i < count; i++) {
		BRect button(left, roundf(buttonY - buttonHeight / 2),
			left + widths[i], roundf(buttonY + buttonHeight / 2));
		fCardButtons[i] = button;
		bool selected = i == fCardSelection;
		rgb_color fill = selected ? kR5Blue : kWhite;
		float fillAlpha = selected ? 1 : (fDark ? 0.12f : 0.85f);
		quads.push_back(make_quad(kQuadFill, button, fill,
			fillAlpha * alpha, 7));
		rgb_color textColor = selected ? kWhite : ink;
		BRect text = atlas.Text(labels[i], label, textColor);
		if (!text.IsValid()) {
			atlasFull = true;
			return;
		}
		quads.push_back(image_quad(text, (button.left + button.right) / 2,
			(button.top + button.bottom) / 2, 1, alpha));
		left += widths[i] + spacing;
	}
}
