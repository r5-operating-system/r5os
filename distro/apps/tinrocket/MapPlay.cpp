/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the world map.
 */


#include "MapPlay.h"

#include <algorithm>


namespace TinRocket {


namespace {


const int32_t kMapSpeed = 90;
const int32_t kSoundEvery = 24;
	// ticks between two steps
const int32_t kTicksPerPicture = 32;

const int32_t kSpriteRight = 32;
const int32_t kSpriteDown = 36;
const int32_t kSpriteLeft = 40;
const int32_t kSpriteUp = 44;
const int32_t kDoneSprite = 118;

// The things on the map (LevelMap::Object()); 1 to 16 are the levels.
const int32_t kPlaceShip = 20;
const int32_t kPlaceHero = 255;
const int32_t kPlaceClosed = 0x8000;
	// with a level's number: closed until that level is done

struct Teleporter {
	int32_t	place;
	int32_t	column;
	int32_t	row;
};

const Teleporter kTeleporters[] = {
	{ 0x26, 36, 5 },
	{ 0x29, 28, 6 },
	{ 0x2E, 36, 5 }
};


}	// namespace


MapPlay::MapPlay(const GameData& data, Progress& progress,
	SoundListener& sounds)
	:
	fData(data),
	fMap(data.worldMap),
	fProgress(progress),
	fSounds(sounds),
	fFacingSprite(kSpriteDown),
	fClock(0),
	fSoundClock(0)
{
	fHero.sprite = kSpriteDown;
	if (fProgress.onMap && _IsFree(fProgress.mapX, fProgress.mapY)) {
		fHero.x = fProgress.mapX;
		fHero.y = fProgress.mapY;
		return;
	}
	for (int32_t row = 0; row < fMap.Height(); row++) {
		for (int32_t column = 0; column < fMap.Width(); column++) {
			if (fMap.Object(column, row) == kPlaceHero) {
				fHero.x = column * kTileSide;
				fHero.y = row * kTileSide;
			}
		}
	}
	_KeepPlace();
}


MapAction
MapPlay::Step(int32_t ticks, const Input& input)
{
	fClock += ticks;
	int32_t across = input.Across();
	int32_t down = input.Down();
	if (across != 0)
		fFacingSprite = across > 0 ? kSpriteRight : kSpriteLeft;
	else if (down != 0)
		fFacingSprite = down > 0 ? kSpriteDown : kSpriteUp;

	// Each direction by itself, so that he slides along a wall.
	bool walks = _Walk(across * kMapSpeed * ticks, 0);
	walks = _Walk(0, down * kMapSpeed * ticks) || walks;
	if (across == 0 && down == 0)
		fSoundClock = 0;
	else {
		fSoundClock += ticks;
		if (fSoundClock >= kSoundEvery) {
			fSoundClock = 0;
			fSounds.PlaySound(walks ? kSoundMapStep : kSoundMapBlocked);
		}
	}
	fHero.sprite = fFacingSprite + (walks ? (fClock / 12) % 4 : 0);

	if (input.IsPressed(kInputJump) || input.IsPressed(kInputFire))
		return _Enter();
	return kMapGoesOn;
}


int32_t
MapPlay::LevelHere() const
{
	int32_t level = _ObjectHere();
	return level >= 1 && level <= kLevelCount && !fProgress.IsDone(level)
		? level : 0;
}


// #pragma mark - walking


bool
MapPlay::_IsOpen(int32_t column, int32_t row) const
{
	int32_t object = fMap.Object(column, row);
	if ((object & kPlaceClosed) != 0) {
		int32_t level = object & ~kPlaceClosed;
		if (level > kLevelCount || !fProgress.IsDone(level))
			return false;
	}
	return fData.program.Tiles().IsOpen(fMap.Tile(column, row));
}


bool
MapPlay::_IsFree(int32_t x, int32_t y) const
{
	// The size of the hero stays that of one picture, whichever way he
	// looks, so that turning never puts him in a wall.
	const Picture* picture = fData.pictures.Sprite(kSpriteDown);
	if (picture == NULL)
		return false;
	int32_t left = (x >> 8) + picture->left;
	int32_t top = (y >> 8) + picture->top;
	int32_t right = (x >> 8) + picture->right;
	int32_t bottom = (y >> 8) + picture->bottom;
	for (int32_t row = top >> 4; row <= bottom >> 4; row++) {
		for (int32_t column = left >> 4; column <= right >> 4; column++) {
			if (!_IsOpen(column, row))
				return false;
		}
	}
	return true;
}


bool
MapPlay::_Walk(int32_t dx, int32_t dy)
{
	if ((dx == 0 && dy == 0) || !_IsFree(fHero.x + dx, fHero.y + dy))
		return false;
	fHero.x += dx;
	fHero.y += dy;
	_KeepPlace();
	return true;
}


void
MapPlay::_KeepPlace()
{
	fProgress.onMap = true;
	fProgress.mapX = fHero.x;
	fProgress.mapY = fHero.y;
}


int32_t
MapPlay::_ObjectHere() const
{
	const Picture* picture = fData.pictures.Sprite(kSpriteDown);
	if (picture == NULL)
		return 0;
	int32_t x = (fHero.x >> 8) + (picture->left + picture->right) / 2;
	int32_t y = (fHero.y >> 8) + (picture->top + picture->bottom) / 2;
	return fMap.Object(x >> 4, y >> 4);
}


MapAction
MapPlay::_Enter()
{
	if (LevelHere() != 0) {
		fSounds.PlaySound(kSoundEnterLevel);
		return kMapEntersLevel;
	}
	int32_t object = _ObjectHere();
	if (object == kPlaceShip)
		return kMapAtShip;
	for (size_t i = 0; i < sizeof(kTeleporters) / sizeof(kTeleporters[0]);
			i++) {
		if (kTeleporters[i].place != object)
			continue;
		fHero.x = kTeleporters[i].column * kTileSide;
		fHero.y = kTeleporters[i].row * kTileSide;
		_KeepPlace();
		fSounds.PlaySound(kSoundTeleport);
		break;
	}
	return kMapGoesOn;
}


// #pragma mark - drawing


void
MapPlay::Draw(Canvas& canvas) const
{
	int32_t viewX = Canvas::ViewStart(fHero.x / kPixel + 8, Canvas::kWidth,
		fMap.Width());
	int32_t viewY = Canvas::ViewStart(fHero.y / kPixel + 8, Canvas::kHeight,
		fMap.Height());

	canvas.Fill(Canvas::kBlack);
	const TileTable& tiles = fData.program.Tiles();
	for (int32_t row = viewY / 16; row * 16 < viewY + Canvas::kHeight; row++) {
		for (int32_t column = viewX / 16;
				column * 16 < viewX + Canvas::kWidth; column++) {
			int32_t tile = tiles.Picture(fMap.Tile(column, row),
				fClock / kTicksPerPicture);
			canvas.Draw(fData.pictures.Tile(tile), column * 16 - viewX,
				row * 16 - viewY);
		}
	}
	_DrawDoneMarks(canvas, viewX, viewY);
	canvas.Draw(fData.pictures.Sprite(fHero.sprite),
		(fHero.x >> 8) - viewX, (fHero.y >> 8) - viewY);
}


void
MapPlay::_DrawDoneMarks(Canvas& canvas, int32_t viewX, int32_t viewY) const
{
	// One in the middle of the squares of each level that is done.
	int32_t sumX[kLevelCount + 1] = {};
	int32_t sumY[kLevelCount + 1] = {};
	int32_t count[kLevelCount + 1] = {};
	for (int32_t row = 0; row < fMap.Height(); row++) {
		for (int32_t column = 0; column < fMap.Width(); column++) {
			int32_t level = fMap.Object(column, row);
			if (level < 1 || level > kLevelCount || !fProgress.IsDone(level))
				continue;
			sumX[level] += column * 16;
			sumY[level] += row * 16;
			count[level]++;
		}
	}
	for (int32_t level = 1; level <= kLevelCount; level++) {
		if (count[level] == 0)
			continue;
		canvas.Draw(fData.pictures.Sprite(kDoneSprite),
			sumX[level] / count[level] + 4 - viewX,
			sumY[level] / count[level] - viewY);
	}
}


}	// namespace TinRocket
