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

#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/TextRun.h>

#include <unicode/ubrk.h>
#include <unicode/utext.h>

#include <algorithm>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>


namespace BDocumentKit {


struct BDocument::Data {
	BString					title;
	BString					author;
	BString					language;
	BString					status;
	character_attributes	text;
	std::vector<BSection*>	sections;
	// Fields of a newer writer that this library does not know.
	BMessage				extra;
};


static const char* kKnownFields[] = { "r5:version", "title", "author",
	"language", "status", "text", "section", NULL };


static void
clear_sections(std::vector<BSection*>& sections)
{
	for (size_t i = 0; i < sections.size(); i++)
		delete sections[i];
	sections.clear();
}


BDocument::BDocument(const page_setup& setup,
	const character_attributes& text)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData == NULL)
		return;
	fData->text = text;
	BSection* section = new(std::nothrow) BSection(setup);
	BParagraph* paragraph = new(std::nothrow) BParagraph(text);
	if (section == NULL || paragraph == NULL) {
		delete section;
		delete paragraph;
		return;
	}
	section->AddBlock(paragraph);
	fData->sections.push_back(section);
}


BDocument::BDocument(const BDocument& other)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	*this = other;
}


BDocument::~BDocument()
{
	if (fData != NULL)
		clear_sections(fData->sections);
	delete fData;
}


BDocument&
BDocument::operator=(const BDocument& other)
{
	if (this == &other || fData == NULL || other.fData == NULL)
		return *this;
	fData->title = other.fData->title;
	fData->author = other.fData->author;
	fData->language = other.fData->language;
	fData->status = other.fData->status;
	fData->text = other.fData->text;
	fData->extra = other.fData->extra;
	clear_sections(fData->sections);
	for (size_t i = 0; i < other.fData->sections.size(); i++) {
		BSection* section
			= new(std::nothrow) BSection(*other.fData->sections[i]);
		if (section != NULL)
			fData->sections.push_back(section);
	}
	return *this;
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


const character_attributes&
BDocument::DefaultAttributes() const
{
	return fData->text;
}


void
BDocument::SetDefaultAttributes(const character_attributes& attributes)
{
	fData->text = attributes;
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
	if (section == NULL)
		return B_BAD_VALUE;
	if (index < 0 || index > CountSections())
		index = CountSections();
	fData->sections.insert(fData->sections.begin() + index, section);
	return B_OK;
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
	document_position position = { 0, 0, 0 };
	return position;
}


document_position
BDocument::End() const
{
	document_position position = { 0, 0, 0 };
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
BDocument::CopyRange(const document_range& range, BDocument* fragment) const
{
	if (fData == NULL || fragment == NULL || fragment->fData == NULL)
		return B_BAD_VALUE;
	if (CountSections() == 0)
		return B_BAD_VALUE;
	document_range r = range;
	if (compare_positions(r.end, r.start) < 0)
		std::swap(r.start, r.end);

	BSection* first = SectionAt(r.start.section);
	if (first == NULL)
		return B_BAD_VALUE;
	clear_sections(fragment->fData->sections);
	fragment->fData->text = fData->text;
	BSection* out = new(std::nothrow) BSection(first->PageSetup());
	if (out == NULL)
		return B_NO_MEMORY;
	fragment->fData->sections.push_back(out);

	for (int32 s = r.start.section; s <= r.end.section; s++) {
		BSection* section = SectionAt(s);
		if (section == NULL)
			break;
		int32 firstBlock = s == r.start.section ? r.start.block : 0;
		int32 lastBlock = s == r.end.section ? r.end.block
			: section->CountBlocks() - 1;
		for (int32 b = firstBlock; b <= lastBlock; b++) {
			BBlock* block = section->BlockAt(b);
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
					? std::min(r.start.offset, length) : 0;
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
}


void
BDocument::GetText(const document_range& range, BString* text) const
{
	text->Truncate(0);
	for (int32 s = range.start.section; s <= range.end.section; s++) {
		BSection* section = SectionAt(s);
		if (section == NULL)
			break;
		int32 first = s == range.start.section ? range.start.block : 0;
		int32 last = s == range.end.section ? range.end.block
			: section->CountBlocks() - 1;
		for (int32 b = first; b <= last; b++) {
			BParagraph* paragraph = ParagraphAt(s, b);
			if (b != first || s != range.start.section)
				*text << '\n';
			if (paragraph == NULL)
				continue;
			int32 from = (s == range.start.section && b == first)
				? range.start.offset : 0;
			int32 to = (s == range.end.section && b == last)
				? range.end.offset : paragraph->Length();
			if (to > from)
				text->Append(paragraph->Text() + from, to - from);
		}
	}
}


int32
BDocument::CountWords() const
{
	BString all;
	document_range range = { Start(), End() };
	GetText(range, &all);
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
	return status;
}


status_t
BDocument::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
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
	if (status == B_OK)
		status = archive->AddString("language", fData->language);
	if (status == B_OK)
		status = archive->AddString("status", fData->status);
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
	return status;
}


status_t
BDocument::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL || archive->what != R5_DOCUMENT_FORMAT)
		return B_BAD_VALUE;

	fData->title = archive->GetString("title", "");
	fData->author = archive->GetString("author", "");
	fData->language = archive->GetString("language", "");
	fData->status = archive->GetString("status", "");
	default_character_attributes(&fData->text);
	BMessage text;
	if (archive->FindMessage("text", &text) == B_OK) {
		character_attributes& c = fData->text;
		const char* value;
		if (text.FindString("family", &value) == B_OK && value[0] != '\0')
			strlcpy(c.family, value, sizeof(c.family));
		c.face = (uint16)text.GetInt32("face", 0) & (B_BOLD_FACE
			| B_ITALIC_FACE | B_UNDERSCORE_FACE | B_STRIKEOUT_FACE);
		float size = text.GetFloat("size", c.size);
		if (size > 0)
			c.size = size;
		c.color = text.GetColor("color", c.color);
		if (text.FindString("language", &value) == B_OK)
			strlcpy(c.language, value, sizeof(c.language));
	}

	clear_sections(fData->sections);
	BMessage item;
	for (int32 i = 0; archive->FindMessage("section", i, &item) == B_OK;
			i++) {
		page_setup setup;
		default_page_setup(&setup, false);
		BSection* section = new(std::nothrow) BSection(setup);
		if (section == NULL)
			return B_NO_MEMORY;
		section->SetTo(&item);
		fData->sections.push_back(section);
	}
	// A document always has a section with a paragraph in it.
	if (fData->sections.empty()) {
		page_setup setup;
		default_page_setup(&setup, false);
		BSection* section = new(std::nothrow) BSection(setup);
		if (section == NULL)
			return B_NO_MEMORY;
		fData->sections.push_back(section);
	}
	for (size_t i = 0; i < fData->sections.size(); i++) {
		if (fData->sections[i]->CountBlocks() == 0) {
			fData->sections[i]->AddBlock(
				new(std::nothrow) BParagraph(fData->text));
		}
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
}


status_t
BDocument::Flatten(BPositionIO* stream) const
{
	BMessage archive;
	status_t status = Archive(&archive);
	if (status != B_OK)
		return status;
	ssize_t size = archive.FlattenedSize();
	if (size < 0)
		return size;
	r5_document_header header;
	header.magic = B_HOST_TO_BENDIAN_INT32(R5_DOCUMENT_FORMAT);
	header.header_size = B_HOST_TO_BENDIAN_INT32(sizeof(header));
	header.version = B_HOST_TO_BENDIAN_INT32(R5_DOCUMENT_FORMAT_VERSION);
	header.data_size = B_HOST_TO_BENDIAN_INT32((uint32)size);
	ssize_t written = stream->Write(&header, sizeof(header));
	if (written != (ssize_t)sizeof(header))
		return written < 0 ? written : B_IO_ERROR;
	return archive.Flatten(stream);
}


status_t
BDocument::Unflatten(BPositionIO* stream)
{
	r5_document_header header;
	ssize_t read = stream->Read(&header, sizeof(header));
	if (read != (ssize_t)sizeof(header))
		return read < 0 ? read : B_BAD_DATA;
	if (B_BENDIAN_TO_HOST_INT32(header.magic) != R5_DOCUMENT_FORMAT)
		return B_BAD_TYPE;
	uint32 headerSize = B_BENDIAN_TO_HOST_INT32(header.header_size);
	uint32 dataSize = B_BENDIAN_TO_HOST_INT32(header.data_size);
	if (headerSize < sizeof(header) || headerSize > 4096
		|| dataSize == 0 || dataSize > 512 * 1024 * 1024)
		return B_BAD_DATA;
	// A newer header is longer; the rest of it is skipped.
	if (headerSize > sizeof(header))
		stream->Seek(headerSize - sizeof(header), SEEK_CUR);
	char* data = (char*)malloc(dataSize);
	if (data == NULL)
		return B_NO_MEMORY;
	read = stream->Read(data, dataSize);
	status_t status = B_BAD_DATA;
	if (read == (ssize_t)dataSize) {
		BMessage archive;
		status = archive.Unflatten(data);
		if (status == B_OK)
			status = SetTo(&archive);
	}
	free(data);
	return status;
}


static void
attributes_from_font(character_attributes* c, const BFont& font,
	const rgb_color& color)
{
	font_family family;
	font_style style;
	font.GetFamilyAndStyle(&family, &style);
	strlcpy(c->family, family, sizeof(c->family));
	c->face = font.Face() & (B_BOLD_FACE | B_ITALIC_FACE | B_UNDERSCORE_FACE
		| B_STRIKEOUT_FACE);
	c->size = font.Size();
	c->color = color;
	c->color.alpha = 255;
}


status_t
BDocument::GetStyledText(BString* text, text_run_array** _runs) const
{
	text->Truncate(0);
	struct Run {
		int32			offset;
		BFont			font;
		rgb_color		color;
	};
	std::vector<Run> runs;
	for (int32 s = 0; s < CountSections(); s++) {
		BSection* section = SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			if (s != 0 || b != 0)
				*text << '\n';
			BParagraph* paragraph = ParagraphAt(s, b);
			if (paragraph == NULL)
				continue;
			for (int32 r = 0; r < paragraph->CountRuns(); r++) {
				const BTextRun* run = paragraph->RunAt(r);
				const character_attributes& c = run->Attributes();
				Run item;
				item.offset = text->Length();
				const char* family = c.family[0] != '\0' ? c.family
					: fData->text.family;
				if (item.font.SetFamilyAndFace(family,
						c.face != 0 ? c.face : B_REGULAR_FACE) != B_OK)
					item.font = *be_plain_font;
				item.font.SetSize(c.size > 0 ? c.size : fData->text.size);
				item.color = c.color;
				if (run->Length() > 0 || runs.empty())
					runs.push_back(item);
				*text << run->Text();
			}
		}
	}
	if (_runs == NULL)
		return B_OK;
	text_run_array* array = BTextView::AllocRunArray(runs.size());
	if (array == NULL)
		return B_NO_MEMORY;
	for (size_t i = 0; i < runs.size(); i++) {
		array->runs[i].offset = runs[i].offset;
		array->runs[i].font = runs[i].font;
		array->runs[i].color = runs[i].color;
	}
	*_runs = array;
	return B_OK;
}


status_t
BDocument::SetToStyledText(const char* text, int32 length,
	const text_run_array* runs)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (length < 0)
		length = strlen(text);
	page_setup setup;
	default_page_setup(&setup, false);
	if (CountSections() > 0)
		setup = SectionAt(0)->PageSetup();
	clear_sections(fData->sections);
	BSection* section = new(std::nothrow) BSection(setup);
	if (section == NULL)
		return B_NO_MEMORY;
	fData->sections.push_back(section);

	BParagraph* paragraph = new(std::nothrow) BParagraph(fData->text);
	if (paragraph == NULL)
		return B_NO_MEMORY;
	section->AddBlock(paragraph);
	int32 run = 0;
	int32 start = 0;
	while (start < length) {
		character_attributes c = fData->text;
		if (runs != NULL && runs->count > 0) {
			while (run + 1 < runs->count
				&& runs->runs[run + 1].offset <= start)
				run++;
			attributes_from_font(&c, runs->runs[run].font,
				runs->runs[run].color);
		}
		int32 end = length;
		if (runs != NULL && run + 1 < runs->count)
			end = std::min(end, (int32)runs->runs[run + 1].offset);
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
	return B_OK;
}


}	// namespace BDocumentKit
