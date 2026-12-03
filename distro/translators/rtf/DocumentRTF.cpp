/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Written from the RTF 1.9.1 specification for R5 (Quill round 1). No code
 * from another RTF reader or writer.
 */


#include "DocumentRTF.h"

#include <ByteOrder.h>
#include <DataIO.h>
#include <String.h>

#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/TextRun.h>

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


// Decodes the next code point of UTF-8 text; returns its byte length.
static int32
next_code_point(const char* text, int32 length, uint32* _c)
{
	const uint8* b = (const uint8*)text;
	if (b[0] < 0x80 || length < 2) {
		*_c = b[0];
		return 1;
	}
	if ((b[0] & 0xe0) == 0xc0) {
		*_c = ((b[0] & 0x1f) << 6) | (b[1] & 0x3f);
		return 2;
	}
	if ((b[0] & 0xf0) == 0xe0 && length >= 3) {
		*_c = ((b[0] & 0x0f) << 12) | ((b[1] & 0x3f) << 6) | (b[2] & 0x3f);
		return 3;
	}
	if (length >= 4) {
		*_c = ((b[0] & 0x07) << 18) | ((b[1] & 0x3f) << 12)
			| ((b[2] & 0x3f) << 6) | (b[3] & 0x3f);
		return 4;
	}
	*_c = b[0];
	return 1;
}


// #pragma mark - reading


namespace {


struct ReadState {
	character_attributes	text;
	paragraph_attributes	paragraph;
	int32					unicodeSkip;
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
			void				_EndParagraph();
			bool				_Skipping();

			BDocument&			fDocument;
			BSection*			fSection;
			BParagraph*			fParagraph;
			ReadState			fState;
			std::vector<ReadState> fStack;
			std::map<int32, BString> fFonts;
			int32				fDefaultFont;
			int32				fSkip;
			page_setup			fPage;
};


DocumentReader::DocumentReader(RTF::Header& header, BDocument& document)
	:
	RTF::Worker(header),
	fDocument(document),
	fSection(NULL),
	fParagraph(NULL),
	fDefaultFont(0),
	fSkip(0)
{
	default_character_attributes(&fState.text);
	fState.text.size = 12.0f;
		// RTF's own default, \fs24
	rtf_paragraph_defaults(&fState.paragraph);
	fState.unicodeSkip = 1;
	default_page_setup(&fPage, false);
}


status_t
DocumentReader::Read()
{
	if (fDocument.InitCheck() != B_OK)
		return fDocument.InitCheck();

	if (RTF::Group* fonts = Start().FindGroup("fonttbl"))
		_ReadFonts(fonts);
	if (RTF::Command* deff = Start().FindDefinition("deff"))
		fDefaultFont = deff->Option();
	std::map<int32, BString>::iterator font = fFonts.find(fDefaultFont);
	if (font != fFonts.end()) {
		strlcpy(fState.text.family, font->second.String(),
			sizeof(fState.text.family));
	}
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
	} catch (status_t status) {
		return status;
	}

	fParagraph->SetAttributes(fState.paragraph);
	// A file ends with \par: drop the empty paragraph after it.
	if (fSection->CountBlocks() > 1 && fParagraph->Length() == 0)
		delete fSection->RemoveBlock(fSection->CountBlocks() - 1);
	fSection->SetPageSetup(fPage);
	return B_OK;
}


void
DocumentReader::_ReadFonts(RTF::Group* group)
{
	// Either {\f0\fswiss Arial;}{\f1 Times;} or \f0 Arial;\f1 Times;
	int32 number = -1;
	BString name;
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Element* element = group->ElementAt(i);
		if (RTF::Group* child = dynamic_cast<RTF::Group*>(element)) {
			const char* childName = child->Name();
			if (childName != NULL && strcmp(childName, "f") == 0)
				_ReadFonts(child);
			continue;
		}
		if (RTF::Command* command = dynamic_cast<RTF::Command*>(element)) {
			if (strcmp(command->Name(), "f") == 0) {
				number = command->Option();
				name = "";
			}
			continue;
		}
		RTF::Text* text = dynamic_cast<RTF::Text*>(element);
		if (text == NULL)
			continue;
		if (text->IsDefinitionDelimiter()) {
			name.Trim();
			if (number >= 0 && name.Length() > 0)
				fFonts[number] = name;
			number = -1;
			name = "";
		} else
			name << text->String();
	}
	// A group without the closing ';'
	name.Trim();
	if (number >= 0 && name.Length() > 0 && fFonts.find(number) == fFonts.end())
		fFonts[number] = name;
}


static BString
group_text(RTF::Group* group)
{
	BString text;
	for (uint32 i = 0; i < group->CountElements(); i++) {
		RTF::Element* element = group->ElementAt(i);
		if (RTF::Text* part = dynamic_cast<RTF::Text*>(element))
			text << part->String();
		else if (RTF::Command* command
				= dynamic_cast<RTF::Command*>(element)) {
			if (strcmp(command->Name(), "u") == 0 && command->HasOption()) {
				int32 c = command->Option();
				append_code_point(text, c < 0 ? c + 65536 : c);
			} else if (strcmp(command->Name(), "'") == 0)
				append_code_point(text, code_page_1252(command->Option()));
		}
	}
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
			fDocument.SetTitle(group_text(child).String());
		else if (strcmp(child->Name(), "author") == 0)
			fDocument.SetAuthor(group_text(child).String());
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
	fParagraph->InsertText(fParagraph->Length(), text.String(),
		text.Length(), fState.text);
}


void
DocumentReader::_AppendCodePoint(uint32 c)
{
	BString text;
	append_code_point(text, c);
	_Append(text);
}


void
DocumentReader::_EndParagraph()
{
	fParagraph->SetAttributes(fState.paragraph);
	BParagraph* next = new(std::nothrow) BParagraph(fState.text);
	if (next == NULL)
		throw (status_t)B_NO_MEMORY;
	fSection->AddBlock(next);
	fParagraph = next;
}


void
DocumentReader::Group(RTF::Group* group)
{
	if (group->Destination() != RTF::TEXT_DESTINATION) {
		Skip();
		return;
	}
	fStack.push_back(fState);
	fSkip = 0;
}


void
DocumentReader::GroupEnd(RTF::Group* group)
{
	if (fStack.empty())
		return;
	// Paragraph properties are not scoped by groups in practice: Word
	// writes {\pard ... \par} and expects them to hold up to \par.
	paragraph_attributes paragraph = fState.paragraph;
	fState = fStack.back();
	fStack.pop_back();
	fState.paragraph = paragraph;
	fSkip = 0;
}


void
DocumentReader::Command(RTF::Command* command)
{
	const char* name = command->Name();
	int32 option = command->Option();
	bool hasOption = command->HasOption();
	character_attributes& text = fState.text;
	paragraph_attributes& paragraph = fState.paragraph;

	// Text
	if (strcmp(name, "u") == 0 && hasOption) {
		_AppendCodePoint(option < 0 ? option + 65536 : option);
		fSkip = fState.unicodeSkip;
		return;
	}
	if (strcmp(name, "'") == 0) {
		if (!_Skipping())
			_AppendCodePoint(code_page_1252(option));
		return;
	}
	if (strcmp(name, "uc") == 0) {
		fState.unicodeSkip = hasOption ? option : 1;
		return;
	}
	if (strcmp(name, "\\") == 0 || strcmp(name, "{") == 0
		|| strcmp(name, "}") == 0) {
		if (!_Skipping())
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
	if (strcmp(name, "par") == 0 || strcmp(name, "sect") == 0
		|| strcmp(name, "page") == 0) {
		// Page and section breaks come in a later round.
		_EndParagraph();
		return;
	}

	// Character properties
	bool on = !hasOption || option != 0;
	if (strcmp(name, "plain") == 0) {
		BString family(text.family);
		default_character_attributes(&text);
		text.size = 12.0f;
		std::map<int32, BString>::iterator font = fFonts.find(fDefaultFont);
		strlcpy(text.family, font != fFonts.end() ? font->second.String()
			: family.String(), sizeof(text.family));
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
	} else if (strcmp(name, "cf") == 0 && hasOption) {
		text.color = option == 0 ? make_color(0, 0, 0, 255)
			: Start().Color(option);
		text.color.alpha = 255;
	} else if ((strcmp(name, "highlight") == 0 || strcmp(name, "cb") == 0
			|| strcmp(name, "chcbpat") == 0) && hasOption) {
		if (option == 0)
			text.highlight = make_color(255, 255, 255, 0);
		else {
			text.highlight = Start().Color(option);
			text.highlight.alpha = 255;
		}
	}

	// Paragraph properties
	else if (strcmp(name, "pard") == 0)
		rtf_paragraph_defaults(&paragraph);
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
	else if (strcmp(name, "landscape") == 0)
		fPage.orientation = B_PAGE_LANDSCAPE;
}


void
DocumentReader::Text(RTF::Text* part)
{
	const char* text = part->String();
	int32 length = part->Length();
	if (length == 0)
		return;
	BString out;
	bool utf8 = is_utf8(text, length);
	for (int32 i = 0; i < length;) {
		uint32 c;
		int32 size = 1;
		if (utf8)
			size = next_code_point(text + i, length - i, &c);
		else
			c = code_page_1252((uint8)text[i]);
		i += size;
		if (_Skipping())
			continue;
		append_code_point(out, c);
	}
	_Append(out);
}


}	// namespace


status_t
rtf_to_document(RTF::Header& header, BDocument& document)
{
	DocumentReader reader(header, document);
	return reader.Read();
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


static void
escape_text(BString& out, const char* text, int32 length)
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


static void
escape_info(BString& out, const char* text)
{
	escape_text(out, text, strlen(text));
}


static int32
twips(float points)
{
	return (int32)lroundf(points * kTwipsPerPoint);
}


}	// namespace


status_t
document_to_rtf(const BDocument& document, BPositionIO& target)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();

	// The font and colour tables come first, so collect them.
	std::vector<BString> fonts;
	std::map<rgb_color, int32, color_less> colors;
	const character_attributes& defaults = document.DefaultAttributes();
	fonts.push_back(BString(defaults.family));
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			BParagraph* paragraph = document.ParagraphAt(s, b);
			if (paragraph == NULL)
				continue;
			for (int32 r = 0; r < paragraph->CountRuns(); r++) {
				const character_attributes& a
					= paragraph->RunAt(r)->Attributes();
				BString family(a.family[0] != '\0' ? a.family
					: defaults.family);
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
	}
	// Colour 0 is "auto"; the table starts at 1.
	int32 colorIndex = 1;
	for (std::map<rgb_color, int32, color_less>::iterator it = colors.begin();
			it != colors.end(); it++)
		it->second = colorIndex++;

	BString out("{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1\n{\\fonttbl");
	for (size_t f = 0; f < fonts.size(); f++) {
		out << "{\\f" << (int32)f << "\\fnil ";
		escape_info(out, fonts[f].String());
		out << ";}";
	}
	out << "}\n{\\colortbl;";
	for (std::map<rgb_color, int32, color_less>::iterator it = colors.begin();
			it != colors.end(); it++) {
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

	static const char* kAlignment[] = { "\\ql", "\\qc", "\\qr", "\\qj" };
	bool first = true;
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			BParagraph* paragraph = document.ParagraphAt(s, b);
			if (paragraph == NULL)
				continue;
			if (!first)
				out << "\\par\n";
			first = false;
			const paragraph_attributes& p = paragraph->Attributes();
			int32 alignment = p.alignment >= 0 && p.alignment <= 3
				? p.alignment : 0;
			out << "\\pard" << kAlignment[alignment];
			// A list item: its label as text and a tab, hanging at the
			// level's indent. RTF's own lists are not written.
			float leftIndent = p.left_indent;
			float firstIndent = p.first_line_indent;
			BString label;
			list_format levels[B_LIST_LEVELS];
			if (p.list != 0 && document.GetList(p.list, levels) == B_OK) {
				document_position position = { s, b, 0, B_BODY_FLOW, 0, 0 };
				document.GetListLabel(position, &label);
				const list_format& level = levels[p.list_level];
				leftIndent = p.left_indent + level.indent;
				firstIndent = -level.hanging;
			}
			if (leftIndent != 0)
				out << "\\li" << twips(leftIndent);
			if (p.right_indent != 0)
				out << "\\ri" << twips(p.right_indent);
			if (firstIndent != 0)
				out << "\\fi" << twips(firstIndent);
			if (p.space_before != 0)
				out << "\\sb" << twips(p.space_before);
			if (p.space_after != 0)
				out << "\\sa" << twips(p.space_after);
			if (p.line_spacing != 1.0f) {
				out << "\\sl" << (int32)lroundf(p.line_spacing * 240)
					<< "\\slmult1";
			}
			for (int32 r = 0; r < paragraph->CountRuns(); r++) {
				const BTextRun* run = paragraph->RunAt(r);
				const character_attributes& a = run->Attributes();
				// A field has no value outside the pages.
				if (a.field != B_FIELD_NONE)
					continue;
				BString family(a.family[0] != '\0' ? a.family
					: defaults.family);
				int32 font = 0;
				for (size_t f = 0; f < fonts.size(); f++) {
					if (fonts[f] == family)
						font = f;
				}
				float size = a.size > 0 ? a.size : defaults.size;
				out << "{\\f" << font << "\\fs" << (int32)lroundf(size * 2)
					<< "\\cf" << colors[a.color];
				if ((a.face & B_BOLD_FACE) != 0)
					out << "\\b";
				if ((a.face & B_ITALIC_FACE) != 0)
					out << "\\i";
				if ((a.face & B_UNDERSCORE_FACE) != 0)
					out << "\\ul";
				if ((a.face & B_STRIKEOUT_FACE) != 0)
					out << "\\strike";
				if (a.highlight.alpha != 0)
					out << "\\highlight" << colors[a.highlight];
				out << ' ';
				if (!label.IsEmpty()) {
					escape_text(out, label.String(), label.Length());
					out << "\\tab ";
					label.Truncate(0);
				}
				escape_text(out, run->Text(), run->Length());
				out << '}';
			}
		}
	}
	out << "\\par\n}\n";

	ssize_t written = target.Write(out.String(), out.Length());
	if (written < 0)
		return written;
	return written == out.Length() ? B_OK : B_IO_ERROR;
}
