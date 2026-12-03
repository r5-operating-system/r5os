/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Paragraph.h>

#include <Message.h>

#include <document/TextRun.h>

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
	// Only bold, italic, underline and strikeout are kept in face.
	to.face &= B_BOLD_FACE | B_ITALIC_FACE | B_UNDERSCORE_FACE
		| B_STRIKEOUT_FACE;
}


BParagraph::BParagraph(const character_attributes& attributes)
	:
	BBlock(B_PARAGRAPH_BLOCK),
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData == NULL)
		return;
	default_paragraph_attributes(&fData->attributes);
	fData->runs.push_back(BTextRun("", attributes));
	fData->textValid = false;
}


BParagraph::BParagraph(const BParagraph& other)
	:
	BBlock(B_PARAGRAPH_BLOCK),
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData == NULL || other.fData == NULL)
		return;
	fData->attributes = other.fData->attributes;
	fData->tabs = other.fData->tabs;
	fData->runs = other.fData->runs;
	fData->textValid = false;
}


BParagraph::~BParagraph()
{
	delete fData;
}


BBlock*
BParagraph::Clone() const
{
	return new(std::nothrow) BParagraph(*this);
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
		if (status == B_OK)
			status = archive->AddMessage("run", &item);
	}
	return status;
}


status_t
BParagraph::SetTo(const BMessage* archive)
{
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
	a.line_spacing = archive->GetFloat("line spacing", a.line_spacing);
	a.space_before = archive->GetFloat("space before", a.space_before);
	a.space_after = archive->GetFloat("space after", a.space_after);
	a.left_indent = archive->GetFloat("left indent", a.left_indent);
	a.right_indent = archive->GetFloat("right indent", a.right_indent);
	a.first_line_indent = archive->GetFloat("first indent",
		a.first_line_indent);

	fData->tabs.clear();
	float position;
	for (int32 i = 0; archive->FindFloat("tab", i, &position) == B_OK; i++) {
		tab_stop stop;
		stop.position = position;
		stop.kind = archive->GetInt32("tab kind", i, B_TAB_STOP_LEFT);
		fData->tabs.push_back(stop);
	}

	character_attributes base;
	default_character_attributes(&base);
	if (!fData->runs.empty())
		base = fData->runs[0].Attributes();
	fData->runs.clear();
	BMessage item;
	for (int32 i = 0; archive->FindMessage("run", i, &item) == B_OK; i++) {
		character_attributes c = base;
		const char* value;
		if (item.FindString("family", &value) == B_OK)
			strlcpy(c.family, value, sizeof(c.family));
		c.face = (uint16)item.GetInt32("face", 0) & (B_BOLD_FACE
			| B_ITALIC_FACE | B_UNDERSCORE_FACE | B_STRIKEOUT_FACE);
		c.size = item.GetFloat("size", c.size);
		if (c.size <= 0)
			c.size = base.size;
		c.color = item.GetColor("color", c.color);
		c.highlight = item.GetColor("highlight", make_color(255, 255, 255, 0));
		if (item.FindString("language", &value) == B_OK)
			strlcpy(c.language, value, sizeof(c.language));
		fData->runs.push_back(BTextRun(item.GetString("text", ""), c));
	}
	if (fData->runs.empty())
		fData->runs.push_back(BTextRun("", base));
	fData->textValid = false;
	_Join();
	return B_OK;
}


const paragraph_attributes&
BParagraph::Attributes() const
{
	return fData->attributes;
}


void
BParagraph::SetAttributes(const paragraph_attributes& from, uint32 mask)
{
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
}


int32
BParagraph::CountTabStops() const
{
	return (int32)fData->tabs.size();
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
	fData->tabs.clear();
	for (int32 i = 0; i < count; i++)
		fData->tabs.push_back(stops[i]);
	std::sort(fData->tabs.begin(), fData->tabs.end(),
		[](const tab_stop& a, const tab_stop& b) {
			return a.position < b.position;
		});
}


const char*
BParagraph::Text() const
{
	if (!fData->textValid) {
		fData->text = "";
		for (size_t i = 0; i < fData->runs.size(); i++)
			fData->text << fData->runs[i].Text();
		fData->textValid = true;
	}
	return fData->text.String();
}


int32
BParagraph::Length() const
{
	int32 length = 0;
	for (size_t i = 0; i < fData->runs.size(); i++)
		length += fData->runs[i].Length();
	return length;
}


int32
BParagraph::CountRuns() const
{
	return (int32)fData->runs.size();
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
	fData->textValid = false;
	// Empty runs go, except the only one.
	for (int32 i = CountRuns() - 1; i >= 0 && CountRuns() > 1; i--) {
		if (fData->runs[i].Length() == 0)
			fData->runs.erase(fData->runs.begin() + i);
	}
	for (int32 i = CountRuns() - 1; i > 0; i--) {
		BTextRun& before = fData->runs[i - 1];
		const BTextRun& run = fData->runs[i];
		if (before.Attributes() == run.Attributes()) {
			before.fText << run.Text();
			fData->runs.erase(fData->runs.begin() + i);
		}
	}
}


void
BParagraph::InsertText(int32 offset, const char* text, int32 length,
	const character_attributes& attributes)
{
	if (text == NULL || length == 0)
		return;
	if (length < 0)
		length = strlen(text);
	offset = std::max((int32)0, std::min(offset, Length()));
	fData->textValid = false;
	// An empty paragraph takes the look of the typed text.
	if (Length() == 0) {
		fData->runs.clear();
		fData->runs.push_back(BTextRun("", attributes));
		fData->runs[0].fText.SetTo(text, length);
		return;
	}
	int32 index = _SplitRunAt(offset);
	BTextRun run("", attributes);
	run.fText.SetTo(text, length);
	fData->runs.insert(fData->runs.begin() + index, run);
	_Join();
}


void
BParagraph::DeleteText(int32 offset, int32 length)
{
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
}


void
BParagraph::SetCharacterAttributes(int32 offset, int32 length,
	const character_attributes& attributes, uint32 mask)
{
	offset = std::max((int32)0, std::min(offset, Length()));
	length = std::min(length, Length() - offset);
	if (length <= 0) {
		// An empty paragraph: the look of what is typed next.
		if (Length() == 0)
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
	offset = std::max((int32)0, std::min(offset, Length()));
	character_attributes look = AttributesAt(offset);
	BParagraph* tail = new(std::nothrow) BParagraph(look);
	if (tail == NULL)
		return NULL;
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
}


void
BParagraph::Append(const BParagraph& other)
{
	if (other.Length() == 0)
		return;
	if (Length() == 0)
		fData->runs.clear();
	for (int32 i = 0; i < other.CountRuns(); i++)
		fData->runs.push_back(other.fData->runs[i]);
	_Join();
}


void BParagraph::_ReservedParagraph1() {}
void BParagraph::_ReservedParagraph2() {}
void BParagraph::_ReservedParagraph3() {}
void BParagraph::_ReservedParagraph4() {}


}	// namespace BDocumentKit
