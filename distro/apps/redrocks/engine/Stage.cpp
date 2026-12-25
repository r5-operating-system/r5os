/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One level that is being played.
 */


#include "Stage.h"

#include <algorithm>

#include "Choices.h"
#include "Creatures.h"
#include "Shots.h"


namespace {


const int kDarkStatueLevel = 11;
const int kStoneLevel = 16;
const int kVorticonStrength = 4;
const int kStrongVorticon = 105;
const int kRaygunShots = 5;
const int32_t kPartPoints = 10000;

const int kCannonTicks = 128;
const int kIceSpeed = 200;

const int kDoorRows = 2;
const int kDoorPixelTicks = 5;
const int kStoneWidth = 9;
const int kStoneHeight = 2;
const int kStoneFall = 4;
const int kStoneRowTicks = 32;
const int kBorderTicks = 64;

// Where the view stands at the start of a level, before Keen.
const int kColumnsBefore = 10;
const int kRowsBefore = 5;


// The level in which each part is found, in the order of the parts.
const int kPartLevels[kPartCount] = { 4, 3, 8, 16 };


}	// namespace


// #pragma mark - View


void
View::Center(const Level& level, int32_t placeX, int32_t placeY, int columns,
	int rows)
{
	x = placeX - columns * kTile;
	y = placeY - rows * kTile;
	_Limit(level);
}


void
View::Follow(const Level& level, int32_t placeX, int32_t placeY, int32_t dx,
	int32_t dy)
{
	if ((dx > 0 && placeX - x > 11 * kTile)
		|| (dx < 0 && placeX - x < 9 * kTile))
		x += dx;
	if ((dy > 0 && placeY - y > 7 * kTile)
		|| (dy < 0 && placeY - y < 3 * kTile))
		y += dy;
	_Limit(level);
}


void
View::_Limit(const Level& level)
{
	x = std::max(2 * kTile, std::min((level.width - 22) * kTile, x));
	y = std::max(2 * kTile,
		std::min((level.height - 15) * kTile + kTile / 2, y));
}


// #pragma mark - Stage


Stage::Stage(const GameData& data, int number, Progress& progress,
	SoundSink& sounds, uint32_t seed)
	:
	fData(data),
	fNumber(number),
	fProgress(progress),
	fSounds(sounds),
	fRandom(seed),
	fLevel(data.levels[number - 1]),
	fKeys(),
	fCannonTicks(0),
	fFlash(0),
	fTicks(0),
	fMessage(false),
	fResult(kStagePlaying)
{
	fKeen.Start(data, 2, 2);
	_AddObjects();
	fView.Center(fLevel, fKeen.Place().x, fKeen.Place().y, kColumnsBefore,
		kRowsBefore);
}


Stage::~Stage()
{
}


void
Stage::_AddObjects()
{
	for (int row = 0; row < fLevel.height; row++) {
		for (int column = 0; column < fLevel.width; column++) {
			const int object = fLevel.Object(column, row);
			switch (object) {
				case kObjectYorp:
					Add(new Yorp(*this, column, row));
					break;
				case kObjectGarg:
					Add(new Garg(*this, column, row));
					break;
				case kObjectVorticon:
					Add(new Vorticon(*this, column, row));
					break;
				case kObjectButler:
					Add(new Butler(*this, column, row));
					break;
				case kObjectTank:
					Add(new Tank(*this, column, row));
					break;
				case kObjectChain:
					Add(new Chain(*this, column, row));
					break;
				case kObjectCannonUpRight:
				case kObjectCannonUp:
				case kObjectCannonDown:
				case kObjectCannonUpLeft:
				{
					const Cannon cannon = { column, row, object };
					fCannons.push_back(cannon);
					break;
				}
				case kObjectStart:
					fKeen.Start(fData, column, row);
					break;
			}
		}
	}
}


void
Stage::Update(const Input& input, int ticks)
{
	if (fResult != kStagePlaying)
		return;
	fTicks += ticks;
	fFlash = std::max(0, fFlash - ticks);

	const int32_t x = fKeen.Place().x;
	const int32_t y = fKeen.Place().y;
	fKeen.Update(*this, input, ticks);
	if (fKeen.IsInPlay()) {
		const Body& keen = fKeen.Place();
		fView.Follow(fLevel, keen.x, keen.y, keen.x - x, keen.y - y);
	}

	_FireCannons(ticks);
	_UpdateActors(ticks);
	_MoveStone(ticks);
	for (SinkingDoor& door : fDoors)
		door.ticks += ticks;
	fDoors.erase(std::remove_if(fDoors.begin(), fDoors.end(),
		[](const SinkingDoor& door) {
			return door.ticks >= kDoorRows * kTilePixels * kDoorPixelTicks;
		}), fDoors.end());
}


void
Stage::_UpdateActors(int ticks)
{
	// Those that are added now, come at the next update.
	const size_t count = fActors.size();
	for (size_t i = 0; i < count; i++) {
		Actor& actor = *fActors[i];
		if (actor.IsRemoved())
			continue;
		if (!actor.IsAwake() && _IsNear(actor.Place()))
			actor.Wake();
		else if (actor.IsAwake() && _IsFar(actor.Place()))
			actor.Sleep();
		if (actor.IsAwake() && !actor.IsRemoved())
			actor.Update(*this, ticks);
		if (actor.Place().y > fLevel.height * kTile)
			actor.Remove();
	}
	fActors.erase(std::remove_if(fActors.begin(), fActors.end(),
		[](const std::unique_ptr<Actor>& actor) {
			return actor->IsRemoved();
		}), fActors.end());
}


bool
Stage::_IsNear(const Body& body) const
{
	return body.x >= fView.x - kTile && body.x <= fView.x + 22 * kTile
		&& body.y >= fView.y - kTile && body.y <= fView.y + 11 * kTile;
}


bool
Stage::_IsFar(const Body& body) const
{
	return body.x < fView.x - 8 * kTile || body.x >= fView.x + 28 * kTile
		|| body.y < fView.y - 8 * kTile || body.y >= fView.y + 18 * kTile;
}


void
Stage::Draw(Canvas& canvas) const
{
	const int viewX = fView.x / kPixel;
	const int viewY = fView.y / kPixel;
	draw_world(canvas, fData, fLevel, viewX, viewY, fTicks, false);

	// The doors that sink, behind the tiles under them.
	for (const SinkingDoor& door : fDoors) {
		const int x = door.column * kTilePixels - viewX;
		const int y = door.row * kTilePixels - viewY;
		canvas.SetClip(x, y, kTilePixels, kDoorRows * kTilePixels);
		for (size_t i = 0; i < door.tiles.size(); i++) {
			canvas.Draw(fData.tiles[door.tiles[i]], x,
				y + (int)i * kTilePixels + door.ticks / kDoorPixelTicks);
		}
		canvas.ClearClip();
	}

	const auto draw = [&](const Body& body) {
		canvas.Draw(fData.sprites[body.sprite].picture,
			(body.x >> 8) - viewX, (body.y >> 8) - viewY);
	};
	for (size_t i = fActors.size(); i-- > 0;)
		draw(fActors[i]->Place());
	if (!fKeen.IsHidden())
		draw(fKeen.Place());

	draw_world(canvas, fData, fLevel, viewX, viewY, fTicks, true);

	// Keen goes behind the edge of the exit.
	int column;
	int row;
	if (fKeen.GetExit(column, row)) {
		for (int i = 0; i < kExitEdgeRows; i++) {
			const int y = (row + i) * kTilePixels - viewY;
			canvas.Draw(fData.tiles[kTileExitEdge],
				(column + kExitEdgeColumn) * kTilePixels - viewX, y);
			canvas.Draw(fData.tiles[kTileEmpty],
				(column + kExitEdgeColumn + 1) * kTilePixels - viewX, y);
		}
	}
}


bool
Stage::TakeMessage()
{
	const bool message = fMessage;
	fMessage = false;
	return message;
}


uint8_t
Stage::BorderColour() const
{
	if (fFlash == 0)
		return kColourBlack;
	return (uint8_t)kFlashColours[(kFlashTicks - fFlash) / kBorderTicks % 2];
}


// #pragma mark - for Keen and the creatures


void
Stage::Finish(StageResult result)
{
	if (fResult != kStagePlaying)
		return;
	fResult = result;
	if (result != kStageLost)
		return;
	for (int i = 0; i < kPartCount; i++) {
		if (kPartLevels[i] == fNumber)
			fProgress.parts[i] = false;
	}
}


void
Stage::Add(Actor* actor)
{
	fActors.push_back(std::unique_ptr<Actor>(actor));
}


void
Stage::Touch(int column, int row)
{
	const int tile = fLevel.Tile(column, row);
	const int action = fData.tileInfo[tile].action;
	int empty = kTileEmpty;
	if (action == kActionDeadly) {
		fKeen.Kill(*this);
		return;
	}
	if (fData.tileInfo[tile].IsDoor()) {
		if (HasKeyFor(column, row))
			OpenDoor(column, row);
		return;
	}
	if (action == kActionSecretExit) {
		Finish(kStageSecret);
		return;
	}
	if (action == kActionStatue) {
		if (fData.messages[fNumber - 1].empty())
			return;
		fMessage = true;
		empty = fNumber == kDarkStatueLevel ? kTileStatueDoneDark
			: kTileStatueDone;
	} else if (action >= kActionFirstPoints && action <= kActionLastPoints) {
		Play(kSoundPoints);
		_AddPoints(fData.points[action - kActionFirstPoints]);
		if (tile >= kFirstDarkItem)
			empty = kTileEmptyDark;
	} else if (action >= kActionFirstPart && action <= kActionLastPart) {
		Play(kSoundPart);
		fProgress.parts[action - kActionFirstPart] = true;
		_AddPoints(kPartPoints);
	} else if (action == kActionRaygun) {
		Play(kSoundItem);
		fProgress.shots += kRaygunShots;
	} else if (action == kActionPogo) {
		Play(kSoundItem);
		fProgress.pogo = true;
	} else if (action >= kActionFirstKey && action <= kActionLastKey) {
		Play(kSoundKey);
		fKeys[action - kActionFirstKey] = true;
	} else
		return;
	fLevel.SetTile(column, row, empty);
}


void
Stage::_AddPoints(int32_t points)
{
	if (fProgress.AddPoints(points) > 0)
		Play(kSoundExtraKeen);
}


bool
Stage::HasKeyFor(int column, int row) const
{
	const TileInfo& info = fData.tileInfo[fLevel.Tile(column, row)];
	return info.IsDoor() && fKeys[info.action - kActionFirstDoor];
}


void
Stage::OpenDoor(int column, int row)
{
	const int action = fData.tileInfo[fLevel.Tile(column, row)].action;
	SinkingDoor door;
	door.column = column;
	door.row = row;
	door.ticks = 0;
	if (fData.tileInfo[fLevel.Tile(column, row - 1)].action == action)
		door.row--;
	for (int i = 0; i < kDoorRows; i++) {
		const int tile = fLevel.Tile(column, door.row + i);
		if (fData.tileInfo[tile].action != action)
			break;
		door.tiles.push_back(tile);
		fLevel.SetTile(column, door.row + i, kTileEmpty);
	}
	fDoors.push_back(door);
	fKeys[action - kActionFirstDoor] = false;
	Play(kSoundDoor);
}


int
Stage::VorticonStrength() const
{
	return fNumber == kStoneLevel ? kStrongVorticon : kVorticonStrength;
}


void
Stage::DropStone(int column, int row)
{
	// The one that comes before the chain in the level dies, wherever it
	// is.
	Actor* vorticon = NULL;
	for (const std::unique_ptr<Actor>& actor : fActors) {
		if (actor->IsVorticon())
			vorticon = actor.get();
		const Body& place = actor->Place();
		if (place.sprite == kSpriteChain && square_of(place.x) == column
			&& square_of(place.y) == row)
			break;
	}
	if (vorticon != NULL)
		vorticon->Crush(*this);
	fStone.column = column - kStoneWidth / 2;
	fStone.row = row + 1;
	fStone.ticks = 0;
	fStone.left = kStoneFall;
}


void
Stage::_MoveStone(int ticks)
{
	if (fStone.left == 0)
		return;
	fStone.ticks += ticks;
	if (fStone.ticks < kStoneRowTicks)
		return;
	fStone.ticks -= kStoneRowTicks;
	fStone.left--;
	for (int i = 0; i < kStoneWidth; i++) {
		const int part = i == 0 ? 0 : i == kStoneWidth - 1 ? 2 : 1;
		const int column = fStone.column + i;
		fLevel.SetTile(column, fStone.row, kTileFallen);
		fLevel.SetTile(column, fStone.row + 1, kTileStoneTop + part);
		fLevel.SetTile(column, fStone.row + kStoneHeight,
			kTileStoneBottom + part);
	}
	fStone.row++;
}


void
Stage::_FireCannons(int ticks)
{
	fCannonTicks += ticks;
	if (fCannonTicks < kCannonTicks)
		return;
	fCannonTicks -= kCannonTicks;
	bool fired = false;
	for (const Cannon& cannon : fCannons) {
		const int32_t x = cannon.column * kTile;
		const int32_t y = cannon.row * kTile;
		if (x < fView.x - 4 * kTile || x > fView.x + 24 * kTile
			|| y < fView.y - 4 * kTile || y > fView.y + 14 * kTile)
			continue;
		const bool right = cannon.direction == kObjectCannonUpRight;
		const bool left = cannon.direction == kObjectCannonUpLeft;
		const bool down = cannon.direction == kObjectCannonDown;
		Add(new IceBlock(*this, cannon.column + (right ? 1 : 0), cannon.row,
			right ? kIceSpeed : left ? -kIceSpeed : 0,
			down ? kIceSpeed : -kIceSpeed));
		fired = true;
	}
	if (fired)
		Play(kSoundCannon);
}
