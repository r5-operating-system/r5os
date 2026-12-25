/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the whole game.
 */


#include "Game.h"


namespace TinRocket {


// Where the hidden way out of a level comes out on the map, in tiles.
static const int32_t kSecretColumn = 62;
static const int32_t kSecretRow = 37;


Game::Game(const GameData& data, SoundListener& sounds, uint32_t seed)
	:
	fData(data),
	fSounds(sounds),
	fDice(seed | 1),
	fClock(0)
{
}


void
Game::Start(const Progress& progress)
{
	fProgress = progress;
	_StartMap();
}


void
Game::ShowTitle()
{
	fLevel.reset();
	fMap.reset();
}


GameEvent
Game::GiveUpLevel()
{
	return fLevel != NULL ? _LoseLife() : kNothingHappened;
}


GameEvent
Game::Step(uint32_t held, uint32_t tapped)
{
	fClock += kStepTicks;
	Input input = { held | tapped, tapped };
	if (fLevel != NULL)
		return _StepLevel(input);
	if (fMap != NULL)
		return _StepMap(input);
	return kNothingHappened;
}


void
Game::Draw(Canvas& canvas) const
{
	if (fLevel != NULL)
		fLevel->Draw(canvas);
	else if (fMap != NULL)
		fMap->Draw(canvas);
	else
		_DrawTitle(canvas);
}


void
Game::_StartMap()
{
	fLevel.reset();
	fMap.reset(new MapPlay(fData, fProgress, fSounds));
}


GameEvent
Game::_StepMap(const Input& input)
{
	switch (fMap->Step(kStepTicks, input)) {
		case kMapEntersLevel:
			fBeforeLevel = fProgress;
			fLevel.reset(new LevelPlay(fData, fMap->LevelHere(), fProgress,
				fSounds, fDice));
			return kNothingHappened;
		case kMapAtShip:
			return fProgress.CountParts() == kPartCount ? kGameWon
				: kShipNeedsParts;
		default:
			return kNothingHappened;
	}
}


GameEvent
Game::_StepLevel(const Input& input)
{
	fLevel->Step(kStepTicks, input);
	switch (fLevel->Result()) {
		case kLevelSecret:
			fProgress.mapX = kSecretColumn * kTileSide;
			fProgress.mapY = kSecretRow * kTileSide;
			// fall through
		case kLevelDone:
			fProgress.levels |= 1u << fLevel->Number();
			_StartMap();
			return kBackOnMap;
		case kLevelLost:
			return _LoseLife();
		default:
			return fLevel->TakeStatueText(fStatueText) ? kStatueSpoke
				: kNothingHappened;
	}
}


GameEvent
Game::_LoseLife()
{
	if (fProgress.lives == 0) {
		fSounds.PlaySound(kSoundGameOver);
		return kGameLost;
	}
	fProgress.lives--;
	_StartMap();
	return kBackOnMap;
}


void
Game::_DrawTitle(Canvas& canvas) const
{
	// The game's own title map without its edge, with its name on it.
	canvas.Fill(Canvas::kBlack);
	const LevelMap& map = fData.titleMap;
	const TileTable& tiles = fData.program.Tiles();
	for (int32_t row = 0; row * 16 < Canvas::kHeight; row++) {
		for (int32_t column = 0; column * 16 < Canvas::kWidth; column++) {
			canvas.Draw(fData.pictures.Tile(tiles.Picture(
				map.Tile(column + 2, row + 2), fClock / 32)), column * 16, row * 16);
		}
	}
	const Picture* name = fData.pictures.Bitmap(0);
	if (name != NULL)
		canvas.Draw(name, (Canvas::kWidth - name->width) / 2, 16);
}


}	// namespace TinRocket
