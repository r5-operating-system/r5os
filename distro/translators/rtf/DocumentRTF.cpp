/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Written from the RTF 1.9.1 specification for R5 (Writan round 1). No code
 * from another RTF reader or writer.
 */


#include "DocumentRTF.h"
#include "Measure.h"

#include <ByteOrder.h>
#include <DataIO.h>
#include <String.h>
#include <TextEncoding.h>

#include <document/ContentsBlock.h>
#include <document/DocumentLimits.h>
#include <document/Document.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <algorithm>
#include <ctype.h>
#include <map>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <vector>


using namespace BDocumentKit;


static const float kTwipsPerPoint = 20.0f;


// Windows code page 1252 from 0x80 to 0x9f; the rest is Latin-1.
static const uint16 kCodePage1252[32] = {
	0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
	0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
	0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
	0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178
};


static void
append_code_point(BString& string, uint32 c)
{
	char bytes[4];
	int32 length = 1;
	// A surrogate on its own is not a character: UTF-8 has no form of it.
	if (c >= 0xd800 && c <= 0xdfff)
		return;
	if (c < 0x80)
		bytes[0] = c;
	else if (c < 0x800) {
		bytes[0] = 0xc0 | (c >> 6);
		bytes[1] = 0x80 | (c & 0x3f);
		length = 2;
	} else if (c < 0x10000) {
		bytes[0] = 0xe0 | (c >> 12);
		bytes[1] = 0x80 | ((c >> 6) & 0x3f);
		bytes[2] = 0x80 | (c & 0x3f);
		length = 3;
	} else if (c <= 0x10ffff) {
		bytes[0] = 0xf0 | (c >> 18);
		bytes[1] = 0x80 | ((c >> 12) & 0x3f);
		bytes[2] = 0x80 | ((c >> 6) & 0x3f);
		bytes[3] = 0x80 | (c & 0x3f);
		length = 4;
	} else
		return;
	string.Append(bytes, length);
}


/*!	One \u value (a signed 16-bit UTF-16 unit) into a code point: a pair
	of surrogates becomes one character (every emoji), a lone surrogate is
	dropped. True when `_c` is a character to add.
*/
static bool
join_utf16(uint32* pendingHigh, int32 option, uint32* _c)
{
	uint32 c = static_cast<uint32>(option < 0 ? option + 65536 : option)
		& 0xffff;
	if (c >= 0xd800 && c <= 0xdbff) {
		*pendingHigh = c;
		return false;
	}
	if (c >= 0xdc00 && c <= 0xdfff) {
		uint32 high = *pendingHigh;
		*pendingHigh = 0;
		if (high == 0)
			return false;
		*_c = 0x10000 + ((high - 0xd800) << 10) + (c - 0xdc00);
		return true;
	}
	*pendingHigh = 0;
	*_c = c;
	return true;
}


static uint32
code_page_1252(uint8 byte)
{
	if (byte >= 0x80 && byte < 0xa0)
		return kCodePage1252[byte - 0x80];
	return byte;
}


static bool
is_utf8(const char* text, int32 length)
{
	const uint8* bytes = (const uint8*)text;
	for (int32 i = 0; i < length;) {
		uint8 c = bytes[i];
		int32 more = 0;
		if (c < 0x80)
			more = 0;
		else if ((c & 0xe0) == 0xc0)
			more = 1;
		else if ((c & 0xf0) == 0xe0)
			more = 2;
		else if ((c & 0xf8) == 0xf0)
			more = 3;
		else
			return false;
		if (more > 0 && i + more >= length)
			return false;
		for (int32 k = 1; k <= more; k++) {
			if ((bytes[i + k] & 0xc0) != 0x80)
				return false;
		}
		i += more + 1;
	}
	return true;
}


/*!	Decodes the next code point of UTF-8 text; returns its byte length.
	Review 4.21: a byte that does not start a complete, shortest sequence
	is U+FFFD on its own, so the ASCII after it is not eaten.
*/
static int32
next_code_point(const char* text, int32 length, uint32* _c)
{
	const uint8* b = (const uint8*)text;
	if (b[0] < 0x80) {
		*_c = b[0];
		return 1;
	}
	int32 size;
	uint32 c;
	uint32 minimum;
	if ((b[0] & 0xe0) == 0xc0) {
		size = 2;
		c = b[0] & 0x1f;
		minimum = 0x80;
	} else if ((b[0] & 0xf0) == 0xe0) {
		size = 3;
		c = b[0] & 0x0f;
		minimum = 0x800;
	} else if ((b[0] & 0xf8) == 0xf0) {
		size = 4;
		c = b[0] & 0x07;
		minimum = 0x10000;
	} else {
		*_c = 0xfffd;
		return 1;
	}
	if (size > length) {
		*_c = 0xfffd;
		return 1;
	}
	for (int32 k = 1; k < size; k++) {
		if ((b[k] & 0xc0) != 0x80) {
			*_c = 0xfffd;
			return 1;
		}
		c = (c << 6) | (b[k] & 0x3f);
	}
	if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
		c = 0xfffd;
	*_c = c;
	return size;
}


static bool
is_ascii(const char* text, int32 length)
{
	for (int32 i = 0; i < length; i++) {
		if ((uint8)text[i] >= 0x80)
			return false;
	}
	return true;
}


/*!	Review 4.21: the code page of a font's \fcharsetN. ANSI and the
	default take the code page of the document (\ansicpgN).
*/
static int32
charset_code_page(int32 charset, int32 documentCodePage)
{
	switch (charset) {
		case 77:
			return 10000;
		case 128:
			return 932;
		case 129:
			return 949;
		case 130:
			return 1361;
		case 134:
			return 936;
		case 136:
			return 950;
		case 161:
			return 1253;
		case 162:
			return 1254;
		case 163:
			return 1258;
		case 177:
			return 1255;
		case 178:
			return 1256;
		case 186:
			return 1257;
		case 204:
			return 1251;
		case 222:
			return 874;
		case 238:
			return 1250;
		case 254:
			return 437;
		case 255:
			return 850;
		default:
			return documentCodePage;
	}
}


/*!	Review 4.21: bytes in a Windows or Mac code page (\ansicpgN,
	\fcharsetN, \cpgN) to UTF-8, through the converters of the Locale
	Kit. Code page 1252, and one the system does not know, use the table
	above; 65001 is UTF-8.
*/
static void
decode_code_page(int32 codePage, const char* bytes, int32 length,
	BString& out)
{
	if (length <= 0)
		return;
	if (codePage == 65001) {
		for (int32 i = 0; i < length;) {
			uint32 c;
			i += next_code_point(bytes + i, length - i, &c);
			append_code_point(out, c);
		}
		return;
	}
	if (codePage != 1252 && codePage > 0) {
		static const struct { int32 codePage; const char* name; } kMac[] = {
			{ 10000, "macintosh" }, { 10006, "x-mac-greek" },
			{ 10007, "x-mac-cyrillic" }, { 10029, "x-mac-centraleurroman" },
			{ 10081, "x-mac-turkish" }
		};
		BString names[3];
		for (size_t i = 0; i < sizeof(kMac) / sizeof(kMac[0]); i++) {
			if (kMac[i].codePage == codePage)
				names[0] = kMac[i].name;
		}
		if (names[0].IsEmpty()) {
			names[0].SetToFormat("windows-%" B_PRId32, codePage);
			names[1].SetToFormat("cp%" B_PRId32, codePage);
			names[2].SetToFormat("ibm-%" B_PRId32, codePage);
		}
		// At most three bytes of UTF-8 for each byte, U+FFFD included.
		std::vector<char> buffer((size_t)length * 3 + 4);
		for (int32 n = 0; n < 3 && !names[n].IsEmpty(); n++) {
			BPrivate::BTextEncoding encoding(names[n]);
			// Check of round 8, N12: on until every byte is read. Decode()
			// flushes, so a first byte of two at the end is an error, but
			// what came before it is still given back; a converter the
			// system does not have gives back nothing.
			size_t done = 0;
			bool known = false;
			bool cut = false;
			while (done < (size_t)length) {
				size_t inputLength = length - done;
				size_t outputLength = buffer.size();
				status_t status = encoding.Decode(bytes + done, inputLength,
					&buffer[0], outputLength);
				if (inputLength == 0 && outputLength == 0) {
					cut = known;
					break;
				}
				known = true;
				out.Append(&buffer[0], outputLength);
				done += inputLength;
				if (status != B_OK) {
					cut = true;
					break;
				}
			}
			if (!known)
				continue;
			// A first byte of two at the end has no character.
			if (cut || done < (size_t)length)
				append_code_point(out, 0xfffd);
			return;
		}
	}
	for (int32 i = 0; i < length; i++)
		append_code_point(out, code_page_1252((uint8)bytes[i]));
}


// #pragma mark - reading


namespace {


struct ReadState {
	character_attributes	text;
	paragraph_attributes	paragraph;
	int32					unicodeSkip;
	bool					skipResult;
		// in a field whose result is made again: its {\fldrslt}
	int32					codePage;
		// of the font: \fcharsetN, or the document's \ansicpgN
};


static void
rtf_paragraph_defaults(paragraph_attributes* attributes)
{
	*attributes = paragraph_attributes();
	attributes->alignment = B_PARAGRAPH_ALIGN_LEFT;
	attributes->line_spacing = 1.0f;
}


class DocumentReader : public RTF::Worker {
public:
								DocumentReader(RTF::Header& header,
									BDocument& document);

			status_t			Read();

protected:
	virtual	void				Group(RTF::Group* group);
	virtual	void				GroupEnd(RTF::Group* group);
	virtual	void				Command(RTF::Command* command);
	virtual	void				Text(RTF::Text* text);

private:
			void				_ReadFonts(RTF::Group* group);
			void				_ReadInfo();
			void				_Append(const BString& text);
			void				_AppendCodePoint(uint32 c);
			void				_FlushBytes();
			int32				_FontCodePage(int32 font);
			void				_ReadColors();
			rgb_color			_Color(int32 index) const;
			void				_EndParagraph();
			bool				_Skipping();
			BFlow*				_ParagraphFlow();
			void				_StartCell();
			void				_EndCell();
			void				_EndRow();
			void				_FlushTable();
			void				_Picture(RTF::Group* group);
			void				_AppendField(int32 field, int32 target,
									int32 form = 0);
			void				_Field(RTF::Group* group);
			void				_StartNote(RTF::Group* group);
			void				_EndNote();
			void				_NewSection();
			void				_Break(uint32 flag);
			paragraph_attributes _ParagraphAttributes();

			BDocument&			fDocument;
			BSection*			fSection;
			BParagraph*			fParagraph;
			ReadState			fState;
			std::vector<ReadState> fStack;
			std::map<int32, BString> fFonts;
			int32				fDefaultFont;
			int32				fSkip;
			uint32				fPendingHigh;	// of a \u pair
			// Review 4.21: the code pages, and the \' bytes and text not
			// decoded yet: a character may have two bytes.
			int32				fAnsiCodePage;
			// Check of round 8, N35: no \ansicpg, \mac, \pc or \pca.
			bool				fRawUtf8;
			std::map<int32, int32> fFontCodePages;
			BString				fBytes;
			int32				fBytesCodePage;
			// Review 5.12: the colour table, read once.
			std::vector<rgb_color> fColors;
			page_setup			fPage;

			// A table being read: the cells of the rows so far, and how
			// the row definition (\trowd ... \cellx) describes them.
			struct CellDefinition {
				float			right;
				bool			shaded;
				rgb_color		shading;
				int32			vertical;
				bool			border;
			};
			CellDefinition		fNextCell;
			std::vector<CellDefinition> fRowDefinition;
			bool				fRowHeader;
			std::vector<std::vector<BFlow*> > fRows;
			std::vector<std::vector<CellDefinition> > fRowDefinitions;
			std::vector<bool>	fRowHeaders;
			std::vector<BFlow*>	fRowCells;
			BFlow*				fCell;
			bool				fInTable;

			// A footnote or endnote being read, and the paragraph of the
			// body it is in.
			BFlow*				fNote;
			size_t				fNoteDepth;
			BParagraph*			fNoteParagraph;
			paragraph_attributes fNoteParagraphState;
			// \page or \column: the break before the next paragraph.
			uint32				fBreakFlags;
			// After a table of contents its empty paragraph is not kept.
			bool				fAfterContents;
};


//! The text of a group and its groups: a field instruction. Its switches
//! are written \\h; a lone \h is taken too.
/*!	The text of a small group (the information, a bookmark, a font name):
	a \u with the fallback that \uc says to skip, \' and the escaped
	\\, \{ and \}.
*/
struct GroupDecoder {
	uint32	pendingHigh;
	int32	unicodeSkip;
	int32	skip;
	// Review 4.21: \' bytes, and raw text, in the code page of the
	// document or the font. The bytes are kept until other text or a
	// command: a character may have two (Japanese, Chinese, Korean).
	int32	codePage;
	BString	bytes;
	// Check of round 8, N35: raw bytes that happen to be valid UTF-8 are
	// taken as UTF-8 only when the file names no code page (older files).
	bool	rawUtf8;

	GroupDecoder(int32 codePage = 1252, bool rawUtf8 = true)
		:
		pendingHigh(0),
		unicodeSkip(1),
		skip(0),
		codePage(codePage),
		rawUtf8(rawUtf8)
	{
	}

	//! Adds the bytes not decoded yet; callers end with it.
	void Flush(BString& text)
	{
		if (bytes.IsEmpty())
			return;
		decode_code_page(codePage, bytes.String(), bytes.Length(), text);
		bytes = "";
	}

	//! Returns false for a command that is not text.
	bool Command(RTF::Command* command, BString& text)
	{
		const char* name = command->Name();
		// Check of round 8, N34: \, \{ and \} after a \' byte may be the
		// second byte of a character (Shift-JIS, GBK, Big5).
		bool escaped = strcmp(name, "\\") == 0 || strcmp(name, "{") == 0
			|| strcmp(name, "}") == 0;
		if (escaped && !bytes.IsEmpty() && skip <= 0) {
			pendingHigh = 0;
			bytes << name[0];
			return true;
		}
		if (strcmp(name, "'") != 0)
			Flush(text);
		if (strcmp(name, "u") == 0 && command->HasOption()) {
			uint32 c;
			if (join_utf16(&pendingHigh, command->Option(), &c))
				append_code_point(text, c);
			skip = unicodeSkip;
			return true;
		}
		if (strcmp(name, "uc") == 0) {
			unicodeSkip = command->HasOption() ? command->Option() : 1;
			return true;
		}
		bool hex = strcmp(name, "'") == 0;
		bool symbol = hex || strcmp(name, "\\") == 0
			|| strcmp(name, "{") == 0 || strcmp(name, "}") == 0;
		if (!symbol)
			return false;
		if (skip > 0) {
			skip--;
			return true;
		}
		pendingHigh = 0;
		if (!hex)
			text << name;
		else if (command->HasOption() && command->Option() > 0
			&& command->Option() < 256)
			bytes << (char)command->Option();
		return true;
	}

	void Text(const char* string, BString& text)
	{
		int32 length = strlen(string);
		bool ascii = is_ascii(string, length);
		// Bytes in the code page; ASCII goes on after a \' byte, which
		// may be the first of two. Valid UTF-8 is taken as UTF-8.
		if (codePage != 65001 && ((ascii && !bytes.IsEmpty())
				|| (!ascii && (!rawUtf8 || !is_utf8(string, length))))) {
			for (int32 i = 0; i < length; i++) {
				if (skip > 0) {
					skip--;
					continue;
				}
				pendingHigh = 0;
				bytes.Append(string + i, 1);
			}
			return;
		}
		Flush(text);
		for (int32 i = 0; i < length;) {
			uint32 c;
			i += next_code_point(string + i, length - i, &c);
			if (skip > 0)
				skip--;
			else {
				pendingHigh = 0;
				append_code_point(text, c);
			}
		}
	}
};


static void
field_instruction(RTF::Group* group, BString* text,
	GroupDecoder& decoder)
{
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Element* element = group->ElementAt(i);
		if (RTF::Text* part = dynamic_cast<RTF::Text*>(element))
			decoder.Text(part->String(), *text);
		else if (RTF::Group* inner = dynamic_cast<RTF::Group*>(element))
			field_instruction(inner, text, decoder);
		else if (RTF::Command* command
				= dynamic_cast<RTF::Command*>(element)) {
			const char* name = command->Name();
			if (decoder.Command(command, *text))
				continue;
			if (strlen(name) == 1 && isalpha((uint8)name[0]))
				*text << '\\' << name << ' ';
		}
	}
}


static void
field_instruction(RTF::Group* group, BString* text, int32 codePage,
	bool rawUtf8)
{
	GroupDecoder decoder(codePage, rawUtf8);
	field_instruction(group, text, decoder);
	decoder.Flush(*text);
}


//! A group {\*\name ...} or {\name ...} directly in `group`.
static RTF::Group*
find_destination(RTF::Group* group, const char* name)
{
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Group* inner = dynamic_cast<RTF::Group*>(group->ElementAt(i));
		if (inner == NULL || inner->Name() == NULL)
			continue;
		if (strcmp(inner->Name(), name) == 0)
			return inner;
		RTF::Command* second
			= dynamic_cast<RTF::Command*>(inner->ElementAt(1));
		if (strcmp(inner->Name(), "*") == 0 && second != NULL
			&& strcmp(second->Name(), name) == 0)
			return inner;
	}
	return NULL;
}


//! The name after * in {\*\name ...}, else the group's name.
static const char*
destination_name(RTF::Group* group)
{
	const char* name = group->Name();
	if (name == NULL || strcmp(name, "*") != 0)
		return name != NULL ? name : "";
	RTF::Command* second = dynamic_cast<RTF::Command*>(group->ElementAt(1));
	return second != NULL ? second->Name() : "";
}


static bool
has_command(RTF::Group* group, const char* name)
{
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Command* command
			= dynamic_cast<RTF::Command*>(group->ElementAt(i));
		if (command != NULL && strcmp(command->Name(), name) == 0)
			return true;
	}
	return false;
}


//! The first "quoted" word of a field instruction, else the second word.
static BString
field_argument(const BString& instruction)
{
	int32 quote = instruction.FindFirst('"');
	BString argument;
	if (quote >= 0) {
		// In a field instruction \" is a quote and \\ a backslash.
		const char* text = instruction.String();
		for (int32 i = quote + 1; i < instruction.Length(); i++) {
			if (text[i] == '"')
				break;
			if (text[i] == '\\' && (text[i + 1] == '"'
					|| text[i + 1] == '\\'))
				i++;
			argument << text[i];
		}
		return argument;
	}
	BString rest(instruction);
	rest.Trim();
	int32 space = rest.FindFirst(' ');
	if (space < 0)
		return BString();
	rest.Remove(0, space + 1);
	rest.Trim();
	space = rest.FindFirst(' ');
	if (space >= 0)
		rest.Truncate(space);
	return rest;
}


static void
clear_cell_definition(void* definition, size_t size)
{
	memset(definition, 0, size);
}


DocumentReader::DocumentReader(RTF::Header& header, BDocument& document)
	:
	RTF::Worker(header),
	fDocument(document),
	fSection(NULL),
	fParagraph(NULL),
	fDefaultFont(0),
	fSkip(0),
	fPendingHigh(0),
	fAnsiCodePage(1252),
	fRawUtf8(true),
	fBytesCodePage(1252),
	fRowHeader(false),
	fCell(NULL),
	fInTable(false),
	fNote(NULL),
	fNoteDepth(0),
	fNoteParagraph(NULL),
	fBreakFlags(0),
	fAfterContents(false)
{
	clear_cell_definition(&fNextCell, sizeof(fNextCell));
	default_character_attributes(&fState.text);
	fState.text.size = 12.0f;
		// RTF's own default, \fs24
	rtf_paragraph_defaults(&fState.paragraph);
	fState.unicodeSkip = 1;
	fState.skipResult = false;
	fState.codePage = 1252;
	rtf_paragraph_defaults(&fNoteParagraphState);
	default_page_setup(&fPage, false);
}


status_t
DocumentReader::Read()
{
	if (fDocument.InitCheck() != B_OK)
		return fDocument.InitCheck();

	// Review 4.21: the code page of the document, \ansicpgN, or \mac,
	// \pca and \pc of old files.
	if (RTF::Command* page = Start().FindDefinition("ansicpg")) {
		if (page->HasOption() && page->Option() > 0) {
			fAnsiCodePage = page->Option();
			fRawUtf8 = false;
		}
	} else if (Start().FindDefinition("mac") != NULL) {
		fAnsiCodePage = 10000;
		fRawUtf8 = false;
	} else if (Start().FindDefinition("pca") != NULL) {
		fAnsiCodePage = 850;
		fRawUtf8 = false;
	} else if (Start().FindDefinition("pc") != NULL) {
		fAnsiCodePage = 437;
		fRawUtf8 = false;
	}
	fState.codePage = fAnsiCodePage;

	if (RTF::Group* fonts = Start().FindGroup("fonttbl"))
		_ReadFonts(fonts);
	if (RTF::Command* deff = Start().FindDefinition("deff"))
		fDefaultFont = deff->Option();
	fState.codePage = _FontCodePage(fDefaultFont);
	std::map<int32, BString>::iterator font = fFonts.find(fDefaultFont);
	if (font != fFonts.end()) {
		strlcpy(fState.text.family, font->second.String(),
			sizeof(fState.text.family));
	}
	_ReadColors();
	_ReadInfo();

	// Start from one section with one empty paragraph.
	while (fDocument.CountSections() > 0)
		delete fDocument.RemoveSection(0);
	fSection = new(std::nothrow) BSection(fPage);
	fParagraph = new(std::nothrow) BParagraph(fState.text);
	if (fSection == NULL || fParagraph == NULL) {
		delete fSection;
		delete fParagraph;
		return B_NO_MEMORY;
	}
	fSection->AddBlock(fParagraph);
	fDocument.AddSection(fSection);

	try {
		Work();
		_FlushBytes();
		if (fCell != NULL)
			_EndCell();
		if (!fRowCells.empty())
			_EndRow();
		_FlushTable();
		if (fNote != NULL)
			_EndNote();
	} catch (status_t status) {
		for (size_t r = 0; r < fRows.size(); r++) {
			for (size_t c = 0; c < fRows[r].size(); c++)
				delete fRows[r][c];
		}
		for (size_t c = 0; c < fRowCells.size(); c++)
			delete fRowCells[c];
		delete fCell;
		return status;
	}

	fParagraph->SetAttributes(_ParagraphAttributes());
	// A file ends with \par: drop the empty paragraph after it, unless a
	// table or a picture is before it.
	int32 count = fSection->CountBlocks();
	if (count > 1 && fParagraph->Length() == 0
		&& fSection->BlockAt(count - 2)->Kind() == B_PARAGRAPH_BLOCK)
		delete fSection->RemoveBlock(count - 1);
	fSection->SetPageSetup(fPage);
	return B_OK;
}


void
DocumentReader::_ReadFonts(RTF::Group* group)
{
	// Either {\f0\fswiss Arial;}{\f1 Times;} or \f0 Arial;\f1 Times;
	int32 number = -1;
	BString name;
	GroupDecoder decoder(fAnsiCodePage, fRawUtf8);
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Element* element = group->ElementAt(i);
		if (RTF::Group* child = dynamic_cast<RTF::Group*>(element)) {
			const char* childName = child->Name();
			if (childName != NULL && strcmp(childName, "f") == 0)
				_ReadFonts(child);
			continue;
		}
		if (RTF::Command* command = dynamic_cast<RTF::Command*>(element)) {
			const char* commandName = command->Name();
			if (strcmp(commandName, "f") == 0) {
				decoder.Flush(name);
				number = command->Option();
				name = "";
				decoder.codePage = fAnsiCodePage;
			} else if ((strcmp(commandName, "fcharset") == 0
					|| strcmp(commandName, "cpg") == 0)
				&& command->HasOption()) {
				// Review 4.21: the code page of the font's name and text.
				decoder.Flush(name);
				int32 option = command->Option();
				if (strcmp(commandName, "cpg") == 0) {
					if (option > 0)
						decoder.codePage = option;
				} else
					decoder.codePage = charset_code_page(option, fAnsiCodePage);
				if (number >= 0)
					fFontCodePages[number] = decoder.codePage;
			} else {
				// A \u, or a hex character such as the ';' a name may
				// hold.
				decoder.Command(command, name);
			}
			continue;
		}
		RTF::Text* text = dynamic_cast<RTF::Text*>(element);
		if (text == NULL)
			continue;
		if (text->IsDefinitionDelimiter()) {
			decoder.Flush(name);
			name.Trim();
			if (number >= 0 && name.Length() > 0)
				fFonts[number] = name;
			number = -1;
			name = "";
		} else
			decoder.Text(text->String(), name);
	}
	// A group without the closing ';'
	decoder.Flush(name);
	name.Trim();
	if (number >= 0 && name.Length() > 0 && fFonts.find(number) == fFonts.end())
		fFonts[number] = name;
}


static BString
group_text(RTF::Group* group, int32 codePage, bool rawUtf8)
{
	BString text;
	GroupDecoder decoder(codePage, rawUtf8);
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Element* element = group->ElementAt(i);
		if (RTF::Text* part = dynamic_cast<RTF::Text*>(element))
			decoder.Text(part->String(), text);
		else if (RTF::Command* command
				= dynamic_cast<RTF::Command*>(element))
			decoder.Command(command, text);
	}
	decoder.Flush(text);
	text.Trim();
	return text;
}


void
DocumentReader::_ReadInfo()
{
	RTF::Group* info = Start().FindGroup("info");
	if (info == NULL)
		return;
	for (uint32 i = 0; i < info->CountElements(); i++) {
		RTF::Group* child = dynamic_cast<RTF::Group*>(info->ElementAt(i));
		if (child == NULL || child->Name() == NULL)
			continue;
		if (strcmp(child->Name(), "title") == 0)
			fDocument.SetTitle(group_text(child, fAnsiCodePage, fRawUtf8)
				.String());
		else if (strcmp(child->Name(), "author") == 0) {
			fDocument.SetAuthor(group_text(child, fAnsiCodePage, fRawUtf8)
				.String());
		}
	}
}


bool
DocumentReader::_Skipping()
{
	if (fSkip <= 0)
		return false;
	fSkip--;
	return true;
}


void
DocumentReader::_Append(const BString& text)
{
	if (text.Length() == 0)
		return;
	// Text outside the table after its last row ends the table.
	if (!fInTable && fCell == NULL && fNote == NULL && !fRows.empty())
		_FlushTable();
	fAfterContents = false;
	fParagraph->InsertText(fParagraph->Length(), text.String(),
		text.Length(), fState.text);
}


void
DocumentReader::_AppendField(int32 field, int32 target, int32 form)
{
	character_attributes attributes = fState.text;
	attributes.field = field;
	attributes.field_target = target;
	attributes.field_form = form;
	attributes.link = 0;
	if (!fInTable && fCell == NULL && fNote == NULL && !fRows.empty())
		_FlushTable();
	fAfterContents = false;
	fParagraph->InsertText(fParagraph->Length(), "\xef\xbf\xbc", 3,
		attributes);
}


//! The paragraph's attributes, with a \page or \column before it.
paragraph_attributes
DocumentReader::_ParagraphAttributes()
{
	paragraph_attributes attributes = fState.paragraph;
	attributes.flags |= fBreakFlags;
	fBreakFlags = 0;
	return attributes;
}


//! {\field{\*\fldinst ...}{\fldrslt ...}}: a link keeps its result as its
//! text; a reference and a table of contents are made again.
void
DocumentReader::_Field(RTF::Group* group)
{
	RTF::Group* instructionGroup = find_destination(group, "fldinst");
	if (instructionGroup == NULL)
		return;
	BString instruction;
	field_instruction(instructionGroup, &instruction, fState.codePage,
		fRawUtf8);
	instruction.Trim();
	bool hasSwitch[128] = {};
	for (int32 i = 0; i + 1 < instruction.Length(); i++) {
		if (instruction[i] == '\\' && isalpha((uint8)instruction[i + 1]))
			hasSwitch[(uint8)instruction[i + 1] & 127] = true;
	}
	BString kind(instruction);
	int32 space = kind.FindFirst(' ');
	if (space >= 0)
		kind.Truncate(space);
	kind.ToUpper();
	BString argument = field_argument(instruction);

	if (kind == "HYPERLINK" && !argument.IsEmpty()) {
		if (hasSwitch[(uint8)'l'])
			argument.Prepend("#");
		fState.text.link = fDocument.AddLink(argument.String());
	} else if ((kind == "PAGEREF" || kind == "REF") && !argument.IsEmpty()
		&& fNote == NULL) {
		int32 bookmark = fDocument.FindBookmark(argument.String());
		if (bookmark == 0)
			bookmark = fDocument.AddBookmark(argument.String());
		int32 form = hasSwitch[(uint8)'p'] ? B_REFERENCE_DIRECTION
			: kind == "REF" ? B_REFERENCE_TEXT : B_REFERENCE_PAGE;
		if (bookmark != 0) {
			_AppendField(B_FIELD_REFERENCE, bookmark, form);
			fState.skipResult = true;
		}
	} else if (kind == "TOC" && fNote == NULL && fCell == NULL
		&& !fInTable) {
		BContentsBlock* contents = new(std::nothrow) BContentsBlock;
		if (contents == NULL)
			throw (status_t)B_NO_MEMORY;
		contents_format format = contents->Format();
		// \o "1-3": the heading levels it lists.
		int32 dash = argument.FindFirst('-');
		if (hasSwitch[(uint8)'o'] && dash >= 0)
			format.levels = std::max(1, std::min(3,
				atoi(argument.String() + dash + 1)));
		contents->SetFormat(format);
		if (!fRows.empty())
			_FlushTable();
		if (fParagraph->Length() > 0)
			_EndParagraph();
		BFlow* body = fSection->Flow(B_BODY_FLOW);
		if (body->AddBlock(contents, body->CountBlocks() - 1) != B_OK) {
			delete contents;
			throw (status_t)B_NO_MEMORY;
		}
		fAfterContents = true;
		fState.skipResult = true;
	}
}


//! {\footnote ...}: its paragraphs go into a note of their own.
void
DocumentReader::_StartNote(RTF::Group* group)
{
	int32 id = fDocument.AddNote(has_command(group, "ftnalt")
		? B_ENDNOTE : B_FOOTNOTE);
	BFlow* flow = fDocument.NoteAt(id);
	if (id == 0 || flow == NULL || flow->CountBlocks() == 0
		|| flow->BlockAt(0)->Kind() != B_PARAGRAPH_BLOCK)
		throw (status_t)B_NO_MEMORY;
	_AppendField(B_FIELD_NOTE, id);
	fStack.push_back(fState);
	fNote = flow;
	fNoteDepth = fStack.size();
	fNoteParagraph = fParagraph;
	fNoteParagraphState = fState.paragraph;
	fParagraph = static_cast<BParagraph*>(flow->BlockAt(0));
	rtf_paragraph_defaults(&fState.paragraph);
	fState.skipResult = false;
}


void
DocumentReader::_EndNote()
{
	fParagraph->SetAttributes(fState.paragraph);
	int32 count = fNote->CountBlocks();
	if (count > 1 && fParagraph->Length() == 0
		&& fNote->BlockAt(count - 2)->Kind() == B_PARAGRAPH_BLOCK)
		delete fNote->RemoveBlock(count - 1);
	fParagraph = fNoteParagraph;
	fState.paragraph = fNoteParagraphState;
	fNote = NULL;
	fNoteParagraph = NULL;
}


//! \sect: the next paragraphs start a section with the page as it is set
//! then.
void
DocumentReader::_NewSection()
{
	// Review 2.10: past the section limit a \sect ends the paragraph.
	if (fNote != NULL || fCell != NULL || fInTable || !fRowCells.empty()
		|| fDocument.CountSections() >= BDocumentKit::kMaxSections) {
		_EndParagraph();
		return;
	}
	if (!fRows.empty())
		_FlushTable();
	fParagraph->SetAttributes(_ParagraphAttributes());
	int32 count = fSection->CountBlocks();
	if (count > 1 && fParagraph->Length() == 0
		&& fSection->BlockAt(count - 2)->Kind() == B_PARAGRAPH_BLOCK)
		delete fSection->RemoveBlock(count - 1);
	fSection->SetPageSetup(fPage);
	BSection* section = new(std::nothrow) BSection(fPage);
	BParagraph* paragraph = new(std::nothrow) BParagraph(fState.text);
	if (section == NULL || paragraph == NULL
		|| section->AddBlock(paragraph) != B_OK) {
		delete section;
		delete paragraph;
		throw (status_t)B_NO_MEMORY;
	}
	fDocument.AddSection(section);
	fSection = section;
	fParagraph = paragraph;
	fAfterContents = false;
}


//! \page and \column: a break before the next paragraph.
void
DocumentReader::_Break(uint32 flag)
{
	if (fNote != NULL || fCell != NULL || fInTable) {
		_EndParagraph();
		return;
	}
	if (fParagraph->Length() > 0)
		_EndParagraph();
	fBreakFlags |= flag;
}


void
DocumentReader::_AppendCodePoint(uint32 c)
{
	BString text;
	append_code_point(text, c);
	_Append(text);
}


//! Review 4.21: adds the \' bytes and text not decoded yet.
void
DocumentReader::_FlushBytes()
{
	if (fBytes.IsEmpty())
		return;
	BString text;
	decode_code_page(fBytesCodePage, fBytes.String(), fBytes.Length(), text);
	fBytes = "";
	_Append(text);
}


/*!	Review 5.12: {\colortbl;\red255\green0\blue0;...} once, instead of
	a search of the table for each colour command.
*/
void
DocumentReader::_ReadColors()
{
	fColors.clear();
	RTF::Group* table = Start().FindGroup("colortbl");
	if (table == NULL)
		return;
	rgb_color color = make_color(0, 0, 0, 255);
	for (uint32 i = 0; i < table->CountElements(); i++) {
		RTF::Element* element = table->ElementAt(i);
		if (element->IsDefinitionDelimiter()) {
			if (fColors.size() >= (size_t)kMaxSharedEntries)
				break;
			fColors.push_back(color);
			color = make_color(0, 0, 0, 255);
			continue;
		}
		RTF::Command* command = dynamic_cast<RTF::Command*>(element);
		if (command == NULL || !command->HasOption())
			continue;
		uint8 value = (uint8)std::max<int32>(0,
			std::min<int32>(255, command->Option()));
		if (strcmp(command->Name(), "red") == 0)
			color.red = value;
		else if (strcmp(command->Name(), "green") == 0)
			color.green = value;
		else if (strcmp(command->Name(), "blue") == 0)
			color.blue = value;
	}
}


rgb_color
DocumentReader::_Color(int32 index) const
{
	if (index < 0 || (size_t)index >= fColors.size())
		return make_color(0, 0, 0, 255);
	return fColors[index];
}


int32
DocumentReader::_FontCodePage(int32 font)
{
	std::map<int32, int32>::iterator page = fFontCodePages.find(font);
	return page != fFontCodePages.end() ? page->second : fAnsiCodePage;
}


BFlow*
DocumentReader::_ParagraphFlow()
{
	if (fCell != NULL)
		return fCell;
	return fNote != NULL ? fNote : fSection->Flow(B_BODY_FLOW);
}


void
DocumentReader::_EndParagraph()
{
	if (!fInTable && fCell == NULL && fNote == NULL && !fRows.empty())
		_FlushTable();
	if (fAfterContents && fParagraph->Length() == 0 && fNote == NULL
		&& fCell == NULL) {
		// The \par after a table of contents.
		fAfterContents = false;
		return;
	}
	fParagraph->SetAttributes(fNote != NULL || fCell != NULL
		? fState.paragraph : _ParagraphAttributes());
	BParagraph* next = new(std::nothrow) BParagraph(fState.text);
	if (next == NULL)
		throw (status_t)B_NO_MEMORY;
	_ParagraphFlow()->AddBlock(next);
	fParagraph = next;
}


//! The paragraph being read goes into a new cell.
void
DocumentReader::_StartCell()
{
	if (fCell != NULL)
		return;
	if (fParagraph->Length() > 0)
		_EndParagraph();
	BFlow* body = fSection->Flow(B_BODY_FLOW);
	int32 count = body->CountBlocks();
	if (count > 0 && body->BlockAt(count - 1) == fParagraph)
		body->RemoveBlock(count - 1);
	fCell = new(std::nothrow) BFlow;
	if (fCell == NULL || fCell->AddBlock(fParagraph) != B_OK) {
		delete fParagraph;
		fParagraph = NULL;
		throw (status_t)B_NO_MEMORY;
	}
}


void
DocumentReader::_EndCell()
{
	if (fCell == NULL)
		_StartCell();
	fParagraph->SetAttributes(fState.paragraph);
	// Review 2.10: a row has no more cells than a table has columns.
	if ((int32)fRowCells.size() >= BDocumentKit::kMaxTableColumns)
		delete fCell;
	else
		fRowCells.push_back(fCell);
	fCell = NULL;
	// The next cell starts at once while the paragraphs are in the table;
	// \row drops it when there is none.
	fParagraph = new(std::nothrow) BParagraph(fState.text);
	if (fParagraph == NULL)
		throw (status_t)B_NO_MEMORY;
	fCell = new(std::nothrow) BFlow;
	if (fCell == NULL || fCell->AddBlock(fParagraph) != B_OK) {
		delete fParagraph;
		fParagraph = NULL;
		throw (status_t)B_NO_MEMORY;
	}
}


void
DocumentReader::_EndRow()
{
	if (fCell != NULL) {
		bool empty = fCell->CountBlocks() == 1
			&& fCell->BlockAt(0) == fParagraph && fParagraph->Length() == 0;
		if (empty) {
			delete fCell;
			fCell = NULL;
		} else
			_EndCell();
		if (fCell != NULL) {
			delete fCell;
			fCell = NULL;
		}
		fParagraph = new(std::nothrow) BParagraph(fState.text);
		if (fParagraph == NULL)
			throw (status_t)B_NO_MEMORY;
		fSection->Flow(B_BODY_FLOW)->AddBlock(fParagraph);
	}
	if (fRowCells.empty())
		return;
	if ((int32)fRows.size() >= BDocumentKit::kMaxTableRows) {
		for (size_t c = 0; c < fRowCells.size(); c++)
			delete fRowCells[c];
		fRowCells.clear();
		return;
	}
	fRows.push_back(fRowCells);
	fRowCells.clear();
	fRowDefinitions.push_back(fRowDefinition);
	fRowHeaders.push_back(fRowHeader);
}


void
DocumentReader::_FlushTable()
{
	if (fRows.empty())
		return;
	int32 rows = (int32)fRows.size();
	int32 columns = 1;
	size_t widest = 0;
	for (int32 r = 0; r < rows; r++) {
		columns = std::max(columns, (int32)fRows[r].size());
		columns = std::max(columns, (int32)fRowDefinitions[r].size());
		if (fRowDefinitions[r].size() > fRowDefinitions[widest].size())
			widest = r;
	}
	columns = std::min<int32>(columns, BDocumentKit::kMaxTableColumns);
	// More cells than a table holds: the rows after them are left out, as
	// the DOCX reader does, not the whole file.
	if (static_cast<int64>(rows) * columns > BDocumentKit::kMaxTableCells) {
		int32 keep = std::max<int32>(1, BDocumentKit::kMaxTableCells / columns);
		for (int32 r = keep; r < rows; r++) {
			for (size_t c = 0; c < fRows[r].size(); c++)
				delete fRows[r][c];
		}
		fRows.resize(keep);
		fRowDefinitions.resize(keep);
		fRowHeaders.resize(keep);
		rows = keep;
		if (widest >= static_cast<size_t>(keep))
			widest = 0;
	}
	std::vector<float> widths(columns, 0);
	const std::vector<CellDefinition>& definition = fRowDefinitions[widest];
	float left = 0;
	for (int32 c = 0; c < columns; c++) {
		if (c < (int32)definition.size() && definition[c].right > left) {
			widths[c] = definition[c].right - left;
			left = definition[c].right;
		} else
			widths[c] = 72;
	}
	float total = 0;
	for (int32 c = 0; c < columns; c++)
		total += widths[c];

	BTable* table = new(std::nothrow) BTable(rows, columns, total,
		fState.text);
	if (table == NULL || table->InitCheck() != B_OK) {
		delete table;
		throw (status_t)B_NO_MEMORY;
	}
	int32 keptRows = table->CountRows();
	int32 keptColumns = table->CountColumns();
	table_format format = table->Format();
	format.header_rows = 0;
	while (format.header_rows < rows && fRowHeaders[format.header_rows])
		format.header_rows++;
	bool border = false;
	for (int32 r = 0; r < rows; r++) {
		table->SetColumnWidth(0, widths[0]);
		for (int32 c = 0; c < columns; c++) {
			if (c < keptColumns)
				table->SetColumnWidth(c, widths[c]);
			if (c < (int32)fRows[r].size()) {
				if (r < keptRows && c < keptColumns && table->CellAt(r, c) != NULL)
					*table->CellAt(r, c) = *fRows[r][c];
				delete fRows[r][c];
			}
			if (c >= (int32)fRowDefinitions[r].size())
				continue;
			const CellDefinition& cell = fRowDefinitions[r][c];
			border = border || cell.border;
			table_cell_format cellFormat = table->CellFormat(r, c);
			if (cell.shaded) {
				cellFormat.flags |= B_CELL_SHADED;
				cellFormat.shading = cell.shading;
			}
			cellFormat.vertical_alignment = cell.vertical;
			table->SetCellFormat(r, c, cellFormat);
		}
		// Cells past the definition keep their text in the last column.
		for (int32 c = columns; c < (int32)fRows[r].size(); c++)
			delete fRows[r][c];
	}
	format.borders = border ? B_TABLE_ALL_BORDERS : B_TABLE_NO_BORDERS;
	table->SetFormat(format);
	fRows.clear();
	fRowDefinitions.clear();
	fRowHeaders.clear();

	// The table goes before the paragraph after it.
	BFlow* body = fSection->Flow(B_BODY_FLOW);
	int32 index = body->CountBlocks();
	for (int32 b = 0; b < body->CountBlocks(); b++) {
		if (body->BlockAt(b) == fParagraph)
			index = b;
	}
	if (body->AddBlock(table, index) != B_OK) {
		delete table;
		throw (status_t)B_NO_MEMORY;
	}
}


static int
hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}


void
DocumentReader::_Picture(RTF::Group* group)
{
	const char* mimeType = NULL;
	float width = 0;
	float height = 0;
	float pixelWidth = 0;
	float pixelHeight = 0;
	float scaleX = 100;
	float scaleY = 100;
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Element* element = group->ElementAt(i);
		RTF::Command* command = dynamic_cast<RTF::Command*>(element);
		if (command == NULL)
			continue;
		const char* name = command->Name();
		int32 option = command->Option();
		if (strcmp(name, "pngblip") == 0)
			mimeType = "image/png";
		else if (strcmp(name, "jpegblip") == 0)
			mimeType = "image/jpeg";
		else if (strcmp(name, "picwgoal") == 0)
			width = option / kTwipsPerPoint;
		else if (strcmp(name, "pichgoal") == 0)
			height = option / kTwipsPerPoint;
		else if (strcmp(name, "picw") == 0)
			pixelWidth = option * 0.75f;
		else if (strcmp(name, "pich") == 0)
			pixelHeight = option * 0.75f;
		else if (strcmp(name, "picscalex") == 0 && option > 0)
			scaleX = option;
		else if (strcmp(name, "picscaley") == 0 && option > 0)
			scaleY = option;
		else if (strcmp(name, "bin") == 0)
			return;
	}
	// Pictures in a note, and other formats, are left out.
	if (mimeType == NULL || fNote != NULL)
		return;
	// Review 2.9: the hex goes straight into the picture, and a picture
	// larger than a package may hold is left out.
	std::vector<uint8> bytes;
	int high = -1;
	for (uint32 e = 0; e < group->CountElements(); e++) {
		RTF::Text* part = dynamic_cast<RTF::Text*>(group->ElementAt(e));
		if (part == NULL)
			continue;
		const char* hex = part->String();
		for (int32 i = 0; hex[i] != '\0'; i++) {
			int value = hex_value(hex[i]);
			if (value < 0)
				continue;
			if (high < 0)
				high = value;
			else {
				if (bytes.size() >= BDocumentKit::kMaxZipImageBytes)
					return;
				bytes.push_back((uint8)(high * 16 + value));
				high = -1;
			}
		}
	}
	if (bytes.empty())
		return;
	BImageBlock* image = new(std::nothrow) BImageBlock;
	if (image == NULL
		|| image->SetData(&bytes[0], bytes.size(), mimeType) != B_OK) {
		delete image;
		return;
	}
	image_format format = image->Format();
	format.width = (width > 0 ? width : pixelWidth > 0 ? pixelWidth : 144)
		* scaleX / 100;
	format.height = (height > 0 ? height : pixelHeight > 0 ? pixelHeight
		: 108) * scaleY / 100;
	format.alignment = fState.paragraph.alignment;
	image->SetFormat(format);

	// The picture stands before the paragraph it was in; text before it
	// stays in a paragraph of its own. In a table it goes into the cell.
	if (fInTable && fCell == NULL)
		_StartCell();
	if (fCell == NULL && !fRows.empty())
		_FlushTable();
	if (fParagraph->Length() > 0)
		_EndParagraph();
	BFlow* body = _ParagraphFlow();
	int32 index = body->CountBlocks();
	for (int32 b = 0; b < body->CountBlocks(); b++) {
		if (body->BlockAt(b) == fParagraph)
			index = b;
	}
	if (body->AddBlock(image, index) != B_OK)
		delete image;
}


void
DocumentReader::Group(RTF::Group* group)
{
	_FlushBytes();
	if (group->Destination() != RTF::TEXT_DESTINATION) {
		const char* name = destination_name(group);
		if (strcmp(name, "bkmkstart") == 0) {
			BString bookmarkName = group_text(group, fState.codePage,
				fRawUtf8);
			int32 id = bookmarkName.IsEmpty() ? 0
				: fDocument.FindBookmark(bookmarkName.String());
			if (id == 0 && !bookmarkName.IsEmpty())
				id = fDocument.AddBookmark(bookmarkName.String());
			document_location place;
			if (id != 0
				&& fDocument.GetBookmarkLocation(id, &place) != B_OK)
				_AppendField(B_FIELD_BOOKMARK, id);
			Skip();
			return;
		}
		if (strcmp(name, "footnote") == 0 && fNote == NULL
			&& fCell == NULL && !fInTable) {
			_StartNote(group);
			fSkip = 0;
			return;
		}
		// A picture: {\pict ...}, or Word's {\*\shppict{\pict ...}}.
		// {\nonshppict ...} is the same picture for old readers.
		RTF::Group* picture = NULL;
		if (strcmp(group->Name(), "pict") == 0)
			picture = group;
		else if (group->FindDefinition("nonshppict") == NULL
			&& strcmp(group->Name(), "nonshppict") != 0)
			picture = group->FindGroup("pict");
		if (picture != NULL)
			_Picture(picture);
		Skip();
		return;
	}
	const char* name = group->Name() != NULL ? group->Name() : "";
	if (strcmp(name, "fldrslt") == 0 && fState.skipResult) {
		Skip();
		return;
	}
	fStack.push_back(fState);
	fSkip = 0;
	if (strcmp(name, "field") == 0) {
		fState.skipResult = false;
		_Field(group);
	}
}


void
DocumentReader::GroupEnd(RTF::Group* group)
{
	_FlushBytes();
	if (fStack.empty())
		return;
	// Paragraph properties are not scoped by groups in practice: Word
	// writes {\pard ... \par} and expects them to hold up to \par.
	paragraph_attributes paragraph = fState.paragraph;
	fState = fStack.back();
	fStack.pop_back();
	fState.paragraph = paragraph;
	fSkip = 0;
	if (fNote != NULL && fStack.size() < fNoteDepth)
		_EndNote();
}


void
DocumentReader::Command(RTF::Command* command)
{
	const char* name = command->Name();
	int32 option = command->Option();
	bool hasOption = command->HasOption();
	character_attributes& text = fState.text;
	paragraph_attributes& paragraph = fState.paragraph;

	// Check of round 8, N34: \, \{ and \} after a \' byte may be the
	// second byte of a character (Shift-JIS, GBK, Big5).
	bool escaped = strcmp(name, "\\") == 0 || strcmp(name, "{") == 0
		|| strcmp(name, "}") == 0;
	if (escaped && !fBytes.IsEmpty() && fBytesCodePage == fState.codePage) {
		if (_Skipping())
			return;
		fPendingHigh = 0;
		fBytes << name[0];
		return;
	}
	if (strcmp(name, "'") != 0)
		_FlushBytes();

	// Text
	if (strcmp(name, "u") == 0 && hasOption) {
		uint32 c;
		if (join_utf16(&fPendingHigh, option, &c))
			_AppendCodePoint(c);
		fSkip = fState.unicodeSkip;
		return;
	}
	if (strcmp(name, "uc") == 0) {
		fState.unicodeSkip = hasOption ? option : 1;
		return;
	}
	// The fallback of a \u, written as \' or an escaped symbol, is
	// skipped before the pair is broken: the low half still follows.
	bool symbol = strcmp(name, "'") == 0 || strcmp(name, "\\") == 0
		|| strcmp(name, "{") == 0 || strcmp(name, "}") == 0;
	if (symbol && _Skipping())
		return;
	// Only a \u right after a high half completes the pair.
	fPendingHigh = 0;
	if (strcmp(name, "'") == 0) {
		// Review 4.21: in the code page of the font, decoded with the
		// bytes and text after it.
		if (option > 0 && option < 256) {
			if (!fBytes.IsEmpty() && fBytesCodePage != fState.codePage)
				_FlushBytes();
			fBytesCodePage = fState.codePage;
			fBytes << (char)option;
		}
		return;
	}
	if (symbol) {
		_Append(BString(name));
		return;
	}
	struct { const char* name; uint32 c; } kSymbols[] = {
		{ "tab", '\t' }, { "line", 0x2028 }, { "emdash", 0x2014 },
		{ "endash", 0x2013 }, { "bullet", 0x2022 }, { "lquote", 0x2018 },
		{ "rquote", 0x2019 }, { "ldblquote", 0x201c },
		{ "rdblquote", 0x201d }, { "~", 0x00a0 }, { "_", 0x2011 },
		{ "emspace", 0x2003 }, { "enspace", 0x2002 }
	};
	for (size_t i = 0; i < sizeof(kSymbols) / sizeof(kSymbols[0]); i++) {
		if (strcmp(name, kSymbols[i].name) == 0) {
			_AppendCodePoint(kSymbols[i].c);
			return;
		}
	}
	if (strcmp(name, "par") == 0) {
		_EndParagraph();
		return;
	}
	if (strcmp(name, "sect") == 0) {
		_NewSection();
		return;
	}
	if (strcmp(name, "page") == 0) {
		_Break(B_PAGE_BREAK_BEFORE);
		return;
	}
	if (strcmp(name, "column") == 0) {
		_Break(B_COLUMN_BREAK_BEFORE);
		return;
	}

	// Tables
	if (fNote != NULL && (strcmp(name, "trowd") == 0
			|| strcmp(name, "intbl") == 0 || strcmp(name, "cell") == 0
			|| strcmp(name, "row") == 0))
		return;
	if (strcmp(name, "trowd") == 0) {
		fRowDefinition.clear();
		clear_cell_definition(&fNextCell, sizeof(fNextCell));
		fRowHeader = false;
		return;
	}
	if (strcmp(name, "trhdr") == 0) {
		fRowHeader = true;
		return;
	}
	if (strcmp(name, "clcbpat") == 0 && hasOption) {
		fNextCell.shaded = option != 0;
		if (option != 0) {
			fNextCell.shading = _Color(option);
			fNextCell.shading.alpha = 255;
		}
		return;
	}
	if (strcmp(name, "clvertalc") == 0) {
		fNextCell.vertical = B_CELL_ALIGN_MIDDLE;
		return;
	}
	if (strcmp(name, "clvertalb") == 0) {
		fNextCell.vertical = B_CELL_ALIGN_BOTTOM;
		return;
	}
	if (strcmp(name, "clbrdrt") == 0 || strcmp(name, "clbrdrb") == 0
		|| strcmp(name, "clbrdrl") == 0 || strcmp(name, "clbrdrr") == 0) {
		fNextCell.border = true;
		return;
	}
	if (strcmp(name, "cellx") == 0 && hasOption) {
		fNextCell.right = option / kTwipsPerPoint;
		if ((int32)fRowDefinition.size() < BDocumentKit::kMaxTableColumns)
			fRowDefinition.push_back(fNextCell);
		clear_cell_definition(&fNextCell, sizeof(fNextCell));
		return;
	}
	if (strcmp(name, "intbl") == 0) {
		fInTable = true;
		_StartCell();
		return;
	}
	if (strcmp(name, "cell") == 0) {
		_EndCell();
		return;
	}
	if (strcmp(name, "row") == 0) {
		_EndRow();
		fInTable = false;
		return;
	}

	// Character properties
	bool on = !hasOption || option != 0;
	if (strcmp(name, "plain") == 0) {
		BString family(text.family);
		int32 link = text.link;
		default_character_attributes(&text);
		text.link = link;
		text.size = 12.0f;
		std::map<int32, BString>::iterator font = fFonts.find(fDefaultFont);
		strlcpy(text.family, font != fFonts.end() ? font->second.String()
			: family.String(), sizeof(text.family));
		fState.codePage = _FontCodePage(fDefaultFont);
	} else if (strcmp(name, "b") == 0)
		text.face = on ? (text.face | B_BOLD_FACE) : (text.face & ~B_BOLD_FACE);
	else if (strcmp(name, "i") == 0) {
		text.face = on ? (text.face | B_ITALIC_FACE)
			: (text.face & ~B_ITALIC_FACE);
	} else if (strcmp(name, "ul") == 0 || strcmp(name, "uld") == 0
		|| strcmp(name, "uldb") == 0 || strcmp(name, "ulw") == 0
		|| strcmp(name, "ulth") == 0) {
		text.face = on ? (text.face | B_UNDERSCORE_FACE)
			: (text.face & ~B_UNDERSCORE_FACE);
	} else if (strcmp(name, "ulnone") == 0)
		text.face &= ~B_UNDERSCORE_FACE;
	else if (strcmp(name, "strike") == 0 || strcmp(name, "striked") == 0) {
		text.face = on ? (text.face | B_STRIKEOUT_FACE)
			: (text.face & ~B_STRIKEOUT_FACE);
	} else if (strcmp(name, "fs") == 0 && hasOption && option > 0)
		text.size = option / 2.0f;
	else if (strcmp(name, "f") == 0 && hasOption) {
		std::map<int32, BString>::iterator font = fFonts.find(option);
		if (font != fFonts.end()) {
			strlcpy(text.family, font->second.String(),
				sizeof(text.family));
		}
		fState.codePage = _FontCodePage(option);
	} else if (strcmp(name, "cf") == 0 && hasOption) {
		text.color = option == 0 ? make_color(0, 0, 0, 255)
			: _Color(option);
		text.color.alpha = 255;
	} else if ((strcmp(name, "highlight") == 0 || strcmp(name, "cb") == 0
			|| strcmp(name, "chcbpat") == 0) && hasOption) {
		if (option == 0)
			text.highlight = make_color(255, 255, 255, 0);
		else {
			text.highlight = _Color(option);
			text.highlight.alpha = 255;
		}
	}

	// Paragraph properties
	else if (strcmp(name, "pard") == 0) {
		rtf_paragraph_defaults(&paragraph);
		fInTable = false;
	}
	else if (strcmp(name, "pagebb") == 0)
		paragraph.flags |= B_PAGE_BREAK_BEFORE;
	else if (strcmp(name, "ql") == 0)
		paragraph.alignment = B_PARAGRAPH_ALIGN_LEFT;
	else if (strcmp(name, "qc") == 0)
		paragraph.alignment = B_PARAGRAPH_ALIGN_CENTER;
	else if (strcmp(name, "qr") == 0)
		paragraph.alignment = B_PARAGRAPH_ALIGN_RIGHT;
	else if (strcmp(name, "qj") == 0)
		paragraph.alignment = B_PARAGRAPH_ALIGN_JUSTIFY;
	else if (strcmp(name, "li") == 0 && hasOption)
		paragraph.left_indent = option / kTwipsPerPoint;
	else if (strcmp(name, "ri") == 0 && hasOption)
		paragraph.right_indent = option / kTwipsPerPoint;
	else if (strcmp(name, "fi") == 0 && hasOption)
		paragraph.first_line_indent = option / kTwipsPerPoint;
	else if (strcmp(name, "sb") == 0 && hasOption)
		paragraph.space_before = option / kTwipsPerPoint;
	else if (strcmp(name, "sa") == 0 && hasOption)
		paragraph.space_after = option / kTwipsPerPoint;
	else if (strcmp(name, "sl") == 0 && hasOption) {
		// 240 is one line in \slmult1; an exact or "at least" height is
		// taken as a multiple of a 12-point line, the closest the model has.
		int32 value = option < 0 ? -option : option;
		paragraph.line_spacing = value == 0 ? 1.0f : value / 240.0f;
	}

	// Page
	else if (strcmp(name, "paperw") == 0 && hasOption)
		fPage.width = option / kTwipsPerPoint;
	else if (strcmp(name, "paperh") == 0 && hasOption)
		fPage.height = option / kTwipsPerPoint;
	else if (strcmp(name, "margl") == 0 && hasOption)
		fPage.left_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "margr") == 0 && hasOption)
		fPage.right_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "margt") == 0 && hasOption)
		fPage.top_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "margb") == 0 && hasOption)
		fPage.bottom_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "landscape") == 0
		|| strcmp(name, "lndscpsxn") == 0)
		fPage.orientation = B_PAGE_LANDSCAPE;

	// Section
	else if (strcmp(name, "sectd") == 0) {
		fPage.columns = 1;
		fPage.column_spacing = 36.0f;
	} else if (strcmp(name, "cols") == 0 && hasOption)
		fPage.columns = std::max<int32>(1, std::min<int32>(4, option));
	else if (strcmp(name, "colsx") == 0 && hasOption)
		fPage.column_spacing = std::max(0.0f, option / kTwipsPerPoint);
	else if (strcmp(name, "pgwsxn") == 0 && hasOption)
		fPage.width = option / kTwipsPerPoint;
	else if (strcmp(name, "pghsxn") == 0 && hasOption)
		fPage.height = option / kTwipsPerPoint;
	else if (strcmp(name, "marglsxn") == 0 && hasOption)
		fPage.left_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "margrsxn") == 0 && hasOption)
		fPage.right_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "margtsxn") == 0 && hasOption)
		fPage.top_margin = option / kTwipsPerPoint;
	else if (strcmp(name, "margbsxn") == 0 && hasOption)
		fPage.bottom_margin = option / kTwipsPerPoint;
}


void
DocumentReader::Text(RTF::Text* part)
{
	const char* text = part->String();
	int32 length = part->Length();
	if (length == 0)
		return;
	// Review 4.21: bytes in the code page of the font; ASCII goes on after
	// a \' byte, which may be the first of two. Valid UTF-8 is taken as
	// UTF-8, as earlier versions of R5 wrote it.
	bool ascii = is_ascii(text, length);
	bool pending = !fBytes.IsEmpty() && fBytesCodePage == fState.codePage;
	if (fState.codePage != 65001 && ((ascii && pending)
			|| (!ascii && (!fRawUtf8 || !is_utf8(text, length))))) {
		if (!pending)
			_FlushBytes();
		fBytesCodePage = fState.codePage;
		for (int32 i = 0; i < length; i++) {
			if (_Skipping())
				continue;
			// Text between two \u halves: they are not a pair.
			fPendingHigh = 0;
			fBytes.Append(text + i, 1);
		}
		return;
	}
	_FlushBytes();
	BString out;
	for (int32 i = 0; i < length;) {
		uint32 c;
		i += next_code_point(text + i, length - i, &c);
		if (_Skipping())
			continue;
		// Text between two \u halves: they are not a pair.
		fPendingHigh = 0;
		append_code_point(out, c);
	}
	_Append(out);
}


}	// namespace


status_t
rtf_to_document(RTF::Header& header, BDocument& document)
{
	// Review 3.8: out of memory must not end the program that asked.
	try {
		DocumentReader reader(header, document);
		return reader.Read();
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


// #pragma mark - writing


namespace {


struct color_less {
	bool operator()(const rgb_color& a, const rgb_color& b) const
	{
		if (a.red != b.red)
			return a.red < b.red;
		if (a.green != b.green)
			return a.green < b.green;
		return a.blue < b.blue;
	}
};


/*!	The RTF being written: kept in a buffer that goes to the target every
	64 KiB. The first error stays; a string that did not grow means the
	memory ran out.
*/
class Output {
public:
	Output(BDataIO& target)
		:
		fTarget(target),
		fStatus(B_OK)
	{
	}

	Output& operator<<(const char* text)
	{
		if (text != NULL && text[0] != '\0')
			_Append(text, strlen(text));
		return *this;
	}

	Output& operator<<(const BString& text)
	{
		if (text.Length() > 0)
			_Append(text.String(), text.Length());
		return *this;
	}

	Output& operator<<(char c)
	{
		_Append(&c, 1);
		return *this;
	}

	Output& operator<<(int32 value)
	{
		char number[16];
		_Append(number, snprintf(number, sizeof(number), "%" B_PRId32,
			value));
		return *this;
	}

	status_t Finish()
	{
		_Flush();
		return fStatus;
	}

private:
	void _Append(const char* text, int32 length)
	{
		if (fStatus != B_OK || length <= 0)
			return;
		int32 before = fBuffer.Length();
		fBuffer.Append(text, length);
		if (fBuffer.Length() != before + length) {
			fStatus = B_NO_MEMORY;
			return;
		}
		if (fBuffer.Length() >= 64 * 1024)
			_Flush();
	}

	void _Flush()
	{
		if (fStatus != B_OK || fBuffer.Length() == 0)
			return;
		ssize_t written = fTarget.Write(fBuffer.String(), fBuffer.Length());
		if (written < 0)
			fStatus = written;
		else if (written != fBuffer.Length())
			fStatus = B_IO_ERROR;
		fBuffer.Truncate(0);
	}

	BDataIO&	fTarget;
	BString		fBuffer;
	status_t	fStatus;
};


template<typename Out>
static void
escape_text(Out& out, const char* text, int32 length)
{
	for (int32 i = 0; i < length;) {
		uint32 c;
		i += next_code_point(text + i, length - i, &c);
		if (c == '\\' || c == '{' || c == '}') {
			out << '\\' << (char)c;
		} else if (c == '\t')
			out << "\\tab ";
		else if (c == 0x2028)
			out << "\\line ";
		else if (c < 0x80) {
			if (c >= 0x20)
				out << (char)c;
		} else if (c < 0x10000) {
			// \u takes a signed 16-bit number, followed by one fallback
			// character (\uc1).
			int32 value = c < 0x8000 ? (int32)c : (int32)c - 65536;
			out << "\\u" << value << '?';
		} else {
			uint32 v = c - 0x10000;
			int32 high = 0xd800 + (v >> 10);
			int32 low = 0xdc00 + (v & 0x3ff);
			out << "\\u" << high - 65536 << '?' << "\\u" << low - 65536
				<< '?';
		}
	}
}


template<typename Out>
static void
escape_info(Out& out, const char* text)
{
	escape_text(out, text, strlen(text));
}


//! Text for a "quoted" field argument: \" and \\ inside.
static BString
field_quoted(const char* text)
{
	BString quoted(text);
	quoted.CharacterEscape("\\\"", '\\');
	return quoted;
}


static int32
twips(float points)
{
	return (int32)round_measure(points * kTwipsPerPoint);
}




// The colours and fonts a document uses, collected before the text because
// RTF declares them first.
struct Tables {
	std::vector<BString>						fonts;
	std::map<rgb_color, int32, color_less>		colors;
	const character_attributes*					defaults;

	void Paragraph(const BParagraph* paragraph)
	{
		for (int32 r = 0; r < paragraph->CountRuns(); r++) {
			const character_attributes& a = paragraph->RunAt(r)->Attributes();
			BString family(a.family[0] != '\0' ? a.family : defaults->family);
			bool found = false;
			for (size_t f = 0; f < fonts.size() && !found; f++)
				found = fonts[f] == family;
			if (!found)
				fonts.push_back(family);
			colors.insert(std::make_pair(a.color, 0));
			if (a.highlight.alpha != 0)
				colors.insert(std::make_pair(a.highlight, 0));
		}
	}

	void Flow(const BFlow* flow)
	{
		if (flow == NULL)
			return;
		for (int32 b = 0; b < flow->CountBlocks(); b++) {
			const BBlock* block = flow->BlockAt(b);
			if (block->Kind() == B_PARAGRAPH_BLOCK)
				Paragraph(static_cast<const BParagraph*>(block));
			else if (block->Kind() == B_SHAPE_BLOCK
				&& count_block_flows(block) > 0) {
				for (int32 c = 0; c < count_block_flows(block); c++)
					Flow(block_flow_at(block, c));
			} else if (block->Kind() == B_TABLE_BLOCK) {
				const BTable* table = static_cast<const BTable*>(block);
				const table_format& format = table->Format();
				colors.insert(std::make_pair(format.border_color, 0));
				colors.insert(std::make_pair(format.header_color, 0));
				colors.insert(std::make_pair(format.band_color, 0));
				for (int32 r = 0; r < table->CountRows(); r++) {
					for (int32 c = 0; c < table->CountColumns(); c++) {
						const table_cell_format& cell
							= table->CellFormat(r, c);
						if ((cell.flags & B_CELL_SHADED) != 0)
							colors.insert(std::make_pair(cell.shading, 0));
						Flow(table->CellAt(r, c));
					}
				}
			}
		}
	}
};


static const char* picture_kind(const BImageBlock* image);


class Writer {
public:
	Writer(const BDocument& document, Tables& tables, Output& out)
		:
		fDocument(document),
		fTables(tables),
		fOut(out),
		fOpen(false),
		fNoteMark(false)
	{
	}

	void Flow(const BFlow* flow, int32 section);

	// Ends the open paragraph; the file ends with one too.
	void EndParagraph()
	{
		if (fOpen)
			fOut << "\\par\n";
		fOpen = false;
	}

private:
	void _Paragraph(const BParagraph* paragraph,
		const document_location& position, bool inTable);
	void _Table(const BTable* table, int32 section, int32 block);
	void _Image(const BImageBlock* image, bool inTable = false);
	void _Field(const character_attributes& a,
		const document_location& position);
	void _Note(int32 id);
	void _Contents(const BContentsBlock* contents);

	const BDocument&	fDocument;
	Tables&				fTables;
	Output&				fOut;
	bool				fOpen;
	bool				fNoteMark;
		// the next paragraph starts with the note's number
};


void
Writer::_Paragraph(const BParagraph* paragraph,
	const document_location& position, bool inTable)
{
	static const char* kAlignment[] = { "\\ql", "\\qc", "\\qr", "\\qj" };
	const character_attributes& defaults = *fTables.defaults;
	const paragraph_attributes& p = paragraph->Attributes();
	int32 alignment = p.alignment >= 0 && p.alignment <= 3 ? p.alignment : 0;
	fOut << "\\pard" << kAlignment[alignment];
	if (inTable)
		fOut << "\\intbl";
	// A list item: its label as text and a tab, hanging at the level's
	// indent. RTF's own lists are not written.
	float leftIndent = p.left_indent;
	float firstIndent = p.first_line_indent;
	BString label;
	list_format levels[B_LIST_LEVELS];
	if (p.list != 0 && p.list_level >= 0 && p.list_level < B_LIST_LEVELS
		&& fDocument.GetList(p.list, levels) == B_OK) {
		fDocument.GetListLabel(position, &label);
		const list_format& level = levels[p.list_level];
		leftIndent = p.left_indent + level.indent;
		firstIndent = -level.hanging;
	}
	if (leftIndent != 0)
		fOut << "\\li" << twips(leftIndent);
	if (p.right_indent != 0)
		fOut << "\\ri" << twips(p.right_indent);
	if (firstIndent != 0)
		fOut << "\\fi" << twips(firstIndent);
	if (p.space_before != 0)
		fOut << "\\sb" << twips(p.space_before);
	if (p.space_after != 0)
		fOut << "\\sa" << twips(p.space_after);
	if (p.line_spacing != 1.0f) {
		fOut << "\\sl" << (int32)round_measure(p.line_spacing * 240)
			<< "\\slmult1";
	}
	if ((p.flags & B_PAGE_BREAK_BEFORE) != 0 && !inTable)
		fOut << "\\pagebb";
	if ((p.flags & B_COLUMN_BREAK_BEFORE) != 0 && !inTable
		&& position.flow == B_BODY_FLOW)
		fOut << "\\column";
	if (fNoteMark) {
		fOut << "{\\super\\chftn}";
		fNoteMark = false;
	}
	// The runs of one link go in one HYPERLINK field.
	int32 openLink = 0;
	for (int32 r = 0; r < paragraph->CountRuns(); r++) {
		const BTextRun* run = paragraph->RunAt(r);
		const character_attributes& a = run->Attributes();
		int32 link = a.field == B_FIELD_NONE
			&& fDocument.LinkAt(a.link) != NULL ? a.link : 0;
		if (link != openLink) {
			if (openLink != 0)
				fOut << "}}";
			openLink = link;
			if (link != 0) {
				const char* url = fDocument.LinkAt(link);
				fOut << "{\\field{\\*\\fldinst HYPERLINK ";
				if (url[0] == '#') {
					fOut << "\\\\l \"";
					escape_info(fOut, field_quoted(url + 1).String());
				} else {
					fOut << '"';
					escape_info(fOut, field_quoted(url).String());
				}
				fOut << "\"}{\\fldrslt ";
			}
		}
		if (a.field != B_FIELD_NONE) {
			_Field(a, position);
			continue;
		}
		BString family(a.family[0] != '\0' ? a.family : defaults.family);
		int32 font = 0;
		for (size_t f = 0; f < fTables.fonts.size(); f++) {
			if (fTables.fonts[f] == family)
				font = f;
		}
		float size = a.size > 0 ? a.size : defaults.size;
		fOut << "{\\f" << font << "\\fs" << (int32)round_measure(size * 2)
			<< "\\cf" << fTables.colors[a.color];
		if ((a.face & B_BOLD_FACE) != 0)
			fOut << "\\b";
		if ((a.face & B_ITALIC_FACE) != 0)
			fOut << "\\i";
		if ((a.face & B_UNDERSCORE_FACE) != 0)
			fOut << "\\ul";
		if ((a.face & B_STRIKEOUT_FACE) != 0)
			fOut << "\\strike";
		if (a.highlight.alpha != 0)
			fOut << "\\highlight" << fTables.colors[a.highlight];
		fOut << ' ';
		if (!label.IsEmpty()) {
			escape_text(fOut, label.String(), label.Length());
			fOut << "\\tab ";
			label.Truncate(0);
		}
		escape_text(fOut, run->Text(), run->Length());
		fOut << '}';
	}
	if (openLink != 0)
		fOut << "}}";
}


//! Bookmarks, references and notes; another field has no value outside
//! the pages.
void
Writer::_Field(const character_attributes& a,
	const document_location& position)
{
	if (a.field == B_FIELD_BOOKMARK) {
		const char* name = fDocument.BookmarkName(a.field_target);
		if (name == NULL)
			return;
		fOut << "{\\*\\bkmkstart ";
		escape_info(fOut, name);
		fOut << "}{\\*\\bkmkend ";
		escape_info(fOut, name);
		fOut << '}';
	} else if (a.field == B_FIELD_REFERENCE) {
		const char* name = fDocument.BookmarkName(a.field_target);
		if (name == NULL)
			return;
		// The result a reader shows without making it again.
		BString result("?");
		document_location place;
		bool placed = fDocument.GetBookmarkLocation(a.field_target, &place)
			== B_OK;
		if (a.field_form == B_REFERENCE_TEXT) {
			fOut << "{\\field{\\*\\fldinst REF ";
			BParagraph* target = placed ? fDocument.ParagraphAt(place)
				: NULL;
			if (target != NULL) {
				result = target->Text();
				result.ReplaceAll("\xef\xbf\xbc", "");
			}
		} else
			fOut << "{\\field{\\*\\fldinst PAGEREF ";
		// Quoted, so a name with a space stays whole.
		fOut << '"';
		escape_info(fOut, field_quoted(name).String());
		fOut << '"';
		fOut << " \\\\h";
		if (a.field_form == B_REFERENCE_DIRECTION) {
			fOut << " \\\\p";
			result = placed && (place.section < position.section
				|| (place.section == position.section
					&& place.block <= position.block)) ? "above" : "below";
		}
		fOut << "}{\\fldrslt ";
		escape_text(fOut, result.String(), result.Length());
		fOut << "}}";
	} else if (a.field == B_FIELD_NOTE && position.flow != B_NOTE_FLOW
		&& fDocument.NoteAt(a.field_target) != NULL)
		_Note(a.field_target);
}


//! {\footnote ...}; an endnote is \ftnalt.
void
Writer::_Note(int32 id)
{
	const BFlow* flow = fDocument.NoteAt(id);
	fOut << "{\\super\\chftn}{\\footnote";
	if (fDocument.NoteKind(id) == B_ENDNOTE)
		fOut << "\\ftnalt";
	fOut << ' ';
	fNoteMark = true;
	bool first = true;
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		const BBlock* block = flow->BlockAt(b);
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		if (!first)
			fOut << "\\par\n";
		first = false;
		document_location position = { 0, b, 0, B_NOTE_FLOW, 0, 0, id };
		_Paragraph(static_cast<const BParagraph*>(block), position, false);
	}
	fNoteMark = false;
	fOut << '}';
}


//! A TOC field, with its title and headings as the result.
void
Writer::_Contents(const BContentsBlock* contents)
{
	fOut << "\\pard{\\field{\\*\\fldinst TOC \\\\o \"1-"
		<< contents->Format().levels << "\" \\\\h}{\\fldrslt ";
	bool first = true;
	if (contents->Title()[0] != '\0') {
		escape_info(fOut, contents->Title());
		first = false;
	}
	for (int32 s = 0; s < fDocument.CountSections(); s++) {
		const BFlow* body = fDocument.FlowAt(s, B_BODY_FLOW);
		for (int32 b = 0; b < body->CountBlocks(); b++) {
			BParagraph* heading = fDocument.ParagraphAt(s, b);
			const BStyle* style = heading != NULL
				? fDocument.FindStyle(heading->Attributes().style) : NULL;
			if (style == NULL || strncmp(style->Name(), "Heading ", 8) != 0)
				continue;
			int32 level = atoi(style->Name() + 8);
			if (level < 1 || level > contents->Format().levels)
				continue;
			if (!first)
				fOut << "\\par ";
			first = false;
			BString line(heading->Text());
			line.ReplaceAll("\xef\xbf\xbc", "");
			escape_text(fOut, line.String(), line.Length());
		}
	}
	fOut << "}}";
}


//! The page of a section, as section properties.
static void
section_properties(Output& out, const page_setup& page)
{
	out << "\\sectd\\pgwsxn" << twips(page.width) << "\\pghsxn"
		<< twips(page.height) << "\\marglsxn" << twips(page.left_margin)
		<< "\\margrsxn" << twips(page.right_margin) << "\\margtsxn"
		<< twips(page.top_margin) << "\\margbsxn"
		<< twips(page.bottom_margin);
	if (page.orientation == B_PAGE_LANDSCAPE)
		out << "\\lndscpsxn";
	if (page.columns > 1) {
		out << "\\cols" << (int32)page.columns << "\\colsx"
			<< twips(page.column_spacing);
	}
	out << '\n';
}


void
Writer::_Table(const BTable* table, int32 section, int32 block)
{
	const table_format& format = table->Format();
	int32 rows = table->CountRows();
	int32 columns = table->CountColumns();
	BString border;
	border << "\\brdrs\\brdrw" << std::max<int32>(1,
			twips(format.border_width > 0 ? format.border_width : 0.5f))
		<< "\\brdrcf" << fTables.colors[format.border_color];
	for (int32 r = 0; r < rows; r++) {
		fOut << "\\trowd\\trgaph" << twips(format.cell_padding) << "\\trleft0";
		if (r < format.header_rows)
			fOut << "\\trhdr";
		float right = 0;
		for (int32 c = 0; c < columns; c++) {
			const table_cell_format& cell = table->CellFormat(r, c);
			right += table->ColumnWidth(c);
			if (format.borders == B_TABLE_ALL_BORDERS) {
				fOut << "\\clbrdrt" << border << "\\clbrdrl" << border
					<< "\\clbrdrb" << border << "\\clbrdrr" << border;
			} else if (format.borders == B_TABLE_ROW_BORDERS
				&& r < rows - 1)
				fOut << "\\clbrdrb" << border;
			if ((cell.flags & B_CELL_SHADED) != 0)
				fOut << "\\clcbpat" << fTables.colors[cell.shading];
			else if (r < format.header_rows)
				fOut << "\\clcbpat" << fTables.colors[format.header_color];
			else if ((format.flags & B_TABLE_BANDED) != 0
				&& (r - format.header_rows) % 2 == 1)
				fOut << "\\clcbpat" << fTables.colors[format.band_color];
			if (cell.vertical_alignment == B_CELL_ALIGN_MIDDLE)
				fOut << "\\clvertalc";
			else if (cell.vertical_alignment == B_CELL_ALIGN_BOTTOM)
				fOut << "\\clvertalb";
			fOut << "\\cellx" << twips(right);
		}
		fOut << '\n';
		for (int32 c = 0; c < columns; c++) {
			const BFlow* cell = table->CellAt(r, c);
			bool first = true;
			// Review 3.13: a cell that is not there is written empty.
			int32 count = cell != NULL ? cell->CountBlocks() : 0;
			for (int32 b = 0; b < count; b++) {
				const BBlock* item = cell->BlockAt(b);
				if (item->Kind() == B_IMAGE_BLOCK) {
					const BImageBlock* image
						= static_cast<const BImageBlock*>(item);
					if (picture_kind(image) == NULL)
						continue;
					if (!first)
						fOut << "\\par\n";
					_Image(image, true);
					// The next paragraph is the one the picture stands
					// in; a caption is a paragraph of its own.
					first = image->Caption()[0] == '\0';
					continue;
				}
				if (item->Kind() != B_PARAGRAPH_BLOCK)
					continue;
				if (!first)
					fOut << "\\par\n";
				first = false;
				document_location position = { section, block, 0, B_BODY_FLOW,
					r * columns + c + 1, b };
				_Paragraph(static_cast<const BParagraph*>(item), position,
					true);
			}
			if (first)
				fOut << "\\pard\\intbl";
			fOut << "\\cell\n";
		}
		fOut << "\\row\n";
	}
}


//! RTF readers know PNG and JPEG; other pictures are left out.
static const char*
picture_kind(const BImageBlock* image)
{
	if (image->DataSize() == 0)
		return NULL;
	if (strcmp(image->MimeType(), "image/png") == 0)
		return "\\pngblip";
	if (strcmp(image->MimeType(), "image/jpeg") == 0)
		return "\\jpegblip";
	return NULL;
}


void
Writer::_Image(const BImageBlock* image, bool inTable)
{
	const char* kind = picture_kind(image);
	if (kind == NULL)
		return;
	const char* table = inTable ? "\\intbl" : "";
	static const char* kAlignment[] = { "\\ql", "\\qc", "\\qr", "\\qj" };
	const image_format& format = image->Format();
	int32 alignment = format.alignment >= 0 && format.alignment <= 3
		? format.alignment : 0;
	fOut << "\\pard" << table << kAlignment[alignment] << "{\\pict" << kind
		<< "\\picw" << (int32)round_measure(format.width * 4 / 3)
		<< "\\pich" << (int32)round_measure(format.height * 4 / 3)
		<< "\\picwgoal" << twips(format.width)
		<< "\\pichgoal" << twips(format.height) << '\n';
	static const char kHex[] = "0123456789abcdef";
	const uint8* bytes = (const uint8*)image->Data();
	size_t size = image->DataSize();
	char line[129];
	for (size_t i = 0; i < size; i += 64) {
		size_t count = std::min<size_t>(64, size - i);
		for (size_t j = 0; j < count; j++) {
			line[j * 2] = kHex[bytes[i + j] >> 4];
			line[j * 2 + 1] = kHex[bytes[i + j] & 0xf];
		}
		line[count * 2] = '\0';
		fOut << line << '\n';
	}
	fOut << "}";
	if (!inTable)
		fOpen = true;
	if (image->Caption()[0] != '\0') {
		fOut << "\\par\n\\pard" << table << kAlignment[alignment]
			<< "{\\i ";
		escape_info(fOut, image->Caption());
		fOut << '}';
	}
}


void
Writer::Flow(const BFlow* flow, int32 section)
{
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		const BBlock* block = flow->BlockAt(b);
		if (block->Kind() == B_TABLE_BLOCK) {
			EndParagraph();
			_Table(static_cast<const BTable*>(block), section, b);
			continue;
		}
		if (block->Kind() == B_IMAGE_BLOCK) {
			EndParagraph();
			_Image(static_cast<const BImageBlock*>(block));
			continue;
		}
		if (block->Kind() == B_CONTENTS_BLOCK) {
			EndParagraph();
			_Contents(static_cast<const BContentsBlock*>(block));
			fOpen = true;
			continue;
		}
		if (block->Kind() == B_SHAPE_BLOCK && count_block_flows(block) == 1) {
			// RTF has no text boxes here: the text of one stays, as
			// paragraphs; shapes and charts are left out.
			EndParagraph();
			Flow(block_flow_at(block, 0), section);
			continue;
		}
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		EndParagraph();
		document_location position = { section, b, 0, B_BODY_FLOW, 0, 0 };
		_Paragraph(static_cast<const BParagraph*>(block), position, false);
		fOpen = true;
	}
}


}	// namespace


static status_t
write_rtf(const BDocument& document, BPositionIO& target)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();

	// The font and colour tables come first, so collect them.
	Tables tables;
	const character_attributes& defaults = document.DefaultAttributes();
	tables.defaults = &defaults;
	tables.fonts.push_back(BString(defaults.family));
	for (int32 s = 0; s < document.CountSections(); s++)
		tables.Flow(document.FlowAt(s, B_BODY_FLOW));
	for (int32 n = 0; n < document.CountNotes(); n++)
		tables.Flow(document.NoteAt(document.NoteIDAt(n)));
	// Colour 0 is "auto"; the table starts at 1.
	int32 colorIndex = 1;
	for (std::map<rgb_color, int32, color_less>::iterator it
			= tables.colors.begin(); it != tables.colors.end(); it++)
		it->second = colorIndex++;

	Output out(target);
	out << "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1\n{\\fonttbl";
	for (size_t f = 0; f < tables.fonts.size(); f++) {
		out << "{\\f" << (int32)f << "\\fnil ";
		// ';' ends the name in the font table; one in the name is
		// written as a hex character.
		BString name;
		escape_info(name, tables.fonts[f].String());
		name.ReplaceAll(";", "\\'3b");
		out << name << ";}";
	}
	out << "}\n{\\colortbl;";
	for (std::map<rgb_color, int32, color_less>::iterator it
			= tables.colors.begin(); it != tables.colors.end(); it++) {
		out << "\\red" << (int32)it->first.red << "\\green"
			<< (int32)it->first.green << "\\blue" << (int32)it->first.blue
			<< ';';
	}
	out << "}\n";
	if (document.Title()[0] != '\0' || document.Author()[0] != '\0') {
		out << "{\\info";
		if (document.Title()[0] != '\0') {
			out << "{\\title ";
			escape_info(out, document.Title());
			out << '}';
		}
		if (document.Author()[0] != '\0') {
			out << "{\\author ";
			escape_info(out, document.Author());
			out << '}';
		}
		out << "}\n";
	}

	if (document.CountSections() > 0) {
		const page_setup& page = document.SectionAt(0)->PageSetup();
		out << "\\paperw" << twips(page.width) << "\\paperh"
			<< twips(page.height) << "\\margl" << twips(page.left_margin)
			<< "\\margr" << twips(page.right_margin) << "\\margt"
			<< twips(page.top_margin) << "\\margb"
			<< twips(page.bottom_margin);
		if (page.orientation == B_PAGE_LANDSCAPE)
			out << "\\landscape";
		out << '\n';
	}

	Writer writer(document, tables, out);
	for (int32 s = 0; s < document.CountSections(); s++) {
		// Each section with its own page and columns.
		if (s > 0) {
			writer.EndParagraph();
			out << "\\sect";
		}
		section_properties(out, document.SectionAt(s)->PageSetup());
		writer.Flow(document.FlowAt(s, B_BODY_FLOW), s);
	}
	writer.EndParagraph();
	out << "}\n";

	return out.Finish();
}


status_t
document_to_rtf(const BDocument& document, BPositionIO& target)
{
	// Review 3.8: out of memory must not end the program that asked.
	try {
		return write_rtf(document, target);
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}
