/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_TEXT_LAYOUT_H
#define WRITAN_TEXT_LAYOUT_H


// The lines of one paragraph: shaping with HarfBuzz, line breaks (UAX #14),
// bidirectional order (UAX #9), and characters and words (UAX #29) with
// ICU. Portable C++ without the Be API, so the layout test runs on the
// build host too. Lengths are in points; offsets are bytes of the UTF-8
// paragraph text.

#include <stdint.h>

#include <string>
#include <vector>

#include <hb.h>

#include "FontFiles.h"


namespace Writan {


enum {
	kAlignLeft		= 0,	// the start of the line in a right-to-left
	kAlignCenter	= 1,	// paragraph is its right side
	kAlignRight		= 2,
	kAlignJustify	= 3
};


struct LayoutRun {
	int32_t			start;			// bytes
	int32_t			end;
	std::string		family;
	uint16_t		face;			// kBoldFace, kItalicFace, ...
	float			size;			// points
	std::string		language;		// BCP 47, "" for none
	float			spacing;		// extra points after each character
	float			position;		// points above the baseline
	// An inline object (round 8: an equation): the run is one U+FFFC that
	// takes `objectWidth` and reaches `objectAscent` above the baseline and
	// `objectDescent` below it. Its glyph is not drawn: the caller draws
	// the object at the glyph run's left.
	bool			object;
	float			objectWidth;
	float			objectAscent;
	float			objectDescent;

					LayoutRun()
						:
						start(0),
						end(0),
						face(0),
						size(0),
						spacing(0),
						position(0),
						object(false),
						objectWidth(0),
						objectAscent(0),
						objectDescent(0)
					{
					}
};


// kind matches BDocumentKit::tab_stop_kind: 0 left, 1 center, 2 right,
// 3 decimal. Kept as an int so this header stays free of the Be API.
struct LayoutTab {
	float			position;
	int32_t			kind;

					LayoutTab()
						:
						position(0),
						kind(0)
					{
					}

					LayoutTab(float at, int32_t stopKind = 0)
						:
						position(at),
						kind(stopKind)
					{
					}
};


// Room a floating picture takes beside the text (round 7): from `top` to
// `bottom` (points from the paragraph's top), from `left` to `right`
// (points from the column's left). A line that meets it runs on the side
// with more room; a line with too little room on both moves below it.
struct LayoutExclusion {
	float			top;
	float			bottom;
	float			left;
	float			right;
};


struct ParagraphInput {
	std::string		text;			// UTF-8, without a line end; U+2028
									// breaks the line
	std::vector<LayoutRun> runs;	// cover the text, in order
	float			width;			// of the text column
	float			leftIndent;
	float			rightIndent;
	float			firstIndent;	// relative to the start indent
	int32_t			alignment;
	float			lineSpacing;	// a multiple of the font's line
	std::vector<LayoutTab> tabs;	// positions from the column's left
	float			defaultTab;		// every so many points after them
	std::vector<int32_t> hyphens;	// where a word may be broken with a
									// hyphen (bytes, ascending)
	bool			rightToLeft;	// the paragraph's direction is set;
									// else its first strong letter's
	std::vector<LayoutExclusion> exclusions;

	ParagraphInput()
		:
		width(400), leftIndent(0), rightIndent(0), firstIndent(0),
		alignment(kAlignLeft), lineSpacing(1.0f), defaultTab(36),
		rightToLeft(false)
	{
	}
};


// Glyphs of one font and direction on a line, in visual order.
struct GlyphRun {
	FontFace*		face;
	FontRef			font;			// check of round 8, 2.17: held
	float			size;
	uint16_t		faceBits;
	int32_t			runIndex;		// in ParagraphInput::runs
	bool			rtl;
	bool			simple;			// one glyph for each character, no
									// offsets: can be drawn as text
	int32_t			start;			// bytes it covers
	int32_t			end;
	std::vector<uint32_t> glyphs;
	std::vector<int32_t> clusters;	// byte offset of each glyph
	std::vector<float> x;			// pen position, from the column's left
	std::vector<float> y;			// offset from the baseline (up is +)
	std::vector<float> advances;
	float			left;
	float			right;
};


struct LayoutLine {
	int32_t			start;			// bytes
	int32_t			end;			// after the last, a break included
	float			top;			// from the paragraph's top
	float			ascent;
	float			descent;
	float			height;			// line spacing included
	float			baseline;		// from the paragraph's top
	float			left;			// of the text, after alignment
	float			right;			// the hyphen included
	std::vector<GlyphRun> runs;
	// A word broken at the end of the line: the hyphen after the last
	// run, a glyph of that run's font.
	bool			hyphen;
	uint32_t		hyphenGlyph;
	float			hyphenX;
};


struct CaretStop {
	int32_t			start;			// the cluster's bytes
	int32_t			end;
	float			left;
	float			right;
	bool			rtl;
};


struct LayoutRect {
	float			left;
	float			top;
	float			right;
	float			bottom;
};


class ParagraphLayout {
public:
								ParagraphLayout();
								~ParagraphLayout();

			void				Layout(const ParagraphInput& input,
									FontFiles& fonts);

			const ParagraphInput& Input() const { return fInput; }
			bool				IsRightToLeft() const { return fRtl; }
			int32_t				CountLines() const
									{ return (int32_t)fLines.size(); }
			const LayoutLine&	LineAt(int32_t index) const
									{ return fLines[index]; }
			float				Height() const { return fHeight; }

			// The line that shows `offset`; the end of a line belongs to the
			// next one unless it is the last.
			int32_t				LineFor(int32_t offset) const;
			// The caret's x on its line.
			float				CaretX(int32_t offset) const;
			// The offset nearest to x on `line`.
			int32_t				OffsetAt(int32_t line, float x) const;
			// The selection between two offsets, as rectangles.
			void				GetSelection(int32_t from, int32_t to,
									std::vector<LayoutRect>& rects) const;

			// Character (grapheme) and word boundaries, in logical order.
			int32_t				NextCharacter(int32_t offset) const;
			int32_t				PreviousCharacter(int32_t offset) const;
			int32_t				NextWord(int32_t offset) const;
			int32_t				PreviousWord(int32_t offset) const;
			void				WordAt(int32_t offset, int32_t* start,
									int32_t* end) const;
			// The first and last offset a caret may take on a line (before a
			// forced break).
			int32_t				LineStartOffset(int32_t line) const;
			int32_t				LineEndOffset(int32_t line) const;

private:
			struct Item;

			void				_Analyse(FontFiles& fonts);
			void				_Shape(FontFiles& fonts);
			float				_Width(int32_t from, int32_t to,
									float startX) const;
			void				_CacheTabSpans();
			void				_BreakLines();
			void				_Exclusions(float firstIndent);
			float				_HyphenAdvance(int32_t offset,
									uint32_t* glyph) const;
			int32_t				_HyphenPoint(int32_t lineStart,
									int32_t wordStart, int32_t wordEnd,
									float startX, float available) const;
			void				_BuildLine(int32_t start, int32_t end,
									bool last, bool hardBreak,
									bool hyphen = false);
			void				_CaretStops(const LayoutLine& line,
									std::vector<CaretStop>& stops) const;
			int32_t				_Utf16(int32_t byte) const;

			ParagraphInput		fInput;
			bool				fRtl;
			std::vector<int32_t> fByteToUtf16;	// size text + 1
			std::vector<int32_t> fUtf16ToByte;
			std::vector<uint8_t> fLevels;		// bidi level per byte
			std::vector<bool>	fGrapheme;		// boundary before byte
			std::vector<bool>	fWord;
			std::vector<int32_t> fBreaks;		// line break opportunities
			std::vector<bool>	fHardBreaks;
			std::vector<Item*>	fItems;
			std::vector<float>	fClusterAdvance;	// per byte, at a
													// cluster's first byte
			// Width from each tab to the next tab, and to the decimal mark,
			// filled once after shaping.
			std::vector<int32_t> fTabByte;
			std::vector<float>	fTabToNext;
			std::vector<float>	fTabToDecimal;
			std::vector<LayoutLine> fLines;
			float				fHeight;
			float				fLineLeft;		// room the exclusions take
			float				fLineRight;
			float				fLineSkip;
			void*				fBidi;			// UBiDi
			void*				fLineBidi;		// UBiDi of a line, reused
			std::vector<uint16_t> fUtf16;
};


}	// namespace Writan


#endif	// WRITAN_TEXT_LAYOUT_H
