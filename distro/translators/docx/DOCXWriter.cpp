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
 * references, notes, tables of contents, shapes and charts are written
 * too. Tracked changes and comments are left out.
 */


#include "DOCX.h"

#include <String.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <UnicodeChar.h>

#include <document/ChartBlock.h>
#include <document/ContentsBlock.h>
#include <document/Equation.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/ShapeBlock.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <algorithm>
#include <ctype.h>
#include <map>
#include <time.h>
#include <math.h>
#include <new>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <vector>

#include "Measure.h"
#include "ZipName.h"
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
static const char* kWPS
	= "http://schemas.microsoft.com/office/word/2010/wordprocessingShape";
static const char* kC = "http://schemas.openxmlformats.org/drawingml/2006/chart";
static const char* kM
	= "http://schemas.openxmlformats.org/officeDocument/2006/math";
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
	return number(round_measure(points * 20));
}


static std::string
emu(float points)
{
	return number(round_measure(points * 12700));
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
		text.append(reinterpret_cast<const char*>(data), size);
	}
};


static std::string
save(const pugi::xml_document& xml)
{
	StringWriter writer;
	// No control characters: XML 1.0 has no form of them, and Word refuses
	// the file.
	xml.save(writer, "", pugi::format_raw | pugi::format_skip_control_chars,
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
	root.append_attribute("xmlns:wps") = kWPS;
	root.append_attribute("xmlns:m") = kM;
}


static void
set_value(pugi::xml_node node, const char* name, const std::string& value)
{
	node.append_child(name).append_attribute("w:val") = value.c_str();
}


static std::string
lower_case(const char* text)
{
	std::string lower = text;
	for (size_t i = 0; i < lower.size(); i++)
		lower[i] = tolower(static_cast<unsigned char>(lower[i]));
	return lower;
}


static bool
ends_with(const std::string& text, const char* end)
{
	size_t length = strlen(end);
	return text.size() >= length
		&& text.compare(text.size() - length, length, end) == 0;
}


//! A package path as a part in "word/" names it.
static std::string
from_word_folder(const std::string& path)
{
	if (path.compare(0, 5, "word/") == 0)
		return path.substr(5);
	return "../" + path;
}


// #pragma mark - writer


struct Relationship {
	std::string				id;
	std::string				type;
	std::string				target;
	bool					external;	// a web address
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

			// The page numbers Writan laid out (R5_DOCUMENT_PAGES_*).
			void				SetPages(const BMessage* pages);
			status_t			Write(BPositionIO& target);

private:
			std::string			_AddRelationship(const char* type,
									const std::string& target,
									bool external = false);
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
			void				_TextRun(pugi::xml_node paragraph,
									const character_attributes& a,
									uint32 mask, const char* text,
									int32 length, const char* rtl);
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

			// Round 4b.
			std::string			_BookmarkName(int32 id);
			void				_Reference(pugi::xml_node paragraph,
									const character_attributes& a,
									uint32 mask);
			void				_Note(pugi::xml_node paragraph,
									const character_attributes& a,
									uint32 mask);
			void				_Contents(pugi::xml_node parent,
									const BContentsBlock* contents);
			pugi::xml_node		_Inline(pugi::xml_node parent,
									int32 alignment, float width,
									float height, const char* alt,
									const char* name, const char* uri);
			void				_Shape(pugi::xml_node parent,
									const BShapeBlock* shape);
			void				_Chart(pugi::xml_node parent,
									const BChartBlock* chart);
			std::string			_Notes(int32 kind);

			// Round 6: tracked changes and comments.
			void				_ParagraphLook(pugi::xml_node pPr,
									const BParagraph* paragraph,
									const paragraph_attributes& a);
			void				_Revision(pugi::xml_node node, int32 change);
			pugi::xml_node		_ChangeWrapper(pugi::xml_node parent,
									int32 change);
			void				_FormatChanges(pugi::xml_node into,
									pugi::xml_node last,
									const character_attributes& a,
									bool styled);
			void				_FormatChange(pugi::xml_node run,
									const character_attributes& a,
									bool styled);
			void				_CommentMark(pugi::xml_node paragraph,
									const character_attributes& a);
			std::string			_CommentID(int32 id);
			std::string			_Comments();
			std::string			_CommentsExtended();

			// What Writan keeps as read, and the watermark.
			std::string			_FreeName(const char* folder,
									const char* stem, int32& counter,
									const char* extension) const;
			bool				_KeptMarkup(pugi::xml_node parent,
									int32 id);
			bool				_KeptPart(const char* reference,
									std::string* path,
									std::string* data) const;
			void				_KeptRelationships(char owner);
			void				_Watermark(pugi::xml_node root);

			std::string			_Document();
			std::string			_Styles();
			std::string			_Numbering();
			std::string			_Settings() const;
			std::string			_MergedSettings(
									const pugi::xml_document& generated)
									const;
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
			std::vector<std::string> fHeaderFirstIDs;
			std::vector<std::string> fFooterFirstIDs;
			std::vector<std::string> fHeaderEvenIDs;
			std::vector<std::string> fFooterEvenIDs;
				// per section, "" for none
			int32				fDrawingID;
			int32				fHeaderCount;
			int32				fFooterCount;
			std::map<int32, std::string> fBookmarkNames;
			std::set<std::string> fUsedBookmarkNames;
			int32				fBookmarkID;
			pugi::xml_document	fNotesXML[2];
				// footnotes.xml and endnotes.xml
			Relationships		fNoteRelationships[2];
			int32				fNoteCounts[2];
			bool				fNoNotes;
				// in a header, footer, note or text box
			int32				fChartCount;
			bool				fHasContents;
			std::map<std::pair<int32, int32>, int32> fHeadingPages;
				// section, block -> the page number shown there
			std::map<int32, int32> fBookmarkPages;
			int32				fRevisionID;
			std::map<int32, std::string> fCommentIDs;
				// document comment -> w:id
			std::vector<int32>	fCommentOrder;
			std::set<std::string> fKeptNames;
				// lower case; the writer's own parts take other names
			std::vector<std::pair<std::string, std::string> > fKeptTypes;
				// kept part -> content type
			int32				fMediaCount;
			int32				fWatermarkCount;
			bool				fRightToLeft;
				// the paragraph being written runs right to left
};


Writer::Writer(const BDocument& document)
	:
	fDocument(document),
	fRelationships(&fDocumentRelationships),
	fDrawingID(0),
	fHeaderCount(0),
	fFooterCount(0),
	fBookmarkID(0),
	fNoNotes(false),
	fChartCount(0),
	fHasContents(false),
	fRevisionID(1),
	fMediaCount(0),
	fWatermarkCount(0),
	fRightToLeft(false)
{
	fNoteCounts[0] = fNoteCounts[1] = 0;
	for (int32 i = 0; i < fDocument.CountKeptParts(); i++) {
		BString format;
		BString path;
		if (fDocument.GetKeptPart(i, &format, &path, NULL, NULL, NULL, NULL)
				== B_OK && format == "docx")
			fKeptNames.insert(lower_case(path.String()));
	}
	_NameStyles();
}


std::string
Writer::_AddRelationship(const char* type, const std::string& target,
	bool external)
{
	Relationship relationship;
	relationship.id = "rId" + number(static_cast<long>(fRelationships->size()) + 1);
	relationship.type = std::string(kRelationshipBase) + type;
	relationship.target = target;
	relationship.external = external;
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
	int32 id = static_cast<int32>(fLists.size());
	fNumbering[list] = id;
	return id;
}


// #pragma mark - text


// In a paragraph with a style, or a run with one, only what was set by
// hand; elsewhere what differs from the document's defaults.
uint32
Writer::_RunMask(const character_attributes& a, bool styled) const
{
	if (styled || (a.style != 0 && !_StyleID(a.style).empty())) {
		return a.direct & (B_CHARACTER_ALL | B_CHARACTER_FLAGS
			| B_CHARACTER_SPACING | B_CHARACTER_POSITION);
	}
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
	if ((a.flags & (B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS | B_CHAR_ALL_CAPS))
			!= (d.flags & (B_CHAR_HIDDEN | B_CHAR_SMALL_CAPS
				| B_CHAR_ALL_CAPS)))
		mask |= B_CHARACTER_FLAGS;
	if (a.spacing != d.spacing)
		mask |= B_CHARACTER_SPACING;
	if (a.position != d.position)
		mask |= B_CHARACTER_POSITION;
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
	// In the order of CT_RPr (ECMA-376 Part 1, 17.3.2.28): Word does not
	// read an element that is out of place.
	struct Face {
		const char*	name;
		uint32		mask;
		uint16		face;
	};
	static const Face kFaces[] = {
		{ "w:b", B_CHARACTER_BOLD, B_BOLD_FACE },
		{ "w:i", B_CHARACTER_ITALIC, B_ITALIC_FACE }
	};
	for (size_t i = 0; i < sizeof(kFaces) / sizeof(kFaces[0]); i++) {
		if ((mask & kFaces[i].mask) == 0)
			continue;
		pugi::xml_node node = rPr.append_child(kFaces[i].name);
		if ((a.face & kFaces[i].face) == 0)
			node.append_attribute("w:val") = "0";
	}
	// Review 4.19: a flag set on the text and off: off says w:val="0" when
	// a style could have turned it on, as _ParagraphProperties() does.
	auto flag = [&](const char* name, uint32 bit) {
		if ((a.flags & bit) != 0)
			rPr.append_child(name);
		else if (withStyle)
			rPr.append_child(name).append_attribute("w:val") = "0";
	};
	if ((mask & B_CHARACTER_FLAGS) != 0) {
		flag("w:caps", B_CHAR_ALL_CAPS);
		flag("w:smallCaps", B_CHAR_SMALL_CAPS);
	}
	if ((mask & B_CHARACTER_STRIKEOUT) != 0) {
		pugi::xml_node node = rPr.append_child("w:strike");
		if ((a.face & B_STRIKEOUT_FACE) == 0)
			node.append_attribute("w:val") = "0";
	}
	if ((mask & B_CHARACTER_FLAGS) != 0)
		flag("w:vanish", B_CHAR_HIDDEN);
	if ((mask & B_CHARACTER_COLOR) != 0)
		set_value(rPr, "w:color", hex(a.color));
	if ((mask & B_CHARACTER_SPACING) != 0)
		set_value(rPr, "w:spacing", twips(a.spacing));
	if ((mask & B_CHARACTER_POSITION) != 0)
		set_value(rPr, "w:position", number(round_measure(a.position * 2)));
	if ((mask & B_CHARACTER_SIZE) != 0 && a.size > 0) {
		std::string size = number(round_measure(a.size * 2));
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


// w:pBdr and w:shd of a paragraph or a paragraph style (review 1.10).
static void
paragraph_box(pugi::xml_node pPr, const paragraph_attributes& a, uint32 mask)
{
	if ((mask & B_PARAGRAPH_BORDER) != 0 && a.border != 0) {
		pugi::xml_node borders = pPr.append_child("w:pBdr");
		static const struct {
			const char*	name;
			uint32		bit;
		} kSides[] = {
			{ "w:top", B_BORDER_TOP },
			{ "w:left", B_BORDER_LEFT },
			{ "w:bottom", B_BORDER_BOTTOM },
			{ "w:right", B_BORDER_RIGHT }
		};
		std::string width = number(std::max<int32>(2,
			static_cast<int32>(round_measure((a.border_width > 0 ? a.border_width : 0.5f) * 8))));
		rgb_color ink = a.border_color.alpha != 0
			? a.border_color : make_color(0, 0, 0, 255);
		for (size_t i = 0; i < sizeof(kSides) / sizeof(kSides[0]); i++) {
			if ((a.border & kSides[i].bit) == 0)
				continue;
			pugi::xml_node side = borders.append_child(kSides[i].name);
			side.append_attribute("w:val") = "single";
			side.append_attribute("w:sz") = width.c_str();
			side.append_attribute("w:space") = "1";
			side.append_attribute("w:color") = hex(ink).c_str();
		}
	}
	if ((mask & B_PARAGRAPH_SHADING) != 0 && a.shading.alpha != 0) {
		pugi::xml_node shade = pPr.append_child("w:shd");
		shade.append_attribute("w:val") = "clear";
		shade.append_attribute("w:color") = "auto";
		shade.append_attribute("w:fill") = hex(a.shading).c_str();
	}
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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/wordmodel/src/bidi.rs (is_rtl_script) and
// crates/docx/src/write/bidi.rs: Word orders the letters of a run by its
// w:rtl, so right-to-left text goes in runs of its own that say so, with
// the language Word expects for its script.
static bool
is_rtl_script(uint32 c)
{
	return (c >= 0x0590 && c <= 0x08ff) || (c >= 0xfb1d && c <= 0xfdff)
		|| (c >= 0xfe70 && c <= 0xfeff) || (c >= 0x10800 && c <= 0x10fff)
		|| (c >= 0x1e800 && c <= 0x1efff);
}


static const char*
rtl_language(uint32 c)
{
	if ((c >= 0x0590 && c <= 0x05ff) || (c >= 0xfb1d && c <= 0xfb4f))
		return "he-IL";
	if ((c >= 0x0600 && c <= 0x06ff) || (c >= 0x0750 && c <= 0x077f)
		|| (c >= 0x0870 && c <= 0x08ff) || (c >= 0xfb50 && c <= 0xfdff)
		|| (c >= 0xfe70 && c <= 0xfeff))
		return "ar-SA";
	if (c >= 0x0700 && c <= 0x074f)
		return "syr-SY";
	if (c >= 0x0780 && c <= 0x07bf)
		return "dv-MV";
	return NULL;
}
// SPDX-SnippetEnd


//!	The character at text[i] and its size in bytes. BUnicodeChar decodes
//!	it; a sequence cut off by the end of the run is one byte, so the decoder
//!	never reads past length.
static int32
utf8_next(const char* text, int32 length, int32 i, uint32* c)
{
	unsigned char b = static_cast<unsigned char>(text[i]);
	int32 size = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
	if (size == 1 || i + size > length) {
		*c = b;
		return 1;
	}
	const char* start = text + i;
	const char* next = start;
	*c = BUnicodeChar::FromUTF8(&next);
	return next > start ? static_cast<int32>(next - start) : 1;
}


/*!	A run of text. In a paragraph with right-to-left letters, the
	right-to-left pieces are runs of their own with w:rtl; a letter of
	neither direction (a space, a digit, a full stop) goes with the letters
	on both sides of it when they agree, else with the paragraph.
*/
void
Writer::_Text(pugi::xml_node paragraph, const character_attributes& a,
	uint32 mask, const char* text, int32 length)
{
	bool any = false;
	for (int32 i = 0; i < length && !any;) {
		uint32 c;
		i += utf8_next(text, length, i, &c);
		any = is_rtl_script(c);
	}
	if (!any) {
		_TextRun(paragraph, a, mask, text, length, NULL);
		return;
	}
	// 1 right to left, 0 left to right, -1 neither.
	std::vector<int32> starts;
	std::vector<int8> kinds;
	std::vector<uint32> characters;
	for (int32 i = 0; i < length;) {
		uint32 c;
		starts.push_back(i);
		i += utf8_next(text, length, i, &c);
		characters.push_back(c);
		bool letter = c >= 0x80 || isalpha(static_cast<int>(c));
		kinds.push_back(is_rtl_script(c) ? 1 : letter && c != 0xa0
			&& c != 0x2028 && c != 0xfffc && !(c >= 0x2000 && c <= 0x206f)
			? 0 : -1);
	}
	size_t count = kinds.size();
	std::vector<int8> resolved(kinds);
	int8 base = fRightToLeft ? 1 : 0;
	for (size_t i = 0; i < count; i++) {
		if (kinds[i] >= 0)
			continue;
		int8 before = -1;
		for (size_t k = i; k > 0 && before < 0; k--)
			before = kinds[k - 1];
		int8 after = -1;
		for (size_t k = i + 1; k < count && after < 0; k++)
			after = kinds[k];
		resolved[i] = before >= 0 && before == after ? before : base;
	}
	size_t first = 0;
	while (first < count) {
		size_t end = first + 1;
		while (end < count && resolved[end] == resolved[first])
			end++;
		int32 from = starts[first];
		int32 to = end < count ? starts[end] : length;
		const char* language = NULL;
		if (resolved[first] == 1) {
			for (size_t k = first; k < end && language == NULL; k++)
				language = rtl_language(characters[k]);
			if (language == NULL)
				language = "";
		}
		_TextRun(paragraph, a, mask, text + from, to - from, language);
		first = end;
	}
}


//! One w:r; `rtl` is NULL for left to right, else the language of its
//! right-to-left letters ("" for none known).
void
Writer::_TextRun(pugi::xml_node paragraph, const character_attributes& a,
	uint32 mask, const char* text, int32 length, const char* rtl)
{
	pugi::xml_node run = paragraph.append_child("w:r");
	_RunProperties(run, a, mask);
	if (rtl != NULL) {
		pugi::xml_node rPr = run.child("w:rPr");
		if (!rPr)
			rPr = run.prepend_child("w:rPr");
		pugi::xml_node language = rPr.child("w:lang");
		if (language)
			rPr.insert_child_before("w:rtl", language);
		else
			rPr.append_child("w:rtl");
		if (rtl[0] != '\0') {
			if (!language)
				language = rPr.append_child("w:lang");
			language.append_attribute("w:bidi") = rtl;
		}
	}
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
		unsigned char c = static_cast<unsigned char>(text[i]);
		if (c == '\t') {
			Flush::Text(run, pending);
			run.append_child("w:tab");
		} else if (c == '\n' || (c == 0xe2 && i + 2 < length
				&& static_cast<unsigned char>(text[i + 1]) == 0x80
				&& static_cast<unsigned char>(text[i + 2]) == 0xa8)) {
			Flush::Text(run, pending);
			run.append_child("w:br");
			if (c != '\n')
				i += 2;
		} else if (c == 0xef && i + 2 < length
			&& static_cast<unsigned char>(text[i + 1]) == 0xbf
			&& static_cast<unsigned char>(text[i + 2]) == 0xbc) {
			// A U+FFFC that is no field holds nothing.
			i += 2;
		} else if (c < 0x20) {
			// Not allowed in XML 1.0.
		} else
			pending += static_cast<char>(c);
	}
	Flush::Text(run, pending);
}


void
Writer::_Runs(pugi::xml_node outer, const BParagraph* source, bool styled)
{
	// A bookmark is a place in Writan. In Word it runs to the end of its
	// paragraph, so a REF field that Word updates shows that text.
	std::vector<std::string> openBookmarks;
	// A content control kept as read holds the runs up to its end.
	pugi::xml_node paragraph = outer;
	int32 control = 0;
	for (int32 r = 0; r < source->CountRuns(); r++) {
		const BTextRun* run = source->RunAt(r);
		if (run->Length() == 0)
			continue;
		const character_attributes& a = run->Attributes();
		uint32 mask = _RunMask(a, styled);
		if (a.field == B_FIELD_EQUATION) {
			// Round 8: Office Math, as read until it changed.
			pugi::xml_node into = _ChangeWrapper(paragraph, a.change);
			BEquation equation;
			BString markup;
			pugi::xml_document xml;
			if (fDocument.GetEquation(a.field_target, &equation) == B_OK
				&& equation.GetText(&markup, B_EQUATION_OFFICE_MATH) == B_OK
				&& xml.load_buffer(markup.String(), markup.Length(),
					pugi::parse_default | pugi::parse_ws_pcdata,
					pugi::encoding_utf8)
				&& xml.document_element())
				into.append_copy(xml.document_element());
			continue;
		}
		if (a.field == B_FIELD_KEPT) {
			pugi::xml_node into = _ChangeWrapper(paragraph, a.change);
			BString text;
			if (!_KeptMarkup(into, a.field_target)
				&& fDocument.GetKept(a.field_target, &text, NULL) == B_OK
				&& text.Length() > 0)
				_Text(into, a, mask, text.String(), text.Length());
			continue;
		}
		if (a.field == B_FIELD_KEPT_START || a.field == B_FIELD_KEPT_END) {
			uint32 flags = 0;
			if (fDocument.GetKept(a.field_target, NULL, &flags) != B_OK
				|| (flags & B_KEPT_BLOCK) != 0)
				continue;
			if (a.field == B_FIELD_KEPT_START && control == 0) {
				pugi::xml_node sdt = outer.append_child("w:sdt");
				if (_KeptMarkup(sdt, a.field_target)) {
					paragraph = sdt.append_child("w:sdtContent");
					control = a.field_target;
				} else
					outer.remove_child(sdt);
			} else if (a.field == B_FIELD_KEPT_END
				&& control == a.field_target) {
				paragraph = outer;
				control = 0;
			}
			continue;
		}
		if (a.field == B_FIELD_PAGE_NUMBER || a.field == B_FIELD_PAGE_COUNT
			|| a.field == B_FIELD_DATE || a.field == B_FIELD_TIME
			|| a.field == B_FIELD_AUTHOR || a.field == B_FIELD_TITLE
			|| a.field == B_FIELD_FILE_NAME) {
			static const struct {
				int32		field;
				const char*	instruction;
			} kFields[] = {
				{ B_FIELD_PAGE_NUMBER, " PAGE \\* MERGEFORMAT " },
				{ B_FIELD_PAGE_COUNT, " NUMPAGES \\* MERGEFORMAT " },
				{ B_FIELD_DATE, " DATE \\@ \"yyyy-MM-dd\" " },
				{ B_FIELD_TIME, " TIME \\@ \"HH:mm\" " },
				{ B_FIELD_AUTHOR, " AUTHOR " },
				{ B_FIELD_TITLE, " TITLE " },
				{ B_FIELD_FILE_NAME, " FILENAME " }
			};
			const char* instruction = kFields[0].instruction;
			for (size_t i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++) {
				if (kFields[i].field == a.field)
					instruction = kFields[i].instruction;
			}
			pugi::xml_node field = paragraph.append_child("w:fldSimple");
			field.append_attribute("w:instr") = instruction;
			pugi::xml_node result = field.append_child("w:r");
			_RunProperties(result, a, mask);
			result.append_child("w:t").text() = "1";
			continue;
		}
		if (a.field == B_FIELD_BOOKMARK) {
			std::string name = _BookmarkName(a.field_target);
			if (name.empty())
				continue;
			std::string id = number(fBookmarkID++);
			pugi::xml_node start = paragraph.append_child("w:bookmarkStart");
			start.append_attribute("w:id") = id.c_str();
			start.append_attribute("w:name") = name.c_str();
			openBookmarks.push_back(id);
			continue;
		}
		if (a.field == B_FIELD_REFERENCE) {
			_Reference(paragraph, a, mask);
			continue;
		}
		if (a.field == B_FIELD_NOTE) {
			if (!fNoNotes && fDocument.NoteAt(a.field_target) != NULL)
				_Note(paragraph, a, mask);
			continue;
		}
		if (a.field == B_FIELD_COMMENT_START
			|| a.field == B_FIELD_COMMENT_END) {
			_CommentMark(paragraph, a);
			continue;
		}
		if (a.field != B_FIELD_NONE)
			continue;
		const char* url = a.link != 0 ? fDocument.LinkAt(a.link) : NULL;
		if (url == NULL || url[0] == '\0') {
			pugi::xml_node into = _ChangeWrapper(paragraph, a.change);
			pugi::xml_node last = into.last_child();
			_Text(into, a, mask, run->Text(), run->Length());
			_FormatChanges(into, last, a, styled);
			continue;
		}
		// A link: to a bookmark ("#name") or a web address.
		pugi::xml_node link = paragraph.append_child("w:hyperlink");
		if (url[0] == '#') {
			int32 bookmark = fDocument.FindBookmark(url + 1);
			std::string name = bookmark != 0 ? _BookmarkName(bookmark)
				: std::string(url + 1);
			link.append_attribute("w:anchor") = name.c_str();
		} else {
			link.append_attribute("r:id") = _AddRelationship("hyperlink", url,
				true).c_str();
		}
		link.append_attribute("w:history") = "1";
		pugi::xml_node into = _ChangeWrapper(link, a.change);
		pugi::xml_node last = into.last_child();
		_Text(into, a, mask, run->Text(), run->Length());
		_FormatChanges(into, last, a, styled);
	}
	for (size_t i = 0; i < openBookmarks.size(); i++) {
		outer.append_child("w:bookmarkEnd").append_attribute("w:id")
			= openBookmarks[i].c_str();
	}
}


/*!	A bookmark's name as Word allows it: letters, digits and '_', at most
	40, starting with a letter; each name once.
*/
std::string
Writer::_BookmarkName(int32 id)
{
	std::map<int32, std::string>::iterator found = fBookmarkNames.find(id);
	if (found != fBookmarkNames.end())
		return found->second;
	const char* source = fDocument.BookmarkName(id);
	if (source == NULL || source[0] == '\0')
		return std::string();
	std::string name;
	for (const char* c = source; *c != '\0' && name.size() < 40; c++) {
		unsigned char ch = (unsigned char)*c;
		if (isalnum(ch) || ch == '_')
			name += static_cast<char>(ch);
		else if (ch < 0x80 || (ch & 0xc0) == 0xc0)
			name += '_';
			// one '_' for a character of several bytes
	}
	if (name.empty() || !isalpha(static_cast<unsigned char>(name[0])))
		name = ("B" + name).substr(0, 40);
	std::string unique = name;
	for (int32 i = 2; fUsedBookmarkNames.count(unique) > 0; i++) {
		std::string suffix = "_" + number(i);
		unique = name.substr(0, 40 - suffix.size()) + suffix;
	}
	fUsedBookmarkNames.insert(unique);
	fBookmarkNames[id] = unique;
	return unique;
}


/*!	A cross-reference as Word's REF or PAGEREF field. Word shows what it
	knows until its fields are updated: the text of the bookmark's paragraph,
	or "?" for a page number or a direction.
*/
void
Writer::_Reference(pugi::xml_node paragraph, const character_attributes& a,
	uint32 mask)
{
	std::string name = _BookmarkName(a.field_target);
	if (name.empty())
		return;
	std::string instruction;
	if (a.field_form == B_REFERENCE_TEXT)
		instruction = " REF " + name + " \\h ";
	else if (a.field_form == B_REFERENCE_DIRECTION)
		instruction = " REF " + name + " \\p \\h ";
	else
		instruction = " PAGEREF " + name + " \\h ";
	std::string result = "?";
	document_location place;
	std::map<int32, int32>::const_iterator page
		= fBookmarkPages.find(a.field_target);
	if (a.field_form == B_REFERENCE_PAGE && page != fBookmarkPages.end())
		result = number(page->second);
	if (a.field_form == B_REFERENCE_TEXT
		&& fDocument.GetBookmarkLocation(a.field_target, &place) == B_OK) {
		BParagraph* target = fDocument.ParagraphAt(place);
		if (target != NULL) {
			result = target->Text();
			for (size_t at; (at = result.find("\xef\xbf\xbc"))
					!= std::string::npos;)
				result.erase(at, 3);
		}
	}

	character_attributes plain = a;
	plain.field = B_FIELD_NONE;
	plain.link = 0;
	pugi::xml_node run = paragraph.append_child("w:r");
	_RunProperties(run, plain, mask);
	run.append_child("w:fldChar").append_attribute("w:fldCharType") = "begin";
	run = paragraph.append_child("w:r");
	_RunProperties(run, plain, mask);
	pugi::xml_node code = run.append_child("w:instrText");
	code.append_attribute("xml:space") = "preserve";
	code.text() = instruction.c_str();
	run = paragraph.append_child("w:r");
	_RunProperties(run, plain, mask);
	run.append_child("w:fldChar").append_attribute("w:fldCharType")
		= "separate";
	_Text(paragraph, plain, mask, result.c_str(), static_cast<int32>(result.size()));
	run = paragraph.append_child("w:r");
	_RunProperties(run, plain, mask);
	run.append_child("w:fldChar").append_attribute("w:fldCharType") = "end";
}


// The superscript of a note's number, before w:lang as Word's schema
// orders it.
static void
add_superscript(pugi::xml_node run)
{
	pugi::xml_node rPr = run.child("w:rPr");
	if (!rPr)
		rPr = run.prepend_child("w:rPr");
	pugi::xml_node language = rPr.child("w:lang");
	pugi::xml_node node = language ? rPr.insert_child_before("w:vertAlign",
		language) : rPr.append_child("w:vertAlign");
	node.append_attribute("w:val") = "superscript";
}


//! A footnote or endnote: its number here, its text in its part.
void
Writer::_Note(pugi::xml_node paragraph, const character_attributes& a,
	uint32 mask)
{
	int32 index = fDocument.NoteKind(a.field_target) == B_ENDNOTE ? 1 : 0;
	const char* element = index == 1 ? "w:endnote" : "w:footnote";
	pugi::xml_node root = fNotesXML[index].document_element();
	if (!root) {
		// The separator lines come first, with the IDs settings.xml names.
		root = start_part(fNotesXML[index], index == 1 ? "w:endnotes"
			: "w:footnotes");
		add_namespaces(root);
		const char* kSeparators[][2] = {
			{ "-1", "separator" }, { "0", "continuationSeparator" }
		};
		for (int32 i = 0; i < 2; i++) {
			pugi::xml_node note = root.append_child(element);
			note.append_attribute("w:type") = kSeparators[i][1];
			note.append_attribute("w:id") = kSeparators[i][0];
			pugi::xml_node p = note.append_child("w:p");
			pugi::xml_node pPr = p.append_child("w:pPr");
			pugi::xml_node spacing = pPr.append_child("w:spacing");
			spacing.append_attribute("w:after") = "0";
			spacing.append_attribute("w:line") = "240";
			spacing.append_attribute("w:lineRule") = "auto";
			p.append_child("w:r").append_child(i == 0 ? "w:separator"
				: "w:continuationSeparator");
		}
	}
	std::string id = number(++fNoteCounts[index]);

	character_attributes plain = a;
	plain.field = B_FIELD_NONE;
	plain.link = 0;
	pugi::xml_node run = paragraph.append_child("w:r");
	_RunProperties(run, plain, mask);
	add_superscript(run);
	run.append_child(index == 1 ? "w:endnoteReference"
		: "w:footnoteReference").append_attribute("w:id") = id.c_str();

	pugi::xml_node note = root.append_child(element);
	note.append_attribute("w:id") = id.c_str();
	Relationships* outer = fRelationships;
	fRelationships = &fNoteRelationships[index];
	bool noNotes = fNoNotes;
	fNoNotes = true;
	_Flow(note, fDocument.NoteAt(a.field_target));
	fNoNotes = noNotes;
	fRelationships = outer;
	if (!note.child("w:p"))
		note.append_child("w:p");
	// The note's own number starts its first paragraph, then a space, as
	// Word writes it.
	pugi::xml_node first = note.child("w:p");
	pugi::xml_node pPr = first.child("w:pPr");
	pugi::xml_node mark = pPr ? first.insert_child_after("w:r", pPr)
		: first.prepend_child("w:r");
	add_superscript(mark);
	mark.append_child(index == 1 ? "w:endnoteRef" : "w:footnoteRef");
	pugi::xml_node space = first.insert_child_after("w:r", mark);
	pugi::xml_node t = space.append_child("w:t");
	t.append_attribute("xml:space") = "preserve";
	t.text() = " ";
}


//! footnotes.xml or endnotes.xml as a part; its relationship ID.
std::string
Writer::_Notes(int32 index)
{
	if (!fNotesXML[index].document_element())
		return std::string();
	Part part;
	part.name = index == 1 ? "word/endnotes.xml" : "word/footnotes.xml";
	part.type = std::string(kTypeBase) + (index == 1 ? "endnotes+xml"
		: "footnotes+xml");
	part.content = save(fNotesXML[index]);
	part.relationships = fNoteRelationships[index];
	fParts.push_back(part);
	return _AddRelationship(index == 1 ? "endnotes" : "footnotes",
		index == 1 ? "endnotes.xml" : "footnotes.xml");
}


void
Writer::_ParagraphLook(pugi::xml_node pPr, const BParagraph* paragraph,
	const paragraph_attributes& a)
{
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
	if (styled) {
		mask = a.direct & (B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS
			| B_PARAGRAPH_SHADING | B_PARAGRAPH_BORDER);
	} else {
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
		if ((a.flags & (B_KEEP_WITH_NEXT | B_PAGE_BREAK_BEFORE
				| B_CONTEXTUAL_SPACING)) != 0)
			mask |= B_PARAGRAPH_FLAGS;
		if (a.shading.alpha != 0)
			mask |= B_PARAGRAPH_SHADING;
		if (a.border != 0)
			mask |= B_PARAGRAPH_BORDER;
	}
	if (a.list != 0)
		mask &= ~(B_PARAGRAPH_LEFT_INDENT | B_PARAGRAPH_FIRST_INDENT);

	if (styled)
		set_value(pPr, "w:pStyle", style);
	_ParagraphProperties(pPr, a, mask & B_PARAGRAPH_FLAGS, styled);
	if (a.list != 0) {
		pugi::xml_node numbering = pPr.append_child("w:numPr");
		set_value(numbering, "w:ilvl", number(std::max<int32>(0,
			std::min<int32>(B_LIST_LEVELS - 1, a.list_level))));
		set_value(numbering, "w:numId", number(_NumberingID(a.list)));
	}
	// w:pBdr and w:shd before the tabs, as CT_PPrBase orders them.
	paragraph_box(pPr, a, mask);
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
	// After the tabs, as CT_PPrBase orders them.
	if ((a.flags & B_DONT_HYPHENATE) != 0)
		pPr.append_child("w:suppressAutoHyphens");
	if ((a.flags & B_RIGHT_TO_LEFT) != 0)
		pPr.append_child("w:bidi");
	if ((mask & (B_PARAGRAPH_SPACE_BEFORE | B_PARAGRAPH_SPACE_AFTER
			| B_PARAGRAPH_LINE_SPACING)) != 0) {
		pugi::xml_node spacing = pPr.append_child("w:spacing");
		if ((mask & B_PARAGRAPH_SPACE_BEFORE) != 0)
			spacing.append_attribute("w:before") = twips(a.space_before).c_str();
		if ((mask & B_PARAGRAPH_SPACE_AFTER) != 0)
			spacing.append_attribute("w:after") = twips(a.space_after).c_str();
		if ((mask & B_PARAGRAPH_LINE_SPACING) != 0) {
			spacing.append_attribute("w:line")
				= number(round_measure(a.line_spacing * 240)).c_str();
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
	if ((a.flags & B_CONTEXTUAL_SPACING) != 0)
		pPr.append_child("w:contextualSpacing");
	if ((mask & B_PARAGRAPH_ALIGNMENT) != 0) {
		static const char* kAlignments[] = { "left", "center", "right", "both" };
		set_value(pPr, "w:jc", kAlignments[a.alignment >= 0
			&& a.alignment <= 3 ? a.alignment : 0]);
	}
}


pugi::xml_node
Writer::_Paragraph(pugi::xml_node parent, const BParagraph* paragraph)
{
	const paragraph_attributes& a = paragraph->Attributes();
	const BStyle* paragraphStyle = fDocument.FindStyle(a.style);
	bool styled = a.style != 0 && !_StyleID(a.style).empty()
		&& paragraphStyle != NULL
		&& paragraphStyle->Kind() == B_PARAGRAPH_STYLE_KIND;
	pugi::xml_node p = parent.append_child("w:p");
	pugi::xml_node pPr = p.append_child("w:pPr");
	_ParagraphLook(pPr, paragraph, a);
	// The look of an empty paragraph is its mark's.
	if (paragraph->Length() == 0 && paragraph->CountRuns() > 0) {
		const character_attributes& run = paragraph->RunAt(0)->Attributes();
		_RunProperties(pPr, run, _RunMask(run, styled), false);
	}
	// Round 6: a tracked change of the paragraph's end (the mark), first in
	// its w:rPr; a change of its look after everything else.
	uint32 what = 0;
	BString author;
	if (a.change != 0
		&& fDocument.GetChange(a.change, &what, &author, NULL) == B_OK) {
		if ((what & (B_CHANGE_INSERT | B_CHANGE_DELETE)) != 0) {
			pugi::xml_node mark = pPr.child("w:rPr");
			if (!mark)
				mark = pPr.append_child("w:rPr");
			_Revision(mark.prepend_child((what & B_CHANGE_DELETE) != 0
				? "w:del" : "w:ins"), a.change);
		}
		paragraph_attributes before;
		if ((what & B_CHANGE_FORMAT) != 0
			&& fDocument.GetChangeFormat(a.change, &before)) {
			pugi::xml_node change = pPr.append_child("w:pPrChange");
			_Revision(change, a.change);
			_ParagraphLook(change.append_child("w:pPr"), paragraph, before);
		}
	}
	if (!pPr.first_child())
		p.remove_child(pPr);

	if ((a.flags & B_COLUMN_BREAK_BEFORE) != 0) {
		p.append_child("w:r").append_child("w:br")
			.append_attribute("w:type") = "column";
	}
	// A text box in a run writes paragraphs of its own.
	bool rightToLeft = fRightToLeft;
	fRightToLeft = (a.flags & B_RIGHT_TO_LEFT) != 0;
	_Runs(p, paragraph, styled);
	fRightToLeft = rightToLeft;
	return p;
}


// #pragma mark - blocks


void
Writer::_Flow(pugi::xml_node parent, const BFlow* flow)
{
	if (flow == NULL)
		return;
	bool lastWasTable = false;
	// Content controls kept as read around paragraphs: their ID and the
	// node they were opened in.
	std::vector<std::pair<int32, pugi::xml_node> > controls;
	// A paragraph, in the content controls it opens and closes; also the
	// paragraph floating pictures go into (review 1.12).
	auto writeParagraph = [&](const BParagraph* paragraph) -> pugi::xml_node {
		int32 start = 0;
		int32 end = 0;
		for (int32 r = 0; r < paragraph->CountRuns(); r++) {
			const character_attributes& a
				= paragraph->RunAt(r)->Attributes();
			uint32 flags = 0;
			if ((a.field != B_FIELD_KEPT_START
					&& a.field != B_FIELD_KEPT_END)
				|| fDocument.GetKept(a.field_target, NULL, &flags)
					!= B_OK
				|| (flags & B_KEPT_BLOCK) == 0)
				continue;
			if (a.field == B_FIELD_KEPT_START && start == 0)
				start = a.field_target;
			else if (a.field == B_FIELD_KEPT_END)
				end = a.field_target;
		}
		if (start != 0) {
			pugi::xml_node sdt = parent.append_child("w:sdt");
			if (_KeptMarkup(sdt, start)) {
				controls.push_back(std::make_pair(start, parent));
				parent = sdt.append_child("w:sdtContent");
			} else
				parent.remove_child(sdt);
		}
		pugi::xml_node written = _Paragraph(parent, paragraph);
		if (end != 0 && !controls.empty()
			&& controls.back().first == end) {
			parent = controls.back().second;
			controls.pop_back();
		}
		return written;
	};
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		const BBlock* block = flow->BlockAt(b);
		switch (block->Kind()) {
			case B_PARAGRAPH_BLOCK:
				writeParagraph(static_cast<const BParagraph*>(block));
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
				lastWasTable = false;
				// A floating picture goes into the paragraph after it, as
				// Word anchors it, so that no empty paragraph is left.
				// Round 8: floating pictures that follow each other wait
				// together for that paragraph (as the ODT writer's
				// move_frames), else the first stays in an empty w:p. A
				// picture that does not float ends the chain; the next
				// turn of the loop writes it.
				std::vector<pugi::xml_node> holders;
				int32 at = b;
				for (; at < flow->CountBlocks(); at++) {
					const BBlock* item = flow->BlockAt(at);
					if (item->Kind() != B_IMAGE_BLOCK)
						break;
					const BImageBlock* image
						= static_cast<const BImageBlock*>(item);
					bool floating
						= image->Format().wrap != B_IMAGE_WRAP_INLINE
							&& image->Caption()[0] == '\0';
					if (at > b && !floating)
						break;
					pugi::xml_node last = parent.last_child();
					_Image(parent, image);
					if (!floating)
						break;
					pugi::xml_node own = last ? last.next_sibling()
						: parent.first_child();
					if (own && own.child("w:r"))
						holders.push_back(own);
				}
				if (holders.empty() || at >= flow->CountBlocks()
					|| flow->BlockAt(at)->Kind() != B_PARAGRAPH_BLOCK) {
					// Nothing to anchor them to: they keep their paragraphs.
					b = at > b ? at - 1 : b;
					break;
				}
				pugi::xml_node next = writeParagraph(
					static_cast<const BParagraph*>(flow->BlockAt(at)));
				pugi::xml_node after = next.child("w:pPr");
				for (size_t h = 0; next && h < holders.size(); h++) {
					pugi::xml_node run = holders[h].child("w:r");
					if (after)
						after = next.insert_move_after(run, after);
					else
						after = next.prepend_move(run);
					holders[h].parent().remove_child(holders[h]);
				}
				b = at;
				break;
			}
			case B_CONTENTS_BLOCK:
				_Contents(parent, static_cast<const BContentsBlock*>(block));
				lastWasTable = false;
				break;
			case B_SHAPE_BLOCK:
				_Shape(parent, static_cast<const BShapeBlock*>(block));
				lastWasTable = false;
				break;
			case B_CHART_BLOCK:
				_Chart(parent, static_cast<const BChartBlock*>(block));
				lastWasTable = false;
				break;
			default:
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
		round_measure((format.border_width > 0 ? format.border_width : 0.5f) * 8)))
		.c_str();
	border.append_attribute("w:space") = "0";
	border.append_attribute("w:color") = hex(format.border_color).c_str();
}


/*!	Review 5.10: for each place of `table`, row * columns + column of the
	cell whose span covers it, or -1. One pass over the cells instead of a
	search for each one; the span of a covered cell does not count.
*/
static std::vector<int32>
covering_cells(const BTable* table)
{
	int32 rows = table->CountRows();
	int32 columns = table->CountColumns();
	std::vector<int32> origin((size_t)std::max<int32>(0, rows)
		* std::max<int32>(0, columns), -1);
	for (int32 r = 0; r < rows; r++) {
		for (int32 c = 0; c < columns; c++) {
			if (origin[(size_t)r * columns + c] >= 0)
				continue;
			const table_cell_format& format = table->CellFormat(r, c);
			int32 lastRow = std::min(rows,
				r + std::max<int32>(1, format.row_span));
			int32 lastColumn = std::min(columns,
				c + std::max<int32>(1, format.column_span));
			for (int32 rr = r; rr < lastRow; rr++) {
				for (int32 cc = c; cc < lastColumn; cc++) {
					int32& place = origin[(size_t)rr * columns + cc];
					if ((rr != r || cc != c) && place < 0)
						place = r * columns + c;
				}
			}
		}
	}
	return origin;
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

	std::vector<int32> covers = covering_cells(table);
	for (int32 r = 0; r < rows; r++) {
		pugi::xml_node row = node.append_child("w:tr");
		float rowHeight = table->RowHeight(r);
		bool mayBreak = table->RowMayBreak(r);
		if (r < format.header_rows || rowHeight > 0 || !mayBreak) {
			pugi::xml_node trPr = row.append_child("w:trPr");
			if (r < format.header_rows)
				trPr.append_child("w:tblHeader");
			if (rowHeight > 0) {
				pugi::xml_node height = trPr.append_child("w:trHeight");
				height.append_attribute("w:val") = twips(rowHeight).c_str();
				height.append_attribute("w:hRule") = "atLeast";
			}
			if (!mayBreak)
				trPr.append_child("w:cantSplit");
		}
		for (int32 c = 0; c < columns; c++) {
			// The cell whose span covers this place, if not this one.
			int32 origin = covers[(size_t)r * columns + c];
			bool covered = origin >= 0;
			int32 originRow = covered ? origin / columns : r;
			int32 originColumn = covered ? origin % columns : c;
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
	png.assign(reinterpret_cast<const char*>(result.Buffer()), result.BufferLength());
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
		media.data.assign(reinterpret_cast<const char*>(image->Data()), image->DataSize());
	else if (convert_to_png(image->Data(), image->DataSize(), media.data))
		extension = "png";
	else
		return;
	std::string file = _FreeName("word/media/", "image", fMediaCount,
		(std::string(".") + extension).c_str());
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
		frame.append_attribute("behindDoc")
			= format.wrap == B_IMAGE_WRAP_BEHIND ? "1" : "0";
		frame.append_attribute("locked") = "0";
		frame.append_attribute("layoutInCell") = "1";
		frame.append_attribute("allowOverlap") = "1";
		pugi::xml_node position = frame.append_child("wp:simplePos");
		position.append_attribute("x") = "0";
		position.append_attribute("y") = "0";
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
		// SPDX-License-Identifier: MIT
		// The place (craft-libs docx/src/write/story/drawing.rs): an
		// alignment across, or an offset, from what it is relative to.
		static const char* kAcross[] = { "column", "margin", "page" };
		static const char* kDown[] = { "paragraph", "margin", "page" };
		bool positioned = (format.flags & B_IMAGE_POSITIONED) != 0;
		pugi::xml_node horizontal = frame.append_child("wp:positionH");
		horizontal.append_attribute("relativeFrom")
			= kAcross[positioned ? format.horizontal : 0];
		if (positioned && (format.flags & B_IMAGE_ALIGNED) == 0)
			horizontal.append_child("wp:posOffset").text()
				= emu(format.x).c_str();
		else {
			const char* align = alignment == 1 ? "center"
				: alignment == 2 ? "right" : "left";
			if (format.wrap == B_IMAGE_WRAP_SQUARE_RIGHT)
				align = "right";
			else if (format.wrap == B_IMAGE_WRAP_SQUARE_LEFT)
				align = "left";
			horizontal.append_child("wp:align").text() = align;
		}
		pugi::xml_node vertical = frame.append_child("wp:positionV");
		vertical.append_attribute("relativeFrom")
			= kDown[positioned ? format.vertical : 0];
		vertical.append_child("wp:posOffset").text()
			= positioned ? emu(format.y).c_str() : "0";
		// SPDX-SnippetEnd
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
		static const char* kSides[] = { "bothSides", "left", "right",
			"largest" };
		const char* side = kSides[format.side];
		if (format.wrap == B_IMAGE_WRAP_SQUARE_LEFT)
			side = "right";
		else if (format.wrap == B_IMAGE_WRAP_SQUARE_RIGHT)
			side = "left";
		if (format.wrap == B_IMAGE_WRAP_TOP_BOTTOM)
			frame.append_child("wp:wrapTopAndBottom");
		else if (format.wrap == B_IMAGE_WRAP_BEHIND
			|| format.wrap == B_IMAGE_WRAP_IN_FRONT)
			frame.append_child("wp:wrapNone");
		else if (format.wrap == B_IMAGE_WRAP_TIGHT) {
			// The schema needs a polygon: the picture's rectangle, which
			// readers take as "follow the picture" (craft-libs).
			pugi::xml_node tight = frame.append_child("wp:wrapTight");
			tight.append_attribute("wrapText") = side;
			pugi::xml_node polygon = tight.append_child("wp:wrapPolygon");
			polygon.append_attribute("edited") = "0";
			static const char* kPoints[][2] = { { "0", "0" },
				{ "0", "21600" }, { "21600", "21600" }, { "21600", "0" },
				{ "0", "0" } };
			for (int32 i = 0; i < 5; i++) {
				pugi::xml_node point = polygon.append_child(
					i == 0 ? "wp:start" : "wp:lineTo");
				point.append_attribute("x") = kPoints[i][0];
				point.append_attribute("y") = kPoints[i][1];
			}
		} else
			frame.append_child("wp:wrapSquare").append_attribute("wrapText")
				= side;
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


// #pragma mark - contents, shapes and charts


/*!	The table of contents as Word's own: a TOC field in a w:sdt. Its
	entries are the headings, with the page numbers Writan laid out when it
	handed them in (SetPages()); Word keeps them until the table is
	updated.
*/
void
Writer::_Contents(pugi::xml_node parent, const BContentsBlock* contents)
{
	fHasContents = true;
	const contents_format& format = contents->Format();
	pugi::xml_node sdt = parent.append_child("w:sdt");
	pugi::xml_node part = sdt.append_child("w:sdtPr")
		.append_child("w:docPartObj");
	set_value(part, "w:docPartGallery", "Table of Contents");
	part.append_child("w:docPartUnique");
	pugi::xml_node content = sdt.append_child("w:sdtContent");
	character_attributes text = fDocument.DefaultAttributes();
	if (contents->Title()[0] != '\0') {
		pugi::xml_node title = content.append_child("w:p");
		set_value(title.append_child("w:pPr"), "w:pStyle", "TOCHeading");
		_Text(title, text, 0, contents->Title(), strlen(contents->Title()));
	}

	std::string instruction = " TOC \\o \"1-" + number(format.levels)
		+ "\"";
	if ((format.flags & B_CONTENTS_LINKS) != 0)
		instruction += " \\h";
	if ((format.flags & B_CONTENTS_PAGE_NUMBERS) == 0)
		instruction += " \\n";
	instruction += " \\z \\u ";
	const page_setup& page = fDocument.SectionAt(0)->PageSetup();
	float width = page.width - page.left_margin - page.right_margin;

	// The level, the text and the page number shown (empty when Writan
	// did not say), as Word stores the last result of the field.
	struct Entry {
		int32		level;
		std::string	text;
		std::string	page;
	};
	std::vector<Entry> entries;
	for (int32 s = 0; s < fDocument.CountSections(); s++) {
		BSection* section = fDocument.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			BParagraph* heading = fDocument.ParagraphAt(s, b);
			const BStyle* style = heading != NULL
				? fDocument.FindStyle(heading->Attributes().style) : NULL;
			if (style == NULL || strncmp(style->Name(), "Heading ", 8) != 0)
				continue;
			int32 level = atoi(style->Name() + 8);
			if (level < 1 || level > format.levels)
				continue;
			std::string entry(heading->Text());
			for (size_t at; (at = entry.find("\xef\xbf\xbc"))
					!= std::string::npos;)
				entry.erase(at, 3);
			Entry item = { level, entry, std::string() };
			std::map<std::pair<int32, int32>, int32>::const_iterator page
				= fHeadingPages.find(std::make_pair(s, b));
			if (page != fHeadingPages.end())
				item.page = number(page->second);
			entries.push_back(item);
		}
	}
	if (entries.empty()) {
		Entry empty = { 1, std::string(), std::string() };
		entries.push_back(empty);
	}

	for (size_t i = 0; i < entries.size(); i++) {
		pugi::xml_node p = content.append_child("w:p");
		pugi::xml_node pPr = p.append_child("w:pPr");
		if ((format.flags & B_CONTENTS_PAGE_NUMBERS) != 0) {
			pugi::xml_node tab = pPr.append_child("w:tabs")
				.append_child("w:tab");
			tab.append_attribute("w:val") = "right";
			tab.append_attribute("w:leader")
				= (format.flags & B_CONTENTS_DOT_LEADERS) != 0 ? "dot"
					: "none";
			tab.append_attribute("w:pos") = twips(width).c_str();
		}
		pugi::xml_node spacing = pPr.append_child("w:spacing");
		spacing.append_attribute("w:after") = "100";
		if (entries[i].level > 1) {
			pPr.append_child("w:ind").append_attribute("w:left")
				= twips((entries[i].level - 1) * 11.0f).c_str();
		}
		if (i == 0) {
			pugi::xml_node run = p.append_child("w:r");
			run.append_child("w:fldChar").append_attribute("w:fldCharType")
				= "begin";
			pugi::xml_node code = p.append_child("w:r")
				.append_child("w:instrText");
			code.append_attribute("xml:space") = "preserve";
			code.text() = instruction.c_str();
			p.append_child("w:r").append_child("w:fldChar")
				.append_attribute("w:fldCharType") = "separate";
		}
		_Text(p, text, 0, entries[i].text.c_str(),
			static_cast<int32>(entries[i].text.size()));
		// The tab with its leader and the page Writan laid out (#4834).
		if ((format.flags & B_CONTENTS_PAGE_NUMBERS) != 0
			&& !entries[i].page.empty()) {
			p.append_child("w:r").append_child("w:tab");
			_Text(p, text, 0, entries[i].page.c_str(),
				static_cast<int32>(entries[i].page.size()));
		}
		if (i + 1 == entries.size()) {
			p.append_child("w:r").append_child("w:fldChar")
				.append_attribute("w:fldCharType") = "end";
		}
	}
}


/*!	A drawing on a line of its own, aligned as it is: the paragraph, the
	wp:inline frame and its a:graphicData of type `uri`, which is returned.
*/
pugi::xml_node
Writer::_Inline(pugi::xml_node parent, int32 alignment, float width,
	float height, const char* alt, const char* name, const char* uri)
{
	static const char* kAlignments[] = { "left", "center", "right", "both" };
	if (alignment < 0 || alignment > 2)
		alignment = 0;
	int32 drawingID = ++fDrawingID;
	pugi::xml_node p = parent.append_child("w:p");
	pugi::xml_node pPr = p.append_child("w:pPr");
	pugi::xml_node spacing = pPr.append_child("w:spacing");
	spacing.append_attribute("w:before") = "0";
	if (alignment != 0)
		set_value(pPr, "w:jc", kAlignments[alignment]);
	pugi::xml_node frame = p.append_child("w:r").append_child("w:drawing")
		.append_child("wp:inline");
	frame.append_attribute("distT") = "0";
	frame.append_attribute("distB") = "0";
	frame.append_attribute("distL") = "0";
	frame.append_attribute("distR") = "0";
	pugi::xml_node extent = frame.append_child("wp:extent");
	extent.append_attribute("cx") = emu(width).c_str();
	extent.append_attribute("cy") = emu(height).c_str();
	pugi::xml_node effect = frame.append_child("wp:effectExtent");
	effect.append_attribute("l") = "0";
	effect.append_attribute("t") = "0";
	effect.append_attribute("r") = "0";
	effect.append_attribute("b") = "0";
	pugi::xml_node properties = frame.append_child("wp:docPr");
	properties.append_attribute("id") = number(drawingID).c_str();
	properties.append_attribute("name")
		= (std::string(name) + " " + number(drawingID)).c_str();
	if (alt != NULL && alt[0] != '\0')
		properties.append_attribute("descr") = alt;
	frame.append_child("wp:cNvGraphicFramePr");
	pugi::xml_node data = frame.append_child("a:graphic")
		.append_child("a:graphicData");
	data.append_attribute("uri") = uri;
	return data;
}


static void
add_fill(pugi::xml_node parent, const rgb_color& color)
{
	if (color.alpha == 0) {
		parent.append_child("a:noFill");
		return;
	}
	pugi::xml_node value = parent.append_child("a:solidFill")
		.append_child("a:srgbClr");
	value.append_attribute("val") = hex(color).c_str();
	if (color.alpha < 255) {
		value.append_child("a:alpha").append_attribute("val")
			= number(color.alpha * 100000L / 255).c_str();
	}
}


//! A shape as a Word 2010 shape (wps:wsp); a text box with its text.
void
Writer::_Shape(pugi::xml_node parent, const BShapeBlock* shape)
{
	const shape_format& format = shape->Format();
	shape_kind kind = shape->ShapeKind();
	bool line = kind == B_SHAPE_LINE || kind == B_SHAPE_ARROW;
	pugi::xml_node data = _Inline(parent, format.alignment, format.width,
		line ? std::max(0.0f, format.height) : format.height,
		shape->AltText(), kind == B_SHAPE_TEXT_BOX ? "Text Box" : "Shape",
		kWPS);
	pugi::xml_node wsp = data.append_child("wps:wsp");
	pugi::xml_node nonVisual = wsp.append_child("wps:cNvSpPr");
	if (kind == B_SHAPE_TEXT_BOX)
		nonVisual.append_attribute("txBox") = "1";
	pugi::xml_node properties = wsp.append_child("wps:spPr");
	pugi::xml_node transform = properties.append_child("a:xfrm");
	if (line && (format.flags & B_SHAPE_FLIP_LINE) != 0)
		transform.append_attribute("flipV") = "1";
	pugi::xml_node offset = transform.append_child("a:off");
	offset.append_attribute("x") = "0";
	offset.append_attribute("y") = "0";
	pugi::xml_node size = transform.append_child("a:ext");
	size.append_attribute("cx") = emu(format.width).c_str();
	size.append_attribute("cy") = emu(format.height).c_str();
	pugi::xml_node geometry = properties.append_child("a:prstGeom");
	geometry.append_attribute("prst") = kind == B_SHAPE_ELLIPSE ? "ellipse"
		: line ? "line" : "rect";
	geometry.append_child("a:avLst");
	if (!line)
		add_fill(properties, format.fill_color);
	pugi::xml_node outline = properties.append_child("a:ln");
	if (format.line_color.alpha == 0)
		outline.append_child("a:noFill");
	else {
		outline.append_attribute("w") = emu(format.line_width > 0
			? format.line_width : 0.75f).c_str();
		add_fill(outline, format.line_color);
		if (kind == B_SHAPE_ARROW) {
			outline.append_child("a:tailEnd").append_attribute("type")
				= "triangle";
		}
	}
	if (kind == B_SHAPE_TEXT_BOX) {
		pugi::xml_node content = wsp.append_child("wps:txbx")
			.append_child("w:txbxContent");
		bool noNotes = fNoNotes;
		fNoNotes = true;
		_Flow(content, shape->Flow());
		fNoNotes = noNotes;
		if (!content.child("w:p"))
			content.append_child("w:p");
	}
	pugi::xml_node body = wsp.append_child("wps:bodyPr");
	body.append_attribute("rot") = "0";
	body.append_attribute("vert") = "horz";
	body.append_attribute("wrap") = "square";
	body.append_attribute("anchor") = "t";
	if (kind != B_SHAPE_TEXT_BOX)
		body.append_attribute("anchorCtr") = "0";
}


// A series' name, a column of labels or of values as a cached reference to
// the chart's table ("Sheet1"), as Word writes them.
static void
add_chart_strings(pugi::xml_node parent, const std::string& formula,
	const std::vector<std::string>& values)
{
	pugi::xml_node reference = parent.append_child("c:strRef");
	reference.append_child("c:f").text() = formula.c_str();
	pugi::xml_node cache = reference.append_child("c:strCache");
	cache.append_child("c:ptCount").append_attribute("val")
		= number(static_cast<long>(values.size())).c_str();
	for (size_t i = 0; i < values.size(); i++) {
		pugi::xml_node point = cache.append_child("c:pt");
		point.append_attribute("idx") = number(static_cast<long>(i)).c_str();
		point.append_child("c:v").text() = values[i].c_str();
	}
}


static void
add_value(pugi::xml_node parent, const char* name, const char* value)
{
	parent.append_child(name).append_attribute("val") = value;
}


static void
add_labels(pugi::xml_node parent, bool values)
{
	pugi::xml_node labels = parent.append_child("c:dLbls");
	add_value(labels, "c:showLegendKey", "0");
	add_value(labels, "c:showVal", values ? "1" : "0");
	add_value(labels, "c:showCatName", "0");
	add_value(labels, "c:showSerName", "0");
	add_value(labels, "c:showPercent", "0");
	add_value(labels, "c:showBubbleSize", "0");
}


//! A chart as a chart part with its numbers cached; no workbook.
void
Writer::_Chart(pugi::xml_node parent, const BChartBlock* chart)
{
	const chart_format& format = chart->Format();
	std::string file = _FreeName("word/charts/", "chart", fChartCount,
		".xml");
	std::string relationship = _AddRelationship("chart", "charts/" + file);
	pugi::xml_node data = _Inline(parent, format.alignment, format.width,
		format.height, chart->AltText(), "Chart",
		"http://schemas.openxmlformats.org/drawingml/2006/chart");
	pugi::xml_node reference = data.append_child("c:chart");
	reference.append_attribute("xmlns:c") = kC;
	reference.append_attribute("r:id") = relationship.c_str();

	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "c:chartSpace");
	root.append_attribute("xmlns:c") = kC;
	root.append_attribute("xmlns:a") = kA;
	root.append_attribute("xmlns:r") = kR;
	add_value(root, "c:roundedCorners", "0");
	pugi::xml_node node = root.append_child("c:chart");
	if (chart->Title()[0] != '\0') {
		pugi::xml_node title = node.append_child("c:title");
		pugi::xml_node rich = title.append_child("c:tx")
			.append_child("c:rich");
		rich.append_child("a:bodyPr");
		rich.append_child("a:p").append_child("a:r").append_child("a:t")
			.text() = chart->Title();
		add_value(title, "c:overlay", "0");
	} else
		add_value(node, "c:autoTitleDeleted", "1");

	pugi::xml_node plot = node.append_child("c:plotArea");
	plot.append_child("c:layout");
	bool values = (format.flags & B_CHART_VALUES) != 0;
	pugi::xml_node group;
	if (format.kind == B_CHART_PIE) {
		group = plot.append_child("c:pieChart");
		add_value(group, "c:varyColors", "1");
	} else if (format.kind == B_CHART_LINE) {
		group = plot.append_child("c:lineChart");
		add_value(group, "c:grouping", "standard");
		add_value(group, "c:varyColors", "0");
	} else {
		group = plot.append_child("c:barChart");
		add_value(group, "c:barDir", "col");
		add_value(group, "c:grouping", "clustered");
		add_value(group, "c:varyColors", "0");
	}

	int32 rows = chart->CountRows();
	int32 series = format.kind == B_CHART_PIE ? 1 : chart->CountSeries();
	std::vector<std::string> labels;
	for (int32 r = 0; r < rows; r++)
		labels.push_back(chart->RowLabel(r));
	std::string last = number(rows + 1);
	for (int32 s = 0; s < series; s++) {
		std::string column(1, static_cast<char>('B' + s));
		pugi::xml_node line = group.append_child("c:ser");
		add_value(line, "c:idx", number(s).c_str());
		add_value(line, "c:order", number(s).c_str());
		add_chart_strings(line.append_child("c:tx"),
			"Sheet1!$" + column + "$1",
			std::vector<std::string>(1, chart->SeriesName(s)));
		if (format.kind == B_CHART_BAR)
			add_value(line, "c:invertIfNegative", "0");
		if (format.kind == B_CHART_LINE) {
			pugi::xml_node marker = line.append_child("c:marker");
			add_value(marker, "c:symbol", "circle");
		}
		add_chart_strings(line.append_child("c:cat"),
			"Sheet1!$A$2:$A$" + last, labels);
		pugi::xml_node reference = line.append_child("c:val")
			.append_child("c:numRef");
		reference.append_child("c:f").text() = ("Sheet1!$" + column + "$2:$"
			+ column + "$" + last).c_str();
		pugi::xml_node cache = reference.append_child("c:numCache");
		cache.append_child("c:formatCode").text() = "General";
		add_value(cache, "c:ptCount", number(rows).c_str());
		for (int32 r = 0; r < rows; r++) {
			pugi::xml_node point = cache.append_child("c:pt");
			point.append_attribute("idx") = number(r).c_str();
			char value[64];
			snprintf(value, sizeof(value), "%.15g", chart->Value(r, s));
			point.append_child("c:v").text() = value;
		}
		if (format.kind == B_CHART_LINE)
			add_value(line, "c:smooth", "0");
	}
	add_labels(group, values);
	if (format.kind == B_CHART_PIE)
		add_value(group, "c:firstSliceAng", "0");
	else {
		if (format.kind == B_CHART_BAR)
			add_value(group, "c:gapWidth", "150");
		else
			add_value(group, "c:marker", "1");
		add_value(group, "c:axId", "1");
		add_value(group, "c:axId", "2");
		pugi::xml_node categories = plot.append_child("c:catAx");
		add_value(categories, "c:axId", "1");
		add_value(categories.append_child("c:scaling"), "c:orientation",
			"minMax");
		add_value(categories, "c:delete", "0");
		add_value(categories, "c:axPos", "b");
		pugi::xml_node categoryFormat = categories.append_child("c:numFmt");
		categoryFormat.append_attribute("formatCode") = "General";
		categoryFormat.append_attribute("sourceLinked") = "1";
		add_value(categories, "c:majorTickMark", "none");
		add_value(categories, "c:minorTickMark", "none");
		add_value(categories, "c:tickLblPos", "nextTo");
		add_value(categories, "c:crossAx", "2");
		add_value(categories, "c:crosses", "autoZero");
		add_value(categories, "c:auto", "1");
		add_value(categories, "c:lblAlgn", "ctr");
		add_value(categories, "c:lblOffset", "100");
		add_value(categories, "c:noMultiLvlLbl", "0");
		pugi::xml_node axis = plot.append_child("c:valAx");
		add_value(axis, "c:axId", "2");
		add_value(axis.append_child("c:scaling"), "c:orientation", "minMax");
		add_value(axis, "c:delete", "0");
		add_value(axis, "c:axPos", "l");
		axis.append_child("c:majorGridlines");
		pugi::xml_node axisFormat = axis.append_child("c:numFmt");
		axisFormat.append_attribute("formatCode") = "General";
		axisFormat.append_attribute("sourceLinked") = "1";
		add_value(axis, "c:majorTickMark", "none");
		add_value(axis, "c:minorTickMark", "none");
		add_value(axis, "c:tickLblPos", "nextTo");
		add_value(axis, "c:crossAx", "1");
		add_value(axis, "c:crosses", "autoZero");
		add_value(axis, "c:crossBetween", "between");
	}
	if ((format.flags & B_CHART_LEGEND) != 0) {
		pugi::xml_node legend = node.append_child("c:legend");
		add_value(legend, "c:legendPos", format.kind == B_CHART_PIE ? "r"
			: "b");
		add_value(legend, "c:overlay", "0");
	}
	add_value(node, "c:plotVisOnly", "1");
	add_value(node, "c:dispBlanksAs", "gap");

	Part part;
	part.name = "word/charts/" + file;
	part.type = "application/vnd.openxmlformats-officedocument."
		"drawingml.chart+xml";
	part.content = save(xml);
	fParts.push_back(part);
}


// #pragma mark - kept as read


//! "<stem><n><extension>" with the next n that no kept part in `folder`
//! uses.
std::string
Writer::_FreeName(const char* folder, const char* stem, int32& counter,
	const char* extension) const
{
	std::string file;
	do {
		file = stem + number(++counter) + extension;
	} while (fKeptNames.count(lower_case((folder + file).c_str())) != 0);
	return file;
}


//! The kept part with `reference`: false when there is none.
bool
Writer::_KeptPart(const char* reference, std::string* path,
	std::string* data) const
{
	for (int32 i = 0; i < fDocument.CountKeptParts(); i++) {
		BString format;
		BString name;
		BString kind;
		const void* bytes;
		size_t size;
		if (fDocument.GetKeptPart(i, &format, &name, NULL, &kind, &bytes,
				&size) != B_OK || format != "docx" || kind != reference)
			continue;
		if (path != NULL)
			*path = name.String();
		if (data != NULL)
			data->assign(reinterpret_cast<const char*>(bytes), size);
		return true;
	}
	return false;
}


//! The namespaces of `kept` (the root it was read with) on the root of
//! the part being written, and its mc:Ignorable prefixes. A prefix the
//! part uses for another namespace is declared on `nodes` themselves.
static void
merge_namespaces(pugi::xml_node root, pugi::xml_node kept,
	const std::vector<pugi::xml_node>& nodes)
{
	for (pugi::xml_attribute attribute = kept.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		const char* name = attribute.name();
		if (strncmp(name, "xmlns", 5) != 0)
			continue;
		pugi::xml_attribute own = root.attribute(name);
		if (!own)
			root.append_attribute(name) = attribute.value();
		else if (strcmp(own.value(), attribute.value()) != 0) {
			for (size_t i = 0; i < nodes.size(); i++) {
				pugi::xml_node node = nodes[i];
				if (!node.attribute(name))
					node.append_attribute(name) = attribute.value();
			}
		}
	}
	const char* ignorable = kept.attribute("mc:Ignorable").value();
	if (ignorable[0] == '\0' || !root.attribute("xmlns:mc"))
		return;
	pugi::xml_attribute own = root.attribute("mc:Ignorable");
	if (!own)
		own = root.append_attribute("mc:Ignorable");
	std::string list = own.value();
	std::string word;
	for (const char* c = ignorable; ; c++) {
		if (*c != ' ' && *c != '\t' && *c != '\0') {
			word += *c;
			continue;
		}
		if (!word.empty() && (" " + list + " ").find(" " + word + " ")
				== std::string::npos)
			list += (list.empty() ? "" : " ") + word;
		word.clear();
		if (*c == '\0')
			break;
	}
	own = list.c_str();
}


/*!	A kept piece's Word markup, as read, into `parent`: the parts it
	refers to get relationships of the part being written. False when it
	has no Word markup (it came from another format).
*/
bool
Writer::_KeptMarkup(pugi::xml_node parent, int32 id)
{
	BString markup;
	BString links;
	if (!fDocument.GetKeptMarkup(id, "docx", &markup, &links))
		return false;
	pugi::xml_document xml;
	if (!xml.load_buffer(markup.String(), markup.Length(),
			pugi::parse_default | pugi::parse_ws_pcdata,
			pugi::encoding_utf8))
		return false;
	pugi::xml_node kept = xml.document_element();
	if (!kept)
		return false;

	// "id\ttype\ttarget\texternal" per line.
	std::map<std::string, std::string> ids;
	const char* line = links.String();
	while (*line != '\0') {
		const char* next = strchr(line, '\n');
		std::string entry = next != NULL ? std::string(line, next - line)
			: std::string(line);
		line = next != NULL ? next + 1 : line + entry.size();
		size_t first = entry.find('\t');
		size_t second = first == std::string::npos ? first
			: entry.find('\t', first + 1);
		size_t third = second == std::string::npos ? second
			: entry.find('\t', second + 1);
		if (third == std::string::npos)
			return false;
		Relationship relationship;
		relationship.id = "rId" + number(static_cast<long>(fRelationships->size()) + 1);
		relationship.type = entry.substr(first + 1, second - first - 1);
		relationship.external = entry.substr(third + 1) == "1";
		std::string target = entry.substr(second + 1, third - second - 1);
		relationship.target = relationship.external ? target
			: from_word_folder(target);
		fRelationships->push_back(relationship);
		ids[entry.substr(0, first)] = relationship.id;
	}
	struct Ids : pugi::xml_tree_walker {
		std::map<std::string, std::string>* ids;

		virtual bool for_each(pugi::xml_node& node)
		{
			for (pugi::xml_attribute attribute = node.first_attribute();
					attribute; attribute = attribute.next_attribute()) {
				const char* name = attribute.name();
				if (strncmp(name, "r:", 2) != 0
					&& strcmp(name, "o:relid") != 0)
					continue;
				std::map<std::string, std::string>::const_iterator found
					= ids->find(attribute.value());
				if (found != ids->end())
					attribute = found->second.c_str();
			}
			return true;
		}
	} walker;
	walker.ids = &ids;
	kept.traverse(walker);

	std::vector<pugi::xml_node> nodes;
	for (pugi::xml_node child = kept.first_child(); child;
			child = child.next_sibling())
		nodes.push_back(parent.append_copy(child));
	pugi::xml_node root = parent.root().first_child();
	while (root && root.type() != pugi::node_element)
		root = root.next_sibling();
	merge_namespaces(root, kept, nodes);
	return true;
}


//! The kept parts the package (`owner` 'P') or the main document ('D')
//! related to, related again with their type.
/*!	Review 4.20: a kept part that is written back: a safe name that is
	not one of the parts Writan always writes itself. Its relationship is
	written only then, so none points to a part that is not there. (The
	parts Writan names itself, with _FreeName(), keep clear of kept ones.)
*/
static bool
kept_part_written(const char* path)
{
	static const char* kOwn[] = {
		"[content_types].xml", "_rels/.rels", "docprops/core.xml",
		"docprops/app.xml", "word/document.xml",
		"word/_rels/document.xml.rels", "word/styles.xml",
		"word/settings.xml", "word/numbering.xml", "word/comments.xml",
		"word/commentsextended.xml", "word/footnotes.xml",
		"word/endnotes.xml"
	};
	if (!is_safe_part_name(path))
		return false;
	std::string name = lower_case(path);
	for (size_t i = 0; i < sizeof(kOwn) / sizeof(kOwn[0]); i++) {
		if (name == kOwn[i])
			return false;
	}
	return true;
}


void
Writer::_KeptRelationships(char owner)
{
	for (int32 i = 0; i < fDocument.CountKeptParts(); i++) {
		BString format;
		BString path;
		BString reference;
		if (fDocument.GetKeptPart(i, &format, &path, NULL, &reference, NULL,
				NULL) != B_OK || format != "docx"
			|| reference.Length() < 3 || reference[0] != owner
			|| reference[1] != '\t' || !kept_part_written(path.String()))
			continue;
		Relationship relationship;
		relationship.id = "rId" + number(static_cast<long>(fRelationships->size()) + 1);
		relationship.type = reference.String() + 2;
		relationship.target = owner == 'P' ? std::string(path.String())
			: from_word_folder(path.String());
		relationship.external = false;
		fRelationships->push_back(relationship);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/docx/src/write/watermark.rs (run) and
// crates/wordmodel/src/settings.rs (Watermark::frame): the watermark is a
// VML text shape in each header, which Word draws behind every page. Two
// straight subpaths give the text its height; with one Word draws nothing.
void
Writer::_Watermark(pugi::xml_node root)
{
	watermark_format format;
	std::string text = fDocument.Watermark(&format);
	if (text.find_first_not_of(" \t") == std::string::npos
		|| fDocument.CountSections() == 0)
		return;
	size_t end = std::min(text.size(), (size_t)800);
	while (end < text.size() && (text[end] & 0xc0) == 0x80)
		end--;
	text.resize(end);
	int32 characters = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if ((text[i] & 0xc0) != 0x80)
			characters++;
	}

	const page_setup& page = fDocument.SectionAt(0)->PageSetup();
	float pageWidth = std::max(72.0f, std::min(4000.0f, page.width));
	float pageHeight = std::max(72.0f, std::min(4000.0f, page.height));
	bool diagonal = (format.flags & B_WATERMARK_DIAGONAL) != 0;
	float across = diagonal ? sqrtf(pageWidth * pageWidth
		+ pageHeight * pageHeight) : pageWidth;
	float width = format.width > 0 ? std::min(4000.0f, format.width)
		: std::max(36.0f, std::min(2000.0f, across * 0.5f));
	float height = format.height > 0 ? std::min(4000.0f, format.height)
		: std::max(12.0f, std::min(400.0f,
			width / (0.55f * std::max(1, static_cast<int>(characters)))));
	char style[512];
	snprintf(style, sizeof(style), "position:absolute;margin-left:0;"
		"margin-top:0;width:%.1fpt;height:%.1fpt;%sz-index:-251654144;"
		"mso-position-horizontal:center;"
		"mso-position-horizontal-relative:margin;"
		"mso-position-vertical:center;mso-position-vertical-relative:margin",
		width, height, diagonal ? "rotation:315;" : "");

	// The characters a quoted CSS string cannot carry are escaped.
	std::string font;
	for (const char* c = format.family; *c != '\0'; c++) {
		if ((unsigned char)*c < 0x20)
			continue;
		if (*c == '"')
			font += "\\22 ";
		else if (*c == ';')
			font += "\\3b ";
		else if (*c == ':')
			font += "\\3a ";
		else if (*c == '\\')
			font += "\\5c ";
		else
			font += *c;
	}
	if (font.find_first_not_of(' ') == std::string::npos)
		font = "Calibri";

	if (!root.attribute("xmlns:v"))
		root.append_attribute("xmlns:v") = "urn:schemas-microsoft-com:vml";
	if (!root.attribute("xmlns:o")) {
		root.append_attribute("xmlns:o")
			= "urn:schemas-microsoft-com:office:office";
	}
	pugi::xml_node paragraph = root.child("w:p");
	if (!paragraph)
		paragraph = root.prepend_child("w:p");
	pugi::xml_node properties = paragraph.child("w:pPr");
	pugi::xml_node run = properties
		? paragraph.insert_child_after("w:r", properties)
		: paragraph.prepend_child("w:r");
	run.append_child("w:rPr").append_child("w:noProof");
	pugi::xml_node picture = run.append_child("w:pict");
	// The shape type as Word writes it. With only the path (as in
	// craft-libs) Word counts a second, empty shape in the header.
	pugi::xml_node type = picture.append_child("v:shapetype");
	type.append_attribute("id") = "_x0000_t136";
	type.append_attribute("coordsize") = "21600,21600";
	type.append_attribute("o:spt") = "136";
	type.append_attribute("adj") = "10800";
	type.append_attribute("path") = "m@7,l@8,m@5,21600l@6,21600e";
	static const char* kFormulas[] = {
		"sum #0 0 10800", "prod #0 2 1", "sum 21600 0 @1", "sum 0 0 @2",
		"sum 21600 0 @3", "if @0 @3 0", "if @0 21600 @1", "if @0 0 @2",
		"if @0 @4 21600", "mid @5 @6", "mid @8 @5", "mid @7 @8",
		"mid @6 @7", "sum @6 0 @5"
	};
	pugi::xml_node formulas = type.append_child("v:formulas");
	for (size_t i = 0; i < sizeof(kFormulas) / sizeof(kFormulas[0]); i++)
		formulas.append_child("v:f").append_attribute("eqn") = kFormulas[i];
	pugi::xml_node typePath = type.append_child("v:path");
	typePath.append_attribute("textpathok") = "t";
	typePath.append_attribute("o:connecttype") = "custom";
	typePath.append_attribute("o:connectlocs")
		= "@9,0;@10,10800;@11,21600;@12,10800";
	typePath.append_attribute("o:connectangles") = "270,180,90,0";
	pugi::xml_node path = type.append_child("v:textpath");
	path.append_attribute("on") = "t";
	path.append_attribute("fitshape") = "t";
	pugi::xml_node handle = type.append_child("v:handles")
		.append_child("v:h");
	handle.append_attribute("position") = "#0,bottomRight";
	handle.append_attribute("xrange") = "6629,14971";
	pugi::xml_node lock = type.append_child("o:lock");
	lock.append_attribute("v:ext") = "edit";
	lock.append_attribute("text") = "t";
	lock.append_attribute("shapetype") = "t";
	pugi::xml_node shape = picture.append_child("v:shape");
	shape.append_attribute("id") = ("PowerPlusWaterMarkObject"
		+ number(++fWatermarkCount)).c_str();
	shape.append_attribute("type") = "#_x0000_t136";
	shape.append_attribute("style") = style;
	shape.append_attribute("o:allowincell") = "f";
	shape.append_attribute("fillcolor") = ("#" + hex(format.color)).c_str();
	shape.append_attribute("stroked") = "f";
	if (format.color.alpha < 255)
		shape.append_child("v:fill").append_attribute("opacity") = ".5";
	pugi::xml_node textPath = shape.append_child("v:textpath");
	textPath.append_attribute("style") = ("font-family:\"" + font
		+ "\";font-size:1pt").c_str();
	textPath.append_attribute("string") = text.c_str();
}
// SPDX-SnippetEnd


// #pragma mark - parts


std::string
Writer::_HeaderFooter(const BFlow* flow, bool header)
{
	Part part;
	std::string file = _FreeName("word/", header ? "header" : "footer",
		header ? fHeaderCount : fFooterCount, ".xml");
	part.name = "word/" + file;
	part.type = std::string(kTypeBase) + (header ? "header+xml"
		: "footer+xml");

	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, header ? "w:hdr" : "w:ftr");
	add_namespaces(root);
	Relationships* outer = fRelationships;
	fRelationships = &part.relationships;
	bool noNotes = fNoNotes;
	fNoNotes = true;
	_Flow(root, flow);
	fNoNotes = noNotes;
	fRelationships = outer;
	if (strcmp(root.last_child().name(), "w:p") != 0)
		root.append_child("w:p");
	if (header)
		_Watermark(root);
	part.content = save(xml);
	fParts.push_back(part);
	return _AddRelationship(header ? "header" : "footer", file);
}


void
Writer::_SectionProperties(pugi::xml_node sectPr, int32 index)
{
	const page_setup& page = fDocument.SectionAt(index)->PageSetup();
	struct Reference {
		const std::vector<std::string>*	ids;
		const char*						element;
		const char*						type;
	};
	Reference references[] = {
		{ &fHeaderFirstIDs, "w:headerReference", "first" },
		{ &fFooterFirstIDs, "w:footerReference", "first" },
		{ &fHeaderEvenIDs, "w:headerReference", "even" },
		{ &fFooterEvenIDs, "w:footerReference", "even" },
		{ &fHeaderIDs, "w:headerReference", "default" },
		{ &fFooterIDs, "w:footerReference", "default" }
	};
	for (size_t i = 0; i < sizeof(references) / sizeof(references[0]); i++) {
		if ((*references[i].ids)[index].empty())
			continue;
		pugi::xml_node reference = sectPr.append_child(references[i].element);
		reference.append_attribute("w:type") = references[i].type;
		reference.append_attribute("r:id")
			= (*references[i].ids)[index].c_str();
	}
	if ((page.flags & B_PAGE_TITLE) != 0)
		sectPr.append_child("w:titlePg");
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
	fHeaderFirstIDs.assign(sections, std::string());
	fFooterFirstIDs.assign(sections, std::string());
	fHeaderEvenIDs.assign(sections, std::string());
	fFooterEvenIDs.assign(sections, std::string());
	std::string emptyHeader;
	std::string emptyFooter;
	// A watermark is in the headers: every section gets one.
	bool hadHeader = fDocument.Watermark()[0] != '\0';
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
		if ((flags & B_PAGE_TITLE) != 0) {
			BFlow* header = section->Flow(B_HEADER_FIRST_FLOW);
			fHeaderFirstIDs[s] = _HeaderFooter(header, true);
			BFlow* footer = section->Flow(B_FOOTER_FIRST_FLOW);
			fFooterFirstIDs[s] = _HeaderFooter(footer, false);
		}
		if ((flags & B_PAGE_EVEN) != 0) {
			BFlow* header = section->Flow(B_HEADER_EVEN_FLOW);
			fHeaderEvenIDs[s] = _HeaderFooter(header, true);
			BFlow* footer = section->Flow(B_FOOTER_EVEN_FLOW);
			fFooterEvenIDs[s] = _HeaderFooter(footer, false);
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
		pugi::xml_node change = pPr.child("w:pPrChange");
		_SectionProperties(change ? pPr.insert_child_before("w:sectPr",
			change) : pPr.append_child("w:sectPr"), s);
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
		= number(round_measure(paragraph.line_spacing * 240)).c_str();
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
			// Review 1.10: what the reader takes from a style is written
			// back.
			paragraph_box(properties, a, mask);
			if ((mask & B_PARAGRAPH_FLAGS) != 0
				&& (a.flags & B_DONT_HYPHENATE) != 0)
				properties.append_child("w:suppressAutoHyphens");
			if ((mask & B_PARAGRAPH_FLAGS) != 0
				&& (a.flags & B_RIGHT_TO_LEFT) != 0)
				properties.append_child("w:bidi");
			if ((mask & (B_PARAGRAPH_SPACE_BEFORE | B_PARAGRAPH_SPACE_AFTER
					| B_PARAGRAPH_LINE_SPACING)) != 0) {
				pugi::xml_node s = properties.append_child("w:spacing");
				if ((mask & B_PARAGRAPH_SPACE_BEFORE) != 0)
					s.append_attribute("w:before") = twips(a.space_before).c_str();
				if ((mask & B_PARAGRAPH_SPACE_AFTER) != 0)
					s.append_attribute("w:after") = twips(a.space_after).c_str();
				if ((mask & B_PARAGRAPH_LINE_SPACING) != 0) {
					s.append_attribute("w:line")
						= number(round_measure(a.line_spacing * 240)).c_str();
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
			if ((mask & B_PARAGRAPH_FLAGS) != 0
				&& (a.flags & B_CONTEXTUAL_SPACING) != 0)
				properties.append_child("w:contextualSpacing");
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
			& (B_CHARACTER_ALL | B_CHARACTER_FLAGS | B_CHARACTER_SPACING
				| B_CHARACTER_POSITION), false);
	}

	// The title of a table of contents, when the document has no such
	// style of its own.
	bool hasHeading = false;
	for (std::map<int32, std::string>::const_iterator i = fStyleIDs.begin();
			i != fStyleIDs.end(); i++)
		hasHeading = hasHeading || i->second == "TOCHeading";
	if (fHasContents && !hasHeading) {
		pugi::xml_node style = root.append_child("w:style");
		style.append_attribute("w:type") = "paragraph";
		style.append_attribute("w:styleId") = "TOCHeading";
		set_value(style, "w:name", "TOC Heading");
		style.append_child("w:qFormat");
		pugi::xml_node spacing = style.append_child("w:pPr")
			.append_child("w:spacing");
		spacing.append_attribute("w:before") = "240";
		spacing.append_attribute("w:after") = "120";
		pugi::xml_node rPr = style.append_child("w:rPr");
		rPr.append_child("w:b");
		set_value(rPr, "w:sz", "32");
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
		"lowerRoman", "upperRoman", "decimalZero" };
	for (size_t i = 0; i < fLists.size(); i++) {
		list_format levels[B_LIST_LEVELS];
		if (fDocument.GetList(fLists[i], levels) != B_OK)
			default_list_format(levels, B_BULLET_LIST);
		pugi::xml_node abstract = root.append_child("w:abstractNum");
		abstract.append_attribute("w:abstractNumId") = number(static_cast<long>(i)).c_str();
		set_value(abstract, "w:multiLevelType", "hybridMultilevel");
		for (int32 l = 0; l < B_LIST_LEVELS; l++) {
			const list_format& format = levels[l];
			pugi::xml_node level = abstract.append_child("w:lvl");
			level.append_attribute("w:ilvl") = number(l).c_str();
			bool numbered = format.kind == B_NUMBERED_LIST;
			set_value(level, "w:start", number(numbered ? format.start : 1));
			set_value(level, "w:numFmt", numbered
				? kFormats[format.number_style >= 0
					&& format.number_style <= 5 ? format.number_style : 0]
				: "bullet");
			std::string text(format.text, strnlen(format.text,
				sizeof(format.text)));
			std::string label = format.pattern[0] != '\0'
				? std::string(format.pattern) : numbered
				? "%" + number(l + 1) + text : text;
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
		num.append_attribute("w:numId") = number(static_cast<long>(i) + 1).c_str();
		set_value(num, "w:abstractNumId", number(static_cast<long>(i)));
	}
	return save(xml);
}


std::string
Writer::_Settings() const
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w:settings");
	root.append_attribute("xmlns:w") = kW;
	// Before the notes, as CT_Settings orders them.
	if (fDocument.TrackChanges())
		root.append_child("w:trackRevisions");
	for (int32 s = 0; s < fDocument.CountSections(); s++) {
		if ((fDocument.SectionAt(s)->PageSetup().flags & B_PAGE_EVEN) != 0) {
			root.append_child("w:evenAndOddHeaders");
			break;
		}
	}
	if (fDocument.Hyphenation())
		root.append_child("w:autoHyphenation");
	// The separator lines of the notes, by their IDs in the notes parts.
	for (int32 i = 0; i < 2; i++) {
		if (!fNotesXML[i].document_element())
			continue;
		pugi::xml_node properties = root.append_child(i == 1
			? "w:endnotePr" : "w:footnotePr");
		const char* element = i == 1 ? "w:endnote" : "w:footnote";
		properties.append_child(element).append_attribute("w:id") = "-1";
		properties.append_child(element).append_attribute("w:id") = "0";
	}
	// Word 2013 and later, so Word does not open it in compatibility mode.
	pugi::xml_node setting = root.append_child("w:compat")
		.append_child("w:compatSetting");
	setting.append_attribute("w:name") = "compatibilityMode";
	setting.append_attribute("w:uri") = "http://schemas.microsoft.com/office/word";
	setting.append_attribute("w:val") = "15";
	return _MergedSettings(xml);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/docx/src/write/settings_merge.rs (OWNED, ORDER, merge,
// merge_compat): the settings part as read, with the settings Writan writes
// itself taken from `generated` and put where CT_Settings orders them.

// What Writan reads and writes in w:settings.
static const char* kOwnedSettings[] = {
	"w:trackRevisions", "w:autoHyphenation", "w:evenAndOddHeaders",
	"w:footnotePr", "w:endnotePr", NULL
};

// CT_Settings (ECMA-376 17.15.1.78), in order.
static const char* kSettingsOrder[] = {
	"w:writeProtection", "w:view", "w:zoom", "w:removePersonalInformation",
	"w:removeDateAndTime", "w:doNotDisplayPageBoundaries",
	"w:displayBackgroundShape", "w:printPostScriptOverText",
	"w:printFractionalCharacterWidth", "w:printFormsData",
	"w:embedTrueTypeFonts", "w:embedSystemFonts", "w:saveSubsetFonts",
	"w:saveFormsData", "w:mirrorMargins", "w:alignBordersAndEdges",
	"w:bordersDoNotSurroundHeader", "w:bordersDoNotSurroundFooter",
	"w:gutterAtTop", "w:hideSpellingErrors", "w:hideGrammaticalErrors",
	"w:activeWritingStyle", "w:proofState", "w:formsDesign",
	"w:attachedTemplate", "w:linkStyles", "w:stylePaneFormatFilter",
	"w:stylePaneSortMethod", "w:documentType", "w:mailMerge",
	"w:revisionView", "w:trackRevisions", "w:doNotTrackMoves",
	"w:doNotTrackFormatting", "w:documentProtection",
	"w:autoFormatOverride", "w:styleLockTheme", "w:styleLockQFSet",
	"w:defaultTabStop", "w:autoHyphenation", "w:consecutiveHyphenLimit",
	"w:hyphenationZone", "w:doNotHyphenateCaps", "w:showEnvelope",
	"w:summaryLength", "w:clickAndTypeStyle", "w:defaultTableStyle",
	"w:evenAndOddHeaders", "w:bookFoldRevPrinting", "w:bookFoldPrinting",
	"w:bookFoldPrintingSheets", "w:drawingGridHorizontalSpacing",
	"w:drawingGridVerticalSpacing", "w:displayHorizontalDrawingGridEvery",
	"w:displayVerticalDrawingGridEvery",
	"w:doNotUseMarginsForDrawingGridOrigin", "w:drawingGridHorizontalOrigin",
	"w:drawingGridVerticalOrigin", "w:doNotShadeFormData",
	"w:noPunctuationKerning", "w:characterSpacingControl",
	"w:printTwoOnOne", "w:strictFirstAndLastChars", "w:noLineBreaksAfter",
	"w:noLineBreaksBefore", "w:savePreviewPicture",
	"w:doNotValidateAgainstSchema", "w:saveInvalidXml",
	"w:ignoreMixedContent", "w:alwaysShowPlaceholderText",
	"w:doNotDemarcateInvalidXml", "w:saveXmlDataOnly",
	"w:useXSLTWhenSaving", "w:saveThroughXslt", "w:showXMLTags",
	"w:alwaysMergeEmptyNamespace", "w:updateFields", "w:hdrShapeDefaults",
	"w:footnotePr", "w:endnotePr", "w:compat", "w:docVars", "w:rsids",
	"m:mathPr", "w:attachedSchema", "w:themeFontLang", "w:clrSchemeMapping",
	"w:doNotIncludeSubdocsInStats", "w:doNotAutoCompressPictures",
	"w:forceUpgrade", "w:captions", "w:readModeInkLockDown",
	"w:smartTagType", "sl:schemaLibrary", "w:shapeDefaults",
	"w:doNotEmbedSmartTags", "w:decimalSymbol", "w:listSeparator", NULL
};


static bool
in_list(const char* name, const char* const* list)
{
	for (int32 i = 0; list[i] != NULL; i++) {
		if (strcmp(name, list[i]) == 0)
			return true;
	}
	return false;
}


static int32
settings_rank(const char* name)
{
	int32 i = 0;
	for (; kSettingsOrder[i] != NULL; i++) {
		if (strcmp(name, kSettingsOrder[i]) == 0)
			break;
	}
	return i;
}


std::string
Writer::_MergedSettings(const pugi::xml_document& generated) const
{
	std::string path;
	std::string data;
	pugi::xml_document xml;
	if (!_KeptPart("settings", &path, &data)
		|| lower_case(path.c_str()) != "word/settings.xml"
		|| !xml.load_buffer(data.data(), data.size(),
			pugi::parse_default | pugi::parse_declaration
				| pugi::parse_ws_pcdata, pugi::encoding_utf8))
		return save(generated);
	pugi::xml_node root = xml.document_element();
	if (strcmp(root.name(), "w:settings") != 0
		|| strcmp(root.attribute("xmlns:w").value(), kW) != 0)
		return save(generated);
	pugi::xml_node own = generated.document_element();

	std::vector<pugi::xml_node> gone;
	for (pugi::xml_node child = root.first_child(); child;
			child = child.next_sibling()) {
		if (in_list(child.name(), kOwnedSettings))
			gone.push_back(child);
	}
	for (size_t i = 0; i < gone.size(); i++)
		root.remove_child(gone[i]);

	// In w:compat Writan only sets the compatibility mode.
	pugi::xml_node compat = root.child("w:compat");
	if (compat) {
		for (pugi::xml_node setting = compat.child("w:compatSetting");
				setting; setting = setting.next_sibling("w:compatSetting")) {
			if (strcmp(setting.attribute("w:name").value(),
					"compatibilityMode") == 0) {
				compat.remove_child(setting);
				break;
			}
		}
		compat.append_copy(own.child("w:compat").child("w:compatSetting"));
	}
	for (pugi::xml_node child = own.first_child(); child;
			child = child.next_sibling()) {
		if (compat && strcmp(child.name(), "w:compat") == 0)
			continue;
		int32 rank = settings_rank(child.name());
		pugi::xml_node before = root.first_child();
		while (before && (before.type() != pugi::node_element
				|| settings_rank(before.name()) <= rank))
			before = before.next_sibling();
		if (before)
			root.insert_copy_before(child, before);
		else
			root.append_copy(child);
	}
	return save(xml);
}
// SPDX-SnippetEnd


/*!	Review 4.20: the namespace of an element's name, from the xmlns
	declarations of it and its parents: a file may use other prefixes than
	Writan does.
*/
static std::string
element_namespace(pugi::xml_node node, const char* name)
{
	const char* colon = strchr(name, ':');
	std::string attribute = colon == NULL ? std::string("xmlns")
		: "xmlns:" + std::string(name, colon - name);
	for (pugi::xml_node level = node; level; level = level.parent()) {
		pugi::xml_attribute declared = level.attribute(attribute.c_str());
		if (declared)
			return declared.value();
	}
	return std::string();
}


static const char*
local_name(const char* name)
{
	const char* colon = strchr(name, ':');
	return colon != NULL ? colon + 1 : name;
}


//! `node` is the element `name` names in `scope` (Writan's own part).
static bool
same_element(pugi::xml_node node, pugi::xml_node scope, const char* name)
{
	return strcmp(local_name(node.name()), local_name(name)) == 0
		&& element_namespace(node, node.name())
			== element_namespace(scope, name);
}


/*!	A metadata part as read (`reference` "core" or "app"), without the
	elements in `owned`, which come from `generated`.
*/
static std::string
merged_properties(const std::string& data, const pugi::xml_document& generated,
	const char* const* owned)
{
	pugi::xml_document xml;
	pugi::xml_node own = generated.document_element();
	if (!xml.load_buffer(data.data(), data.size(),
			pugi::parse_default | pugi::parse_ws_pcdata, pugi::encoding_utf8)
		|| !same_element(xml.document_element(), own, own.name()))
		return save(generated);
	pugi::xml_node root = xml.document_element();
	std::vector<pugi::xml_node> gone;
	for (pugi::xml_node child = root.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		for (int32 i = 0; owned[i] != NULL; i++) {
			if (same_element(child, own, owned[i])) {
				gone.push_back(child);
				break;
			}
		}
	}
	for (size_t i = 0; i < gone.size(); i++)
		root.remove_child(gone[i]);
	for (pugi::xml_attribute attribute = own.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		if (!root.attribute(attribute.name()))
			root.append_attribute(attribute.name()) = attribute.value();
	}
	for (pugi::xml_node child = own.first_child(); child;
			child = child.next_sibling())
		root.append_copy(child);
	pugi::xml_document out;
	pugi::xml_node declaration = out.append_child(pugi::node_declaration);
	declaration.append_attribute("version") = "1.0";
	declaration.append_attribute("encoding") = "UTF-8";
	declaration.append_attribute("standalone") = "yes";
	out.append_copy(root);
	return save(out);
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
	if (fDocument.Subject()[0] != '\0')
		root.append_child("dc:subject").text() = fDocument.Subject();
	if (fDocument.Keywords()[0] != '\0')
		root.append_child("cp:keywords").text() = fDocument.Keywords();
	static const char* kOwned[] = { "dc:title", "dc:creator", "dc:language",
		"dc:subject", "cp:keywords", NULL };
	std::string kept;
	if (_KeptPart("core", NULL, &kept))
		return merged_properties(kept, xml, kOwned);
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
	// Counts that no longer hold after an edit go; Word counts again.
	static const char* kOwned[] = { "Application", "AppVersion", "Pages",
		"Words", "Characters", "CharactersWithSpaces", "Lines", "Paragraphs",
		"TotalTime", NULL };
	std::string kept;
	if (_KeptPart("app", NULL, &kept))
		return merged_properties(kept, xml, kOwned);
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
		if (relationships[i].external)
			node.append_attribute("TargetMode") = "External";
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
	for (size_t i = 0; i < fKeptTypes.size(); i++)
		Override::Add(root, fKeptTypes[i].first, fKeptTypes[i].second);
	return save(xml);
}


// #pragma mark - tracked changes and comments (round 6)


static std::string
iso_time(time_t when)
{
	if (when <= 0)
		when = time(NULL);
	struct tm parts;
	gmtime_r(&when, &parts);
	char text[32];
	strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &parts);
	return text;
}


//! w:id, w:author and w:date of a revision.
void
Writer::_Revision(pugi::xml_node node, int32 change)
{
	BString author;
	time_t when = 0;
	fDocument.GetChange(change, NULL, &author, &when);
	node.append_attribute("w:id") = number(fRevisionID++).c_str();
	node.append_attribute("w:author") = author.String();
	node.append_attribute("w:date") = iso_time(when).c_str();
}


//! Where the runs of text with `change` go: in a w:ins or w:del of their
//! own, else `parent`.
pugi::xml_node
Writer::_ChangeWrapper(pugi::xml_node parent, int32 change)
{
	uint32 what = 0;
	if (change == 0
		|| fDocument.GetChange(change, &what, NULL, NULL) != B_OK
		|| (what & (B_CHANGE_INSERT | B_CHANGE_DELETE)) == 0)
		return parent;
	pugi::xml_node wrapper = parent.append_child(
		(what & B_CHANGE_DELETE) != 0 ? "w:del" : "w:ins");
	_Revision(wrapper, change);
	return wrapper;
}


//! A run's deleted text is w:delText; a change of its look is a
//! w:rPrChange with the look before, last in its w:rPr.
void
Writer::_FormatChange(pugi::xml_node run, const character_attributes& a,
	bool styled)
{
	uint32 what = 0;
	if (!run || a.change == 0
		|| fDocument.GetChange(a.change, &what, NULL, NULL) != B_OK)
		return;
	if ((what & B_CHANGE_DELETE) != 0) {
		for (pugi::xml_node t = run.child("w:t"); t;
				t = t.next_sibling("w:t"))
			t.set_name("w:delText");
	}
	character_attributes before;
	if ((what & B_CHANGE_FORMAT) == 0
		|| !fDocument.GetChangeFormat(a.change, &before))
		return;
	pugi::xml_node rPr = run.child("w:rPr");
	if (!rPr)
		rPr = run.prepend_child("w:rPr");
	pugi::xml_node change = rPr.append_child("w:rPrChange");
	_Revision(change, a.change);
	_RunProperties(change, before, _RunMask(before, styled));
	if (!change.child("w:rPr"))
		change.append_child("w:rPr");
}


//! Every w:r _Text() added after `last` (review 1.11): mixed right to left
//! and left to right text is more than one.
void
Writer::_FormatChanges(pugi::xml_node into, pugi::xml_node last,
	const character_attributes& a, bool styled)
{
	for (pugi::xml_node run = last ? last.next_sibling() : into.first_child();
			run; run = run.next_sibling()) {
		if (strcmp(run.name(), "w:r") == 0)
			_FormatChange(run, a, styled);
	}
}


std::string
Writer::_CommentID(int32 id)
{
	std::map<int32, std::string>::iterator found = fCommentIDs.find(id);
	if (found != fCommentIDs.end())
		return found->second;
	std::string word = number(static_cast<long>(fCommentIDs.size()));
	fCommentIDs[id] = word;
	fCommentOrder.push_back(id);
	return word;
}


/*!	The start or end of a comment. Word marks each reply as its parent; the
	end is followed by a reference to each.
*/
void
Writer::_CommentMark(pugi::xml_node paragraph, const character_attributes& a)
{
	// Word has no comments in headers, footers, notes or text boxes.
	if (fNoNotes || fDocument.GetComment(a.field_target, NULL, NULL, NULL,
			NULL, NULL) != B_OK)
		return;
	std::vector<int32> ids(1, a.field_target);
	for (int32 i = 0; i < fDocument.CountComments(); i++) {
		int32 reply = fDocument.CommentIDAt(i);
		int32 parent = 0;
		if (fDocument.GetComment(reply, NULL, NULL, NULL, &parent, NULL)
				== B_OK && parent == a.field_target)
			ids.push_back(reply);
	}
	bool start = a.field == B_FIELD_COMMENT_START;
	for (size_t i = 0; i < ids.size(); i++) {
		paragraph.append_child(start ? "w:commentRangeStart"
			: "w:commentRangeEnd").append_attribute("w:id")
			= _CommentID(ids[i]).c_str();
	}
	if (start)
		return;
	for (size_t i = 0; i < ids.size(); i++) {
		pugi::xml_node run = paragraph.append_child("w:r");
		set_value(run.append_child("w:rPr"), "w:rStyle",
			"CommentReference");
		run.append_child("w:commentReference").append_attribute("w:id")
			= _CommentID(ids[i]).c_str();
	}
}


static std::string
para_id(int32 index)
{
	// Below 0x80000000, as Word wants it.
	char text[16];
	snprintf(text, sizeof(text), "%08X", 0x10000000 + index);
	return text;
}


static std::string
initials(const BString& name)
{
	std::string result;
	bool next = true;
	for (int32 i = 0; i < name.Length() && result.size() < 8; i++) {
		unsigned char c = static_cast<unsigned char>(name[i]);
		if (c == ' ')
			next = true;
		else if (next && c < 0x80) {
			result += static_cast<char>(toupper(c));
			next = false;
		} else
			next = false;
	}
	return result;
}


//! comments.xml: each comment that has its place in the body.
std::string
Writer::_Comments()
{
	if (fCommentOrder.empty())
		return std::string();
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w:comments");
	add_namespaces(root);
	root.append_attribute("xmlns:w14")
		= "http://schemas.microsoft.com/office/word/2010/wordml";
	// w14 is not in ECMA-376: a reader without it skips the paraIds.
	root.append_attribute("xmlns:mc")
		= "http://schemas.openxmlformats.org/markup-compatibility/2006";
	root.append_attribute("mc:Ignorable") = "w14";
	for (size_t i = 0; i < fCommentOrder.size(); i++) {
		BString author;
		BString text;
		time_t when = 0;
		fDocument.GetComment(fCommentOrder[i], &author, &when, &text, NULL,
			NULL);
		pugi::xml_node comment = root.append_child("w:comment");
		comment.append_attribute("w:id") = _CommentID(fCommentOrder[i])
			.c_str();
		comment.append_attribute("w:author") = author.String();
		comment.append_attribute("w:date") = iso_time(when).c_str();
		comment.append_attribute("w:initials") = initials(author).c_str();
		// One paragraph per line; the last one carries the comment's
		// paraId.
		std::string all = text.String();
		size_t start = 0;
		pugi::xml_node p;
		do {
			size_t end = all.find('\n', start);
			if (end == std::string::npos)
				end = all.size();
			p = comment.append_child("w:p");
			set_value(p.append_child("w:pPr"), "w:pStyle", "CommentText");
			if (start == 0) {
				pugi::xml_node mark = p.append_child("w:r");
				set_value(mark.append_child("w:rPr"), "w:rStyle",
					"CommentReference");
				mark.append_child("w:annotationRef");
			}
			pugi::xml_node t = p.append_child("w:r").append_child("w:t");
			t.append_attribute("xml:space") = "preserve";
			t.text() = all.substr(start, end - start).c_str();
			start = end + 1;
		} while (start <= all.size());
		p.prepend_attribute("w14:textId") = "77777777";
		p.prepend_attribute("w14:paraId") = para_id(static_cast<int32>(i)).c_str();
	}
	return save(xml);
}


//! commentsExtended.xml: replies and resolved comments (Word 2013).
std::string
Writer::_CommentsExtended()
{
	pugi::xml_document xml;
	pugi::xml_node root = start_part(xml, "w15:commentsEx");
	root.append_attribute("xmlns:w15")
		= "http://schemas.microsoft.com/office/word/2012/wordml";
	root.append_attribute("xmlns:mc")
		= "http://schemas.openxmlformats.org/markup-compatibility/2006";
	root.append_attribute("mc:Ignorable") = "w15";
	for (size_t i = 0; i < fCommentOrder.size(); i++) {
		int32 parent = 0;
		bool resolved = false;
		fDocument.GetComment(fCommentOrder[i], NULL, NULL, NULL, &parent,
			&resolved);
		pugi::xml_node node = root.append_child("w15:commentEx");
		node.append_attribute("w15:paraId") = para_id(static_cast<int32>(i)).c_str();
		if (parent != 0) {
			for (size_t p = 0; p < fCommentOrder.size(); p++) {
				if (fCommentOrder[p] == parent) {
					node.append_attribute("w15:paraIdParent")
						= para_id(static_cast<int32>(p)).c_str();
					break;
				}
			}
		}
		node.append_attribute("w15:done") = resolved ? "1" : "0";
	}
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
	_Notes(0);
	_Notes(1);
	std::string comments = _Comments();
	if (!comments.empty()) {
		Part part;
		part.name = "word/comments.xml";
		part.type = std::string(kTypeBase) + "comments+xml";
		part.content = comments;
		fParts.push_back(part);
		_AddRelationship("comments", "comments.xml");
		part.name = "word/commentsExtended.xml";
		part.type = std::string(kTypeBase) + "commentsExtended+xml";
		part.content = _CommentsExtended();
		fParts.push_back(part);
		Relationship extended;
		extended.id = "rId" + number(static_cast<long>(fRelationships->size()) + 1);
		extended.type = "http://schemas.microsoft.com/office/2011/"
			"relationships/commentsExtended";
		extended.target = "commentsExtended.xml";
		extended.external = false;
		fRelationships->push_back(extended);
	}
	_KeptRelationships('D');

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
	core.external = false;
	package.push_back(core);
	fRelationships = &package;
	_KeptRelationships('P');
	fRelationships = &fDocumentRelationships;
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
			// "word/charts/chart1.xml" -> "word/charts/_rels/chart1.xml.rels"
			size_t slash = fParts[i].name.rfind('/');
			entry.name = fParts[i].name.substr(0, slash + 1) + "_rels/"
				+ fParts[i].name.substr(slash + 1) + ".rels";
			entry.data = _Relationships(fParts[i].relationships);
			entries.push_back(entry);
		}
	}

	// The parts kept as read, under their own names; a part Writan writes
	// itself wins.
	std::set<std::string> taken;
	for (size_t i = 0; i < entries.size(); i++)
		taken.insert(lower_case(entries[i].name.c_str()));
	for (size_t i = 0; i < fMedia.size(); i++)
		taken.insert(lower_case(fMedia[i].name.c_str()));
	for (int32 i = 0; i < fDocument.CountKeptParts(); i++) {
		BString format;
		BString path;
		BString type;
		BString reference;
		const void* data;
		size_t size;
		if (fDocument.GetKeptPart(i, &format, &path, &type, &reference, &data,
				&size) != B_OK || format != "docx" || reference == "core"
			|| reference == "app" || reference == "settings"
			|| !kept_part_written(path.String())
			|| taken.count(lower_case(path.String())) != 0)
			continue;
		taken.insert(lower_case(path.String()));
		entry.name = path.String();
		entry.data.assign(data != NULL ? reinterpret_cast<const char*>(data) : "", size);
		entries.push_back(entry);
		if (type.Length() > 0 && !ends_with(lower_case(path.String()), ".rels"))
			fKeptTypes.push_back(std::make_pair(entry.name, type.String()));
	}
	entries[0].data = _ContentTypes();

	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	if (!mz_zip_writer_init_heap(&zip, 0, 64 * 1024))
		return B_NO_MEMORY;
	// Names are ASCII. Sizes go in the local header. Deflate already says
	// version 20, which is why Word opens a DOCX from before this change;
	// a stored entry used to say version 0, and that is what Word refuses
	// (an ODT mimetype). Pictures stay deflated at the fastest level.
	const mz_uint packed = MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE
		| MZ_ZIP_FLAG_ASCII_FILENAME;
	bool ok = true;
	for (size_t i = 0; ok && i < entries.size(); i++) {
		ok = mz_zip_writer_add_mem_ex_v2(&zip, entries[i].name.c_str(),
			entries[i].data.data(), entries[i].data.size(), NULL, 0,
			MZ_DEFAULT_LEVEL | packed, 0, 0, NULL, NULL, 0, NULL, 0);
	}
	for (size_t i = 0; ok && i < fMedia.size(); i++) {
		ok = mz_zip_writer_add_mem_ex_v2(&zip, fMedia[i].name.c_str(),
			fMedia[i].data.data(), fMedia[i].data.size(), NULL, 0,
			MZ_BEST_SPEED | packed, 0, 0, NULL, NULL, 0, NULL, 0);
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
	return static_cast<size_t>(written) == size ? B_OK : B_IO_ERROR;
}


}	// namespace


void
Writer::SetPages(const BMessage* pages)
{
	if (pages == NULL)
		return;
	int32 section;
	int32 block;
	int32 page;
	for (int32 i = 0; pages->FindInt32(R5_DOCUMENT_PAGES_HEADING_SECTION, i,
				&section) == B_OK
			&& pages->FindInt32(R5_DOCUMENT_PAGES_HEADING_BLOCK, i, &block)
				== B_OK
			&& pages->FindInt32(R5_DOCUMENT_PAGES_HEADING_PAGE, i, &page)
				== B_OK; i++)
		fHeadingPages[std::make_pair(section, block)] = page;
	int32 bookmark;
	for (int32 i = 0; pages->FindInt32(R5_DOCUMENT_PAGES_BOOKMARK, i,
				&bookmark) == B_OK
			&& pages->FindInt32(R5_DOCUMENT_PAGES_BOOKMARK_PAGE, i, &page)
				== B_OK; i++)
		fBookmarkPages[bookmark] = page;
}


status_t
document_to_docx(const BDocument& document, BPositionIO& target,
	const BMessage* pages)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Writer writer(document);
	writer.SetPages(pages);
	return writer.Write(target);
}
