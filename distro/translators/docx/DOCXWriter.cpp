/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Writes a Document Kit document as a Word document (ECMA-376 Part 1,
 * transitional, as Word writes it): paragraphs and runs, the document
 * defaults, paragraph and character styles under Word's names, lists in
 * numbering.xml, tabs, page and column breaks, PAGE and NUMPAGES fields,
 * tables, pictures, a section per section with its page, columns, header
 * and footer, and the title, author and language. Links, bookmarks,
 * references, notes, tables of contents, shapes and charts come in round
 * 4b; a link is written as its text.
 */


#include "DOCX.h"

#include <String.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>

#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <ctype.h>
#include <map>
#include <math.h>
#include <new>
#include <set>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <vector>

#include "miniz.h"
#include "pugixml.hpp"


using namespace BDocumentKit;


namespace {


static const char* kW
	= "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
static const char* kR
	= "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char* kWP
	= "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing";
static const char* kA = "http://schemas.openxmlformats.org/drawingml/2006/main";
static const char* kPic
	= "http://schemas.openxmlformats.org/drawingml/2006/picture";
static const char* kRelationshipBase
	= "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
static const char* kTypeBase
	= "application/vnd.openxmlformats-officedocument.wordprocessingml.";


// #pragma mark - values


static std::string
number(long value)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%ld", value);
	return buffer;
}


static std::string
twips(float points)
{
	return number(lroundf(points * 20));
}


static std::string
emu(float points)
{
	return number(lroundf(points * 12700));
}


static std::string
hex(const rgb_color& color)
{
	char buffer[8];
	snprintf(buffer, sizeof(buffer), "%02X%02X%02X", color.red, color.green,
		color.blue);
	return buffer;
}


static bool
same_color(const rgb_color& a, const rgb_color& b)
{
	if (a.alpha == 0 && b.alpha == 0)
		return true;
	return a.red == b.red && a.green == b.green && a.blue == b.blue
		&& a.alpha == b.alpha;
}


// The colours of w:highlight (ECMA-376 Part 1, 17.18.40); any other colour
// is written as shading.
static const struct {
	const char*	name;
	uint8		red;
	uint8		green;
	uint8		blue;
} kHighlights[] = {
	{ "yellow", 255, 255, 0 },
	{ "green", 0, 255, 0 },
	{ "cyan", 0, 255, 255 },
	{ "magenta", 255, 0, 255 },
	{ "blue", 0, 0, 255 },
	{ "red", 255, 0, 0 },
	{ "darkBlue", 0, 0, 128 },
	{ "darkCyan", 0, 128, 128 },
	{ "darkGreen", 0, 128, 0 },
	{ "darkMagenta", 128, 0, 128 },
	{ "darkRed", 128, 0, 0 },
	{ "darkYellow", 128, 128, 0 },
	{ "darkGray", 128, 128, 128 },
	{ "lightGray", 192, 192, 192 },
	{ "black", 0, 0, 0 },
	{ "white", 255, 255, 255 }
};


struct StringWriter : pugi::xml_writer {
	std::string	text;

	virtual void write(const void* data, size_t size)
	{
		text.append((const char*)data, size);
	}
};


static std::string
save(const pugi::xml_document& xml)
{
	StringWriter writer;
	xml.save(writer, "", pugi::format_raw,
		pugi::encoding_utf8);
	return writer.text;
}


static pugi::xml_node
start_part(pugi::xml_document& xml, const char* root)
{
	pugi::xml_node declaration = xml.append_child(pugi::node_declaration);
	declaration.append_attribute("version") = "1.0";
	declaration.append_attribute("encoding") = "UTF-8";
	declaration.append_attribute("standalone") = "yes";
	return xml.append_child(root);
}


static void
add_namespaces(pugi::xml_node root)
{
	root.append_attribute("xmlns:w") = kW;
	root.append_attribute("xmlns:r") = kR;
	root.append_attribute("xmlns:wp") = kWP;
	root.append_attribute("xmlns:a") = kA;
	root.append_attribute("xmlns:pic") = kPic;
}


static void
set_value(pugi::xml_node node, const char* name, const std::string& value)
{
	node.append_child(name).append_attribute("w:val") = value.c_str();
}


// #pragma mark - writer


struct Relationship {
	std::string				id;
	std::string				type;
	std::string				target;
};


typedef std::vector<Relationship> Relationships;


struct Part {
	std::string				name;		// "word/header1.xml"
	std::string				type;		// content type
	std::string				content;
	Relationships			relationships;
};


struct Media {
	std::string				name;		// "word/media/image1.png"
	std::string				data;
};


class Writer {
public:
								Writer(const BDocument& document);

			status_t			Write(BPositionIO& target);

private:
			std::string			_AddRelationship(const char* type,
									const std::string& target);
			void				_NameStyles();
			std::string			_StyleID(int32 id) const;
			int32				_NumberingID(int32 list);

			uint32				_RunMask(const character_attributes& a,
									bool styled) const;
			void				_RunProperties(pugi::xml_node parent,
									const character_attributes& a,
									uint32 mask, bool withStyle = true);
			void				_ParagraphProperties(pugi::xml_node pPr,
									const paragraph_attributes& a,
									uint32 mask, bool styled);
			void				_Text(pugi::xml_node paragraph,
									const character_attributes& a,
									uint32 mask, const char* text,
									int32 length);
			void				_Runs(pugi::xml_node paragraph,
									const BParagraph* source, bool styled);
			pugi::xml_node		_Paragraph(pugi::xml_node parent,
									const BParagraph* paragraph);
			void				_Flow(pugi::xml_node parent,
									const BFlow* flow);
			void				_Table(pugi::xml_node parent,
									const BTable* table);
			void				_Image(pugi::xml_node parent,
									const BImageBlock* image);
			void				_SectionProperties(pugi::xml_node sectPr,
									int32 index);
			std::string			_HeaderFooter(const BFlow* flow,
									bool header);

			std::string			_Document();
			std::string			_Styles();
			std::string			_Numbering();
			std::string			_Settings() const;
			std::string			_Core() const;
			std::string			_App() const;
			std::string			_ContentTypes() const;
			std::string			_Relationships(
									const Relationships& relationships)
									const;

			const BDocument&	fDocument;
			Relationships		fDocumentRelationships;
			Relationships*		fRelationships;
				// of the part being written
			std::map<int32, std::string> fStyleIDs;
			std::map<int32, std::string> fStyleNames;
			std::map<int32, int32> fNumbering;
				// document list -> w:numId
			std::vector<int32>	fLists;
				// in the order of their w:numId
			std::vector<Part>	fParts;
				// headers and footers
			std::vector<Media>	fMedia;
			std::vector<std::string> fHeaderIDs;
			std::vector<std::string> fFooterIDs;
				// per section, "" for none
			int32				fDrawingID;
			int32				fHeaderCount;
			int32				fFooterCount;
};


Writer::Writer(const BDocument& document)
	:
	fDocument(document),
	fRelationships(&fDocumentRelationships),
	fDrawingID(0),
	fHeaderCount(0),
	fFooterCount(0)
{
	_NameStyles();
}


std::string
Writer::_AddRelationship(const char* type, const std::string& target)
{
	Relationship relationship;
	relationship.id = "rId" + number((long)fRelationships->size() + 1);
	relationship.type = std::string(kRelationshipBase) + type;
	relationship.target = target;
	fRelationships->push_back(relationship);
	return relationship.id;
}


// Word's style IDs and names: "Heading 1" is "Heading1" and "heading 1",
// which Word knows as its own heading style.
void
Writer::_NameStyles()
{
	std::set<std::string> used;
	used.insert("Normal");
	used.insert("DefaultParagraphFont");
	used.insert("TableNormal");
	for (int32 i = 0; i < fDocument.CountStyles(); i++) {
		const BStyle* style = fDocument.StyleAt(i);
		const char* name = style->Name();
		std::string id;
		for (const char* c = name; *c != '\0'; c++) {
			if (isalnum((unsigned char)*c) && (unsigned char)*c < 0x80)
				id += *c;
		}
		if (id.empty())
			id = "Style" + number(style->ID());
		std::string unique = id;
		for (int32 n = 2; used.count(unique) != 0; n++)
			unique = id + number(n);
		used.insert(unique);
		fStyleIDs[style->ID()] = unique;

		std::string wordName = name;
		int level = 0;
		if (sscanf(name, "Heading %d", &level) == 1 && level >= 1 && level <= 9
			&& strlen(name) <= 10)
			wordName = "heading " + number(level);
		else if (strcmp(name, "Caption") == 0)
			wordName = "caption";
		else if (strcasecmp(name, "Normal") == 0)
			wordName = std::string(name) + " (R5)";
		fStyleNames[style->ID()] = wordName;
	}
}


std::string
Writer::_StyleID(int32 id) const
{
	std::map<int32, std::string>::const_iterator found = fStyleIDs.find(id);
	return found != fStyleIDs.end() ? found->second : std::string();
}


int32
Writer::_NumberingID(int32 list)
{
	std::map<int32, int32>::iterator found = fNumbering.find(list);
	if (found != fNumbering.end())
		return found->second;
	fLists.push_back(list);
	int32 id = (int32)fLists.size();
	fNumbering[list] = id;
	return id;
}


// #pragma mark - text


// In a paragraph with a style, or a run with one, only what was set by
// hand; elsewhere what differs from the document's defaults.
uint32
Writer::_RunMask(const character_attributes& a, bool styled) const
{
	if (styled || (a.style != 0 && !_StyleID(a.style).empty()))
		return a.direct & B_CHARACTER_ALL;
	const character_attributes& d = fDocument.DefaultAttributes();
	uint32 mask = 0;
	if (a.family[0] != '\0' && strcmp(a.family, d.family) != 0)
		mask |= B_CHARACTER_FAMILY;
	if ((a.face & B_BOLD_FACE) != (d.face & B_BOLD_FACE))
		mask |= B_CHARACTER_BOLD;
	if ((a.face & B_ITALIC_FACE) != (d.face & B_ITALIC_FACE))
		mask |= B_CHARACTER_ITALIC;
	if ((a.face & B_UNDERSCORE_FACE) != (d.face & B_UNDERSCORE_FACE))
		mask |= B_CHARACTER_UNDERLINE;
	if ((a.face & B_STRIKEOUT_FACE) != (d.face & B_STRIKEOUT_FACE))
		mask |= B_CHARACTER_STRIKEOUT;
	if (a.size != d.size)
		mask |= B_CHARACTER_SIZE;
	if (!same_color(a.color, d.color))
		mask |= B_CHARACTER_COLOR;
	if (!same_color(a.highlight, d.highlight))
		mask |= B_CHARACTER_HIGHLIGHT;
	if (strcmp(a.language, d.language) != 0 && a.language[0] != '\0')
		mask |= B_CHARACTER_LANGUAGE;
	return mask;
}


void
Writer::_RunProperties(pugi::xml_node parent, const character_attributes& a,
	uint32 mask, bool withStyle)
{
	pugi::xml_node rPr = parent.append_child("w:rPr");
	std::string style = withStyle && a.style != 0 ? _StyleID(a.style) : "";
	const BStyle* characterStyle = fDocument.FindStyle(a.style);
	if (!style.empty() && characterStyle != NULL
		&& characterStyle->Kind() == B_CHARACTER_STYLE_KIND)
		set_value(rPr, "w:rStyle", style);
	if ((mask & B_CHARACTER_FAMILY) != 0 && a.family[0] != '\0') {
		pugi::xml_node fonts = rPr.append_child("w:rFonts");
		fonts.append_attribute("w:ascii") = a.family;
		fonts.append_attribute("w:hAnsi") = a.family;
		fonts.append_attribute("w:cs") = a.family;
	}
	struct Face {
		const char*	name;
		uint32		mask;
		uint16		face;
	};
	static const Face kFaces[] = {
		{ "w:b", B_CHARACTER_BOLD, B_BOLD_FACE },
		{ "w:i", B_CHARACTER_ITALIC, B_ITALIC_FACE },
		{ "w:strike", B_CHARACTER_STRIKEOUT, B_STRIKEOUT_FACE }
	};
	for (size_t i = 0; i < sizeof(kFaces) / sizeof(kFaces[0]); i++) {
		if ((mask & kFaces[i].mask) == 0)
			continue;
		pugi::xml_node node = rPr.append_child(kFaces[i].name);
		if ((a.face & kFaces[i].face) == 0)
			node.append_attribute("w:val") = "0";
	}
	if ((mask & B_CHARACTER_COLOR) != 0)
		set_value(rPr, "w:color", hex(a.color));
	if ((mask & B_CHARACTER_SIZE) != 0 && a.size > 0) {
		std::string size = number(lroundf(a.size * 2));
		set_value(rPr, "w:sz", size);
		set_value(rPr, "w:szCs", size);
	}
	pugi::xml_node shading;
	if ((mask & B_CHARACTER_HIGHLIGHT) != 0) {
		const char* named = NULL;
		if (a.highlight.alpha == 0)
			named = "none";
		for (size_t i = 0; named == NULL
				&& i < sizeof(kHighlights) / sizeof(kHighlights[0]); i++) {
			if (a.highlight.red == kHighlights[i].red
				&& a.highlight.green == kHighlights[i].green
				&& a.highlight.blue == kHighlights[i].blue)
				named = kHighlights[i].name;
		}
		if (named != NULL)
			set_value(rPr, "w:highlight", named);
		else {
			// w:shd comes after w:u; kept for its place below.
			shading = rPr;
		}
	}
	if ((mask & B_CHARACTER_UNDERLINE) != 0) {
		set_value(rPr, "w:u", (a.face & B_UNDERSCORE_FACE) != 0 ? "single"
			: "none");
	}
	if (shading) {
		pugi::xml_node node = rPr.append_child("w:shd");
		node.append_attribute("w:val") = "clear";
		node.append_attribute("w:color") = "auto";
		node.append_attribute("w:fill") = hex(a.highlight).c_str();
	}
	if ((mask & B_CHARACTER_LANGUAGE) != 0 && a.language[0] != '\0')
		set_value(rPr, "w:lang", a.language);
	if (!rPr.first_child())
		parent.remove_child(rPr);
}


void
Writer::_ParagraphProperties(pugi::xml_node pPr, const paragraph_attributes& a,
	uint32 mask, bool styled)
{
	if ((mask & B_PARAGRAPH_FLAGS) != 0) {
		static const struct {
			const char*	name;
			uint32		flag;
		} kFlags[] = {
			{ "w:keepNext", B_KEEP_WITH_NEXT },
			{ "w:pageBreakBefore", B_PAGE_BREAK_BEFORE }
		};
		for (size_t i = 0; i < sizeof(kFlags) / sizeof(kFlags[0]); i++) {
			if ((a.flags & kFlags[i].flag) != 0)
				pPr.append_child(kFlags[i].name);
			else if (styled)
				set_value(pPr, kFlags[i].name, "0");
		}
	}
}


void
Writer::_Text(pugi::xml_node paragraph, const character_attributes& a,
	uint32 mask, const char* text, int32 length)
{
	pugi::xml_node run = paragraph.append_child("w:r");
	_RunProperties(run, a, mask);
	std::string pending;
	struct Flush {
		static void Text(pugi::xml_node run, std::string& pending)
		{
			if (pending.empty())
				return;
			pugi::xml_node t = run.append_child("w:t");
			t.append_attribute("xml:space") = "preserve";
			t.text() = pending.c_str();
			pending.clear();
		}
	};
	for (int32 i = 0; i < length; i++) {
		unsigned char c = (unsigned char)text[i];
		if (c == '\t') {
			Flush::Text(run, pending);
			run.append_child("w:tab");
		} else if (c == '\n' || (c == 0xe2 && i + 2 < length
				&& (unsigned char)text[i + 1] == 0x80
				&& (unsigned char)text[i + 2] == 0xa8)) {
			Flush::Text(run, pending);
			run.append_child("w:br");
			if (c != '\n')
				i += 2;
		} else if (c == 0xef && i + 2 < length
			&& (unsigned char)text[i + 1] == 0xbf
			&& (unsigned char)text[i + 2] == 0xbc) {
			// A U+FFFC that is no field holds nothing.
			i += 2;
		} else if (c < 0x20) {
			// Not allowed in XML 1.0.
		} else
			pending += (char)c;
	}
	Flush::Text(run, pending);
}


void
Writer::_Runs(pugi::xml_node paragraph, const BParagraph* source, bool styled)
{
	for (int32 r = 0; r < source->CountRuns(); r++) {
		const BTextRun* run = source->RunAt(r);
		if (run->Length() == 0)
			continue;
		const character_attributes& a = run->Attributes();
		uint32 mask = _RunMask(a, styled);
		if (a.field == B_FIELD_PAGE_NUMBER || a.field == B_FIELD_PAGE_COUNT) {
			pugi::xml_node field = paragraph.append_child("w:fldSimple");
			field.append_attribute("w:instr") = a.field == B_FIELD_PAGE_NUMBER
				? " PAGE \\* MERGEFORMAT " : " NUMPAGES \\* MERGEFORMAT ";
			pugi::xml_node result = field.append_child("w:r");
			_RunProperties(result, a, mask);
			result.append_child("w:t").text() = "1";
			continue;
		}
		if (a.field != B_FIELD_NONE)
			continue;
			// bookmarks, cross-references and notes: round 4b
		_Text(paragraph, a, mask, run->Text(), run->Length());
	}
}


pugi::xml_node
Writer::_Paragraph(pugi::xml_node parent, const BParagraph* paragraph)
{
	const paragraph_attributes& a = paragraph->Attributes();
	std::string style = a.style != 0 ? _StyleID(a.style) : "";
	const BStyle* paragraphStyle = fDocument.FindStyle(a.style);
	if (paragraphStyle == NULL
		|| paragraphStyle->Kind() != B_PARAGRAPH_STYLE_KIND)
		style.clear();
	bool styled = !style.empty();

	// With a style only what was set by hand; without, what differs from
	// the document's defaults (w:pPrDefault). In a list the list sets the
	// indents.
	uint32 mask;
	if (styled)
		mask = a.direct & (B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS);
	else {
		paragraph_attributes d;
		default_paragraph_attributes(&d);
		mask = 0;
		if (a.alignment != d.alignment)
			mask |= B_PARAGRAPH_ALIGNMENT;
		if (a.line_spacing != d.line_spacing)
			mask |= B_PARAGRAPH_LINE_SPACING;
		if (a.space_before != d.space_before)
			mask |= B_PARAGRAPH_SPACE_BEFORE;
		if (a.space_after != d.space_after)
			mask |= B_PARAGRAPH_SPACE_AFTER;
		if (a.left_indent != d.left_indent)
			mask |= B_PARAGRAPH_LEFT_INDENT;
		if (a.right_indent != d.right_indent)
			mask |= B_PARAGRAPH_RIGHT_INDENT;
		if (a.first_line_indent != d.first_line_indent)
			mask |= B_PARAGRAPH_FIRST_INDENT;
		if ((a.flags & (B_KEEP_WITH_NEXT | B_PAGE_BREAK_BEFORE)) != 0)
			mask |= B_PARAGRAPH_FLAGS;
	}
	if (a.list != 0)
		mask &= ~(B_PARAGRAPH_LEFT_INDENT | B_PARAGRAPH_FIRST_INDENT);

	pugi::xml_node p = parent.append_child("w:p");
	pugi::xml_node pPr = p.append_child("w:pPr");
	if (styled)
		set_value(pPr, "w:pStyle", style);
	_ParagraphProperties(pPr, a, mask & B_PARAGRAPH_FLAGS, styled);
	if (a.list != 0) {
		pugi::xml_node numbering = pPr.append_child("w:numPr");
		set_value(numbering, "w:ilvl", number(std::max<int32>(0,
			std::min<int32>(B_LIST_LEVELS - 1, a.list_level))));
		set_value(numbering, "w:numId", number(_NumberingID(a.list)));
	}
	if (paragraph->CountTabStops() > 0) {
		static const char* kKinds[] = { "left", "center", "right", "decimal" };
		pugi::xml_node tabs = pPr.append_child("w:tabs");
		for (int32 i = 0; i < paragraph->CountTabStops(); i++) {
			tab_stop stop = paragraph->TabStopAt(i);
			pugi::xml_node tab = tabs.append_child("w:tab");
			tab.append_attribute("w:val") = kKinds[stop.kind >= 0
				&& stop.kind <= 3 ? stop.kind : 0];
			tab.append_attribute("w:pos") = twips(stop.position).c_str();
		}
	}
	if ((mask & (B_PARAGRAPH_SPACE_BEFORE | B_PARAGRAPH_SPACE_AFTER
			| B_PARAGRAPH_LINE_SPACING)) != 0) {
		pugi::xml_node spacing = pPr.append_child("w:spacing");
		if ((mask & B_PARAGRAPH_SPACE_BEFORE) != 0)
			spacing.append_attribute("w:before") = twips(a.space_before).c_str();
		if ((mask & B_PARAGRAPH_SPACE_AFTER) != 0)
			spacing.append_attribute("w:after") = twips(a.space_after).c_str();
		if ((mask & B_PARAGRAPH_LINE_SPACING) != 0) {
			spacing.append_attribute("w:line")
				= number(lroundf(a.line_spacing * 240)).c_str();
			spacing.append_attribute("w:lineRule") = "auto";
		}
	}
	if ((mask & (B_PARAGRAPH_LEFT_INDENT | B_PARAGRAPH_RIGHT_INDENT
			| B_PARAGRAPH_FIRST_INDENT)) != 0) {
		pugi::xml_node indent = pPr.append_child("w:ind");
		if ((mask & B_PARAGRAPH_LEFT_INDENT) != 0)
			indent.append_attribute("w:left") = twips(a.left_indent).c_str();
		if ((mask & B_PARAGRAPH_RIGHT_INDENT) != 0)
			indent.append_attribute("w:right") = twips(a.right_indent).c_str();
		if ((mask & B_PARAGRAPH_FIRST_INDENT) != 0) {
			if (a.first_line_indent < 0) {
				indent.append_attribute("w:hanging")
					= twips(-a.first_line_indent).c_str();
			} else {
				indent.append_attribute("w:firstLine")
					= twips(a.first_line_indent).c_str();
			}
		}
	}
	if ((mask & B_PARAGRAPH_ALIGNMENT) != 0) {
		static const char* kAlignments[] = { "left", "center", "right", "both" };
		set_value(pPr, "w:jc", kAlignments[a.alignment >= 0
			&& a.alignment <= 3 ? a.alignment : 0]);
	}
	// The look of an empty paragraph is its mark's.
	if (paragraph->Length() == 0 && paragraph->CountRuns() > 0) {
		const character_attributes& run = paragraph->RunAt(0)->Attributes();
		_RunProperties(pPr, run, _RunMask(run, styled), false);
	}
	if (!pPr.first_child())
		p.remove_child(pPr);

	if ((a.flags & B_COLUMN_BREAK_BEFORE) != 0) {
		p.append_child("w:r").append_child("w:br")
			.append_attribute("w:type") = "column";
	}
	_Runs(p, paragraph, styled);
	return p;
}


// #pragma mark - blocks


void
Writer::_Flow(pugi::xml_node parent, const BFlow* flow)
{
	if (flow == NULL)
		return;
	bool lastWasTable = false;
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		const BBlock* block = flow->BlockAt(b);
		switch (block->Kind()) {
			case B_PARAGRAPH_BLOCK:
				_Paragraph(parent, static_cast<const BParagraph*>(block));
				lastWasTable = false;
				break;
			case B_TABLE_BLOCK:
				// Word joins two tables with nothing between them.
				if (lastWasTable)
					parent.append_child("w:p");
				_Table(parent, static_cast<const BTable*>(block));
				lastWasTable = true;
				break;
			case B_IMAGE_BLOCK:
			{
				const BImageBlock* image
					= static_cast<const BImageBlock*>(block);
				pugi::xml_node last = parent.last_child();
				_Image(parent, image);
				lastWasTable = false;
				// A floating picture goes into the paragraph after it, as
				// Word anchors it, so that no empty paragraph is left.
				pugi::xml_node own = last ? last.next_sibling()
					: parent.first_child();
				if (image->Format().wrap == B_IMAGE_WRAP_INLINE
					|| image->Caption()[0] != '\0' || !own
					|| b + 1 >= flow->CountBlocks()
					|| flow->BlockAt(b + 1)->Kind() != B_PARAGRAPH_BLOCK)
					break;
				pugi::xml_node next = _Paragraph(parent,
					static_cast<const BParagraph*>(flow->BlockAt(b + 1)));
				pugi::xml_node run = own.child("w:r");
				pugi::xml_node pPr = next.child("w:pPr");
				if (pPr)
					next.insert_move_after(run, pPr);
				else
					next.prepend_move(run);
				parent.remove_child(own);
				b++;
				break;
			}
			default:
				// Contents, shapes and charts: round 4b.
				break;
		}
	}
}


static void
add_border(pugi::xml_node borders, const char* side, const table_format& format)
{
	pugi::xml_node border = borders.append_child(side);
	border.append_attribute("w:val") = "single";
	border.append_attribute("w:sz") = number(std::max(2L,
		lroundf((format.border_width > 0 ? format.border_width : 0.5f) * 8)))
		.c_str();
	border.append_attribute("w:space") = "0";
	border.append_attribute("w:color") = hex(format.border_color).c_str();
}


void
Writer::_Table(pugi::xml_node parent, const BTable* table)
{
	const table_format& format = table->Format();
	int32 rows = table->CountRows();
	int32 columns = table->CountColumns();

	pugi::xml_node node = parent.append_child("w:tbl");
	pugi::xml_node properties = node.append_child("w:tblPr");
	pugi::xml_node width = properties.append_child("w:tblW");
	float total = 0;
	for (int32 c = 0; c < columns; c++)
		total += table->ColumnWidth(c);
	width.append_attribute("w:w") = twips(total).c_str();
	width.append_attribute("w:type") = "dxa";
	pugi::xml_node borders = properties.append_child("w:tblBorders");
	if (format.borders == B_TABLE_ALL_BORDERS) {
		static const char* kSides[] = { "w:top", "w:left", "w:bottom",
			"w:right", "w:insideH", "w:insideV" };
		for (int32 i = 0; i < 6; i++)
			add_border(borders, kSides[i], format);
	} else if (format.borders == B_TABLE_ROW_BORDERS)
		add_border(borders, "w:insideH", format);
	else
		properties.remove_child(borders);
	properties.append_child("w:tblLayout").append_attribute("w:type")
		= "fixed";
	pugi::xml_node margins = properties.append_child("w:tblCellMar");
	static const char* kMargins[] = { "w:top", "w:left", "w:bottom",
		"w:right" };
	for (int32 i = 0; i < 4; i++) {
		pugi::xml_node margin = margins.append_child(kMargins[i]);
		margin.append_attribute("w:w") = twips(format.cell_padding).c_str();
		margin.append_attribute("w:type") = "dxa";
	}

	pugi::xml_node grid = node.append_child("w:tblGrid");
	for (int32 c = 0; c < columns; c++) {
		grid.append_child("w:gridCol").append_attribute("w:w")
			= twips(table->ColumnWidth(c)).c_str();
	}

	for (int32 r = 0; r < rows; r++) {
		pugi::xml_node row = node.append_child("w:tr");
		if (r < format.header_rows)
			row.append_child("w:trPr").append_child("w:tblHeader");
		for (int32 c = 0; c < columns; c++) {
			// The cell whose span covers this place, if not this one.
			int32 originRow = r;
			int32 originColumn = c;
			bool covered = false;
			for (int32 rr = 0; rr <= r && !covered; rr++) {
				for (int32 cc = 0; cc <= c && !covered; cc++) {
					if (rr == r && cc == c)
						continue;
					const table_cell_format& other = table->CellFormat(rr, cc);
					if (rr + other.row_span > r
						&& cc + other.column_span > c) {
						covered = true;
						originRow = rr;
						originColumn = cc;
					}
				}
			}
			// A place under a cell of more rows is a cell that goes on;
			// the other covered places are in a cell's w:gridSpan.
			if (covered && (originColumn != c || originRow == r))
				continue;
			const table_cell_format& cellFormat
				= table->CellFormat(originRow, originColumn);
			int32 span = std::max<int32>(1, std::min(cellFormat.column_span,
				columns - c));

			pugi::xml_node cell = row.append_child("w:tc");
			pugi::xml_node cellProperties = cell.append_child("w:tcPr");
			float cellWidth = 0;
			for (int32 s = 0; s < span; s++)
				cellWidth += table->ColumnWidth(c + s);
			pugi::xml_node widthNode = cellProperties.append_child("w:tcW");
			widthNode.append_attribute("w:w") = twips(cellWidth).c_str();
			widthNode.append_attribute("w:type") = "dxa";
			if (span > 1)
				set_value(cellProperties, "w:gridSpan", number(span));
			if (covered)
				cellProperties.append_child("w:vMerge");
			else if (cellFormat.row_span > 1)
				set_value(cellProperties, "w:vMerge", "restart");

			rgb_color shading = make_color(0, 0, 0, 0);
			if ((cellFormat.flags & B_CELL_SHADED) != 0)
				shading = cellFormat.shading;
			else if (originRow < format.header_rows)
				shading = format.header_color;
			else if ((format.flags & B_TABLE_BANDED) != 0
				&& (originRow - format.header_rows) % 2 == 1)
				shading = format.band_color;
			if (shading.alpha != 0) {
				pugi::xml_node fill = cellProperties.append_child("w:shd");
				fill.append_attribute("w:val") = "clear";
				fill.append_attribute("w:color") = "auto";
				fill.append_attribute("w:fill") = hex(shading).c_str();
			}
			static const char* kVertical[] = { "top", "center", "bottom" };
			if (cellFormat.vertical_alignment > 0
				&& cellFormat.vertical_alignment <= 2) {
				set_value(cellProperties, "w:vAlign",
					kVertical[cellFormat.vertical_alignment]);
			}

			if (!covered)
				_Flow(cell, table->CellAt(r, c));
			// A cell ends with a paragraph.
			if (strcmp(cell.last_child().name(), "w:p") != 0)
				cell.append_child("w:p");
			c += span - 1;
		}
	}
}


static const char*
picture_extension(const char* mimeType)
{
	static const struct { const char* type; const char* extension; } kTypes[]
		= {
		{ "image/png", "png" },
		{ "image/jpeg", "jpeg" },
		{ "image/gif", "gif" },
		{ "image/bmp", "bmp" },
		{ "image/x-bmp", "bmp" },
		{ "image/tiff", "tiff" }
	};
	for (size_t i = 0; i < sizeof(kTypes) / sizeof(kTypes[0]); i++) {
		if (strcasecmp(mimeType, kTypes[i].type) == 0)
			return kTypes[i].extension;
	}
	return NULL;
}


// A picture in a format Word does not read (WebP, SVG and others) as PNG,
// through the Translation Kit.
static bool
convert_to_png(const void* data, size_t size, std::string& png)
{
	BTranslatorRoster* roster = BTranslatorRoster::Default();
	if (roster == NULL)
		return false;
	BMemoryIO source(data, size);
	BMallocIO bitmap;
	if (roster->Translate(&source, NULL, NULL, &bitmap, B_TRANSLATOR_BITMAP)
			!= B_OK)
		return false;
	bitmap.Seek(0, SEEK_SET);
	BMallocIO result;
	if (roster->Translate(&bitmap, NULL, NULL, &result, B_PNG_FORMAT) != B_OK
		|| result.BufferLength() == 0)
		return false;
	png.assign((const char*)result.Buffer(), result.BufferLength());
	return true;
}


void
Writer::_Image(pugi::xml_node parent, const BImageBlock* image)
{
	if (image->DataSize() == 0)
		return;
	const image_format& format = image->Format();
	Media media;
	const char* extension = picture_extension(image->MimeType());
	if (extension != NULL)
		media.data.assign((const char*)image->Data(), image->DataSize());
	else if (convert_to_png(image->Data(), image->DataSize(), media.data))
		extension = "png";
	else
		return;
	std::string file = "image" + number((long)fMedia.size() + 1) + "."
		+ extension;
	media.name = "word/media/" + file;
	fMedia.push_back(media);
	std::string relationship = _AddRelationship("image", "media/" + file);
	int32 drawingID = ++fDrawingID;

	// The picture sits in a paragraph of its own, aligned as it is.
	static const char* kAlignments[] = { "left", "center", "right", "both" };
	int32 alignment = format.alignment >= 0 && format.alignment <= 2
		? format.alignment : 0;
	pugi::xml_node p = parent.append_child("w:p");
	pugi::xml_node pPr = p.append_child("w:pPr");
	pugi::xml_node spacing = pPr.append_child("w:spacing");
	spacing.append_attribute("w:before") = "0";
	if (alignment != 0)
		set_value(pPr, "w:jc", kAlignments[alignment]);
	pugi::xml_node drawing = p.append_child("w:r").append_child("w:drawing");

	bool inlined = format.wrap == B_IMAGE_WRAP_INLINE;
	pugi::xml_node frame = drawing.append_child(inlined ? "wp:inline"
		: "wp:anchor");
	std::string cx = emu(format.width);
	std::string cy = emu(format.height);
	frame.append_attribute("distT") = "0";
	frame.append_attribute("distB") = "0";
	frame.append_attribute("distL") = inlined ? "0" : "114300";
	frame.append_attribute("distR") = inlined ? "0" : "114300";
	if (!inlined) {
		frame.append_attribute("simplePos") = "0";
		frame.append_attribute("relativeHeight")
			= number(251658240L + drawingID).c_str();
		frame.append_attribute("behindDoc") = "0";
		frame.append_attribute("locked") = "0";
		frame.append_attribute("layoutInCell") = "1";
		frame.append_attribute("allowOverlap") = "1";
		pugi::xml_node position = frame.append_child("wp:simplePos");
		position.append_attribute("x") = "0";
		position.append_attribute("y") = "0";
		pugi::xml_node horizontal = frame.append_child("wp:positionH");
		horizontal.append_attribute("relativeFrom") = "column";
		const char* align = "left";
		if (format.wrap == B_IMAGE_WRAP_SQUARE_RIGHT)
			align = "right";
		else if (format.wrap == B_IMAGE_WRAP_TOP_BOTTOM)
			align = alignment == 1 ? "center" : alignment == 2 ? "right"
				: "left";
		horizontal.append_child("wp:align").text() = align;
		pugi::xml_node vertical = frame.append_child("wp:positionV");
		vertical.append_attribute("relativeFrom") = "paragraph";
		vertical.append_child("wp:posOffset").text() = "0";
	}
	pugi::xml_node extent = frame.append_child("wp:extent");
	extent.append_attribute("cx") = cx.c_str();
	extent.append_attribute("cy") = cy.c_str();
	pugi::xml_node effect = frame.append_child("wp:effectExtent");
	effect.append_attribute("l") = "0";
	effect.append_attribute("t") = "0";
	effect.append_attribute("r") = "0";
	effect.append_attribute("b") = "0";
	if (!inlined) {
		if (format.wrap == B_IMAGE_WRAP_TOP_BOTTOM)
			frame.append_child("wp:wrapTopAndBottom");
		else {
			frame.append_child("wp:wrapSquare").append_attribute("wrapText")
				= "bothSides";
		}
	}
	pugi::xml_node properties = frame.append_child("wp:docPr");
	properties.append_attribute("id") = number(drawingID).c_str();
	properties.append_attribute("name")
		= ("Picture " + number(drawingID)).c_str();
	if (image->AltText()[0] != '\0')
		properties.append_attribute("descr") = image->AltText();
	frame.append_child("wp:cNvGraphicFramePr").append_child("a:graphicFrameLocks")
		.append_attribute("noChangeAspect") = "1";
	pugi::xml_node data = frame.append_child("a:graphic")
		.append_child("a:graphicData");
	data.append_attribute("uri")
		= "http://schemas.openxmlformats.org/drawingml/2006/picture";
	pugi::xml_node picture = data.append_child("pic:pic");
	pugi::xml_node names = picture.append_child("pic:nvPicPr");
	pugi::xml_node name = names.append_child("pic:cNvPr");
	name.append_attribute("id") = "0";
	name.append_attribute("name") = file.c_str();
	names.append_child("pic:cNvPicPr");
	pugi::xml_node fill = picture.append_child("pic:blipFill");
	fill.append_child("a:blip").append_attribute("r:embed")
		= relationship.c_str();
	fill.append_child("a:stretch").append_child("a:fillRect");
	pugi::xml_node shape = picture.append_child("pic:spPr");
	pugi::xml_node transform = shape.append_child("a:xfrm");
	pugi::xml_node offset = transform.append_child("a:off");
	offset.append_attribute("x") = "0";
	offset.append_attribute("y") = "0";
	pugi::xml_node size = transform.append_child("a:ext");
	size.append_attribute("cx") = cx.c_str();
	size.append_attribute("cy") = cy.c_str();
	pugi::xml_node geometry = shape.append_child("a:prstGeom");
	geometry.append_attribute("prst") = "rect";
	geometry.append_child("a:avLst");

	// The caption is the paragraph after it, in the Caption style.
	if (image->Caption()[0] != '\0') {
		const BStyle* caption = fDocument.FindStyle("Caption",
			B_PARAGRAPH_STYLE_KIND);
		pugi::xml_node c = parent.append_child("w:p");
		pugi::xml_node cPr = c.append_child("w:pPr");
		if (caption != NULL)
			set_value(cPr, "w:pStyle", _StyleID(caption->ID()));
		if (alignment != 0)
			set_value(cPr, "w:jc", kAlignments[alignment]);
		if (!cPr.first_child())
			c.remove_child(cPr);
		character_attributes text = fDocument.DefaultAttributes();
		_Text(c, text, 0, image->Caption(), strlen(image->Caption()));
	}
}


// #pragma mark - parts


std::string
Writer::_HeaderFooter(const BFlow* flow, bool header)
{
	Part part;
	int32 index = header ? ++fHeaderCount : ++fFooterCount;
	std::string file = std::string(header ? "header" : "footer")
		+ number(index) + ".xml";
	part.name = "word/" + file;
	part.type = std::string(kTypeBase) + (header ? "header+xml"
		: "footer+xml");

	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, header ? "w:hdr" : "w:ftr");
	add_namespaces(root);
	Relationships* outer = fRelationships;
	fRelationships = &part.relationships;
	_Flow(root, flow);
	fRelationships = outer;
	if (strcmp(root.last_child().name(), "w:p") != 0)
		root.append_child("w:p");
	part.content = save(xml);
	fParts.push_back(part);
	return _AddRelationship(header ? "header" : "footer", file);
}


void
Writer::_SectionProperties(pugi::xml_node sectPr, int32 index)
{
	const page_setup& page = fDocument.SectionAt(index)->PageSetup();
	if (!fHeaderIDs[index].empty()) {
		pugi::xml_node reference = sectPr.append_child("w:headerReference");
		reference.append_attribute("w:type") = "default";
		reference.append_attribute("r:id") = fHeaderIDs[index].c_str();
	}
	if (!fFooterIDs[index].empty()) {
		pugi::xml_node reference = sectPr.append_child("w:footerReference");
		reference.append_attribute("w:type") = "default";
		reference.append_attribute("r:id") = fFooterIDs[index].c_str();
	}
	pugi::xml_node size = sectPr.append_child("w:pgSz");
	size.append_attribute("w:w") = twips(page.width).c_str();
	size.append_attribute("w:h") = twips(page.height).c_str();
	if (page.orientation == B_PAGE_LANDSCAPE)
		size.append_attribute("w:orient") = "landscape";
	pugi::xml_node margins = sectPr.append_child("w:pgMar");
	margins.append_attribute("w:top") = twips(page.top_margin).c_str();
	margins.append_attribute("w:right") = twips(page.right_margin).c_str();
	margins.append_attribute("w:bottom") = twips(page.bottom_margin).c_str();
	margins.append_attribute("w:left") = twips(page.left_margin).c_str();
	margins.append_attribute("w:header") = twips(page.top_margin / 2).c_str();
	margins.append_attribute("w:footer")
		= twips(page.bottom_margin / 2).c_str();
	margins.append_attribute("w:gutter") = "0";
	if (page.first_page_number > 0) {
		sectPr.append_child("w:pgNumType").append_attribute("w:start")
			= number(page.first_page_number).c_str();
	}
	pugi::xml_node columns = sectPr.append_child("w:cols");
	columns.append_attribute("w:space") = twips(page.column_spacing > 0
		? page.column_spacing : 36).c_str();
	if (page.columns > 1)
		columns.append_attribute("w:num") = number(page.columns).c_str();
}


std::string
Writer::_Document()
{
	int32 sections = fDocument.CountSections();

	// The headers and footers first, for their relationship IDs. A section
	// without one after a section with one gets an empty one: in Word a
	// section without its own takes the one before.
	fHeaderIDs.assign(sections, std::string());
	fFooterIDs.assign(sections, std::string());
	std::string emptyHeader;
	std::string emptyFooter;
	bool hadHeader = false;
	bool hadFooter = false;
	for (int32 s = 0; s < sections; s++) {
		const BSection* section = fDocument.SectionAt(s);
		uint32 flags = section->PageSetup().flags;
		if ((flags & B_PAGE_HEADER) != 0) {
			fHeaderIDs[s] = _HeaderFooter(section->Flow(B_HEADER_FLOW), true);
			hadHeader = true;
		} else if (hadHeader) {
			if (emptyHeader.empty())
				emptyHeader = _HeaderFooter(NULL, true);
			fHeaderIDs[s] = emptyHeader;
		}
		if ((flags & B_PAGE_FOOTER) != 0) {
			fFooterIDs[s] = _HeaderFooter(section->Flow(B_FOOTER_FLOW), false);
			hadFooter = true;
		} else if (hadFooter) {
			if (emptyFooter.empty())
				emptyFooter = _HeaderFooter(NULL, false);
			fFooterIDs[s] = emptyFooter;
		}
	}

	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w:document");
	add_namespaces(root);
	pugi::xml_node body = root.append_child("w:body");
	for (int32 s = 0; s < sections; s++) {
		_Flow(body, fDocument.SectionAt(s)->Flow(B_BODY_FLOW));
		if (s == sections - 1) {
			_SectionProperties(body.append_child("w:sectPr"), s);
			break;
		}
		// The last paragraph of a section holds its w:sectPr.
		pugi::xml_node last = body.last_child();
		if (strcmp(last.name(), "w:p") != 0)
			last = body.append_child("w:p");
		pugi::xml_node pPr = last.child("w:pPr");
		if (!pPr)
			pPr = last.prepend_child("w:pPr");
		_SectionProperties(pPr.append_child("w:sectPr"), s);
	}
	if (sections == 0)
		body.append_child("w:p");
	return save(xml);
}


std::string
Writer::_Styles()
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w:styles");
	root.append_attribute("xmlns:w") = kW;

	// The document's defaults.
	pugi::xml_node defaults = root.append_child("w:docDefaults");
	character_attributes text = fDocument.DefaultAttributes();
	text.style = 0;
	_RunProperties(defaults.append_child("w:rPrDefault"), text,
		B_CHARACTER_FAMILY | B_CHARACTER_SIZE | B_CHARACTER_COLOR
			| (text.language[0] != '\0' ? B_CHARACTER_LANGUAGE : 0), false);
	if (!defaults.child("w:rPrDefault").first_child())
		defaults.child("w:rPrDefault").append_child("w:rPr");
	paragraph_attributes paragraph;
	default_paragraph_attributes(&paragraph);
	pugi::xml_node pPr = defaults.append_child("w:pPrDefault")
		.append_child("w:pPr");
	pugi::xml_node spacing = pPr.append_child("w:spacing");
	spacing.append_attribute("w:after") = twips(paragraph.space_after).c_str();
	spacing.append_attribute("w:line")
		= number(lroundf(paragraph.line_spacing * 240)).c_str();
	spacing.append_attribute("w:lineRule") = "auto";

	pugi::xml_node normal = root.append_child("w:style");
	normal.append_attribute("w:type") = "paragraph";
	normal.append_attribute("w:default") = "1";
	normal.append_attribute("w:styleId") = "Normal";
	set_value(normal, "w:name", "Normal");
	normal.append_child("w:qFormat");

	pugi::xml_node font = root.append_child("w:style");
	font.append_attribute("w:type") = "character";
	font.append_attribute("w:default") = "1";
	font.append_attribute("w:styleId") = "DefaultParagraphFont";
	set_value(font, "w:name", "Default Paragraph Font");
	set_value(font, "w:uiPriority", "1");
	font.append_child("w:semiHidden");
	font.append_child("w:unhideWhenUsed");

	pugi::xml_node table = root.append_child("w:style");
	table.append_attribute("w:type") = "table";
	table.append_attribute("w:default") = "1";
	table.append_attribute("w:styleId") = "TableNormal";
	set_value(table, "w:name", "Normal Table");
	set_value(table, "w:uiPriority", "99");
	table.append_child("w:semiHidden");
	table.append_child("w:unhideWhenUsed");
	pugi::xml_node tablePr = table.append_child("w:tblPr");
	pugi::xml_node indent = tablePr.append_child("w:tblInd");
	indent.append_attribute("w:w") = "0";
	indent.append_attribute("w:type") = "dxa";
	pugi::xml_node margins = tablePr.append_child("w:tblCellMar");
	static const struct { const char* side; const char* width; } kMargins[] = {
		{ "w:top", "0" }, { "w:left", "108" }, { "w:bottom", "0" },
		{ "w:right", "108" }
	};
	for (int32 i = 0; i < 4; i++) {
		pugi::xml_node margin = margins.append_child(kMargins[i].side);
		margin.append_attribute("w:w") = kMargins[i].width;
		margin.append_attribute("w:type") = "dxa";
	}

	for (int32 i = 0; i < fDocument.CountStyles(); i++) {
		const BStyle* source = fDocument.StyleAt(i);
		bool isParagraph = source->Kind() == B_PARAGRAPH_STYLE_KIND;
		if (!isParagraph && source->Kind() != B_CHARACTER_STYLE_KIND)
			continue;
		pugi::xml_node style = root.append_child("w:style");
		style.append_attribute("w:type") = isParagraph ? "paragraph"
			: "character";
		style.append_attribute("w:styleId") = _StyleID(source->ID()).c_str();
		set_value(style, "w:name", fStyleNames[source->ID()]);
		std::string basedOn = _StyleID(source->BasedOn());
		if (basedOn.empty())
			basedOn = isParagraph ? "Normal" : "DefaultParagraphFont";
		set_value(style, "w:basedOn", basedOn);
		std::string next = _StyleID(source->Next());
		if (isParagraph && !next.empty())
			set_value(style, "w:next", next);
		style.append_child("w:qFormat");

		if (isParagraph) {
			const paragraph_attributes& a = source->ParagraphAttributes();
			uint32 mask = source->ParagraphMask();
			pugi::xml_node properties = style.append_child("w:pPr");
			_ParagraphProperties(properties, a, mask & B_PARAGRAPH_FLAGS,
				true);
			if ((mask & (B_PARAGRAPH_SPACE_BEFORE | B_PARAGRAPH_SPACE_AFTER
					| B_PARAGRAPH_LINE_SPACING)) != 0) {
				pugi::xml_node s = properties.append_child("w:spacing");
				if ((mask & B_PARAGRAPH_SPACE_BEFORE) != 0)
					s.append_attribute("w:before") = twips(a.space_before).c_str();
				if ((mask & B_PARAGRAPH_SPACE_AFTER) != 0)
					s.append_attribute("w:after") = twips(a.space_after).c_str();
				if ((mask & B_PARAGRAPH_LINE_SPACING) != 0) {
					s.append_attribute("w:line")
						= number(lroundf(a.line_spacing * 240)).c_str();
					s.append_attribute("w:lineRule") = "auto";
				}
			}
			if ((mask & (B_PARAGRAPH_LEFT_INDENT | B_PARAGRAPH_RIGHT_INDENT
					| B_PARAGRAPH_FIRST_INDENT)) != 0) {
				pugi::xml_node ind = properties.append_child("w:ind");
				if ((mask & B_PARAGRAPH_LEFT_INDENT) != 0)
					ind.append_attribute("w:left") = twips(a.left_indent).c_str();
				if ((mask & B_PARAGRAPH_RIGHT_INDENT) != 0) {
					ind.append_attribute("w:right")
						= twips(a.right_indent).c_str();
				}
				if ((mask & B_PARAGRAPH_FIRST_INDENT) != 0) {
					if (a.first_line_indent < 0) {
						ind.append_attribute("w:hanging")
							= twips(-a.first_line_indent).c_str();
					} else {
						ind.append_attribute("w:firstLine")
							= twips(a.first_line_indent).c_str();
					}
				}
			}
			if ((mask & B_PARAGRAPH_ALIGNMENT) != 0) {
				static const char* kAlignments[] = { "left", "center",
					"right", "both" };
				set_value(properties, "w:jc", kAlignments[a.alignment >= 0
					&& a.alignment <= 3 ? a.alignment : 0]);
			}
			int level = 0;
			if (sscanf(source->Name(), "Heading %d", &level) == 1
				&& level >= 1 && level <= 9)
				set_value(properties, "w:outlineLvl", number(level - 1));
			if (!properties.first_child())
				style.remove_child(properties);
		}
		character_attributes characters = source->CharacterAttributes();
		characters.style = 0;
		_RunProperties(style, characters, source->CharacterMask()
			& B_CHARACTER_ALL, false);
	}
	return save(xml);
}


std::string
Writer::_Numbering()
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w:numbering");
	root.append_attribute("xmlns:w") = kW;
	static const char* kFormats[] = { "decimal", "lowerLetter", "upperLetter",
		"lowerRoman", "upperRoman" };
	for (size_t i = 0; i < fLists.size(); i++) {
		list_format levels[B_LIST_LEVELS];
		if (fDocument.GetList(fLists[i], levels) != B_OK)
			default_list_format(levels, B_BULLET_LIST);
		pugi::xml_node abstract = root.append_child("w:abstractNum");
		abstract.append_attribute("w:abstractNumId") = number((long)i).c_str();
		set_value(abstract, "w:multiLevelType", "hybridMultilevel");
		for (int32 l = 0; l < B_LIST_LEVELS; l++) {
			const list_format& format = levels[l];
			pugi::xml_node level = abstract.append_child("w:lvl");
			level.append_attribute("w:ilvl") = number(l).c_str();
			bool numbered = format.kind == B_NUMBERED_LIST;
			set_value(level, "w:start", number(numbered ? format.start : 1));
			set_value(level, "w:numFmt", numbered
				? kFormats[format.number_style >= 0
					&& format.number_style <= 4 ? format.number_style : 0]
				: "bullet");
			std::string text(format.text, strnlen(format.text,
				sizeof(format.text)));
			std::string label = numbered ? "%" + number(l + 1) + text : text;
			set_value(level, "w:lvlText", label);
			set_value(level, "w:lvlJc", "left");
			pugi::xml_node indent = level.append_child("w:pPr")
				.append_child("w:ind");
			indent.append_attribute("w:left") = twips(format.indent).c_str();
			indent.append_attribute("w:hanging") = twips(format.hanging).c_str();
		}
	}
	for (size_t i = 0; i < fLists.size(); i++) {
		pugi::xml_node num = root.append_child("w:num");
		num.append_attribute("w:numId") = number((long)i + 1).c_str();
		set_value(num, "w:abstractNumId", number((long)i));
	}
	return save(xml);
}


std::string
Writer::_Settings() const
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w:settings");
	root.append_attribute("xmlns:w") = kW;
	// Word 2013 and later, so Word does not open it in compatibility mode.
	pugi::xml_node setting = root.append_child("w:compat")
		.append_child("w:compatSetting");
	setting.append_attribute("w:name") = "compatibilityMode";
	setting.append_attribute("w:uri") = "http://schemas.microsoft.com/office/word";
	setting.append_attribute("w:val") = "15";
	return save(xml);
}


std::string
Writer::_Core() const
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "cp:coreProperties");
	root.append_attribute("xmlns:cp") = "http://schemas.openxmlformats.org/"
		"package/2006/metadata/core-properties";
	root.append_attribute("xmlns:dc") = "http://purl.org/dc/elements/1.1/";
	root.append_attribute("xmlns:dcterms") = "http://purl.org/dc/terms/";
	root.append_attribute("xmlns:xsi")
		= "http://www.w3.org/2001/XMLSchema-instance";
	if (fDocument.Title()[0] != '\0')
		root.append_child("dc:title").text() = fDocument.Title();
	if (fDocument.Author()[0] != '\0')
		root.append_child("dc:creator").text() = fDocument.Author();
	if (fDocument.Language()[0] != '\0')
		root.append_child("dc:language").text() = fDocument.Language();
	return save(xml);
}


std::string
Writer::_App() const
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "Properties");
	root.append_attribute("xmlns") = "http://schemas.openxmlformats.org/"
		"officeDocument/2006/extended-properties";
	root.append_child("Application").text() = "R5 Operating System";
	return save(xml);
}


std::string
Writer::_Relationships(const Relationships& relationships) const
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "Relationships");
	root.append_attribute("xmlns")
		= "http://schemas.openxmlformats.org/package/2006/relationships";
	for (size_t i = 0; i < relationships.size(); i++) {
		pugi::xml_node node = root.append_child("Relationship");
		node.append_attribute("Id") = relationships[i].id.c_str();
		node.append_attribute("Type") = relationships[i].type.c_str();
		node.append_attribute("Target") = relationships[i].target.c_str();
	}
	return save(xml);
}


std::string
Writer::_ContentTypes() const
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "Types");
	root.append_attribute("xmlns")
		= "http://schemas.openxmlformats.org/package/2006/content-types";
	struct Default {
		static void Add(pugi::xml_node root, const char* extension,
			const char* type)
		{
			pugi::xml_node node = root.append_child("Default");
			node.append_attribute("Extension") = extension;
			node.append_attribute("ContentType") = type;
		}
	};
	Default::Add(root, "rels",
		"application/vnd.openxmlformats-package.relationships+xml");
	Default::Add(root, "xml", "application/xml");
	static const struct { const char* extension; const char* type; } kImages[]
		= {
		{ "png", "image/png" },
		{ "jpeg", "image/jpeg" },
		{ "gif", "image/gif" },
		{ "bmp", "image/bmp" },
		{ "tiff", "image/tiff" }
	};
	for (size_t i = 0; i < sizeof(kImages) / sizeof(kImages[0]); i++) {
		bool used = false;
		std::string end = std::string(".") + kImages[i].extension;
		for (size_t m = 0; m < fMedia.size() && !used; m++) {
			const std::string& name = fMedia[m].name;
			used = name.size() > end.size()
				&& name.compare(name.size() - end.size(), end.size(), end) == 0;
		}
		if (used)
			Default::Add(root, kImages[i].extension, kImages[i].type);
	}

	struct Override {
		static void Add(pugi::xml_node root, const std::string& part,
			const std::string& type)
		{
			pugi::xml_node node = root.append_child("Override");
			node.append_attribute("PartName") = ("/" + part).c_str();
			node.append_attribute("ContentType") = type.c_str();
		}
	};
	std::string base = kTypeBase;
	Override::Add(root, "word/document.xml", base + "document.main+xml");
	Override::Add(root, "word/styles.xml", base + "styles+xml");
	Override::Add(root, "word/settings.xml", base + "settings+xml");
	if (!fLists.empty())
		Override::Add(root, "word/numbering.xml", base + "numbering+xml");
	for (size_t i = 0; i < fParts.size(); i++)
		Override::Add(root, fParts[i].name, fParts[i].type);
	Override::Add(root, "docProps/core.xml",
		"application/vnd.openxmlformats-package.core-properties+xml");
	Override::Add(root, "docProps/app.xml",
		"application/vnd.openxmlformats-officedocument.extended-properties+xml");
	return save(xml);
}


status_t
Writer::Write(BPositionIO& target)
{
	// The body first: it collects the lists, pictures, headers and footers
	// the other parts name.
	std::string document;
	std::string styles;
	std::string numbering;
	try {
		document = _Document();
		styles = _Styles();
		numbering = _Numbering();
	} catch (...) {
		return B_NO_MEMORY;
	}
	fRelationships = &fDocumentRelationships;
	_AddRelationship("styles", "styles.xml");
	_AddRelationship("settings", "settings.xml");
	if (!fLists.empty())
		_AddRelationship("numbering", "numbering.xml");

	Relationships package;
	fRelationships = &package;
	_AddRelationship("officeDocument", "word/document.xml");
	_AddRelationship("extended-properties", "docProps/app.xml");
	fRelationships = &fDocumentRelationships;
	Relationship core;
	core.id = "rId3";
	core.type = "http://schemas.openxmlformats.org/package/2006/"
		"relationships/metadata/core-properties";
	core.target = "docProps/core.xml";
	package.push_back(core);
	std::string packageRelationships = _Relationships(package);

	struct Entry {
		std::string		name;
		std::string		data;
		bool			compress;
	};
	std::vector<Entry> entries;
	Entry entry;
	entry.compress = true;
	entry.name = "[Content_Types].xml";
	entry.data = _ContentTypes();
	entries.push_back(entry);
	entry.name = "_rels/.rels";
	entry.data = packageRelationships;
	entries.push_back(entry);
	entry.name = "docProps/core.xml";
	entry.data = _Core();
	entries.push_back(entry);
	entry.name = "docProps/app.xml";
	entry.data = _App();
	entries.push_back(entry);
	entry.name = "word/document.xml";
	entry.data = document;
	entries.push_back(entry);
	entry.name = "word/_rels/document.xml.rels";
	entry.data = _Relationships(fDocumentRelationships);
	entries.push_back(entry);
	entry.name = "word/styles.xml";
	entry.data = styles;
	entries.push_back(entry);
	entry.name = "word/settings.xml";
	entry.data = _Settings();
	entries.push_back(entry);
	if (!fLists.empty()) {
		entry.name = "word/numbering.xml";
		entry.data = numbering;
		entries.push_back(entry);
	}
	for (size_t i = 0; i < fParts.size(); i++) {
		entry.name = fParts[i].name;
		entry.data = fParts[i].content;
		entries.push_back(entry);
		if (!fParts[i].relationships.empty()) {
			std::string file = fParts[i].name.substr(5);
			entry.name = "word/_rels/" + file + ".rels";
			entry.data = _Relationships(fParts[i].relationships);
			entries.push_back(entry);
		}
	}

	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	if (!mz_zip_writer_init_heap(&zip, 0, 64 * 1024))
		return B_NO_MEMORY;
	bool ok = true;
	for (size_t i = 0; ok && i < entries.size(); i++) {
		ok = mz_zip_writer_add_mem(&zip, entries[i].name.c_str(),
			entries[i].data.data(), entries[i].data.size(),
			MZ_DEFAULT_COMPRESSION);
	}
	// Pictures are mostly compressed already, so the fastest level. Not
	// stored: miniz writes a stored entry with a data descriptor and
	// version 0, and Word calls such a package damaged.
	for (size_t i = 0; ok && i < fMedia.size(); i++) {
		ok = mz_zip_writer_add_mem(&zip, fMedia[i].name.c_str(),
			fMedia[i].data.data(), fMedia[i].data.size(), MZ_BEST_SPEED);
	}
	void* archive = NULL;
	size_t size = 0;
	if (ok)
		ok = mz_zip_writer_finalize_heap_archive(&zip, &archive, &size);
	mz_zip_writer_end(&zip);
	if (!ok) {
		mz_free(archive);
		return B_ERROR;
	}
	ssize_t written = target.Write(archive, size);
	mz_free(archive);
	if (written < 0)
		return written;
	return (size_t)written == size ? B_OK : B_IO_ERROR;
}


}	// namespace


status_t
document_to_docx(const BDocument& document, BPositionIO& target)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Writer writer(document);
	return writer.Write(target);
}
