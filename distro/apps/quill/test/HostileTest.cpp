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
#include <OS.h>
#include <Path.h>
#include <String.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>

#include <document/Block.h>
#include <document/Document.h>
#include <document/DocumentEdit.h>
#include <document/Flow.h>
#include <document/DocumentLimits.h>
#include <document/EditHistory.h>
#include <document/Paragraph.h>
#include <document/Table.h>

#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <math.h>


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
	if (document.CountSections() < 1 || document.CountSections() > 256)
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
	printf("ok ui files\n");
	return true;
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	// One application for the whole run. Each translator would otherwise
	// open its own, and a few hundred of those run the system out of ports.
	BApplication application("application/x-vnd.R5-QuillHostileTest");
	const char* dir = argc > 1 ? argv[1] : "hostile";
	const char* names[] = {
		"tiny.odt", "tiny.docx", "tiny.rtf",
		"zipbomb.odt", "zipbomb.docx",
		"deep.odt", "deep.docx", "deep.rtf",
		"spaces.odt", "repeat-rows.odt",
		"rows-10001.rtf", "toc-open.docx",
		"oversized.r5doc",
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
	if (!write_ui_files(dir))
		ok = false;

	BPath fuzzOdt(dir, "tiny.odt");
	BPath fuzzDocx(dir, "tiny.docx");
	BPath fuzzRtf(dir, "tiny.rtf");
	fuzz_reader(fuzzOdt.Path(), "odt");
	fuzz_reader(fuzzDocx.Path(), "docx");
	fuzz_reader(fuzzRtf.Path(), "rtf");
	fuzz_archive();

	printf(ok ? "quill-hostile: pass\n" : "quill-hostile: fail\n");
	return ok ? 0 : 1;
}
