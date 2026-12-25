/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * From the title to the end, and what comes after what.
 */


#include "Session.h"

#include <algorithm>


namespace {


const int kAttractTicks = 2400;
const int kSecretLevelPlace = 2;
	// of the teleporters: where the hidden way out leads

// 60 screen refreshes, 70 in a second.
const int kKeensTicks = 60 * kTimerRate / (70 * kTimerPerTick);
const int kMostHeads = 6;
const int kHeadRows = 16;

const int kScrollEvery = 2;
	// updates, with a direction held

const int kCreditsLeft = 7 * 8;
const int kCreditsTop = 9 * 8;


}	// namespace


Session::Session(const GameData& data, uint32_t seed)
	:
	fData(data),
	fSeed(seed),
	fScene(kTitleScene),
	fTicks(0),
	fPlaying(false),
	fScrollUpdates(0),
	fCard(kNoCard),
	fSaveNow(false)
{
}


Session::~Session()
{
}


void
Session::NewGame()
{
	Continue(Progress());
}


void
Session::Continue(const Progress& progress)
{
	fStage.reset();
	fEnding.reset();
	fReader.Close();
	fCard = kNoCard;
	fPlaying = true;
	fProgress = progress;
	if (fProgress.HasAllParts()) {
		// He was at the end.
		fMap.reset();
		fEnding.reset(new Ending(fData, *this));
		fScene = kEndingScene;
		fTicks = 0;
		return;
	}
	_ShowMap();
	_ShowKeens();
}


void
Session::EndGame()
{
	fStage.reset();
	fMap.reset();
	fEnding.reset();
	fReader.Close();
	fCard = kNoCard;
	fPlaying = false;
	fScene = kTitleScene;
	fTicks = 0;
}


void
Session::_ShowMap()
{
	fMap.reset(new MapPlay(fData, fProgress, *this));
	fScene = kMapScene;
	fTicks = 0;
}


void
Session::_ShowKeens()
{
	fScene = kKeensScene;
	fTicks = 0;
	PlaySound(kSoundKeensLeft);
}


void
Session::Update(const Input& input, bool key, int ticks)
{
	if (fCard != kNoCard)
		return;
	if (fReader.IsOpen()) {
		const int lines = (input.down ? 1 : 0) - (input.up ? 1 : 0);
		if (lines == 0)
			fScrollUpdates = 0;
		else if (fScrollUpdates++ % kScrollEvery == 0)
			fReader.ScrollBy(lines);
		if (key && !input.up && !input.down)
			CloseText();
		return;
	}

	fTicks += ticks;
	switch (fScene) {
		case kTitleScene:
		case kCreditsScene:
			if (fTicks >= kAttractTicks) {
				fScene = fScene == kTitleScene ? kCreditsScene : kTitleScene;
				fTicks = 0;
			}
			break;

		case kKeensScene:
			if (key || fTicks >= kKeensTicks) {
				fScene = kMapScene;
				fTicks = 0;
			}
			break;

		case kMapScene:
		{
			fMap->Update(input, ticks);
			if (fMap->TakeShip())
				fCard = kShipCard;
			const int level = fMap->TakeLevel();
			if (level == 0)
				break;
			fBefore = fProgress;
			fSeed = fSeed * 69069 + 1;
			fStage.reset(new Stage(fData, level, fProgress, *this, fSeed));
			fScene = kStageScene;
			fTicks = 0;
			break;
		}

		case kStageScene:
			fStage->Update(input, ticks);
			if (fStage->TakeMessage()) {
				fMessage = fData.messages[fStage->Number() - 1];
				fCard = kStatueCard;
			}
			if (fStage->Result() != kStagePlaying)
				_StageEnded(fStage->Result());
			break;

		case kEndingScene:
			fEnding->Update(key, ticks);
			if (fEnding->IsDone()) {
				fEnding.reset();
				fScene = kEndTextScene;
				fReader.SetText(fData.endText);
			}
			break;

		case kEndTextScene:
			break;
	}
}


void
Session::_StageEnded(StageResult result)
{
	const int number = fStage->Number();
	if (result == kStageLost) {
		if (fProgress.keens == 0) {
			// The level stays in the picture behind the card.
			fPlaying = false;
			PlaySound(kSoundGameOver);
			fCard = kGameOverCard;
			return;
		}
		fProgress.keens--;
	} else if (result == kStageDone)
		fProgress.done[number - 1] = true;

	fStage.reset();
	fSaveNow = true;
	_ShowMap();
	if (result == kStageLost)
		_ShowKeens();
	else if (fProgress.HasAllParts()) {
		fMap.reset();
		fEnding.reset(new Ending(fData, *this));
		fScene = kEndingScene;
	} else if (result == kStageSecret)
		fMap->ArriveAt(kSecretLevelPlace);
}


void
Session::CloseCard()
{
	const CardKind card = fCard;
	fCard = kNoCard;
	if (card == kGameOverCard || card == kEndCard)
		EndGame();
}


void
Session::OpenText(BookText text)
{
	fScrollUpdates = 0;
	fReader.SetText(text == kStoryText ? fData.story : fData.help);
}


void
Session::CloseText()
{
	if (!fReader.IsOpen())
		return;
	fReader.Close();
	if (fScene == kEndTextScene && fPlaying) {
		fPlaying = false;
		fCard = kEndCard;
	}
}


bool
Session::TakeSaveNow()
{
	const bool save = fSaveNow;
	fSaveNow = false;
	return save;
}


std::vector<int>
Session::TakeSounds()
{
	std::vector<int> sounds;
	sounds.swap(fSounds);
	return sounds;
}


void
Session::PlaySound(int number)
{
	fSounds.push_back(number);
}


// #pragma mark - the picture


uint8_t
Session::BorderColour() const
{
	return fStage && !fReader.IsOpen() ? fStage->BorderColour()
		: (uint8_t)kColourBlack;
}


void
Session::Draw(Canvas& canvas) const
{
	canvas.ClearClip();
	canvas.Fill(kColourBlack);
	if (fReader.IsOpen()) {
		fReader.Draw(canvas, fData);
		return;
	}
	switch (fScene) {
		case kTitleScene:
		case kEndTextScene:
			_DrawTitle(canvas);
			break;
		case kCreditsScene:
			_DrawCredits(canvas);
			break;
		case kMapScene:
			fMap->Draw(canvas);
			break;
		case kKeensScene:
			fMap->Draw(canvas);
			_DrawKeens(canvas);
			break;
		case kStageScene:
			fStage->Draw(canvas);
			break;
		case kEndingScene:
			fEnding->Draw(canvas);
			break;
	}
}


void
Session::_DrawTitle(Canvas& canvas) const
{
	const int view = 2 * kTilePixels;
	draw_world(canvas, fData, fData.titleWorld, view, view, fTicks, false);
	canvas.Draw(fData.pictures[kPictureTitle], 64, 1);
	canvas.Draw(fData.pictures[kPictureTitleLine], 128, 182);
	draw_world(canvas, fData, fData.titleWorld, view, view, fTicks, true);
}


void
Session::_DrawCredits(Canvas& canvas) const
{
	const int viewX = 63 * kTilePixels;
	const int viewY = kTilePixels + kTilePixels * 3 / 4;
	draw_world(canvas, fData, fData.titleWorld, viewX, viewY, fTicks, false);
	canvas.Draw(fData.pictures[kPictureCredits], 136, 23);
	for (size_t i = 0; i < fData.creditLines.size(); i++) {
		canvas.DrawText(fData, fData.creditLines[i], kCreditsLeft,
			kCreditsTop + (int)i * 8);
	}
}


void
Session::_DrawKeens(Canvas& canvas) const
{
	const int heads = std::min(kMostHeads, (int)fProgress.keens);
	const int width = kMostHeads * kTilePixels + 16;
	const int height = kHeadRows + 16;
	const int left = (kViewWidth - width) / 2;
	const int top = (kViewHeight - height) / 2;
	canvas.FillRect(left, top, width, height, text_background(fData));
	for (int i = 0; i < heads; i++) {
		canvas.DrawTop(fData.sprites[kSpriteWalkRight].picture,
			left + 8 + i * kTilePixels, top + 8, kHeadRows);
	}
}
