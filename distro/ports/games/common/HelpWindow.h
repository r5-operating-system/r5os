/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The help of a game: headings with a text under each.
 */
#ifndef HELP_WINDOW_H
#define HELP_WINDOW_H


#include <Window.h>


struct HelpText {
	const char*			title;
	const char*			text;
};


class HelpWindow : public BWindow {
public:
								// In the middle of `game`, the frame of the
								// game's window.
								HelpWindow(BRect game, const HelpText* texts,
									size_t count);
};


#endif	// HELP_WINDOW_H
