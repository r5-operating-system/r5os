/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The long texts of the game.
 */


#include "TextReader.h"

#include <algorithm>


namespace {


const size_t kLineLength = 38;
const size_t kMostLines = 200;
const uint8_t kTextEnd = 0x1a;
const uint8_t kForcedLine = 0x1f;
const uint8_t kHighlight = 128;

const int kBackgroundColumn = 42;
	// of the title world, behind the text
const int kTextTop = 16;


// Puts words in lines.
class Lines {
public:
	void Letter(uint8_t letter)
	{
		fWord += (char)letter;
		if (fWord.size() == kLineLength)
			_EndWord();
	}

	void Space(uint8_t space)
	{
		_EndWord();
		if (!fLine.empty() && fLine.size() < kLineLength)
			fLine += (char)space;
	}

	// Ends the line that is being made, also when it is empty.
	void Break()
	{
		_EndWord();
		_NextLine();
	}

	bool HasLine() const { return !fLine.empty() || !fWord.empty(); }
	std::vector<std::string>& List() { return fList; }

private:
	void _EndWord()
	{
		if (!fWord.empty()) {
			if (fLine.size() + fWord.size() > kLineLength)
				_NextLine();
			fLine += fWord;
			fWord.clear();
		}
	}

	void _NextLine()
	{
		if (fList.size() < kMostLines)
			fList.push_back(fLine);
		fLine.clear();
	}

	std::vector<std::string>	fList;
	std::string					fLine;
	std::string					fWord;
};


}	// namespace


std::vector<std::string>
lay_out_text(const Bytes& text)
{
	Lines lines;
	bool lineStart = true;
	bool highlight = false;
	for (const uint8_t character : text) {
		if (character == kTextEnd)
			break;
		switch (character) {
			case '\r':
				break;
			case '\n':
				if (lineStart) {
					// An empty line: a new paragraph, with room above it.
					if (lines.HasLine())
						lines.Break();
					lines.Break();
				} else
					lines.Space(' ');
				lineStart = true;
				highlight = false;
				break;
			case kForcedLine:
				lines.Break();
				break;
			case '~':
				if (lineStart) {
					highlight = true;
					lineStart = false;
					break;
				}
				lines.Letter(character);
				break;
			case ' ':
			case '\t':
				lines.Space(highlight ? ' ' | kHighlight : ' ');
				break;
			default:
				lines.Letter(highlight ? character | kHighlight : character);
				lineStart = false;
				break;
		}
	}
	if (lines.HasLine())
		lines.Break();
	return lines.List();
}


// #pragma mark -


TextReader::TextReader()
	:
	fFirst(0),
	fOpen(false)
{
}


void
TextReader::SetText(const Bytes& text)
{
	fLines = lay_out_text(text);
	fFirst = 0;
	fOpen = true;
}


bool
TextReader::ScrollBy(int lines)
{
	const int last = std::max(0, CountLines() - kVisibleLines);
	const int first = std::max(0, std::min(last, fFirst + lines));
	if (first == fFirst)
		return false;
	fFirst = first;
	return true;
}


void
TextReader::Draw(Canvas& canvas, const GameData& data) const
{
	const int view = kBackgroundColumn * kTilePixels;
	canvas.Fill(kColourBlack);
	draw_world(canvas, data, data.titleWorld, view, 2 * kTilePixels, 0,
		false);
	const int left = (kViewWidth - (int)kLineLength * 8) / 2;
	canvas.FillRect(left - 4, kTextTop - 4, (int)kLineLength * 8 + 8,
		kVisibleLines * 8 + 8, text_background(data));
	for (int i = 0; i < kVisibleLines && fFirst + i < CountLines(); i++)
		canvas.DrawText(data, fLines[fFirst + i], left, kTextTop + i * 8);
}
