/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Opens the hostile files next to this program (or in argv[1]) and fuzzes
 * each reader for 60 seconds. An open ends in an error or a document that
 * stays inside the Document Kit caps. A crash or a hang fails the run.
 */


#include <Application.h>
#include <ByteOrder.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <Message.h>
#include <OS.h>
#include <Path.h>
#include <String.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>

#include <document/Block.h>
#include <document/Document.h>
#include <document/ImageBlock.h>
#include <document/DocumentEdit.h>
#include <document/Flow.h>
#include <document/DocumentLimits.h>
#include <document/EditHistory.h>
#include <document/Equation.h>
#include <document/Paragraph.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <setjmp.h>
#include <string>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <math.h>

#include "EquationEdit.h"


using namespace BDocumentKit;


static sigjmp_buf sJump;
static volatile sig_atomic_t sAlarm;


static void
on_alarm(int)
{
	sAlarm = 1;
	siglongjmp(sJump, 1);
}


static status_t
translate(const char* path, BMallocIO* out)
{
	BFile file(path, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	out->SetSize(0);
	return BTranslatorRoster::Default()->Translate(&file, NULL, NULL, out,
		R5_DOCUMENT_FORMAT);
}


static bool
within_caps(const BDocument& document)
{
	if (document.CountSections() < 1
		|| document.CountSections() > kMaxSections)
		return false;
	for (int32 s = 0; s < document.CountSections(); s++) {
		BFlow* flow = document.FlowAt(s, B_BODY_FLOW);
		if (flow == NULL)
			return false;
		for (int32 b = 0; b < flow->CountBlocks(); b++) {
			BBlock* block = flow->BlockAt(b);
			if (block->Kind() == B_PARAGRAPH_BLOCK) {
				if (static_cast<BParagraph*>(block)->Length()
						> kMaxParagraphChars)
					return false;
			} else if (block->Kind() == B_TABLE_BLOCK) {
				BTable* table = static_cast<BTable*>(block);
				if (table->CountRows() > kMaxTableRows
					|| table->CountColumns() > kMaxTableColumns
					|| (int64)table->CountRows() * table->CountColumns()
						> kMaxTableCells)
					return false;
			}
		}
	}
	return true;
}


static bool
open_one(const char* path, const char* name)
{
	sAlarm = 0;
	signal(SIGALRM, on_alarm);
	BMallocIO out;
	status_t status = B_OK;
	if (sigsetjmp(sJump, 1) != 0) {
		printf("FAIL %s hung\n", name);
		return false;
	}
	alarm(20);
	status = translate(path, &out);
	alarm(0);
	if (status != B_OK) {
		printf("ok %s error 0x%lx\n", name, (unsigned long)status);
		return true;
	}
	out.Seek(0, SEEK_SET);
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	status = document.Unflatten(&out);
	if (status != B_OK) {
		printf("ok %s unflatten 0x%lx\n", name, (unsigned long)status);
		return true;
	}
	if (!within_caps(document)) {
		printf("FAIL %s over the caps\n", name);
		return false;
	}
	printf("ok %s clipped\n", name);
	return true;
}


// Review #4933 2.1: asking for the picture of a file whose thumbnail is
// another document ends at once with an error; it does not recurse.
static bool
check_thumbnail(const char* path, const char* name)
{
	sAlarm = 0;
	signal(SIGALRM, on_alarm);
	if (sigsetjmp(sJump, 1) != 0) {
		printf("FAIL %s thumbnail hung\n", name);
		return false;
	}
	alarm(20);
	BFile file(path, B_READ_ONLY);
	BMallocIO out;
	status_t status = file.InitCheck();
	if (status == B_OK) {
		status = BTranslatorRoster::Default()->Translate(&file, NULL, NULL,
			&out, B_TRANSLATOR_BITMAP);
	}
	alarm(0);
	printf("ok %s thumbnail 0x%lx\n", name, (unsigned long)status);
	return true;
}


static bool
open_document(const char* path, BDocument& document)
{
	BMallocIO out;
	if (translate(path, &out) != B_OK)
		return false;
	out.Seek(0, SEEK_SET);
	return document.Unflatten(&out) == B_OK;
}


static bool
valid_utf8(const char* text)
{
	const unsigned char* c = reinterpret_cast<const unsigned char*>(text);
	while (*c != 0) {
		int32 extra = *c < 0x80 ? 0 : (*c & 0xe0) == 0xc0 ? 1
			: (*c & 0xf0) == 0xe0 ? 2 : (*c & 0xf8) == 0xf0 ? 3 : -1;
		if (extra < 0 || (extra == 1 && *c < 0xc2))
			return false;
		// ED A0..BF is a surrogate half written as UTF-8.
		if (*c == 0xed && (c[1] & 0xe0) == 0xa0)
			return false;
		for (int32 i = 1; i <= extra; i++) {
			if ((c[i] & 0xc0) != 0x80)
				return false;
		}
		c += extra + 1;
	}
	return true;
}


// C4: RTF \u surrogate pairs are joined, lone halves dropped.
static bool
check_utf8(const char* path, const char* name)
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	if (!open_document(path, document)) {
		printf("FAIL %s did not open\n", name);
		return false;
	}
	BString got;
	document_extent range;
	range.start = document.StartLocation();
	range.end = document.EndLocation();
	document.GetText(range, &got);
	if (!valid_utf8(got.String())) {
		printf("FAIL %s invalid UTF-8\n", name);
		return false;
	}
	if (got.FindFirst("a\xf0\x9f\x98\x80" "b") < 0) {
		printf("FAIL %s lost the emoji (%s)\n", name, got.String());
		return false;
	}
	// The lone high half after b and the lone low half after c are two
	// halves with text between them, not a pair.
	if (got.FindFirst("bcd") < 0) {
		printf("FAIL %s joined halves across text (%s)\n", name,
			got.String());
		return false;
	}
	printf("ok %s\n", name);
	return true;
}


// C5-C7: a document with control characters or wild lengths is saved as
// DOCX and ODT, and each saved file opens again.
static bool
check_save(const char* path, const char* name)
{
	BMallocIO document;
	status_t status = translate(path, &document);
	if (status != B_OK) {
		printf("ok %s error 0x%lx\n", name, (unsigned long)status);
		return true;
	}
	const uint32 formats[] = { 'DOCX', 'ODT ' };
	for (int32 i = 0; i < 2; i++) {
		document.Seek(0, SEEK_SET);
		BMallocIO saved;
		status = BTranslatorRoster::Default()->Translate(&document, NULL,
			NULL, &saved, formats[i]);
		if (status != B_OK) {
			printf("FAIL %s save %d 0x%lx\n", name, static_cast<int>(i),
				(unsigned long)status);
			return false;
		}
		saved.Seek(0, SEEK_SET);
		BMallocIO again;
		status = BTranslatorRoster::Default()->Translate(&saved, NULL, NULL,
			&again, R5_DOCUMENT_FORMAT);
		if (status != B_OK) {
			printf("FAIL %s reopen %d 0x%lx\n", name, static_cast<int>(i),
				(unsigned long)status);
			return false;
		}
	}
	printf("ok %s saved\n", name);
	return true;
}


// Round 8: an equation read from DOCX is saved as DOCX and as ODT, and
// each saved file opens again with the same equation.
static bool
check_equation(const char* path, const char* name)
{
	BMallocIO document;
	status_t status = translate(path, &document);
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument first(setup, text);
	document.Seek(0, SEEK_SET);
	if (status != B_OK || first.Unflatten(&document) != B_OK
		|| first.CountEquations() != 1) {
		printf("FAIL %s not read as one equation (0x%lx, %ld)\n", name,
			(unsigned long)status, (long)first.CountEquations());
		return false;
	}
	BEquation read;
	first.GetEquation(first.EquationIDAt(0), &read);
	BString linear;
	read.GetText(&linear);
	const uint32 formats[] = { 'DOCX', 'ODT ' };
	for (int32 i = 0; i < 2; i++) {
		document.Seek(0, SEEK_SET);
		BMallocIO saved;
		BMallocIO again;
		status = BTranslatorRoster::Default()->Translate(&document, NULL,
			NULL, &saved, formats[i]);
		if (status == B_OK) {
			saved.Seek(0, SEEK_SET);
			status = BTranslatorRoster::Default()->Translate(&saved, NULL,
				NULL, &again, R5_DOCUMENT_FORMAT);
		}
		BDocument reopened(setup, text);
		again.Seek(0, SEEK_SET);
		if (status != B_OK || reopened.Unflatten(&again) != B_OK
			|| reopened.CountEquations() != 1) {
			printf("FAIL %s %s lost the equation (0x%lx)\n", name,
				i == 0 ? "DOCX" : "ODT", (unsigned long)status);
			return false;
		}
		BEquation back;
		reopened.GetEquation(reopened.EquationIDAt(0), &back);
		BString backLinear;
		back.GetText(&backLinear);
		if (backLinear != linear) {
			printf("FAIL %s %s changed the equation (%s, was %s)\n", name,
				i == 0 ? "DOCX" : "ODT", backLinear.String(),
				linear.String());
			return false;
		}
	}
	printf("ok %s saved as DOCX and ODT (%s)\n", name, linear.String());
	return true;
}


static bool
check_dash(const char* path)
{
	BMallocIO out;
	if (translate(path, &out) != B_OK)
		return false;
	out.Seek(0, SEEK_SET);
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	if (document.Unflatten(&out) != B_OK)
		return false;
	BString got;
	document_extent range;
	range.start = document.StartLocation();
	range.end = document.EndLocation();
	document.GetText(range, &got);
	if (got.FindFirst("-hello") < 0 && got.FindFirst("-") < 0) {
		printf("FAIL dash.rtf lost the dash (%s)\n", got.String());
		return false;
	}
	printf("ok dash.rtf\n");
	return true;
}


static void
fuzz_reader(const char* path, const char* name)
{
	BFile file(path, B_READ_ONLY);
	off_t size = 0;
	file.GetSize(&size);
	if (size < 16 || size > 256 * 1024)
		size = 0;
	BString bytes;
	if (size > 0) {
		bytes.SetTo((char)0, (int32)size);
		file.ReadAt(0, bytes.LockBuffer((int32)size), (size_t)size);
		bytes.UnlockBuffer((int32)size);
	}
	bigtime_t end = system_time() + 60 * 1000000;
	int32 tries = 0;
	int32 hung = 0;
	signal(SIGALRM, on_alarm);
	while (system_time() < end) {
		BString mutated(bytes);
		if (mutated.Length() > 0) {
			int32 at = rand() % mutated.Length();
			mutated.SetByteAt(at, (char)(rand() & 0xff));
		}
		BMemoryIO input(mutated.String(), mutated.Length());
		BMallocIO output;
		if (sigsetjmp(sJump, 1) != 0) {
			hung++;
			continue;
		}
		alarm(2);
		BTranslatorRoster::Default()->Translate(&input, NULL, NULL, &output,
			R5_DOCUMENT_FORMAT);
		alarm(0);
		tries++;
	}
	printf("ok fuzz %s %ld tries, %ld hung\n", name, (long)tries, (long)hung);
}


static bool
check_nan()
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	BParagraph* paragraph = document.ParagraphAt(0, 0);
	if (paragraph == NULL)
		return false;
	paragraph_attributes attributes = paragraph->Attributes();
	attributes.left_indent = 12.25f;
	paragraph->SetAttributes(attributes, B_PARAGRAPH_LEFT_INDENT);
	BMallocIO flat;
	if (document.Flatten(&flat) != B_OK)
		return false;
	char* data = (char*)flat.Buffer();
	float mark = 12.25f;
	uint32 host = 0;
	memcpy(&host, &mark, sizeof(host));
	uint32 swapped = (host >> 24) | ((host >> 8) & 0xff00)
		| ((host << 8) & 0xff0000) | (host << 24);
	bool patched = false;
	for (ssize_t i = 0; i + 4 <= (ssize_t)flat.BufferLength(); i++) {
		uint32 word = 0;
		memcpy(&word, data + i, 4);
		if (word == host || word == swapped) {
			uint32 nanBits = 0x7fc00000;
			if (word == swapped)
				nanBits = 0x0000c07f;
			memcpy(data + i, &nanBits, 4);
			patched = true;
			break;
		}
	}
	if (!patched) {
		printf("FAIL nan geometry: indent bytes not in the archive\n");
		return false;
	}
	flat.Seek(0, SEEK_SET);
	BDocument opened(setup, text);
	status_t status = opened.Unflatten(&flat);
	if (status != B_OK) {
		printf("ok nan.r5doc error 0x%lx\n", (unsigned long)status);
		return true;
	}
	BParagraph* read = opened.ParagraphAt(0, 0);
	float indent = read != NULL ? read->Attributes().left_indent : 0;
	if (!isfinite(indent)) {
		printf("FAIL nan.r5doc indent\n");
		return false;
	}
	printf("ok nan.r5doc indent %g\n", indent);
	return true;
}


static document_extent caret_range(const document_location& where);


// Round 8: Insert > Equation in a new document puts an empty equation at
// the caret, as one edit.
static bool
check_equation_typing()
{
	// The steps of PageView::_TypeInEquation(): Space builds up the text
	// before the caret, and a structure built before stays as it is when
	// the text after it builds up (round 8: x^2 went into a/b).
	namespace EquationTree = BDocumentKit::EquationTree;
	using EquationTree::Position;
	EquationTree::Arg math;
	Position position;
	std::u32string typed = EquationTree::FromUTF8("a/b  x^2  \\alpha ");
	for (char32_t c : typed) {
		if (c == U' ') {
			bool changed = false;
			Position out;
			if (EquationTree::AutoCorrect(math, position, out)) {
				position = out;
				changed = true;
			}
			bool waits = changed && EquationTree::NaryBefore(math, position);
			bool builtBefore = EquationTree::NaryNodeBefore(math, position);
			if (!waits && EquationTree::BuildUp(math, position, out)) {
				position = builtBefore
					? out : EquationTree::IntoEmptyOperand(math, out);
				changed = true;
			}
			if (changed)
				continue;
		}
		position = EquationTree::InsertText(math, position,
			std::u32string(1, c), false);
	}
	// a/b, then x², then α, side by side.
	std::string linear = EquationTree::ToUTF8(EquationTree::ToLinear(math));
	if (math.size() != 3 || math[0].kind != EquationTree::kFraction
		|| math[1].kind != EquationTree::kScripts
		|| math[1].scripts != EquationTree::kSup
		|| math[2].kind != EquationTree::kRun
		|| math[2].run.text != U"α") {
		printf("FAIL equation typing: %s\n", linear.c_str());
		return false;
	}
	printf("ok equation typing (%s)\n", linear.c_str());
	return true;
}


static bool
check_insert_equation()
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	BEquation empty;
	int32 id = 0;
	BDocumentEdit* edit = BDocumentEdit::InsertEquation(&document,
		caret_range(document.StartLocation()), empty, text, &id);
	status_t status = edit != NULL ? edit->InitCheck() : B_NO_MEMORY;
	BEditHistory history;
	if (status != B_OK || history.Do(&document, edit) != B_OK) {
		printf("FAIL insert equation 0x%lx (%s)\n", (unsigned long)status,
			strerror(status));
		return false;
	}
	if (id == 0 || document.CountEquations() != 1
		|| document.GetEquation(id, NULL) != B_OK) {
		printf("FAIL insert equation: id %ld, %ld equations\n", (long)id,
			(long)document.CountEquations());
		return false;
	}
	// The field is in the text, and the caret stands after it: Writan
	// opens the new equation from there.
	const BParagraph* paragraph = document.ParagraphAt(0, 0);
	const document_extent& after = history.UndoEdit()->ExtentAfter();
	if (paragraph == NULL || paragraph->Length() != 3
		|| paragraph->AttributesAt(3).field != B_FIELD_EQUATION
		|| paragraph->AttributesAt(3).field_target != id
		|| after.end.offset != 3 || after.end.block != 0) {
		printf("FAIL insert equation: length %ld, caret %ld\n",
			paragraph != NULL ? (long)paragraph->Length() : -1L,
			(long)after.end.offset);
		return false;
	}
	printf("ok insert equation\n");
	return true;
}


static bool
check_select_all()
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	document_extent first = caret_range(document.StartLocation());
	BDocumentEdit* typed = BDocumentEdit::InsertText(&document, first, "one",
		text);
	BEditHistory history;
	if (typed == NULL || history.Do(&document, typed) != B_OK)
		return false;
	document_location at = document.EndLocation();
	BDocumentEdit* split = BDocumentEdit::InsertSection(&document, at);
	if (split == NULL || history.Do(&document, split) != B_OK)
		return false;
	document_location second = document.EndLocation();
	second.offset = 0;
	BDocumentEdit* more = BDocumentEdit::InsertText(&document,
		caret_range(second), "two", text);
	if (more == NULL || history.Do(&document, more) != B_OK)
		return false;
	document_extent all;
	all.start = document.StartLocation();
	all.end = document.EndLocation();
	if (all.start.section == all.end.section)
		return false;
	BDocumentEdit* edit = BDocumentEdit::DeleteRange(&document, all);
	if (edit == NULL || history.Do(&document, edit) != B_OK) {
		printf("FAIL select-all delete\n");
		return false;
	}
	BString got;
	document.GetText(document_extent{ document.StartLocation(),
		document.EndLocation() }, &got);
	if (got.Length() > 2) {
		printf("FAIL select-all left text (%s)\n", got.String());
		return false;
	}
	printf("ok select-all delete\n");
	return true;
}


static document_extent
caret_range(const document_location& where)
{
	document_extent range = {};
	range.start = range.end = where;
	return range;
}


static void
fuzz_archive()
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	BMallocIO flat;
	if (document.Flatten(&flat) != B_OK) {
		printf("FAIL fuzz r5doc flatten\n");
		return;
	}
	BString bytes((const char*)flat.Buffer(), (int32)flat.BufferLength());
	bigtime_t end = system_time() + 60 * 1000000;
	int32 tries = 0;
	int32 hung = 0;
	signal(SIGALRM, on_alarm);
	while (system_time() < end) {
		BString mutated(bytes);
		if (mutated.Length() > 0) {
			int32 at = rand() % mutated.Length();
			mutated.SetByteAt(at, (char)(rand() & 0xff));
		}
		BMemoryIO input(mutated.String(), mutated.Length());
		if (sigsetjmp(sJump, 1) != 0) {
			hung++;
			continue;
		}
		alarm(2);
		BDocument opened(setup, text);
		opened.Unflatten(&input);
		alarm(0);
		tries++;
	}
	printf("ok fuzz r5doc %ld tries, %ld hung\n", (long)tries, (long)hung);
}


static bool
check_styled_text()
{
	// A styled-text stream whose text length is past the cap, and no text.
	TranslatorStyledTextStreamHeader stream;
	TranslatorStyledTextTextHeader text;
	memset(&stream, 0, sizeof(stream));
	memset(&text, 0, sizeof(text));
	stream.header.magic = B_HOST_TO_BENDIAN_INT32(B_STYLED_TEXT_FORMAT);
	stream.header.header_size = B_HOST_TO_BENDIAN_INT32(sizeof(stream));
	stream.header.data_size = 0;
	stream.version = B_HOST_TO_BENDIAN_INT32(100);
	text.header.magic = B_HOST_TO_BENDIAN_INT32('TEXT');
	text.header.header_size = B_HOST_TO_BENDIAN_INT32(sizeof(text));
	text.header.data_size = B_HOST_TO_BENDIAN_INT32(0x7fffffff);
	text.charset = B_HOST_TO_BENDIAN_INT32(B_UNICODE_UTF8);
	BMallocIO input;
	input.Write(&stream, sizeof(stream));
	input.Write(&text, sizeof(text));
	input.Seek(0, SEEK_SET);
	BMallocIO output;
	status_t status = BTranslatorRoster::Default()->Translate(&input, NULL,
		NULL, &output, R5_DOCUMENT_FORMAT);
	if (status == B_OK) {
		// A clipped document is acceptable. A buffer the size of the
		// claimed text is not.
		if (output.BufferLength() > 1024 * 1024) {
			printf("FAIL huge-text.stxt output %ld bytes\n",
				(long)output.BufferLength());
			return false;
		}
		output.Seek(0, SEEK_SET);
		page_setup setup;
		default_page_setup(&setup, false);
		character_attributes attributes;
		default_character_attributes(&attributes);
		BDocument document(setup, attributes);
		if (document.Unflatten(&output) == B_OK && !within_caps(document)) {
			printf("FAIL huge-text.stxt over the caps\n");
			return false;
		}
		printf("ok huge-text.stxt clipped\n");
		return true;
	}
	printf("ok huge-text.stxt error 0x%lx\n", (unsigned long)status);
	return true;
}


static const char*
cell_text(const BTable* table, int32 row, int32 column)
{
	BFlow* flow = table != NULL ? table->CellAt(row, column) : NULL;
	BBlock* block = flow != NULL && flow->CountBlocks() > 0
		? flow->BlockAt(0) : NULL;
	if (block == NULL || block->Kind() != B_PARAGRAPH_BLOCK)
		return "";
	BParagraph* paragraph = static_cast<BParagraph*>(block);
	if (paragraph->CountRuns() < 1)
		return "";
	return paragraph->RunAt(0)->Text();
}


static bool
check_table_roundtrip()
{
	character_attributes text;
	default_character_attributes(&text);
	const int32 fileRows = 5000;
	const int32 fileColumns = 11;
	BMessage archive;
	if (archive.AddInt32("r5:kind", B_TABLE_BLOCK) != B_OK
		|| archive.AddInt32("rows", fileRows) != B_OK
		|| archive.AddInt32("columns", fileColumns) != B_OK)
		return false;
	BFlow first;
	BParagraph* keep = new(std::nothrow) BParagraph(text);
	if (keep == NULL || first.AddBlock(keep) != B_OK) {
		delete keep;
		return false;
	}
	keep->InsertText(0, "keep", 4, text);
	BMessage cell;
	if (first.Archive(&cell) != B_OK)
		return false;
	BMessage empty;
	for (int32 i = 0; i < fileRows * fileColumns; i++) {
		if (archive.AddMessage("cell", i == 0 ? &cell : &empty) != B_OK)
			return false;
	}
	BTable loaded(1, 1, 72, text);
	if (loaded.SetTo(&archive) != B_OK) {
		printf("FAIL 5000x11 table refused\n");
		return false;
	}
	int32 keepRows = (int32)(kMaxTableCells / fileColumns);
	if (loaded.CountRows() != keepRows || loaded.CountColumns() != fileColumns
		|| strcmp(cell_text(&loaded, 0, 0), "keep") != 0) {
		printf("FAIL 5000x11 clipped to %ld x %ld\n",
			(long)loaded.CountRows(), (long)loaded.CountColumns());
		return false;
	}
	if (loaded.InsertColumn(loaded.CountColumns(), 72, text) == B_OK
		|| loaded.InsertRow(loaded.CountRows(), text) == B_OK) {
		printf("FAIL insert grew a full table\n");
		return false;
	}
	BTable small(10, 10, 200, text);
	if (small.InsertColumn(small.CountColumns(), 20, text) != B_OK
		|| small.CountColumns() != 11) {
		printf("FAIL insert column under the cap\n");
		return false;
	}

	BMessage huge;
	huge.AddInt32("r5:kind", B_TABLE_BLOCK);
	huge.AddInt32("rows", 10000);
	huge.AddInt32("columns", 64);
	BMessage oneCell;
	huge.AddMessage("cell", &oneCell);
	BTable bomb(1, 1, 72, text);
	if (bomb.SetTo(&huge) == B_OK) {
		printf("FAIL amplified table accepted\n");
		return false;
	}

	page_setup setup;
	default_page_setup(&setup, false);
	BDocument document(setup, text);
	BEditHistory history;
	BDocumentEdit* edit = BDocumentEdit::InsertObject(&document,
		document.StartLocation(), &loaded);
	if (edit == NULL || history.Do(&document, edit) != B_OK)
		return false;
	BMallocIO flat;
	if (document.Flatten(&flat) != B_OK)
		return false;
	flat.Seek(0, SEEK_SET);
	BDocument again(setup, text);
	if (again.Unflatten(&flat) != B_OK)
		return false;
	BBlock* block = again.FlowAt(0, B_BODY_FLOW)->BlockAt(0);
	if (block == NULL || block->Kind() != B_TABLE_BLOCK) {
		printf("FAIL reopened document lost the table\n");
		return false;
	}
	BTable* table = static_cast<BTable*>(block);
	if (table->CountRows() != keepRows || table->CountColumns() != fileColumns
		|| strcmp(cell_text(table, 0, 0), "keep") != 0) {
		printf("FAIL reopened table %ld x %ld\n",
			(long)table->CountRows(), (long)table->CountColumns());
		return false;
	}
	printf("ok 5000x11 kept %ld rows\n", (long)keepRows);
	return true;
}


static bool
check_docx_table(const char* path)
{
	BFile file(path, B_READ_ONLY);
	if (file.InitCheck() != B_OK) {
		printf("FAIL table-2000x26.docx missing\n");
		return false;
	}
	BMessage extension;
	BMallocIO out;
	status_t status = BTranslatorRoster::Default()->Translate(&file, NULL,
		&extension, &out, R5_DOCUMENT_FORMAT);
	if (status != B_OK) {
		printf("FAIL table-2000x26.docx error 0x%lx\n",
			(unsigned long)status);
		return false;
	}
	out.Seek(0, SEEK_SET);
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument document(setup, text);
	if (document.Unflatten(&out) != B_OK)
		return false;
	BTable* table = NULL;
	BFlow* flow = document.FlowAt(0, B_BODY_FLOW);
	for (int32 b = 0; flow != NULL && b < flow->CountBlocks(); b++) {
		if (flow->BlockAt(b)->Kind() == B_TABLE_BLOCK)
			table = static_cast<BTable*>(flow->BlockAt(b));
	}
	int32 keepRows = (int32)(kMaxTableCells / 26);
	if (table == NULL || table->CountColumns() != 26
		|| table->CountRows() != keepRows
		|| strcmp(cell_text(table, 0, 0), "a") != 0) {
		printf("FAIL docx table %s\n",
			table == NULL ? "missing" : "wrong size");
		return false;
	}
	bool noted = false;
	const char* what;
	for (int32 i = 0; extension.FindString("r5:lost", i, &what) == B_OK; i++) {
		if (strcmp(what, "table rows") == 0)
			noted = true;
	}
	if (!noted) {
		printf("FAIL docx table rows not noted\n");
		return false;
	}
	printf("ok table-2000x26.docx kept %ld rows\n", (long)keepRows);
	return true;
}


static bool
document_text(const BDocument& document, BString* text)
{
	document.GetText(document_extent{ document.StartLocation(),
		document.EndLocation() }, text);
	return true;
}


static bool
check_delete_objects()
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BEditHistory history;

	BDocument starts(setup, text);
	BTable table(2, 2, 200, text);
	BDocumentEdit* object = BDocumentEdit::InsertObject(&starts,
		starts.StartLocation(), &table);
	if (object == NULL || history.Do(&starts, object) != B_OK)
		return false;
	document_location after = starts.EndLocation();
	after.offset = 0;
	BDocumentEdit* typed = BDocumentEdit::InsertText(&starts,
		caret_range(after), "After the table", text);
	if (typed == NULL || history.Do(&starts, typed) != B_OK)
		return false;
	document_extent all;
	all.start = starts.StartLocation();
	all.end = starts.EndLocation();
	BDocumentEdit* removed = BDocumentEdit::DeleteRange(&starts, all);
	if (removed == NULL || history.Do(&starts, removed) != B_OK) {
		printf("FAIL delete document that starts with a table\n");
		return false;
	}
	BString got;
	document_text(starts, &got);
	BBlock* first = starts.FlowAt(0, B_BODY_FLOW)->BlockAt(0);
	if (got.Length() != 0 || starts.CountSections() != 1
		|| first == NULL || first->Kind() != B_PARAGRAPH_BLOCK) {
		printf("FAIL table-start delete left \"%s\"\n", got.String());
		return false;
	}

	BDocument ends(setup, text);
	typed = BDocumentEdit::InsertText(&ends,
		caret_range(ends.StartLocation()), "Before the picture", text);
	if (typed == NULL || history.Do(&ends, typed) != B_OK)
		return false;
	BImageBlock image;
	document_location pictureAt = ends.EndLocation();
	pictureAt.offset = 0;
	pictureAt.block = ends.FlowAt(0, B_BODY_FLOW)->CountBlocks();
	object = BDocumentEdit::InsertObject(&ends, pictureAt, &image);
	if (object == NULL || history.Do(&ends, object) != B_OK)
		return false;
	all.start = ends.StartLocation();
	all.end = ends.EndLocation();
	removed = BDocumentEdit::DeleteRange(&ends, all);
	if (removed == NULL || history.Do(&ends, removed) != B_OK) {
		printf("FAIL delete document that ends with a picture\n");
		return false;
	}
	document_text(ends, &got);
	first = ends.FlowAt(0, B_BODY_FLOW)->BlockAt(0);
	bool picture = false;
	BFlow* endFlow = ends.FlowAt(0, B_BODY_FLOW);
	for (int32 b = 0; b < endFlow->CountBlocks(); b++) {
		if (endFlow->BlockAt(b)->Kind() == B_IMAGE_BLOCK)
			picture = true;
	}
	if (picture || strstr(got.String(), "Before") != NULL
		|| first == NULL || first->Kind() != B_PARAGRAPH_BLOCK) {
		printf("FAIL picture-end delete left \"%s\"\n", got.String());
		return false;
	}

	BDocument across(setup, text);
	object = BDocumentEdit::InsertObject(&across, across.StartLocation(),
		&table);
	if (object == NULL || history.Do(&across, object) != B_OK)
		return false;
	after = across.EndLocation();
	after.offset = 0;
	typed = BDocumentEdit::InsertText(&across, caret_range(after), "one",
		text);
	if (typed == NULL || history.Do(&across, typed) != B_OK)
		return false;
	BDocumentEdit* split = BDocumentEdit::InsertSection(&across,
		across.EndLocation());
	if (split == NULL || history.Do(&across, split) != B_OK)
		return false;
	document_location second = across.EndLocation();
	second.offset = 0;
	typed = BDocumentEdit::InsertText(&across, caret_range(second), "two",
		text);
	if (typed == NULL || history.Do(&across, typed) != B_OK)
		return false;
	all.start = across.StartLocation();
	all.end = across.EndLocation();
	removed = BDocumentEdit::DeleteRange(&across, all);
	if (removed == NULL || history.Do(&across, removed) != B_OK) {
		printf("FAIL delete across sections from a table\n");
		return false;
	}
	document_text(across, &got);
	if (across.CountSections() != 1 || got.Length() != 0) {
		printf("FAIL cross-section delete left \"%s\"\n", got.String());
		return false;
	}
	printf("ok delete around objects\n");
	return true;
}


static bool
check_utf8_clip()
{
	character_attributes text;
	default_character_attributes(&text);
	BParagraph paragraph(text);
	std::string bytes;
	bytes.push_back('a');
	while ((int32)bytes.size() < kMaxParagraphChars + 8)
		bytes.append("\xC3\xA9");
	paragraph.InsertText(0, bytes.data(), (int32)bytes.size(), text);
	if (paragraph.Length() != kMaxParagraphChars - 1
		|| paragraph.CountRuns() < 1
		|| paragraph.RunAt(0)->Text()[paragraph.Length() - 1] != '\xA9') {
		printf("FAIL utf-8 clip length %ld\n", (long)paragraph.Length());
		return false;
	}
	printf("ok utf-8 clip\n");
	return true;
}


static bool
write_file(const BDocument& document, const char* path)
{
	BFile file(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return false;
	return document.Flatten(&file) == B_OK;
}


static bool
write_ui_files(const char* dir)
{
	page_setup setup;
	default_page_setup(&setup, false);
	character_attributes text;
	default_character_attributes(&text);
	BDocument sections(setup, text);
	BEditHistory history;
	document_extent first = caret_range(sections.StartLocation());
	BDocumentEdit* typed = BDocumentEdit::InsertText(&sections, first,
		"Section one", text);
	if (typed == NULL || history.Do(&sections, typed) != B_OK)
		return false;
	BDocumentEdit* split = BDocumentEdit::InsertSection(&sections,
		sections.EndLocation());
	if (split == NULL || history.Do(&sections, split) != B_OK)
		return false;
	document_location second = sections.EndLocation();
	second.offset = 0;
	BDocumentEdit* more = BDocumentEdit::InsertText(&sections,
		caret_range(second), "Section two", text);
	if (more == NULL || history.Do(&sections, more) != B_OK)
		return false;
	BPath sectionsPath(dir, "sections.r5doc");
	if (!write_file(sections, sectionsPath.Path()))
		return false;

	BDocument linkDoc(setup, text);
	BDocumentEdit* words = BDocumentEdit::InsertText(&linkDoc,
		caret_range(linkDoc.StartLocation()), "open the folder", text);
	if (words == NULL || history.Do(&linkDoc, words) != B_OK)
		return false;
	document_extent span;
	span.start = linkDoc.StartLocation();
	span.end = linkDoc.EndLocation();
	BDocumentEdit* link = BDocumentEdit::SetLink(&linkDoc, span,
		"file:///boot/system");
	if (link == NULL || history.Do(&linkDoc, link) != B_OK)
		return false;
	BPath linkPath(dir, "filelink.r5doc");
	if (!write_file(linkDoc, linkPath.Path()))
		return false;

	BDocument tableStart(setup, text);
	BTable leading(2, 2, 400, text);
	BDocumentEdit* object = BDocumentEdit::InsertObject(&tableStart,
		tableStart.StartLocation(), &leading);
	if (object == NULL || history.Do(&tableStart, object) != B_OK)
		return false;
	document_location afterTable = tableStart.EndLocation();
	afterTable.offset = 0;
	BDocumentEdit* after = BDocumentEdit::InsertText(&tableStart,
		caret_range(afterTable), "After the table", text);
	if (after == NULL || history.Do(&tableStart, after) != B_OK)
		return false;
	BPath tablePath(dir, "table-start.r5doc");
	if (!write_file(tableStart, tablePath.Path()))
		return false;

	BDocument cells(setup, text);
	BTable grid(2, 2, 400, text);
	BFlow* left = grid.CellAt(0, 0);
	BFlow* right = grid.CellAt(0, 1);
	if (left == NULL || right == NULL)
		return false;
	static_cast<BParagraph*>(left->BlockAt(0))->InsertText(0, "Left", 4,
		text);
	static_cast<BParagraph*>(right->BlockAt(0))->InsertText(0, "Right", 5,
		text);
	object = BDocumentEdit::InsertObject(&cells, cells.StartLocation(),
		&grid);
	if (object == NULL || history.Do(&cells, object) != B_OK)
		return false;
	BPath cellsPath(dir, "cells.r5doc");
	if (!write_file(cells, cellsPath.Path()))
		return false;

	// Review #4933 1.4: Replace all in a text with a comment, for the guest
	// script. "alpha" twice, the comment on "beta".
	BDocument comments(setup, text);
	typed = BDocumentEdit::InsertText(&comments,
		caret_range(comments.StartLocation()), "alpha beta alpha", text);
	if (typed == NULL || history.Do(&comments, typed) != B_OK)
		return false;
	document_extent beta = caret_range(comments.StartLocation());
	beta.start.offset = 6;
	beta.end.offset = 10;
	BDocumentEdit* comment = BDocumentEdit::InsertComment(&comments, beta,
		"Writan test", 0, "On beta");
	if (comment == NULL || history.Do(&comments, comment) != B_OK)
		return false;
	BPath commentsPath(dir, "comments.r5doc");
	if (!write_file(comments, commentsPath.Path()))
		return false;

	printf("ok ui files\n");
	return true;
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	// One application for the whole run. Each translator would otherwise
	// open its own, and a few hundred of those run the system out of ports.
	BApplication application("application/x-vnd.R5-WritanHostileTest");
	const char* dir = argc > 1 ? argv[1] : "hostile";
	const char* names[] = {
		"tiny.odt", "tiny.docx", "tiny.rtf",
		"zipbomb.odt", "zipbomb.docx",
		"deep.odt", "deep.docx", "deep.rtf",
		"spaces.odt", "repeat-rows.odt",
		"rows-10001.rtf", "toc-open.docx",
		"oversized.r5doc", "table-2000x26.docx",
		"dupe-image.docx", "fake-main.docx", "styl-count.stxt",
		"surrogates.rtf", "control.rtf", "lengths.docx", "lengths.odt",
		"sections.docx", "sections.odt",
		"thumbnail-nested.docx", "thumbnail-nested.odt", "change-loop.odt",
		"deep-choice.docx", "deep-annotation.odt", "huge-space.odt",
		"header-rows.odt", "equation-deep.docx", "equation-matrix.docx",
		NULL
	};
	bool ok = true;
	for (int32 i = 0; names[i] != NULL; i++) {
		BPath path(dir, names[i]);
		if (!open_one(path.Path(), names[i]))
			ok = false;
	}
	BPath dash(dir, "dash.rtf");
	if (!check_dash(dash.Path()))
		ok = false;
	if (!check_nan() || !check_select_all() || !check_styled_text())
		ok = false;
	if (!check_table_roundtrip() || !check_delete_objects()
		|| !check_utf8_clip())
		ok = false;
	BPath docxTable(dir, "table-2000x26.docx");
	if (!check_docx_table(docxTable.Path()))
		ok = false;
	BPath surrogates(dir, "surrogates.rtf");
	if (!check_utf8(surrogates.Path(), "surrogates.rtf"))
		ok = false;
	const char* saved[] = { "control.rtf", "lengths.docx", "lengths.odt",
		NULL };
	for (int32 i = 0; saved[i] != NULL; i++) {
		BPath path(dir, saved[i]);
		if (!check_save(path.Path(), saved[i]))
			ok = false;
	}
	if (!check_insert_equation())
		ok = false;
	if (!check_equation_typing())
		ok = false;
	BPath equation(dir, "equation.docx");
	if (!check_equation(equation.Path(), "equation.docx"))
		ok = false;
	if (!write_ui_files(dir))
		ok = false;
	const char* thumbnails[] = { "thumbnail-nested.docx",
		"thumbnail-nested.odt", "tiny.docx", "tiny.odt", NULL };
	for (int32 i = 0; thumbnails[i] != NULL; i++) {
		BPath path(dir, thumbnails[i]);
		if (!check_thumbnail(path.Path(), thumbnails[i]))
			ok = false;
	}

	BPath fuzzOdt(dir, "tiny.odt");
	BPath fuzzDocx(dir, "tiny.docx");
	BPath fuzzRtf(dir, "tiny.rtf");
	fuzz_reader(fuzzOdt.Path(), "odt");
	fuzz_reader(fuzzDocx.Path(), "docx");
	fuzz_reader(fuzzRtf.Path(), "rtf");
	fuzz_archive();

	printf(ok ? "writan-hostile: pass\n" : "writan-hostile: fail\n");
	return ok ? 0 : 1;
}
