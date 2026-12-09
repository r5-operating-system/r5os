/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Document.h>

#include <ByteOrder.h>
#include <DataIO.h>
#include <Font.h>
#include <Message.h>
#include <TextView.h>

#include <document/ContentsBlock.h>
#include <document/DocumentLimits.h>
#include <document/Equation.h>
#include <document/Flow.h>
#include <document/ListNumbering.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <unicode/ubrk.h>
#include <unicode/utext.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <new>
#include <set>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "private/EquationTree.h"


namespace BDocumentKit {


// A round 1 position is a place in the body.
static inline document_location
location_of(const document_position& position)
{
	document_location location = {};
	location.section = position.section;
	location.block = position.block;
	location.offset = position.offset;
	location.flow = B_BODY_FLOW;
	return location;
}


static inline document_extent
extent_of(const document_range& range)
{
	document_extent extent;
	extent.start = location_of(range.start);
	extent.end = location_of(range.end);
	return extent;
}


static inline document_position
position_of(const document_location& location)
{
	document_position position;
	position.section = location.section;
	position.block = location.block;
	position.offset = location.offset;
	return position;
}


static inline document_range
range_of(const document_extent& extent)
{
	document_range range;
	range.start = position_of(extent.start);
	range.end = position_of(extent.end);
	return range;
}


struct ListEntry {
	int32					id;
	list_format				levels[B_LIST_LEVELS];
};


struct LinkEntry {
	int32					id;
	BString					url;
};


struct BookmarkEntry {
	int32					id;
	BString					name;
};


struct NoteEntry {
	int32					id;
	note_kind				kind;
	BFlow*					flow;
};


// Format version 4.
struct ChangeEntry {
	int32					id;
	uint32					what;
	BString					author;
	time_t					when;
	bool					hasCharacter;
	character_attributes	character;
	bool					hasParagraph;
	paragraph_attributes	paragraph;
};


struct CommentEntry {
	int32					id;
	BString					author;
	time_t					when;
	BString					text;
	int32					parent;
	bool					resolved;
};


// Format version 5.
struct KeptMarkup {
	BString					format;
	BString					markup;
	BString					links;
};


struct KeptEntry {
	int32					id;
	BString					text;
	uint32					flags;
	std::vector<KeptMarkup>	markup;
};


// Format version 7. The Office Math is what the archive holds; it is
// written when the equation changes, not for every edit.
struct EquationEntry {
	int32					id;
	BEquation				equation;
	BString					officeMath;
};


struct KeptPart {
	BString					format;
	BString					path;
	BString					type;
	BString					reference;
	std::vector<char>		data;
};


struct BDocument::Data {
	BString					title;
	BString					author;
	BString					language;
	BString					status;
	BString					subject;
	BString					keywords;
	character_attributes	text;
	std::vector<BSection*>	sections;
	std::vector<BStyle*>	styles;
	int32					nextStyle;
	std::vector<ListEntry>	lists;
	int32					nextList;
	// Format version 3.
	std::vector<LinkEntry>	links;
	int32					nextLink;
	std::vector<BookmarkEntry> bookmarks;
	int32					nextBookmark;
	std::vector<NoteEntry>	notes;
	int32					nextNote;
	// Round 5: words may be broken at the end of a line.
	bool					hyphenation;
	// Format version 4.
	bool					trackChanges;
	std::vector<ChangeEntry> changes;
	int32					nextChange;
	std::vector<CommentEntry> comments;
	int32					nextComment;
	// Format version 5.
	std::vector<KeptEntry>	kept;
	int32					nextKept;
	std::vector<KeptPart>	keptParts;
	// Format version 7.
	std::vector<EquationEntry> equations;
	int32					nextEquation;
	BString					watermark;
	watermark_format		watermarkFormat;
	// Fields of a newer writer that this library does not know.
	BMessage				extra;
	// Review 5.9: see StyleRevision().
	uint32					styleRevision;

	Data()
		:
		nextStyle(1),
		nextList(1),
		nextLink(1),
		nextBookmark(1),
		nextNote(1),
		hyphenation(false),
		trackChanges(false),
		nextChange(1),
		nextComment(1),
		nextKept(1),
		nextEquation(1),
		styleRevision(0)
	{
		default_watermark_format(&watermarkFormat);
	}

	uint64 KeptBytes() const
	{
		uint64 bytes = 0;
		for (size_t i = 0; i < kept.size(); i++) {
			bytes += kept[i].text.Length();
			for (size_t m = 0; m < kept[i].markup.size(); m++) {
				bytes += kept[i].markup[m].markup.Length()
					+ kept[i].markup[m].links.Length();
			}
		}
		for (size_t i = 0; i < keptParts.size(); i++)
			bytes += keptParts[i].data.size();
		for (size_t i = 0; i < equations.size(); i++) {
			// Check of round 8, N8: the MathML is kept too, and
			// _SetShared() counts it.
			bytes += equations[i].officeMath.Length()
				+ EquationAccess::Tree(equations[i].equation).mathML.size();
		}
		return bytes;
	}
};


// Ids read from a file stay far below INT32_MAX, so id + 1 and the next
// id never overflow, however many objects are added later.
static const int32 kMaxDocumentId = 0x3fffffff;


static bool
valid_id(int32 id)
{
	return id > 0 && id <= kMaxDocumentId;
}


static int32
clamp_next_id(int32 next)
{
	return std::max<int32>(1, std::min<int32>(next, kMaxDocumentId + 1));
}


static const char* kKnownFields[] = { "r5:version", "title", "author",
	"language", "status", "subject", "keywords", "text", "section", "style",
	"next style", "list",
	"next list", "link", "next link", "bookmark", "next bookmark", "note",
	"next note", "hyphenation", "track changes", "change", "next change",
	"comment", "next comment", "kept", "next kept", "kept part", "watermark",
	"equation", "next equation", NULL };


static void
clear_styles(std::vector<BStyle*>& styles)
{
	for (size_t i = 0; i < styles.size(); i++)
		delete styles[i];
	styles.clear();
}


static void
clear_sections(std::vector<BSection*>& sections)
{
	for (size_t i = 0; i < sections.size(); i++)
		delete sections[i];
	sections.clear();
}


static void
clear_notes(std::vector<NoteEntry>& notes)
{
	for (size_t i = 0; i < notes.size(); i++)
		delete notes[i].flow;
	notes.clear();
}


BDocument::BDocument(const page_setup& setup,
	const character_attributes& text)
	:
	fData(new(std::nothrow) Data)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (int32 i = 0; i < 4; i++)
			_reserved[i] = 0;
		if (fData == NULL)
			return;
		fData->text = text;
		_StylesChanged();
		BSection* section = new(std::nothrow) BSection(setup);
		BParagraph* paragraph = new(std::nothrow) BParagraph(text);
		if (section == NULL || section->InitCheck() != B_OK
			|| paragraph == NULL) {
			delete section;
			delete paragraph;
			return;
		}
		section->AddBlock(paragraph);
		fData->sections.push_back(section);
		_EnsureParagraphs();
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BDocument::BDocument(const BDocument& other)
	:
	fData(new(std::nothrow) Data)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (int32 i = 0; i < 4; i++)
			_reserved[i] = 0;
		*this = other;
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BDocument::~BDocument()
{
	if (fData != NULL) {
		clear_sections(fData->sections);
		clear_styles(fData->styles);
		clear_notes(fData->notes);
	}
	delete fData;
}


BDocument&
BDocument::operator=(const BDocument& other)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (this == &other || fData == NULL || other.fData == NULL)
			return *this;
		_StylesChanged();
		fData->title = other.fData->title;
		fData->author = other.fData->author;
		fData->language = other.fData->language;
		fData->status = other.fData->status;
		fData->subject = other.fData->subject;
		fData->keywords = other.fData->keywords;
		fData->hyphenation = other.fData->hyphenation;
		fData->trackChanges = other.fData->trackChanges;
		fData->changes = other.fData->changes;
		fData->nextChange = other.fData->nextChange;
		fData->comments = other.fData->comments;
		fData->nextComment = other.fData->nextComment;
		fData->kept = other.fData->kept;
		fData->nextKept = other.fData->nextKept;
		fData->keptParts = other.fData->keptParts;
		fData->equations = other.fData->equations;
		fData->nextEquation = other.fData->nextEquation;
		fData->watermark = other.fData->watermark;
		fData->watermarkFormat = other.fData->watermarkFormat;
		fData->text = other.fData->text;
		fData->extra = other.fData->extra;
		bool failed = false;
		clear_sections(fData->sections);
		for (size_t i = 0; i < other.fData->sections.size(); i++) {
			BSection* section
				= new(std::nothrow) BSection(*other.fData->sections[i]);
			if (section == NULL || section->InitCheck() != B_OK) {
				delete section;
				failed = true;
				break;
			}
			fData->sections.push_back(section);
		}
		clear_styles(fData->styles);
		for (size_t i = 0; !failed && i < other.fData->styles.size(); i++) {
			BStyle* style = new(std::nothrow) BStyle(*other.fData->styles[i]);
			if (style == NULL) {
				failed = true;
				break;
			}
			fData->styles.push_back(style);
		}
		fData->nextStyle = other.fData->nextStyle;
		fData->lists = other.fData->lists;
		fData->nextList = other.fData->nextList;
		fData->links = other.fData->links;
		fData->nextLink = other.fData->nextLink;
		fData->bookmarks = other.fData->bookmarks;
		fData->nextBookmark = other.fData->nextBookmark;
		clear_notes(fData->notes);
		for (size_t i = 0; !failed && i < other.fData->notes.size(); i++) {
			NoteEntry note = other.fData->notes[i];
			note.flow = new(std::nothrow) BFlow(*note.flow);
			if (note.flow == NULL) {
				failed = true;
				break;
			}
			fData->notes.push_back(note);
		}
		fData->nextNote = other.fData->nextNote;
		if (failed) {
			// Not a half copy: InitCheck() reports B_NO_MEMORY.
			clear_sections(fData->sections);
			clear_styles(fData->styles);
			clear_notes(fData->notes);
		}
		return *this;
	} catch (const std::bad_alloc&) {
		return *this;
	}
}


// The layout of BTextView::FlattenRunArray() (Be Book, "BTextView"): a
// 12 byte header (magic 'Ali!', version 0, count) and 148 bytes a run.
static const size_t kFlattenedRunsHeader = 12;
static const size_t kFlattenedRunSize = 148;
static const int32 kMaxFlattenedRuns = 1000000;


text_run_array*
unflatten_run_array(const void* data, size_t size)
{
	if (data == NULL || size < kFlattenedRunsHeader)
		return NULL;
	const uint8* bytes = static_cast<const uint8*>(data);
	uint32 magic;
	uint32 version;
	int32 count;
	memcpy(&magic, bytes, 4);
	memcpy(&version, bytes + 4, 4);
	memcpy(&count, bytes + 8, 4);
	magic = B_BENDIAN_TO_HOST_INT32(magic);
	version = B_BENDIAN_TO_HOST_INT32(version);
	count = B_BENDIAN_TO_HOST_INT32(count);
	if (magic != 'Ali!' || version != 0 || count < 0
		|| count > kMaxFlattenedRuns
		|| (size - kFlattenedRunsHeader) / kFlattenedRunSize
			< static_cast<size_t>(count)) {
		return NULL;
	}
	// The font names are fixed fields that must end in NUL, or the font
	// lookup reads on past them (code review, 9 Dec 2026).
	for (int32 i = 0; i < count; i++) {
		const uint8* run = bytes + kFlattenedRunsHeader
			+ (size_t)i * kFlattenedRunSize;
		const uint8* family = run + 4;
		const uint8* style = family + sizeof(font_family);
		if (memchr(family, 0, sizeof(font_family)) == NULL
			|| memchr(style, 0, sizeof(font_style)) == NULL)
			return NULL;
	}
	return BTextView::UnflattenRunArray(data);
}


status_t
BDocument::InitCheck() const
{
	if (fData == NULL || fData->sections.empty())
		return B_NO_MEMORY;
	return B_OK;
}


const char* BDocument::Title() const { return fData->title.String(); }
void BDocument::SetTitle(const char* title) { fData->title = title; }
const char* BDocument::Author() const { return fData->author.String(); }
void BDocument::SetAuthor(const char* author) { fData->author = author; }
const char* BDocument::Language() const { return fData->language.String(); }
void BDocument::SetLanguage(const char* language)
	{ fData->language = language; }
const char* BDocument::Status() const { return fData->status.String(); }
void BDocument::SetStatus(const char* status) { fData->status = status; }
const char* BDocument::Subject() const { return fData->subject.String(); }
void BDocument::SetSubject(const char* subject) { fData->subject = subject; }
const char* BDocument::Keywords() const { return fData->keywords.String(); }
void BDocument::SetKeywords(const char* keywords)
	{ fData->keywords = keywords; }
bool BDocument::Hyphenation() const { return fData->hyphenation; }
void BDocument::SetHyphenation(bool hyphenate)
	{ fData->hyphenation = hyphenate; }
void
BDocument::_CopyReview(const BDocument& other)
{
	if (fData == NULL || other.fData == NULL)
		return;
	fData->trackChanges = other.fData->trackChanges;
	fData->changes = other.fData->changes;
	fData->nextChange = other.fData->nextChange;
	fData->comments = other.fData->comments;
	fData->nextComment = other.fData->nextComment;
}


status_t
BDocument::_CopyShared(const BDocument& other)
{
	if (this == &other)
		return B_OK;
	_StylesChanged();
	if (fData == NULL || other.fData == NULL)
		return B_NO_MEMORY;
	fData->language = other.fData->language;
	fData->hyphenation = other.fData->hyphenation;
	fData->trackChanges = other.fData->trackChanges;
	fData->changes = other.fData->changes;
	fData->nextChange = other.fData->nextChange;
	fData->comments = other.fData->comments;
	fData->nextComment = other.fData->nextComment;
	// _ArchiveShared() writes these too: without them an edit of a few
	// blocks would lose them (round 8).
	fData->kept = other.fData->kept;
	fData->nextKept = other.fData->nextKept;
	fData->equations = other.fData->equations;
	fData->nextEquation = other.fData->nextEquation;
	fData->text = other.fData->text;
	clear_styles(fData->styles);
	for (size_t i = 0; i < other.fData->styles.size(); i++) {
		BStyle* style = new(std::nothrow) BStyle(*other.fData->styles[i]);
		if (style == NULL)
			return B_NO_MEMORY;
		fData->styles.push_back(style);
	}
	fData->nextStyle = other.fData->nextStyle;
	fData->lists = other.fData->lists;
	fData->nextList = other.fData->nextList;
	fData->links = other.fData->links;
	fData->nextLink = other.fData->nextLink;
	fData->bookmarks = other.fData->bookmarks;
	fData->nextBookmark = other.fData->nextBookmark;
	clear_notes(fData->notes);
	for (size_t i = 0; i < other.fData->notes.size(); i++) {
		NoteEntry note = other.fData->notes[i];
		note.flow = new(std::nothrow) BFlow(*note.flow);
		if (note.flow == NULL)
			return B_NO_MEMORY;
		fData->notes.push_back(note);
	}
	fData->nextNote = other.fData->nextNote;
	return B_OK;
}


bool BDocument::TrackChanges() const { return fData->trackChanges; }
void BDocument::SetTrackChanges(bool track)
	{ fData->trackChanges = track; }


const character_attributes&
BDocument::DefaultAttributes() const
{
	return fData->text;
}


void
BDocument::SetDefaultAttributes(const character_attributes& attributes)
{
	fData->text = attributes;
	_StylesChanged();
}


uint32
BDocument::StyleRevision() const
{
	return fData != NULL ? fData->styleRevision : 0;
}


/*!	A new revision, never used by any document before, so a document
	that another is copied into does not get that one's number back.
*/
void
BDocument::_StylesChanged()
{
	static std::atomic<uint32> sRevision(0);
	if (fData != NULL)
		fData->styleRevision = ++sRevision;
}


int32
BDocument::CountSections() const
{
	return (int32)fData->sections.size();
}


BSection*
BDocument::SectionAt(int32 index) const
{
	if (index < 0 || index >= CountSections())
		return NULL;
	return fData->sections[index];
}


status_t
BDocument::AddSection(BSection* section, int32 index)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (section == NULL)
			return B_BAD_VALUE;
		if (index < 0 || index > CountSections())
			index = CountSections();
		fData->sections.insert(fData->sections.begin() + index, section);
		_EnsureParagraphs();
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


BSection*
BDocument::RemoveSection(int32 index)
{
	if (index < 0 || index >= CountSections())
		return NULL;
	BSection* section = fData->sections[index];
	fData->sections.erase(fData->sections.begin() + index);
	return section;
}


BParagraph*
BDocument::ParagraphAt(int32 section, int32 block) const
{
	BSection* s = SectionAt(section);
	if (s == NULL)
		return NULL;
	BBlock* b = s->BlockAt(block);
	if (b == NULL || b->Kind() != B_PARAGRAPH_BLOCK)
		return NULL;
	return static_cast<BParagraph*>(b);
}


document_position
BDocument::Start() const
{
	return position_of(StartLocation());
}


document_position
BDocument::End() const
{
	return position_of(EndLocation());
}


void
BDocument::GetText(const document_range& range, BString* text) const
{
	GetText(extent_of(range), text);
}


status_t
BDocument::CopyRange(const document_range& range, BDocument* fragment) const
{
	return CopyRange(extent_of(range), fragment);
}


document_location
BDocument::StartLocation() const
{
	document_location position = { 0, 0, 0 };
	return position;
}


document_location
BDocument::EndLocation() const
{
	document_location position = { 0, 0, 0 };
	if (CountSections() == 0)
		return position;
	position.section = CountSections() - 1;
	BSection* section = SectionAt(position.section);
	position.block = section->CountBlocks() > 0
		? section->CountBlocks() - 1 : 0;
	BParagraph* paragraph = ParagraphAt(position.section, position.block);
	position.offset = paragraph != NULL ? paragraph->Length() : 0;
	return position;
}


status_t
BDocument::CopyRange(const document_extent& range, BDocument* fragment) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || fragment == NULL || fragment->fData == NULL)
			return B_BAD_VALUE;
		if (CountSections() == 0)
			return B_BAD_VALUE;
		document_extent r = range;
		if (compare_positions(r.end, r.start) < 0)
			std::swap(r.start, r.end);
		if (r.start.flow == B_NOTE_FLOW)
			r.start.section = r.end.section = 0;

		BSection* first = SectionAt(r.start.section);
		if (first == NULL
			|| (r.start.flow != B_NOTE_FLOW && first->Flow(r.start.flow) == NULL))
			return B_BAD_VALUE;
		BFlow* cell = NULL;
		if (r.start.cell != 0 || r.start.flow == B_NOTE_FLOW) {
			// In one cell of a table or in one note: block numbers are those
			// in that flow.
			cell = FlowAt(r.start);
			if (cell == NULL || r.end.flow != r.start.flow
				|| r.end.note != r.start.note || r.end.cell != r.start.cell
				|| (r.start.cell != 0 && r.end.block != r.start.block))
				return B_BAD_VALUE;
			r.end.section = r.start.section;
			r.start.block = position_block(r.start);
			r.end.block = position_block(r.end);
		}
		int32 flow = r.start.flow;
		if (flow != B_BODY_FLOW)
			r.end.section = r.start.section;
		clear_sections(fragment->fData->sections);
		fragment->fData->text = fData->text;
		// The styles and lists go along, so a paste in another document finds
		// its styles by name. Review 5.13: copied, not archived and read back.
		fragment->_CopyShared(*this);
		BSection* out = new(std::nothrow) BSection(first->PageSetup());
		if (out == NULL || out->InitCheck() != B_OK) {
			delete out;
			return B_NO_MEMORY;
		}
		fragment->fData->sections.push_back(out);

		for (int32 s = r.start.section; s <= r.end.section; s++) {
			BSection* section = SectionAt(s);
			if (section == NULL)
				break;
			BFlow* from = cell != NULL ? cell : section->Flow(flow);
			if (from == NULL)
				break;
			int32 firstBlock = s == r.start.section ? r.start.block : 0;
			int32 lastBlock = s == r.end.section ? r.end.block
				: from->CountBlocks() - 1;
			for (int32 b = firstBlock; b <= lastBlock; b++) {
				BBlock* block = from->BlockAt(b);
				if (block == NULL)
					break;
				BBlock* copy = block->Clone();
				if (copy == NULL)
					return B_NO_MEMORY;
				if (copy->Kind() == B_PARAGRAPH_BLOCK) {
					BParagraph* paragraph = static_cast<BParagraph*>(copy);
					int32 length = paragraph->Length();
					int32 to = (s == r.end.section && b == lastBlock)
						? std::min(r.end.offset, length) : length;
					int32 from = (s == r.start.section && b == firstBlock)
						? std::max<int32>(0, std::min(r.start.offset, length)) : 0;
					if (to < length)
						paragraph->DeleteText(to, length - to);
					if (from > 0)
						paragraph->DeleteText(0, from);
				}
				out->AddBlock(copy);
			}
		}
		if (out->CountBlocks() == 0) {
			BParagraph* empty = new(std::nothrow) BParagraph(fData->text);
			if (empty == NULL)
				return B_NO_MEMORY;
			out->AddBlock(empty);
		}
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


//! A lower-case Roman number, as endnotes are numbered.
static BString
roman_text(int32 value)
{
	static const char* kDigits[] = { "m", "cm", "d", "cd", "c", "xc", "l",
		"xl", "x", "ix", "v", "iv", "i" };
	static const int32 kValues[] = { 1000, 900, 500, 400, 100, 90, 50, 40,
		10, 9, 5, 4, 1 };
	BString text;
	for (int32 i = 0; i < 13; i++) {
		while (value >= kValues[i]) {
			text << kDigits[i];
			value -= kValues[i];
		}
	}
	return text;
}


//! The headings a table of contents lists, a line each, indented by level.
static void
append_contents_text(const BDocument* document,
	const BContentsBlock* contents, BString* text)
{
	bool first = true;
	if (contents->Title()[0] != '\0') {
		*text << contents->Title();
		first = false;
	}
	for (int32 s = 0; s < document->CountSections(); s++) {
		BSection* section = document->SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			BParagraph* heading = document->ParagraphAt(s, b);
			const BStyle* style = heading != NULL
				? document->FindStyle(heading->Attributes().style) : NULL;
			if (style == NULL || strncmp(style->Name(), "Heading ", 8) != 0)
				continue;
			int32 level = atoi(style->Name() + 8);
			if (level < 1 || level > contents->Format().levels)
				continue;
			if (!first)
				*text << '\n';
			first = false;
			for (int32 i = 1; i < level; i++)
				*text << "  ";
			BString line(heading->Text());
			line.ReplaceAll("\xef\xbf\xbc", "");
			*text << line;
		}
	}
}


//! The paragraphs of a text box, a line each.
static void
append_flow_text(const BFlow* flow, BString* text)
{
	bool first = true;
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		if (!first)
			*text << '\n';
		first = false;
		BString line(static_cast<BParagraph*>(flow->BlockAt(b))->Text());
		line.ReplaceAll("\xef\xbf\xbc", "");
		*text << line;
	}
}


//! The text of a table: its cells separated by tabs, a row per line.
static void
append_table_text(const BTable* table, BString* text)
{
	for (int32 r = 0; r < table->CountRows(); r++) {
		if (r > 0)
			*text << '\n';
		for (int32 c = 0; c < table->CountColumns(); c++) {
			if (c > 0)
				*text << '\t';
			BFlow* cell = table->CellAt(r, c);
			bool first = true;
			for (int32 b = 0; b < cell->CountBlocks(); b++) {
				BBlock* block = cell->BlockAt(b);
				if (block->Kind() != B_PARAGRAPH_BLOCK)
					continue;
				if (!first)
					*text << ' ';
				first = false;
				*text << static_cast<BParagraph*>(block)->Text();
			}
		}
	}
}


void
BDocument::GetText(const document_extent& range, BString* text) const
{
	if (text == NULL)
		return;
	text->Truncate(0);
	document_extent ordered = range;
	if (compare_positions(ordered.end, ordered.start) < 0)
		std::swap(ordered.start, ordered.end);
	if (ordered.start.cell != 0 || ordered.start.flow == B_NOTE_FLOW) {
		// In one cell of a table, or in one note.
		BFlow* cell = FlowAt(ordered.start);
		if (cell == NULL || ordered.end.cell != ordered.start.cell
			|| ordered.end.flow != ordered.start.flow
			|| ordered.end.note != ordered.start.note
			|| (ordered.start.cell != 0
				&& ordered.end.block != ordered.start.block))
			return;
		int32 firstBlock = position_block(ordered.start);
		int32 lastBlock = position_block(ordered.end);
		if (lastBlock < firstBlock)
			std::swap(firstBlock, lastBlock);
		for (int32 b = firstBlock; b <= lastBlock; b++) {
			BBlock* block = cell->BlockAt(b);
			if (b != firstBlock)
				*text << '\n';
			if (block == NULL || block->Kind() != B_PARAGRAPH_BLOCK)
				continue;
			BParagraph* paragraph = static_cast<BParagraph*>(block);
			int32 length = paragraph->Length();
			int32 from = b == firstBlock ? ordered.start.offset : 0;
			int32 to = b == lastBlock ? ordered.end.offset : length;
			from = std::max<int32>(0, std::min(from, length));
			to = std::max<int32>(0, std::min(to, length));
			if (to > from)
				text->Append(paragraph->Text() + from, to - from);
		}
		return;
	}
	int32 flow = ordered.start.flow;
	int32 lastSection = flow == B_BODY_FLOW ? ordered.end.section
		: ordered.start.section;
	for (int32 s = ordered.start.section; s <= lastSection; s++) {
		BFlow* blocks = FlowAt(s, flow);
		if (blocks == NULL)
			break;
		int32 first = s == ordered.start.section ? ordered.start.block : 0;
		int32 last = s == ordered.end.section ? ordered.end.block
			: blocks->CountBlocks() - 1;
		for (int32 b = first; b <= last; b++) {
			document_location at = { s, b, 0, flow, 0, 0 };
			BParagraph* paragraph = ParagraphAt(at);
			if (b != first || s != ordered.start.section)
				*text << '\n';
			if (paragraph == NULL) {
				BBlock* block = blocks->BlockAt(b);
				if (block != NULL && block->Kind() == B_TABLE_BLOCK)
					append_table_text(static_cast<BTable*>(block), text);
				else if (count_block_flows(block) == 1)
					append_flow_text(block_flow_at(block, 0), text);
				continue;
			}
			int32 length = paragraph->Length();
			int32 from = (s == ordered.start.section && b == first)
				? std::max<int32>(0, std::min(ordered.start.offset, length))
				: 0;
			int32 to = (s == ordered.end.section && b == last)
				? std::max<int32>(0, std::min(ordered.end.offset, length))
				: length;
			if (to > from)
				text->Append(paragraph->Text() + from, to - from);
		}
	}
}


int32
BDocument::CountWords() const
{
	// Review 4.18: the words that are there: not hidden text, and not text
	// deleted with track changes.
	BString all;
	std::function<void(const BFlow*, int32)> add
		= [&](const BFlow* flow, int32 depth) {
		if (flow == NULL || depth > kMaxNestingDepth)
			return;
		for (int32 b = 0; b < flow->CountBlocks(); b++) {
			const BBlock* block = flow->BlockAt(b);
			if (block->Kind() != B_PARAGRAPH_BLOCK) {
				for (int32 c = 0; c < count_block_flows(block); c++)
					add(block_flow_at(block, c), depth + 1);
				continue;
			}
			const BParagraph* paragraph
				= static_cast<const BParagraph*>(block);
			for (int32 r = 0; r < paragraph->CountRuns(); r++) {
				const BTextRun* run = paragraph->RunAt(r);
				const character_attributes& look = run->Attributes();
				if ((look.flags & B_CHAR_HIDDEN) != 0)
					continue;
				uint32 what = 0;
				if (look.change != 0
					&& GetChange(look.change, &what, NULL, NULL) == B_OK
					&& (what & B_CHANGE_DELETE) != 0)
					continue;
				all << run->Text();
			}
			all << "\n";
		}
	};
	for (int32 s = 0; s < CountSections(); s++)
		add(SectionAt(s)->Flow(B_BODY_FLOW), 0);
	if (all.IsEmpty())
		return 0;

	UErrorCode error = U_ZERO_ERROR;
	UText* text = utext_openUTF8(NULL, all.String(), all.Length(), &error);
	UBreakIterator* words = ubrk_open(UBRK_WORD, "", NULL, 0, &error);
	int32 count = 0;
	if (U_SUCCESS(error)) {
		ubrk_setUText(words, text, &error);
		for (int32 end = ubrk_next(words); U_SUCCESS(error)
				&& end != UBRK_DONE; end = ubrk_next(words)) {
			// Letters, numbers, kana and ideographs; not spaces or
			// punctuation.
			if (ubrk_getRuleStatus(words) != UBRK_WORD_NONE)
				count++;
		}
	}
	ubrk_close(words);
	utext_close(text);
	return count;
}


static status_t
archive_text(BMessage* message, const character_attributes& c)
{
	status_t status = message->AddString("family", c.family);
	if (status == B_OK)
		status = message->AddInt32("face", c.face);
	if (status == B_OK)
		status = message->AddFloat("size", c.size);
	if (status == B_OK)
		status = message->AddColor("color", c.color);
	if (status == B_OK)
		status = message->AddString("language", c.language);
	if (status == B_OK && c.flags != 0)
		status = message->AddInt32("char flags", (int32)c.flags);
	if (status == B_OK && c.spacing != 0)
		status = message->AddFloat("spacing", c.spacing);
	if (status == B_OK && c.position != 0)
		status = message->AddFloat("position", c.position);
	return status;
}


status_t
BDocument::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	// Review 3.10: no pointer, no work.
	if (archive == NULL)
		return B_BAD_VALUE;
	archive->MakeEmpty();
	archive->what = R5_DOCUMENT_FORMAT;
	// What a newer writer added stays.
	*archive = fData->extra;
	archive->what = R5_DOCUMENT_FORMAT;
	status_t status = archive->AddInt32("r5:version",
		R5_DOCUMENT_FORMAT_VERSION);
	if (status == B_OK)
		status = archive->AddString("title", fData->title);
	if (status == B_OK)
		status = archive->AddString("author", fData->author);
	// "language" is written by _ArchiveShared(), at this same level.
	if (status == B_OK)
		status = archive->AddString("status", fData->status);
	if (status == B_OK && fData->subject.Length() > 0)
		status = archive->AddString("subject", fData->subject);
	if (status == B_OK && fData->keywords.Length() > 0)
		status = archive->AddString("keywords", fData->keywords);
	BMessage text;
	if (status == B_OK)
		status = archive_text(&text, fData->text);
	if (status == B_OK)
		status = archive->AddMessage("text", &text);
	for (size_t i = 0; status == B_OK && i < fData->sections.size(); i++) {
		BMessage section;
		status = fData->sections[i]->Archive(&section);
		if (status == B_OK)
			status = archive->AddMessage("section", &section);
	}
	// Format version 5. The parts stay out of _ArchiveShared(), so that an
	// undo step does not copy them.
	for (size_t i = 0; status == B_OK && i < fData->keptParts.size(); i++) {
		const KeptPart& part = fData->keptParts[i];
		BMessage item;
		status = item.AddString("format", part.format);
		if (status == B_OK)
			status = item.AddString("path", part.path);
		if (status == B_OK)
			status = item.AddString("type", part.type);
		if (status == B_OK)
			status = item.AddString("reference", part.reference);
		if (status == B_OK) {
			status = item.AddData("data", B_RAW_TYPE,
				part.data.empty() ? "" : &part.data[0], part.data.size());
		}
		if (status == B_OK)
			status = archive->AddMessage("kept part", &item);
	}
	if (status == B_OK && fData->watermark.Length() > 0) {
		const watermark_format& format = fData->watermarkFormat;
		BMessage item;
		status = item.AddString("text", fData->watermark);
		if (status == B_OK)
			status = item.AddString("family", format.family);
		if (status == B_OK)
			status = item.AddColor("color", format.color);
		if (status == B_OK)
			status = item.AddFloat("width", format.width);
		if (status == B_OK)
			status = item.AddFloat("height", format.height);
		if (status == B_OK)
			status = item.AddInt32("flags", (int32)format.flags);
		if (status == B_OK)
			status = archive->AddMessage("watermark", &item);
	}
	if (status == B_OK)
		status = _ArchiveShared(archive);
	return status;
}


status_t
BDocument::SetTo(const BMessage* archive)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL)
			return B_NO_MEMORY;
		if (archive == NULL || archive->what != R5_DOCUMENT_FORMAT)
			return B_BAD_VALUE;

		fData->title = archive->GetString("title", "");
		fData->author = archive->GetString("author", "");
		fData->language = archive->GetString("language", "");
		fData->status = archive->GetString("status", "");
		fData->subject = archive->GetString("subject", "");
		fData->keywords = archive->GetString("keywords", "");
		default_character_attributes(&fData->text);
		BMessage text;
		if (archive->FindMessage("text", &text) == B_OK) {
			character_attributes& c = fData->text;
			const char* value;
			if (text.FindString("family", &value) == B_OK && value[0] != '\0')
				strlcpy(c.family, value, sizeof(c.family));
			c.face = (uint16)text.GetInt32("face", 0) & (B_BOLD_FACE
				| B_ITALIC_FACE | B_UNDERSCORE_FACE | B_STRIKEOUT_FACE);
			c.size = finite_or(text.GetFloat("size", c.size), 1, 1638, c.size);
			c.color = text.GetColor("color", c.color);
			if (text.FindString("language", &value) == B_OK)
				strlcpy(c.language, value, sizeof(c.language));
			c.flags = (uint32)text.GetInt32("char flags", 0)
				& (B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS | B_CHAR_ALL_CAPS);
			c.spacing = finite_or(text.GetFloat("spacing", 0), -100, 100, 0);
			c.position = finite_or(text.GetFloat("position", 0), -1638, 1638, 0);
		}

		clear_sections(fData->sections);
		BMessage item;
		// Review 2.15: no more sections than a document holds, and a section
		// that cannot be read makes the document fail.
		for (int32 i = 0; i < kMaxSections
				&& archive->FindMessage("section", i, &item) == B_OK; i++) {
			page_setup setup;
			default_page_setup(&setup, false);
			BSection* section = new(std::nothrow) BSection(setup);
			if (section == NULL || section->InitCheck() != B_OK) {
				delete section;
				return B_NO_MEMORY;
			}
			status_t status = section->SetTo(&item);
			if (status != B_OK) {
				delete section;
				return status;
			}
			fData->sections.push_back(section);
		}
		// A document always has a section with a paragraph in it.
		if (fData->sections.empty()) {
			page_setup setup;
			default_page_setup(&setup, false);
			BSection* section = new(std::nothrow) BSection(setup);
			if (section == NULL || section->InitCheck() != B_OK) {
				delete section;
				return B_NO_MEMORY;
			}
			fData->sections.push_back(section);
		}
		_SetShared(archive);
		_EnsureParagraphs();

		// Format version 5.
		fData->keptParts.clear();
		for (int32 i = 0; archive->FindMessage("kept part", i, &item) == B_OK;
				i++) {
			const void* data;
			ssize_t size;
			if (item.FindData("data", B_RAW_TYPE, &data, &size) != B_OK
				|| size < 0)
				continue;
			AddKeptPart(item.GetString("format", ""), item.GetString("path", ""),
				item.GetString("type", ""), item.GetString("reference", ""), data,
				size);
		}
		fData->watermark = "";
		default_watermark_format(&fData->watermarkFormat);
		if (archive->FindMessage("watermark", &item) == B_OK) {
			watermark_format format;
			default_watermark_format(&format);
			strlcpy(format.family, item.GetString("family", ""),
				sizeof(format.family));
			format.color = item.GetColor("color", format.color);
			format.width = finite_or(item.GetFloat("width", 0), 0, 4000, 0);
			format.height = finite_or(item.GetFloat("height", 0), 0, 4000, 0);
			format.flags = (uint32)item.GetInt32("flags", 0)
				& B_WATERMARK_DIAGONAL;
			SetWatermark(item.GetString("text", ""), &format);
		}

		// Keep what this version does not know, to write it back.
		fData->extra.MakeEmpty();
		char* name;
		type_code type;
		int32 count;
		for (int32 i = 0; archive->GetInfo(B_ANY_TYPE, i, &name, &type, &count)
				== B_OK; i++) {
			bool known = false;
			for (int32 k = 0; kKnownFields[k] != NULL; k++) {
				if (strcmp(name, kKnownFields[k]) == 0)
					known = true;
			}
			if (known)
				continue;
			for (int32 j = 0; j < count; j++) {
				const void* data;
				ssize_t size;
				if (archive->FindData(name, type, j, &data, &size) == B_OK)
					fData->extra.AddData(name, type, data, size, false);
			}
		}
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocument::Flatten(BPositionIO* stream) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (stream == NULL)
			return B_BAD_VALUE;
		BMessage archive;
		status_t status = Archive(&archive);
		if (status != B_OK)
			return status;
		ssize_t size = archive.FlattenedSize();
		if (size < 0)
			return size;
		// Unflatten() refuses more than this: such a file could not be opened
		// again.
		if (static_cast<uint64>(size) > kMaxDocumentBytes)
			return B_FILE_TOO_LARGE;
		r5_document_header header;
		header.magic = B_HOST_TO_BENDIAN_INT32(R5_DOCUMENT_FORMAT);
		header.header_size = B_HOST_TO_BENDIAN_INT32(sizeof(header));
		header.version = B_HOST_TO_BENDIAN_INT32(R5_DOCUMENT_FORMAT_VERSION);
		header.data_size = B_HOST_TO_BENDIAN_INT32(static_cast<uint32>(size));
		ssize_t written = stream->Write(&header, sizeof(header));
		if (written != static_cast<ssize_t>(sizeof(header)))
			return written < 0 ? written : B_IO_ERROR;
		return archive.Flatten(stream);
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocument::Unflatten(BPositionIO* stream)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (stream == NULL)
			return B_BAD_VALUE;
		r5_document_header header;
		ssize_t read = stream->Read(&header, sizeof(header));
		if (read != static_cast<ssize_t>(sizeof(header)))
			return read < 0 ? read : B_BAD_DATA;
		if (B_BENDIAN_TO_HOST_INT32(header.magic) != R5_DOCUMENT_FORMAT)
			return B_BAD_TYPE;
		uint32 headerSize = B_BENDIAN_TO_HOST_INT32(header.header_size);
		uint32 dataSize = B_BENDIAN_TO_HOST_INT32(header.data_size);
		if (headerSize < sizeof(header) || headerSize > 4096
			|| dataSize == 0 || dataSize > kMaxDocumentBytes)
			return B_BAD_DATA;
		// A newer header is longer; the rest of it is skipped.
		if (headerSize > sizeof(header)) {
			// Review 2.15: a stream that cannot skip it is not read on.
			off_t position = stream->Seek(headerSize - sizeof(header), SEEK_CUR);
			if (position < 0)
				return (status_t)position;
		}
		char* data = static_cast<char*>(malloc(dataSize));
		if (data == NULL)
			return B_NO_MEMORY;
		read = stream->Read(data, dataSize);
		status_t status = B_BAD_DATA;
		if (read == (ssize_t)dataSize) {
			BMessage archive;
			// The flattened message must not read past the bytes just read.
			// Unflatten(const char*) trusts the size written inside the message.
			BMemoryIO memory(data, dataSize);
			status = archive.Unflatten(&memory);
			if (status == B_OK)
				status = SetTo(&archive);
		}
		free(data);
		return status;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Check of round 8, N26: styled text without app_server. A run as
// BTextView::FlattenRunArray() writes it (Be Book, "BTextView"), read and
// written here byte by byte, so no BFont (and no BApplication) is needed.
struct FlatRun {
	int32			offset;
	font_family		family;
	uint16			face;
	float			size;
	rgb_color		color;
};


static const uint16 kFlatFaces = B_BOLD_FACE | B_ITALIC_FACE
	| B_UNDERSCORE_FACE | B_STRIKEOUT_FACE;


static FlatRun
flat_run(int32 offset, const char* family, uint16 face, float size,
	rgb_color color)
{
	FlatRun run;
	memset(&run, 0, sizeof(run));
	run.offset = offset;
	strlcpy(run.family, family != NULL ? family : "", sizeof(run.family));
	run.face = face & kFlatFaces;
	run.size = size;
	run.color = color;
	run.color.alpha = 255;
	return run;
}


static void
attributes_from_flat_run(character_attributes* c, const FlatRun& run)
{
	if (run.family[0] != '\0')
		strlcpy(c->family, run.family, sizeof(c->family));
	c->face = run.face;
	if (run.size > 0)
		c->size = run.size;
	c->color = run.color;
	c->color.alpha = 255;
}


static bool
read_flat_runs(const void* data, size_t size, std::vector<FlatRun>* runs)
{
	if (size < kFlattenedRunsHeader)
		return false;
	const uint8* bytes = static_cast<const uint8*>(data);
	uint32 magic;
	uint32 version;
	int32 count;
	memcpy(&magic, bytes, 4);
	memcpy(&version, bytes + 4, 4);
	memcpy(&count, bytes + 8, 4);
	magic = B_BENDIAN_TO_HOST_INT32(magic);
	version = B_BENDIAN_TO_HOST_INT32(version);
	count = B_BENDIAN_TO_HOST_INT32(count);
	if (magic != 'Ali!' || version != 0 || count < 0
		|| count > kMaxFlattenedRuns
		|| (size - kFlattenedRunsHeader) / kFlattenedRunSize
			< static_cast<size_t>(count)) {
		return false;
	}
	runs->reserve(count);
	for (int32 i = 0; i < count; i++) {
		const uint8* item = bytes + kFlattenedRunsHeader
			+ (size_t)i * kFlattenedRunSize;
		// offset 0, family 4 (64), style 68 (64), size 132, shear 136,
		// face 140, red green blue alpha 142, reserved 146
		int32 offset;
		uint32 sizeBits;
		uint16 face;
		memcpy(&offset, item, 4);
		memcpy(&sizeBits, item + 132, 4);
		memcpy(&face, item + 140, 2);
		sizeBits = B_BENDIAN_TO_HOST_INT32(sizeBits);
		float fontSize;
		memcpy(&fontSize, &sizeBits, 4);
		face = B_BENDIAN_TO_HOST_INT16(face);
		char family[B_FONT_FAMILY_LENGTH + 1];
		memcpy(family, item + 4, B_FONT_FAMILY_LENGTH);
		family[B_FONT_FAMILY_LENGTH] = '\0';
		char style[B_FONT_STYLE_LENGTH + 1];
		memcpy(style, item + 68, B_FONT_STYLE_LENGTH);
		style[B_FONT_STYLE_LENGTH] = '\0';
		// The face field is usually set; a writer that left it 0 still
		// names the style.
		if ((face & (B_BOLD_FACE | B_ITALIC_FACE)) == 0) {
			if (strstr(style, "Bold") != NULL)
				face |= B_BOLD_FACE;
			if (strstr(style, "Italic") != NULL
				|| strstr(style, "Oblique") != NULL)
				face |= B_ITALIC_FACE;
		}
		if (!finite_in(fontSize, 1, 1638))
			fontSize = 0;
		runs->push_back(flat_run(B_BENDIAN_TO_HOST_INT32(offset), family,
			face, fontSize, make_color(item[142], item[143], item[144], 255)));
	}
	return true;
}


static const char*
flat_style_name(uint16 face)
{
	bool bold = (face & B_BOLD_FACE) != 0;
	bool italic = (face & B_ITALIC_FACE) != 0;
	if (bold && italic)
		return "Bold Italic";
	if (bold)
		return "Bold";
	if (italic)
		return "Italic";
	return "Regular";
}


static status_t
write_flat_runs(const std::vector<FlatRun>& runs, BMallocIO* target)
{
	if (runs.size() > (size_t)kMaxFlattenedRuns)
		return B_NO_MEMORY;
	size_t size = kFlattenedRunsHeader + runs.size() * kFlattenedRunSize;
	if (target->SetSize(0) != B_OK || target->SetSize(size) != B_OK)
		return B_NO_MEMORY;
	uint8* bytes = (uint8*)target->Buffer();
	memset(bytes, 0, size);
	uint32 magic = B_HOST_TO_BENDIAN_INT32('Ali!');
	int32 count = B_HOST_TO_BENDIAN_INT32((int32)runs.size());
	memcpy(bytes, &magic, 4);
	memcpy(bytes + 8, &count, 4);
	for (size_t i = 0; i < runs.size(); i++) {
		uint8* item = bytes + kFlattenedRunsHeader + i * kFlattenedRunSize;
		const FlatRun& run = runs[i];
		int32 offset = B_HOST_TO_BENDIAN_INT32(run.offset);
		memcpy(item, &offset, 4);
		strlcpy((char*)item + 4, run.family, B_FONT_FAMILY_LENGTH);
		strlcpy((char*)item + 68, flat_style_name(run.face),
			B_FONT_STYLE_LENGTH);
		float values[2] = { run.size, 90.0f };
		for (int32 v = 0; v < 2; v++) {
			uint32 bits;
			memcpy(&bits, &values[v], 4);
			bits = B_HOST_TO_BENDIAN_INT32(bits);
			memcpy(item + 132 + 4 * v, &bits, 4);
		}
		uint16 face = B_HOST_TO_BENDIAN_INT16(run.face != 0
			? run.face : (uint16)B_REGULAR_FACE);
		memcpy(item + 140, &face, 2);
		item[142] = run.color.red;
		item[143] = run.color.green;
		item[144] = run.color.blue;
		item[145] = 255;
	}
	target->Seek(0, SEEK_SET);
	return B_OK;
}
// SPDX-SnippetEnd


status_t
BDocument::GetStyledText(BString* text, text_run_array** _runs) const
{
	// N26: the runs come from the flattened form; this call (with BFont)
	// needs app_server, GetFlattenedStyledText() does not.
	try {
		if (_runs == NULL)
			return GetFlattenedStyledText(text, NULL);
		BMallocIO flat;
		status_t status = GetFlattenedStyledText(text, &flat);
		if (status != B_OK)
			return status;
		*_runs = BTextView::UnflattenRunArray(flat.Buffer());
		return *_runs != NULL ? B_OK : B_NO_MEMORY;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocument::GetFlattenedStyledText(BString* text, BMallocIO* _runs) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (text == NULL)
			return B_BAD_VALUE;
		text->Truncate(0);
		std::vector<FlatRun> runs;
		// Notes by their number in the text: [1] for a footnote, [i] for an
		// endnote; their text follows the document.
		std::vector<std::pair<int32, BString> > notes;
		int32 noteCounts[2] = { 0, 0 };
		// Review 5.13: the list labels counted once, in order.
		BListNumbering numbering(this);
		for (int32 s = 0; s < CountSections(); s++) {
			BSection* section = SectionAt(s);
			for (int32 b = 0; b < section->CountBlocks(); b++) {
				if (s != 0 || b != 0)
					*text << '\n';
				BParagraph* paragraph = ParagraphAt(s, b);
				if (paragraph == NULL) {
					BBlock* block = section->BlockAt(b);
					if (block->Kind() == B_CONTENTS_BLOCK) {
						// A table of contents as its headings, a line each.
						append_contents_text(this,
							static_cast<const BContentsBlock*>(block), text);
						continue;
					}
					// A table as tab-separated lines in the default look.
					if (block->Kind() != B_TABLE_BLOCK)
						continue;
					runs.push_back(flat_run(text->Length(), fData->text.family,
						0, fData->text.size > 0 ? fData->text.size : 11,
						fData->text.color));
					append_table_text(static_cast<BTable*>(block), text);
					continue;
				}
				// A list item starts with its label and a space: a bullet or "1.".
				BString label;
				if (paragraph->Attributes().list != 0) {
					document_location position = { s, b, 0, B_BODY_FLOW, 0, 0 };
					status_t status = numbering.InitCheck() == B_OK
						? numbering.GetLabel(position, &label)
						: GetListLabel(position, &label);
					if (status == B_OK && label.Length() > 0)
						label << ' ';
				}
				for (int32 r = 0; r < paragraph->CountRuns(); r++) {
					const BTextRun* run = paragraph->RunAt(r);
					const character_attributes& c = run->Attributes();
					// A note is its number; another field has no value outside
					// the pages.
					if (c.field == B_FIELD_NOTE && NoteAt(c.field_target) != NULL) {
						BString marker;
						for (size_t n = 0; n < notes.size(); n++) {
							if (notes[n].first == c.field_target)
								marker = notes[n].second;
						}
						if (marker.IsEmpty()) {
							bool endnote = NoteKind(c.field_target) == B_ENDNOTE;
							int32 number = ++noteCounts[endnote ? 1 : 0];
							if (endnote)
								marker = roman_text(number);
							else
								marker << number;
							notes.push_back(std::make_pair(c.field_target, marker));
						}
						*text << label << "[" << marker << "]";
						label.Truncate(0);
						continue;
					}
					if (c.field != B_FIELD_NONE)
						continue;
					const char* family = c.family[0] != '\0' ? c.family
						: fData->text.family;
					if (run->Length() > 0 || runs.empty()) {
						runs.push_back(flat_run(text->Length(), family, c.face,
							c.size > 0 ? c.size : fData->text.size, c.color));
					}
					*text << label << run->Text();
					label.Truncate(0);
				}
			}
		}
		// Footnotes, then endnotes.
		for (int32 kind = B_FOOTNOTE; kind <= B_ENDNOTE; kind++) {
			for (size_t n = 0; n < notes.size(); n++) {
				if (NoteKind(notes[n].first) != kind)
					continue;
				*text << "\n\n[" << notes[n].second << "]";
				BFlow* flow = NoteAt(notes[n].first);
				for (int32 b = 0; b < flow->CountBlocks(); b++) {
					if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
						continue;
					BString line(static_cast<BParagraph*>(flow->BlockAt(b))
						->Text());
					line.ReplaceAll("\xef\xbf\xbc", "");
					*text << ' ' << line;
				}
			}
		}
		if (_runs == NULL)
			return B_OK;
		return write_flat_runs(runs, _runs);
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocument::SetToFlattenedStyledText(const char* text, int32 length,
	const void* flatRuns, size_t flatSize)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL)
			return B_NO_MEMORY;
		_StylesChanged();
		if (text == NULL)
			return B_BAD_VALUE;
		if (length < 0)
			length = strlen(text);
		std::vector<FlatRun> runs;
		if (flatRuns != NULL && !read_flat_runs(flatRuns, flatSize, &runs))
			return B_BAD_DATA;
		page_setup setup;
		default_page_setup(&setup, false);
		if (CountSections() > 0)
			setup = SectionAt(0)->PageSetup();
		// Nothing of the document before stays: no styles, lists, links,
		// notes, changes, comments, kept parts or watermark.
		Data* fresh = new(std::nothrow) Data;
		if (fresh == NULL)
			return B_NO_MEMORY;
		fresh->text = fData->text;
		clear_sections(fData->sections);
		clear_styles(fData->styles);
		clear_notes(fData->notes);
		delete fData;
		fData = fresh;
		BSection* section = new(std::nothrow) BSection(setup);
		if (section == NULL || section->InitCheck() != B_OK) {
			delete section;
			return B_NO_MEMORY;
		}
		fData->sections.push_back(section);

		BParagraph* paragraph = new(std::nothrow) BParagraph(fData->text);
		if (paragraph == NULL)
			return B_NO_MEMORY;
		section->AddBlock(paragraph);
		int32 run = 0;
		int32 start = 0;
		while (start < length) {
			character_attributes c = fData->text;
			int32 count = (int32)runs.size();
			if (count > 0) {
				while (run + 1 < count && runs[run + 1].offset <= start)
					run++;
				attributes_from_flat_run(&c, runs[run]);
			}
			int32 end = length;
			if (run + 1 < count)
				end = std::min(end, runs[run + 1].offset);
			// Up to the next line end, which starts a new paragraph.
			const char* newline = (const char*)memchr(text + start, '\n',
				end - start);
			if (newline != NULL)
				end = newline - text;
			paragraph->InsertText(paragraph->Length(), text + start, end - start,
				c);
			if (newline != NULL) {
				paragraph = new(std::nothrow) BParagraph(c);
				if (paragraph == NULL)
					return B_NO_MEMORY;
				section->AddBlock(paragraph);
				end++;
			}
			// A run of no length would not move on.
			start = end > start ? end : start + 1;
		}
		_EnsureParagraphs();
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}

status_t
BDocument::SetToStyledText(const char* text, int32 length,
	const text_run_array* runs)
{
	// N26: through the flattened form, read without BFont.
	try {
		if (runs == NULL || runs->count <= 0)
			return SetToFlattenedStyledText(text, length, NULL, 0);
		int32 size = 0;
		void* flat = BTextView::FlattenRunArray(runs, &size);
		if (flat == NULL)
			return B_NO_MEMORY;
		status_t status = SetToFlattenedStyledText(text, length, flat, size);
		free(flat);
		return status;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


// #pragma mark - Format version 2


//! Every flow in `flow`, in the cells of its tables and in its text boxes.
template<typename Visit>
static void
for_each_flow(BFlow* flow, Visit visit)
{
	visit(flow);
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		BBlock* block = flow->BlockAt(b);
		for (int32 c = 0; c < count_block_flows(block); c++)
			for_each_flow(block_flow_at(block, c), visit);
	}
}


BParagraph*
BDocument::ParagraphAt(const document_location& position) const
{
	BFlow* flow = FlowAt(position);
	if (flow == NULL)
		return NULL;
	BBlock* block = flow->BlockAt(position_block(position));
	if (block == NULL || block->Kind() != B_PARAGRAPH_BLOCK)
		return NULL;
	return static_cast<BParagraph*>(block);
}


BFlow*
BDocument::FlowAt(int32 section, int32 flow) const
{
	BSection* s = SectionAt(section);
	return s != NULL ? s->Flow(flow) : NULL;
}


BFlow*
BDocument::FlowAt(const document_location& position) const
{
	BFlow* flow = position.flow == B_NOTE_FLOW ? NoteAt(position.note)
		: FlowAt(position.section, position.flow);
	if (flow == NULL || position.cell == 0)
		return flow;
	return block_flow_at(flow->BlockAt(position.block), position.cell - 1);
}


void
BDocument::_EnsureParagraphs()
{
	// Every flow ends with a paragraph, so the caret has a place in it and
	// after a table or an image.
	// Review 4.18: the first and even page headers and footers too.
	static const int32 kFlows[] = { B_BODY_FLOW, B_HEADER_FLOW,
		B_FOOTER_FLOW, B_HEADER_FIRST_FLOW, B_FOOTER_FIRST_FLOW,
		B_HEADER_EVEN_FLOW, B_FOOTER_EVEN_FLOW };
	for (size_t i = 0; i < fData->sections.size(); i++) {
		for (size_t f = 0; f < sizeof(kFlows) / sizeof(kFlows[0]); f++) {
			BFlow* flow = fData->sections[i]->Flow(kFlows[f]);
			if (flow == NULL)
				continue;
			int32 count = flow->CountBlocks();
			if (count > 0
				&& flow->BlockAt(count - 1)->Kind() == B_PARAGRAPH_BLOCK)
				continue;
			BParagraph* paragraph = new(std::nothrow) BParagraph(fData->text);
			if (paragraph != NULL)
				flow->AddBlock(paragraph);
		}
	}
	for (size_t i = 0; i < fData->notes.size(); i++) {
		BFlow* flow = fData->notes[i].flow;
		int32 count = flow->CountBlocks();
		if (count > 0
			&& flow->BlockAt(count - 1)->Kind() == B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* paragraph = new(std::nothrow) BParagraph(fData->text);
		if (paragraph != NULL)
			flow->AddBlock(paragraph);
	}
}


int32
BDocument::CountStyles() const
{
	return (int32)fData->styles.size();
}


const BStyle*
BDocument::StyleAt(int32 index) const
{
	if (index < 0 || index >= CountStyles())
		return NULL;
	return fData->styles[index];
}


const BStyle*
BDocument::FindStyle(int32 id) const
{
	if (id == 0)
		return NULL;
	for (size_t i = 0; i < fData->styles.size(); i++) {
		if (fData->styles[i]->ID() == id)
			return fData->styles[i];
	}
	return NULL;
}


const BStyle*
BDocument::FindStyle(const char* name, style_kind kind) const
{
	if (name == NULL)
		return NULL;
	for (size_t i = 0; i < fData->styles.size(); i++) {
		if (fData->styles[i]->Kind() == kind
			&& strcmp(fData->styles[i]->Name(), name) == 0)
			return fData->styles[i];
	}
	return NULL;
}


int32
BDocument::AddStyle(const BStyle& style)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		_StylesChanged();
		if ((int32)fData->styles.size() >= kMaxSharedEntries
			|| fData->nextStyle > kMaxDocumentId)
			return 0;
		BStyle* copy = new(std::nothrow) BStyle(style);
		if (copy == NULL)
			return 0;
		copy->_SetID(fData->nextStyle++);
		fData->styles.push_back(copy);
		return copy->ID();
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


status_t
BDocument::SetStyle(const BStyle& style)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		_StylesChanged();
		for (size_t i = 0; i < fData->styles.size(); i++) {
			if (fData->styles[i]->ID() == style.ID()) {
				*fData->styles[i] = style;
				return B_OK;
			}
		}
		return B_NAME_NOT_FOUND;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocument::RemoveStyle(int32 id)
{
	_StylesChanged();
	for (size_t i = 0; i < fData->styles.size(); i++) {
		if (fData->styles[i]->ID() == id) {
			delete fData->styles[i];
			fData->styles.erase(fData->styles.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


void
BDocument::AddStandardStyles()
{
	if (!fData->styles.empty())
		return;
	character_attributes c;
	default_character_attributes(&c);
	paragraph_attributes p;
	default_paragraph_attributes(&p);

	BStyle body(B_PARAGRAPH_STYLE_KIND, "Body text");
	int32 bodyID = AddStyle(body);

	struct Heading {
		const char*	name;
		float		size;
		uint16		face;
		float		before;
		float		after;
	};
	static const Heading kHeadings[] = {
		{ "Title", 24, 0, 0, 12 },
		{ "Heading 1", 16, B_BOLD_FACE, 12, 6 },
		{ "Heading 2", 13, B_BOLD_FACE, 10, 4 }
	};
	for (size_t i = 0; i < sizeof(kHeadings) / sizeof(kHeadings[0]); i++) {
		BStyle style(B_PARAGRAPH_STYLE_KIND, kHeadings[i].name);
		character_attributes h = c;
		strlcpy(h.family, "Noto Sans", sizeof(h.family));
		h.size = kHeadings[i].size;
		h.face = kHeadings[i].face;
		style.SetCharacterAttributes(h, B_CHARACTER_FAMILY | B_CHARACTER_SIZE
			| B_CHARACTER_BOLD);
		paragraph_attributes hp = p;
		hp.space_before = kHeadings[i].before;
		hp.space_after = kHeadings[i].after;
		hp.flags = B_KEEP_WITH_NEXT;
		style.SetParagraphAttributes(hp, B_PARAGRAPH_SPACE_BEFORE
			| B_PARAGRAPH_SPACE_AFTER | B_PARAGRAPH_FLAGS);
		style.SetBasedOn(bodyID);
		style.SetNext(bodyID);
		AddStyle(style);
	}

	BStyle quote(B_PARAGRAPH_STYLE_KIND, "Quote");
	character_attributes q = c;
	q.face = B_ITALIC_FACE;
	quote.SetCharacterAttributes(q, B_CHARACTER_ITALIC);
	paragraph_attributes qp = p;
	qp.left_indent = qp.right_indent = 28;
	quote.SetParagraphAttributes(qp, B_PARAGRAPH_LEFT_INDENT
		| B_PARAGRAPH_RIGHT_INDENT);
	quote.SetBasedOn(bodyID);
	quote.SetNext(bodyID);
	AddStyle(quote);

	BStyle caption(B_PARAGRAPH_STYLE_KIND, "Caption");
	character_attributes cp = c;
	strlcpy(cp.family, "Noto Sans", sizeof(cp.family));
	cp.size = 9;
	cp.color = make_color(85, 85, 85, 255);
	caption.SetCharacterAttributes(cp, B_CHARACTER_FAMILY | B_CHARACTER_SIZE
		| B_CHARACTER_COLOR);
	caption.SetBasedOn(bodyID);
	caption.SetNext(bodyID);
	AddStyle(caption);

	BStyle strong(B_CHARACTER_STYLE_KIND, "Strong");
	character_attributes sc = c;
	sc.face = B_BOLD_FACE;
	strong.SetCharacterAttributes(sc, B_CHARACTER_BOLD);
	AddStyle(strong);

	BStyle emphasis(B_CHARACTER_STYLE_KIND, "Emphasis");
	character_attributes ec = c;
	ec.face = B_ITALIC_FACE;
	emphasis.SetCharacterAttributes(ec, B_CHARACTER_ITALIC);
	AddStyle(emphasis);
}


// The fields of `from` that `mask` names, into `to`; as in BParagraph.
static void
copy_character(character_attributes& to, const character_attributes& from,
	uint32 mask)
{
	if ((mask & B_CHARACTER_FAMILY) != 0)
		strlcpy(to.family, from.family, sizeof(to.family));
	static const uint16 kFaces[] = { B_BOLD_FACE, B_ITALIC_FACE,
		B_UNDERSCORE_FACE, B_STRIKEOUT_FACE };
	static const uint32 kBits[] = { B_CHARACTER_BOLD, B_CHARACTER_ITALIC,
		B_CHARACTER_UNDERLINE, B_CHARACTER_STRIKEOUT };
	for (int32 i = 0; i < 4; i++) {
		if ((mask & kBits[i]) != 0)
			to.face = (to.face & ~kFaces[i]) | (from.face & kFaces[i]);
	}
	if ((mask & B_CHARACTER_SIZE) != 0)
		to.size = from.size;
	if ((mask & B_CHARACTER_COLOR) != 0)
		to.color = from.color;
	if ((mask & B_CHARACTER_HIGHLIGHT) != 0)
		to.highlight = from.highlight;
	if ((mask & B_CHARACTER_LANGUAGE) != 0)
		strlcpy(to.language, from.language, sizeof(to.language));
	// Review 1.7: the format version 5 parts.
	if ((mask & B_CHARACTER_FLAGS) != 0)
		to.flags = from.flags;
	if ((mask & B_CHARACTER_SPACING) != 0)
		to.spacing = from.spacing;
	if ((mask & B_CHARACTER_POSITION) != 0)
		to.position = from.position;
}


static void
copy_paragraph(paragraph_attributes& to, const paragraph_attributes& from,
	uint32 mask)
{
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
	if ((mask & B_PARAGRAPH_FLAGS) != 0)
		to.flags = from.flags;
	// Review 1.7: the format version 5 parts.
	if ((mask & B_PARAGRAPH_SHADING) != 0)
		to.shading = from.shading;
	if ((mask & B_PARAGRAPH_BORDER) != 0) {
		to.border = from.border;
		to.border_color = from.border_color;
		to.border_width = from.border_width;
	}
}


void
BDocument::ResolveStyle(int32 paragraphStyle, int32 characterStyle,
	paragraph_attributes* paragraph, character_attributes* character) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		paragraph_attributes p;
		default_paragraph_attributes(&p);
		character_attributes c = fData->text;
		c.style = 0;
		c.direct = 0;
		c.field = B_FIELD_NONE;

		int32 ids[2] = { paragraphStyle, characterStyle };
		for (int32 which = 0; which < 2; which++) {
			// The chain from the root down; a loop stops after 16 steps.
			std::vector<const BStyle*> chain;
			const BStyle* style = FindStyle(ids[which]);
			while (style != NULL && chain.size() < 16) {
				chain.insert(chain.begin(), style);
				style = FindStyle(style->BasedOn());
			}
			for (size_t i = 0; i < chain.size(); i++) {
				copy_character(c, chain[i]->CharacterAttributes(),
					chain[i]->CharacterMask());
				if (which == 0) {
					copy_paragraph(p, chain[i]->ParagraphAttributes(),
						chain[i]->ParagraphMask());
				}
			}
		}
		if (paragraph != NULL)
			*paragraph = p;
		if (character != NULL)
			*character = c;
	} catch (const std::bad_alloc&) {
		return;
	}
}


void
BDocument::ApplyStyles(BParagraph* paragraph) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (paragraph == NULL)
			return;
		paragraph_attributes own = paragraph->Attributes();
		bool styled = FindStyle(own.style) != NULL;
		if (styled) {
			paragraph_attributes p;
			ResolveStyle(own.style, 0, &p, NULL);
			copy_paragraph(p, own, own.direct);
			paragraph->SetAttributes(p, B_PARAGRAPH_LOOK);
		}

		struct Piece {
			int32					offset;
			int32					length;
			character_attributes	attributes;
		};
		std::vector<Piece> pieces;
		int32 offset = 0;
		for (int32 i = 0; i < paragraph->CountRuns(); i++) {
			const BTextRun* run = paragraph->RunAt(i);
			Piece piece = { offset, run->Length(), run->Attributes() };
			pieces.push_back(piece);
			offset += run->Length();
		}
		for (int32 i = (int32)pieces.size() - 1; i >= 0; i--) {
			const character_attributes& c = pieces[i].attributes;
			if (!styled && FindStyle(c.style) == NULL)
				continue;
			character_attributes look;
			ResolveStyle(styled ? own.style : 0, c.style, NULL, &look);
			copy_character(look, c, c.direct);
			look.style = c.style;
			look.direct = c.direct;
			look.field = c.field;
			look.field_target = c.field_target;
			look.field_form = c.field_form;
			paragraph->SetCharacterAttributes(pieces[i].offset, pieces[i].length,
				look, B_CHARACTER_LOOK | B_CHARACTER_STYLE | B_CHARACTER_DIRECT
					| B_CHARACTER_FIELD);
		}
	} catch (const std::bad_alloc&) {
		return;
	}
}


void
BDocument::_ApplyAllStyles()
{
	static const int32 kFlows[] = { B_BODY_FLOW, B_HEADER_FLOW,
		B_FOOTER_FLOW, B_HEADER_FIRST_FLOW, B_FOOTER_FIRST_FLOW,
		B_HEADER_EVEN_FLOW, B_FOOTER_EVEN_FLOW };
	for (size_t s = 0; s < fData->sections.size(); s++) {
		for (int32 f = 0; f < (int32)(sizeof(kFlows) / sizeof(kFlows[0]));
				f++) {
			BFlow* flow = fData->sections[s]->Flow(kFlows[f]);
			for_each_flow(flow, [&](BFlow* each) {
				for (int32 b = 0; b < each->CountBlocks(); b++) {
					BBlock* block = each->BlockAt(b);
					if (block->Kind() == B_PARAGRAPH_BLOCK)
						ApplyStyles(static_cast<BParagraph*>(block));
				}
			});
		}
	}
	for (size_t i = 0; i < fData->notes.size(); i++) {
		for_each_flow(fData->notes[i].flow, [&](BFlow* each) {
			for (int32 b = 0; b < each->CountBlocks(); b++) {
				BBlock* block = each->BlockAt(b);
				if (block->Kind() == B_PARAGRAPH_BLOCK)
					ApplyStyles(static_cast<BParagraph*>(block));
			}
		});
	}
}


int32
BDocument::CountLists() const
{
	return (int32)fData->lists.size();
}


int32
BDocument::ListAt(int32 index) const
{
	if (index < 0 || index >= CountLists())
		return 0;
	return fData->lists[index].id;
}


int32
BDocument::AddList(const list_format* levels, int32 count)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (levels == NULL || count <= 0
			|| (int32)fData->lists.size() >= kMaxSharedEntries
			|| fData->nextList > kMaxDocumentId)
			return 0;
		ListEntry entry;
		entry.id = fData->nextList++;
		default_list_format(entry.levels, (list_kind)levels[0].kind);
		for (int32 i = 0; i < count && i < B_LIST_LEVELS; i++)
			entry.levels[i] = levels[i];
		fData->lists.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


status_t
BDocument::GetList(int32 id, list_format* levels) const
{
	for (size_t i = 0; i < fData->lists.size(); i++) {
		if (fData->lists[i].id == id) {
			memcpy(levels, fData->lists[i].levels,
				sizeof(fData->lists[i].levels));
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


status_t
BDocument::SetList(int32 id, const list_format* levels, int32 count)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (size_t i = 0; i < fData->lists.size(); i++) {
			if (fData->lists[i].id == id) {
				for (int32 l = 0; l < count && l < B_LIST_LEVELS; l++)
					fData->lists[i].levels[l] = levels[l];
				return B_OK;
			}
		}
		return B_NAME_NOT_FOUND;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocument::RemoveList(int32 id)
{
	for (size_t i = 0; i < fData->lists.size(); i++) {
		if (fData->lists[i].id == id) {
			fData->lists.erase(fData->lists.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


static void
format_number(int32 value, int32 style, BString* out)
{
	if (value < 1 && style != B_NUMBER_DECIMAL)
		value = 1;
	switch (style) {
		case B_NUMBER_LOWER_ALPHA:
		case B_NUMBER_UPPER_ALPHA:
		{
			// a .. z, aa .. zz, as Word and LibreOffice.
			char letter = (char)((style == B_NUMBER_LOWER_ALPHA ? 'a' : 'A')
				+ (value - 1) % 26);
			int32 repeat = (value - 1) / 26 + 1;
			for (int32 i = 0; i < repeat && i < 16; i++)
				*out << letter;
			break;
		}
		case B_NUMBER_DECIMAL_ZERO:
			if (value >= 0 && value < 10)
				*out << '0';
			*out << value;
			break;
		case B_NUMBER_LOWER_ROMAN:
		case B_NUMBER_UPPER_ROMAN:
		{
			static const int32 kValues[] = { 1000, 900, 500, 400, 100, 90,
				50, 40, 10, 9, 5, 4, 1 };
			static const char* kUpper[] = { "M", "CM", "D", "CD", "C", "XC",
				"L", "XL", "X", "IX", "V", "IV", "I" };
			static const char* kLower[] = { "m", "cm", "d", "cd", "c", "xc",
				"l", "xl", "x", "ix", "v", "iv", "i" };
			const char** digits = style == B_NUMBER_LOWER_ROMAN
				? kLower : kUpper;
			if (value > 3999) {
				*out << value;
				break;
			}
			for (int32 i = 0; i < 13; i++) {
				while (value >= kValues[i]) {
					*out << digits[i];
					value -= kValues[i];
				}
			}
			break;
		}
		default:
			*out << value;
	}
}


static void count_list_item(int32* counts, int32 level);
static void list_label(const list_format* levels, const int32* counts,
	int32 level, BString* label);


status_t
BDocument::GetListLabel(const document_location& position,
	BString* label) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (label == NULL)
			return B_BAD_VALUE;
		label->Truncate(0);
		BParagraph* paragraph = ParagraphAt(position);
		if (paragraph == NULL)
			return B_BAD_VALUE;
		int32 list = paragraph->Attributes().list;
		if (list == 0)
			return B_OK;
		list_format levels[B_LIST_LEVELS];
		if (GetList(list, levels) != B_OK)
			return B_OK;
		int32 level = paragraph->Attributes().list_level;
		const list_format& format = levels[level];
		if (format.kind == B_BULLET_LIST) {
			*label = format.text;
			return B_OK;
		}
		// Count the items of this list before it, level by level; an item on a
		// higher level starts the deeper levels again.
		int32 counts[B_LIST_LEVELS] = {};
		BFlow* flow = FlowAt(position);
		for (int32 b = 0; b <= position_block(position); b++) {
			BBlock* block = flow->BlockAt(b);
			if (block == NULL || block->Kind() != B_PARAGRAPH_BLOCK)
				continue;
			const paragraph_attributes& a
				= static_cast<BParagraph*>(block)->Attributes();
			if (a.list != list)
				continue;
			count_list_item(counts, a.list_level);
		}
		list_label(levels, counts, level, label);
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


/*!	One more item on `level`: an item on a higher level starts the deeper
	levels again.
*/
static void
count_list_item(int32* counts, int32 level)
{
	if (level < 0 || level >= B_LIST_LEVELS)
		return;
	counts[level]++;
	for (int32 l = level + 1; l < B_LIST_LEVELS; l++)
		counts[l] = 0;
}


//! The label of a numbered item on `level`, from the items counted so far.
static void
list_label(const list_format* levels, const int32* counts, int32 level,
	BString* label)
{
	const list_format& format = levels[level];
	// In 64 bits, so a start near the top cannot wrap.
	int64 number = (int64)format.start + counts[level] - 1;
	number = std::max<int64>(0, std::min<int64>(number, 999999999));
	if (format.pattern[0] != '\0') {
		for (const char* p = format.pattern; *p != '\0'; p++) {
			if (p[0] == '%' && p[1] >= '1' && p[1] <= '9') {
				int32 which = p[1] - '1';
				const list_format& part = levels[which];
				int64 partNumber = (int64)part.start + counts[which] - 1;
				partNumber = std::max<int64>(0,
					std::min<int64>(partNumber, 999999999));
				format_number((int32)partNumber, part.number_style, label);
				p++;
			} else
				label->Append(p, 1);
		}
		return;
	}
	format_number((int32)number, format.number_style, label);
	*label << format.text;
}


// #pragma mark - BListNumbering


struct BListNumbering::Data {
	struct FlowCount {
		int32						block;	// the last one counted; -1
		std::map<int32, std::vector<int32> > counts;
			// list ID to its count on each level
	};

	const BDocument*				document;
	std::map<const BFlow*, FlowCount> flows;
};


BListNumbering::BListNumbering(const BDocument* document)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData != NULL)
		fData->document = document;
}


BListNumbering::~BListNumbering()
{
	delete fData;
}


status_t
BListNumbering::InitCheck() const
{
	return fData != NULL && fData->document != NULL ? B_OK : B_NO_INIT;
}


void
BListNumbering::Reset()
{
	if (fData != NULL)
		fData->flows.clear();
}


status_t
BListNumbering::GetLabel(const document_location& position, BString* label)
{
	if (label == NULL)
		return B_BAD_VALUE;
	label->Truncate(0);
	if (InitCheck() != B_OK)
		return B_NO_INIT;
	const BDocument* document = fData->document;
	BParagraph* paragraph = document->ParagraphAt(position);
	BFlow* flow = document->FlowAt(position);
	if (paragraph == NULL || flow == NULL)
		return B_BAD_VALUE;
	int32 list = paragraph->Attributes().list;
	if (list == 0)
		return B_OK;
	list_format levels[B_LIST_LEVELS];
	if (document->GetList(list, levels) != B_OK)
		return B_OK;
	int32 level = paragraph->Attributes().list_level;
	if (level < 0 || level >= B_LIST_LEVELS)
		return B_BAD_VALUE;
	if (levels[level].kind == B_BULLET_LIST) {
		*label = levels[level].text;
		return B_OK;
	}

	// Counted on from the last paragraph asked in this flow; from the top
	// again when an earlier one is asked.
	int32 block = position_block(position);
	Data::FlowCount& state = fData->flows[flow];
	if (state.counts.empty() || block <= state.block) {
		state.counts.clear();
		state.block = -1;
	}
	for (int32 b = state.block + 1; b <= block; b++) {
		BBlock* item = flow->BlockAt(b);
		if (item == NULL || item->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		const paragraph_attributes& a
			= static_cast<BParagraph*>(item)->Attributes();
		if (a.list == 0)
			continue;
		std::vector<int32>& counts = state.counts[a.list];
		counts.resize(B_LIST_LEVELS, 0);
		count_list_item(&counts[0], a.list_level);
	}
	state.block = block;
	std::vector<int32>& counts = state.counts[list];
	counts.resize(B_LIST_LEVELS, 0);
	list_label(levels, &counts[0], level, label);
	return B_OK;
}


static status_t
archive_list_level(BMessage* message, const list_format& level)
{
	status_t status = message->AddInt32("kind", level.kind);
	if (status == B_OK)
		status = message->AddInt32("number", level.number_style);
	if (status == B_OK)
		status = message->AddInt32("start", level.start);
	if (status == B_OK)
		status = message->AddString("text", level.text);
	if (status == B_OK)
		status = message->AddFloat("indent", level.indent);
	if (status == B_OK)
		status = message->AddFloat("hanging", level.hanging);
	if (status == B_OK && level.pattern[0] != '\0')
		status = message->AddString("pattern", level.pattern);
	return status;
}


status_t
BDocument::_ArchiveShared(BMessage* archive) const
{
	status_t status = B_OK;
	// With the styles, so that BDocumentEdit::SetHyphenation() is undone
	// like a style change.
	if (fData->hyphenation)
		status = archive->AddBool("hyphenation", true);
	// The language too, so that BDocumentEdit::SetDocumentLanguage() is
	// undone. The base format keeps it where it always was.
	if (status == B_OK)
		status = archive->AddString("language", fData->language);
	for (size_t i = 0; status == B_OK && i < fData->styles.size(); i++) {
		BMessage style;
		status = fData->styles[i]->Archive(&style);
		if (status == B_OK)
			status = archive->AddMessage("style", &style);
	}
	if (status == B_OK && !fData->styles.empty())
		status = archive->AddInt32("next style", fData->nextStyle);
	for (size_t i = 0; status == B_OK && i < fData->lists.size(); i++) {
		BMessage list;
		status = list.AddInt32("id", fData->lists[i].id);
		for (int32 l = 0; status == B_OK && l < B_LIST_LEVELS; l++) {
			BMessage level;
			status = archive_list_level(&level, fData->lists[i].levels[l]);
			if (status == B_OK)
				status = list.AddMessage("level", &level);
		}
		if (status == B_OK)
			status = archive->AddMessage("list", &list);
	}
	if (status == B_OK && !fData->lists.empty())
		status = archive->AddInt32("next list", fData->nextList);

	// Format version 3.
	for (size_t i = 0; status == B_OK && i < fData->links.size(); i++) {
		BMessage link;
		status = link.AddInt32("id", fData->links[i].id);
		if (status == B_OK)
			status = link.AddString("url", fData->links[i].url);
		if (status == B_OK)
			status = archive->AddMessage("link", &link);
	}
	if (status == B_OK && !fData->links.empty())
		status = archive->AddInt32("next link", fData->nextLink);
	for (size_t i = 0; status == B_OK && i < fData->bookmarks.size(); i++) {
		BMessage bookmark;
		status = bookmark.AddInt32("id", fData->bookmarks[i].id);
		if (status == B_OK)
			status = bookmark.AddString("name", fData->bookmarks[i].name);
		if (status == B_OK)
			status = archive->AddMessage("bookmark", &bookmark);
	}
	if (status == B_OK && !fData->bookmarks.empty())
		status = archive->AddInt32("next bookmark", fData->nextBookmark);
	for (size_t i = 0; status == B_OK && i < fData->notes.size(); i++) {
		BMessage note;
		BMessage flow;
		status = note.AddInt32("id", fData->notes[i].id);
		if (status == B_OK)
			status = note.AddInt32("kind", fData->notes[i].kind);
		if (status == B_OK)
			status = fData->notes[i].flow->Archive(&flow);
		if (status == B_OK)
			status = note.AddMessage("flow", &flow);
		if (status == B_OK)
			status = archive->AddMessage("note", &note);
	}
	if (status == B_OK && !fData->notes.empty())
		status = archive->AddInt32("next note", fData->nextNote);

	// Format version 4.
	if (status == B_OK && fData->trackChanges)
		status = archive->AddBool("track changes", true);
	for (size_t i = 0; status == B_OK && i < fData->changes.size(); i++) {
		const ChangeEntry& entry = fData->changes[i];
		BMessage change;
		status = change.AddInt32("id", entry.id);
		if (status == B_OK)
			status = change.AddInt32("what", (int32)entry.what);
		if (status == B_OK)
			status = change.AddString("author", entry.author);
		if (status == B_OK)
			status = change.AddInt64("when", (int64)entry.when);
		// The look before, as the one run of a paragraph.
		if (status == B_OK && entry.hasCharacter) {
			BParagraph paragraph(entry.character);
			paragraph.InsertText(0, "x", 1, entry.character);
			BMessage look;
			status = paragraph.Archive(&look);
			if (status == B_OK)
				status = change.AddMessage("character", &look);
		}
		if (status == B_OK && entry.hasParagraph) {
			BParagraph paragraph(fData->text);
			paragraph.SetAttributes(entry.paragraph,
				B_PARAGRAPH_LOOK | B_PARAGRAPH_STYLE | B_PARAGRAPH_LIST
					| B_PARAGRAPH_FLAGS | B_PARAGRAPH_DIRECT);
			BMessage look;
			status = paragraph.Archive(&look);
			if (status == B_OK)
				status = change.AddMessage("paragraph", &look);
		}
		if (status == B_OK)
			status = archive->AddMessage("change", &change);
	}
	if (status == B_OK && !fData->changes.empty())
		status = archive->AddInt32("next change", fData->nextChange);
	for (size_t i = 0; status == B_OK && i < fData->comments.size(); i++) {
		const CommentEntry& entry = fData->comments[i];
		BMessage comment;
		status = comment.AddInt32("id", entry.id);
		if (status == B_OK)
			status = comment.AddString("author", entry.author);
		if (status == B_OK)
			status = comment.AddInt64("when", (int64)entry.when);
		if (status == B_OK)
			status = comment.AddString("text", entry.text);
		if (status == B_OK && entry.parent != 0)
			status = comment.AddInt32("parent", entry.parent);
		if (status == B_OK && entry.resolved)
			status = comment.AddBool("resolved", true);
		if (status == B_OK)
			status = archive->AddMessage("comment", &comment);
	}
	if (status == B_OK && !fData->comments.empty())
		status = archive->AddInt32("next comment", fData->nextComment);

	// Format version 5.
	for (size_t i = 0; status == B_OK && i < fData->kept.size(); i++) {
		const KeptEntry& entry = fData->kept[i];
		BMessage kept;
		status = kept.AddInt32("id", entry.id);
		if (status == B_OK)
			status = kept.AddString("text", entry.text);
		if (status == B_OK)
			status = kept.AddInt32("flags", (int32)entry.flags);
		for (size_t m = 0; status == B_OK && m < entry.markup.size(); m++) {
			BMessage markup;
			status = markup.AddString("format", entry.markup[m].format);
			if (status == B_OK)
				status = markup.AddString("markup", entry.markup[m].markup);
			if (status == B_OK && entry.markup[m].links.Length() > 0)
				status = markup.AddString("links", entry.markup[m].links);
			if (status == B_OK)
				status = kept.AddMessage("markup", &markup);
		}
		if (status == B_OK)
			status = archive->AddMessage("kept", &kept);
	}
	if (status == B_OK && !fData->kept.empty())
		status = archive->AddInt32("next kept", fData->nextKept);

	// Format version 7.
	for (size_t i = 0; status == B_OK && i < fData->equations.size(); i++) {
		const EquationEntry& entry = fData->equations[i];
		BMessage equation;
		status = equation.AddInt32("id", entry.id);
		if (status == B_OK)
			status = equation.AddString("office math", entry.officeMath);
		BString mathML;
		if (status == B_OK
			&& !EquationAccess::Tree(entry.equation).mathML.empty()) {
			mathML = EquationAccess::Tree(entry.equation).mathML.c_str();
			status = equation.AddString("mathml", mathML);
		}
		// Shown as its linear text (Writan's Linear form).
		if (status == B_OK && EquationAccess::Tree(entry.equation).linear)
			status = equation.AddBool("linear", true);
		if (status == B_OK)
			status = archive->AddMessage("equation", &equation);
	}
	if (status == B_OK && !fData->equations.empty())
		status = archive->AddInt32("next equation", fData->nextEquation);
	return status;
}


status_t
BDocument::_SetShared(const BMessage* archive)
{
	_StylesChanged();
	fData->hyphenation = archive->GetBool("hyphenation", false);
	fData->language = archive->GetString("language", "");
	clear_styles(fData->styles);
	fData->nextStyle = 1;
	BMessage item;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenStyles;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("style", i, &item) == B_OK; i++) {
		BStyle* style = new(std::nothrow) BStyle(B_PARAGRAPH_STYLE_KIND, "");
		if (style == NULL)
			return B_NO_MEMORY;
		if (style->SetTo(&item) != B_OK || !valid_id(style->ID())
			|| !seenStyles.insert(style->ID()).second) {
			delete style;
			continue;
		}
		fData->styles.push_back(style);
		fData->nextStyle = std::max(fData->nextStyle, style->ID() + 1);
	}
	fData->nextStyle = std::max(fData->nextStyle,
		clamp_next_id(archive->GetInt32("next style", 1)));

	fData->lists.clear();
	fData->nextList = 1;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenLists;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("list", i, &item) == B_OK; i++) {
		ListEntry entry;
		entry.id = item.GetInt32("id", 0);
		if (!valid_id(entry.id) || !seenLists.insert(entry.id).second)
			continue;
		default_list_format(entry.levels, B_BULLET_LIST);
		BMessage level;
		for (int32 l = 0; l < B_LIST_LEVELS
				&& item.FindMessage("level", l, &level) == B_OK; l++) {
			list_format& f = entry.levels[l];
			f.kind = level.GetInt32("kind", f.kind) == B_NUMBERED_LIST
				? B_NUMBERED_LIST : B_BULLET_LIST;
			f.number_style = level.GetInt32("number", f.number_style);
			if (f.number_style < B_NUMBER_DECIMAL
				|| f.number_style > B_NUMBER_DECIMAL_ZERO)
				f.number_style = B_NUMBER_DECIMAL;
			f.start = std::max<int32>(0, std::min<int32>(999999,
				level.GetInt32("start", f.start)));
			const char* text;
			if (level.FindString("text", &text) == B_OK)
				strlcpy(f.text, text, sizeof(f.text));
			if (level.FindString("pattern", &text) == B_OK)
				strlcpy(f.pattern, text, sizeof(f.pattern));
			f.indent = finite_or(level.GetFloat("indent", f.indent), -1440,
				14400, f.indent);
			f.hanging = finite_or(level.GetFloat("hanging", f.hanging),
				-1440, 14400, f.hanging);
		}
		fData->lists.push_back(entry);
		fData->nextList = std::max(fData->nextList, entry.id + 1);
	}
	fData->nextList = std::max(fData->nextList,
		clamp_next_id(archive->GetInt32("next list", 1)));

	// Format version 3.
	fData->links.clear();
	fData->nextLink = 1;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenLinks;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("link", i, &item) == B_OK; i++) {
		LinkEntry entry;
		entry.id = item.GetInt32("id", 0);
		entry.url = item.GetString("url", "");
		if (!valid_id(entry.id) || entry.url.IsEmpty()
			|| !seenLinks.insert(entry.id).second)
			continue;
		fData->links.push_back(entry);
		fData->nextLink = std::max(fData->nextLink, entry.id + 1);
	}
	fData->nextLink = std::max(fData->nextLink,
		clamp_next_id(archive->GetInt32("next link", 1)));

	fData->bookmarks.clear();
	fData->nextBookmark = 1;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenBookmarks;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("bookmark", i, &item) == B_OK; i++) {
		BookmarkEntry entry;
		entry.id = item.GetInt32("id", 0);
		entry.name = item.GetString("name", "");
		if (!valid_id(entry.id) || entry.name.IsEmpty()
			|| !seenBookmarks.insert(entry.id).second)
			continue;
		fData->bookmarks.push_back(entry);
		fData->nextBookmark = std::max(fData->nextBookmark, entry.id + 1);
	}
	fData->nextBookmark = std::max(fData->nextBookmark,
		clamp_next_id(archive->GetInt32("next bookmark", 1)));

	clear_notes(fData->notes);
	fData->nextNote = 1;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenNotes;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("note", i, &item) == B_OK; i++) {
		NoteEntry entry;
		entry.id = item.GetInt32("id", 0);
		entry.kind = item.GetInt32("kind", B_FOOTNOTE) == B_ENDNOTE
			? B_ENDNOTE : B_FOOTNOTE;
		if (!valid_id(entry.id) || !seenNotes.insert(entry.id).second)
			continue;
		entry.flow = new(std::nothrow) BFlow;
		if (entry.flow == NULL)
			return B_NO_MEMORY;
		BMessage flow;
		if (item.FindMessage("flow", &flow) == B_OK)
			entry.flow->SetTo(&flow);
		fData->notes.push_back(entry);
		fData->nextNote = std::max(fData->nextNote, entry.id + 1);
	}
	fData->nextNote = std::max(fData->nextNote,
		clamp_next_id(archive->GetInt32("next note", 1)));

	// Format version 4.
	fData->trackChanges = archive->GetBool("track changes", false);
	fData->changes.clear();
	fData->nextChange = 1;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenChanges;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("change", i, &item) == B_OK; i++) {
		ChangeEntry entry;
		entry.id = item.GetInt32("id", 0);
		entry.what = (uint32)item.GetInt32("what", 0)
			& (B_CHANGE_INSERT | B_CHANGE_DELETE | B_CHANGE_FORMAT);
		if (!valid_id(entry.id) || entry.what == 0
			|| !seenChanges.insert(entry.id).second)
			continue;
		entry.author = item.GetString("author", "");
		entry.when = (time_t)item.GetInt64("when", 0);
		BMessage look;
		entry.hasCharacter = false;
		default_character_attributes(&entry.character);
		if (item.FindMessage("character", &look) == B_OK) {
			BParagraph paragraph(fData->text);
			if (paragraph.SetTo(&look) == B_OK) {
				entry.character = paragraph.AttributesAt(0);
				entry.character.change = 0;
				entry.hasCharacter = true;
			}
		}
		entry.hasParagraph = false;
		default_paragraph_attributes(&entry.paragraph);
		if (item.FindMessage("paragraph", &look) == B_OK) {
			BParagraph paragraph(fData->text);
			if (paragraph.SetTo(&look) == B_OK) {
				entry.paragraph = paragraph.Attributes();
				entry.paragraph.change = 0;
				entry.hasParagraph = true;
			}
		}
		fData->changes.push_back(entry);
		fData->nextChange = std::max(fData->nextChange, entry.id + 1);
	}
	fData->nextChange = std::max(fData->nextChange,
		clamp_next_id(archive->GetInt32("next change", 1)));
	fData->comments.clear();
	fData->nextComment = 1;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenComments;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("comment", i, &item) == B_OK; i++) {
		CommentEntry entry;
		entry.id = item.GetInt32("id", 0);
		if (!valid_id(entry.id) || !seenComments.insert(entry.id).second)
			continue;
		entry.author = item.GetString("author", "");
		entry.when = (time_t)item.GetInt64("when", 0);
		entry.text = item.GetString("text", "");
		entry.parent = std::max<int32>(0, item.GetInt32("parent", 0));
		entry.resolved = item.GetBool("resolved", false);
		fData->comments.push_back(entry);
		fData->nextComment = std::max(fData->nextComment, entry.id + 1);
	}
	fData->nextComment = std::max(fData->nextComment,
		clamp_next_id(archive->GetInt32("next comment", 1)));

	// Format version 5.
	fData->kept.clear();
	fData->nextKept = 1;
	uint64 keptBytes = 0;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenKept;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("kept", i, &item) == B_OK; i++) {
		KeptEntry entry;
		entry.id = item.GetInt32("id", 0);
		if (!valid_id(entry.id) || !seenKept.insert(entry.id).second)
			continue;
		entry.text = item.GetString("text", "");
		entry.flags = (uint32)item.GetInt32("flags", 0)
			& (B_KEPT_BLOCK | B_KEPT_EQUATION | B_KEPT_FIELD | B_KEPT_CONTROL
				| B_KEPT_FORM);
		keptBytes += entry.text.Length();
		BMessage markup;
		for (int32 m = 0; item.FindMessage("markup", m, &markup) == B_OK;
				m++) {
			KeptMarkup kept;
			kept.format = markup.GetString("format", "");
			kept.markup = markup.GetString("markup", "");
			kept.links = markup.GetString("links", "");
			if (kept.format.IsEmpty())
				continue;
			keptBytes += kept.markup.Length() + kept.links.Length();
			entry.markup.push_back(kept);
		}
		if (keptBytes > kMaxKeptBytes)
			break;
		fData->kept.push_back(entry);
		fData->nextKept = std::max(fData->nextKept, entry.id + 1);
	}
	// Review 2.12: like the other counters.
	fData->nextKept = std::max(fData->nextKept,
		clamp_next_id(archive->GetInt32("next kept", 1)));

	// Format version 7. An equation whose Office Math is the same as now
	// is not read again (undo and redo set these often).
	std::vector<EquationEntry> equations;
	equations.swap(fData->equations);
	fData->nextEquation = 1;
	// Check of round 8, N24: the equations before, found by id, not by a
	// scan for each entry.
	std::map<int32, size_t> equationsBefore;
	for (size_t k = 0; k < equations.size(); k++)
		equationsBefore[equations[k].id] = k;
	// Review 2.14: no more entries than a table holds, each id once.
	std::set<int32> seenEquations;
	for (int32 i = 0; i < kMaxSharedEntries
			&& archive->FindMessage("equation", i, &item) == B_OK; i++) {
		EquationEntry entry;
		entry.id = item.GetInt32("id", 0);
		if (!valid_id(entry.id) || !seenEquations.insert(entry.id).second
			|| (int32)fData->equations.size() >= kMaxEquations)
			continue;
		entry.officeMath = item.GetString("office math", "");
		const char* mathML = item.GetString("mathml", "");
		bool linear = item.GetBool("linear", false);
		keptBytes += entry.officeMath.Length() + strlen(mathML);
		if (keptBytes > kMaxKeptBytes)
			break;
		bool same = false;
		std::map<int32, size_t>::const_iterator before
			= equationsBefore.find(entry.id);
		if (before != equationsBefore.end()) {
			const EquationEntry& old = equations[before->second];
			if (old.officeMath == entry.officeMath
				&& EquationAccess::Tree(old.equation).mathML == mathML
				&& EquationAccess::Tree(old.equation).linear == linear) {
				entry.equation = old.equation;
				same = true;
			}
		}
		if (!same) {
			entry.equation.SetTo(entry.officeMath, B_EQUATION_OFFICE_MATH);
			// Check of round 8, N21 and N3: only one well-formed <math>
			// element is kept as the MathML a writer copies; anything else
			// is dropped and the MathML is written from the tree.
			std::string normal;
			if (mathML[0] != '\0'
				&& EquationTree::NormalMathML(mathML, normal))
				EquationAccess::Tree(entry.equation).mathML.swap(normal);
			EquationAccess::Tree(entry.equation).linear = linear;
		}
		fData->equations.push_back(entry);
		fData->nextEquation = std::max(fData->nextEquation, entry.id + 1);
	}
	fData->nextEquation = std::max(fData->nextEquation,
		clamp_next_id(archive->GetInt32("next equation", 1)));
	_EnsureParagraphs();
	return B_OK;
}


int32
BDocument::AddLink(const char* url)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (url == NULL || url[0] == '\0')
			return 0;
		int32 id = FindLink(url);
		if (id != 0)
			return id;
		if ((int32)fData->links.size() >= kMaxSharedEntries
			|| fData->nextLink > kMaxDocumentId)
			return 0;
		LinkEntry entry;
		entry.id = fData->nextLink++;
		entry.url = url;
		fData->links.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


const char*
BDocument::LinkAt(int32 id) const
{
	for (size_t i = 0; i < fData->links.size(); i++) {
		if (fData->links[i].id == id)
			return fData->links[i].url.String();
	}
	return NULL;
}


int32
BDocument::FindLink(const char* url) const
{
	if (url == NULL)
		return 0;
	for (size_t i = 0; i < fData->links.size(); i++) {
		if (fData->links[i].url == url)
			return fData->links[i].id;
	}
	return 0;
}


int32
BDocument::AddBookmark(const char* name)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (name == NULL || name[0] == '\0' || FindBookmark(name) != 0
			|| (int32)fData->bookmarks.size() >= kMaxSharedEntries
			|| fData->nextBookmark > kMaxDocumentId)
			return 0;
		BookmarkEntry entry;
		entry.id = fData->nextBookmark++;
		entry.name = name;
		fData->bookmarks.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


const char*
BDocument::BookmarkName(int32 id) const
{
	for (size_t i = 0; i < fData->bookmarks.size(); i++) {
		if (fData->bookmarks[i].id == id)
			return fData->bookmarks[i].name.String();
	}
	return NULL;
}


int32
BDocument::FindBookmark(const char* name) const
{
	if (name == NULL)
		return 0;
	for (size_t i = 0; i < fData->bookmarks.size(); i++) {
		if (fData->bookmarks[i].name == name)
			return fData->bookmarks[i].id;
	}
	return 0;
}


//! The first run of field `kind` with `target` in a paragraph, or -1.
static int32
find_field(const BParagraph* paragraph, int32 kind, int32 target)
{
	int32 offset = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		const BTextRun* run = paragraph->RunAt(i);
		const character_attributes& c = run->Attributes();
		if (c.field == kind && c.field_target == target)
			return offset;
		offset += run->Length();
	}
	return -1;
}


//! The first run of field `kind` with `target` in `flow` (its table cells
//! too); `location` names the flow and gets the block and offset.
static bool
find_field_in(BFlow* flow, int32 kind, int32 target,
	document_location* location)
{
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		BBlock* block = flow->BlockAt(b);
		if (block->Kind() == B_PARAGRAPH_BLOCK) {
			int32 offset = find_field(static_cast<BParagraph*>(block), kind,
				target);
			if (offset >= 0) {
				location->block = b;
				location->offset = offset;
				return true;
			}
			continue;
		}
		for (int32 c = 0; c < count_block_flows(block); c++) {
			BFlow* cell = block_flow_at(block, c);
			for (int32 cb = 0; cb < cell->CountBlocks(); cb++) {
				BBlock* inner = cell->BlockAt(cb);
				if (inner->Kind() != B_PARAGRAPH_BLOCK)
					continue;
				int32 offset = find_field(static_cast<BParagraph*>(inner),
					kind, target);
				if (offset >= 0) {
					location->block = b;
					location->cell = c + 1;
					location->cell_block = cb;
					location->offset = offset;
					return true;
				}
			}
		}
	}
	return false;
}


status_t
BDocument::GetBookmarkLocation(int32 id, document_location* location) const
{
	if (location == NULL || BookmarkName(id) == NULL)
		return B_BAD_VALUE;
	static const int32 kFlows[] = { B_BODY_FLOW, B_HEADER_FLOW,
		B_FOOTER_FLOW, B_HEADER_FIRST_FLOW, B_FOOTER_FIRST_FLOW,
		B_HEADER_EVEN_FLOW, B_FOOTER_EVEN_FLOW };
	for (size_t s = 0; s < fData->sections.size(); s++) {
		for (int32 f = 0; f < (int32)(sizeof(kFlows) / sizeof(kFlows[0]));
				f++) {
			*location = document_location();
			location->section = (int32)s;
			location->flow = kFlows[f];
			if (find_field_in(fData->sections[s]->Flow(kFlows[f]),
					B_FIELD_BOOKMARK, id, location))
				return B_OK;
		}
	}
	for (size_t i = 0; i < fData->notes.size(); i++) {
		*location = document_location();
		location->flow = B_NOTE_FLOW;
		location->note = fData->notes[i].id;
		if (find_field_in(fData->notes[i].flow, B_FIELD_BOOKMARK, id,
				location))
			return B_OK;
	}
	*location = document_location();
	return B_NAME_NOT_FOUND;
}


status_t
BDocument::RemoveBookmark(int32 id)
{
	for (size_t i = 0; i < fData->bookmarks.size(); i++) {
		if (fData->bookmarks[i].id == id) {
			fData->bookmarks.erase(fData->bookmarks.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


int32
BDocument::CountBookmarks() const
{
	return (int32)fData->bookmarks.size();
}


int32
BDocument::BookmarkIDAt(int32 index) const
{
	if (index < 0 || index >= CountBookmarks())
		return 0;
	return fData->bookmarks[index].id;
}


int32
BDocument::AddNote(note_kind kind)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if ((int32)fData->notes.size() >= kMaxSharedEntries
			|| fData->nextNote > kMaxDocumentId)
			return 0;
		NoteEntry entry;
		entry.id = fData->nextNote;
		entry.kind = kind == B_ENDNOTE ? B_ENDNOTE : B_FOOTNOTE;
		entry.flow = new(std::nothrow) BFlow;
		BParagraph* paragraph = new(std::nothrow) BParagraph(fData->text);
		if (entry.flow == NULL || paragraph == NULL) {
			delete entry.flow;
			delete paragraph;
			return 0;
		}
		entry.flow->AddBlock(paragraph);
		fData->notes.push_back(entry);
		fData->nextNote++;
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


BFlow*
BDocument::NoteAt(int32 id) const
{
	for (size_t i = 0; i < fData->notes.size(); i++) {
		if (fData->notes[i].id == id)
			return fData->notes[i].flow;
	}
	return NULL;
}


note_kind
BDocument::NoteKind(int32 id) const
{
	for (size_t i = 0; i < fData->notes.size(); i++) {
		if (fData->notes[i].id == id)
			return fData->notes[i].kind;
	}
	return B_FOOTNOTE;
}


status_t
BDocument::RemoveNote(int32 id)
{
	for (size_t i = 0; i < fData->notes.size(); i++) {
		if (fData->notes[i].id == id) {
			delete fData->notes[i].flow;
			fData->notes.erase(fData->notes.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


int32
BDocument::CountNotes() const
{
	return (int32)fData->notes.size();
}


int32
BDocument::NoteIDAt(int32 index) const
{
	if (index < 0 || index >= CountNotes())
		return 0;
	return fData->notes[index].id;
}


// #pragma mark - tracked changes and comments (format version 4)


static ChangeEntry*
find_change(std::vector<ChangeEntry>& changes, int32 id)
{
	for (size_t i = 0; i < changes.size(); i++) {
		if (changes[i].id == id)
			return &changes[i];
	}
	return NULL;
}


int32
BDocument::AddChange(uint32 what, const char* author, time_t when)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		what &= B_CHANGE_INSERT | B_CHANGE_DELETE | B_CHANGE_FORMAT;
		if (what == 0 || (int32)fData->changes.size() >= kMaxSharedEntries
			|| fData->nextChange > kMaxDocumentId)
			return 0;
		ChangeEntry entry;
		entry.id = fData->nextChange++;
		entry.what = what;
		entry.author = author != NULL ? author : "";
		entry.when = when;
		entry.hasCharacter = false;
		default_character_attributes(&entry.character);
		entry.hasParagraph = false;
		default_paragraph_attributes(&entry.paragraph);
		fData->changes.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


status_t
BDocument::GetChange(int32 id, uint32* what, BString* author,
	time_t* when) const
{
	ChangeEntry* entry = find_change(fData->changes, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	if (what != NULL)
		*what = entry->what;
	if (author != NULL)
		*author = entry->author;
	if (when != NULL)
		*when = entry->when;
	return B_OK;
}


status_t
BDocument::SetChangeKind(int32 id, uint32 what)
{
	ChangeEntry* entry = find_change(fData->changes, id);
	what &= B_CHANGE_INSERT | B_CHANGE_DELETE | B_CHANGE_FORMAT;
	if (entry == NULL || what == 0)
		return B_BAD_VALUE;
	entry->what = what;
	return B_OK;
}


status_t
BDocument::SetChangeFormat(int32 id, const character_attributes& before)
{
	ChangeEntry* entry = find_change(fData->changes, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	entry->character = before;
	entry->character.change = 0;
	entry->hasCharacter = true;
	return B_OK;
}


status_t
BDocument::SetChangeFormat(int32 id, const paragraph_attributes& before)
{
	ChangeEntry* entry = find_change(fData->changes, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	entry->paragraph = before;
	entry->paragraph.change = 0;
	entry->hasParagraph = true;
	return B_OK;
}


bool
BDocument::GetChangeFormat(int32 id, character_attributes* before) const
{
	ChangeEntry* entry = find_change(fData->changes, id);
	if (entry == NULL || !entry->hasCharacter || before == NULL)
		return false;
	*before = entry->character;
	return true;
}


bool
BDocument::GetChangeFormat(int32 id, paragraph_attributes* before) const
{
	ChangeEntry* entry = find_change(fData->changes, id);
	if (entry == NULL || !entry->hasParagraph || before == NULL)
		return false;
	*before = entry->paragraph;
	return true;
}


status_t
BDocument::RemoveChange(int32 id)
{
	for (size_t i = 0; i < fData->changes.size(); i++) {
		if (fData->changes[i].id == id) {
			fData->changes.erase(fData->changes.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


int32
BDocument::CountChanges() const
{
	return (int32)fData->changes.size();
}


int32
BDocument::ChangeIDAt(int32 index) const
{
	if (index < 0 || index >= (int32)fData->changes.size())
		return 0;
	return fData->changes[index].id;
}


int32
BDocument::AuthorIndex(const char* author) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (author == NULL)
			return -1;
		std::vector<BString> authors;
		for (size_t i = 0; i < fData->changes.size(); i++) {
			if (std::find(authors.begin(), authors.end(),
					fData->changes[i].author) == authors.end())
				authors.push_back(fData->changes[i].author);
		}
		for (size_t i = 0; i < fData->comments.size(); i++) {
			if (std::find(authors.begin(), authors.end(),
					fData->comments[i].author) == authors.end())
				authors.push_back(fData->comments[i].author);
		}
		for (size_t i = 0; i < authors.size(); i++) {
			if (authors[i] == author)
				return (int32)i;
		}
		return -1;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


static CommentEntry*
find_comment(std::vector<CommentEntry>& comments, int32 id)
{
	for (size_t i = 0; i < comments.size(); i++) {
		if (comments[i].id == id)
			return &comments[i];
	}
	return NULL;
}


int32
BDocument::AddComment(const char* author, time_t when, const char* text,
	int32 parent)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if ((parent != 0 && find_comment(fData->comments, parent) == NULL)
			|| (int32)fData->comments.size() >= kMaxSharedEntries
			|| fData->nextComment > kMaxDocumentId)
			return 0;
		CommentEntry entry;
		entry.id = fData->nextComment++;
		entry.author = author != NULL ? author : "";
		entry.when = when;
		entry.text = text != NULL ? text : "";
		entry.parent = parent;
		entry.resolved = false;
		fData->comments.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


status_t
BDocument::GetComment(int32 id, BString* author, time_t* when,
	BString* text, int32* parent, bool* resolved) const
{
	CommentEntry* entry = find_comment(fData->comments, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	if (author != NULL)
		*author = entry->author;
	if (when != NULL)
		*when = entry->when;
	if (text != NULL)
		*text = entry->text;
	if (parent != NULL)
		*parent = entry->parent;
	if (resolved != NULL)
		*resolved = entry->resolved;
	return B_OK;
}


status_t
BDocument::SetCommentText(int32 id, const char* text)
{
	CommentEntry* entry = find_comment(fData->comments, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	entry->text = text != NULL ? text : "";
	return B_OK;
}


status_t
BDocument::SetCommentResolved(int32 id, bool resolved)
{
	CommentEntry* entry = find_comment(fData->comments, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	entry->resolved = resolved;
	return B_OK;
}


status_t
BDocument::RemoveComment(int32 id)
{
	for (size_t i = 0; i < fData->comments.size(); i++) {
		if (fData->comments[i].id == id) {
			fData->comments.erase(fData->comments.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


int32
BDocument::CountComments() const
{
	return (int32)fData->comments.size();
}


int32
BDocument::CommentIDAt(int32 index) const
{
	if (index < 0 || index >= (int32)fData->comments.size())
		return 0;
	return fData->comments[index].id;
}


//! Finds a field run anywhere: the body, header and footer of every
//! section, and the notes.
static bool
find_field_anywhere(const std::vector<BSection*>& sections,
	const std::vector<NoteEntry>& notes, int32 kind, int32 target,
	document_location* location)
{
	static const int32 kFlows[] = { B_BODY_FLOW, B_HEADER_FLOW,
		B_FOOTER_FLOW, B_HEADER_FIRST_FLOW, B_FOOTER_FIRST_FLOW,
		B_HEADER_EVEN_FLOW, B_FOOTER_EVEN_FLOW };
	for (size_t s = 0; s < sections.size(); s++) {
		for (int32 f = 0; f < (int32)(sizeof(kFlows) / sizeof(kFlows[0]));
				f++) {
			*location = document_location();
			location->section = (int32)s;
			location->flow = kFlows[f];
			if (find_field_in(sections[s]->Flow(kFlows[f]), kind, target,
					location))
				return true;
		}
	}
	for (size_t i = 0; i < notes.size(); i++) {
		*location = document_location();
		location->flow = B_NOTE_FLOW;
		location->note = notes[i].id;
		if (find_field_in(notes[i].flow, kind, target, location))
			return true;
	}
	return false;
}


status_t
BDocument::GetCommentExtent(int32 id, document_extent* extent) const
{
	if (extent == NULL || find_comment(fData->comments, id) == NULL)
		return B_BAD_VALUE;
	if (!find_field_anywhere(fData->sections, fData->notes,
			B_FIELD_COMMENT_START, id, &extent->start)
		|| !find_field_anywhere(fData->sections, fData->notes,
			B_FIELD_COMMENT_END, id, &extent->end)) {
		return B_NAME_NOT_FOUND;
	}
	// The end is after its run, so the extent covers it.
	extent->end.offset += 3;
	return B_OK;
}


// #pragma mark - kept as read (format version 5)


static KeptEntry*
find_kept(std::vector<KeptEntry>& kept, int32 id)
{
	for (size_t i = 0; i < kept.size(); i++) {
		if (kept[i].id == id)
			return &kept[i];
	}
	return NULL;
}


int32
BDocument::AddKept(const char* text, uint32 flags)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (text == NULL)
			text = "";
		if (fData->KeptBytes() + strlen(text) > kMaxKeptBytes
			|| (int32)fData->kept.size() >= kMaxSharedEntries
			|| fData->nextKept > kMaxDocumentId)
			return 0;
		KeptEntry entry;
		entry.id = fData->nextKept++;
		entry.text = text;
		entry.flags = flags & (B_KEPT_BLOCK | B_KEPT_EQUATION | B_KEPT_FIELD
			| B_KEPT_CONTROL | B_KEPT_FORM);
		fData->kept.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


status_t
BDocument::GetKept(int32 id, BString* text, uint32* flags) const
{
	KeptEntry* entry = find_kept(fData->kept, id);
	if (entry == NULL)
		return B_BAD_VALUE;
	if (text != NULL)
		*text = entry->text;
	if (flags != NULL)
		*flags = entry->flags;
	return B_OK;
}


status_t
BDocument::SetKeptMarkup(int32 id, const char* format, const char* markup,
	const char* links)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		KeptEntry* entry = find_kept(fData->kept, id);
		if (entry == NULL || format == NULL || format[0] == '\0')
			return B_BAD_VALUE;
		if (markup == NULL)
			markup = "";
		if (links == NULL)
			links = "";
		if (fData->KeptBytes() + strlen(markup) + strlen(links) > kMaxKeptBytes)
			return B_NO_MEMORY;
		for (size_t i = 0; i < entry->markup.size(); i++) {
			if (entry->markup[i].format == format) {
				entry->markup[i].markup = markup;
				entry->markup[i].links = links;
				return B_OK;
			}
		}
		KeptMarkup kept;
		kept.format = format;
		kept.markup = markup;
		kept.links = links;
		entry->markup.push_back(kept);
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


bool
BDocument::GetKeptMarkup(int32 id, const char* format, BString* markup,
	BString* links) const
{
	KeptEntry* entry = find_kept(fData->kept, id);
	if (entry == NULL || format == NULL)
		return false;
	for (size_t i = 0; i < entry->markup.size(); i++) {
		if (entry->markup[i].format == format) {
			if (markup != NULL)
				*markup = entry->markup[i].markup;
			if (links != NULL)
				*links = entry->markup[i].links;
			return true;
		}
	}
	return false;
}


int32
BDocument::CopyKept(const BDocument& other, int32 id)
{
	if (&other == this)
		return id;
	KeptEntry* entry = find_kept(other.fData->kept, id);
	if (entry == NULL)
		return 0;
	int32 copy = AddKept(entry->text, entry->flags);
	for (size_t i = 0; copy != 0 && i < entry->markup.size(); i++) {
		SetKeptMarkup(copy, entry->markup[i].format,
			entry->markup[i].markup, entry->markup[i].links);
	}
	return copy;
}


status_t
BDocument::RemoveKept(int32 id)
{
	for (size_t i = 0; i < fData->kept.size(); i++) {
		if (fData->kept[i].id == id) {
			fData->kept.erase(fData->kept.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


int32
BDocument::CountKept() const
{
	return (int32)fData->kept.size();
}


int32
BDocument::KeptIDAt(int32 index) const
{
	if (index < 0 || index >= (int32)fData->kept.size())
		return 0;
	return fData->kept[index].id;
}


status_t
BDocument::AddKeptPart(const char* format, const char* path,
	const char* type, const char* reference, const void* data, size_t size)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (format == NULL || format[0] == '\0' || path == NULL
			|| path[0] == '\0' || (data == NULL && size > 0))
			return B_BAD_VALUE;
		size_t at = fData->keptParts.size();
		uint64 bytes = fData->KeptBytes();
		for (size_t i = 0; i < fData->keptParts.size(); i++) {
			if (fData->keptParts[i].format == format
				&& fData->keptParts[i].path == path) {
				at = i;
				bytes -= fData->keptParts[i].data.size();
			}
		}
		// Review 2.12: compared without adding, so a huge size cannot wrap.
		if (size > kMaxKeptBytes || bytes > kMaxKeptBytes - size
			|| (at == fData->keptParts.size()
				&& (int32)fData->keptParts.size() >= kMaxKeptParts))
			return B_NO_MEMORY;
		KeptPart part;
		part.format = format;
		part.path = path;
		part.type = type != NULL ? type : "";
		part.reference = reference != NULL ? reference : "";
		part.data.assign((const char*)data, (const char*)data + size);
		if (at == fData->keptParts.size())
			fData->keptParts.push_back(part);
		else
			fData->keptParts[at] = part;
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


int32
BDocument::CountKeptParts() const
{
	return (int32)fData->keptParts.size();
}


status_t
BDocument::GetKeptPart(int32 index, BString* format, BString* path,
	BString* type, BString* reference, const void** data, size_t* size) const
{
	if (index < 0 || index >= (int32)fData->keptParts.size())
		return B_BAD_INDEX;
	const KeptPart& part = fData->keptParts[index];
	if (format != NULL)
		*format = part.format;
	if (path != NULL)
		*path = part.path;
	if (type != NULL)
		*type = part.type;
	if (reference != NULL)
		*reference = part.reference;
	if (data != NULL)
		*data = part.data.empty() ? NULL : &part.data[0];
	if (size != NULL)
		*size = part.data.size();
	return B_OK;
}


void
BDocument::RemoveKeptParts()
{
	fData->keptParts.clear();
}


const char*
BDocument::Watermark(watermark_format* format) const
{
	if (format != NULL)
		*format = fData->watermarkFormat;
	return fData->watermark.String();
}


// #pragma mark - equations (format version 7)


static EquationEntry*
find_equation(std::vector<EquationEntry>& equations, int32 id)
{
	for (size_t i = 0; i < equations.size(); i++) {
		if (equations[i].id == id)
			return &equations[i];
	}
	return NULL;
}


int32
BDocument::AddEquation(const BEquation& equation)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		// Check of round 8, N30: a document without memory has no list.
		if (fData == NULL || equation.InitCheck() == B_NO_MEMORY
			|| (int32)fData->equations.size() >= kMaxEquations
			|| fData->nextEquation > kMaxDocumentId)
			return 0;
		EquationEntry entry;
		entry.equation = equation;
		if (entry.equation.InitCheck() == B_NO_MEMORY
			|| entry.equation.GetText(&entry.officeMath,
				B_EQUATION_OFFICE_MATH) != B_OK
			|| fData->KeptBytes() + entry.officeMath.Length()
				+ EquationAccess::Tree(entry.equation).mathML.size()
				> kMaxKeptBytes)
			return 0;
		entry.id = fData->nextEquation++;
		fData->equations.push_back(entry);
		return entry.id;
	} catch (const std::bad_alloc&) {
		return 0;
	}
}


status_t
BDocument::GetEquation(int32 id, BEquation* equation) const
{
	// Check of round 8, N28 and N30.
	if (fData == NULL)
		return B_NO_MEMORY;
	EquationEntry* entry = find_equation(fData->equations, id);
	if (entry == NULL)
		return B_NAME_NOT_FOUND;
	if (equation != NULL) {
		*equation = entry->equation;
		if (equation->InitCheck() == B_NO_MEMORY)
			return B_NO_MEMORY;
	}
	return B_OK;
}


status_t
BDocument::SetEquation(int32 id, const BEquation& equation)
{
	// Check of round 8, N28 and N30.
	if (fData == NULL)
		return B_NO_MEMORY;
	try {
		EquationEntry* entry = find_equation(fData->equations, id);
		if (entry == NULL)
			return B_NAME_NOT_FOUND;
		if (equation.InitCheck() == B_NO_MEMORY)
			return B_NO_MEMORY;
		BString officeMath;
		status_t status = equation.GetText(&officeMath,
			B_EQUATION_OFFICE_MATH);
		if (status != B_OK)
			return status;
		// N8: the MathML counts too.
		uint64 before = entry->officeMath.Length()
			+ EquationAccess::Tree(entry->equation).mathML.size();
		uint64 after = officeMath.Length()
			+ EquationAccess::Tree(equation).mathML.size();
		if (fData->KeptBytes() - before + after > kMaxKeptBytes)
			return B_NO_MEMORY;
		BEquation copy(equation);
		if (copy.InitCheck() == B_NO_MEMORY)
			return B_NO_MEMORY;
		entry->equation = copy;
		if (entry->equation.InitCheck() == B_NO_MEMORY)
			return B_NO_MEMORY;
		entry->officeMath = officeMath;
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


int32
BDocument::CopyEquation(const BDocument& other, int32 id)
{
	if (&other == this)
		return id;
	// Check of round 8, N30.
	if (fData == NULL || other.fData == NULL)
		return 0;
	EquationEntry* entry = find_equation(other.fData->equations, id);
	if (entry == NULL)
		return 0;
	return AddEquation(entry->equation);
}


status_t
BDocument::RemoveEquation(int32 id)
{
	// Check of round 8, N30.
	if (fData == NULL)
		return B_NO_MEMORY;
	for (size_t i = 0; i < fData->equations.size(); i++) {
		if (fData->equations[i].id == id) {
			fData->equations.erase(fData->equations.begin() + i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


int32
BDocument::CountEquations() const
{
	// Check of round 8, N30.
	return fData != NULL ? (int32)fData->equations.size() : 0;
}


int32
BDocument::EquationIDAt(int32 index) const
{
	if (fData == NULL || index < 0
		|| index >= (int32)fData->equations.size())
		return 0;
	return fData->equations[index].id;
}


void
BDocument::SetWatermark(const char* text, const watermark_format* format)
{
	fData->watermark = text != NULL ? text : "";
	// One line across the page.
	fData->watermark.ReplaceAll('\n', ' ');
	fData->watermark.Truncate(utf8_prefix(fData->watermark.String(),
		fData->watermark.Length(), 1024));
	if (format != NULL) {
		fData->watermarkFormat = *format;
		// Review 2.18: as Unflatten() reads it.
		watermark_format& f = fData->watermarkFormat;
		f.width = finite_or(f.width, 0, 4000, 0);
		f.height = finite_or(f.height, 0, 4000, 0);
		f.flags &= B_WATERMARK_DIAGONAL;
	}
}


}	// namespace BDocumentKit
