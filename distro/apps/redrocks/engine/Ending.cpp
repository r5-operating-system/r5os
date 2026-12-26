/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the player sees when the ship is whole again.
 */


#include "Ending.h"

#include <algorithm>

#include "Choices.h"


namespace {


const double kRefreshesPerTick = 70.0 * kTimerPerTick / kTimerRate;

const int kLetterTime = 6;
const int kPathStepTime = 4;

// At the ship, in tiles.
const int kShipViewColumn = 3;
const int kShipViewRow = 35;
const int kShipKeenColumn = 13;
const int kShipKeenRow = 39;

// The flight, in pixels.
const int kFlightX = 100;
const int kFlightY = 80;
const int kCrossAlone = 21;
const int kCrossWithView = 201;
const int kCrossDown = 61;
const int kCrossViewDown = 20;
const int kSignUpdates = 31;
const int kSignRight = 6;
const int kSignUp = 14;
const int kLeftUpdates = 51;

const int kLightX = 80;

// Letters of the game's font, for the boxes.
const uint8_t kBlankLetter = 0;
const uint8_t kBoxLetters[] = { 1, 2, 3, 4, ' ', 5, 6, 7, 8 };


// A box with text: its border, in letters on the picture, and its pieces
// of the program file's texts. Each piece begins a new line.
struct TextBox {
	int			left;
	int			top;
	int			right;
	int			bottom;
	int			piece;
	int			pieces;
	int			typed;
		// so many are typed; the others come at once
};

const TextBox kBoxes[] = {
	{ 1, 15, 38, 20, 0, 4, 4 },
	// Piece 4 is the name of a file.
	{ 0, 15, 23, 19, 5, 3, 3 },
	{ 0, 15, 23, 19, 8, 3, 3 },
	{ 0, 15, 23, 20, 11, 4, 1 },
	{ 0, 15, 23, 18, 15, 2, 2 },
	{ 0, 15, 25, 19, 17, 3, 3 },
	{ 0, 15, 23, 17, 20, 1, 1 },
	{ 0, 15, 23, 17, 21, 1, 1 },
	{ 0, 15, 25, 21, 22, 5, 5 },
	{ 8, 3, 28, 5, 27, 1, 1 }
};


enum StepKind {
	kDoScene,
	kDoWait,
		// refreshes
	kDoBox,
	kDoBoxAway,
	kDoPicture,
		// on the finale, with its sound
	kDoShip,
		// the sprite
	kDoPath,
	kDoCross,
		// on with the view
	kDoSign,
	kDoFlyLeft,
	kDoSound,
	kDoEnd
};

struct Step {
	StepKind	kind;
	int			value;
};

const Step kSteps[] = {
	{ kDoWait, 300 }, { kDoBox, 0 }, { kDoWait, 240 }, { kDoBoxAway, 0 },

	{ kDoScene, 1 }, { kDoPath, kPathArrive }, { kDoCross, 0 },
	{ kDoWait, 20 }, { kDoSign, kSpriteSignEarth },
	{ kDoShip, kSpriteShipLeft }, { kDoFlyLeft, 0 },
	{ kDoSign, kSpriteSignMars }, { kDoShip, kSpriteShipRight },
	{ kDoPath, kPathLeave }, { kDoWait, 60 },

	{ kDoScene, 2 },
	{ kDoBox, 1 }, { kDoWait, 120 }, { kDoBoxAway, 0 }, { kDoWait, 60 },
	{ kDoPicture, 12 }, { kDoWait, 120 }, { kDoPicture, 13 },
	{ kDoWait, 300 },
	{ kDoBox, 2 }, { kDoWait, 180 }, { kDoBoxAway, 0 }, { kDoWait, 60 },
	{ kDoPicture, 12 },
	{ kDoBox, 3 }, { kDoWait, 240 }, { kDoBoxAway, 0 },
	{ kDoBox, 4 }, { kDoWait, 180 }, { kDoBoxAway, 0 },
	{ kDoBox, 5 }, { kDoWait, 180 }, { kDoBoxAway, 0 },
	{ kDoBox, 6 }, { kDoWait, 180 },
	{ kDoBox, 7 }, { kDoWait, 180 }, { kDoBoxAway, 0 }, { kDoWait, 60 },
	{ kDoPicture, 13 }, { kDoWait, 300 }, { kDoPicture, 12 },
	{ kDoBox, 8 }, { kDoWait, 300 }, { kDoBoxAway, 0 },

	{ kDoScene, 3 }, { kDoShip, kSpriteShipLeft }, { kDoWait, 30 },
	{ kDoPath, kPathLast }, { kDoShip, kSpriteShipRight }, { kDoWait, 60 },
	{ kDoBox, 9 }, { kDoWait, 400 }, { kDoSound, kSoundKeensLeft },
	{ kDoEnd, 0 }
};


}	// namespace


Ending::Ending(const GameData& data, SoundSink& sounds)
	:
	fData(data),
	fSounds(sounds),
	fScene(kAtShip),
	fStep(0),
	fRefreshes(0),
	fTime(0),
	fUpdates(0),
	fTicks(0),
	fBox(-1),
	fTyped(0),
	fToType(0),
	fPathStep(0),
	fPathTime(0),
	fShipX(kFlightX),
	fShipY(kFlightY),
	fViewX(0),
	fViewY(0),
	fShip(kSpriteShipRight),
	fSign(0)
{
	_LimitView();
	_Go();
}


bool
Ending::IsDone() const
{
	return kSteps[fStep].kind == kDoEnd;
}


void
Ending::Update(bool key, int ticks)
{
	fTicks += ticks;
	fRefreshes += ticks * kRefreshesPerTick;
	const int refreshes = (int)fRefreshes;
	fRefreshes -= refreshes;
	if (IsDone())
		return;
	if (key)
		_Skip();
	else if (_Work(refreshes))
		_Next();
}


void
Ending::_Skip()
{
	// The step is done at once and not left out, so that everything stands
	// where it has to for the next one.
	const bool flight = fScene == kFlight;
	do {
		while (!_Work(1))
			;
		_Next();
	} while (flight && fScene == kFlight);
}


void
Ending::_Next()
{
	fStep++;
	_Go();
}


void
Ending::_Go()
{
	fTime = fUpdates = 0;
	fPathStep = 0;
	fPathTime = 0;
	while (true) {
		const Step& step = kSteps[fStep];
		switch (step.kind) {
			case kDoScene:
				fScene = (Scene)step.value;
				if (fScene == kFinale)
					fPage.Draw(fData.finale, 0, 0);
				break;
			case kDoBoxAway:
				_CloseBox();
				break;
			case kDoPicture:
				fPage.Draw(fData.pictures[step.value], kLightX, 0);
				fSounds.PlaySound(kSoundClick);
				break;
			case kDoShip:
				fShip = step.value;
				break;
			case kDoSound:
				fSounds.PlaySound(step.value);
				break;
			case kDoBox:
				_OpenBox(step.value);
				return;
			case kDoSign:
				fSign = step.value;
				return;
			default:
				return;
		}
		fStep++;
	}
}


bool
Ending::_Work(int refreshes)
{
	const Step& step = kSteps[fStep];
	fTime += refreshes;
	fUpdates++;
	switch (step.kind) {
		case kDoWait:
			return fTime >= step.value;
		case kDoBox:
			return _Type();
		case kDoPath:
			return _FollowPath(step.value, refreshes);
		case kDoCross:
			return _Cross();
		case kDoSign:
			if (fUpdates < kSignUpdates)
				return false;
			fSign = 0;
			return true;
		case kDoFlyLeft:
			fShipX -= 2;
			return fUpdates >= kLeftUpdates;
		default:
			return true;
	}
}


// #pragma mark - the boxes


void
Ending::_OpenBox(int box)
{
	fBox = box;
	fText.clear();
	fTyped = 0;
	fToType = 0;
	for (int i = 0; i < kBoxes[box].pieces; i++) {
		const size_t piece = kBoxes[box].piece + i;
		if (piece >= fData.endingTexts.size())
			break;
		if (!fText.empty() && fText.back() != '\n')
			fText += '\n';
		fText += fData.endingTexts[piece];
		if (i < kBoxes[box].typed)
			fToType = fText.size();
	}
}


void
Ending::_CloseBox()
{
	if (fScene == kFinale && fBox >= 0) {
		const TextBox& box = kBoxes[fBox];
		for (int row = box.top; row <= box.bottom; row++) {
			for (int column = box.left; column <= box.right; column++) {
				fPage.Draw(fData.characters[kBlankLetter], column * 8,
					row * 8);
			}
		}
	}
	fBox = -1;
}


bool
Ending::_Type()
{
	// The end of a line takes no time.
	int letters = fTime / kLetterTime;
	for (fTyped = 0; fTyped < fToType; fTyped++) {
		if (fText[fTyped] == '\n')
			continue;
		if (letters-- <= 0)
			return false;
	}
	fTyped = fText.size();
	return true;
}


void
Ending::_DrawBox(Canvas& canvas) const
{
	if (fBox < 0)
		return;
	const TextBox& box = kBoxes[fBox];
	for (int row = box.top; row <= box.bottom; row++) {
		for (int column = box.left; column <= box.right; column++) {
			const int y = row == box.top ? 0 : row == box.bottom ? 2 : 1;
			const int x = column == box.left ? 0
				: column == box.right ? 2 : 1;
			canvas.Draw(fData.characters[kBoxLetters[y * 3 + x]], column * 8,
				row * 8);
		}
	}
	canvas.DrawText(fData, fText.substr(0, fTyped), (box.left + 1) * 8,
		(box.top + 1) * 8);
}


// #pragma mark - the flight


bool
Ending::_FollowPath(int path, int refreshes)
{
	const FlightPath& steps = fData.flightPaths[path];
	fPathTime += refreshes;
	while (fPathTime >= kPathStepTime && fPathStep < steps.size()) {
		fPathTime -= kPathStepTime;
		fShipX += steps[fPathStep].dx;
		fShipY += steps[fPathStep].dy;
		fPathStep++;
	}
	return fPathStep == steps.size();
}


bool
Ending::_Cross()
{
	bool done = false;
	if (fUpdates <= kCrossAlone + kCrossWithView) {
		fShipX += 3;
		fShipY += 1;
		if (fUpdates > kCrossAlone) {
			fViewX += 3;
			fViewY += 1;
		}
	} else {
		const int down = fUpdates - kCrossAlone - kCrossWithView;
		fShipY += 1;
		if (down <= kCrossViewDown)
			fViewY += 3;
		done = down >= kCrossDown;
	}
	_LimitView();
	return done;
}


void
Ending::_LimitView()
{
	const Level& level = fData.flight;
	fViewX = std::max(kFlightFirstColumn * kTilePixels,
		std::min((level.width - 22) * kTilePixels, fViewX));
	fViewY = std::max(kFlightFirstRow * kTilePixels,
		std::min(level.height * kTilePixels - 2 * kTilePixels - kViewHeight,
			fViewY));
}


// #pragma mark - the picture


void
Ending::Draw(Canvas& canvas) const
{
	canvas.Fill(kColourBlack);
	if (fScene == kAtShip) {
		const int viewX = kShipViewColumn * kTilePixels;
		const int viewY = kShipViewRow * kTilePixels;
		draw_world(canvas, fData, fData.map, viewX, viewY, fTicks, false);
		canvas.Draw(fData.sprites[kSpriteMapLeft].picture,
			kShipKeenColumn * kTilePixels - viewX,
			kShipKeenRow * kTilePixels - viewY);
		draw_world(canvas, fData, fData.map, viewX, viewY, fTicks, true);
	} else if (fScene == kFinale) {
		canvas = fPage;
	} else {
		draw_world(canvas, fData, fData.flight, fViewX, fViewY, fTicks,
			false);
		const int x = fShipX - fViewX;
		const int y = fShipY - fViewY;
		canvas.Draw(fData.sprites[fShip].picture, x, y);
		if (fSign != 0) {
			canvas.Draw(fData.sprites[fSign].picture, x + kSignRight,
				y - kSignUp);
		}
		draw_world(canvas, fData, fData.flight, fViewX, fViewY, fTicks,
			true);
	}
	_DrawBox(canvas);
}
