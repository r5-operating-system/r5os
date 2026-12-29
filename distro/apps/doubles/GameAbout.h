/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The About window of an R5 game, shared by Doubles and Sudoku: Haiku's
 * standard BAboutWindow with R5's credits, the R5 pebble and an "About
 * R5" button beside OK (docs/design/DOUBLES.md, "From R5"; docs/design/
 * SUDOKU.md, choice 4).
 */
#ifndef GAME_ABOUT_H
#define GAME_ABOUT_H


#include <SupportDefs.h>


class BAboutWindow;


// The "About R5" button sends this to be_app, which opens the Settings
// page with r5_settings_open_page("about").
static const uint32 kMsgGameAboutR5 = 'abr5';


// Makes the window, with the version (R5's version and build), the
// pebble and the "About R5" button; the caller adds the description, the
// copyrights and the licence, then shows it.
BAboutWindow*			make_game_about_window(const char* name,
							const char* signature, const char* aboutR5Label);


#endif	// GAME_ABOUT_H
