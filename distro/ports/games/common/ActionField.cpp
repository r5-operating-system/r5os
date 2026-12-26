/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A field that plays by itself.
 */


#include "ActionField.h"

#include <InterfaceDefs.h>

#include <math.h>

#include <algorithm>

#include <Atlas.h>

#include "GameDrawing.h"


using namespace GameDrawing;
using namespace GlassTiles;


static const float kRestTime = 3;
	// seconds


ActionField::ActionField(const char* logName, float width, float height)
	:
	GameField(logName, width, height),
	fState(kReady),
	fLast(0),
	fOverFor(0)
{
}


void
ActionField::SetSigns(const char* ready, const char* readyNote,
	const char* paused, const char* pausedNote)
{
	fReady = ready;
	fReadyNote = readyNote;
	fPaused = paused;
	fPausedNote = pausedNote;
}


bool
ActionField::IsRunning()
{
	Change change(this);
	return fState == kRunning;
}


void
ActionField::Run()
{
	Change change(this);
	if (fState == kReady || fState == kPaused) {
		fState = kRunning;
		fLast = 0;
	}
}


void
ActionField::Pause()
{
	Change change(this);
	if (fState == kRunning)
		fState = kPaused;
}


void
ActionField::TogglePause()
{
	if (IsRunning())
		Pause();
	else
		Run();
}


void
ActionField::SetReady()
{
	fState = kReady;
}


void
ActionField::SetOver()
{
	fState = kOver;
	fOverFor = 0;
}


float
ActionField::Advance(bigtime_t now)
{
	if (fState != kRunning && fState != kOver)
		return 0;
	const float passed = fLast == 0 ? 0
		: std::max((bigtime_t)0, now - fLast) / 1000000.0f;
	fLast = now;
	if (fState == kOver) {
		// What still moves comes to rest a little later.
		fOverFor += passed;
		if (fOverFor > kRestTime)
			return 0;
	}
	return passed;
}


bool
ActionField::DrawSign(float alpha, Atlas& atlas, std::vector<Quad>& quads)
{
	if (fState != kReady && fState != kPaused)
		return true;
	const BString& text = fState == kReady ? fReady : fPaused;
	const BString& note = fState == kReady ? fReadyNote : fPausedNote;
	const float unit = Unit();
	const float most = Board().Width() - 40 * unit;
	BFont font(be_bold_font);
	font.SetSize(be_plain_font->Size() * 1.4f);
	font = fitting_font(font, text, most);
	const BFont small = fitting_font(*be_plain_font, note, most);
	const float width = std::max(font.StringWidth(text),
		small.StringWidth(note)) + 32 * unit;
	const float height = 58 * unit;
	// Below the middle, where the ship of Rockfall waits
	const BPoint middle((Board().left + Board().right) / 2,
		Board().top + 0.76f * Board().Height());
	quads.push_back(make_quad(kQuadGlass, centered(roundf(middle.x),
		roundf(middle.y), roundf(width), roundf(height)), kDarkSlate,
		0.88f * alpha, std::min(BoardCorner(), height / 2), 0.7f));
	return add_text(atlas, quads, text, font, kWhite,
			middle + BPoint(0, -10 * unit), alpha)
		&& add_text(atlas, quads, note, small, kWhite,
			middle + BPoint(0, 13 * unit), 0.8f * alpha);
}
