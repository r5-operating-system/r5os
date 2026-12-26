/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A long text of the game (the story, the help, the last text) as a page
 * that scrolls.
 */
#ifndef REDROCKS_TEXT_READER_H
#define REDROCKS_TEXT_READER_H


#include <string>
#include <vector>

#include "Canvas.h"


// Lays the text of a file out in lines of 38 letters.
std::vector<std::string> lay_out_text(const Bytes& text);


class TextReader {
public:
							TextReader();

			void			SetText(const Bytes& text);
			bool			IsOpen() const { return fOpen; }
			void			Close() { fOpen = false; }

			// By lines, down when positive. False when it was already
			// at that end.
			bool			ScrollBy(int lines);
			int				PageLines() const { return kVisibleLines - 1; }
			int				CountLines() const { return (int)fLines.size(); }
			int				FirstLine() const { return fFirst; }

			void			Draw(Canvas& canvas, const GameData& data) const;

	static	const int		kVisibleLines = 21;

private:
			std::vector<std::string> fLines;
			int				fFirst;
			bool			fOpen;
};


#endif	// REDROCKS_TEXT_READER_H
