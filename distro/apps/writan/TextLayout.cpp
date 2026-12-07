/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Written for R5 from the Unicode standards (UAX #9, #14, #29) and the
 * HarfBuzz and ICU documentation. Greedy line breaking for round 1.
 */


#include "TextLayout.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <map>

#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/unum.h>
#include <unicode/ustring.h>


namespace Writan {


static const uint32_t kLineSeparator = 0x2028;
// Check of round 8, N20: the largest inline object, in points. Its advance
// in 26.6 units stays far inside int32_t.
static const float kMaxObjectSize = 100000.0f;


static float
object_size(float value)
{
	if (!(value > 0))
		return 0;
	return std::min(value, kMaxObjectSize);
}


struct ParagraphLayout::Item {
	int32_t			start;
	int32_t			end;
	int32_t			runIndex;
	uint8_t			level;
	hb_script_t		script;
	FontFace*		face;
	FontRef			font;			// check of round 8, 2.17: held
	float			size;
	uint16_t		faceBits;
	float			ascent;
	float			descent;
	float			lineGap;
	float			spacing;
	float			baseline;
	bool			simple;
	std::vector<hb_glyph_info_t> info;		// visual order
	std::vector<hb_glyph_position_t> position;
};


// Decodes one code point; returns its length in bytes (1 for a bad byte,
// which reads as U+FFFD).
static int32_t
decode(const char* text, int32_t length, int32_t offset, uint32_t* _c)
{
	const uint8_t* b = (const uint8_t*)text + offset;
	int32_t left = length - offset;
	if (b[0] < 0x80) {
		*_c = b[0];
		return 1;
	}
	int32_t size = 0;
	uint32_t c = 0;
	if ((b[0] & 0xe0) == 0xc0) {
		size = 2;
		c = b[0] & 0x1f;
	} else if ((b[0] & 0xf0) == 0xe0) {
		size = 3;
		c = b[0] & 0x0f;
	} else if ((b[0] & 0xf8) == 0xf0) {
		size = 4;
		c = b[0] & 0x07;
	}
	if (size == 0 || size > left) {
		*_c = 0xfffd;
		return 1;
	}
	for (int32_t i = 1; i < size; i++) {
		if ((b[i] & 0xc0) != 0x80) {
			*_c = 0xfffd;
			return 1;
		}
		c = (c << 6) | (b[i] & 0x3f);
	}
	// Overlong forms, surrogates and values past U+10FFFF read as U+FFFD,
	// as in HarfBuzz.
	static const uint32_t kMinimum[5] = { 0, 0, 0x80, 0x800, 0x10000 };
	if (c < kMinimum[size] || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) {
		*_c = 0xfffd;
		return 1;
	}
	*_c = c;
	return size;
}


static bool
is_space(uint32_t c)
{
	return c == ' ' || c == 0x3000 || c == 0x00a0 || c == kLineSeparator;
}


static bool
follows_base(uint32_t c)
{
	// Characters drawn with the font of the character before them.
	int8_t type = u_charType(c);
	return type == U_NON_SPACING_MARK || type == U_ENCLOSING_MARK
		|| type == U_COMBINING_SPACING_MARK || c == 0x200d || c == 0x200c
		|| (c >= 0xfe00 && c <= 0xfe0f) || (c >= 0xe0100 && c <= 0xe01ef);
}


ParagraphLayout::ParagraphLayout()
	:
	fRtl(false),
	fHeight(0),
	fLineLeft(0),
	fLineRight(0),
	fLineSkip(0),
	fBidi(NULL),
	fLineBidi(NULL)
{
}


ParagraphLayout::~ParagraphLayout()
{
	for (size_t i = 0; i < fItems.size(); i++)
		delete fItems[i];
	if (fBidi != NULL)
		ubidi_close((UBiDi*)fBidi);
	if (fLineBidi != NULL)
		ubidi_close((UBiDi*)fLineBidi);
}


namespace {


/*!	Review 5.2: the break iterators of a locale, opened once for each
	thread and given each paragraph's text with ubrk_setText().
*/
struct BreakIterators {
	std::string			locale;
	UBreakIterator*		iterators[3];

	BreakIterators()
	{
		iterators[0] = iterators[1] = iterators[2] = NULL;
	}

	~BreakIterators()
	{
		_Close();
	}

	UBreakIterator* Get(int type, const std::string& wanted,
		const UChar* text, int32_t length)
	{
		static const UBreakIteratorType kTypes[3] = { UBRK_CHARACTER,
			UBRK_WORD, UBRK_LINE };
		if (wanted != locale) {
			_Close();
			locale = wanted;
		}
		UErrorCode error = U_ZERO_ERROR;
		if (iterators[type] == NULL) {
			iterators[type] = ubrk_open(kTypes[type], locale.c_str(), text,
				length, &error);
			if (U_FAILURE(error)) {
				if (iterators[type] != NULL)
					ubrk_close(iterators[type]);
				iterators[type] = NULL;
			}
			return iterators[type];
		}
		ubrk_setText(iterators[type], text, length, &error);
		if (U_FAILURE(error))
			return NULL;
		return iterators[type];
	}

private:
	void _Close()
	{
		for (int i = 0; i < 3; i++) {
			if (iterators[i] != NULL)
				ubrk_close(iterators[i]);
			iterators[i] = NULL;
		}
	}
};


thread_local BreakIterators sBreakIterators;


}	// namespace


int32_t
ParagraphLayout::_Utf16(int32_t byte) const
{
	if (byte <= 0)
		return 0;
	if (byte >= (int32_t)fByteToUtf16.size())
		return (int32_t)fUtf16.size();
	return fByteToUtf16[byte];
}


void
ParagraphLayout::Layout(const ParagraphInput& input, FontFiles& fonts)
{
	for (size_t i = 0; i < fItems.size(); i++)
		delete fItems[i];
	fItems.clear();
	fLines.clear();
	fHeight = 0;
	fInput = input;
	if (fInput.runs.empty()) {
		LayoutRun run;
		run.start = 0;
		run.end = fInput.text.size();
		run.family = "Noto Serif";
		run.face = 0;
		run.size = 11;
		fInput.runs.push_back(run);
	}

	_Analyse(fonts);
	_Shape(fonts);
	_BreakLines();
}


void
ParagraphLayout::_Analyse(FontFiles& fonts)
{
	const char* text = fInput.text.c_str();
	int32_t length = fInput.text.size();

	// UTF-16 for ICU, with the way back to bytes.
	fUtf16.clear();
	fByteToUtf16.assign(length + 1, 0);
	fUtf16ToByte.clear();
	for (int32_t i = 0; i < length;) {
		uint32_t c;
		int32_t size = decode(text, length, i, &c);
		for (int32_t k = 0; k < size; k++)
			fByteToUtf16[i + k] = fUtf16.size();
		if (c >= 0x10000) {
			c -= 0x10000;
			fUtf16.push_back(0xd800 + (c >> 10));
			fUtf16ToByte.push_back(i);
			fUtf16.push_back(0xdc00 + (c & 0x3ff));
			fUtf16ToByte.push_back(i);
		} else {
			fUtf16.push_back(c);
			fUtf16ToByte.push_back(i);
		}
		i += size;
	}
	fByteToUtf16[length] = fUtf16.size();
	fUtf16ToByte.push_back(length);
	const UChar* utf16 = (const UChar*)(fUtf16.empty() ? NULL : &fUtf16[0]);
	int32_t length16 = fUtf16.size();

	// Bidirectional levels (UAX #9); the first strong character sets the
	// paragraph's direction, unless the paragraph sets it.
	UErrorCode error = U_ZERO_ERROR;
	if (fBidi == NULL)
		fBidi = ubidi_open();
	UBiDi* bidi = (UBiDi*)fBidi;
	ubidi_setPara(bidi, utf16, length16,
		fInput.rightToLeft ? 1 : UBIDI_DEFAULT_LTR, NULL, &error);
	fRtl = U_SUCCESS(error) && (ubidi_getParaLevel(bidi) & 1) != 0;
	fLevels.assign(length + 1, fRtl ? 1 : 0);
	if (U_SUCCESS(error) && length16 > 0) {
		const UBiDiLevel* levels = ubidi_getLevels(bidi, &error);
		if (U_SUCCESS(error)) {
			for (int32_t i = 0; i < length; i++)
				fLevels[i] = levels[fByteToUtf16[i]];
		}
	}

	// Characters, words and line breaks (UAX #29, #14).
	std::string locale = fInput.runs[0].language;
	for (size_t i = 0; i < locale.size(); i++) {
		if (locale[i] == '-')
			locale[i] = '_';
	}
	fGrapheme.assign(length + 1, false);
	fWord.assign(length + 1, false);
	fBreaks.clear();
	fHardBreaks.clear();
	fGrapheme[0] = fGrapheme[length] = true;
	fWord[0] = fWord[length] = true;
	if (length16 > 0) {
		for (int type = 0; type < 3; type++) {
			UBreakIterator* iterator = sBreakIterators.Get(type, locale,
				utf16, length16);
			if (iterator == NULL)
				continue;
			for (int32_t b = ubrk_next(iterator); b != UBRK_DONE;
					b = ubrk_next(iterator)) {
				int32_t byte = fUtf16ToByte[std::min(b, length16)];
				if (type == 0)
					fGrapheme[byte] = true;
				else if (type == 1)
					fWord[byte] = true;
				else {
					int32_t status = ubrk_getRuleStatus(iterator);
					fBreaks.push_back(byte);
					fHardBreaks.push_back(status >= UBRK_LINE_HARD
						&& status < UBRK_LINE_HARD_LIMIT);
				}
			}
		}
	}
	if (fBreaks.empty() || fBreaks.back() != length) {
		fBreaks.push_back(length);
		fHardBreaks.push_back(false);
	}

	// Items: the same run, level, script and font. Common and inherited
	// characters take the script around them.
	hb_unicode_funcs_t* unicode = hb_unicode_funcs_get_default();
	std::vector<hb_script_t> scripts;
	std::vector<bool> common;
	std::vector<int32_t> starts;
	std::vector<uint32_t> codes;
	for (int32_t i = 0; i < length;) {
		uint32_t c;
		int32_t size = decode(text, length, i, &c);
		starts.push_back(i);
		codes.push_back(c);
		scripts.push_back(hb_unicode_script(unicode, c));
		common.push_back(scripts.back() == HB_SCRIPT_COMMON
			|| scripts.back() == HB_SCRIPT_INHERITED);
		i += size;
	}
	hb_script_t last = HB_SCRIPT_INVALID;
	for (size_t i = 0; i < scripts.size(); i++) {
		if (scripts[i] == HB_SCRIPT_COMMON || scripts[i] == HB_SCRIPT_INHERITED
			|| scripts[i] == HB_SCRIPT_UNKNOWN) {
			if (last != HB_SCRIPT_INVALID)
				scripts[i] = last;
		} else
			last = scripts[i];
	}
	last = HB_SCRIPT_INVALID;
	for (size_t i = scripts.size(); i-- > 0;) {
		if (scripts[i] == HB_SCRIPT_COMMON || scripts[i] == HB_SCRIPT_INHERITED
			|| scripts[i] == HB_SCRIPT_UNKNOWN) {
			if (last != HB_SCRIPT_INVALID)
				scripts[i] = last;
		} else
			last = scripts[i];
	}

	int32_t runIndex = 0;
	FontFace* previousFace = NULL;
	Item* item = NULL;
	// Review 5.1: the font of a run is looked up once.
	int32_t primaryRun = -1;
	FontFace* primary = NULL;
	for (size_t i = 0; i < codes.size(); i++) {
		int32_t byte = starts[i];
		while (runIndex + 1 < (int32_t)fInput.runs.size()
			&& fInput.runs[runIndex].end <= byte)
			runIndex++;
		const LayoutRun& run = fInput.runs[runIndex];
		uint32_t c = codes[i];

		if (primaryRun != runIndex) {
			primary = fonts.Find(run.family.c_str(), run.face);
			primaryRun = runIndex;
		}
		FontFace* face = primary;
		if (follows_base(c) && previousFace != NULL && item != NULL
			&& item->runIndex == runIndex)
			face = previousFace;
		else if (common[i] && previousFace != NULL && item != NULL
			&& item->runIndex == runIndex && previousFace != primary
			&& fonts.HasGlyph(previousFace, c)) {
			// A space or a comma in Arabic text stays in the Arabic font,
			// so the text around it shapes as one.
			face = previousFace;
		}
		else if (c == '\t' || c == kLineSeparator || c < 0x20
			|| run.object) {
			if (face == NULL)
				face = fonts.Fallback(' ', run.face);
		} else if (face == NULL || !fonts.HasGlyph(face, c)) {
			FontFace* fallback = fonts.Fallback(c, run.face);
			if (fallback != NULL)
				face = fallback;
		}
		previousFace = face;

		if (item == NULL || item->runIndex != runIndex
			|| item->level != fLevels[byte] || item->script != scripts[i]
			|| item->face != face) {
			item = new Item;
			item->start = byte;
			item->end = byte;
			item->runIndex = runIndex;
			item->level = fLevels[byte];
			item->script = scripts[i];
			item->face = face;
			item->size = run.size > 0 ? run.size : 11;
			item->faceBits = run.face;
			item->spacing = run.spacing;
			item->baseline = run.position;
			item->font = face != NULL
				? fonts.Font(face, item->size, run.face) : FontRef();
			item->ascent = item->descent = item->lineGap = 0;
			item->simple = false;
			fItems.push_back(item);
		}
		item->end = i + 1 < codes.size() ? starts[i + 1] : length;
	}
}


void
ParagraphLayout::_Shape(FontFiles& fonts)
{
	const char* text = fInput.text.c_str();
	int32_t length = fInput.text.size();
	fClusterAdvance.assign(length + 1, 0);
	hb_buffer_t* buffer = hb_buffer_create();
	for (size_t n = 0; n < fItems.size(); n++) {
		Item* item = fItems[n];
		if (item->font == NULL)
			continue;
		hb_font_extents_t extents;
		hb_font_get_h_extents(item->font, &extents);
		item->ascent = extents.ascender / 64.0f;
		item->descent = -extents.descender / 64.0f;
		item->lineGap = extents.line_gap / 64.0f;

		hb_buffer_clear_contents(buffer);
		hb_buffer_set_cluster_level(buffer,
			HB_BUFFER_CLUSTER_LEVEL_MONOTONE_CHARACTERS);
		hb_buffer_add_utf8(buffer, text, length, item->start,
			item->end - item->start);
		hb_buffer_set_direction(buffer,
			(item->level & 1) != 0 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
		hb_buffer_set_script(buffer, item->script);
		const std::string& language = fInput.runs[item->runIndex].language;
		if (!language.empty()) {
			hb_buffer_set_language(buffer,
				hb_language_from_string(language.c_str(), -1));
		} else
			hb_buffer_guess_segment_properties(buffer);
		hb_shape(item->font, buffer, NULL, 0);

		unsigned int count = 0;
		hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
		hb_glyph_position_t* position = hb_buffer_get_glyph_positions(buffer,
			NULL);
		const LayoutRun& layoutRun = fInput.runs[item->runIndex];
		if (layoutRun.object) {
			// An inline object: its own advance and height; the glyph only
			// stands in for the caret and the selection.
			int32_t advance = (int32_t)lroundf(
				object_size(layoutRun.objectWidth) * 64.0f);
			for (unsigned int g = 0; g < count; g++) {
				position[g].x_advance = g == 0 ? advance : 0;
				position[g].x_offset = position[g].y_offset = 0;
			}
			item->ascent = object_size(layoutRun.objectAscent);
			item->descent = object_size(layoutRun.objectDescent);
			item->lineGap = 0;
		}
		item->info.assign(info, info + count);
		if (count > 0 && (item->spacing != 0 || item->baseline != 0)) {
			int32_t seen = -1;
			int32_t extra = (int32_t)lroundf(item->spacing * 64.0f);
			int32_t raise = (int32_t)lroundf(item->baseline * 64.0f);
			for (unsigned int g = 0; g < count; g++) {
				if (raise != 0)
					position[g].y_offset += raise;
				if (extra != 0 && (int32_t)info[g].cluster != seen) {
					position[g].x_advance += extra;
					seen = (int32_t)info[g].cluster;
				}
			}
		}
		item->position.assign(position, position + count);

		// Simple: each character its own nominal glyph, no offsets.
		int32_t characters = 0;
		for (int32_t i = item->start; i < item->end;) {
			uint32_t c;
			i += decode(text, length, i, &c);
			characters++;
		}
		bool simple = (int32_t)count == characters;
		for (unsigned int g = 0; g < count && simple; g++) {
			uint32_t c;
			decode(text, length, info[g].cluster, &c);
			hb_codepoint_t nominal = 0;
			if (position[g].x_offset != 0 || position[g].y_offset != 0)
				simple = false;
			else if (c >= 0x20 && c != kLineSeparator
				&& (!hb_font_get_nominal_glyph(item->font, c, &nominal)
					|| nominal != info[g].codepoint))
				simple = false;
		}
		item->simple = simple && !layoutRun.object;

		for (unsigned int g = 0; g < count; g++) {
			int32_t cluster = info[g].cluster;
			uint32_t c;
			decode(text, length, cluster, &c);
			if (c == kLineSeparator)
				continue;
			fClusterAdvance[cluster] += position[g].x_advance / 64.0f;
		}
	}
	hb_buffer_destroy(buffer);
	(void)fonts;
	_CacheTabSpans();
}


/*!	Review 4.8: the decimal separator of `locale` (ICU's form, "" for the
	default one), in UTF-8, as Word and LibreOffice align a decimal tab on
	the one of the text's language.
*/
static std::string
decimal_separator(const std::string& locale)
{
	UErrorCode status = U_ZERO_ERROR;
	UNumberFormat* format = unum_open(UNUM_DECIMAL, NULL, 0,
		locale.empty() ? NULL : locale.c_str(), NULL, &status);
	if (U_FAILURE(status) || format == NULL) {
		if (format != NULL)
			unum_close(format);
		return ".";
	}
	UChar symbol[8];
	int32_t length = unum_getSymbol(format, UNUM_DECIMAL_SEPARATOR_SYMBOL,
		symbol, 8, &status);
	unum_close(format);
	char utf8[32];
	int32_t utf8Length = 0;
	if (U_SUCCESS(status) && length > 0 && length < 8)
		u_strToUTF8(utf8, sizeof(utf8), &utf8Length, symbol, length, &status);
	if (U_FAILURE(status) || utf8Length <= 0
		|| utf8Length >= (int32_t)sizeof(utf8))
		return ".";
	return std::string(utf8, utf8Length);
}


void
ParagraphLayout::_CacheTabSpans()
{
	fTabByte.clear();
	fTabToNext.clear();
	fTabToDecimal.clear();
	const char* text = fInput.text.c_str();
	int32_t length = (int32_t)fInput.text.size();
	int32_t advances = (int32_t)fClusterAdvance.size();
	std::string separator;
	for (int32_t b = 0; b < length; b++) {
		if (text[b] != '\t')
			continue;
		if (separator.empty()) {
			std::string locale = fInput.runs.empty() ? std::string()
				: fInput.runs[0].language;
			for (size_t i = 0; i < locale.size(); i++) {
				if (locale[i] == '-')
					locale[i] = '_';
			}
			separator = decimal_separator(locale);
		}
		// Review 4.8: up to the next tab or the end of the line; a line
		// break (U+2028) ends it too.
		int32_t end = length;
		for (int32_t k = b + 1; k < length; k++) {
			if (text[k] == '\t' || (k + 2 < length
					&& memcmp(text + k, "\xe2\x80\xa8", 3) == 0)) {
				end = k;
				break;
			}
		}
		float toNext = 0;
		float toDecimal = 0;
		bool decimal = false;
		for (int32_t k = b + 1; k < end && k < advances; k++) {
			float width = fClusterAdvance[k];
			toNext += width;
			if (!decimal && k + (int32_t)separator.size() <= end
				&& memcmp(text + k, separator.data(), separator.size()) == 0)
				decimal = true;
			if (!decimal)
				toDecimal += width;
		}
		if (!decimal)
			toDecimal = toNext;
		fTabByte.push_back(b);
		fTabToNext.push_back(toNext);
		fTabToDecimal.push_back(toDecimal);
	}
}


float
ParagraphLayout::_Width(int32_t from, int32_t to, float startX) const
{
	const char* text = fInput.text.c_str();
	float width = 0;
	for (int32_t b = from; b < to; b++) {
		if (text[b] == '\t') {
			float x = startX + width;
			float stop = -1;
			int32_t kind = 0;
			for (size_t i = 0; i < fInput.tabs.size(); i++) {
				if (fInput.tabs[i].position > x + 0.5f) {
					stop = fInput.tabs[i].position;
					kind = fInput.tabs[i].kind;
					break;
				}
			}
			if (stop < 0) {
				float step = fInput.defaultTab > 1 ? fInput.defaultTab : 36;
				stop = (floorf((x + 0.5f) / step) + 1) * step;
				kind = 0;
			}
			float following = 0;
			if (kind != 0) {
				std::vector<int32_t>::const_iterator it = std::lower_bound(
					fTabByte.begin(), fTabByte.end(), b);
				if (it != fTabByte.end() && *it == b) {
					size_t index = (size_t)(it - fTabByte.begin());
					following = kind == 3 ? fTabToDecimal[index]
						: fTabToNext[index];
				}
			}
			float pad = stop - x;
			if (kind == 1)
				pad -= following / 2;
			else if (kind == 2 || kind == 3)
				pad -= following;
			if (pad < 0)
				pad = 0;
			width += pad;
		} else
			width += fClusterAdvance[b];
	}
	return width;
}


// The width of a hyphen in the font of the character at `offset`, and its
// glyph there.
float
ParagraphLayout::_HyphenAdvance(int32_t offset, uint32_t* glyph) const
{
	*glyph = 0;
	for (size_t n = 0; n < fItems.size(); n++) {
		const Item* item = fItems[n];
		if (offset < item->start || offset >= item->end)
			continue;
		if (item->font == NULL)
			return 0;
		hb_codepoint_t found = 0;
		if (!hb_font_get_nominal_glyph(item->font, '-', &found))
			return 0;
		*glyph = found;
		return hb_font_get_glyph_h_advance(item->font, found) / 64.0f;
	}
	return 0;
}


// The last hyphenation point of the word from `wordStart` to `wordEnd`
// where the line from `lineStart` and a hyphen still fit; -1 for none.
int32_t
ParagraphLayout::_HyphenPoint(int32_t lineStart, int32_t wordStart,
	int32_t wordEnd, float startX, float available) const
{
	const std::vector<int32_t>& points = fInput.hyphens;
	std::vector<int32_t>::const_iterator it = std::lower_bound(points.begin(),
		points.end(), wordEnd);
	while (it != points.begin()) {
		--it;
		int32_t point = *it;
		if (point <= wordStart || point <= lineStart)
			break;
		uint32_t glyph;
		float hyphen = _HyphenAdvance(point - 1, &glyph);
		if (glyph != 0
			&& _Width(lineStart, point, startX) + hyphen <= available)
			return point;
	}
	return -1;
}


void
ParagraphLayout::_BreakLines()
{
	const char* text = fInput.text.c_str();
	int32_t length = fInput.text.size();
	int32_t start = 0;
	bool first = true;
	while (true) {
		float firstIndent = first ? fInput.firstIndent : 0;
		float available = fInput.width - fInput.leftIndent
			- fInput.rightIndent - firstIndent;
		float startX = fInput.leftIndent + (fRtl ? 0 : firstIndent);
		_Exclusions(firstIndent);
		available -= fLineLeft + fLineRight;
		startX += fLineLeft;

		int32_t chosen = -1;
		bool hard = false;
		bool hyphen = false;
		size_t firstBreak = std::upper_bound(fBreaks.begin(), fBreaks.end(),
			start) - fBreaks.begin();
		// The width is carried forward from one break to the next, so a
		// long paragraph is measured once per line, not once per word.
		int32_t measuredTo = start;
		float measured = 0;
		for (size_t i = firstBreak; i < fBreaks.size(); i++) {
			int32_t b = fBreaks[i];
			// Spaces at the end of a line do not count.
			int32_t trimmed = b;
			while (trimmed > start) {
				int32_t previous = trimmed - 1;
				while (previous > start
					&& ((uint8_t)text[previous] & 0xc0) == 0x80)
					previous--;
				uint32_t c;
				decode(text, length, previous, &c);
				if (!is_space(c))
					break;
				trimmed = previous;
			}
			if (trimmed < measuredTo) {
				measuredTo = start;
				measured = 0;
			}
			measured += _Width(measuredTo, trimmed, startX + measured);
			measuredTo = trimmed;
			float width = measured;
			if (width > available) {
				// The word that does not fit, broken at a hyphenation
				// point when the document has them (round 5).
				int32_t wordStart = chosen >= 0 ? chosen : start;
				int32_t point = fRtl ? -1 : _HyphenPoint(start, wordStart, b,
					startX, available);
				if (point > 0) {
					chosen = point;
					hard = false;
					hyphen = true;
					break;
				}
			}
			if (width > available && chosen >= 0)
				break;
			if (width > available) {
				// One word wider than the line: break between characters.
				int32_t fit = -1;
				int32_t widthTo = start;
				float widthSoFar = 0;
				for (int32_t g = start + 1; g < b; g++) {
					if (!fGrapheme[g])
						continue;
					widthSoFar += _Width(widthTo, g, startX + widthSoFar);
					widthTo = g;
					if (widthSoFar > available)
						break;
					fit = g;
				}
				if (fit < 0) {
					// Not even one character fits: take one.
					fit = start + 1;
					while (fit < b && !fGrapheme[fit])
						fit++;
				}
				chosen = fit;
				hard = false;
				break;
			}
			chosen = b;
			if (fHardBreaks[i]) {
				hard = true;
				break;
			}
		}
		if (chosen < 0)
			chosen = length;
		bool last = chosen >= length;
		_BuildLine(start, chosen, last, hard, hyphen);
		first = false;
		if (last)
			break;
		start = chosen;
	}
	if (fLines.empty())
		_BuildLine(0, 0, true, false);
}


// The room the floating pictures leave the next line (round 7): which side
// it runs on, and how far down it moves when neither side has room. The
// line's height is not known before it is built; the one before, or the
// paragraph's first font, stands in for it.
void
ParagraphLayout::_Exclusions(float firstIndent)
{
	fLineLeft = fLineRight = fLineSkip = 0;
	if (fInput.exclusions.empty())
		return;

	float textLeft = fInput.leftIndent + (fRtl ? 0 : firstIndent);
	float textRight = fInput.width - fInput.rightIndent
		- (fRtl ? firstIndent : 0);
	float estimate;
	if (!fLines.empty())
		estimate = fLines.back().height;
	else {
		float size = fInput.runs.empty() || fInput.runs[0].size <= 0
			? 11 : fInput.runs[0].size;
		estimate = size * 1.2f
			* (fInput.lineSpacing > 0 ? fInput.lineSpacing : 1);
	}
	// Narrower than this, a line moves below the picture.
	const float kNarrowest = 36;

	float skip = 0;
	for (int32_t pass = 0; pass < 64; pass++) {
		float top = fHeight + skip;
		float bottom = top + estimate;
		float left = textLeft;
		float right = textRight;
		float below = -1;
		for (size_t i = 0; i < fInput.exclusions.size(); i++) {
			const LayoutExclusion& room = fInput.exclusions[i];
			if (room.bottom <= top || room.top >= bottom
				|| room.right <= left || room.left >= right)
				continue;
			if (textRight - room.right >= room.left - textLeft)
				left = std::max(left, room.right);
			else
				right = std::min(right, room.left);
			if (below < 0 || room.bottom < below)
				below = room.bottom;
		}
		if (right - left >= kNarrowest || below < 0) {
			fLineLeft = left - textLeft;
			fLineRight = textRight - right;
			fLineSkip = skip;
			return;
		}
		skip = below - fHeight;
	}
	fLineSkip = skip;
}


void
ParagraphLayout::_BuildLine(int32_t start, int32_t end, bool last,
	bool hardBreak, bool hyphen)
{
	const char* text = fInput.text.c_str();
	int32_t length = fInput.text.size();
	bool first = fLines.empty();
	LayoutLine line;
	line.start = start;
	line.end = end;
	line.ascent = line.descent = 0;
	line.hyphen = false;
	line.hyphenGlyph = 0;
	line.hyphenX = 0;
	float hyphenAdvance = 0;
	if (hyphen && end > start)
		hyphenAdvance = _HyphenAdvance(end - 1, &line.hyphenGlyph);
	float lineGap = 0;

	float firstIndent = first ? fInput.firstIndent : 0;
	float columnLeft = fInput.leftIndent + (fRtl ? 0 : firstIndent);
	float columnRight = fInput.width - fInput.rightIndent
		- (fRtl ? firstIndent : 0);
	columnLeft += fLineLeft;
	columnRight -= fLineRight;

	// Visual runs of the line (UAX #9, L1 and L2).
	std::vector<std::pair<int32_t, int32_t> > visual;
	std::vector<bool> visualRtl;
	if (end > start) {
		UErrorCode error = U_ZERO_ERROR;
		if (fLineBidi == NULL)
			fLineBidi = ubidi_open();
		UBiDi* lineBidi = (UBiDi*)fLineBidi;
		ubidi_setLine((UBiDi*)fBidi, _Utf16(start), _Utf16(end), lineBidi,
			&error);
		int32_t count = U_SUCCESS(error) ? ubidi_countRuns(lineBidi, &error)
			: 0;
		for (int32_t i = 0; U_SUCCESS(error) && i < count; i++) {
			int32_t logicalStart = 0;
			int32_t runLength = 0;
			UBiDiDirection direction = ubidi_getVisualRun(lineBidi, i,
				&logicalStart, &runLength);
			int32_t from = fUtf16ToByte[_Utf16(start) + logicalStart];
			int32_t to = fUtf16ToByte[_Utf16(start) + logicalStart
				+ runLength];
			visual.push_back(std::make_pair(from, to));
			visualRtl.push_back(direction == UBIDI_RTL);
		}
		if (visual.empty()) {
			visual.push_back(std::make_pair(start, end));
			visualRtl.push_back(fRtl);
		}
	}

	float pen = 0;
	float tabOrigin = columnLeft;
	for (size_t v = 0; v < visual.size(); v++) {
		int32_t from = visual[v].first;
		int32_t to = visual[v].second;
		bool rtl = visualRtl[v];
		std::vector<Item*> pieces;
		for (size_t n = 0; n < fItems.size(); n++) {
			if (fItems[n]->end > from && fItems[n]->start < to)
				pieces.push_back(fItems[n]);
		}
		if (rtl)
			std::reverse(pieces.begin(), pieces.end());
		for (size_t p = 0; p < pieces.size(); p++) {
			Item* item = pieces[p];
			int32_t pieceFrom = std::max(from, item->start);
			int32_t pieceTo = std::min(to, item->end);
			GlyphRun run;
			run.face = item->face;
			run.font = item->font;
			run.size = item->size;
			run.faceBits = item->faceBits;
			run.runIndex = item->runIndex;
			run.rtl = (item->level & 1) != 0;
			run.simple = item->simple;
			run.start = pieceFrom;
			run.end = pieceTo;
			run.left = pen;
			// Clusters are monotone within an item (MONOTONE_CHARACTERS):
			// rising left to right, falling for right to left. Find the
			// first glyph of the piece instead of walking the whole item.
			size_t firstGlyph = 0;
			{
				size_t low = 0;
				size_t high = item->info.size();
				while (low < high) {
					size_t middle = low + (high - low) / 2;
					int32_t cluster = item->info[middle].cluster;
					bool before = run.rtl ? cluster >= pieceTo
						: cluster < pieceFrom;
					if (before)
						low = middle + 1;
					else
						high = middle;
				}
				firstGlyph = low;
			}
			for (size_t g = firstGlyph; g < item->info.size(); g++) {
				int32_t cluster = item->info[g].cluster;
				if (cluster < pieceFrom || cluster >= pieceTo)
					break;
				uint32_t c;
				decode(text, length, cluster, &c);
				float advance = item->position[g].x_advance / 64.0f;
				if (c == kLineSeparator)
					advance = 0;
				else if (c == '\t')
					advance = _Width(cluster, cluster + 1, tabOrigin + pen);
				run.glyphs.push_back(item->info[g].codepoint);
				run.clusters.push_back(cluster);
				run.x.push_back(pen + item->position[g].x_offset / 64.0f);
				run.y.push_back(item->position[g].y_offset / 64.0f);
				run.advances.push_back(advance);
				pen += advance;
			}
			run.right = pen;
			if (!run.glyphs.empty())
				line.runs.push_back(run);
			line.ascent = std::max(line.ascent, item->ascent);
			line.descent = std::max(line.descent, item->descent);
			lineGap = std::max(lineGap, item->lineGap);
		}
	}

	if (line.ascent == 0 && line.descent == 0) {
		// An empty line: the font of the run there.
		for (size_t n = 0; n < fItems.size(); n++) {
			if (fItems[n]->start <= start && fItems[n]->end >= start) {
				line.ascent = fItems[n]->ascent;
				line.descent = fItems[n]->descent;
				lineGap = fItems[n]->lineGap;
				break;
			}
		}
		if (line.ascent == 0 && line.descent == 0) {
			float size = fInput.runs.back().size > 0
				? fInput.runs.back().size : 11;
			line.ascent = size * 0.9f;
			line.descent = size * 0.25f;
		}
	}

	// Spaces at the end are not part of the line's width.
	float trailing = 0;
	int32_t trimmed = end;
	while (trimmed > start) {
		int32_t previous = trimmed - 1;
		while (previous > start && ((uint8_t)text[previous] & 0xc0) == 0x80)
			previous--;
		uint32_t c;
		decode(text, length, previous, &c);
		if (!is_space(c))
			break;
		trailing += fClusterAdvance[previous];
		trimmed = previous;
	}
	float total = pen;
	float visible = total - trailing;
	// The hyphen stays inside the column.
	float available = columnRight - columnLeft - hyphenAdvance;

	int32_t alignment = fInput.alignment;
	bool justify = alignment == kAlignJustify && !last && !hardBreak;
	if (alignment == kAlignJustify && !justify)
		alignment = kAlignLeft;
	if (fRtl) {
		if (alignment == kAlignLeft)
			alignment = kAlignRight;
		else if (alignment == kAlignRight)
			alignment = kAlignLeft;
	}

	float extraPerSpace = 0;
	if (justify) {
		int32_t spaces = 0;
		for (size_t r = 0; r < line.runs.size(); r++) {
			for (size_t g = 0; g < line.runs[r].clusters.size(); g++) {
				int32_t cluster = line.runs[r].clusters[g];
				if (cluster < trimmed && text[cluster] == ' ')
					spaces++;
			}
		}
		if (spaces > 0 && visible < available)
			extraPerSpace = (available - visible) / spaces;
	}

	float x0;
	if (justify)
		x0 = fRtl ? columnRight - total : columnLeft;
	else if (alignment == kAlignRight)
		x0 = columnRight - (fRtl ? total : visible);
	else if (alignment == kAlignCenter)
		x0 = columnLeft + (available - visible) / 2 - (fRtl ? trailing : 0);
	else
		x0 = columnLeft - (fRtl ? trailing : 0);

	float shift = 0;
	if (justify && fRtl) {
		// The extra space goes between the words; the line still ends at
		// the right edge.
		int32_t spaces = 0;
		for (size_t r = 0; r < line.runs.size(); r++) {
			for (size_t g = 0; g < line.runs[r].clusters.size(); g++) {
				int32_t cluster = line.runs[r].clusters[g];
				if (cluster < trimmed && text[cluster] == ' ')
					spaces++;
			}
		}
		x0 -= extraPerSpace * spaces;
	}
	for (size_t r = 0; r < line.runs.size(); r++) {
		GlyphRun& run = line.runs[r];
		run.left += x0 + shift;
		for (size_t g = 0; g < run.glyphs.size(); g++) {
			run.x[g] += x0 + shift;
			int32_t cluster = run.clusters[g];
			if (extraPerSpace > 0 && cluster < trimmed && text[cluster] == ' ') {
				run.advances[g] += extraPerSpace;
				shift += extraPerSpace;
			}
		}
		run.right += x0 + shift;
	}
	if (fRtl) {
		line.left = x0 + trailing;
		line.right = x0 + total + shift;
	} else {
		line.left = x0;
		line.right = x0 + visible + shift;
		if (hyphenAdvance > 0) {
			line.hyphen = true;
			line.hyphenX = line.right;
			line.right += hyphenAdvance;
		}
	}
	if (line.runs.empty())
		line.left = line.right = fRtl ? columnRight : x0;

	float natural = line.ascent + line.descent + lineGap;
	line.height = natural * (fInput.lineSpacing > 0 ? fInput.lineSpacing : 1);
	line.top = fHeight;
	line.baseline = line.top + line.ascent + lineGap / 2;
	// Below a floating picture that left no room beside it.
	line.height += fLineSkip;
	line.baseline += fLineSkip;
	fHeight += line.height;
	fLines.push_back(line);
}


// #pragma mark - carets and selection


void
ParagraphLayout::_CaretStops(const LayoutLine& line,
	std::vector<CaretStop>& stops) const
{
	stops.clear();
	for (size_t r = 0; r < line.runs.size(); r++) {
		const GlyphRun& run = line.runs[r];
		// Review 5.4: the extent of each cluster in one pass over the
		// glyphs. Review 4.9: from the pen, without a mark's x_offset.
		std::map<int32_t, std::pair<float, float> > extents;
		float pen = run.left;
		for (size_t g = 0; g < run.glyphs.size(); g++) {
			std::pair<std::map<int32_t, std::pair<float, float> >::iterator,
				bool> added = extents.insert(std::make_pair(run.clusters[g],
					std::make_pair(pen, pen + run.advances[g])));
			if (!added.second) {
				std::pair<float, float>& extent = added.first->second;
				extent.first = std::min(extent.first, pen);
				extent.second = std::max(extent.second,
					pen + run.advances[g]);
			}
			pen += run.advances[g];
		}
		for (std::map<int32_t, std::pair<float, float> >::const_iterator
				cluster = extents.begin(); cluster != extents.end();
				cluster++) {
			std::map<int32_t, std::pair<float, float> >::const_iterator next
				= cluster;
			next++;
			CaretStop stop;
			stop.start = cluster->first;
			stop.end = next != extents.end() ? next->first : run.end;
			stop.rtl = run.rtl;
			stop.left = cluster->second.first;
			stop.right = cluster->second.second;
			bool firstStop = cluster == extents.begin();
			// A mark or another part of a character joins its character.
			if (!fGrapheme[stop.start] && !firstStop && !stops.empty()
				&& stops.back().end == stop.start
				&& stops.back().rtl == stop.rtl) {
				CaretStop& previous = stops.back();
				previous.end = stop.end;
				previous.left = std::min(previous.left, stop.left);
				previous.right = std::max(previous.right, stop.right);
				continue;
			}
			stops.push_back(stop);
		}
	}
}


int32_t
ParagraphLayout::LineFor(int32_t offset) const
{
	int32_t found = 0;
	for (size_t i = 0; i < fLines.size(); i++) {
		if (fLines[i].start <= offset)
			found = i;
	}
	return found;
}


static int32_t
count_graphemes(const std::vector<bool>& boundaries, int32_t from, int32_t to)
{
	int32_t count = 0;
	for (int32_t b = from + 1; b <= to; b++) {
		if (boundaries[b])
			count++;
	}
	return count;
}


float
ParagraphLayout::CaretX(int32_t offset) const
{
	if (fLines.empty())
		return 0;
	const LayoutLine& line = fLines[LineFor(offset)];
	std::vector<CaretStop> stops;
	_CaretStops(line, stops);
	for (size_t i = 0; i < stops.size(); i++) {
		const CaretStop& stop = stops[i];
		if (offset < stop.start || offset >= stop.end)
			continue;
		int32_t all = std::max(1, count_graphemes(fGrapheme, stop.start,
			stop.end));
		float fraction = count_graphemes(fGrapheme, stop.start, offset)
			/ (float)all;
		float width = stop.right - stop.left;
		return stop.rtl ? stop.right - fraction * width
			: stop.left + fraction * width;
	}
	for (size_t i = 0; i < stops.size(); i++) {
		if (stops[i].end == offset)
			return stops[i].rtl ? stops[i].left : stops[i].right;
	}
	return fRtl ? line.right : line.left;
}


int32_t
ParagraphLayout::LineStartOffset(int32_t index) const
{
	if (index < 0 || index >= (int32_t)fLines.size())
		return 0;
	return fLines[index].start;
}


int32_t
ParagraphLayout::LineEndOffset(int32_t index) const
{
	if (index < 0 || index >= (int32_t)fLines.size())
		return fInput.text.size();
	const LayoutLine& line = fLines[index];
	const char* text = fInput.text.c_str();
	int32_t end = line.end;
	// Before a forced break, or before the space a soft break follows.
	if (end - line.start >= 3
		&& memcmp(text + end - 3, "\xe2\x80\xa8", 3) == 0)
		return end - 3;
	if (index + 1 < (int32_t)fLines.size() && end > line.start) {
		int32_t previous = PreviousCharacter(end);
		uint32_t c;
		decode(text, fInput.text.size(), previous, &c);
		if (is_space(c))
			return previous;
	}
	return end;
}


int32_t
ParagraphLayout::OffsetAt(int32_t index, float x) const
{
	if (fLines.empty())
		return 0;
	index = std::max(0, std::min(index, (int32_t)fLines.size() - 1));
	const LayoutLine& line = fLines[index];
	std::vector<CaretStop> stops;
	_CaretStops(line, stops);
	int32_t lineStart = LineStartOffset(index);
	int32_t lineEnd = LineEndOffset(index);
	if (stops.empty())
		return lineStart;

	const CaretStop* leftmost = &stops[0];
	const CaretStop* rightmost = &stops[0];
	for (size_t i = 0; i < stops.size(); i++) {
		if (stops[i].left < leftmost->left)
			leftmost = &stops[i];
		if (stops[i].right > rightmost->right)
			rightmost = &stops[i];
	}
	int32_t result;
	if (x <= leftmost->left)
		result = leftmost->rtl ? leftmost->end : leftmost->start;
	else if (x >= rightmost->right)
		result = rightmost->rtl ? rightmost->start : rightmost->end;
	else {
		// The stop under x; the nearest one when x falls in the rounding
		// gap between two.
		const CaretStop* best = &stops[0];
		float bestDistance = 1e9f;
		for (size_t i = 0; i < stops.size(); i++) {
			float distance = std::max(0.0f, std::max(stops[i].left - x,
				x - stops[i].right));
			if (distance < bestDistance) {
				best = &stops[i];
				bestDistance = distance;
			}
		}
		result = lineStart;
		{
			const CaretStop& stop = *best;
			int32_t all = std::max(1, count_graphemes(fGrapheme, stop.start,
				stop.end));
			float t = (x - stop.left) / std::max(0.001f,
				stop.right - stop.left);
			t = std::max(0.0f, std::min(1.0f, t));
			int32_t k = (int32_t)lroundf(t * all);
			if (stop.rtl)
				k = all - k;
			result = stop.start;
			for (int32_t step = 0; step < k; step++)
				result = NextCharacter(result);
			result = std::min(result, stop.end);
		}
	}
	return std::max(lineStart, std::min(result, lineEnd));
}


void
ParagraphLayout::GetSelection(int32_t from, int32_t to,
	std::vector<LayoutRect>& rects) const
{
	rects.clear();
	if (from > to)
		std::swap(from, to);
	for (size_t l = 0; l < fLines.size(); l++) {
		const LayoutLine& line = fLines[l];
		if (line.end <= from && !(line.end == from && from == to))
			continue;
		if (line.start >= to)
			break;
		std::vector<CaretStop> stops;
		_CaretStops(line, stops);
		std::vector<std::pair<float, float> > spans;
		for (size_t i = 0; i < stops.size(); i++) {
			const CaretStop& stop = stops[i];
			int32_t a = std::max(from, stop.start);
			int32_t b = std::min(to, stop.end);
			if (a >= b)
				continue;
			int32_t all = std::max(1, count_graphemes(fGrapheme, stop.start,
				stop.end));
			float fa = count_graphemes(fGrapheme, stop.start, a) / (float)all;
			float fb = count_graphemes(fGrapheme, stop.start, b) / (float)all;
			float width = stop.right - stop.left;
			float xa = stop.rtl ? stop.right - fa * width
				: stop.left + fa * width;
			float xb = stop.rtl ? stop.right - fb * width
				: stop.left + fb * width;
			spans.push_back(std::make_pair(std::min(xa, xb),
				std::max(xa, xb)));
		}
		std::sort(spans.begin(), spans.end());
		for (size_t i = 0; i < spans.size(); i++) {
			if (!rects.empty() && rects.back().top == line.top
				&& spans[i].first <= rects.back().right + 0.5f) {
				rects.back().right = std::max(rects.back().right,
					spans[i].second);
				continue;
			}
			LayoutRect rect;
			rect.left = spans[i].first;
			rect.right = spans[i].second;
			rect.top = line.top;
			rect.bottom = line.top + line.height;
			rects.push_back(rect);
		}
	}
}


int32_t
ParagraphLayout::NextCharacter(int32_t offset) const
{
	int32_t length = fInput.text.size();
	// Review 3.13: an offset outside the text is at its nearest end.
	offset = std::max(0, offset);
	if (offset >= length)
		return length;
	offset++;
	while (offset < length && !fGrapheme[offset])
		offset++;
	return offset;
}


int32_t
ParagraphLayout::PreviousCharacter(int32_t offset) const
{
	offset = std::min(offset, (int32_t)fInput.text.size());
	if (offset <= 0)
		return 0;
	offset--;
	while (offset > 0 && !fGrapheme[offset])
		offset--;
	return offset;
}


static bool
is_word_character(const char* text, int32_t length, int32_t offset)
{
	uint32_t c;
	decode(text, length, offset, &c);
	return u_isalnum(c) || u_hasBinaryProperty(c, UCHAR_IDEOGRAPHIC)
		|| u_hasBinaryProperty(c, UCHAR_ALPHABETIC);
}


int32_t
ParagraphLayout::NextWord(int32_t offset) const
{
	const char* text = fInput.text.c_str();
	int32_t length = fInput.text.size();
	offset = std::max(0, std::min(offset, length));
	// Over anything that is not a word, then to the end of the word.
	while (offset < length && !is_word_character(text, length, offset))
		offset = NextCharacter(offset);
	if (offset >= length)
		return length;
	offset++;
	while (offset < length && !fWord[offset])
		offset++;
	return offset;
}


int32_t
ParagraphLayout::PreviousWord(int32_t offset) const
{
	const char* text = fInput.text.c_str();
	int32_t length = fInput.text.size();
	offset = std::max(0, std::min(offset, length));
	while (offset > 0
		&& !is_word_character(text, length, PreviousCharacter(offset)))
		offset = PreviousCharacter(offset);
	if (offset <= 0)
		return 0;
	offset--;
	while (offset > 0 && !fWord[offset])
		offset--;
	return offset;
}


void
ParagraphLayout::WordAt(int32_t offset, int32_t* _start, int32_t* _end) const
{
	int32_t length = fInput.text.size();
	offset = std::max(0, std::min(offset, length));
	int32_t start = offset;
	while (start > 0 && !fWord[start])
		start--;
	int32_t end = offset < length ? offset + 1 : length;
	while (end < length && !fWord[end])
		end++;
	if (start == end && start > 0) {
		start--;
		while (start > 0 && !fWord[start])
			start--;
	}
	*_start = start;
	*_end = end;
}


}	// namespace Writan
