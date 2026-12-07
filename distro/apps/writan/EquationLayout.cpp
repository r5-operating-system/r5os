/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
 * SPDX-License-Identifier: MIT
 * Ported from WordCraft crates/layout/src/math.rs and math/ (bx.rs,
 * state.rs, glyphs.rs, nodes.rs, rows.rs, structs.rs) at
 * 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT). The MATH table is read
 * with HarfBuzz's hb-ot-math in place of WordCraft's own parser
 * (crates/fonts/src/math.rs). Display equations are laid out on one line:
 * WordCraft's line breaking and numbering of display equations are not
 * ported.
 * SPDX-SnippetEnd
 */


#include "EquationLayout.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include <hb-ot.h>
#include <unicode/uchar.h>


namespace Writan {


using namespace BDocumentKit::EquationTree;


namespace {


// The MATH constants of OpenType, in the table's order; HarfBuzz numbers
// them from 4 (hb_ot_math_constant_t).
enum C {
	kMathLeading = 0,
	kAxisHeight,
	kAccentBaseHeight,
	kFlattenedAccentBaseHeight,
	kSubscriptShiftDown,
	kSubscriptTopMax,
	kSubscriptBaselineDropMin,
	kSuperscriptShiftUp,
	kSuperscriptShiftUpCramped,
	kSuperscriptBottomMin,
	kSuperscriptBaselineDropMax,
	kSubSuperscriptGapMin,
	kSuperscriptBottomMaxWithSubscript,
	kSpaceAfterScript,
	kUpperLimitGapMin,
	kUpperLimitBaselineRiseMin,
	kLowerLimitGapMin,
	kLowerLimitBaselineDropMin,
	kStackTopShiftUp,
	kStackTopDisplayStyleShiftUp,
	kStackBottomShiftDown,
	kStackBottomDisplayStyleShiftDown,
	kStackGapMin,
	kStackDisplayStyleGapMin,
	kStretchStackTopShiftUp,
	kStretchStackBottomShiftDown,
	kStretchStackGapAboveMin,
	kStretchStackGapBelowMin,
	kFractionNumeratorShiftUp,
	kFractionNumeratorDisplayStyleShiftUp,
	kFractionDenominatorShiftDown,
	kFractionDenominatorDisplayStyleShiftDown,
	kFractionNumeratorGapMin,
	kFractionNumDisplayStyleGapMin,
	kFractionRuleThickness,
	kFractionDenominatorGapMin,
	kFractionDenomDisplayStyleGapMin,
	kSkewedFractionHorizontalGap,
	kSkewedFractionVerticalGap,
	kOverbarVerticalGap,
	kOverbarRuleThickness,
	kOverbarExtraAscender,
	kUnderbarVerticalGap,
	kUnderbarRuleThickness,
	kUnderbarExtraDescender,
	kRadicalVerticalGap,
	kRadicalDisplayStyleVerticalGap,
	kRadicalRuleThickness,
	kRadicalExtraAscender,
	kRadicalKernBeforeDegree,
	kRadicalKernAfterDegree,
	kConstantCount
};


// The constants as parts of the em when there is no MATH table.
const float kFallback[] = {
	0.15f, 0.25f, 0.45f, 0.66f, 0.2f, 0.36f, 0.05f, 0.36f, 0.29f, 0.11f,
	0.25f, 0.2f, 0.36f, 0.05f, 0.1f, 0.2f, 0.1f, 0.6f, 0.44f, 0.68f, 0.34f,
	0.69f, 0.12f, 0.28f, 0.2f, 0.6f, 0.1f, 0.1f, 0.39f, 0.68f, 0.34f, 0.69f,
	0.04f, 0.12f, 0.05f, 0.04f, 0.12f, 0.35f, 0.1f, 0.15f, 0.05f, 0.05f,
	0.15f, 0.05f, 0.05f, 0.05f, 0.15f, 0.05f, 0.05f, 0.28f, -0.55f
};
static_assert(sizeof(kFallback) / sizeof(kFallback[0]) == kConstantCount,
	"a fallback for each constant");


const size_t kMaxLayoutNodes = 200000;
const uint32_t kPlaceholderColor = 0x606060;
const uint32_t kHintColor = 0x808080;


// TeX atom classes, as EquationTree::Class.
enum {
	kOrd = 0,
	kOp,
	kBin,
	kRel,
	kOpen,
	kClose,
	kPunct,
	kInner
};


// Space between atoms in mu (1/18 em), TeX's table; negative: only
// outside scripts.
const int8_t kSpacing[8][8] = {
	// Ord Op Bin Rel Open Close Punct Inner
	{ 0, 3, -4, -5, 0, 0, 0, -3 },		// Ord
	{ 3, 3, 0, -5, 0, 0, 0, -3 },		// Op
	{ -4, -4, 0, 0, -4, 0, 0, -4 },		// Bin
	{ -5, -5, 0, 0, -5, 0, 0, -5 },		// Rel
	{ 0, 0, 0, 0, 0, 0, 0, 0 },			// Open
	{ 0, 3, -4, -5, 0, 0, 0, -3 },		// Close
	{ -3, -3, 0, -3, -3, -3, -3, -3 },	// Punct
	{ -3, 3, -4, -5, -3, 0, -3, -3 }	// Inner
};


// Layout style: script level (0 text, 1 script, 2 script-script), display
// or inline, cramped (superscripts lower: in radicals, denominators,
// subscripts), letters upright (function names).
struct St {
	int		level;
	bool	display;
	bool	cramped;
	bool	upright;

	St Script() const
	{
		St s = *this;
		s.level = std::min(level + 1, 2);
		s.display = false;
		return s;
	}
	St Cramp() const
	{
		St s = *this;
		s.cramped = true;
		return s;
	}
	St Frac() const
	{
		if (display) {
			St s = *this;
			s.display = false;
			return s;
		}
		return Script();
	}
	St Upright(bool upright) const
	{
		St s = *this;
		s.upright = upright;
		return s;
	}
};


float
spacing_mu(int left, int right, St st)
{
	int v = kSpacing[left & 7][right & 7];
	if (v < 0 && st.level > 0)
		return 0;
	return (float)abs(v);
}


// A box being built.
struct Bx {
	float		w = 0;
	float		a = 0;
	float		d = 0;
	std::vector<MathItem> items;
	float		ic = 0;			// italic correction after the box
	int			first = kOrd;
	int			last = kOrd;
	// The box is one glyph: its face, glyph and top accent attachment.
	bool		isGlyph = false;
	FontFace*	glyphFace = NULL;
	uint32_t	glyph = 0;
	float		attach = 0;
	bool		transparent = false;	// no part in spacing (spaces)
	std::vector<MathSlot> slots;
	std::vector<float> cuts;	// x of each character boundary

	Bx& Class(int c)
	{
		first = last = c;
		return *this;
	}

	// Draws `o` at (dx, dy) in this box; the width is the caller's.
	void Put(Bx o, float dx, float dy)
	{
		a = std::max(a, o.a + dy);
		d = std::max(d, o.d - dy);
		for (MathItem& item : o.items) {
			item.Shift(dx, dy);
			items.push_back(std::move(item));
		}
		for (MathSlot& slot : o.slots) {
			slot.x += dx;
			slot.y += dy;
			slots.push_back(std::move(slot));
		}
	}

	void AddSlot(const Path& path, size_t offset, float x)
	{
		MathSlot slot;
		slot.path = path;
		slot.offset = offset;
		slot.x = x;
		slot.y = slot.ascent = slot.descent = 0;
		slots.push_back(slot);
	}

	void Rect(float x, float y, float width, float height, uint32_t color)
	{
		if (!(width > 0 && height > 0))
			return;
		MathItem item;
		item.kind = MathItem::kRect;
		item.left = x;
		item.bottom = y;
		item.width = width;
		item.height = height;
		item.color = color;
		items.push_back(item);
		a = std::max(a, y + height);
		d = std::max(d, -y);
	}

	void Line(float x0, float y0, float x1, float y1, float width,
		uint32_t color, bool dotted, bool screenOnly)
	{
		MathItem item;
		item.kind = MathItem::kLine;
		item.left = x0;
		item.bottom = y0;
		item.right = x1;
		item.top = y1;
		item.lineWidth = width;
		item.color = color;
		item.dotted = dotted;
		item.screenOnly = screenOnly;
		items.push_back(item);
	}
};


// The caret slots of argument `path` in `b` get the argument's height.
void
finalize(Bx& b, const Path& path, float em)
{
	float a = std::max(b.a, em * 0.72f);
	float d = std::max(b.d, em * 0.22f);
	for (MathSlot& slot : b.slots) {
		if (slot.path == path && slot.ascent <= 0 && slot.descent <= 0) {
			slot.ascent = a - slot.y;
			slot.descent = d + slot.y;
		}
	}
}


// Each atom's classes (first, last) in context: a binary operator where
// TeX makes it ordinary (a unary minus) becomes ordinary.
std::vector<std::pair<int, int> >
classes(const std::vector<Bx>& atoms)
{
	std::vector<std::pair<int, int> > cls;
	std::vector<size_t> solid;
	for (size_t i = 0; i < atoms.size(); i++) {
		cls.push_back(std::make_pair(atoms[i].first, atoms[i].last));
		if (!atoms[i].transparent)
			solid.push_back(i);
	}
	for (size_t k = 0; k < solid.size(); k++) {
		size_t i = solid[k];
		bool hasPrevious = k > 0;
		int previous = hasPrevious ? cls[solid[k - 1]].second : kOrd;
		bool hasNext = k + 1 < solid.size();
		int next = hasNext ? cls[solid[k + 1]].first : kOrd;
		std::pair<int, int>& c = cls[i];
		if (c.first == kBin && (!hasPrevious || previous == kBin
				|| previous == kOp || previous == kRel || previous == kOpen
				|| previous == kPunct)) {
			c.first = kOrd;
			if (c.second == kBin)
				c.second = kOrd;
		}
		if (c.second == kBin && (!hasNext || next == kRel || next == kClose
				|| next == kPunct)) {
			c.second = kOrd;
			if (c.first == kBin)
				c.first = kOrd;
		}
	}
	return cls;
}


// The space before each atom.
std::vector<float>
gaps_between(const std::vector<Bx>& atoms, St st, float em)
{
	std::vector<std::pair<int, int> > cls = classes(atoms);
	std::vector<size_t> solid;
	for (size_t i = 0; i < atoms.size(); i++) {
		if (!atoms[i].transparent)
			solid.push_back(i);
	}
	std::vector<float> gaps(atoms.size(), 0);
	for (size_t k = 1; k < solid.size(); k++) {
		size_t p = solid[k - 1];
		size_t i = solid[k];
		gaps[i] = spacing_mu(cls[p].second, cls[i].first, st) * em / 18;
	}
	return gaps;
}


// Atoms side by side with the space between them.
Bx
compose(std::vector<Bx> atoms, St st, float em)
{
	if (atoms.size() == 1)
		return std::move(atoms[0]);
	std::vector<float> gaps = gaps_between(atoms, st, em);
	int first = kOrd;
	int last = kOrd;
	for (const Bx& b : atoms) {
		if (!b.transparent) {
			first = b.first;
			break;
		}
	}
	for (size_t i = atoms.size(); i-- > 0;) {
		if (!atoms[i].transparent) {
			last = atoms[i].last;
			break;
		}
	}
	float ic = atoms.empty() ? 0 : atoms.back().ic;
	Bx out;
	float x = 0;
	for (size_t i = 0; i < atoms.size(); i++) {
		x += gaps[i];
		float w = atoms[i].w;
		out.Put(std::move(atoms[i]), x, 0);
		x += w;
	}
	out.w = x;
	out.first = first;
	out.last = last;
	out.ic = ic;
	return out;
}


// Boxes side by side, no space.
Bx
hcat(std::vector<Bx> parts)
{
	Bx out;
	if (!parts.empty()) {
		out.first = parts.front().first;
		out.last = parts.back().last;
	}
	float x = 0;
	for (Bx& b : parts) {
		float w = b.w;
		out.Put(std::move(b), x, 0);
		x += w;
	}
	out.w = x;
	return out;
}


bool
wide_accent(char32_t c)
{
	switch (c) {
		case 0x20D6: case 0x20D7: case 0x20E1: case 0x20D0: case 0x20D1:
		case 0x2190: case 0x2192: case 0x2194: case 0x23DC: case 0x23DD:
		case 0x23DE: case 0x23DF: case 0x23B4: case 0x23B5:
			return true;
	}
	return false;
}


struct Part {
	bool	align;		// an & alignment mark
	Bx		box;
};


struct Ctx {
	FontFiles&		fonts;
	FontFace*		face;		// the math face
	hb_font_t*		units;		// its MATH table; NULL without one
	float			upem;
	float			base;
	uint32_t		color;
	std::string		textFamily;
	size_t			nodes;
	Path			path;
	std::vector<size_t> nodeStack;

	Ctx(FontFiles& fonts)
		:
		fonts(fonts), face(NULL), units(NULL), upem(1000), base(12),
		color(0), nodes(0)
	{
	}

	// #pragma mark - glyphs.rs

	float Scale(int level) const
	{
		float s1 = 70;
		float s2 = 50;
		if (units != NULL) {
			s1 = hb_ot_math_get_constant(units,
				HB_OT_MATH_CONSTANT_SCRIPT_PERCENT_SCALE_DOWN);
			s2 = hb_ot_math_get_constant(units,
				HB_OT_MATH_CONSTANT_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN);
		}
		if (!(s1 >= 30 && s1 <= 100))
			s1 = 70;
		if (!(s2 >= 20 && s2 <= 100))
			s2 = 50;
		return level == 0 ? 1.0f : level == 1 ? s1 / 100 : s2 / 100;
	}

	float Size(St st) const { return base * Scale(st.level); }
	float Em(St st) const { return Size(st); }

	// A constant in points at the style's size.
	float K(C c, St st) const
	{
		float size = Size(st);
		if (units != NULL) {
			return hb_ot_math_get_constant(units,
				(hb_ot_math_constant_t)(c + 4)) * size / upem;
		}
		return kFallback[c] * size;
	}

	float Axis(St st) const { return K(kAxisHeight, st); }

	bool Covers(FontFace* f, char32_t c) const
	{
		return f != NULL && fonts.HasGlyph(f, c);
	}

	uint32_t GlyphFor(char32_t c) const
	{
		// Check of round 8, N31: FontFiles keeps the MATH fonts.
		hb_font_t* font = fonts.UnitsFont(face);
		hb_codepoint_t glyph = 0;
		if (font == NULL || !hb_font_get_nominal_glyph(font, c, &glyph))
			return 0;
		return glyph;
	}

	FontFace* FaceFor(char32_t c) const
	{
		if (Covers(face, c))
			return face;
		FontFace* fallback = fonts.Fallback(c, 0);
		return fallback != NULL ? fallback : face;
	}

	// A run of glyphs for `text`: a box with ink extents.
	Bx Glyphs(FontFace* glyphFace, const std::u32string& text, float size,
		int level, uint32_t glyphColor, uint16_t faceBits) const
	{
		Bx b;
		FontRef font = glyphFace != NULL
			? fonts.Font(glyphFace, size, faceBits) : FontRef();
		std::string utf8 = ToUTF8(text);
		if (font == NULL || utf8.empty()) {
			b.cuts.assign(text.size() + 1, 0);
			return b;
		}
		hb_buffer_t* buffer = hb_buffer_create();
		hb_buffer_add_utf8(buffer, utf8.c_str(), (int)utf8.size(), 0,
			(int)utf8.size());
		hb_buffer_guess_segment_properties(buffer);
		hb_buffer_set_direction(buffer, HB_DIRECTION_LTR);
		hb_feature_t feature;
		feature.tag = HB_TAG('s', 's', 't', 'y');
		feature.value = (uint32_t)level;
		feature.start = 0;
		feature.end = (unsigned int)-1;
		hb_shape(font, buffer, level > 0 ? &feature : NULL,
			level > 0 ? 1 : 0);
		unsigned int count = 0;
		hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
		hb_glyph_position_t* position
			= hb_buffer_get_glyph_positions(buffer, NULL);

		MathItem item;
		item.kind = MathItem::kGlyphs;
		item.face = glyphFace;
		item.size = size;
		item.faceBits = faceBits;
		item.color = glyphColor;
		float x = 0;
		for (unsigned int g = 0; g < count; g++) {
			float gx = x + position[g].x_offset / 64.0f;
			float gy = position[g].y_offset / 64.0f;
			hb_glyph_extents_t extents;
			if (hb_font_get_glyph_extents(font, info[g].codepoint, &extents)
				&& (extents.width != 0 || extents.height != 0)) {
				float top = extents.y_bearing / 64.0f;
				float bottom = (extents.y_bearing + extents.height) / 64.0f;
				b.a = std::max(b.a, top + gy);
				b.d = std::max(b.d, -bottom - gy);
			}
			item.glyphs.push_back(info[g].codepoint);
			item.x.push_back(gx);
			item.y.push_back(gy);
			x += position[g].x_advance / 64.0f;
		}
		b.w = x;

		// Character boundaries: where the first glyph of each character
		// starts.
		size_t j = 0;
		float gx = 0;
		size_t byte = 0;
		for (char32_t c : text) {
			while (j < count && info[j].cluster < byte) {
				gx += position[j].x_advance / 64.0f;
				j++;
			}
			b.cuts.push_back(j < count ? gx : x);
			byte += ToUTF8(c).size();
		}
		b.cuts.push_back(x);

		if (count > 0) {
			uint32_t last = info[count - 1].codepoint;
			if (glyphFace == face && units != NULL) {
				b.ic = hb_ot_math_get_glyph_italics_correction(units, last)
					* size / upem;
			}
			if (count == 1) {
				float attach = b.w / 2;
				hb_glyph_extents_t extents;
				if (glyphFace == face && units != NULL) {
					attach = hb_ot_math_get_glyph_top_accent_attachment(
						units, last) * size / upem;
				} else if (hb_font_get_glyph_extents(font, last, &extents)
					&& extents.width != 0) {
					attach = (extents.x_bearing + extents.width / 2.0f)
						/ 64.0f;
				}
				b.isGlyph = true;
				b.glyphFace = glyphFace;
				b.glyph = last;
				b.attach = attach;
			}
			b.items.push_back(item);
		}
		hb_buffer_destroy(buffer);
		return b;
	}

	// `c` in the math font, or in a fallback font when it lacks it.
	Bx CharGlyphs(char32_t c, float size, int level) const
	{
		return Glyphs(FaceFor(c), std::u32string(1, c), size, level, color,
			0);
	}

	// One glyph of the math face by ID (size variants, assembly parts).
	Bx GlyphId(uint32_t glyph, float size, uint32_t glyphColor) const
	{
		Bx b;
		FontRef font = face != NULL ? fonts.Font(face, size, 0) : FontRef();
		if (font == NULL)
			return b;
		b.w = hb_font_get_glyph_h_advance(font, glyph) / 64.0f;
		hb_glyph_extents_t extents;
		if (hb_font_get_glyph_extents(font, glyph, &extents)
			&& (extents.width != 0 || extents.height != 0)) {
			b.a = extents.y_bearing / 64.0f;
			b.d = -(extents.y_bearing + extents.height) / 64.0f;
		}
		if (units != NULL) {
			b.ic = hb_ot_math_get_glyph_italics_correction(units, glyph)
				* size / upem;
		}
		MathItem item;
		item.kind = MathItem::kGlyphs;
		item.face = face;
		item.size = size;
		item.color = glyphColor;
		item.glyphs.push_back(glyph);
		item.x.push_back(0);
		item.y.push_back(0);
		b.items.push_back(item);
		return b;
	}

	// A text atom with caret slots at its character boundaries (`k0`: the
	// unit offset of its first character).
	Bx TextAtom(FontFace* atomFace, const std::u32string& text, float size,
		int level, uint32_t atomColor, uint16_t faceBits, const Path& at,
		size_t k0) const
	{
		Bx b = Glyphs(atomFace, text, size, level, atomColor, faceBits);
		std::vector<float> cuts;
		cuts.swap(b.cuts);
		for (size_t j = 0; j < cuts.size(); j++)
			b.AddSlot(at, k0 + j, cuts[j]);
		return b;
	}

	// A vertical (or horizontal) size variant or assembly of `glyph` at
	// least `target` long; false without a MATH table or a construction.
	bool Stretch(uint32_t glyph, float target, float size, bool vertical,
		Bx& out) const
	{
		if (units == NULL || glyph == 0)
			return false;
		hb_direction_t direction = vertical
			? HB_DIRECTION_BTT : HB_DIRECTION_LTR;
		hb_ot_math_glyph_variant_t variants[256];
		unsigned int variantCount = 256;
		hb_ot_math_get_glyph_variants(units, glyph, direction, 0,
			&variantCount, variants);
		hb_ot_math_glyph_part_t parts[64];
		unsigned int partCount = 64;
		hb_position_t italics = 0;
		hb_ot_math_get_glyph_assembly(units, glyph, direction, 0, &partCount,
			parts, &italics);
		if (variantCount == 0 && partCount == 0)
			return false;

		// Check of round 8, N19: no division by a zero or NaN scale.
		if (!(upem > 0) || !(size > 0) || !std::isfinite(target))
			return false;
		float k = size / upem;
		float targetUnits = target / k;
		// The first variant big enough.
		for (unsigned int i = 0; i < variantCount; i++) {
			if (variants[i].advance >= targetUnits - 1) {
				out = GlyphId(variants[i].glyph, size, color);
				return true;
			}
		}
		if (partCount == 0) {
			out = GlyphId(variants[variantCount - 1].glyph, size, color);
			return true;
		}

		// An assembly: extenders repeated until the parts span the target.
		float overlap = hb_ot_math_get_min_connector_overlap(units,
			direction);
		float fixed = 0;
		float extender = 0;
		size_t fixedCount = 0;
		for (unsigned int i = 0; i < partCount; i++) {
			bool isExtender
				= (parts[i].flags & HB_OT_MATH_GLYPH_PART_FLAG_EXTENDER) != 0;
			if (isExtender)
				extender += parts[i].full_advance;
			else {
				fixed += parts[i].full_advance;
				fixedCount++;
			}
		}
		size_t extenderCount = partCount - fixedCount;
		size_t repeats = 0;
		if (extenderCount > 0) {
			while (repeats < 100) {
				size_t n = fixedCount + extenderCount * repeats;
				float length = fixed + extender * repeats
					- overlap * (n > 0 ? n - 1 : 0);
				if (length >= targetUnits)
					break;
				repeats++;
			}
		}
		std::vector<hb_ot_math_glyph_part_t> sequence;
		for (unsigned int i = 0; i < partCount; i++) {
			bool isExtender
				= (parts[i].flags & HB_OT_MATH_GLYPH_PART_FLAG_EXTENDER) != 0;
			size_t times = isExtender ? repeats : 1;
			for (size_t t = 0; t < times; t++)
				sequence.push_back(parts[i]);
		}
		if (sequence.empty())
			return false;
		size_t joints = sequence.size() - 1;
		float maxLength = -overlap * joints;
		for (const hb_ot_math_glyph_part_t& part : sequence)
			maxLength += part.full_advance;
		// The excess spread over the joints as more overlap.
		float excess = std::max(0.0f, maxLength - targetUnits);
		float per = joints > 0 ? excess / joints : 0;

		Bx b;
		MathItem item;
		item.kind = MathItem::kGlyphs;
		item.face = face;
		item.size = size;
		item.color = color;
		float position = 0;
		for (size_t i = 0; i < sequence.size(); i++) {
			const hb_ot_math_glyph_part_t& part = sequence[i];
			hb_glyph_extents_t extents;
			bool inked = hb_font_get_glyph_extents(units, part.glyph,
				&extents) && (extents.width != 0 || extents.height != 0);
			item.glyphs.push_back(part.glyph);
			if (vertical) {
				float y0 = inked
					? (float)(extents.y_bearing + extents.height) : 0;
				item.x.push_back(0);
				item.y.push_back((position - y0) * k);
				b.w = std::max(b.w,
					hb_font_get_glyph_h_advance(units, part.glyph) * k);
			} else {
				item.x.push_back(position * k);
				item.y.push_back(0);
				if (inked) {
					b.a = std::max(b.a, extents.y_bearing * k);
					b.d = std::max(b.d,
						-(extents.y_bearing + extents.height) * k);
				}
			}
			if (i + 1 < sequence.size()) {
				float room = std::max(overlap,
					(float)std::min(part.end_connector_length,
						sequence[i + 1].start_connector_length));
				position += part.full_advance
					- std::min(overlap + per, room);
			} else
				position += part.full_advance;
		}
		if (vertical) {
			b.a = position * k;
			b.d = 0;
		} else
			b.w = position * k;
		b.items.push_back(item);
		out = b;
		return true;
	}

	// A bracket or separator covering `a` and `d` around the axis (or the
	// content exactly with `exact`).
	Bx Delimiter(char32_t c, float a, float d, St st, bool grow,
		bool exact) const
	{
		float size = Size(st);
		float axis = Axis(st);
		Bx glyph = CharGlyphs(c, size, 0);
		glyph.isGlyph = false;
		if (!grow)
			return glyph;
		float target = exact ? a + d : 2 * std::max(a - axis, d + axis);
		// Small content keeps the plain glyph where it sits.
		if (glyph.a + glyph.d >= target - size * 0.02f)
			return glyph;
		Bx big;
		if (!Stretch(GlyphFor(c), target, size, true, big))
			return glyph;
		float dy = exact ? (a - d) / 2 - (big.a - big.d) / 2
			: axis - (big.a - big.d) / 2;
		Bx out;
		out.w = big.w;
		out.Put(std::move(big), 0, dy);
		return out;
	}

	// #pragma mark - nodes.rs

	Bx ArgBox(const Arg& arg, St st, size_t depth)
	{
		std::vector<std::pair<Bx, size_t> > atoms = Row(arg, st, depth, 0);
		float em = Em(st);
		std::vector<Bx> boxes;
		for (std::pair<Bx, size_t>& atom : atoms)
			boxes.push_back(std::move(atom.first));
		Bx b = compose(std::move(boxes), st, em);
		finalize(b, path, em);
		return b;
	}

	// Argument `c` of the node being laid out; an empty one shows a
	// placeholder.
	Bx Sub(size_t c, const Arg* arg, St st, size_t depth)
	{
		// Check of round 8, N18: an empty argument counts against the
		// node limit too, so a file of empty cells cannot grow without end.
		if (++nodes > kMaxLayoutNodes)
			return Bx();
		size_t me = nodeStack.empty() ? 0 : nodeStack.back();
		path.push_back(std::make_pair(me, c));
		Bx b = arg == NULL || arg->empty() ? Placeholder(st)
			: ArgBox(*arg, st, depth);
		path.pop_back();
		return b;
	}

	// The dotted box an empty argument shows on screen.
	Bx Placeholder(St st)
	{
		float em = Em(st);
		float w = em * 0.56f;
		float a = em * 0.7f;
		float d = em * 0.06f;
		float pad = em * 0.05f;
		Bx b;
		b.w = w + 2 * pad;
		b.a = a;
		b.d = d;
		float x0 = pad;
		float x1 = pad + w;
		float y0 = -d;
		float y1 = a;
		float width = std::max(em * 0.035f, 0.4f);
		b.Line(x0, y0, x1, y0, width, kPlaceholderColor, true, true);
		b.Line(x1, y0, x1, y1, width, kPlaceholderColor, true, true);
		b.Line(x1, y1, x0, y1, width, kPlaceholderColor, true, true);
		b.Line(x0, y1, x0, y0, width, kPlaceholderColor, true, true);
		b.AddSlot(path, 0, pad);
		finalize(b, path, em);
		return b;
	}

	// An empty equation: a grey prompt (screen only).
	Bx Hint(St st, const std::string& hint)
	{
		float size = Size(st);
		FontFace* textFace = fonts.Find(textFamily.c_str(), 0);
		if (textFace == NULL)
			textFace = face;
		Bx g = Glyphs(textFace, FromUTF8(hint), size, 0, kHintColor, 0);
		for (MathItem& item : g.items)
			item.screenOnly = true;
		g.isGlyph = false;
		g.cuts.clear();
		g.slots.clear();
		g.AddSlot(Path(), 0, 0);
		finalize(g, Path(), size);
		return g;
	}

	// The atoms of a row with their alignment segment (& starts the next).
	// `u0`: the unit offset of the row's first node.
	std::vector<std::pair<Bx, size_t> > Row(const Arg& arg, St st,
		size_t depth, size_t u0)
	{
		std::vector<std::pair<Bx, size_t> > out;
		if (depth > kMaxDepth)
			return out;
		size_t segment = 0;
		size_t u = u0;
		for (size_t i = 0; i < arg.size(); i++) {
			const Node& node = arg[i];
			if (++nodes > kMaxLayoutNodes)
				break;
			Path at = path;
			if (node.kind == kRun) {
				std::vector<Part> parts = RunAtoms(node.run, st, u, at);
				for (Part& part : parts) {
					if (part.align)
						segment++;
					out.push_back(std::make_pair(std::move(part.box),
						segment));
				}
				u += node.run.text.size();
			} else if (node.kind == kNary || node.kind == kFunction) {
				nodeStack.push_back(i);
				std::vector<Bx> atoms = OpAtoms(node, st, depth + 1);
				nodeStack.pop_back();
				if (!atoms.empty()) {
					atoms.front().AddSlot(at, u, 0);
					atoms.back().AddSlot(at, u + 1, atoms.back().w);
				}
				for (Bx& b : atoms)
					out.push_back(std::make_pair(std::move(b), segment));
				u++;
			} else {
				nodeStack.push_back(i);
				Bx b = NodeBox(node, st, depth + 1);
				nodeStack.pop_back();
				float w = b.w;
				b.AddSlot(at, u, 0);
				b.AddSlot(at, u + 1, w);
				out.push_back(std::make_pair(std::move(b), segment));
				u++;
			}
		}
		return out;
	}

	std::vector<Part> RunAtoms(const Run& run, St st, size_t u0,
		const Path& at) const
	{
		std::vector<Part> out;
		float runSize = run.size > 0 && run.size < 1639 ? run.size : base;
		float size = std::min(std::max(runSize, 1.0f), 1638.0f)
			* Scale(st.level);
		uint32_t runColor = run.hasColor ? run.color : color;
		if (run.normal) {
			// Normal text: the text font, upright unless asked.
			std::string family = run.font;
			if (family.empty() || strcasecmp(family.c_str(), "Cambria Math")
					== 0)
				family = textFamily;
			uint16_t bits = 0;
			if (run.style == kStyleBold || run.style == kStyleBoldItalic)
				bits |= kBoldFace;
			if (run.style == kStyleItalic || run.style == kStyleBoldItalic)
				bits |= kItalicFace;
			FontFace* textFace = fonts.Find(family.c_str(), bits);
			if (textFace == NULL)
				textFace = fonts.Find(textFamily.c_str(), bits);
			if (textFace == NULL && !run.text.empty())
				textFace = FaceFor(run.text[0]);
			Bx b = TextAtom(textFace, run.text, size, 0, runColor, bits, at,
				u0);
			b.isGlyph = false;
			b.Class(kOrd);
			out.push_back(Part { false, std::move(b) });
			return out;
		}

		// Characters mapped (math alphabets, operators) and split into
		// atoms by class.
		std::u32string current;
		size_t currentK0 = 0;
		FontFace* currentFace = NULL;
		bool slanted = false;
		auto flush = [&]() {
			if (current.empty())
				return;
			FontFace* f = currentFace != NULL ? currentFace : face;
			Bx b = TextAtom(f, current, size, st.level, runColor,
				slanted ? kItalicFace : 0, at, u0 + currentK0);
			b.Class(kOrd);
			out.push_back(Part { false, std::move(b) });
			current.clear();
		};
		// A zero-width (or space) atom with no part in spacing.
		auto blank = [&](float w, size_t k) {
			Bx b;
			b.w = w;
			b.transparent = true;
			b.AddSlot(at, u0 + k, 0);
			b.AddSlot(at, u0 + k + 1, w);
			return b;
		};
		for (size_t k = 0; k < run.text.size(); k++) {
			char32_t c = run.text[k];
			if (c == U'&' && !run.literal) {
				flush();
				out.push_back(Part { true, blank(0, k) });
				continue;
			}
			if (!run.literal) {
				if (c == U'-')
					c = U'−';
				else if (c == U'*')
					c = U'∗';
				else if (c == U'\'')
					c = U'′';
			}
			bool letter = u_hasBinaryProperty(c, UCHAR_ALPHABETIC);
			bool greekCapital = c >= 0x391 && c <= 0x3A9;
			bool bold = false;
			bool italic = false;
			switch (run.style) {
				case kStyleBold:
					bold = true;
					break;
				case kStyleItalic:
					italic = true;
					break;
				case kStyleBoldItalic:
					bold = italic = true;
					break;
				case kStylePlain:
					break;
				default:
					italic = letter && !greekCapital && !st.upright
						&& run.script == kScriptRoman && !run.literal;
					break;
			}
			char32_t mapped = MathAlphanumeric(c, bold, italic, run.script);
			// The plain letter, slanted, when the face lacks the alphabet.
			char32_t shown = mapped;
			bool slant = false;
			if (mapped != c && !Covers(face, mapped)) {
				shown = c;
				slant = italic;
			}
			FontFace* charFace = NULL;
			if (!Covers(face, shown) && !u_isUWhiteSpace(shown)) {
				charFace = fonts.Fallback(shown, 0);
				if (charFace == face)
					charFace = NULL;
			}
			int cls = run.literal ? kOrd : (int)MathClass(shown);
			if (shown == U' ' || shown == 0x2061 || shown == 0x2062
				|| shown == 0x2063 || shown == 0x200B) {
				flush();
				// Word sets a typed space in an equation about 0.4 em wide.
				out.push_back(Part { false,
					blank(shown == U' ' ? size * 0.4f : 0, k) });
				continue;
			}
			if (cls != kOrd || charFace != currentFace || slant != slanted)
				flush();
			if (cls != kOrd) {
				FontFace* f = charFace != NULL ? charFace : face;
				Bx b = TextAtom(f, std::u32string(1, shown), size, st.level,
					runColor, slant ? kItalicFace : 0, at, u0 + k);
				b.Class(cls);
				out.push_back(Part { false, std::move(b) });
				continue;
			}
			if (current.empty())
				currentK0 = k;
			currentFace = charFace;
			slanted = slant;
			current += shown;
		}
		flush();
		return out;
	}

	// N-ary operators and functions: the operator atom, then the operand.
	std::vector<Bx> OpAtoms(const Node& node, St st, size_t depth)
	{
		std::vector<Bx> out;
		if (node.kind == kNary && node.args.size() == 3) {
			Bx operand = Sub(2, &node.args[2], st, depth);
			int place = node.limitPlace;
			if (place == kLimitDefault)
				place = IsIntegral(node.character)
					? kLimitSubSup : kLimitUnderOver;
			if (!st.display)
				place = kLimitSubSup;
			float size = Size(st);
			uint32_t baseGlyph = GlyphFor(node.character);
			float target = 0;
			if (st.display) {
				target = units != NULL
					? hb_ot_math_get_constant(units,
						HB_OT_MATH_CONSTANT_DISPLAY_OPERATOR_MIN_HEIGHT)
						* size / upem
					: size * 1.5f;
			}
			if (node.grow)
				target = std::max(target, operand.a + operand.d);
			Bx op;
			if (baseGlyph == 0) {
				// The math font lacks the operator: a fallback font's glyph.
				op = CharGlyphs(node.character,
					st.display ? size * 1.4f : size, 0);
			} else if (node.grow && target > 0 && units != NULL) {
				if (!Stretch(baseGlyph, target, size, true, op))
					op = GlyphId(baseGlyph, size, color);
			} else if (target > 0 && units != NULL) {
				// Word sets display operators about 1.2 em tall: the size
				// variant nearest that.
				float want = std::min(target, size * 1.2f) * upem / size;
				hb_ot_math_glyph_variant_t variants[64];
				unsigned int count = 64;
				hb_ot_math_get_glyph_variants(units, baseGlyph,
					HB_DIRECTION_BTT, 0, &count, variants);
				uint32_t glyph = baseGlyph;
				float advance = want;
				float best = -1;
				for (unsigned int i = 0; i < count; i++) {
					float distance = fabsf(variants[i].advance - want);
					if (best < 0 || distance < best) {
						best = distance;
						glyph = variants[i].glyph;
						advance = variants[i].advance;
					}
				}
				// No variant near that size: the nearest one, scaled.
				float f = advance > 0
					? std::min(std::max(want / advance, 0.6f), 1.5f) : 1;
				if (f >= 0.9f && f <= 1.1f)
					f = 1;
				op = GlyphId(glyph, size * f, color);
			} else
				op = GlyphId(baseGlyph, size, color);
			// The operator centred on the math axis.
			float dy = Axis(st) - (op.a - op.d) / 2;
			Bx operatorBox;
			operatorBox.w = op.w;
			float ic = op.ic;
			operatorBox.Put(std::move(op), 0, dy);
			bool hasSub = !node.subHidden;
			bool hasSup = !node.supHidden;
			Bx sub;
			Bx sup;
			if (hasSub)
				sub = Sub(0, &node.args[0], st.Script().Cramp(), depth);
			if (hasSup)
				sup = Sub(1, &node.args[1], st.Script(), depth);
			Bx built;
			if (place == kLimitUnderOver) {
				built = Limits(std::move(operatorBox),
					hasSub ? &sub : NULL, hasSup ? &sup : NULL, ic, st,
					true);
			} else {
				operatorBox.ic = ic;
				built = AttachOp(std::move(operatorBox),
					hasSub ? &sub : NULL, hasSup ? &sup : NULL, st);
			}
			built.Class(kOp);
			out.push_back(std::move(built));
			out.push_back(std::move(operand));
		} else if (node.kind == kFunction && node.args.size() == 2) {
			Bx name = Sub(0, &node.args[0], st.Upright(true), depth);
			Bx argument = Sub(1, &node.args[1], st.Upright(false), depth);
			name.Class(kOp);
			out.push_back(std::move(name));
			out.push_back(std::move(argument));
		}
		return out;
	}

	Bx NodeBox(const Node& node, St st, size_t depth)
	{
		if (depth > kMaxDepth)
			return Bx();
		size_t d = depth + 1;
		float em = Em(st);
		const std::vector<Arg>& args = node.args;
		auto arg = [&](size_t i) -> const Arg* {
			return i < args.size() ? &args[i] : NULL;
		};
		switch (node.kind) {
			case kRun:
			{
				std::vector<Part> parts = RunAtoms(node.run, st, 0, path);
				std::vector<Bx> boxes;
				for (Part& part : parts)
					boxes.push_back(std::move(part.box));
				return compose(std::move(boxes), st, em);
			}
			case kFraction:
				return Fraction(node.fraction, arg(0), arg(1), st, d);
			case kScripts:
			{
				Bx base = Sub(0, arg(0), st, d);
				bool charBase = base.isGlyph;
				int kind = node.scripts;
				bool hasSub = kind == kSub || kind == kSubSup || kind == kPre;
				bool hasSup = kind == kSup || kind == kSubSup || kind == kPre;
				Bx sub;
				Bx sup;
				if (hasSub)
					sub = Sub(1, arg(1), st.Script().Cramp(), d);
				if (hasSup)
					sup = Sub(2, arg(2), st.Script(), d);
				if (kind == kPre) {
					// Pre-scripts on an empty base, the base after them.
					Bx pre = Attach(Bx(), hasSub ? &sub : NULL,
						hasSup ? &sup : NULL, st, false);
					float pw = pre.w;
					int f = base.first;
					int l = base.last;
					pre.w = pw + base.w;
					pre.Put(std::move(base), pw, 0);
					pre.first = f;
					pre.last = l;
					return pre;
				}
				return Attach(std::move(base), hasSub ? &sub : NULL,
					hasSup ? &sup : NULL, st, charBase);
			}
			case kRadical:
				return Radical(arg(0), node.degreeHidden, arg(1), st, d);
			case kNary:
			case kFunction:
				return compose(OpAtoms(node, st, d), st, em);
			case kDelimiter:
			{
				std::vector<Bx> parts;
				// Check of round 8, N18: at most kMaxMatrixColumns parts.
				for (size_t k = 0; k < args.size() && k < kMaxMatrixColumns
						&& nodes <= kMaxLayoutNodes; k++)
					parts.push_back(Sub(k, &args[k], st, d));
				if (parts.empty())
					parts.push_back(Sub(0, NULL, st, d));
				float a = 0;
				float dd = 0;
				for (const Bx& p : parts) {
					a = std::max(a, p.a);
					dd = std::max(dd, p.d);
				}
				std::vector<Bx> row;
				if (node.begin != 0) {
					row.push_back(Delimiter(node.begin, a, dd, st, node.grow,
						node.shapeMatch));
					row.back().Class(kOpen);
				}
				size_t n = parts.size();
				for (size_t i = 0; i < n; i++) {
					parts[i].Class(kInner);
					row.push_back(std::move(parts[i]));
					if (i + 1 < n && node.separator != 0) {
						row.push_back(Delimiter(node.separator, a, dd, st,
							node.grow, node.shapeMatch));
						row.back().Class(kOrd);
					}
				}
				if (node.end != 0) {
					row.push_back(Delimiter(node.end, a, dd, st, node.grow,
						node.shapeMatch));
					row.back().Class(kClose);
				}
				// No space inside the brackets.
				Bx out = hcat(std::move(row));
				out.first = node.begin != 0 ? kOpen : kInner;
				out.last = node.end != 0 ? kClose : kInner;
				return out;
			}
			case kLimit:
			{
				Bx base = Sub(0, arg(0), st, d);
				St limitStyle = st.Script().Upright(false);
				Bx limit = Sub(1, arg(1),
					node.upper ? limitStyle : limitStyle.Cramp(), d);
				int f = base.first;
				int l = base.last;
				Bx out = node.upper
					? Limits(std::move(base), NULL, &limit, 0, st, false)
					: Limits(std::move(base), &limit, NULL, 0, st, false);
				out.first = f;
				out.last = l;
				return out;
			}
			case kAccent:
				return Accent(node.character, arg(0), st, d);
			case kBar:
			{
				Bx b = Sub(0, arg(0), st, d);
				float w = b.w;
				float a = b.a;
				float dd = b.d;
				Bx out;
				out.w = w;
				out.Put(std::move(b), 0, 0);
				if (node.top) {
					float t = std::max(K(kOverbarRuleThickness, st), 0.4f);
					float y = a + K(kOverbarVerticalGap, st);
					out.Rect(0, y, w, t, color);
					out.a = std::max(out.a,
						y + t + K(kOverbarExtraAscender, st));
				} else {
					float t = std::max(K(kUnderbarRuleThickness, st), 0.4f);
					float y = -dd - K(kUnderbarVerticalGap, st) - t;
					out.Rect(0, y, w, t, color);
					out.d = std::max(out.d,
						-y + K(kUnderbarExtraDescender, st));
				}
				return out;
			}
			case kBorderBox:
			{
				Bx b = Sub(0, arg(0), st, d);
				float t = std::max(K(kFractionRuleThickness, st), 0.4f);
				float pad = em * 0.12f;
				float w = b.w + 2 * pad;
				float a = b.a + pad;
				float dd = b.d + pad;
				Bx out;
				out.w = w + 2 * t;
				out.Put(std::move(b), pad + t, 0);
				float x0 = 0;
				float x1 = w + 2 * t;
				float y0 = -dd - t;
				float y1 = a + t;
				if (!node.hide[0])
					out.Rect(x0, a, x1 - x0, t, color);
				if (!node.hide[1])
					out.Rect(x0, y0, x1 - x0, t, color);
				if (!node.hide[2])
					out.Rect(x0, y0, t, y1 - y0, color);
				if (!node.hide[3])
					out.Rect(x1 - t, y0, t, y1 - y0, color);
				float middle = (a - dd) / 2;
				if (node.strike[0])
					out.Line(x0, middle, x1, middle, t, color, false, false);
				if (node.strike[1]) {
					out.Line((x0 + x1) / 2, y0, (x0 + x1) / 2, y1, t, color,
						false, false);
				}
				if (node.strike[2])
					out.Line(x0, y0, x1, y1, t, color, false, false);
				if (node.strike[3])
					out.Line(x0, y1, x1, y0, t, color, false, false);
				out.a = std::max(out.a, y1);
				out.d = std::max(out.d, -y0);
				return out;
			}
			case kBox:
				return Sub(0, arg(0), st, d);
			case kGroupChar:
			{
				Bx b = Sub(0, arg(0), st, d);
				float size = Size(st);
				Bx g;
				if (!Stretch(GlyphFor(node.character), b.w, size, false, g))
					g = CharGlyphs(node.character, size, 0);
				float w = std::max(b.w, g.w);
				float ba = b.a;
				float bd = b.d;
				float bw = b.w;
				float ga = g.a;
				float gd = g.d;
				float gw = g.w;
				Bx out;
				out.w = w;
				out.Put(std::move(b), (w - bw) / 2, 0);
				if (node.top) {
					float y = ba + K(kStretchStackGapAboveMin, st) + gd;
					out.Put(std::move(g), (w - gw) / 2, y);
				} else {
					float y = -bd - K(kStretchStackGapBelowMin, st) - ga;
					out.Put(std::move(g), (w - gw) / 2, y);
				}
				return out;
			}
			case kEquationArray:
				return EquationArray(args, st, d);
			case kMatrix:
				return Matrix(node, st, d);
			case kPhantom:
			{
				Bx b = Sub(0, arg(0), st, d);
				if (!node.show)
					b.items.clear();
				if (node.zeroWidth)
					b.w = 0;
				if (node.zeroAscent)
					b.a = 0;
				if (node.zeroDescent)
					b.d = 0;
				b.isGlyph = false;
				return b;
			}
		}
		return Bx();
	}

	// #pragma mark - structs.rs

	// Limits under and over `base` (centred), spaced as for big operators
	// (`big`) or as limits.
	Bx Limits(Bx base, Bx* under, Bx* over, float ic, St st, bool big) const
	{
		float w = base.w;
		if (under != NULL)
			w = std::max(w, under->w);
		if (over != NULL)
			w = std::max(w, over->w);
		Bx out;
		out.w = w;
		float ba = base.a;
		float bd = base.d;
		float bw = base.w;
		out.Put(std::move(base), (w - bw) / 2, 0);
		if (over != NULL) {
			float rise = big
				? std::max(K(kUpperLimitBaselineRiseMin, st),
					K(kUpperLimitGapMin, st) + over->d)
				: K(kUpperLimitGapMin, st) + over->d;
			float x = (w - over->w) / 2 + ic / 2;
			out.Put(std::move(*over), x, ba + rise);
		}
		if (under != NULL) {
			float drop = big
				? std::max(K(kLowerLimitBaselineDropMin, st),
					K(kLowerLimitGapMin, st) + under->a)
				: K(kLowerLimitGapMin, st) + under->a;
			float x = (w - under->w) / 2 - ic / 2;
			out.Put(std::move(*under), x, -bd - drop);
		}
		return out;
	}

	// Limits beside a big operator: the superscript at its advance, the
	// subscript tucked under the slant by the italic correction.
	Bx AttachOp(Bx base, Bx* sub, Bx* sup, St st) const
	{
		float ic = base.ic;
		base.ic = 0;
		float bw = base.w;
		float bd = base.d;
		Bx out = Attach(std::move(base), NULL, sup, st, false);
		if (sub != NULL) {
			float v = std::max(std::max(K(kSubscriptShiftDown, st),
				sub->a - K(kSubscriptTopMax, st)),
				bd + K(kSubscriptBaselineDropMin, st));
			float x = std::max(0.0f, bw - ic);
			float sw = sub->w;
			out.Put(std::move(*sub), x, -v);
			out.w = std::max(out.w, x + sw + K(kSpaceAfterScript, st));
		}
		return out;
	}

	// Sub- and superscripts after `base`. `charBase`: the base is one
	// character (no baseline drop).
	Bx Attach(Bx base, Bx* sub, Bx* sup, St st, bool charBase) const
	{
		float bw = base.w;
		float ba = base.a;
		float bd = base.d;
		float ic = base.ic;
		int first = base.first;
		int last = base.last;
		Bx out;
		out.w = bw;
		out.Put(std::move(base), 0, 0);
		float u = 0;
		float v = 0;
		if (sup != NULL) {
			float shift = st.cramped ? K(kSuperscriptShiftUpCramped, st)
				: K(kSuperscriptShiftUp, st);
			u = std::max(shift, sup->d + K(kSuperscriptBottomMin, st));
			if (!charBase)
				u = std::max(u, ba - K(kSuperscriptBaselineDropMax, st));
		}
		if (sub != NULL) {
			v = std::max(K(kSubscriptShiftDown, st),
				sub->a - K(kSubscriptTopMax, st));
			if (!charBase)
				v = std::max(v, bd + K(kSubscriptBaselineDropMin, st));
		}
		if (sup != NULL && sub != NULL) {
			float gap = (u - sup->d) - (sub->a - v);
			float minimum = K(kSubSuperscriptGapMin, st);
			if (gap < minimum) {
				v += minimum - gap;
				float lift = K(kSuperscriptBottomMaxWithSubscript, st)
					- (u - sup->d);
				if (lift > 0) {
					u += lift;
					v -= lift;
				}
			}
		}
		float space = K(kSpaceAfterScript, st);
		float w = bw;
		if (sup != NULL) {
			float x = bw + ic;
			w = std::max(w, x + sup->w);
			out.Put(std::move(*sup), x, u);
		}
		if (sub != NULL) {
			float x = bw;
			w = std::max(w, x + sub->w);
			out.Put(std::move(*sub), x, -v);
		}
		out.w = w + (w > bw ? space : 0);
		out.first = first;
		out.last = last;
		return out;
	}

	Bx Fraction(int kind, const Arg* numerator, const Arg* denominator,
		St st, size_t d)
	{
		float em = Em(st);
		if (kind == kFractionLinear) {
			Bx n = Sub(0, numerator, st, d);
			Bx dn = Sub(1, denominator, st, d);
			Bx slash = Glyphs(face, U"/", Size(st), st.level, color, 0);
			slash.Class(kOrd);
			std::vector<Bx> parts;
			parts.push_back(std::move(n));
			parts.push_back(std::move(slash));
			parts.push_back(std::move(dn));
			return hcat(std::move(parts));
		}
		if (kind == kFractionSkewed) {
			Bx n = Sub(0, numerator, st.Script(), d);
			Bx dn = Sub(1, denominator, st.Script().Cramp(), d);
			float size = Size(st);
			Bx slash = Glyphs(face, U"⁄", size, 0, color, 0);
			float gap = K(kSkewedFractionHorizontalGap, st) / 2;
			float nw = n.w;
			float sw = slash.w;
			Bx out;
			out.w = n.w + gap + slash.w + gap + dn.w;
			float up = Axis(st) + K(kSkewedFractionVerticalGap, st) / 2;
			out.Put(std::move(n), 0, std::max(0.0f, up));
			out.Put(std::move(slash), nw + gap, 0);
			out.Put(std::move(dn), nw + gap + sw + gap,
				-K(kSkewedFractionVerticalGap, st) / 2);
			return out;
		}
		St cs = st.Frac();
		St numeratorStyle = cs;
		numeratorStyle.cramped = st.cramped;
		Bx n = Sub(0, numerator, numeratorStyle, d);
		Bx dn = Sub(1, denominator, cs.Cramp(), d);
		float axis = Axis(st);
		float u;
		float v;
		if (kind == kFractionBar) {
			float t = K(kFractionRuleThickness, st);
			float su;
			float sd;
			float gn;
			float gd;
			if (st.display) {
				su = K(kFractionNumeratorDisplayStyleShiftUp, st);
				sd = K(kFractionDenominatorDisplayStyleShiftDown, st);
				gn = K(kFractionNumDisplayStyleGapMin, st);
				gd = K(kFractionDenomDisplayStyleGapMin, st);
			} else {
				su = K(kFractionNumeratorShiftUp, st);
				sd = K(kFractionDenominatorShiftDown, st);
				gn = K(kFractionNumeratorGapMin, st);
				gd = K(kFractionDenominatorGapMin, st);
			}
			u = std::max(su, gn + t / 2 + axis + n.d);
			v = std::max(sd, gd + t / 2 - axis + dn.a);
		} else {
			float su;
			float sd;
			float gap;
			if (st.display) {
				su = K(kStackTopDisplayStyleShiftUp, st);
				sd = K(kStackBottomDisplayStyleShiftDown, st);
				gap = K(kStackDisplayStyleGapMin, st);
			} else {
				su = K(kStackTopShiftUp, st);
				sd = K(kStackBottomShiftDown, st);
				gap = K(kStackGapMin, st);
			}
			float g = (su - n.d) - (dn.a - sd);
			if (g < gap) {
				su += (gap - g) / 2;
				sd += (gap - g) / 2;
			}
			u = su;
			v = sd;
		}
		float pad = em * 0.08f;
		float w = std::max(n.w, dn.w) + 2 * pad;
		float nw = n.w;
		float dw = dn.w;
		Bx out;
		out.w = w;
		out.Put(std::move(n), (w - nw) / 2, u);
		out.Put(std::move(dn), (w - dw) / 2, -v);
		if (kind == kFractionBar) {
			float t = std::max(K(kFractionRuleThickness, st), 0.4f);
			out.Rect(pad * 0.5f, axis - t / 2, w - pad, t, color);
		}
		return out;
	}

	Bx Radical(const Arg* degree, bool degreeHidden, const Arg* radicand,
		St st, size_t d)
	{
		Bx b = Sub(1, radicand, st.Cramp(), d);
		float size = Size(st);
		float t = std::max(K(kRadicalRuleThickness, st), 0.4f);
		float gap = st.display ? K(kRadicalDisplayStyleVerticalGap, st)
			: K(kRadicalVerticalGap, st);
		float target = b.a + b.d + gap + t;
		Bx g;
		if (!Stretch(GlyphFor(U'√'), target, size, true, g)) {
			g = Glyphs(FaceFor(U'√'), U"√", size, 0, color, 0);
			g.isGlyph = false;
		}
		float extra = (g.a + g.d) - target;
		if (extra > 0)
			gap += extra / 2;
		// The sign's top meets the rule over the radicand.
		float top = b.a + gap + t;
		float dy = top - g.a;
		float ga = g.a;
		float gd = g.d;
		float gw = g.w;
		Bx sign;
		sign.w = gw;
		sign.Put(std::move(g), 0, dy);
		float x0 = 0;
		Bx out;
		if (!degreeHidden) {
			St degreeStyle = st;
			degreeStyle.level = std::min(st.level + 2, 2);
			degreeStyle.display = false;
			degreeStyle.cramped = true;
			Bx db = Sub(0, degree, degreeStyle, d);
			float kb = K(kRadicalKernBeforeDegree, st);
			float ka = K(kRadicalKernAfterDegree, st);
			float percent = units != NULL
				? hb_ot_math_get_constant(units,
					HB_OT_MATH_CONSTANT_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT)
				: 60;
			float raise = percent / 100 * (ga + gd);
			float y = (dy - gd) + raise;
			float dw = db.w;
			out.Put(std::move(db), kb, y);
			x0 = std::max(0.0f, kb + dw + ka);
		}
		float bw = b.w;
		out.Put(std::move(sign), x0, 0);
		out.Rect(x0 + gw, top - t, bw, t, color);
		out.Put(std::move(b), x0 + gw, 0);
		out.w = x0 + gw + bw;
		out.a = std::max(out.a, top + K(kRadicalExtraAscender, st));
		return out;
	}

	Bx Accent(char32_t c, const Arg* base, St st, size_t d)
	{
		Bx b = Sub(0, base, st.Cramp(), d);
		float size = Size(st);
		// Overline-style accents are rules.
		if (c == 0x305 || c == 0xAF || c == 0x304 || c == 0x203E) {
			float w = b.w;
			float a = b.a;
			Bx out;
			out.w = w;
			int f = b.first;
			int l = b.last;
			out.Put(std::move(b), 0, 0);
			float t = std::max(K(kOverbarRuleThickness, st), 0.4f);
			float y = a + K(kOverbarVerticalGap, st);
			out.Rect(0, y, w, t, color);
			out.first = f;
			out.last = l;
			return out;
		}
		uint32_t glyph = GlyphFor(c);
		// Combining marks have no advance: the base against the accent's
		// ink.
		float ink = 0;
		hb_font_t* font = fonts.UnitsFont(face);
		hb_glyph_extents_t extents;
		if (glyph != 0 && font != NULL
			&& hb_font_get_glyph_extents(font, glyph, &extents))
			ink = extents.width * size / upem;
		bool narrow = glyph != 0 && b.w <= ink * 1.2f;
		Bx accent;
		if (wide_accent(c) && glyph != 0 && !narrow) {
			if (!Stretch(glyph, b.w, size, false, accent))
				accent = GlyphId(glyph, size, color);
		} else if (glyph != 0)
			accent = GlyphId(glyph, size, color);
		else
			accent = CharGlyphs(c, size, 0);
		accent.isGlyph = false;
		// Horizontally: the base's attachment point under the accent's.
		float baseX = b.isGlyph ? b.attach : b.w / 2;
		float accentX = accent.w / 2;
		if (!accent.items.empty() && accent.items[0].glyphs.size() == 1) {
			uint32_t single = accent.items[0].glyphs[0];
			float k = size / upem;
			if (units != NULL && accent.items[0].face == face) {
				accentX = hb_ot_math_get_glyph_top_accent_attachment(units,
					single) * k;
			} else if (font != NULL
				&& hb_font_get_glyph_extents(font, single, &extents)) {
				accentX = (extents.x_bearing + extents.width / 2.0f) * k;
			}
		}
		// Vertically: accents sit on an x-height base; taller bases push
		// them up.
		float raise = std::max(0.0f, b.a - K(kAccentBaseHeight, st));
		int f = b.first;
		int l = b.last;
		float w = b.w;
		float ic = b.ic;
		Bx out;
		out.w = w;
		out.Put(std::move(b), 0, 0);
		float x = baseX - accentX;
		if (x < 0 && accent.w > w)
			x = (w - accent.w) / 2;
		out.Put(std::move(accent), x, raise);
		out.first = f;
		out.last = l;
		out.ic = ic;
		return out;
	}

	Bx Matrix(const Node& node, St st, size_t d)
	{
		float em = Em(st);
		std::vector<std::vector<Arg> > rows = MatrixRows(node);
		std::vector<std::vector<Bx> > cells;
		size_t flat = 0;
		for (size_t r = 0; r < rows.size() && r < kMaxMatrixRows
				&& nodes <= kMaxLayoutNodes; r++) {
			std::vector<Bx> row;
			for (size_t c = 0; c < rows[r].size(); c++) {
				if (c < kMaxMatrixColumns)
					row.push_back(Sub(flat, &rows[r][c], st, d));
				flat++;
			}
			cells.push_back(std::move(row));
		}
		size_t columns = 0;
		for (const std::vector<Bx>& row : cells)
			columns = std::max(columns, row.size());
		std::vector<float> widths(columns, 0);
		for (const std::vector<Bx>& row : cells) {
			for (size_t i = 0; i < row.size(); i++)
				widths[i] = std::max(widths[i], row[i].w);
		}
		float gap = em * 0.8f;
		std::vector<std::pair<Bx, float> > placed;
		for (std::vector<Bx>& cellRow : cells) {
			Bx row;
			float x = 0;
			for (size_t i = 0; i < cellRow.size(); i++) {
				float cw = widths[i];
				float bw = cellRow[i].w;
				int justify = i < node.columnJustify.size()
					? node.columnJustify[i] : kColumnCenter;
				float dx = justify == kColumnLeft ? 0
					: justify == kColumnRight ? cw - bw : (cw - bw) / 2;
				row.Put(std::move(cellRow[i]), x + dx, 0);
				x += cw + gap;
			}
			row.w = std::max(0.0f, x - gap);
			placed.push_back(std::make_pair(std::move(row), 0.0f));
		}
		Bx out = StackRows(std::move(placed), st, em * 0.25f, em * 1.2f,
			NULL);
		float total = 0;
		for (float w : widths)
			total += w;
		out.w = total + gap * (columns > 0 ? columns - 1 : 0);
		return out;
	}

	// #pragma mark - rows.rs

	// Rows stacked and centred on the math axis; `gap`: the least space
	// between rows, `minSkip`: the least distance between baselines.
	Bx StackRows(std::vector<std::pair<Bx, float> > rows, St st, float gap,
		float minSkip, std::vector<float>* _bases) const
	{
		std::vector<float> ys;
		float y = 0;
		bool hasPrevious = false;
		float previousDescent = 0;
		for (const std::pair<Bx, float>& row : rows) {
			if (hasPrevious)
				y -= std::max(previousDescent + gap + row.first.a, minSkip);
			ys.push_back(y);
			previousDescent = row.first.d;
			hasPrevious = true;
		}
		float top = rows.empty() ? 0 : rows.front().first.a;
		float bottom = (rows.empty() ? 0 : rows.back().first.d)
			- (ys.empty() ? 0 : ys.back());
		float shift = Axis(st) + (bottom - top) / 2;
		Bx out;
		for (size_t i = 0; i < rows.size(); i++) {
			out.w = std::max(out.w, rows[i].second + rows[i].first.w);
			out.Put(std::move(rows[i].first), rows[i].second, ys[i] + shift);
			if (_bases != NULL)
				_bases->push_back(ys[i] + shift);
		}
		return out;
	}

	// Equation-array rows aligned at &.
	Bx EquationArray(const std::vector<Arg>& rows, St st, size_t d)
	{
		float em = Em(st);
		size_t me = nodeStack.empty() ? 0 : nodeStack.back();
		std::vector<std::vector<Bx> > segmentRows;
		std::vector<Path> rowPaths;
		for (size_t ri = 0; ri < rows.size() && ri < 1000; ri++) {
			// Check of round 8, N18: every row counts against the limit.
			if (++nodes > kMaxLayoutNodes)
				break;
			path.push_back(std::make_pair(me, ri));
			rowPaths.push_back(path);
			std::vector<std::pair<Bx, size_t> > atoms;
			if (rows[ri].empty())
				atoms.push_back(std::make_pair(Placeholder(st), (size_t)0));
			else
				atoms = Row(rows[ri], st, d, 0);
			path.pop_back();
			size_t n = 1;
			for (const std::pair<Bx, size_t>& atom : atoms)
				n = std::max(n, atom.second + 1);
			n = std::min(n, (size_t)64);
			std::vector<Bx> all;
			for (const std::pair<Bx, size_t>& atom : atoms)
				all.push_back(atom.first);
			std::vector<float> gaps = gaps_between(all, st, em);
			std::vector<std::vector<Bx> > segments(n);
			for (size_t i = 0; i < atoms.size(); i++) {
				Bx b = std::move(atoms[i].first);
				// The space before an atom stays with the atom.
				float g = gaps[i];
				if (g > 0) {
					Bx wrapped;
					wrapped.w = g + b.w;
					wrapped.a = b.a;
					wrapped.d = b.d;
					wrapped.first = b.first;
					wrapped.last = b.last;
					wrapped.Put(std::move(b), g, 0);
					b = std::move(wrapped);
				}
				segments[std::min(atoms[i].second, n - 1)].push_back(
					std::move(b));
			}
			std::vector<Bx> joined;
			for (std::vector<Bx>& segment : segments)
				joined.push_back(hcat(std::move(segment)));
			segmentRows.push_back(std::move(joined));
		}
		size_t columns = 1;
		for (const std::vector<Bx>& row : segmentRows)
			columns = std::max(columns, row.size());
		// Rows without & are centred below them, so they don't widen the
		// aligned columns.
		std::vector<float> widths(columns, 0);
		float loneWidth = 0;
		for (const std::vector<Bx>& row : segmentRows) {
			if (row.size() == 1) {
				loneWidth = std::max(loneWidth, row[0].w);
				continue;
			}
			for (size_t i = 0; i < row.size(); i++)
				widths[i] = std::max(widths[i], row[i].w);
		}
		float aligned = 0;
		for (float w : widths)
			aligned += w;
		float total = std::max(aligned, loneWidth);
		std::vector<std::pair<Bx, float> > placed;
		for (size_t r = 0; r < segmentRows.size(); r++) {
			std::vector<Bx>& segments = segmentRows[r];
			Bx row;
			float x = 0;
			bool single = segments.size() == 1;
			for (size_t i = 0; i < segments.size(); i++) {
				float cw = widths[i];
				float bw = segments[i].w;
				float dx = single || i % 2 == 1 ? 0 : cw - bw;
				row.Put(std::move(segments[i]), x + dx, 0);
				x += single ? bw : cw;
				row.w = std::max(row.w, x);
			}
			float rx = (total - (single ? row.w : aligned)) / 2;
			finalize(row, rowPaths[r], em);
			placed.push_back(std::make_pair(std::move(row),
				std::max(0.0f, rx)));
		}
		Bx out = StackRows(std::move(placed), st, em * 0.1f, em * 1.1f,
			NULL);
		out.w = std::max(out.w, total);
		return out;
	}
};


std::once_flag sMathFaceOnce;


}	// namespace


void
MathItem::Shift(float dx, float dy)
{
	switch (kind) {
		case kGlyphs:
			for (size_t i = 0; i < x.size(); i++) {
				x[i] += dx;
				y[i] += dy;
			}
			break;
		case kRect:
			left += dx;
			bottom += dy;
			break;
		case kLine:
			left += dx;
			right += dx;
			bottom += dy;
			top += dy;
			break;
	}
}


const MathSlot*
MathLayout::Slot(const Path& path, size_t offset) const
{
	const MathSlot* nearest = NULL;
	size_t distance = 0;
	for (const MathSlot& slot : slots) {
		if (slot.path != path)
			continue;
		if (slot.offset == offset)
			return &slot;
		size_t d = slot.offset > offset ? slot.offset - offset
			: offset - slot.offset;
		if (nearest == NULL || d < distance) {
			nearest = &slot;
			distance = d;
		}
	}
	return nearest;
}


static float
slot_distance(const MathSlot& slot, float x, float y)
{
	float top = slot.y + slot.ascent;
	float bottom = slot.y - slot.descent;
	float dy = y > top ? y - top : y < bottom ? bottom - y : 0;
	// Inside a slot's height, the innermost (shortest) argument first.
	float h = std::max(slot.ascent + slot.descent, 0.1f);
	return fabsf(slot.x - x) + dy * 3 + (dy == 0 ? h * 0.05f : 0);
}


const MathSlot*
MathLayout::Hit(float x, float y) const
{
	const MathSlot* best = NULL;
	float distance = 0;
	for (const MathSlot& slot : slots) {
		float d = slot_distance(slot, x, y);
		if (best == NULL || d < distance) {
			best = &slot;
			distance = d;
		}
	}
	return best;
}


FontFace*
MathFace(FontFiles& fonts)
{
	// Cambria Math as Word asks for it, else the open math fonts closest
	// to it (WordCraft crates/fonts/src/math.rs, MATH_SUBSTITUTES).
	static const char* kFamilies[] = {
		"Cambria Math", "STIX Two Math", "XITS Math", "Libertinus Math",
		"TeX Gyre Termes Math", "TeX Gyre Pagella Math", "Latin Modern Math",
		"DejaVu Math TeX Gyre", "Asana Math", "Noto Sans Math", NULL
	};
	for (int32_t i = 0; kFamilies[i] != NULL; i++) {
		FontFace* face = fonts.Find(kFamilies[i], 0);
		if (face == NULL || strcasecmp(face->family.c_str(), kFamilies[i])
				!= 0)
			continue;
		// Loads the face.
		if (fonts.Font(face, 12, 0) == NULL)
			continue;
		hb_font_t* units = fonts.UnitsFont(face);
		if (units != NULL && hb_ot_math_has_data(face->face))
			return face;
	}
	return NULL;
}


MathLayout
LayoutEquation(const Arg& nodes, FontFiles& fonts,
	const std::string& textFamily, float size, uint32_t color, bool display,
	const std::string& hint)
{
	Ctx context(fonts);
	context.face = MathFace(fonts);
	if (context.face == NULL) {
		// No math font: the text font, with the fallback constants.
		context.face = fonts.Find(textFamily.c_str(), 0);
		// Check of round 8, N41: the fallback constants scale with the
		// units of this face too, not with 1000.
		if (context.face != NULL && fonts.Font(context.face, 12, 0) != NULL)
			context.upem = std::max(1u, hb_face_get_upem(context.face->face));
	} else {
		context.units = fonts.UnitsFont(context.face);
		context.upem = std::max(1u, hb_face_get_upem(context.face->face));
	}
	// Check of round 8, N19: at least one point, as the text layout.
	context.base = size >= 1 && size <= 1638 ? size : 12;
	context.color = color;
	context.textFamily = textFamily;
	St st = { 0, display, false, false };
	Bx b = nodes.empty() ? context.Hint(st, hint)
		: context.ArgBox(nodes, st, 0);
	float em = context.base;
	MathLayout layout;
	for (MathSlot& slot : b.slots) {
		if (slot.ascent <= 0 && slot.descent <= 0) {
			slot.ascent = em * 0.75f;
			slot.descent = em * 0.25f;
		}
	}
	layout.width = std::max(0.0f, b.w);
	layout.ascent = std::max(0.0f, b.a);
	layout.descent = std::max(0.0f, b.d);
	layout.items.swap(b.items);
	layout.slots.swap(b.slots);
	return layout;
}


}	// namespace Writan
