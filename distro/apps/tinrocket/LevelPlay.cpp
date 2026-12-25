/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: one level being played: its things, tiles and drawing.
 */


#include "LevelPlay.h"

#include <algorithm>


namespace TinRocket {


namespace {


// The things a level map places (LevelMap::Object()).
enum {
	kPlaceYorp			= 1,
	kPlaceGarg			= 2,
	kPlaceVorticon		= 3,
	kPlaceButler		= 4,
	kPlaceTank			= 5,
	kPlaceFirstCannon	= 6,
	kPlaceLastCannon	= 9,
	kPlaceChain			= 10,
	kPlaceHero			= 255
};

const int32_t kEmptyTile = 143;
const int32_t kEmptyDarkTile = 276;
const int32_t kFirstDarkTile = 305;
	// a thing with this number or higher leaves the dark empty tile

const int32_t kPartPoints = 10000;
const int32_t kShotsInRaygun = 5;
const int32_t kLastLevel = 16;
const int32_t kVorticonStrength = 3;
const int32_t kCommanderStrength = 104;

const int32_t kStoneFalls = 4;
	// rows
const int32_t kTicksPerStoneRow = 32;
const int32_t kStoneReach = 6;
	// columns to each side of the chain

const int32_t kTicksPerPicture = 32;
	// of a tile that moves


bool
is_stone(int32_t tile)
{
	return (tile >= 476 && tile <= 478) || (tile >= 489 && tile <= 491);
}


}	// namespace


LevelPlay::LevelPlay(const GameData& data, int32_t number, Progress& progress,
	SoundListener& sounds, Dice& dice)
	:
	fData(data),
	fNumber(number),
	fMap(data.levels[number - 1]),
	fField(fMap, data.program.Tiles(), data.pictures),
	fProgress(progress),
	fSounds(sounds),
	fDice(dice),
	fResult(kLevelGoesOn),
	fKeys(0),
	fTouchesStatue(false),
	fStatueSpeaks(false),
	fExitX(0),
	fClock(0),
	fFlash(0),
	fWalked(0),
	fStonesLeft(0),
	fStoneClock(0),
	fStoneColumn(0)
{
	fHero.x = 2 * kTileSide;
	fHero.y = 2 * kTileSide;
	fHero.state = kInAir;
	for (int32_t row = 0; row < fMap.Height(); row++) {
		for (int32_t column = 0; column < fMap.Width(); column++)
			_Place(fMap.Object(column, row), column, row);
	}
}


void
LevelPlay::Step(int32_t ticks, const Input& input)
{
	if (fResult != kLevelGoesOn)
		return;
	fClock += ticks;
	fFlash = std::max((int32_t)0, fFlash - ticks);
	_StepHero(ticks, input);
	for (size_t i = 0; i < fCreatures.size(); i++)
		_StepCreature(fCreatures[i], ticks);
	_StepShots(ticks);
	_StepSparks(ticks);
	_StepStone(ticks);
}


bool
LevelPlay::TakeStatueText(std::string& text)
{
	if (!fStatueSpeaks)
		return false;
	fStatueSpeaks = false;
	text = fData.program.StatueText(fData.StatueIndex(fNumber));
	return !text.empty();
}


void
LevelPlay::_Place(int32_t code, int32_t column, int32_t row)
{
	Actor actor;
	actor.x = column * kTileSide;
	actor.y = row * kTileSide;
	actor.facing = -1;
	switch (code) {
		case kPlaceHero:
			fHero.x = actor.x;
			fHero.y = actor.y + kTileSide / 2;
			return;
		case kPlaceYorp:
			actor.kind = kYorp;
			actor.sprite = 48;
			actor.SetState(kLooking, 200);
			break;
		case kPlaceGarg:
			actor.kind = kGarg;
			actor.sprite = 60;
			actor.SetState(kLooking, 80);
			break;
		case kPlaceVorticon:
			actor.kind = kVorticon;
			actor.sprite = 78;
			actor.strength = fNumber == kLastLevel ? kCommanderStrength
				: kVorticonStrength;
			actor.SetState(kLooking, 80);
			break;
		case kPlaceButler:
			actor.kind = kButler;
			actor.sprite = 88;
			break;
		case kPlaceTank:
			actor.kind = kTank;
			actor.sprite = 98;
			break;
		case kPlaceChain:
			actor.kind = kChain;
			actor.sprite = 114;
			fCreatures.push_back(actor);
			return;
		default:
			if (code < kPlaceFirstCannon || code > kPlaceLastCannon)
				return;
			actor.kind = kCannon;
			actor.variant = code - kPlaceFirstCannon;
			fCreatures.push_back(actor);
			return;
	}
	fField.PutOnGround(actor);
	fCreatures.push_back(actor);
}


// #pragma mark - tiles


void
LevelPlay::_TouchTiles()
{
	// Doors open from beside them, the rest works where the hero is.
	const TileTable& tiles = fData.program.Tiles();
	Box box = fField.BoxOf(fHero);
	bool statue = false;
	int32_t first = box.left >> 4;
	int32_t last = box.right >> 4;
	for (int32_t row = box.top >> 4; row <= box.bottom >> 4; row++) {
		for (int32_t column = first - 1; column <= last + 1; column++) {
			int32_t action = tiles.Action(fMap.Tile(column, row));
			if (action >= kTileFirstDoor && action <= kTileLastDoor)
				_OpenDoor(column, row, action);
			else if (column >= first && column <= last) {
				statue = statue || action == kTileStatue;
				_TouchTile(column, row, action);
			}
		}
	}
	if (statue && !fTouchesStatue)
		fStatueSpeaks = true;
	fTouchesStatue = statue;
}


void
LevelPlay::_TouchTile(int32_t column, int32_t row, int32_t action)
{
	if ((action >= kTileFirstPoints && action <= kTilePogo)
		|| (action >= kTileFirstKey && action <= kTileLastKey)) {
		_Take(column, row, action);
		return;
	}
	switch (action) {
		case kTileDeadly:
			_LoseHero();
			break;
		case kTileExit:
			if (fHero.state == kWalking) {
				fHero.SetState(kLeaving);
				fHero.facing = 1;
				fExitX = column * kTileSide;
				fSounds.PlaySound(kSoundLevelDone);
			}
			break;
		case kTileSecret:
			if (_HeroIsAlive())
				fResult = kLevelSecret;
			break;
	}
}


void
LevelPlay::_OpenDoor(int32_t column, int32_t row, int32_t action)
{
	uint32_t key = 1u << (action - kTileFirstDoor);
	if ((fKeys & key) == 0)
		return;
	fKeys &= ~key;
	fSounds.PlaySound(kSoundDoor);
	const TileTable& tiles = fData.program.Tiles();
	while (tiles.Action(fMap.Tile(column, row - 1)) == action)
		row--;
	for (; tiles.Action(fMap.Tile(column, row)) == action; row++)
		fMap.SetTile(column, row, kEmptyTile);
}


void
LevelPlay::_Take(int32_t column, int32_t row, int32_t action)
{
	if (action <= kTileLastPoints) {
		fProgress.AddPoints(fData.program.PointsFor(action), fSounds);
		fSounds.PlaySound(kSoundPoints);
	} else if (action <= kTileLastPart) {
		fProgress.parts |= 1u << (action - kTileFirstPart);
		fProgress.AddPoints(kPartPoints, fSounds);
		fSounds.PlaySound(kSoundPart);
	} else if (action == kTileRaygun) {
		fProgress.shots += kShotsInRaygun;
		fSounds.PlaySound(kSoundItem);
	} else if (action == kTilePogo) {
		fProgress.pogo = true;
		fSounds.PlaySound(kSoundItem);
	} else {
		fKeys |= 1u << (action - kTileFirstKey);
		fSounds.PlaySound(kSoundKey);
	}
	fMap.SetTile(column, row, fMap.Tile(column, row) >= kFirstDarkTile
		? kEmptyDarkTile : kEmptyTile);
}


// #pragma mark - the stone of the last level


void
LevelPlay::_StartStone(const Actor& chain)
{
	fStonesLeft = kStoneFalls;
	fStoneClock = 0;
	fStoneColumn = chain.x / kTileSide;
}


void
LevelPlay::_StepStone(int32_t ticks)
{
	if (fStonesLeft == 0)
		return;
	fStoneClock += ticks;
	if (fStoneClock < kTicksPerStoneRow)
		return;
	fStoneClock -= kTicksPerStoneRow;
	fStonesLeft--;

	// Each piece changes places with what is under it, from the bottom up.
	for (int32_t column = fStoneColumn - kStoneReach;
			column <= fStoneColumn + kStoneReach; column++) {
		for (int32_t row = fMap.Height() - 2; row >= 0; row--) {
			int32_t tile = fMap.Tile(column, row);
			if (!is_stone(tile))
				continue;
			int32_t below = fMap.Tile(column, row + 1);
			fMap.SetTile(column, row + 1, tile);
			fMap.SetTile(column, row, below);
		}
	}
	if (fStonesLeft > 0)
		return;

	// It has come down on the commander.
	for (size_t i = 0; i < fCreatures.size(); i++) {
		Actor& creature = fCreatures[i];
		if (creature.kind == kVorticon && creature.state != kDying
			&& creature.state != kDead) {
			creature.SetState(kDying);
			creature.clock = 0;
			fFlash = 20;
			fSounds.PlaySound(kSoundVorticonDies);
		}
	}
}


// #pragma mark - drawing


void
LevelPlay::_FindView(int32_t& x, int32_t& y) const
{
	// The hero in the middle.
	x = Canvas::ViewStart(fHero.x / kPixel + 8, Canvas::kWidth, fMap.Width());
	y = Canvas::ViewStart(fHero.y / kPixel + 12, Canvas::kHeight,
		fMap.Height());
}


bool
LevelPlay::_IsInView(const Actor& actor) const
{
	int32_t viewX;
	int32_t viewY;
	_FindView(viewX, viewY);
	int32_t x = actor.x / kPixel - viewX;
	int32_t y = actor.y / kPixel - viewY;
	return x > -32 && x < Canvas::kWidth && y > -32 && y < Canvas::kHeight;
}


void
LevelPlay::Draw(Canvas& canvas) const
{
	int32_t viewX;
	int32_t viewY;
	_FindView(viewX, viewY);
	canvas.Fill(Canvas::kBlack);
	_DrawTiles(canvas, viewX, viewY, false);
	_DrawActors(canvas, viewX, viewY);
	_DrawTiles(canvas, viewX, viewY, true);
	if ((fFlash / 4) % 2 != 0)
		canvas.Fill(Canvas::kWhite);
}


void
LevelPlay::_DrawTiles(Canvas& canvas, int32_t viewX, int32_t viewY,
	bool inFront) const
{
	const TileTable& tiles = fData.program.Tiles();
	uint32_t phase = fClock / kTicksPerPicture;
	for (int32_t row = viewY / 16; row * 16 < viewY + Canvas::kHeight; row++) {
		for (int32_t column = viewX / 16;
				column * 16 < viewX + Canvas::kWidth; column++) {
			int32_t tile = fMap.Tile(column, row);
			if (inFront && tiles.Action(tile) != kTileInFront)
				continue;
			canvas.Draw(fData.pictures.Tile(tiles.Picture(tile, phase)),
				column * 16 - viewX, row * 16 - viewY);
		}
	}
}


void
LevelPlay::_DrawActors(Canvas& canvas, int32_t viewX, int32_t viewY) const
{
	const std::vector<Actor>* groups[] = { &fCreatures, NULL, &fShots,
		&fSparks };
	for (size_t i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
		size_t count = groups[i] != NULL ? groups[i]->size() : 1;
		for (size_t j = 0; j < count; j++) {
			// The hero comes after the creatures.
			const Actor& actor = groups[i] != NULL ? (*groups[i])[j] : fHero;
			if (actor.kind == kCannon
				|| (actor.kind == kChain && actor.state == kDead))
				continue;
			canvas.Draw(fData.pictures.Sprite(actor.sprite),
				(actor.x >> 8) - viewX, (actor.y >> 8) - viewY);
		}
	}
}


}	// namespace TinRocket
