/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Paragraph.h>

#include <Message.h>

#include <document/DocumentLimits.h>
#include <document/TextRun.h>

#include "private/AttributeLimits.h"

#include <algorithm>
#include <new>
#include <string.h>
#include <vector>


namespace BDocumentKit {


struct BParagraph::Data {
	paragraph_attributes	attributes;
	std::vector<tab_stop>	tabs;
	std::vector<BTextRun>	runs;
	mutable BString			text;
	mutable bool			textValid;
};


// The fields of `from` that `mask` names, into `to`.
static void
apply_character(character_attributes& to, const character_attributes& from,
	uint32 mask)
{
	if ((mask & B_CHARACTER_FAMILY) != 0)
		strlcpy(to.family, from.family, sizeof(to.family));
	if ((mask & B_CHARACTER_BOLD) != 0)
		to.face = (to.face & ~B_BOLD_FACE) | (from.face & B_BOLD_FACE);
	if ((mask & B_CHARACTER_ITALIC) != 0)
		to.face = (to.face & ~B_ITALIC_FACE) | (from.face & B_ITALIC_FACE);
	if ((mask & B_CHARACTER_UNDERLINE) != 0) {
		to.face = (to.face & ~B_UNDERSCORE_FACE)
			| (from.face & B_UNDERSCORE_FACE);
	}
	if ((mask & B_CHARACTER_STRIKEOUT) != 0) {
		to.face = (to.face & ~B_STRIKEOUT_FACE)
			| (from.face & B_STRIKEOUT_FACE);
	}
	if ((mask & B_CHARACTER_SIZE) != 0)
		to.size = from.size;
	if ((mask & B_CHARACTER_COLOR) != 0)
		to.color = from.color;
	if ((mask & B_CHARACTER_HIGHLIGHT) != 0)
		to.highlight = from.highlight;
	if ((mask & B_CHARACTER_LANGUAGE) != 0)
		strlcpy(to.language, from.language, sizeof(to.language));
	if ((mask & B_CHARACTER_STYLE) != 0)
		to.style = from.style;
	if ((mask & B_CHARACTER_DIRECT) != 0)
		to.direct = from.direct;
	if ((mask & B_CHARACTER_FIELD) != 0) {
		to.field = from.field;
		to.field_target = from.field_target;
		to.field_form = from.field_form;
	}
	if ((mask & B_CHARACTER_LINK) != 0)
		to.link = from.link;
	if ((mask & B_CHARACTER_CHANGE) != 0)
		to.change = from.change;
	if ((mask & B_CHARACTER_FLAGS) != 0) {
		to.flags = (to.flags & ~(B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS
				| B_CHAR_ALL_CAPS))
			| (from.flags & (B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS
				| B_CHAR_ALL_CAPS));
	}
	if ((mask & B_CHARACTER_SPACING) != 0)
		to.spacing = from.spacing;
	if ((mask & B_CHARACTER_POSITION) != 0)
		to.position = from.position;
	// Only bold, italic, underline and strikeout are kept in face.
	to.face &= B_BOLD_FACE | B_ITALIC_FACE | B_UNDERSCORE_FACE
		| B_STRIKEOUT_FACE;
}


BParagraph::BParagraph(const character_attributes& attributes)
	:
	BBlock(B_PARAGRAPH_BLOCK),
	fData(new(std::nothrow) Data)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (int32 i = 0; i < 4; i++)
			_reserved[i] = 0;
		if (fData == NULL)
			return;
		default_paragraph_attributes(&fData->attributes);
		fData->runs.push_back(BTextRun("", attributes));
		fData->textValid = false;
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BParagraph::BParagraph(const BParagraph& other)
	:
	BBlock(B_PARAGRAPH_BLOCK),
	fData(new(std::nothrow) Data)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (int32 i = 0; i < 4; i++)
			_reserved[i] = 0;
		if (fData == NULL)
			return;
		if (other.fData == NULL) {
			// Review 3.11: a copy of a paragraph without memory is empty.
			character_attributes text;
			default_character_attributes(&text);
			default_paragraph_attributes(&fData->attributes);
			fData->runs.push_back(BTextRun("", text));
			fData->textValid = false;
			return;
		}
		fData->attributes = other.fData->attributes;
		fData->tabs = other.fData->tabs;
		fData->runs = other.fData->runs;
		fData->textValid = false;
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BParagraph::~BParagraph()
{
	delete fData;
}


BBlock*
BParagraph::Clone() const
{
	// Review 3.11: a copy without memory is no copy.
	BParagraph* copy = new(std::nothrow) BParagraph(*this);
	if (copy != NULL && copy->fData == NULL) {
		delete copy;
		return NULL;
	}
	return copy;
}


status_t
BParagraph::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	const paragraph_attributes& a = fData->attributes;
	status_t status = archive->AddInt32("r5:kind", B_PARAGRAPH_BLOCK);
	if (status == B_OK)
		status = archive->AddInt32("align", a.alignment);
	if (status == B_OK)
		status = archive->AddFloat("line spacing", a.line_spacing);
	if (status == B_OK)
		status = archive->AddFloat("space before", a.space_before);
	if (status == B_OK)
		status = archive->AddFloat("space after", a.space_after);
	if (status == B_OK)
		status = archive->AddFloat("left indent", a.left_indent);
	if (status == B_OK)
		status = archive->AddFloat("right indent", a.right_indent);
	if (status == B_OK)
		status = archive->AddFloat("first indent", a.first_line_indent);
	// Version 2 fields, only when set, so a plain paragraph stays as small.
	if (status == B_OK && a.style != 0)
		status = archive->AddInt32("style", a.style);
	if (status == B_OK && a.direct != 0)
		status = archive->AddInt32("direct", (int32)a.direct);
	if (status == B_OK && a.list != 0) {
		status = archive->AddInt32("list", a.list);
		if (status == B_OK)
			status = archive->AddInt32("list level", a.list_level);
	}
	if (status == B_OK && a.flags != 0)
		status = archive->AddInt32("flags", (int32)a.flags);
	// Version 4.
	if (status == B_OK && a.change != 0)
		status = archive->AddInt32("change", a.change);
	if (status == B_OK && a.shading.alpha != 0)
		status = archive->AddColor("shading", a.shading);
	if (status == B_OK && a.border != 0) {
		status = archive->AddInt32("border", (int32)a.border);
		if (status == B_OK)
			status = archive->AddColor("border color", a.border_color);
		if (status == B_OK)
			status = archive->AddFloat("border width", a.border_width);
	}
	for (size_t i = 0; status == B_OK && i < fData->tabs.size(); i++) {
		status = archive->AddFloat("tab", fData->tabs[i].position);
		if (status == B_OK)
			status = archive->AddInt32("tab kind", fData->tabs[i].kind);
	}
	for (size_t i = 0; status == B_OK && i < fData->runs.size(); i++) {
		const BTextRun& run = fData->runs[i];
		const character_attributes& c = run.Attributes();
		BMessage item;
		status = item.AddString("text", run.Text());
		if (status == B_OK)
			status = item.AddString("family", c.family);
		if (status == B_OK)
			status = item.AddInt32("face", c.face);
		if (status == B_OK)
			status = item.AddFloat("size", c.size);
		if (status == B_OK)
			status = item.AddColor("color", c.color);
		if (status == B_OK)
			status = item.AddColor("highlight", c.highlight);
		if (status == B_OK)
			status = item.AddString("language", c.language);
		if (status == B_OK && c.style != 0)
			status = item.AddInt32("style", c.style);
		if (status == B_OK && c.direct != 0)
			status = item.AddInt32("direct", (int32)c.direct);
		if (status == B_OK && c.field != B_FIELD_NONE)
			status = item.AddInt32("field", c.field);
		// Version 3.
		if (status == B_OK && c.link != 0)
			status = item.AddInt32("link", c.link);
		if (status == B_OK && c.field_target != 0)
			status = item.AddInt32("field target", c.field_target);
		if (status == B_OK && c.field_form != 0)
			status = item.AddInt32("field form", c.field_form);
		// Version 4.
		if (status == B_OK && c.change != 0)
			status = item.AddInt32("change", c.change);
		if (status == B_OK && c.flags != 0)
			status = item.AddInt32("char flags", (int32)c.flags);
		if (status == B_OK && c.spacing != 0)
			status = item.AddFloat("spacing", c.spacing);
		if (status == B_OK && c.position != 0)
			status = item.AddFloat("position", c.position);
		if (status == B_OK)
			status = archive->AddMessage("run", &item);
	}
	return status;
}


status_t
BParagraph::SetTo(const BMessage* archive)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		// Review 2.13: a paragraph has seldom more than a few hundred runs of
		// its own look; each run of a file takes longer to find than the one
		// before it.
		static const int32 kMaxParagraphRuns = 16384;

		if (fData == NULL)
			return B_NO_MEMORY;
		if (archive == NULL
			|| archive->GetInt32("r5:kind", 0) != B_PARAGRAPH_BLOCK)
			return B_BAD_VALUE;

		paragraph_attributes& a = fData->attributes;
		default_paragraph_attributes(&a);
		a.alignment = archive->GetInt32("align", a.alignment);
		if (a.alignment < B_PARAGRAPH_ALIGN_LEFT
			|| a.alignment > B_PARAGRAPH_ALIGN_JUSTIFY)
			a.alignment = B_PARAGRAPH_ALIGN_LEFT;
		a.line_spacing = finite_or(archive->GetFloat("line spacing",
			a.line_spacing), 0.1f, 100.0f, 1.0f);
		a.space_before = finite_or(archive->GetFloat("space before",
			a.space_before), 0, 1440, 0);
		a.space_after = finite_or(archive->GetFloat("space after",
			a.space_after), 0, 1440, 0);
		a.left_indent = finite_or(archive->GetFloat("left indent",
			a.left_indent), -1440, 14400, 0);
		a.right_indent = finite_or(archive->GetFloat("right indent",
			a.right_indent), -1440, 14400, 0);
		a.first_line_indent = finite_or(archive->GetFloat("first indent",
			a.first_line_indent), -1440, 14400, 0);
		a.style = archive->GetInt32("style", 0);
		a.direct = (uint32)archive->GetInt32("direct", 0);
		a.list = archive->GetInt32("list", 0);
		a.list_level = std::max((int32)0, std::min(
			archive->GetInt32("list level", 0), (int32)B_LIST_LEVELS - 1));
		a.flags = (uint32)archive->GetInt32("flags", 0)
			& (B_PAGE_BREAK_BEFORE | B_KEEP_WITH_NEXT | B_COLUMN_BREAK_BEFORE
				| B_DONT_HYPHENATE | B_CONTEXTUAL_SPACING | B_RIGHT_TO_LEFT);
		a.change = std::max<int32>(0, archive->GetInt32("change", 0));
		a.shading = archive->GetColor("shading", make_color(0, 0, 0, 0));
		a.border = (uint32)archive->GetInt32("border", 0)
			& (B_BORDER_TOP | B_BORDER_LEFT | B_BORDER_BOTTOM | B_BORDER_RIGHT);
		a.border_color = archive->GetColor("border color",
			make_color(0, 0, 0, 255));
		a.border_width = finite_or(archive->GetFloat("border width", 0), 0, 100,
			0);

		fData->tabs.clear();
		float position;
		for (int32 i = 0; archive->FindFloat("tab", i, &position) == B_OK; i++) {
			tab_stop stop;
			stop.position = position;
			stop.kind = archive->GetInt32("tab kind", i, B_TAB_STOP_LEFT);
			if (!finite_in(stop.position, -1440, 14400))
				continue;
			if (stop.kind < B_TAB_STOP_LEFT || stop.kind > B_TAB_STOP_DECIMAL)
				stop.kind = B_TAB_STOP_LEFT;
			if ((int32)fData->tabs.size() >= kMaxTabStops)
				break;
			fData->tabs.push_back(stop);
		}

		character_attributes base;
		default_character_attributes(&base);
		if (!fData->runs.empty())
			base = fData->runs[0].Attributes();
		fData->runs.clear();
		BMessage item;
		// Review 2.13: a paragraph from a file holds no more text than one
		// typed in, and no more runs than a file can be read with quickly.
		int32 total = 0;
		for (int32 i = 0; i < kMaxParagraphRuns
				&& archive->FindMessage("run", i, &item) == B_OK; i++) {
			character_attributes c = base;
			const char* value;
			if (item.FindString("family", &value) == B_OK)
				strlcpy(c.family, value, sizeof(c.family));
			c.face = (uint16)item.GetInt32("face", 0) & (B_BOLD_FACE
				| B_ITALIC_FACE | B_UNDERSCORE_FACE | B_STRIKEOUT_FACE);
			c.size = item.GetFloat("size", c.size);
			if (!finite_in(c.size, 1, 1638))
				c.size = base.size;
			c.color = item.GetColor("color", c.color);
			c.highlight = item.GetColor("highlight", make_color(255, 255, 255, 0));
			if (item.FindString("language", &value) == B_OK)
				strlcpy(c.language, value, sizeof(c.language));
			c.style = item.GetInt32("style", 0);
			c.direct = (uint32)item.GetInt32("direct", 0);
			c.field = item.GetInt32("field", B_FIELD_NONE);
			c.link = std::max<int32>(0, item.GetInt32("link", 0));
			c.field_target = item.GetInt32("field target", 0);
			c.field_form = item.GetInt32("field form", 0);
			c.change = std::max<int32>(0, item.GetInt32("change", 0));
			c.flags = (uint32)item.GetInt32("char flags", 0)
				& (B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS | B_CHAR_ALL_CAPS);
			c.spacing = finite_or(item.GetFloat("spacing", 0), -100, 100, 0);
			c.position = finite_or(item.GetFloat("position", 0), -1638, 1638, 0);
			const char* runText = item.GetString("text", "");
			int32 room = kMaxParagraphChars - total;
			if (room <= 0)
				break;
			BString capped;
			int32 runLength = strlen(runText);
			if (runLength > room) {
				capped.SetTo(runText, utf8_prefix(runText, runLength, room));
				runText = capped.String();
				runLength = capped.Length();
			}
			total += runLength;
			// A field is one U+FFFC in a run of its own; anything else is text.
			if (c.field < B_FIELD_PAGE_NUMBER || c.field > B_FIELD_EQUATION
				|| strcmp(runText, "\xef\xbf\xbc") != 0)
				c.field = B_FIELD_NONE;
			if (c.field == B_FIELD_NONE || c.field == B_FIELD_PAGE_NUMBER
				|| c.field == B_FIELD_PAGE_COUNT)
				c.field_target = 0;
			if (c.field != B_FIELD_REFERENCE || c.field_form < B_REFERENCE_PAGE
				|| c.field_form > B_REFERENCE_DIRECTION)
				c.field_form = 0;
			fData->runs.push_back(BTextRun(runText, c));
		}
		if (fData->runs.empty())
			fData->runs.push_back(BTextRun("", base));
		fData->textValid = false;
		_Join();
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


const paragraph_attributes&
BParagraph::Attributes() const
{
	if (fData == NULL) {
		static const paragraph_attributes sDefault = []() {
			paragraph_attributes a;
			default_paragraph_attributes(&a);
			return a;
		}();
		return sDefault;
	}
	return fData->attributes;
}


void
BParagraph::SetAttributes(const paragraph_attributes& from, uint32 mask)
{
	if (fData == NULL)
		return;
	paragraph_attributes& to = fData->attributes;
	if ((mask & B_PARAGRAPH_ALIGNMENT) != 0)
		to.alignment = from.alignment;
	if ((mask & B_PARAGRAPH_LINE_SPACING) != 0)
		to.line_spacing = from.line_spacing;
	if ((mask & B_PARAGRAPH_SPACE_BEFORE) != 0)
		to.space_before = from.space_before;
	if ((mask & B_PARAGRAPH_SPACE_AFTER) != 0)
		to.space_after = from.space_after;
	if ((mask & B_PARAGRAPH_LEFT_INDENT) != 0)
		to.left_indent = from.left_indent;
	if ((mask & B_PARAGRAPH_RIGHT_INDENT) != 0)
		to.right_indent = from.right_indent;
	if ((mask & B_PARAGRAPH_FIRST_INDENT) != 0)
		to.first_line_indent = from.first_line_indent;
	if ((mask & B_PARAGRAPH_STYLE) != 0)
		to.style = from.style;
	if ((mask & B_PARAGRAPH_LIST) != 0) {
		to.list = from.list;
		to.list_level = std::max((int32)0,
			std::min(from.list_level, (int32)B_LIST_LEVELS - 1));
	}
	if ((mask & B_PARAGRAPH_FLAGS) != 0)
		to.flags = from.flags;
	if ((mask & B_PARAGRAPH_DIRECT) != 0)
		to.direct = from.direct;
	if ((mask & B_PARAGRAPH_CHANGE) != 0)
		to.change = from.change;
	if ((mask & B_PARAGRAPH_SHADING) != 0)
		to.shading = from.shading;
	if ((mask & B_PARAGRAPH_BORDER) != 0) {
		to.border = from.border
			& (B_BORDER_TOP | B_BORDER_LEFT | B_BORDER_BOTTOM | B_BORDER_RIGHT);
		to.border_color = from.border_color;
		to.border_width = from.border_width;
	}
	limit_paragraph_attributes(to);
}


int32
BParagraph::CountTabStops() const
{
	return fData != NULL ? (int32)fData->tabs.size() : 0;
}


tab_stop
BParagraph::TabStopAt(int32 index) const
{
	tab_stop none = { 0, B_TAB_STOP_LEFT };
	if (index < 0 || index >= CountTabStops())
		return none;
	return fData->tabs[index];
}


void
BParagraph::SetTabStops(const tab_stop* stops, int32 count)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL)
			return;
		fData->tabs.clear();
		if (stops == NULL)
			count = 0;
		// Review 3.11: as SetTo() reads them; a position that is not a number
		// would break the sort.
		for (int32 i = 0; i < count
				&& (int32)fData->tabs.size() < kMaxTabStops; i++) {
			tab_stop stop = stops[i];
			if (!finite_in(stop.position, -1440, 14400))
				continue;
			if (stop.kind < B_TAB_STOP_LEFT || stop.kind > B_TAB_STOP_DECIMAL)
				stop.kind = B_TAB_STOP_LEFT;
			fData->tabs.push_back(stop);
		}
		std::sort(fData->tabs.begin(), fData->tabs.end(),
			[](const tab_stop& a, const tab_stop& b) {
				return a.position < b.position;
			});
	} catch (const std::bad_alloc&) {
		return;
	}
}


const char*
BParagraph::Text() const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL)
			return "";
		if (!fData->textValid) {
			fData->text = "";
			for (size_t i = 0; i < fData->runs.size(); i++)
				fData->text << fData->runs[i].Text();
			fData->textValid = true;
		}
		return fData->text.String();
	} catch (const std::bad_alloc&) {
		return "";
	}
}


int32
BParagraph::Length() const
{
	int32 length = 0;
	if (fData == NULL)
		return 0;
	for (size_t i = 0; i < fData->runs.size(); i++)
		length += fData->runs[i].Length();
	return length;
}


int32
BParagraph::CountRuns() const
{
	return fData != NULL ? (int32)fData->runs.size() : 0;
}


const BTextRun*
BParagraph::RunAt(int32 index) const
{
	if (index < 0 || index >= CountRuns())
		return NULL;
	return &fData->runs[index];
}


int32
BParagraph::RunIndexAt(int32 offset) const
{
	int32 start = 0;
	for (int32 i = 0; i < CountRuns(); i++) {
		int32 end = start + fData->runs[i].Length();
		if (offset <= end && (offset > start || i == 0 || end == start))
			return i;
		start = end;
	}
	return CountRuns() - 1;
}


const character_attributes&
BParagraph::AttributesAt(int32 offset) const
{
	if (CountRuns() == 0) {
		static const character_attributes sDefault = []() {
			character_attributes a;
			default_character_attributes(&a);
			return a;
		}();
		return sDefault;
	}
	return fData->runs[RunIndexAt(offset)].Attributes();
}


/*!	Splits the run that holds `offset` so a run starts there; returns the
	index of that run (CountRuns() at the very end).
*/
int32
BParagraph::_SplitRunAt(int32 offset)
{
	int32 start = 0;
	for (int32 i = 0; i < CountRuns(); i++) {
		BTextRun& run = fData->runs[i];
		int32 end = start + run.Length();
		if (offset == start)
			return i;
		if (offset < end) {
			BTextRun tail(run.Text() + (offset - start), run.Attributes());
			run.fText.Truncate(offset - start);
			fData->runs.insert(fData->runs.begin() + i + 1, tail);
			return i + 1;
		}
		start = end;
	}
	return CountRuns();
}


void
BParagraph::_Join()
{
	if (fData == NULL)
		return;
	fData->textValid = false;
	// Empty runs go, except the only one.
	for (int32 i = CountRuns() - 1; i >= 0 && CountRuns() > 1; i--) {
		if (fData->runs[i].Length() == 0)
			fData->runs.erase(fData->runs.begin() + i);
	}
	for (int32 i = CountRuns() - 1; i > 0; i--) {
		BTextRun& before = fData->runs[i - 1];
		const BTextRun& run = fData->runs[i];
		// A field stays one character long.
		if (before.Attributes() == run.Attributes()
			&& run.Attributes().field == B_FIELD_NONE) {
			before.fText << run.Text();
			fData->runs.erase(fData->runs.begin() + i);
		}
	}
}


void
BParagraph::InsertText(int32 offset, const char* text, int32 length,
	const character_attributes& attributes)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || text == NULL || length == 0)
			return;
		if (length < 0)
			length = strlen(text);
		int32 room = kMaxParagraphChars - Length();
		if (room <= 0)
			return;
		if (length > room)
			length = utf8_prefix(text, length, room);
		if (length <= 0)
			return;
		offset = std::max((int32)0, std::min(offset, Length()));
		fData->textValid = false;
		// A field is one U+FFFC; text typed next to it is plain text.
		character_attributes look = attributes;
		if (look.field != B_FIELD_NONE
			&& (length != 3 || memcmp(text, "\xEF\xBF\xBC", 3) != 0)) {
			look.field = B_FIELD_NONE;
			look.field_target = 0;
			look.field_form = 0;
		}
		// An empty paragraph takes the look of the typed text.
		if (Length() == 0) {
			fData->runs.clear();
			fData->runs.push_back(BTextRun("", look));
			fData->runs[0].fText.SetTo(text, length);
			return;
		}
		int32 index = _SplitRunAt(offset);
		BTextRun run("", look);
		run.fText.SetTo(text, length);
		fData->runs.insert(fData->runs.begin() + index, run);
		_Join();
	} catch (const std::bad_alloc&) {
		return;
	}
}


void
BParagraph::DeleteText(int32 offset, int32 length)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		offset = std::max((int32)0, std::min(offset, Length()));
		length = std::min(length, Length() - offset);
		if (length <= 0)
			return;
		// The look stays when the paragraph becomes empty.
		character_attributes kept = AttributesAt(offset + 1 <= Length()
			? offset + 1 : offset);
		int32 first = _SplitRunAt(offset);
		int32 last = _SplitRunAt(offset + length);
		fData->runs.erase(fData->runs.begin() + first,
			fData->runs.begin() + last);
		if (fData->runs.empty())
			fData->runs.push_back(BTextRun("", kept));
		_Join();
	} catch (const std::bad_alloc&) {
		return;
	}
}


void
BParagraph::SetCharacterAttributes(int32 offset, int32 length,
	const character_attributes& attributes, uint32 mask)
{
	offset = std::max((int32)0, std::min(offset, Length()));
	length = std::min(length, Length() - offset);
	if (length <= 0) {
		// An empty paragraph: the look of what is typed next.
		if (Length() == 0 && CountRuns() > 0)
			apply_character(fData->runs[0].fAttributes, attributes, mask);
		return;
	}
	int32 first = _SplitRunAt(offset);
	int32 last = _SplitRunAt(offset + length);
	for (int32 i = first; i < last; i++)
		apply_character(fData->runs[i].fAttributes, attributes, mask);
	_Join();
}


BParagraph*
BParagraph::Split(int32 offset)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		offset = std::max((int32)0, std::min(offset, Length()));
		character_attributes look = AttributesAt(offset);
		BParagraph* tail = new(std::nothrow) BParagraph(look);
		if (tail == NULL)
			return NULL;
		if (fData == NULL || tail->fData == NULL) {
			delete tail;
			return NULL;
		}
		tail->fData->attributes = fData->attributes;
		tail->fData->tabs = fData->tabs;
		int32 index = _SplitRunAt(offset);
		if (index < CountRuns()) {
			tail->fData->runs.assign(fData->runs.begin() + index,
				fData->runs.end());
			fData->runs.erase(fData->runs.begin() + index, fData->runs.end());
		}
		if (fData->runs.empty())
			fData->runs.push_back(BTextRun("", look));
		_Join();
		tail->_Join();
		return tail;
	} catch (const std::bad_alloc&) {
		return NULL;
	}
}


void
BParagraph::Append(const BParagraph& other)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || other.Length() == 0)
			return;
		if (Length() == 0)
			fData->runs.clear();
		for (int32 i = 0; i < other.CountRuns(); i++)
			fData->runs.push_back(other.fData->runs[i]);
		_Join();
	} catch (const std::bad_alloc&) {
		return;
	}
}


void BParagraph::_ReservedParagraph1() {}
void BParagraph::_ReservedParagraph2() {}
void BParagraph::_ReservedParagraph3() {}
void BParagraph::_ReservedParagraph4() {}


}	// namespace BDocumentKit
