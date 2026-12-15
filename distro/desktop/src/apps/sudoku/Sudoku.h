/*
 * Copyright 2007, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef SUDOKU_H
#define SUDOKU_H

#include <Application.h>

class BMessage;
class SudokuWindow;

class Sudoku : public BApplication {
public:
	Sudoku();
	virtual ~Sudoku();

	virtual void ReadyToRun();

	virtual void RefsReceived(BMessage *message);
	virtual void MessageReceived(BMessage *message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void AboutRequested();
// SPDX-SnippetEnd

private:
	SudokuWindow* fWindow;
};

extern const char* kSignature;

#endif	// SUDOKU_H
