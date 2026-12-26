/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card over the field when a game is over.
 */


#include "GameCard.h"

#include <InterfaceDefs.h>

#include <math.h>

#include <algorithm>

#include <Atlas.h>


using namespace GlassTiles;


static const bigtime_t kCardTime = 200000;


// `font`, smaller when `text` would be wider than `width`.
BFont
fitting_font(BFont font, const char* text, float width)
{
	const float needed = font.StringWidth(text);
	if (needed > width && needed > 0)
		font.SetSize(std::max(6.0f, floorf(font.Size() * width / needed)));
	return font;
}


GameCard::GameCard()
	:
	fStart(0),
	fDark(false),
	fCardCorner(0),
	fButtonCorner(0)
{
}


void
GameCard::SetLook(bool dark, float cardCorner, float buttonCorner)
{
	fDark = dark;
	fCardCorner = cardCorner;
	fButtonCorner = buttonCorner;
}


void
GameCard::Set(const char* title, const char* text, const char* action,
	bigtime_t start)
{
	fTitle = title;
	fText = text;
	fAction = action;
	fStart = start;
}


bool
GameCard::Add(BRect board, bigtime_t now, float alpha, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& state) const
{
	if (fStart == 0 || alpha <= 0)
		return true;
	if (now < fStart + kCardTime)
		state = kSceneMoving;
	const float shown = ease_out(progress(now, fStart, kCardTime));
	return now < fStart || shown <= 0
		|| _Add(board, shown * alpha, atlas, quads);
}


bool
GameCard::_Add(BRect board, float alpha, Atlas& atlas,
	std::vector<Quad>& quads) const
{
	const float unit = be_plain_font->Size() / 12;
	const float centreX = roundf((board.left + board.right) / 2);
	const float width = std::min(roundf(300 * unit),
		floorf(board.Width() * 0.92f));
	const float room = width - 32 * unit;

	BFont title(be_bold_font);
	title.SetSize(roundf(22 * unit));
	title = fitting_font(title, fTitle, room);
	const BFont text = fitting_font(*be_plain_font, fText, room);
	const BFont action = fitting_font(*be_bold_font, fAction,
		room - 32 * unit);

	const rgb_color ink = fDark ? make_color(0xea, 0xf0, 0xf7)
		: make_color(0x1c, 0x24, 0x30);
	const rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	const rgb_color onAccent = accent.IsDark() ? kWhite : kDarkSlate;
	const BRect titleSource = atlas.Text(fTitle, title, ink);
	const BRect textSource = atlas.Text(fText, text, ink);
	const BRect actionSource = atlas.Text(fAction, action, onAccent);
	if (!titleSource.IsValid() || !textSource.IsValid()
		|| !actionSource.IsValid())
		return false;
	const BSize titleSize = atlas.SizeOf(titleSource);
	const BSize textSize = atlas.SizeOf(textSource);
	const BSize actionSize = atlas.SizeOf(actionSource);

	const float padding = roundf(16 * unit);
	const float spacing = roundf(6 * unit);
	const float buttonHeight = roundf(actionSize.height + 12 * unit);
	const float height = 2 * padding + titleSize.height + spacing
		+ textSize.height + 2 * spacing + buttonHeight;
	BRect card(0, 0, width, roundf(height));
	card.OffsetTo(roundf(centreX - width / 2),
		roundf((board.top + board.bottom - height) / 2));

	quads.push_back(make_quad(kQuadShadow, card.OffsetByCopy(0, 3),
		kDarkSlate, 0.5f * alpha, fCardCorner, 10));
	quads.push_back(make_quad(kQuadFill, card,
		fDark ? make_color(0x2c, 0x32, 0x3e) : make_color(0xf7, 0xf8, 0xfa),
		0.96f * alpha, fCardCorner));

	float top = card.top + padding;
	quads.push_back(image_quad(atlas, titleSource, centreX,
		top + titleSize.height / 2, 1, alpha));
	top += titleSize.height + spacing;
	quads.push_back(image_quad(atlas, textSource, centreX,
		top + textSize.height / 2, 1, alpha));
	top += textSize.height + 2 * spacing;
	const float buttonWidth = roundf(actionSize.width + 32 * unit);
	BRect button(0, 0, buttonWidth, buttonHeight);
	button.OffsetTo(roundf(centreX - buttonWidth / 2), roundf(top));
	quads.push_back(make_quad(kQuadFill, button, accent, alpha,
		fButtonCorner));
	quads.push_back(image_quad(atlas, actionSource, centreX,
		(button.top + button.bottom) / 2, 1, alpha));
	return true;
}
