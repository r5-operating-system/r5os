/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Lights Off: its input.
 */


#include "LightsView.h"

#include <Application.h>

#include <math.h>

#include <algorithm>

#include <Themes.h>


namespace {


const bigtime_t kCardAfterParty = 1100000;
const bigtime_t kCardAfterMove = 450000;


}	// namespace


LightsListener::~LightsListener()
{
}


LightsView::LightsView(LightsListener* listener)
	:
	GlassBoardView("lights", "Lights Off"),
	fListener(listener),
	fSide(5),
	fCursor(0),
	fCursorShown(false),
	fLastPressed(0)
{
}


LightsView::~LightsView()
{
	// The render thread must not build this scene while it goes.
	StopAndJoin();
}


void
LightsView::ShowGame(const LightGame& game, bool opening)
{
	if (game.Side() != fSide) {
		fSide = game.Side();
		fCursor = 0;
	}
	LockScene();
	if (opening)
		fScene.Card().Clear();
	fScene.SetLights(fSide, game.Lights(), opening, system_time());
	fScene.SetCursor(fCursorShown ? fCursor : -1);
	UnlockScene();
	WakeScene();
}


void
LightsView::Pressed(int32 index)
{
	fLastPressed = index;
	LockScene();
	fScene.SetPressed(index, system_time());
	UnlockScene();
	WakeScene();
}


void
LightsView::ShowCard(const char* title, const char* text,
	const char* action, bool party)
{
	const bigtime_t now = system_time();
	LockScene();
	if (party)
		fScene.StartParty(fLastPressed, now);
	fScene.Card().Set(title, text, action,
		now + (party ? kCardAfterParty : kCardAfterMove));
	UnlockScene();
	WakeScene();
}


void
LightsView::HideCard()
{
	LockScene();
	fScene.Card().Clear();
	UnlockScene();
	WakeScene();
}


void
LightsView::Fade(bool out)
{
	LockScene();
	fScene.Fade(out, system_time());
	UnlockScene();
	WakeScene();
}


void
LightsView::_ShowCursor(bool show)
{
	fCursorShown = show;
	LockScene();
	fScene.SetCursor(show ? fCursor : -1);
	UnlockScene();
	WakeScene();
}


void
LightsView::MoveCursor(int32 dx, int32 dy)
{
	// The first push only shows the ring where it is.
	if (fCursorShown) {
		const int32 x = std::max((int32)0,
			std::min(fSide - 1, fCursor % fSide + dx));
		const int32 y = std::max((int32)0,
			std::min(fSide - 1, fCursor / fSide + dy));
		fCursor = y * fSide + x;
	}
	_ShowCursor(true);
}


void
LightsView::PressCursor()
{
	if (_ChooseCard())
		return;
	if (!fCursorShown) {
		_ShowCursor(true);
		return;
	}
	fListener->LightPressed(fCursor);
}


bool
LightsView::_ChooseCard()
{
	LockScene();
	const bool card = fScene.Card().IsSet();
	const bool shown = fScene.Card().IsShown(system_time());
	UnlockScene();
	if (shown)
		fListener->CardChosen();
	return card;
}


void
LightsView::AttachedToWindow()
{
	GlassBoardView::AttachedToWindow();
	MakeFocus(true);
}


void
LightsView::MouseDown(BPoint where)
{
	MakeFocus(true);
	if (_ChooseCard())
		return;
	LockScene();
	const int32 light = fScene.LightAt(where.x, where.y);
	UnlockScene();
	if (light < 0)
		return;
	fCursor = light;
	if (fCursorShown)
		_ShowCursor(false);
	fListener->LightPressed(light);
}


void
LightsView::KeyDown(const char* bytes, int32 numBytes)
{
	switch (bytes[0]) {
		case B_UP_ARROW:
			be_app->ObscureCursor();
			MoveCursor(0, -1);
			return;
		case B_DOWN_ARROW:
			be_app->ObscureCursor();
			MoveCursor(0, 1);
			return;
		case B_LEFT_ARROW:
			be_app->ObscureCursor();
			MoveCursor(-1, 0);
			return;
		case B_RIGHT_ARROW:
			be_app->ObscureCursor();
			MoveCursor(1, 0);
			return;
		case B_SPACE:
		case B_ENTER:
			be_app->ObscureCursor();
			PressCursor();
			return;
		case B_BACKSPACE:
			fListener->GoThroughMoves(kOneBack);
			return;
		case B_HOME:
			fListener->GoThroughMoves(kToStart);
			return;
		case B_END:
			fListener->GoThroughMoves(kToEnd);
			return;
	}
	GlassBoardView::KeyDown(bytes, numBytes);
}


// #pragma mark - the scene


SceneState
LightsView::BuildScene(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	return fScene.Build(now, atlas, quads);
}


void
LightsView::SceneSizeChanged(float width, float height)
{
	fScene.SetSize(width, height);
}


void
LightsView::SceneColorsChanged(bool dark, rgb_color /*panel*/)
{
	fScene.SetLook(dark, BAppearanceKit::theme_corner_radius(
			BAppearanceKit::B_THEME_CORNER_CARD),
		BAppearanceKit::theme_corner_radius(
			BAppearanceKit::B_THEME_CORNER_CONTROL));
}


// #pragma mark - layout


BSize
LightsView::MinSize()
{
	const float side = roundf(be_plain_font->Size() / 12 * 260) - 1;
	return BSize(side, side);
}


BSize
LightsView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


BSize
LightsView::PreferredSize()
{
	const float side = roundf(be_plain_font->Size() / 12 * 400) - 1;
	return BSize(side, side);
}


bool
LightsView::HasHeightForWidth()
{
	return true;
}


void
LightsView::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	// The field is square.
	if (min != NULL)
		*min = width;
	if (max != NULL)
		*max = width;
	if (preferred != NULL)
		*preferred = width;
}
