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

const int kFirstTextAfter = 300;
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

const int kLightX = 112;
const int kTextWidth = 38;


}	// namespace


std::vector<std::string>
wrap_text(const std::string& text, size_t width)
{
	std::vector<std::string> lines(1);
	size_t at = 0;
	while (at < text.size()) {
		if (text[at] == '\n' || text[at] == '\r') {
			if (text[at] == '\n')
				lines.push_back(std::string());
			at++;
			continue;
		}
		if (text[at] == ' ') {
			if (!lines.back().empty() && lines.back().size() < width)
				lines.back() += ' ';
			at++;
			continue;
		}
		size_t end = std::min(text.size(), text.find_first_of(" \r\n", at));
		end = std::min(end, at + width);
		if (lines.back().size() + end - at > width)
			lines.push_back(std::string());
		lines.back() += text.substr(at, end - at);
		at = end;
	}
	return lines;
}


Ending::Ending(const GameData& data, SoundSink& sounds)
	:
	fData(data),
	fSounds(sounds),
	fScene(kAtShip),
	fRefreshes(0),
	fTime(0),
	fUpdates(0),
	fTicks(0),
	fText(0),
	fLetters(0),
	fTypeTime(0),
	fReadTime(0),
	fStep(0),
	fStepTime(0),
	fShipX(kFlightX),
	fShipY(kFlightY),
	fViewX(0),
	fViewY(0),
	fShip(kSpriteShipRight),
	fLight(false)
{
	_Start(kAtShip);
}


void
Ending::_Start(Scene scene)
{
	fScene = scene;
	fTime = fUpdates = 0;
	fStep = 0;
	fStepTime = 0;
	fLines.clear();
	switch (scene) {
		case kArriving:
			fShip = kSpriteShipRight;
			fShipX = kFlightX;
			fShipY = kFlightY;
			fViewX = fViewY = 0;
			_Limit();
			break;
		case kFlyingLeft:
			fShip = kSpriteShipLeft;
			break;
		case kFlyingRight:
			fShip = kSpriteShipRight;
			break;
		case kAtHome:
			_NextText();
			break;
		case kLastFlight:
		{
			// Where it starts is not known (Choices.h, 2): the path is put
			// in the middle of the picture.
			int x = 0;
			int y = 0;
			int left = 0;
			int top = 0;
			int right = 0;
			int bottom = 0;
			for (const PathStep& step : fData.flightPaths[kPathLast]) {
				x += step.dx;
				y += step.dy;
				left = std::min(left, x);
				right = std::max(right, x);
				top = std::min(top, y);
				bottom = std::max(bottom, y);
			}
			fShip = kSpriteShipLeft;
			fViewX = fViewY = 0;
			_Limit();
			fShipX = fViewX + (kViewWidth - kTilePixels - left - right) / 2;
			fShipY = fViewY + (kViewHeight - 3 * kTilePixels - top - bottom)
				/ 2;
			fSounds.PlaySound(kSoundKeensLeft);
			if (fText < fData.endingTexts.size())
				_NextText();
			break;
		}
		default:
			break;
	}
}


void
Ending::_NextText()
{
	fLines.clear();
	if (fText < fData.endingTexts.size())
		fLines = wrap_text(fData.endingTexts[fText++], kTextWidth);
	fLetters = 0;
	fTypeTime = 0;
	fReadTime = 0;
	if (fScene == kAtHome && kTextSwitchesLight) {
		fLight = !fLight;
		fSounds.PlaySound(kSoundClick);
	}
}


void
Ending::Update(bool key, int ticks)
{
	fTicks += ticks;
	fRefreshes += ticks * kRefreshesPerTick;
	const int refreshes = (int)fRefreshes;
	fRefreshes -= refreshes;
	fTime += refreshes;
	fUpdates++;

	switch (fScene) {
		case kAtShip:
			if (fLines.empty()) {
				if (key || fTime >= kFirstTextAfter)
					_NextText();
				if (fTime >= kFirstTextAfter && fLines.empty())
					_Start(kArriving);
			} else if (_Type(key, refreshes))
				_Start(kArriving);
			break;
		case kArriving:
			if (_FollowPath(kPathArrive, refreshes))
				_Start(kCrossing);
			break;
		case kCrossing:
			_Cross();
			break;
		case kSignEarth:
			if (fUpdates >= kSignUpdates)
				_Start(kFlyingLeft);
			break;
		case kFlyingLeft:
			fShipX -= 2;
			if (fUpdates >= kLeftUpdates)
				_Start(kSignMars);
			break;
		case kSignMars:
			if (fUpdates >= kSignUpdates)
				_Start(kFlyingRight);
			break;
		case kFlyingRight:
			if (_FollowPath(kPathLeave, refreshes))
				_Start(kAtHome);
			break;
		case kAtHome:
			if (!_Type(key, refreshes))
				break;
			if (fText + kTextsAtLastFlight < fData.endingTexts.size())
				_NextText();
			else
				_Start(kLastFlight);
			break;
		case kLastFlight:
		{
			const bool there = _FollowPath(kPathLast, refreshes);
			if (_Type(key, refreshes) && (there || key))
				_Start(kDone);
			break;
		}
		case kDone:
			break;
	}
	// The flight goes by at a key.
	if (kKeySkipsFlight && key && fTime > 0
		&& fScene >= kArriving && fScene <= kFlyingRight)
		_Start(kAtHome);
}


bool
Ending::_Type(bool key, int refreshes)
{
	int letters = 0;
	for (const std::string& line : fLines)
		letters += (int)line.size();
	if (fLetters < letters) {
		fTypeTime += refreshes;
		fLetters = key ? letters
			: std::min(letters, fTypeTime / kLetterTime);
		return false;
	}
	fReadTime += refreshes;
	return key || fReadTime >= kEndingReadTime;
}


bool
Ending::_FollowPath(int path, int refreshes)
{
	const FlightPath& steps = fData.flightPaths[path];
	fStepTime += refreshes;
	while (fStepTime >= kPathStepTime && fStep < steps.size()) {
		fStepTime -= kPathStepTime;
		fShipX += steps[fStep].dx;
		fShipY += steps[fStep].dy;
		fStep++;
	}
	return fStep == steps.size();
}


void
Ending::_Cross()
{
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
		if (down >= kCrossDown)
			_Start(kSignEarth);
	}
	_Limit();
}


void
Ending::_Limit()
{
	const Level& level = fData.flight;
	fViewX = std::max(kFlightFirstColumn * kTilePixels,
		std::min((level.width - 22) * kTilePixels, fViewX));
	fViewY = std::max(kFlightFirstRow * kTilePixels, std::min(level.height * kTilePixels
		- 2 * kTilePixels - kViewHeight, fViewY));
}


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
	} else if (fScene == kAtHome) {
		canvas.Draw(fData.finale, 0, 0);
		canvas.Draw(fData.pictures[fLight ? kPictureLightOn
			: kPictureLightOff], kLightX, 0);
	} else {
		draw_world(canvas, fData, fData.flight, fViewX, fViewY, fTicks,
			false);
		const int x = fShipX - fViewX;
		const int y = fShipY - fViewY;
		canvas.Draw(fData.sprites[fShip].picture, x, y);
		if (fScene == kSignEarth || fScene == kSignMars) {
			canvas.Draw(fData.sprites[fScene == kSignEarth ? kSpriteSignEarth
				: kSpriteSignMars].picture, x + kSignRight, y - kSignUp);
		}
		draw_world(canvas, fData, fData.flight, fViewX, fViewY, fTicks,
			true);
	}
	_DrawText(canvas);
}


void
Ending::_DrawText(Canvas& canvas) const
{
	if (fLines.empty())
		return;
	const int height = (int)fLines.size() * 8 + 8;
	const int top = kViewHeight - height - 4;
	canvas.FillRect(4, top, kViewWidth - 8, height, text_background(fData));
	int left = fLetters;
	for (size_t i = 0; i < fLines.size() && left > 0; i++) {
		canvas.DrawText(fData, fLines[i].substr(0, left), 8,
			top + 4 + (int)i * 8);
		left -= (int)fLines[i].size();
	}
}
