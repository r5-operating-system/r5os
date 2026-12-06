/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from WordCraft crates/layout/src/math.rs and math/ at
 * 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT).
 * SPDX-SnippetEnd
 */
#ifndef WRITAN_EQUATION_LAYOUT_H
#define WRITAN_EQUATION_LAYOUT_H


// The layout of an equation (round 8): the tree of a BEquation as glyphs
// and rules, on the OpenType MATH model (script shifts, fraction and
// radical gaps, size variants and glyph assemblies for stretchy brackets,
// radicals and big operators, TeX spacing between atoms). The MATH table
// comes from HarfBuzz (hb-ot-math). Without a math font the layout uses
// fixed parts of the em. Portable C++ without the Be API, like TextLayout.
//
// Coordinates: x right from the equation's left edge, y up from its
// baseline, in points.

#include <stdint.h>

#include <string>
#include <vector>

#include "EquationEdit.h"
#include "FontFiles.h"


namespace Writan {


struct MathItem {
	enum {
		kGlyphs = 0,
		kRect,
		kLine
	};
	int32_t			kind;
	bool			screenOnly;		// placeholders and the empty-equation
									// prompt: not printed
	uint32_t		color;			// 0xRRGGBB

	// kGlyphs: glyph IDs of `face` at `size` with `faceBits`, each at
	// (x, y), y up.
	FontFace*		face;
	float			size;
	uint16_t		faceBits;
	std::vector<uint32_t> glyphs;
	std::vector<float> x;
	std::vector<float> y;

	// kRect: left, bottom edge, width, height. kLine: from (left, bottom)
	// to (right, top), `width` thick.
	float			left;
	float			bottom;
	float			width;
	float			height;
	float			right;
	float			top;
	float			lineWidth;
	bool			dotted;

	MathItem()
		:
		kind(kGlyphs), screenOnly(false), color(0), face(NULL), size(0),
		faceBits(0), left(0), bottom(0), width(0), height(0), right(0),
		top(0), lineWidth(0), dotted(false)
	{
	}

	void Shift(float dx, float dy);
};


// A caret position inside an equation: where it is drawn (x, the baseline
// y) and how far the caret reaches above (`ascent`) and below (`descent`).
struct MathSlot {
	BDocumentKit::EquationTree::Path path;
	size_t			offset;
	float			x;
	float			y;
	float			ascent;
	float			descent;
};


struct MathLayout {
	float			width;
	float			ascent;
	float			descent;
	std::vector<MathItem> items;
	std::vector<MathSlot> slots;

	MathLayout() : width(0), ascent(0), descent(0) {}

	// Where the caret at (path, offset) is drawn; NULL without slots.
	const MathSlot*	Slot(const BDocumentKit::EquationTree::Path& path,
						size_t offset) const;
	// The caret position nearest to (x, y), y up from the baseline.
	const MathSlot*	Hit(float x, float y) const;
};


// Lays out `nodes` set at `size` points in `color`, as an inline equation
// (`display`: big operators, limits above and below). `textFamily` sets
// normal text; `hint` is shown (screen only) when the equation is empty.
MathLayout	LayoutEquation(const BDocumentKit::EquationTree::Arg& nodes,
				FontFiles& fonts, const std::string& textFamily, float size,
				uint32_t color, bool display, const std::string& hint);

// The face equations are set in: Cambria Math when installed, else the
// first installed open math font (Noto Sans Math in R5). NULL without one.
FontFace*	MathFace(FontFiles& fonts);


}	// namespace Writan


#endif	// WRITAN_EQUATION_LAYOUT_H
