/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The map between the levels: walking, entrances, teleporters, the ship.
 */


#include "MapPlay.h"

#include <algorithm>

#include "Choices.h"


namespace {


const int32_t kStep = 4 * kPixel;
const int kStepSoundTicks = 32;
const int kPictureTicks = 16;

const int kColumnsBefore = 9;
const int kRowsBefore = 3;

const int kTeleportUpdates = 16;
const int kTeleportPictureUpdates = 2;
const int kTeleportPictures = 4;
const int kPlaceCount = 3;

// The pictures of a teleporter, by its kind.
const int kTeleporterWorks[2] = { 342, 346 };
const int kTeleporterRests[2] = { 325, 99 };


int
level_of(int object)
{
	const int number = object & ~kMapCloses;
	return number >= 1 && number <= kLevelCount ? number : 0;
}


// Levels that close the way, are walls for him.
class MapWalls : public TileWalls {
public:
	MapWalls(const GameData& data, const Level& level)
		:
		TileWalls(data, level)
	{
	}

	virtual bool IsClosed(int column, int row, Side side)
	{
		const int object = fLevel.Object(column, row);
		return (object & kMapCloses) != 0
			|| TileWalls::IsClosed(column, row, side);
	}
};


int
column_of(const TeleporterPlace& place, const Level& level)
{
	return teleporter_square(place.x, level.width);
}


int
row_of(const TeleporterPlace& place, const Level& level)
{
	return teleporter_square(place.y, level.height);
}


}	// namespace


MapPlay::MapPlay(const GameData& data, Progress& progress, SoundSink& sounds)
	:
	fData(data),
	fProgress(progress),
	fSounds(sounds),
	fLevel(data.map),
	fState(kWalking),
	fTicks(0),
	fStepTicks(0),
	fWaiting(true),
	fChosenLevel(0),
	fAtShip(false),
	fPlace(0),
	fDestination(0),
	fUpdates(0)
{
	int32_t x = 2 * kTile;
	int32_t y = 2 * kTile;
	for (int row = 0; row < fLevel.height; row++) {
		for (int column = 0; column < fLevel.width; column++) {
			if (fLevel.Object(column, row) == kObjectStart) {
				x = column * kTile;
				y = row * kTile + kMapStartDown;
				fLevel.objects[row * fLevel.width + column] = 0;
			}
		}
	}
	// A saved place may come from a damaged file.
	if (progress.placed && progress.mapX >= 0 && progress.mapY >= 0
		&& progress.mapX < fLevel.width * kTile
		&& progress.mapY < fLevel.height * kTile) {
		x = progress.mapX;
		y = progress.mapY;
	}
	_MarkDone();
	fBody.sprite = kSpriteMapDown;
	fBody.Place(data, x, y);
	fView.Center(fLevel, x, y, kColumnsBefore, kRowsBefore);
}


void
MapPlay::_MarkDone()
{
	for (int number = 1; number <= kLevelCount; number++) {
		if (!fProgress.done[number - 1])
			continue;
		std::vector<int> squares;
		int left = fLevel.width;
		int top = fLevel.height;
		int right = 0;
		int bottom = 0;
		for (int i = 0; i < fLevel.width * fLevel.height; i++) {
			if (level_of(fLevel.objects[i]) != number)
				continue;
			squares.push_back(i);
			fLevel.objects[i] = 0;
			left = std::min(left, i % fLevel.width);
			right = std::max(right, i % fLevel.width);
			top = std::min(top, i / fLevel.width);
			bottom = std::max(bottom, i / fLevel.width);
		}
		const bool large = squares.size() == 4 && right == left + 1
			&& bottom == top + 1;
		for (const int i : squares) {
			fLevel.tiles[i] = (uint16_t)(large ? kTileDoneLarge
				+ (i / fLevel.width - top) * 2 + i % fLevel.width - left
				: kTileDone);
		}
	}
}


void
MapPlay::Update(const Input& input, int ticks)
{
	fTicks += ticks;
	if (fState != kWalking) {
		_Animate();
		return;
	}
	_Walk(input, ticks);
	fProgress.placed = true;
	fProgress.mapX = fBody.x;
	fProgress.mapY = fBody.y;

	const bool use = input.jump || input.pogo || input.shoot;
	if (use && !fWaiting)
		_Use();
	fWaiting = use;
}


void
MapPlay::_Walk(const Input& input, int ticks)
{
	const int right = (input.right ? 1 : 0) - (input.left ? 1 : 0);
	const int down = (input.down ? 1 : 0) - (input.up ? 1 : 0);
	if (right == 0 && down == 0) {
		fStepTicks = 0;
		return;
	}
	const int first = down > 0 ? kSpriteMapDown : down < 0 ? kSpriteMapUp
		: right > 0 ? kSpriteMapRight : kSpriteMapLeft;
	fBody.sprite = first + fTicks / kPictureTicks % 4;

	const int32_t x = fBody.x;
	const int32_t y = fBody.y;
	MapWalls walls(fData, fLevel);
	fBody.Move(fData, walls, right * kStep, down * kStep);
	// Never out of the map.
	const int32_t insideX = std::max(2 * kTile,
		std::min((fLevel.width - 3) * kTile, fBody.x));
	const int32_t insideY = std::max(2 * kTile,
		std::min((fLevel.height - 3) * kTile, fBody.y));
	if (insideX != fBody.x || insideY != fBody.y)
		fBody.Place(fData, insideX, insideY);
	fView.Follow(fLevel, fBody.x, fBody.y, fBody.x - x, fBody.y - y);

	const bool still = fBody.x == x && fBody.y == y;
	const bool blocked = kBlockedOnlyWhenStill ? still
		: (right != 0 && fBody.x == x) || (down != 0 && fBody.y == y);
	if (fStepTicks == 0)
		fSounds.PlaySound(blocked ? kSoundMapBlocked : kSoundMapStep);
	fStepTicks += ticks;
	if (fStepTicks >= kStepSoundTicks)
		fStepTicks = 0;
}


void
MapPlay::_Use()
{
	// All squares his box touches; the last one counts.
	int object = 0;
	for (int j = square_of(fBody.area.top - 1);
			j <= square_of(fBody.area.bottom + 1); j++) {
		for (int i = square_of(fBody.area.left - 1);
				i <= square_of(fBody.area.right + 1); i++) {
			const int found = fLevel.Object(i, j);
			if (found != 0)
				object = found;
		}
	}
	if (level_of(object) != 0) {
		fSounds.PlaySound(kSoundEnterLevel);
		fChosenLevel = level_of(object);
	} else if (object == kMapShip) {
		fAtShip = true;
	} else if ((object & kMapTeleporter) != 0) {
		const int destination = (object & 3) - 1;
		const int own = ((object >> 2) & 3) - 1;
		if (destination < 0 || own < 0)
			return;
		fDestination = destination;
		_StartAnimation(kGoing, own);
	}
}


void
MapPlay::_StartAnimation(State state, int place)
{
	fState = state;
	fPlace = place;
	fUpdates = 0;
	fWaiting = true;
	fSounds.PlaySound(kSoundTeleport);
}


void
MapPlay::ArriveAt(int place)
{
	if (place < 0 || place >= kPlaceCount)
		return;
	const int column = column_of(fData.places[place], fLevel);
	const int row = row_of(fData.places[place], fLevel);
	if (column < 2 || row < 2 || column > fLevel.width - 3
		|| row > fLevel.height - 3)
		return;
	fBody.sprite = kSpriteMapDown;
	fBody.Place(fData, column * kTile, row * kTile + kMapStartDown);
	fView.Center(fLevel, fBody.x, fBody.y, kColumnsBefore, kRowsBefore);
	fProgress.placed = true;
	fProgress.mapX = fBody.x;
	fProgress.mapY = fBody.y;
	_StartAnimation(kComing, place);
}


void
MapPlay::_Animate()
{
	const TeleporterPlace& place = fData.places[fPlace];
	const int kind = place.kind == 0 ? 0 : 1;
	const int column = column_of(place, fLevel);
	const int row = row_of(place, fLevel);
	if (fUpdates < kTeleportUpdates) {
		fLevel.SetTile(column, row, kTeleporterWorks[kind]
			+ fUpdates / kTeleportPictureUpdates % kTeleportPictures);
		fUpdates++;
		return;
	}
	fLevel.SetTile(column, row, kTeleporterRests[kind]);
	const State before = fState;
	fState = kWalking;
	if (before == kGoing)
		ArriveAt(fDestination);
}


void
MapPlay::Draw(Canvas& canvas) const
{
	const int viewX = fView.x / kPixel;
	const int viewY = fView.y / kPixel;
	// A working teleporter shows its pictures by the update, so its group
	// must not move by itself: it is drawn over the map.
	draw_world(canvas, fData, fLevel, viewX, viewY, fTicks, false);
	if (fState != kWalking) {
		const int column = column_of(fData.places[fPlace], fLevel);
		const int row = row_of(fData.places[fPlace], fLevel);
		canvas.Draw(fData.tiles[fLevel.Tile(column, row)],
			column * kTilePixels - viewX, row * kTilePixels - viewY);
	}
	if (fState == kWalking || !kHiddenInTeleporter) {
		canvas.Draw(fData.sprites[fBody.sprite].picture,
			fBody.x / kPixel - viewX, fBody.y / kPixel - viewY);
	}
	draw_world(canvas, fData, fLevel, viewX, viewY, fTicks, true);
}


int
MapPlay::TakeLevel()
{
	const int level = fChosenLevel;
	fChosenLevel = 0;
	return level;
}


bool
MapPlay::TakeShip()
{
	const bool ship = fAtShip;
	fAtShip = false;
	return ship;
}
