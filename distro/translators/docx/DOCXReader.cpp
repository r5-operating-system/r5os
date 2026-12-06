/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads a Word document (ECMA-376 Part 1, WordprocessingML) into a Document
 * Kit document: paragraphs and runs with their properties, the document
 * defaults, paragraph and character styles with what they are based on,
 * theme fonts, lists from numbering.xml, tabs, line and page breaks, PAGE and
 * NUMPAGES fields, tables (column widths, merged cells, header rows, shading,
 * borders), pictures, the sections with their page setup, columns, header
 * and footer, and the title, author and language. Links, bookmarks, notes,
 * tables of contents, shapes, charts and equations (round 8) are read too.
 * Tracked changes and comments are named in r5:lost and left out.
 */


#include "DOCX.h"

#include <Message.h>
#include <String.h>

#include <document/ChartBlock.h>
#include <document/DocumentLimits.h>
#include <document/ContentsBlock.h>
#include <document/Equation.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/ShapeBlock.h>
#include <document/Style.h>
#include <document/Table.h>

#include <algorithm>
#include <ctype.h>
#include <map>
#include <math.h>
#include <new>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <strings.h>
#include <string>
#include <vector>

#include "Measure.h"
#include "miniz.h"
#include "ZipRead.h"
#include <memory>
#include "pugixml.hpp"


using namespace BDocumentKit;


// #pragma mark - identify


static size_t
read_at(void* opaque, mz_uint64 offset, void* buffer, size_t size)
{
	BPositionIO* source = static_cast<BPositionIO*>(opaque);
	ssize_t read = source->ReadAt(static_cast<off_t>(offset), buffer, size);
	return read < 0 ? 0 : static_cast<size_t>(read);
}


static bool
names_word_main_part(const char* types, size_t size)
{
	static const char* kMainTypes[] = {
		"wordprocessingml.document.main+xml",
		"wordprocessingml.template.main+xml",
		"ms-word.document.macroEnabled.main+xml",
		"ms-word.template.macroEnabledTemplate.main+xml"
	};
	std::string text(types, size);
	for (size_t i = 0; i < sizeof(kMainTypes) / sizeof(kMainTypes[0]); i++) {
		if (text.find(kMainTypes[i]) != std::string::npos)
			return true;
	}
	return false;
}


bool
is_docx(BPositionIO& source)
{
	uint8 head[4];
	if (source.ReadAt(0, head, sizeof(head)) != sizeof(head)
		|| head[0] != 'P' || head[1] != 'K' || head[2] != 3 || head[3] != 4) {
		source.Seek(0, SEEK_SET);
		return false;
	}
	off_t size = source.Seek(0, SEEK_END);
	source.Seek(0, SEEK_SET);
	if (size <= 0)
		return false;

	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	zip.m_pRead = read_at;
	zip.m_pIO_opaque = &source;
	if (!mz_zip_reader_init(&zip, static_cast<mz_uint64>(size), 0))
		return false;
	bool result = false;
	int index = mz_zip_reader_locate_file(&zip, "[Content_Types].xml", NULL, 0);
	mz_zip_archive_file_stat stat;
	if (index >= 0 && mz_zip_reader_file_stat(&zip, index, &stat)
		&& stat.m_uncomp_size < 1024 * 1024) {
		size_t length = 0;
		void* types = mz_zip_reader_extract_to_heap(&zip, index, &length, 0);
		if (types != NULL) {
			result = names_word_main_part(reinterpret_cast<const char*>(types), length);
			mz_free(types);
		}
	}
	mz_zip_reader_end(&zip);
	source.Seek(0, SEEK_SET);
	return result;
}


namespace {


// #pragma mark - values


// What a w:val of an on/off property means: absent is on.
static bool
is_on(pugi::xml_node node)
{
	const char* value = node.attribute("w:val").value();
	return strcmp(value, "0") != 0 && strcasecmp(value, "false") != 0
		&& strcasecmp(value, "off") != 0 && strcasecmp(value, "none") != 0;
}


static float twips_value(pugi::xml_attribute attribute, float fallback);


// A measure in twentieths of a point; `fallback` for one that is not
// finite or past the largest page.
static float
twips(pugi::xml_attribute attribute, float fallback)
{
	return finite_measure(twips_value(attribute, fallback), fallback);
}


static float
twips_value(pugi::xml_attribute attribute, float fallback)
{
	const char* value = attribute.value();
	if (value[0] == '\0')
		return fallback;
	char* end = NULL;
	float number = strtof(value, &end);
	if (end == value)
		return fallback;
	// Strict files may give units.
	if (strncmp(end, "pt", 2) == 0)
		return number;
	if (strncmp(end, "in", 2) == 0)
		return number * 72.0f;
	if (strncmp(end, "cm", 2) == 0)
		return number * 72.0f / 2.54f;
	if (strncmp(end, "mm", 2) == 0)
		return number * 72.0f / 25.4f;
	return number / 20.0f;
}


static float
emu(pugi::xml_attribute attribute, float fallback)
{
	const char* value = attribute.value();
	if (value[0] == '\0')
		return fallback;
	return finite_measure(static_cast<float>(strtod(value, NULL) / 12700.0),
		fallback);
}


static bool
hex_color(const char* value, rgb_color* color)
{
	if (value == NULL || strlen(value) != 6)
		return false;
	for (int i = 0; i < 6; i++) {
		if (!isxdigit(static_cast<unsigned char>(value[i])))
			return false;
	}
	unsigned long number = strtoul(value, NULL, 16);
	*color = make_color((number >> 16) & 0xff, (number >> 8) & 0xff,
		number & 0xff, 255);
	return true;
}


// The colours of w:highlight (ECMA-376 Part 1, 17.18.40).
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


static const char*
local_name(const char* name)
{
	const char* colon = strchr(name, ':');
	return colon != NULL ? colon + 1 : name;
}


// A child by its name without the prefix, for parts whose prefixes vary
// (docProps/core.xml).
static pugi::xml_node
child_local(pugi::xml_node node, const char* name)
{
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_element
			&& strcmp(local_name(child.name()), name) == 0)
			return child;
	}
	return pugi::xml_node();
}


static bool
ends_with(const std::string& text, const char* end)
{
	size_t length = strlen(end);
	return text.size() >= length
		&& text.compare(text.size() - length, length, end) == 0;
}


// A part name from a relationship target, relative to the folder of the
// part the relationship belongs to.
static std::string
resolve_target(const std::string& folder, const char* target)
{
	std::string path;
	if (target[0] == '/')
		path = target + 1;
	else
		path = folder + target;
	// "word/../media/x.png" -> "media/x.png"
	std::vector<std::string> parts;
	size_t start = 0;
	while (start <= path.size()) {
		size_t slash = path.find('/', start);
		if (slash == std::string::npos)
			slash = path.size();
		std::string part = path.substr(start, slash - start);
		if (part == "..") {
			if (!parts.empty())
				parts.pop_back();
		} else if (!part.empty() && part != ".")
			parts.push_back(part);
		start = slash + 1;
	}
	std::string result;
	for (size_t i = 0; i < parts.size(); i++) {
		if (i > 0)
			result += '/';
		result += parts[i];
	}
	return result;
}


static std::string
folder_of(const std::string& part)
{
	size_t slash = part.rfind('/');
	return slash == std::string::npos ? std::string()
		: part.substr(0, slash + 1);
}


static const char*
mime_from_name(const std::string& path)
{
	size_t dot = path.rfind('.');
	if (dot == std::string::npos)
		return "";
	const char* extension = path.c_str() + dot;
	static const struct { const char* extension; const char* type; } kTypes[]
		= {
		{ ".png", "image/png" },
		{ ".jpg", "image/jpeg" },
		{ ".jpeg", "image/jpeg" },
		{ ".jpe", "image/jpeg" },
		{ ".gif", "image/gif" },
		{ ".bmp", "image/bmp" },
		{ ".svg", "image/svg+xml" },
		{ ".webp", "image/webp" },
		{ ".tif", "image/tiff" },
		{ ".tiff", "image/tiff" }
	};
	for (size_t i = 0; i < sizeof(kTypes) / sizeof(kTypes[0]); i++) {
		if (strcasecmp(extension, kTypes[i].extension) == 0)
			return kTypes[i].type;
	}
	return "";
}


// #pragma mark - properties


struct TextProperties {
	character_attributes	attributes;
	uint32					mask;
	// Review 4.19: the B_CHAR_* flags this level sets or turns off; the
	// others come from the style below.
	uint32					flagMask;

	TextProperties() : attributes(), mask(0), flagMask(0) {}

	void Apply(const TextProperties& other)
	{
		const character_attributes& o = other.attributes;
		character_attributes& a = attributes;
		if (other.mask & B_CHARACTER_FAMILY)
			strlcpy(a.family, o.family, sizeof(a.family));
		static const uint32 kFaces[][2] = {
			{ B_CHARACTER_BOLD, B_BOLD_FACE },
			{ B_CHARACTER_ITALIC, B_ITALIC_FACE },
			{ B_CHARACTER_UNDERLINE, B_UNDERSCORE_FACE },
			{ B_CHARACTER_STRIKEOUT, B_STRIKEOUT_FACE }
		};
		for (int i = 0; i < 4; i++) {
			if (other.mask & kFaces[i][0])
				a.face = (a.face & ~kFaces[i][1]) | (o.face & kFaces[i][1]);
		}
		if (other.mask & B_CHARACTER_SIZE)
			a.size = o.size;
		if (other.mask & B_CHARACTER_COLOR)
			a.color = o.color;
		if (other.mask & B_CHARACTER_HIGHLIGHT)
			a.highlight = o.highlight;
		if (other.mask & B_CHARACTER_LANGUAGE)
			strlcpy(a.language, o.language, sizeof(a.language));
		if (other.mask & B_CHARACTER_FLAGS) {
			a.flags = (a.flags & ~other.flagMask)
				| (o.flags & other.flagMask);
			flagMask |= other.flagMask;
		}
		if (other.mask & B_CHARACTER_SPACING)
			a.spacing = o.spacing;
		if (other.mask & B_CHARACTER_POSITION)
			a.position = o.position;
		mask |= other.mask;
	}
};


struct Tab {
	float	position;
	int32	kind;
	bool	clear;
};


struct ParagraphProperties {
	paragraph_attributes	attributes;
	uint32					mask;
	uint32					flagMask;
	float					lineHeightPoints;
		// an exact or at-least line height, made a multiple once the size
		// is known
	int32					numbering;		// w:numId, -1 unset
	int32					level;			// w:ilvl, -1 unset
	std::vector<Tab>		tabs;

	ParagraphProperties()
		:
		attributes(),
		mask(0),
		flagMask(0),
		lineHeightPoints(0),
		numbering(-1),
		level(-1)
	{
	}

	void Apply(const ParagraphProperties& other)
	{
		const paragraph_attributes& o = other.attributes;
		paragraph_attributes& a = attributes;
		if (other.mask & B_PARAGRAPH_ALIGNMENT)
			a.alignment = o.alignment;
		if (other.mask & B_PARAGRAPH_LINE_SPACING) {
			a.line_spacing = o.line_spacing;
			lineHeightPoints = other.lineHeightPoints;
		}
		if (other.mask & B_PARAGRAPH_SPACE_BEFORE)
			a.space_before = o.space_before;
		if (other.mask & B_PARAGRAPH_SPACE_AFTER)
			a.space_after = o.space_after;
		if (other.mask & B_PARAGRAPH_LEFT_INDENT)
			a.left_indent = o.left_indent;
		if (other.mask & B_PARAGRAPH_RIGHT_INDENT)
			a.right_indent = o.right_indent;
		if (other.mask & B_PARAGRAPH_FIRST_INDENT)
			a.first_line_indent = o.first_line_indent;
		if (other.mask & B_PARAGRAPH_SHADING)
			a.shading = o.shading;
		if (other.mask & B_PARAGRAPH_BORDER) {
			a.border = o.border;
			a.border_color = o.border_color;
			a.border_width = o.border_width;
		}
		a.flags = (a.flags & ~other.flagMask) | (o.flags & other.flagMask);
		flagMask |= other.flagMask;
		mask |= other.mask;
		if (other.numbering >= 0)
			numbering = other.numbering;
		if (other.level >= 0)
			level = other.level;
		for (size_t i = 0; i < other.tabs.size(); i++) {
			const Tab& tab = other.tabs[i];
			for (size_t j = 0; j < tabs.size(); j++) {
				if (fabsf(tabs[j].position - tab.position) < 0.5f) {
					tabs.erase(tabs.begin() + j);
					break;
				}
			}
			if (!tab.clear)
				tabs.push_back(tab);
		}
	}
};


struct Style {
	std::string				type;		// paragraph, character, table
	std::string				name;
	std::string				basedOn;
	std::string				next;
	bool					isDefault;
	TextProperties			text;
	ParagraphProperties		paragraph;
	pugi::xml_node			node;

	Style() : isDefault(false) {}
};


typedef std::map<std::string, Style> StyleMap;


struct Relationship {
	std::string				target;		// a part name, or a URL
	std::string				type;
	bool					external;
};


typedef std::map<std::string, Relationship> Relationships;


// A field between w:fldChar begin and end.
struct Field {
	int32					kind;		// document_field, for PAGE and NUMPAGES
	bool					result;		// after w:fldChar separate
	std::string				instruction;
	int32					target;		// of a cross-reference: the bookmark
	int32					form;		// reference_form
	int32					link;		// of HYPERLINK: the link of its result
};


// The header and footer a section names (w:headerReference, default).
struct SectionParts {
	std::string				header;		// relationship IDs, "" for none
	std::string				footer;
	std::string				headerFirst;
	std::string				footerFirst;
	std::string				headerEven;
	std::string				footerEven;
	bool					headerSet;
	bool					footerSet;
	bool					headerFirstSet;
	bool					footerFirstSet;
	bool					headerEvenSet;
	bool					footerEvenSet;
};


class Reader {
public:
								Reader(BDocument& document);

			status_t			Read(const void* data, size_t size);

private:
			bool				_Load(const std::string& name,
									pugi::xml_document& xml,
									bool keep = false);
			void				_LoadRelationships(const std::string& part,
									Relationships& relationships);
			std::string			_Target(const Relationships& relationships,
									const char* typeEnd) const;
			void				_ReadTheme(const std::string& part);
			void				_ReadText(pugi::xml_node properties,
									TextProperties& text);
			void				_ReadParagraph(pugi::xml_node properties,
									ParagraphProperties& paragraph);
			void				_ReadStyles(pugi::xml_node root);
			void				_ReadNumbering(pugi::xml_node root);
			void				_ReadMeta(pugi::xml_node core);
			void				_Resolve(const std::string& id,
									TextProperties* text,
									ParagraphProperties* paragraph,
									int32 depth = 0);
			void				_CreateStyles();
			int32				_List(int32 numbering);
			page_setup			_PageSetup(pugi::xml_node sectPr) const;
			void				_EndSection(pugi::xml_node sectPr,
									bool last);

			void				_Body(pugi::xml_node node);
			void				_Paragraph(pugi::xml_node node);
			void				_Inline(pugi::xml_node node,
									const TextProperties& text);
			void				_Run(pugi::xml_node run,
									const TextProperties& text);
			void				_RunContent(pugi::xml_node node,
									const TextProperties& text, bool hidden);
			void				_FieldChar(pugi::xml_node node,
									const TextProperties& text);
			bool				_InFieldCode() const;
			int32				_FieldKind(const std::string& instruction,
									Field* details);
			void				_EmitField(const Field& field,
									const TextProperties& text);
			void				_Break(uint32 flag);
			void				_Append(const char* text, size_t length,
									const TextProperties& properties);
			void				_Drawing(pugi::xml_node drawing);
			void				_AddBlock(BBlock* block);
			void				_Table(pugi::xml_node node);
			void				_CellFlow(pugi::xml_node node, BFlow* cell);
			pugi::xml_node		_TableBorders(pugi::xml_node table);
			void				_TableParagraph(pugi::xml_node table,
									ParagraphProperties* paragraph);
			void				_Flow(pugi::xml_node node, BFlow* flow);

			// Round 4b: links, bookmarks, notes, contents, shapes, charts
			// and Word's older VML drawings.
			int32				_Bookmark(const char* name);
			int32				_FieldLink() const;
			void				_ReadNotes(int32 kind);
			void				_Note(pugi::xml_node reference,
									const TextProperties& text, int32 kind);
			bool				_Contents(pugi::xml_node sdt);
			bool				_TrimFieldEnd(pugi::xml_node paragraph);
			pugi::xml_node		_ContentsField(pugi::xml_node paragraph,
									std::string* instruction);
			bool				_AddContents(const std::string& instruction,
									pugi::xml_node scope,
									const std::string& title);
			bool				_Color(pugi::xml_node parent,
									rgb_color* color) const;
			void				_ShapeLook(pugi::xml_node shape,
									shape_format* format) const;
			BImageBlock*		_Picture(const char* id) const;
			void				_Shape(pugi::xml_node shape,
									float width, float height,
									const char* alt);
			bool				_Chart(pugi::xml_node reference,
									float width, float height,
									const char* alt);
			void				_TextBoxFlow(pugi::xml_node content,
									BShapeBlock* shape);
			void				_Vml(pugi::xml_node pict, bool object);
			void				_Lose(const char* what);

			// Round 6: tracked changes and comments.
			int32				_Change(pugi::xml_node node, uint32 what);
			int32				_FormatChange(pugi::xml_node node,
									int32 change);
			void				_ReadComments();
			void				_CommentMark(const char* wordID,
									const TextProperties& text, bool start);

			// Format version 5: what Writan does not read, kept as read.
			void				_ReadContentTypes();
			std::string			_ContentType(const std::string& part) const;
			bool				_KeepPart(const std::string& part,
									const char* reference);
			bool				_KeepPartTree(const std::string& root,
									const char* reference);
			void				_KeepUnread(pugi::xml_node main,
									const Relationships& package);
			void				_KeepSettings(const std::string& part);
			int32				_KeepMarkup(pugi::xml_node first,
									pugi::xml_node last, const char* text,
									uint32 flags,
									pugi::xml_node also = pugi::xml_node());
			void				_AppendKept(int32 id, int32 field,
									const TextProperties& text);
			bool				_KeepField(pugi::xml_node begin,
									pugi::xml_node* last,
									const TextProperties& text);
			bool				_KeepSimpleField(pugi::xml_node field,
									const TextProperties& text);
			void				_KeepEquation(pugi::xml_node node,
									const TextProperties& text);
			void				_KeepControl(pugi::xml_node sdt,
									const TextProperties& text);
			bool				_KeepBlockControl(pugi::xml_node sdt);
			bool				_Watermark(pugi::xml_node shape);

public:
			const std::set<std::string>& Lost() const
			{
				if (fZipBudget.SkippedImage())
					fLost.insert("pictures");
				if (fZipBudget.SkippedPart())
					fLost.insert("parts");
				return fLost;
			}

private:
			BDocument&			fDocument;
			mz_zip_archive*		fZip;
			ZipBudget			fZipBudget;
			BSection*			fSection;
			BFlow*				fFlow;
			BParagraph*			fParagraph;
			bool				fFirstParagraph;
			uint32				fBreak;
				// B_PAGE_BREAK_BEFORE or B_COLUMN_BREAK_BEFORE for the text
				// that comes next
			int32				fDepth;
			bool				fTooDeep;
			std::string			fMajorFont;
			std::string			fMinorFont;
			StyleMap			fStyles;
			std::string			fDefaultParagraphStyle;
			std::string			fDefaultCharacterStyle;
			std::map<std::string, int32> fStyleIDs;
				// Word style ID -> document style
			std::map<int32, pugi::xml_node> fAbstracts;
			std::map<int32, pugi::xml_node> fNumbers;
			std::map<int32, int32> fLists;
				// w:numId -> document list
			pugi::xml_document	fNumberingXML;
			Relationships		fDocumentRelationships;
			const Relationships* fRelationships;
				// of the part being read: the body, a header or a footer
			std::vector<Field>	fFields;
			std::vector<SectionParts> fSectionParts;
			std::vector<BBlock*> fPendingImages;
			BImageBlock*		fLastImage;
			TextProperties		fBaseText;
			ParagraphProperties	fBaseParagraph;
			page_setup			fPage;
			std::map<std::string, rgb_color> fThemeColors;
			pugi::xml_document	fNotesXML[2];
			std::map<std::string, pugi::xml_node> fNoteNodes[2];
				// w:id -> w:footnote or w:endnote
			Relationships		fNoteRelationships[2];
			bool				fNotesRead[2];
			bool				fEvenPages;
			mutable std::set<std::string> fLost;
				// what Writan cannot keep, for the note in its window
			std::string			fLastChangeKey;
			int32				fLastChange;
				// a run of insertions or deletions of one author and time
				// is one change
			std::map<std::string, int32> fComments;
				// w:id -> document comment
			std::set<int32>		fReplies;
			std::set<int32>		fCommentsStarted;
			std::set<int32>		fCommentsEnded;
			std::map<std::string, std::string> fDefaultTypes;
				// [Content_Types].xml: extension -> type
			std::map<std::string, std::string> fOverrideTypes;
				// lower-case part name -> type
			std::set<std::string> fKeptParts;
			// Review 5.11: parts read with _Load(keep), so that keeping them
			// does not unpack them a second time.
			std::map<std::string, std::string> fExtracted;
				// lower-case
			std::string			fMainPart;
			int32				fPendingKept;
				// a block content control whose start goes into the next
				// paragraph
};


Reader::Reader(BDocument& document)
	:
	fDocument(document),
	fZip(NULL),
	fSection(NULL),
	fFlow(NULL),
	fParagraph(NULL),
	fFirstParagraph(true),
	fBreak(0),
	fDepth(0),
	fTooDeep(false),
	fRelationships(&fDocumentRelationships),
	fLastImage(NULL),
	fLastChange(0),
	fPendingKept(0)
{
	fNotesRead[0] = fNotesRead[1] = false;
	fEvenPages = false;
	fBaseText.attributes = document.DefaultAttributes();
	fBaseText.mask = B_CHARACTER_ALL;
	// Without w:docDefaults Word takes 10 points and single spacing with
	// no space between paragraphs (17.7.5).
	fBaseText.attributes.size = 10;
	fBaseParagraph.attributes.alignment = B_PARAGRAPH_ALIGN_LEFT;
	fBaseParagraph.attributes.line_spacing = 1.0f;
	fBaseParagraph.mask = B_PARAGRAPH_ALL;
	default_page_setup(&fPage, false);
}


/*!	Review 6.3: the descendants of `root` in document order, without
	XPath (not built) and without recursion, so a deep file does not use up
	the stack. `visit` returns false to stop.
*/
template<typename Visit>
static void
for_each_descendant(pugi::xml_node root, Visit visit)
{
	pugi::xml_node node = root.first_child();
	while (node) {
		if (!visit(node))
			return;
		if (node.first_child()) {
			node = node.first_child();
			continue;
		}
		while (node != root && !node.next_sibling())
			node = node.parent();
		if (node == root)
			return;
		node = node.next_sibling();
	}
}


static std::string
lower_case(const std::string& text)
{
	std::string result = text;
	for (size_t i = 0; i < result.size(); i++)
		result[i] = tolower(static_cast<unsigned char>(result[i]));
	return result;
}


bool
Reader::_Load(const std::string& name, pugi::xml_document& xml, bool keep)
{
	if (fZip == NULL || name.empty())
		return false;
	size_t size = 0;
	void* data = zip_extract(fZip, name.c_str(), &fZipBudget, false, &size);
	if (data == NULL)
		return false;
	if (keep) {
		try {
			fExtracted[lower_case(name)].assign(
				static_cast<const char*>(data), size);
		} catch (...) {
			// Kept later by unpacking it again.
		}
	}
	pugi::xml_parse_result result = xml.load_buffer(data, size,
		pugi::parse_default | pugi::parse_ws_pcdata);
	mz_free(data);
	return result;
}


void
Reader::_LoadRelationships(const std::string& part,
	Relationships& relationships)
{
	// "word/document.xml" -> "word/_rels/document.xml.rels"
	std::string folder = folder_of(part);
	std::string name = folder + "_rels/" + part.substr(folder.size()) + ".rels";
	pugi::xml_document xml;
	if (!_Load(name, xml))
		return;
	pugi::xml_node root = xml.child("Relationships");
	for (pugi::xml_node node = root.child("Relationship"); node;
			node = node.next_sibling("Relationship")) {
		Relationship relationship;
		relationship.type = node.attribute("Type").value();
		relationship.external = strcmp(node.attribute("TargetMode").value(),
			"External") == 0;
		const char* target = node.attribute("Target").value();
		relationship.target = relationship.external ? std::string(target)
			: resolve_target(folder, target);
		relationships[node.attribute("Id").value()] = relationship;
	}
}


std::string
Reader::_Target(const Relationships& relationships, const char* typeEnd) const
{
	for (Relationships::const_iterator i = relationships.begin();
			i != relationships.end(); i++) {
		if (!i->second.external && ends_with(i->second.type, typeEnd))
			return i->second.target;
	}
	return std::string();
}


void
Reader::_ReadTheme(const std::string& part)
{
	pugi::xml_document xml;
	if (!_Load(part, xml))
		return;
	pugi::xml_node fonts = xml.child("a:theme").child("a:themeElements")
		.child("a:fontScheme");
	fMajorFont = fonts.child("a:majorFont").child("a:latin")
		.attribute("typeface").value();
	fMinorFont = fonts.child("a:minorFont").child("a:latin")
		.attribute("typeface").value();

	// The colour scheme, for shapes that name a theme colour.
	pugi::xml_node scheme = xml.child("a:theme").child("a:themeElements")
		.child("a:clrScheme");
	for (pugi::xml_node node = scheme.first_child(); node;
			node = node.next_sibling()) {
		if (node.type() != pugi::node_element)
			continue;
		rgb_color color;
		pugi::xml_node value = node.child("a:srgbClr");
		const char* hex = value ? value.attribute("val").value()
			: node.child("a:sysClr").attribute("lastClr").value();
		if (hex_color(hex, &color))
			fThemeColors[local_name(node.name())] = color;
	}
}


void
Reader::_ReadText(pugi::xml_node properties, TextProperties& text)
{
	if (!properties)
		return;
	character_attributes& a = text.attributes;

	pugi::xml_node fonts = properties.child("w:rFonts");
	if (fonts) {
		std::string family = fonts.attribute("w:ascii").value();
		if (family.empty())
			family = fonts.attribute("w:hAnsi").value();
		if (family.empty()) {
			const char* theme = fonts.attribute("w:asciiTheme").value();
			if (theme[0] == '\0')
				theme = fonts.attribute("w:hAnsiTheme").value();
			if (strncmp(theme, "major", 5) == 0)
				family = fMajorFont;
			else if (strncmp(theme, "minor", 5) == 0)
				family = fMinorFont;
		}
		if (!family.empty()) {
			strlcpy(a.family, family.c_str(), sizeof(a.family));
			text.mask |= B_CHARACTER_FAMILY;
		}
	}

	struct Face {
		const char*	name;
		uint32		mask;
		uint16		face;
	};
	static const Face kFaces[] = {
		{ "w:b", B_CHARACTER_BOLD, B_BOLD_FACE },
		{ "w:i", B_CHARACTER_ITALIC, B_ITALIC_FACE },
		{ "w:u", B_CHARACTER_UNDERLINE, B_UNDERSCORE_FACE },
		{ "w:strike", B_CHARACTER_STRIKEOUT, B_STRIKEOUT_FACE },
		{ "w:dstrike", B_CHARACTER_STRIKEOUT, B_STRIKEOUT_FACE }
	};
	for (size_t i = 0; i < sizeof(kFaces) / sizeof(kFaces[0]); i++) {
		pugi::xml_node node = properties.child(kFaces[i].name);
		if (!node)
			continue;
		// A double strike that is off does not turn a single one off.
		if (!is_on(node) && strcmp(kFaces[i].name, "w:dstrike") == 0
			&& properties.child("w:strike"))
			continue;
		if (is_on(node))
			a.face |= kFaces[i].face;
		else
			a.face &= ~kFaces[i].face;
		text.mask |= kFaces[i].mask;
	}

	pugi::xml_node size = properties.child("w:sz");
	if (size) {
		float halfPoints = size.attribute("w:val").as_float(0);
		// ST_HpsMeasure: at most 3276 half points.
		if (halfPoints > 0 && halfPoints <= 3276) {
			a.size = halfPoints / 2;
			text.mask |= B_CHARACTER_SIZE;
		}
	}

	pugi::xml_node color = properties.child("w:color");
	if (color) {
		const char* value = color.attribute("w:val").value();
		if (strcmp(value, "auto") == 0) {
			a.color = make_color(0, 0, 0, 255);
			text.mask |= B_CHARACTER_COLOR;
		} else if (hex_color(value, &a.color))
			text.mask |= B_CHARACTER_COLOR;
	}

	pugi::xml_node highlight = properties.child("w:highlight");
	pugi::xml_node shading = properties.child("w:shd");
	if (highlight) {
		const char* value = highlight.attribute("w:val").value();
		a.highlight = make_color(255, 255, 255, 0);
		for (size_t i = 0; i < sizeof(kHighlights) / sizeof(kHighlights[0]);
				i++) {
			if (strcmp(value, kHighlights[i].name) == 0) {
				a.highlight = make_color(kHighlights[i].red,
					kHighlights[i].green, kHighlights[i].blue, 255);
				break;
			}
		}
		text.mask |= B_CHARACTER_HIGHLIGHT;
	} else if (shading) {
		rgb_color fill;
		if (hex_color(shading.attribute("w:fill").value(), &fill)) {
			a.highlight = fill;
			text.mask |= B_CHARACTER_HIGHLIGHT;
		} else if (strcmp(shading.attribute("w:fill").value(), "auto") == 0) {
			a.highlight = make_color(255, 255, 255, 0);
			text.mask |= B_CHARACTER_HIGHLIGHT;
		}
	}

	const char* language = properties.child("w:lang").attribute("w:val")
		.value();
	if (language[0] != '\0') {
		strlcpy(a.language, language, sizeof(a.language));
		text.mask |= B_CHARACTER_LANGUAGE;
	}

	pugi::xml_node characterSpacing = properties.child("w:spacing");
	if (characterSpacing) {
		a.spacing = twips(characterSpacing.attribute("w:val"), 0);
		text.mask |= B_CHARACTER_SPACING;
	}
	pugi::xml_node raised = properties.child("w:position");
	if (raised) {
		a.position = raised.attribute("w:val").as_float(0) / 2.0f;
		text.mask |= B_CHARACTER_POSITION;
	}
	// Review 4.19: each flag on its own, and w:val="0" turns one a style
	// set off again.
	static const struct {
		const char*	name;
		uint32		flag;
	} kFlags[] = {
		{ "w:caps", B_CHAR_ALL_CAPS },
		{ "w:smallCaps", B_CHAR_SMALL_CAPS },
		{ "w:vanish", B_CHAR_HIDDEN }
	};
	for (size_t i = 0; i < sizeof(kFlags) / sizeof(kFlags[0]); i++) {
		pugi::xml_node flag = properties.child(kFlags[i].name);
		if (!flag)
			continue;
		if (is_on(flag))
			a.flags |= kFlags[i].flag;
		else
			a.flags &= ~kFlags[i].flag;
		text.flagMask |= kFlags[i].flag;
		text.mask |= B_CHARACTER_FLAGS;
	}
}


void
Reader::_ReadParagraph(pugi::xml_node properties,
	ParagraphProperties& paragraph)
{
	if (!properties)
		return;
	paragraph_attributes& a = paragraph.attributes;

	pugi::xml_node alignment = properties.child("w:jc");
	if (alignment) {
		const char* value = alignment.attribute("w:val").value();
		if (strcmp(value, "center") == 0)
			a.alignment = B_PARAGRAPH_ALIGN_CENTER;
		else if (strcmp(value, "right") == 0 || strcmp(value, "end") == 0)
			a.alignment = B_PARAGRAPH_ALIGN_RIGHT;
		else if (strcmp(value, "both") == 0 || strcmp(value, "distribute") == 0
			|| strncmp(value, "justify", 7) == 0
			|| strcmp(value, "lowKashida") == 0
			|| strcmp(value, "mediumKashida") == 0
			|| strcmp(value, "highKashida") == 0)
			a.alignment = B_PARAGRAPH_ALIGN_JUSTIFY;
		else
			a.alignment = B_PARAGRAPH_ALIGN_LEFT;
		paragraph.mask |= B_PARAGRAPH_ALIGNMENT;
	}

	pugi::xml_node spacing = properties.child("w:spacing");
	if (spacing.attribute("w:before")) {
		a.space_before = std::max(0.0f, twips(spacing.attribute("w:before"), 0));
		paragraph.mask |= B_PARAGRAPH_SPACE_BEFORE;
	}
	if (spacing.attribute("w:after")) {
		a.space_after = std::max(0.0f, twips(spacing.attribute("w:after"), 0));
		paragraph.mask |= B_PARAGRAPH_SPACE_AFTER;
	}
	if (spacing.attribute("w:line")) {
		const char* rule = spacing.attribute("w:lineRule").value();
		float line = spacing.attribute("w:line").as_float(240);
		if (rule[0] == '\0' || strcmp(rule, "auto") == 0) {
			a.line_spacing = std::max(0.5f, std::min(5.0f, line / 240.0f));
			paragraph.lineHeightPoints = 0;
		} else {
			paragraph.lineHeightPoints = std::max(1.0f, line / 20.0f);
			a.line_spacing = 1.0f;
		}
		paragraph.mask |= B_PARAGRAPH_LINE_SPACING;
	}
	// Review 4.19: w:val="0" turns it off again.
	if (properties.child("w:contextualSpacing")) {
		if (is_on(properties.child("w:contextualSpacing")))
			a.flags |= B_CONTEXTUAL_SPACING;
		else
			a.flags &= ~B_CONTEXTUAL_SPACING;
		paragraph.flagMask |= B_CONTEXTUAL_SPACING;
		paragraph.mask |= B_PARAGRAPH_FLAGS;
	}
	// A right-to-left paragraph; its w:jc "left" is its start, as Writan's
	// alignment is.
	if (properties.child("w:bidi")) {
		if (is_on(properties.child("w:bidi")))
			a.flags |= B_RIGHT_TO_LEFT;
		else
			a.flags &= ~B_RIGHT_TO_LEFT;
		paragraph.flagMask |= B_RIGHT_TO_LEFT;
		paragraph.mask |= B_PARAGRAPH_FLAGS;
	}

	pugi::xml_node shade = properties.child("w:shd");
	if (shade) {
		rgb_color fill;
		if (hex_color(shade.attribute("w:fill").value(), &fill)) {
			a.shading = fill;
			paragraph.mask |= B_PARAGRAPH_SHADING;
		}
	}
	pugi::xml_node borders = properties.child("w:pBdr");
	if (borders) {
		static const struct {
			const char*	name;
			uint32		bit;
		} kSides[] = {
			{ "w:top", B_BORDER_TOP },
			{ "w:left", B_BORDER_LEFT },
			{ "w:bottom", B_BORDER_BOTTOM },
			{ "w:right", B_BORDER_RIGHT }
		};
		for (size_t i = 0; i < sizeof(kSides) / sizeof(kSides[0]); i++) {
			pugi::xml_node side = borders.child(kSides[i].name);
			if (!side)
				continue;
			const char* val = side.attribute("w:val").value();
			if (strcmp(val, "nil") == 0 || strcmp(val, "none") == 0)
				continue;
			a.border |= kSides[i].bit;
			float sideWidth = side.attribute("w:sz").as_float(4) / 8.0f;
			if (a.border_width <= 0)
				a.border_width = sideWidth;
			rgb_color ink;
			if (hex_color(side.attribute("w:color").value(), &ink))
				a.border_color = ink;
		}
		if (a.border != 0) {
			if (a.border_color.alpha == 0)
				a.border_color = make_color(0, 0, 0, 255);
			paragraph.mask |= B_PARAGRAPH_BORDER;
		}
	}

	pugi::xml_node indent = properties.child("w:ind");
	if (indent) {
		pugi::xml_attribute left = indent.attribute("w:left");
		if (!left)
			left = indent.attribute("w:start");
		if (left) {
			a.left_indent = twips(left, 0);
			paragraph.mask |= B_PARAGRAPH_LEFT_INDENT;
		}
		pugi::xml_attribute right = indent.attribute("w:right");
		if (!right)
			right = indent.attribute("w:end");
		if (right) {
			a.right_indent = twips(right, 0);
			paragraph.mask |= B_PARAGRAPH_RIGHT_INDENT;
		}
		if (indent.attribute("w:hanging")) {
			a.first_line_indent = -twips(indent.attribute("w:hanging"), 0);
			paragraph.mask |= B_PARAGRAPH_FIRST_INDENT;
		} else if (indent.attribute("w:firstLine")) {
			a.first_line_indent = twips(indent.attribute("w:firstLine"), 0);
			paragraph.mask |= B_PARAGRAPH_FIRST_INDENT;
		}
	}

	static const struct {
		const char*	name;
		uint32		flag;
	} kFlags[] = {
		{ "w:pageBreakBefore", B_PAGE_BREAK_BEFORE },
		{ "w:keepNext", B_KEEP_WITH_NEXT },
		{ "w:suppressAutoHyphens", B_DONT_HYPHENATE }
	};
	for (size_t i = 0; i < sizeof(kFlags) / sizeof(kFlags[0]); i++) {
		pugi::xml_node node = properties.child(kFlags[i].name);
		if (!node)
			continue;
		if (is_on(node))
			a.flags |= kFlags[i].flag;
		else
			a.flags &= ~kFlags[i].flag;
		paragraph.flagMask |= kFlags[i].flag;
		paragraph.mask |= B_PARAGRAPH_FLAGS;
	}

	pugi::xml_node numbering = properties.child("w:numPr");
	if (numbering) {
		pugi::xml_node id = numbering.child("w:numId");
		if (id)
			paragraph.numbering = std::max(0, id.attribute("w:val").as_int(0));
		pugi::xml_node level = numbering.child("w:ilvl");
		if (level) {
			paragraph.level = std::max(0, std::min(B_LIST_LEVELS - 1,
				level.attribute("w:val").as_int(0)));
		}
	}

	for (pugi::xml_node node = properties.child("w:tabs").child("w:tab"); node;
			node = node.next_sibling("w:tab")) {
		Tab tab;
		tab.position = twips(node.attribute("w:pos"), 0);
		const char* value = node.attribute("w:val").value();
		tab.clear = strcmp(value, "clear") == 0;
		if (strcmp(value, "center") == 0)
			tab.kind = B_TAB_STOP_CENTER;
		else if (strcmp(value, "right") == 0 || strcmp(value, "end") == 0)
			tab.kind = B_TAB_STOP_RIGHT;
		else if (strcmp(value, "decimal") == 0)
			tab.kind = B_TAB_STOP_DECIMAL;
		else
			tab.kind = B_TAB_STOP_LEFT;
		// A bar tab draws a line; it is no stop for text.
		if (strcmp(value, "bar") != 0 && tab.position >= 0)
			paragraph.tabs.push_back(tab);
	}
}


void
Reader::_ReadStyles(pugi::xml_node root)
{
	pugi::xml_node defaults = root.child("w:docDefaults");
	TextProperties text;
	_ReadText(defaults.child("w:rPrDefault").child("w:rPr"), text);
	fBaseText.Apply(text);
	fBaseText.mask = B_CHARACTER_ALL;
	ParagraphProperties paragraph;
	_ReadParagraph(defaults.child("w:pPrDefault").child("w:pPr"), paragraph);
	fBaseParagraph.Apply(paragraph);

	for (pugi::xml_node node = root.child("w:style"); node;
			node = node.next_sibling("w:style")) {
		std::string id = node.attribute("w:styleId").value();
		if (id.empty())
			continue;
		Style& style = fStyles[id];
		style.type = node.attribute("w:type").value();
		if (style.type.empty())
			style.type = "paragraph";
		style.name = node.child("w:name").attribute("w:val").value();
		if (style.name.empty())
			style.name = id;
		style.basedOn = node.child("w:basedOn").attribute("w:val").value();
		style.next = node.child("w:next").attribute("w:val").value();
		const char* isDefault = node.attribute("w:default").value();
		style.isDefault = strcmp(isDefault, "1") == 0
			|| strcasecmp(isDefault, "true") == 0
			|| strcasecmp(isDefault, "on") == 0;
		style.node = node;
		_ReadText(node.child("w:rPr"), style.text);
		_ReadParagraph(node.child("w:pPr"), style.paragraph);
		if (style.isDefault && style.type == "paragraph")
			fDefaultParagraphStyle = id;
		if (style.isDefault && style.type == "character")
			fDefaultCharacterStyle = id;
	}
}


void
Reader::_ReadNumbering(pugi::xml_node root)
{
	for (pugi::xml_node node = root.child("w:abstractNum"); node;
			node = node.next_sibling("w:abstractNum"))
		fAbstracts[node.attribute("w:abstractNumId").as_int(-1)] = node;
	for (pugi::xml_node node = root.child("w:num"); node;
			node = node.next_sibling("w:num"))
		fNumbers[node.attribute("w:numId").as_int(-1)] = node;
}


void
Reader::_ReadMeta(pugi::xml_node core)
{
	const char* title = child_local(core, "title").child_value();
	if (title[0] != '\0')
		fDocument.SetTitle(title);
	const char* author = child_local(core, "creator").child_value();
	if (author[0] != '\0')
		fDocument.SetAuthor(author);
	const char* language = child_local(core, "language").child_value();
	if (language[0] != '\0')
		fDocument.SetLanguage(language);
	const char* subject = child_local(core, "subject").child_value();
	if (subject[0] != '\0')
		fDocument.SetSubject(subject);
	const char* keywords = child_local(core, "keywords").child_value();
	if (keywords[0] != '\0')
		fDocument.SetKeywords(keywords);
}


void
Reader::_Resolve(const std::string& id, TextProperties* text,
	ParagraphProperties* paragraph, int32 depth)
{
	if (id.empty() || depth > 32)
		return;
	StyleMap::iterator style = fStyles.find(id);
	if (style == fStyles.end())
		return;
	_Resolve(style->second.basedOn, text, paragraph, depth + 1);
	if (text != NULL)
		text->Apply(style->second.text);
	if (paragraph != NULL)
		paragraph->Apply(style->second.paragraph);
}


// Word's name of a built-in style is lower case ("heading 1", "caption");
// the document's names start with a capital.
static std::string
display_name(const std::string& name)
{
	std::string result = name;
	if (!result.empty() && islower(static_cast<unsigned char>(result[0])))
		result[0] = toupper(static_cast<unsigned char>(result[0]));
	return result;
}


void
Reader::_CreateStyles()
{
	// A style of the same name and kind (in any case) is the file's from
	// now on; the rest are added. Normal and Default Paragraph Font are
	// the document's defaults, not styles.
	fDocument.AddStandardStyles();
	for (StyleMap::iterator i = fStyles.begin(); i != fStyles.end(); i++) {
		const Style& source = i->second;
		if (i->first == fDefaultParagraphStyle
			|| i->first == fDefaultCharacterStyle)
			continue;
		style_kind kind;
		if (source.type == "paragraph")
			kind = B_PARAGRAPH_STYLE_KIND;
		else if (source.type == "character")
			kind = B_CHARACTER_STYLE_KIND;
		else
			continue;
		std::string name = display_name(source.name);
		int32 id = 0;
		for (int32 s = 0; s < fDocument.CountStyles() && id == 0; s++) {
			const BStyle* existing = fDocument.StyleAt(s);
			if (existing->Kind() == kind
				&& strcasecmp(existing->Name(), name.c_str()) == 0)
				id = existing->ID();
		}
		if (id == 0)
			id = fDocument.AddStyle(BStyle(kind, name.c_str()));
		if (id > 0)
			fStyleIDs[i->first] = id;
	}

	for (std::map<std::string, int32>::iterator i = fStyleIDs.begin();
			i != fStyleIDs.end(); i++) {
		const Style& source = fStyles[i->first];
		const BStyle* existing = fDocument.FindStyle(i->second);
		if (existing == NULL)
			continue;
		BStyle style(*existing);
		std::map<std::string, int32>::iterator parent
			= fStyleIDs.find(source.basedOn);
		int32 parentID = parent != fStyleIDs.end() ? parent->second : 0;

		// A style at the top takes what Normal and the defaults set, which
		// the document's styles have no place for.
		TextProperties text;
		ParagraphProperties paragraph;
		if (parentID == 0 && style.Kind() == B_PARAGRAPH_STYLE_KIND) {
			ParagraphProperties base = fBaseParagraph;
			_Resolve(fDefaultParagraphStyle, NULL, &base);
			paragraph_attributes defaults;
			default_paragraph_attributes(&defaults);
			paragraph.attributes = base.attributes;
			paragraph.lineHeightPoints = base.lineHeightPoints;
			paragraph.flagMask = base.flagMask;
			// Only what differs from the document's own defaults.
			const paragraph_attributes& b = base.attributes;
			if (b.alignment != defaults.alignment)
				paragraph.mask |= B_PARAGRAPH_ALIGNMENT;
			if (b.line_spacing != defaults.line_spacing)
				paragraph.mask |= B_PARAGRAPH_LINE_SPACING;
			if (b.space_before != defaults.space_before)
				paragraph.mask |= B_PARAGRAPH_SPACE_BEFORE;
			if (b.space_after != defaults.space_after)
				paragraph.mask |= B_PARAGRAPH_SPACE_AFTER;
			if (b.left_indent != defaults.left_indent)
				paragraph.mask |= B_PARAGRAPH_LEFT_INDENT;
			if (b.right_indent != defaults.right_indent)
				paragraph.mask |= B_PARAGRAPH_RIGHT_INDENT;
			if (b.first_line_indent != defaults.first_line_indent)
				paragraph.mask |= B_PARAGRAPH_FIRST_INDENT;
			if (b.flags != defaults.flags)
				paragraph.mask |= B_PARAGRAPH_FLAGS;
		}
		text.Apply(source.text);
		paragraph.Apply(source.paragraph);

		style.SetCharacterAttributes(text.attributes, text.mask);
		if (style.Kind() == B_PARAGRAPH_STYLE_KIND) {
			uint32 mask = paragraph.mask;
			if (paragraph.lineHeightPoints > 0)
				mask &= ~B_PARAGRAPH_LINE_SPACING;
			style.SetParagraphAttributes(paragraph.attributes, mask);
		}
		style.SetBasedOn(parentID);
		std::map<std::string, int32>::iterator next
			= fStyleIDs.find(source.next);
		style.SetNext(next != fStyleIDs.end() ? next->second : 0);
		fDocument.SetStyle(style);
	}
}


// The bullet of a level whose font is Symbol or Wingdings: those fonts put
// their signs at U+F000 and up.
static std::string
bullet_text(const char* text, pugi::xml_node level)
{
	std::string bullet = text;
	const unsigned char* c = reinterpret_cast<const unsigned char*>(text);
	if (c[0] == 0xef && (c[1] == 0x80 || c[1] == 0x81 || c[1] == 0x82
			|| c[1] == 0x83)) {
		uint32 code = ((c[0] & 0x0f) << 12) | ((c[1] & 0x3f) << 6)
			| (c[2] & 0x3f);
		switch (code & 0xff) {
			case 0xa7:
			case 0xa8:
				return "\xe2\x96\xaa";	// ▪
			case 0xd8:
				return "\xe2\x9e\xa2";	// ➢
			case 0xfc:
				return "\xe2\x9c\x93";	// ✓
			case 0x76:
				return "\xe2\x9d\x96";	// ❖
			default:
				return "\xe2\x80\xa2";	// •
		}
	}
	const char* font = level.child("w:rPr").child("w:rFonts")
		.attribute("w:ascii").value();
	if (bullet == "o" && strcasecmp(font, "Courier New") == 0)
		return "\xe2\x97\xa6";	// ◦
	return bullet;
}


int32
Reader::_List(int32 numbering)
{
	if (numbering <= 0)
		return 0;
	std::map<int32, int32>::iterator known = fLists.find(numbering);
	if (known != fLists.end())
		return known->second;

	list_format levels[B_LIST_LEVELS];
	default_list_format(levels, B_BULLET_LIST);
	list_format numbers[B_LIST_LEVELS];
	default_list_format(numbers, B_NUMBERED_LIST);

	std::map<int32, pugi::xml_node>::iterator number
		= fNumbers.find(numbering);
	pugi::xml_node abstract;
	if (number != fNumbers.end()) {
		std::map<int32, pugi::xml_node>::iterator found = fAbstracts.find(
			number->second.child("w:abstractNumId").attribute("w:val")
				.as_int(-1));
		if (found != fAbstracts.end())
			abstract = found->second;
	}
	for (pugi::xml_node level = abstract.child("w:lvl"); level;
			level = level.next_sibling("w:lvl")) {
		int32 index = level.attribute("w:ilvl").as_int(-1);
		if (index < 0 || index >= B_LIST_LEVELS)
			continue;
		list_format& format = levels[index];
		const char* kind = level.child("w:numFmt").attribute("w:val").value();
		const char* text = level.child("w:lvlText").attribute("w:val").value();
		if (strcmp(kind, "bullet") == 0) {
			std::string bullet = bullet_text(text, level);
			strlcpy(format.text, bullet.c_str(), sizeof(format.text));
		} else if (strcmp(kind, "none") == 0) {
			format.text[0] = '\0';
		} else {
			format = numbers[index];
			if (strcmp(kind, "lowerLetter") == 0)
				format.number_style = B_NUMBER_LOWER_ALPHA;
			else if (strcmp(kind, "upperLetter") == 0)
				format.number_style = B_NUMBER_UPPER_ALPHA;
			else if (strcmp(kind, "lowerRoman") == 0)
				format.number_style = B_NUMBER_LOWER_ROMAN;
			else if (strcmp(kind, "upperRoman") == 0)
				format.number_style = B_NUMBER_UPPER_ROMAN;
			else if (strcmp(kind, "decimalZero") == 0)
				format.number_style = B_NUMBER_DECIMAL_ZERO;
			else
				format.number_style = B_NUMBER_DECIMAL;
			strlcpy(format.pattern, text, sizeof(format.pattern));
			// "%1." -> "."; what comes before the last number is left out.
			const char* suffix = text;
			for (const char* c = text; *c != '\0'; c++) {
				if (c[0] == '%' && isdigit(static_cast<unsigned char>(c[1])))
					suffix = c + 2;
			}
			strlcpy(format.text, suffix, sizeof(format.text));
			format.start = std::max(0, std::min(999999,
				level.child("w:start").attribute("w:val").as_int(1)));
		}
		pugi::xml_node indent = level.child("w:pPr").child("w:ind");
		pugi::xml_attribute left = indent.attribute("w:left");
		if (!left)
			left = indent.attribute("w:start");
		if (left) {
			format.indent = std::max(0.0f, twips(left, format.indent));
			format.hanging = std::max(0.0f,
				twips(indent.attribute("w:hanging"), format.hanging));
		}
	}
	if (number != fNumbers.end()) {
		for (pugi::xml_node override
				= number->second.child("w:lvlOverride"); override;
				override = override.next_sibling("w:lvlOverride")) {
			int32 index = override.attribute("w:ilvl").as_int(-1);
			pugi::xml_node start = override.child("w:startOverride");
			if (index >= 0 && index < B_LIST_LEVELS && start) {
				levels[index].start = std::max(0, std::min(999999,
					start.attribute("w:val").as_int(1)));
			}
		}
	}
	int32 id = fDocument.AddList(levels, B_LIST_LEVELS);
	fLists[numbering] = id;
	return id;
}


page_setup
Reader::_PageSetup(pugi::xml_node sectPr) const
{
	page_setup page = fPage;
	pugi::xml_node size = sectPr.child("w:pgSz");
	if (size) {
		page.width = twips(size.attribute("w:w"), page.width);
		page.height = twips(size.attribute("w:h"), page.height);
		page.orientation = strcmp(size.attribute("w:orient").value(),
			"landscape") == 0 || page.width > page.height
			? B_PAGE_LANDSCAPE : B_PAGE_PORTRAIT;
	}
	pugi::xml_node margins = sectPr.child("w:pgMar");
	if (margins) {
		page.top_margin = fabsf(twips(margins.attribute("w:top"),
			page.top_margin));
		page.bottom_margin = fabsf(twips(margins.attribute("w:bottom"),
			page.bottom_margin));
		page.left_margin = twips(margins.attribute("w:left"),
			page.left_margin);
		if (!margins.attribute("w:left"))
			page.left_margin = twips(margins.attribute("w:start"),
				page.left_margin);
		page.right_margin = twips(margins.attribute("w:right"),
			page.right_margin);
		if (!margins.attribute("w:right"))
			page.right_margin = twips(margins.attribute("w:end"),
				page.right_margin);
	}
	page.first_page_number = std::max(0,
		sectPr.child("w:pgNumType").attribute("w:start").as_int(0));
	pugi::xml_node columns = sectPr.child("w:cols");
	page.columns = std::max(1, std::min(4,
		columns.attribute("w:num").as_int(1)));
	page.column_spacing = twips(columns.attribute("w:space"), 36);
	page.flags = 0;
	if (sectPr.child("w:titlePg") && is_on(sectPr.child("w:titlePg")))
		page.flags |= B_PAGE_TITLE;
	return page;
}


// The section ends with the paragraph that holds `sectPr`, or the body.
void
Reader::_EndSection(pugi::xml_node sectPr, bool last)
{
	if (fSection == NULL)
		return;
	fSection->SetPageSetup(_PageSetup(sectPr));

	SectionParts parts;
	parts.headerSet = parts.footerSet = false;
	parts.headerFirstSet = parts.footerFirstSet = false;
	parts.headerEvenSet = parts.footerEvenSet = false;
	for (pugi::xml_node node = sectPr.first_child(); node;
			node = node.next_sibling()) {
		bool header = strcmp(node.name(), "w:headerReference") == 0;
		bool footer = strcmp(node.name(), "w:footerReference") == 0;
		const char* type = node.attribute("w:type").value();
		if (!header && !footer)
			continue;
		const char* id = node.attribute("r:id").value();
		bool first = strcmp(type, "first") == 0;
		bool even = strcmp(type, "even") == 0;
		if (header) {
			if (first) {
				parts.headerFirst = id;
				parts.headerFirstSet = true;
			} else if (even) {
				parts.headerEven = id;
				parts.headerEvenSet = true;
			} else {
				parts.header = id;
				parts.headerSet = true;
			}
		} else {
			if (first) {
				parts.footerFirst = id;
				parts.footerFirstSet = true;
			} else if (even) {
				parts.footerEven = id;
				parts.footerEvenSet = true;
			} else {
				parts.footer = id;
				parts.footerSet = true;
			}
		}
	}
	// A section without its own header or footer has the one before.
	if (!fSectionParts.empty()) {
		const SectionParts& previous = fSectionParts.back();
		if (!parts.headerSet)
			parts.header = previous.header;
		if (!parts.footerSet)
			parts.footer = previous.footer;
		if (!parts.headerFirstSet)
			parts.headerFirst = previous.headerFirst;
		if (!parts.footerFirstSet)
			parts.footerFirst = previous.footerFirst;
		if (!parts.headerEvenSet)
			parts.headerEven = previous.headerEven;
		if (!parts.footerEvenSet)
			parts.footerEven = previous.footerEven;
	}
	fSectionParts.push_back(parts);
	if (last)
		return;
	if (fDocument.CountSections() >= kMaxSections) {
		// The rest goes on in the last section.
		_Lose("sections");
		return;
	}

	BSection* section = new(std::nothrow) BSection(fSection->PageSetup());
	BParagraph* first = new(std::nothrow) BParagraph(fBaseText.attributes);
	if (section == NULL || first == NULL || section->AddBlock(first) != B_OK) {
		delete section;
		delete first;
		throw (status_t)B_NO_MEMORY;
	}
	fDocument.AddSection(section);
	fSection = section;
	fFlow = section->Flow(B_BODY_FLOW);
	fParagraph = first;
	fFirstParagraph = true;
	fLastImage = NULL;
}


// #pragma mark - text


void
Reader::_Append(const char* text, size_t length,
	const TextProperties& properties)
{
	if (length == 0 || fParagraph == NULL)
		return;
	int32 room = kMaxParagraphChars - fParagraph->Length();
	if (room <= 0)
		return;
	int32 use = static_cast<int32>(std::min(length, static_cast<size_t>(kMaxParagraphChars)));
	if (use > room)
		use = utf8_prefix(text, use, room);
	if (use <= 0)
		return;
	length = static_cast<size_t>(use);
	// After a page or column break in the middle of a paragraph the rest
	// is a paragraph of its own that starts on the next page or column.
	if (fBreak != 0 && fParagraph->Length() > 0 && fFlow != NULL) {
		paragraph_attributes attributes = fParagraph->Attributes();
		attributes.flags |= fBreak;
		BParagraph* rest = new(std::nothrow) BParagraph(fBaseText.attributes);
		if (rest == NULL)
			throw (status_t)B_NO_MEMORY;
		rest->SetAttributes(attributes, B_PARAGRAPH_LOOK | B_PARAGRAPH_STYLE
			| B_PARAGRAPH_DIRECT | B_PARAGRAPH_LIST | B_PARAGRAPH_FLAGS);
		int32 count = fParagraph->CountTabStops();
		if (count > 0) {
			std::vector<tab_stop> stops;
			for (int32 i = 0; i < count; i++)
				stops.push_back(fParagraph->TabStopAt(i));
			rest->SetTabStops(&stops[0], count);
		}
		if (fFlow->AddBlock(rest) != B_OK) {
			delete rest;
			throw (status_t)B_NO_MEMORY;
		}
		fParagraph = rest;
		fBreak = 0;
	}
	fParagraph->InsertText(fParagraph->Length(), text, length,
		properties.attributes);
}


void
Reader::_Break(uint32 flag)
{
	if (fParagraph == NULL)
		return;
	if (fParagraph->Length() == 0) {
		paragraph_attributes attributes = fParagraph->Attributes();
		attributes.flags |= flag;
		fParagraph->SetAttributes(attributes, B_PARAGRAPH_FLAGS);
	} else
		fBreak |= flag;
}


bool
Reader::_InFieldCode() const
{
	// Text is not shown in a field's code, nor as the result of a field
	// the document draws itself.
	for (size_t i = 0; i < fFields.size(); i++) {
		if (!fFields[i].result || fFields[i].kind != B_FIELD_NONE)
			return true;
	}
	return false;
}


// The words of a field instruction; a quoted text is one word.
static std::vector<std::string>
field_words(const std::string& instruction)
{
	std::vector<std::string> words;
	size_t i = 0;
	while (i < instruction.size()) {
		char c = instruction[i];
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
			i++;
			continue;
		}
		std::string word;
		if (c == '"') {
			size_t end = instruction.find('"', i + 1);
			if (end == std::string::npos)
				end = instruction.size();
			word = instruction.substr(i + 1, end - i - 1);
			i = end + 1;
		} else {
			size_t end = instruction.find_first_of(" \t\r\n\"", i);
			if (end == std::string::npos)
				end = instruction.size();
			word = instruction.substr(i, end - i);
			i = end;
		}
		words.push_back(word);
	}
	return words;
}


/*!	What a field shows: PAGE and NUMPAGES, REF and PAGEREF to a bookmark
	(with its target and form in `details`), and HYPERLINK, whose result
	keeps its text with the link in `details`. B_FIELD_NONE for a field
	whose result stays as text.
*/
int32
Reader::_FieldKind(const std::string& instruction, Field* details)
{
	std::vector<std::string> words = field_words(instruction);
	if (details != NULL) {
		details->target = 0;
		details->form = B_REFERENCE_PAGE;
		details->link = 0;
	}
	if (words.empty())
		return B_FIELD_NONE;
	const char* name = words[0].c_str();
	if (strcasecmp(name, "PAGE") == 0)
		return B_FIELD_PAGE_NUMBER;
	if (strcasecmp(name, "NUMPAGES") == 0
		|| strcasecmp(name, "SECTIONPAGES") == 0)
		return B_FIELD_PAGE_COUNT;
	if (strcasecmp(name, "DATE") == 0)
		return B_FIELD_DATE;
	if (strcasecmp(name, "TIME") == 0)
		return B_FIELD_TIME;
	if (strcasecmp(name, "AUTHOR") == 0)
		return B_FIELD_AUTHOR;
	if (strcasecmp(name, "TITLE") == 0)
		return B_FIELD_TITLE;
	if (strcasecmp(name, "FILENAME") == 0)
		return B_FIELD_FILE_NAME;
	if ((strcasecmp(name, "REF") == 0 || strcasecmp(name, "PAGEREF") == 0)
		&& words.size() > 1 && words[1][0] != '\\') {
		int32 form = B_REFERENCE_PAGE;
		if (strcasecmp(name, "REF") == 0) {
			form = B_REFERENCE_TEXT;
			for (size_t i = 2; i < words.size(); i++) {
				if (words[i] == "\\p")
					form = B_REFERENCE_DIRECTION;
			}
		}
		if (details != NULL) {
			details->target = _Bookmark(words[1].c_str());
			details->form = form;
		}
		return B_FIELD_REFERENCE;
	}
	if (strcasecmp(name, "HYPERLINK") == 0) {
		std::string url;
		std::string place;
		for (size_t i = 1; i < words.size(); i++) {
			if (words[i] == "\\l" && i + 1 < words.size())
				place = words[++i];
			else if (words[i] == "\\o" || words[i] == "\\t")
				i++;
			else if (words[i][0] != '\\' && url.empty())
				url = words[i];
		}
		if (!place.empty())
			url += "#" + place;
		if (details != NULL && !url.empty())
			details->link = fDocument.AddLink(url.c_str());
		return B_FIELD_NONE;
	}
	if (details != NULL)
		_Lose("fields");
	return B_FIELD_NONE;
}


void
Reader::_EmitField(const Field& field, const TextProperties& text)
{
	TextProperties properties = text;
	properties.attributes.field = field.kind;
	properties.attributes.field_target = field.kind == B_FIELD_REFERENCE
		? field.target : 0;
	properties.attributes.field_form = field.kind == B_FIELD_REFERENCE
		? field.form : 0;
	properties.attributes.link = 0;
	_Append("\xef\xbf\xbc", 3, properties);
}


//! The link of the HYPERLINK field whose result is being read, or 0.
int32
Reader::_FieldLink() const
{
	for (size_t i = fFields.size(); i > 0; i--) {
		if (fFields[i - 1].result && fFields[i - 1].link != 0)
			return fFields[i - 1].link;
	}
	return 0;
}


//! A bookmark by its name, made when it is new; 0 for no name.
int32
Reader::_Bookmark(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return 0;
	int32 id = fDocument.FindBookmark(name);
	return id != 0 ? id : fDocument.AddBookmark(name);
}


void
Reader::_Lose(const char* what)
{
	fLost.insert(what);
}


void
Reader::_FieldChar(pugi::xml_node node, const TextProperties& text)
{
	const char* type = node.attribute("w:fldCharType").value();
	if (strcmp(type, "begin") == 0) {
		Field field;
		field.kind = B_FIELD_NONE;
		field.result = false;
		field.target = 0;
		field.form = 0;
		field.link = 0;
		fFields.push_back(field);
		return;
	}
	if (fFields.empty())
		return;
	Field& field = fFields.back();
	if (strcmp(type, "separate") == 0 || strcmp(type, "end") == 0) {
		bool wasResult = field.result;
		// Only a field whose outer fields show their results is shown.
		bool shown = true;
		for (size_t i = 0; i + 1 < fFields.size(); i++)
			shown = shown && fFields[i].result
				&& fFields[i].kind == B_FIELD_NONE;
		if (!field.result) {
			field.kind = _FieldKind(field.instruction, shown ? &field : NULL);
			field.result = true;
		}
		if (!wasResult && shown && field.kind != B_FIELD_NONE)
			_EmitField(field, text);
		if (strcmp(type, "end") == 0)
			fFields.pop_back();
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
// SPDX-License-Identifier: MIT
// WordCraft crates/docx/tests/it/fixtures.rs: when the choice cannot be
// drawn, the fallback picture is the one to show.
static bool
xml_has_local(pugi::xml_node node, const char* local, int32 depth = 0)
{
	// Review 2.2: no deeper than the readers go.
	if (depth > kMaxNestingDepth)
		return false;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		const char* name = child.name();
		const char* colon = strrchr(name, ':');
		if (strcmp(colon != NULL ? colon + 1 : name, local) == 0)
			return true;
		if (xml_has_local(child, local, depth + 1))
			return true;
	}
	return false;
}


static pugi::xml_node
alternate_part(pugi::xml_node alternate)
{
	pugi::xml_node choice = alternate.child("mc:Choice");
	pugi::xml_node fallback = alternate.child("mc:Fallback");
	if (!choice)
		return fallback ? fallback : alternate;
	bool drawn = xml_has_local(choice, "t") || xml_has_local(choice, "blip")
		|| xml_has_local(choice, "imagedata");
	bool picture = fallback && (xml_has_local(fallback, "blip")
		|| xml_has_local(fallback, "imagedata"));
	if (!drawn && picture)
		return fallback;
	return choice;
}
// SPDX-SnippetEnd


void
Reader::_RunContent(pugi::xml_node node, const TextProperties& text,
	bool hidden)
{
	if (fDepth >= kMaxNestingDepth) {
		fTooDeep = true;
		return;
	}
	fDepth++;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		const char* name = child.name();
		if (strcmp(name, "w:fldChar") == 0) {
			_FieldChar(child, text);
			continue;
		}
		if (strcmp(name, "w:instrText") == 0) {
			if (!fFields.empty() && !fFields.back().result)
				fFields.back().instruction += child.child_value();
			continue;
		}
		if (_InFieldCode())
			continue;
		if (strcmp(name, "w:t") == 0 || strcmp(name, "w:delText") == 0) {
			const char* value = child.child_value();
			_Append(value, strlen(value), text);
		} else if (strcmp(name, "w:tab") == 0)
			_Append("\t", 1, text);
		else if (strcmp(name, "w:br") == 0) {
			const char* type = child.attribute("w:type").value();
			if (strcmp(type, "page") == 0)
				_Break(B_PAGE_BREAK_BEFORE);
			else if (strcmp(type, "column") == 0)
				_Break(B_COLUMN_BREAK_BEFORE);
			else
				_Append("\xe2\x80\xa8", 3, text);
		} else if (strcmp(name, "w:cr") == 0)
			_Append("\xe2\x80\xa8", 3, text);
		else if (strcmp(name, "w:noBreakHyphen") == 0)
			_Append("\xe2\x80\x91", 3, text);
		else if (strcmp(name, "w:softHyphen") == 0)
			_Append("\xc2\xad", 2, text);
		else if (strcmp(name, "w:ptab") == 0)
			_Append("\t", 1, text);
		else if (strcmp(name, "w:drawing") == 0)
			_Drawing(child);
		else if (strcmp(name, "w:pict") == 0)
			_Vml(child, false);
		else if (strcmp(name, "w:object") == 0)
			_Vml(child, true);
		else if (strcmp(name, "w:footnoteReference") == 0)
			_Note(child, text, B_FOOTNOTE);
		else if (strcmp(name, "w:endnoteReference") == 0)
			_Note(child, text, B_ENDNOTE);
		else if (strcmp(name, "w:commentReference") == 0) {
			// A comment without a range: at its reference.
			const char* id = child.attribute("w:id").value();
			_CommentMark(id, text, true);
			_CommentMark(id, text, false);
		}
		else if (strcmp(name, "mc:AlternateContent") == 0) {
			_RunContent(alternate_part(child), text, hidden);
		}
		// w:footnoteRef and w:endnoteRef in a note: the layout draws its
		// number.
	}
	fDepth--;
}


void
Reader::_Run(pugi::xml_node run, const TextProperties& text)
{
	TextProperties properties = text;
	pugi::xml_node rPr = run.child("w:rPr");
	std::string characterStyle = rPr.child("w:rStyle").attribute("w:val")
		.value();
	if (!characterStyle.empty()) {
		_Resolve(characterStyle, &properties, NULL);
		std::map<std::string, int32>::iterator id
			= fStyleIDs.find(characterStyle);
		properties.attributes.style = id != fStyleIDs.end() ? id->second : 0;
	}
	TextProperties direct;
	_ReadText(rPr, direct);
	properties.Apply(direct);
	properties.attributes.direct |= direct.mask & (B_CHARACTER_ALL
		| B_CHARACTER_FLAGS | B_CHARACTER_SPACING | B_CHARACTER_POSITION);
	bool hidden = rPr.child("w:vanish") && is_on(rPr.child("w:vanish"));
	pugi::xml_node formatChange = rPr.child("w:rPrChange");
	if (formatChange) {
		// The look before: the run's properties in the change, on top of
		// what the paragraph gives.
		TextProperties before = text;
		pugi::xml_node old = formatChange.child("w:rPr");
		std::string oldStyle = old.child("w:rStyle").attribute("w:val")
			.value();
		before.attributes.style = 0;
		if (!oldStyle.empty()) {
			_Resolve(oldStyle, &before, NULL);
			std::map<std::string, int32>::iterator found
				= fStyleIDs.find(oldStyle);
			before.attributes.style = found != fStyleIDs.end()
				? found->second : 0;
		}
		TextProperties oldDirect;
		_ReadText(old, oldDirect);
		before.Apply(oldDirect);
		before.attributes.direct = oldDirect.mask & (B_CHARACTER_ALL
			| B_CHARACTER_FLAGS | B_CHARACTER_SPACING | B_CHARACTER_POSITION);
		before.attributes.change = 0;
		int32 change = _FormatChange(formatChange,
			properties.attributes.change);
		fDocument.SetChangeFormat(change, before.attributes);
		properties.attributes.change = change;
	}
	int32 link = _FieldLink();
	if (link != 0)
		properties.attributes.link = link;
	_RunContent(run, properties, hidden);
}


// Elements in elements deeper than this make the file unreadable: real
// documents stay far below it.
static const int32 kMaxDepth = 256;


void
Reader::_Inline(pugi::xml_node node, const TextProperties& text)
{
	if (fDepth >= kMaxDepth) {
		fTooDeep = true;
		return;
	}
	fDepth++;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		const char* name = child.name();
		if (strcmp(name, "w:r") == 0) {
			pugi::xml_node last;
			if (fFields.empty() && strcmp(child.child("w:fldChar")
					.attribute("w:fldCharType").value(), "begin") == 0
				&& _KeepField(child, &last, text)) {
				child = last;
				continue;
			}
			_Run(child, text);
		} else if (strcmp(name, "w:fldSimple") == 0) {
			if (!_InFieldCode() && _KeepSimpleField(child, text))
				continue;
			Field field;
			field.result = true;
			field.kind = _FieldKind(child.attribute("w:instr").value(),
				_InFieldCode() ? NULL : &field);
			if (field.kind != B_FIELD_NONE) {
				if (!_InFieldCode()) {
					TextProperties properties = text;
					TextProperties direct;
					_ReadText(child.child("w:r").child("w:rPr"), direct);
					properties.Apply(direct);
					properties.attributes.direct |= direct.mask
						& B_CHARACTER_LOOK;
					_EmitField(field, properties);
				}
			} else if (field.link != 0) {
				TextProperties linked = text;
				linked.attributes.link = field.link;
				_Inline(child, linked);
			} else
				_Inline(child, text);
		} else if (strcmp(name, "w:hyperlink") == 0) {
			// A link to a web address (a relationship) or to a bookmark.
			TextProperties linked = text;
			std::string url;
			Relationships::const_iterator relationship
				= fRelationships->find(child.attribute("r:id").value());
			if (relationship != fRelationships->end()
				&& relationship->second.external)
				url = relationship->second.target;
			const char* place = child.attribute("w:anchor").value();
			if (place[0] != '\0')
				url += std::string("#") + place;
			linked.attributes.link = url.empty() ? 0
				: fDocument.AddLink(url.c_str());
			_Inline(child, linked);
		} else if (strcmp(name, "w:bookmarkStart") == 0) {
			// Word's own marks (the last edit, the contents entries) are
			// left out.
			const char* mark = child.attribute("w:name").value();
			if (strcmp(mark, "_GoBack") == 0
				|| strncmp(mark, "_Toc", 4) == 0 || _InFieldCode())
				continue;
			int32 id = _Bookmark(mark);
			document_location place;
			if (id != 0
				&& fDocument.GetBookmarkLocation(id, &place) != B_OK) {
				TextProperties field = text;
				field.attributes.field = B_FIELD_BOOKMARK;
				field.attributes.field_target = id;
				field.attributes.field_form = 0;
				field.attributes.link = 0;
				_Append("\xef\xbf\xbc", 3, field);
			}
		} else if (strcmp(name, "w:ins") == 0
			|| strcmp(name, "w:moveTo") == 0
			|| strcmp(name, "w:del") == 0
			|| strcmp(name, "w:moveFrom") == 0) {
			// Round 6: tracked changes. A move is a deletion and an
			// insertion.
			bool deleted = strcmp(name, "w:del") == 0
				|| strcmp(name, "w:moveFrom") == 0;
			TextProperties changed = text;
			changed.attributes.change = _Change(child, deleted
				? B_CHANGE_DELETE : B_CHANGE_INSERT);
			_Inline(child, changed);
		} else if (strcmp(name, "w:commentRangeStart") == 0)
			_CommentMark(child.attribute("w:id").value(), text, true);
		else if (strcmp(name, "w:commentRangeEnd") == 0)
			_CommentMark(child.attribute("w:id").value(), text, false);
		else if (strcmp(name, "m:oMath") == 0
			|| strcmp(name, "m:oMathPara") == 0) {
			if (!_InFieldCode())
				_KeepEquation(child, text);
		} else if (strcmp(name, "w:sdt") == 0)
			_KeepControl(child, text);
		else if (strcmp(name, "mc:AlternateContent") == 0) {
			_Inline(alternate_part(child), text);
		} else if (strcmp(name, "w:smartTag") == 0
			|| strcmp(name, "w:customXml") == 0
			|| strcmp(name, "w:dir") == 0
			|| strcmp(name, "w:bdo") == 0)
			_Inline(child, text);
	}
	fDepth--;
}


void
Reader::_Paragraph(pugi::xml_node node)
{
	if (fFirstParagraph)
		fFirstParagraph = false;
	else {
		BParagraph* paragraph = new(std::nothrow) BParagraph(
			fBaseText.attributes);
		if (paragraph == NULL)
			throw (status_t)B_NO_MEMORY;
		if (fFlow->AddBlock(paragraph) != B_OK) {
			delete paragraph;
			throw (status_t)B_NO_MEMORY;
		}
		fParagraph = paragraph;
	}

	pugi::xml_node pPr = node.child("w:pPr");
	std::string styleName = pPr.child("w:pStyle").attribute("w:val").value();
	if (styleName.empty() || fStyles.find(styleName) == fStyles.end())
		styleName = fDefaultParagraphStyle;
	TextProperties text = fBaseText;
	ParagraphProperties paragraph = fBaseParagraph;
	_Resolve(styleName, &text, &paragraph);
	ParagraphProperties direct;
	_ReadParagraph(pPr, direct);
	paragraph.Apply(direct);
	if (paragraph.lineHeightPoints > 0) {
		float size = text.attributes.size > 0 ? text.attributes.size : 12.0f;
		paragraph.attributes.line_spacing = std::max(0.5f,
			paragraph.lineHeightPoints / (size * 1.2f));
	}

	// The document style, and what is set by hand. A paragraph in Normal
	// has no style; what differs from the document's defaults is its own.
	std::map<std::string, int32>::iterator id = fStyleIDs.find(styleName);
	paragraph.attributes.style = id != fStyleIDs.end() ? id->second : 0;
	uint32 directMask = direct.mask & B_PARAGRAPH_LOOK;
	if (paragraph.attributes.style == 0) {
		paragraph_attributes defaults;
		default_paragraph_attributes(&defaults);
		const paragraph_attributes& a = paragraph.attributes;
		if (a.alignment != defaults.alignment)
			directMask |= B_PARAGRAPH_ALIGNMENT;
		if (a.line_spacing != defaults.line_spacing)
			directMask |= B_PARAGRAPH_LINE_SPACING;
		if (a.space_before != defaults.space_before)
			directMask |= B_PARAGRAPH_SPACE_BEFORE;
		if (a.space_after != defaults.space_after)
			directMask |= B_PARAGRAPH_SPACE_AFTER;
		if (a.left_indent != defaults.left_indent)
			directMask |= B_PARAGRAPH_LEFT_INDENT;
		if (a.right_indent != defaults.right_indent)
			directMask |= B_PARAGRAPH_RIGHT_INDENT;
		if (a.first_line_indent != defaults.first_line_indent)
			directMask |= B_PARAGRAPH_FIRST_INDENT;
		if (a.flags != defaults.flags)
			directMask |= B_PARAGRAPH_FLAGS;
	}
	paragraph.attributes.direct = directMask;
	text.attributes.style = 0;
	text.attributes.direct = 0;
	text.attributes.field = B_FIELD_NONE;
	paragraph.attributes.flags |= fBreak;
	fBreak = 0;
	paragraph.attributes.list = 0;
	paragraph.attributes.list_level = 0;
	if (paragraph.numbering > 0) {
		paragraph.attributes.list = _List(paragraph.numbering);
		paragraph.attributes.list_level = std::max<int32>(0, paragraph.level);
	}
	// Round 6: a tracked change of the paragraph mark, and of the
	// paragraph's look.
	paragraph.attributes.change = 0;
	pugi::xml_node markProperties = pPr.child("w:rPr");
	if (markProperties.child("w:ins") || markProperties.child("w:moveTo")) {
		paragraph.attributes.change = _Change(markProperties.child("w:ins")
			? markProperties.child("w:ins") : markProperties.child("w:moveTo"),
			B_CHANGE_INSERT);
	} else if (markProperties.child("w:del")
		|| markProperties.child("w:moveFrom")) {
		paragraph.attributes.change = _Change(markProperties.child("w:del")
			? markProperties.child("w:del")
			: markProperties.child("w:moveFrom"), B_CHANGE_DELETE);
	}
	pugi::xml_node paragraphChange = pPr.child("w:pPrChange");
	if (paragraphChange) {
		pugi::xml_node old = paragraphChange.child("w:pPr");
		std::string oldStyle = old.child("w:pStyle").attribute("w:val")
			.value();
		if (oldStyle.empty() || fStyles.find(oldStyle) == fStyles.end())
			oldStyle = fDefaultParagraphStyle;
		TextProperties oldText = fBaseText;
		ParagraphProperties before = fBaseParagraph;
		_Resolve(oldStyle, &oldText, &before);
		ParagraphProperties oldDirect;
		_ReadParagraph(old, oldDirect);
		before.Apply(oldDirect);
		std::map<std::string, int32>::iterator oldID
			= fStyleIDs.find(oldStyle);
		before.attributes.style = oldID != fStyleIDs.end()
			? oldID->second : 0;
		before.attributes.direct = oldDirect.mask
			& B_PARAGRAPH_LOOK;
		before.attributes.list = before.numbering > 0
			? _List(before.numbering) : 0;
		before.attributes.list_level = std::max<int32>(0, before.level);
		before.attributes.change = 0;
		paragraph.attributes.change = _FormatChange(paragraphChange,
			paragraph.attributes.change);
		fDocument.SetChangeFormat(paragraph.attributes.change,
			before.attributes);
	}
	fParagraph->SetAttributes(paragraph.attributes, B_PARAGRAPH_ALL
		| B_PARAGRAPH_STYLE | B_PARAGRAPH_DIRECT | B_PARAGRAPH_LIST
		| B_PARAGRAPH_FLAGS | B_PARAGRAPH_CHANGE | B_PARAGRAPH_SHADING
		| B_PARAGRAPH_BORDER);
	if (!paragraph.tabs.empty()) {
		std::vector<tab_stop> stops;
		for (size_t i = 0; i < paragraph.tabs.size(); i++) {
			tab_stop stop;
			stop.position = paragraph.tabs[i].position;
			stop.kind = paragraph.tabs[i].kind;
			stops.push_back(stop);
		}
		struct ByPosition {
			bool operator()(const tab_stop& a, const tab_stop& b) const
			{
				return a.position < b.position;
			}
		};
		std::sort(stops.begin(), stops.end(), ByPosition());
		fParagraph->SetTabStops(&stops[0], static_cast<int32>(stops.size()));
	}

	BImageBlock* before = fLastImage;
	fLastImage = NULL;
	if (fPendingKept != 0) {
		_AppendKept(fPendingKept, B_FIELD_KEPT_START, text);
		fPendingKept = 0;
	}
	_Inline(node, text);
	// The empty paragraph keeps the look of its paragraph mark.
	if (fParagraph != NULL && fParagraph->Length() == 0) {
		TextProperties mark;
		_ReadText(pPr.child("w:rPr"), mark);
		TextProperties look = text;
		look.Apply(mark);
		look.attributes.direct = mark.mask & B_CHARACTER_LOOK;
		fParagraph->SetCharacterAttributes(0, 0, look.attributes,
			B_CHARACTER_LOOK | B_CHARACTER_STYLE | B_CHARACTER_DIRECT);
	}

	// A paragraph in the Caption style right after a picture is its
	// caption.
	const BStyle* style = fDocument.FindStyle(paragraph.attributes.style);
	if (fParagraph != NULL && before != NULL && fPendingImages.empty()
		&& style != NULL && strcmp(style->Name(), "Caption") == 0
		&& fFlow->CountBlocks() > 1
		&& fFlow->BlockAt(fFlow->CountBlocks() - 1) == fParagraph
		&& fFlow->BlockAt(fFlow->CountBlocks() - 2) == before
		&& before->Caption()[0] == '\0') {
		before->SetCaption(fParagraph->Text());
		delete fFlow->RemoveBlock(fFlow->CountBlocks() - 1);
		fParagraph = NULL;
	} else if (!fPendingImages.empty()) {
		// Inline pictures in the paragraph follow it; floating ones go
		// before it, so its text runs beside them. A paragraph that held
		// only pictures goes.
		int32 alignment = paragraph.attributes.alignment;
		int32 paragraphIndex = -1;
		if (fParagraph != NULL && fFlow->CountBlocks() > 0
			&& fFlow->BlockAt(fFlow->CountBlocks() - 1) == fParagraph) {
			if (fParagraph->Length() == 0)
				delete fFlow->RemoveBlock(fFlow->CountBlocks() - 1);
			else
				paragraphIndex = fFlow->CountBlocks() - 1;
		}
		fParagraph = NULL;
		for (size_t i = 0; i < fPendingImages.size(); i++) {
			BBlock* block = fPendingImages[i];
			BImageBlock* image = block->Kind() == B_IMAGE_BLOCK
				? static_cast<BImageBlock*>(block) : NULL;
			bool floating = image != NULL
				&& image->Format().wrap != B_IMAGE_WRAP_INLINE;
			if (image != NULL && !floating) {
				image_format format = image->Format();
				format.alignment = alignment;
				image->SetFormat(format);
			} else if (block->Kind() == B_SHAPE_BLOCK) {
				BShapeBlock* shape = static_cast<BShapeBlock*>(block);
				shape_format format = shape->Format();
				format.alignment = alignment;
				shape->SetFormat(format);
			} else if (block->Kind() == B_CHART_BLOCK) {
				BChartBlock* chart = static_cast<BChartBlock*>(block);
				chart_format format = chart->Format();
				format.alignment = alignment;
				chart->SetFormat(format);
			}
			if (floating && paragraphIndex >= 0) {
				if (fFlow->AddBlock(block, paragraphIndex) != B_OK)
					delete block;
				else
					paragraphIndex++;
			} else if (fFlow->AddBlock(block) != B_OK)
				delete block;
			else
				fLastImage = image;
		}
		fPendingImages.clear();
	}

	// The paragraph that holds a w:sectPr is the last of its section.
	pugi::xml_node sectPr = pPr.child("w:sectPr");
	if (sectPr && fSection != NULL && fFlow == fSection->Flow(B_BODY_FLOW))
		_EndSection(sectPr, false);
}


// #pragma mark - blocks


void
Reader::_AddBlock(BBlock* block)
{
	// The empty paragraph a new body starts with goes when a table comes
	// first.
	if (fFirstParagraph) {
		fFirstParagraph = false;
		if (fFlow->CountBlocks() == 1 && fFlow->BlockAt(0) == fParagraph
			&& fParagraph->Length() == 0)
			delete fFlow->RemoveBlock(0);
	}
	fParagraph = NULL;
	fLastImage = NULL;
	if (fFlow->AddBlock(block) != B_OK) {
		delete block;
		throw (status_t)B_NO_MEMORY;
	}
}


//! A picture in the package by its relationship ID; NULL when it is not.
BImageBlock*
Reader::_Picture(const char* id) const
{
	Relationships::const_iterator relationship = fRelationships->find(id);
	// A picture that is only linked, not in the package, is left out.
	if (id == NULL || id[0] == '\0' || relationship == fRelationships->end()
		|| relationship->second.external || fZip == NULL)
		return NULL;
	const std::string& path = relationship->second.target;
	size_t size = 0;
	void* data = zip_extract(fZip, path.c_str(), &fZipBudget, true, &size);
	if (data == NULL)
		return NULL;
	BImageBlock* image = new(std::nothrow) BImageBlock;
	if (image == NULL || image->SetData(data, size, mime_from_name(path))
			!= B_OK) {
		mz_free(data);
		delete image;
		return NULL;
	}
	mz_free(data);
	return image;
}


void
Reader::_Drawing(pugi::xml_node drawing)
{
	pugi::xml_node frame = drawing.child("wp:inline");
	bool inlined = !frame.empty();
	if (!frame)
		frame = drawing.child("wp:anchor");
	if (!frame)
		return;
	pugi::xml_node extent = frame.child("wp:extent");
	float width = std::max(1.0f, emu(extent.attribute("cx"), 144));
	float height = std::max(1.0f, emu(extent.attribute("cy"), 108));
	pugi::xml_node properties = frame.child("wp:docPr");
	const char* alt = properties.attribute("descr").value();
	if (alt[0] == '\0')
		alt = properties.attribute("title").value();

	pugi::xml_node data = frame.child("a:graphic").child("a:graphicData");
	pugi::xml_node picture = data.child("pic:pic");
	if (!picture) {
		const char* uri = data.attribute("uri").value();
		if (data.child("wps:wsp"))
			_Shape(data.child("wps:wsp"), width, height, alt);
		else if (data.child("c:chart")) {
			if (!_Chart(data.child("c:chart"), width, height, alt))
				_Lose("charts");
		} else if (data.child("wpg:wgp") || data.child("wpc:wpc"))
			_Lose("drawings");
		else if (strstr(uri, "/diagram") != NULL)
			_Lose("SmartArt");
		else if (strstr(uri, "/chart") != NULL)
			_Lose("charts");
		else
			_Lose("objects");
		return;
	}
	BImageBlock* image = _Picture(picture.child("pic:blipFill")
		.child("a:blip").attribute("r:embed").value());
	if (image == NULL)
		return;

	image_format format = image->Format();
	format.width = width;
	format.height = height;
	format.wrap = B_IMAGE_WRAP_INLINE;
	if (!inlined) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
		// SPDX-License-Identifier: MIT
		// The wrap, its sides and the place (craft-libs
		// docx/src/read/story/drawing.rs, anchor_float()). Word wraps a
		// position relative to the page's size in mc:AlternateContent; its
		// Fallback has the same place as an offset.
		std::vector<pugi::xml_node> children;
		for (pugi::xml_node child = frame.first_child(); child;
				child = child.next_sibling()) {
			if (strcmp(child.name(), "mc:AlternateContent") == 0) {
				pugi::xml_node fallback = child.child("mc:Fallback");
				for (pugi::xml_node inner = fallback.first_child(); inner;
						inner = inner.next_sibling())
					children.push_back(inner);
			} else
				children.push_back(child);
		}
		const char* behindDoc = frame.attribute("behindDoc").value();
		bool behind = strcmp(behindDoc, "1") == 0
			|| strcasecmp(behindDoc, "true") == 0
			|| strcasecmp(behindDoc, "on") == 0;
		format.wrap = B_IMAGE_WRAP_SQUARE;
		format.flags |= B_IMAGE_POSITIONED;
		for (size_t i = 0; i < children.size(); i++) {
			pugi::xml_node child = children[i];
			const char* name = child.name();
			if (strcmp(name, "wp:wrapSquare") == 0
				|| strcmp(name, "wp:wrapTight") == 0
				|| strcmp(name, "wp:wrapThrough") == 0) {
				format.wrap = strcmp(name, "wp:wrapSquare") == 0
					? B_IMAGE_WRAP_SQUARE : B_IMAGE_WRAP_TIGHT;
				const char* side = child.attribute("wrapText").value();
				if (strcasecmp(side, "left") == 0)
					format.side = B_IMAGE_SIDE_LEFT;
				else if (strcasecmp(side, "right") == 0)
					format.side = B_IMAGE_SIDE_RIGHT;
				else if (strcasecmp(side, "largest") == 0)
					format.side = B_IMAGE_SIDE_LARGEST;
				else
					format.side = B_IMAGE_SIDE_BOTH;
			} else if (strcmp(name, "wp:wrapTopAndBottom") == 0)
				format.wrap = B_IMAGE_WRAP_TOP_BOTTOM;
			else if (strcmp(name, "wp:wrapNone") == 0) {
				format.wrap = behind ? B_IMAGE_WRAP_BEHIND
					: B_IMAGE_WRAP_IN_FRONT;
			} else if (strcmp(name, "wp:positionH") == 0
				|| strcmp(name, "wp:positionV") == 0) {
				bool across = strcmp(name, "wp:positionH") == 0;
				const char* from = child.attribute("relativeFrom").value();
				int32 relative = B_IMAGE_RELATIVE_PARAGRAPH;
				if (strcmp(from, "page") == 0)
					relative = B_IMAGE_RELATIVE_PAGE;
				else if (strstr(from, "argin") != NULL)
					relative = B_IMAGE_RELATIVE_MARGIN;
				const char* align = child.child_value("wp:align");
				float offset = finite_measure(static_cast<float>(strtod(
					child.child_value("wp:posOffset"), NULL) / 12700.0), 0);
				if (across) {
					format.horizontal = relative;
					format.x = offset;
					if (align[0] != '\0') {
						format.flags |= B_IMAGE_ALIGNED;
						if (strcmp(align, "center") == 0)
							format.alignment = B_PARAGRAPH_ALIGN_CENTER;
						else if (strcmp(align, "right") == 0
							|| strcmp(align, "outside") == 0)
							format.alignment = B_PARAGRAPH_ALIGN_RIGHT;
						else
							format.alignment = B_PARAGRAPH_ALIGN_LEFT;
					}
				} else {
					format.vertical = relative;
					format.y = offset;
					// Down by an alignment: only at the top.
					if (align[0] != '\0' && strcmp(align, "top") != 0)
						_Lose("picture positions");
				}
			}
		}
		if (format.vertical == B_IMAGE_RELATIVE_PAGE)
			format.flags &= ~B_IMAGE_MOVES_WITH_TEXT;
		// SPDX-SnippetEnd
	}
	image->SetFormat(format);
	image->SetAltText(alt);
	fPendingImages.push_back(image);
}


// #pragma mark - shapes and charts


static void
to_hsl(const rgb_color& color, float* h, float* s, float* l)
{
	float r = color.red / 255.0f;
	float g = color.green / 255.0f;
	float b = color.blue / 255.0f;
	float high = std::max(r, std::max(g, b));
	float low = std::min(r, std::min(g, b));
	*l = (high + low) / 2;
	*h = *s = 0;
	if (high == low)
		return;
	float d = high - low;
	*s = *l > 0.5f ? d / (2 - high - low) : d / (high + low);
	if (high == r)
		*h = (g - b) / d + (g < b ? 6 : 0);
	else if (high == g)
		*h = (b - r) / d + 2;
	else
		*h = (r - g) / d + 4;
	*h /= 6;
}


static float
hue_part(float p, float q, float t)
{
	if (t < 0)
		t += 1;
	if (t > 1)
		t -= 1;
	if (t < 1.0f / 6)
		return p + (q - p) * 6 * t;
	if (t < 0.5f)
		return q;
	if (t < 2.0f / 3)
		return p + (q - p) * (2.0f / 3 - t) * 6;
	return p;
}


static rgb_color
from_hsl(float h, float s, float l, uint8 alpha)
{
	float r = l;
	float g = l;
	float b = l;
	if (s > 0) {
		float q = l < 0.5f ? l * (1 + s) : l + s - l * s;
		float p = 2 * l - q;
		r = hue_part(p, q, h + 1.0f / 3);
		g = hue_part(p, q, h);
		b = hue_part(p, q, h - 1.0f / 3);
	}
	return make_color(static_cast<uint8>(r * 255 + 0.5f), static_cast<uint8>(g * 255 + 0.5f),
		static_cast<uint8>(b * 255 + 0.5f), alpha);
}


/*!	The DrawingML colour in `parent` (a:srgbClr, a:schemeClr, a:sysClr or
	a:prstClr) with its changes (lumMod, lumOff, shade, tint, alpha).
	False when `parent` has none.
*/
bool
Reader::_Color(pugi::xml_node parent, rgb_color* color) const
{
	pugi::xml_node node;
	rgb_color value = make_color(0, 0, 0, 255);
	bool found = false;
	for (node = parent.first_child(); node && !found;
			node = node.next_sibling()) {
		const char* name = node.name();
		if (strcmp(name, "a:srgbClr") == 0)
			found = hex_color(node.attribute("val").value(), &value);
		else if (strcmp(name, "a:sysClr") == 0)
			found = hex_color(node.attribute("lastClr").value(), &value);
		else if (strcmp(name, "a:schemeClr") == 0) {
			std::string scheme = node.attribute("val").value();
			if (scheme == "tx1")
				scheme = "dk1";
			else if (scheme == "bg1")
				scheme = "lt1";
			else if (scheme == "tx2")
				scheme = "dk2";
			else if (scheme == "bg2")
				scheme = "lt2";
			std::map<std::string, rgb_color>::const_iterator theme
				= fThemeColors.find(scheme);
			if (theme != fThemeColors.end()) {
				value = theme->second;
				found = true;
			}
		} else if (strcmp(name, "a:prstClr") == 0) {
			const char* preset = node.attribute("val").value();
			found = true;
			if (strcmp(preset, "white") == 0)
				value = make_color(255, 255, 255, 255);
			else if (strcmp(preset, "red") == 0)
				value = make_color(255, 0, 0, 255);
			else if (strcmp(preset, "green") == 0)
				value = make_color(0, 128, 0, 255);
			else if (strcmp(preset, "blue") == 0)
				value = make_color(0, 0, 255, 255);
			else if (strcmp(preset, "black") != 0)
				found = false;
		}
		if (found)
			break;
	}
	if (!found)
		return false;

	for (pugi::xml_node change = node.first_child(); change;
			change = change.next_sibling()) {
		const char* name = change.name();
		float amount = change.attribute("val").as_int(100000) / 100000.0f;
		// Check of round 8, 2.18: alpha, shade and tint are a fixed
		// percentage from 0 to 100 (ST_PositiveFixedPercentage); a value
		// outside would wrap round in the uint8 casts below.
		if (strcmp(name, "a:alpha") == 0 || strcmp(name, "a:shade") == 0
			|| strcmp(name, "a:tint") == 0)
			amount = std::max(0.0f, std::min(1.0f, amount));
		if (strcmp(name, "a:alpha") == 0)
			value.alpha = static_cast<uint8>(std::min(255.0f, amount * 255 + 0.5f));
		else if (strcmp(name, "a:shade") == 0) {
			value.red = static_cast<uint8>(value.red * amount + 0.5f);
			value.green = static_cast<uint8>(value.green * amount + 0.5f);
			value.blue = static_cast<uint8>(value.blue * amount + 0.5f);
		} else if (strcmp(name, "a:tint") == 0) {
			value.red = static_cast<uint8>(255 - (255 - value.red) * amount + 0.5f);
			value.green = static_cast<uint8>(255 - (255 - value.green) * amount + 0.5f);
			value.blue = static_cast<uint8>(255 - (255 - value.blue) * amount + 0.5f);
		} else if (strcmp(name, "a:lumMod") == 0
			|| strcmp(name, "a:lumOff") == 0) {
			float h, s, l;
			to_hsl(value, &h, &s, &l);
			if (strcmp(name, "a:lumMod") == 0)
				l *= amount;
			else
				l += change.attribute("val").as_int(0) / 100000.0f;
			l = std::max(0.0f, std::min(1.0f, l));
			value = from_hsl(h, s, l, value.alpha);
		}
	}
	*color = value;
	return true;
}


//! The line and fill of a wps:wsp, from its own properties or its style.
void
Reader::_ShapeLook(pugi::xml_node shape, shape_format* format) const
{
	pugi::xml_node properties = shape.child("wps:spPr");
	pugi::xml_node style = shape.child("wps:style");

	if (properties.child("a:noFill"))
		format->fill_color.alpha = 0;
	else if (properties.child("a:solidFill"))
		_Color(properties.child("a:solidFill"), &format->fill_color);
	else if (style.child("a:fillRef")) {
		if (style.child("a:fillRef").attribute("idx").as_int(0) == 0
			|| !_Color(style.child("a:fillRef"), &format->fill_color))
			format->fill_color.alpha = 0;
	}

	pugi::xml_node line = properties.child("a:ln");
	pugi::xml_node lineStyle = style.child("a:lnRef");
	if (line.child("a:noFill"))
		format->line_color.alpha = 0;
	else {
		if (line.child("a:solidFill"))
			_Color(line.child("a:solidFill"), &format->line_color);
		else if (lineStyle) {
			if (lineStyle.attribute("idx").as_int(0) == 0
				|| !_Color(lineStyle, &format->line_color))
				format->line_color.alpha = 0;
		}
		// The Office theme's lines: 0.5, 1 and 1.5 points.
		float width = lineStyle
			? 0.5f * std::max(1, lineStyle.attribute("idx").as_int(1))
			: format->line_width;
		format->line_width = emu(line.attribute("w"), width);
		if (format->line_width <= 0)
			format->line_width = 0.75f;
	}
}


//! The paragraphs of a text box into its flow.
void
Reader::_TextBoxFlow(pugi::xml_node content, BShapeBlock* shape)
{
	// The pictures in the box stay in it, the paragraph around it keeps
	// its own; so do the fields.
	std::vector<BBlock*> outer;
	outer.swap(fPendingImages);
	std::vector<Field> fields;
	fields.swap(fFields);
	try {
		_CellFlow(content, shape->Flow());
	} catch (...) {
		for (size_t i = 0; i < fPendingImages.size(); i++)
			delete fPendingImages[i];
		fPendingImages.swap(outer);
		fFields.swap(fields);
		delete shape;
		throw;
	}
	// Review 1.14: a picture in a text box is not kept; the note says so.
	if (!fPendingImages.empty())
		_Lose("pictures");
	for (size_t i = 0; i < fPendingImages.size(); i++)
		delete fPendingImages[i];
	fPendingImages.swap(outer);
	fFields.swap(fields);
}


//! A DrawingML shape (wps:wsp): a text box, rectangle, ellipse or line.
void
Reader::_Shape(pugi::xml_node node, float width, float height,
	const char* alt)
{
	pugi::xml_node properties = node.child("wps:spPr");
	pugi::xml_node content = node.child("wps:txbx").child("w:txbxContent");
	const char* geometry = properties.child("a:prstGeom").attribute("prst")
		.value();
	shape_kind kind;
	if (content)
		kind = B_SHAPE_TEXT_BOX;
	else if (strcmp(geometry, "rect") == 0
		|| strcmp(geometry, "roundRect") == 0
		|| strcmp(geometry, "flowChartProcess") == 0)
		kind = B_SHAPE_RECTANGLE;
	else if (strcmp(geometry, "ellipse") == 0
		|| strcmp(geometry, "flowChartConnector") == 0)
		kind = B_SHAPE_ELLIPSE;
	else if (strcmp(geometry, "line") == 0
		|| strcmp(geometry, "straightConnector1") == 0) {
		pugi::xml_node line = properties.child("a:ln");
		const char* head = line.child("a:tailEnd").attribute("type").value();
		const char* start = line.child("a:headEnd").attribute("type")
			.value();
		kind = (head[0] != '\0' && strcmp(head, "none") != 0)
				|| (start[0] != '\0' && strcmp(start, "none") != 0)
			? B_SHAPE_ARROW : B_SHAPE_LINE;
	} else {
		// A figure Writan cannot draw.
		_Lose("shapes");
		return;
	}

	BShapeBlock* shape = new(std::nothrow) BShapeBlock(kind,
		fBaseText.attributes);
	if (shape == NULL || shape->InitCheck() != B_OK) {
		delete shape;
		throw (status_t)B_NO_MEMORY;
	}
	shape_format format = shape->Format();
	format.width = width;
	format.height = height;
	pugi::xml_node transform = properties.child("a:xfrm");
	bool flipH = transform.attribute("flipH").as_bool();
	bool flipV = transform.attribute("flipV").as_bool();
	if ((kind == B_SHAPE_LINE || kind == B_SHAPE_ARROW) && flipH != flipV)
		format.flags |= B_SHAPE_FLIP_LINE;
	_ShapeLook(node, &format);
	shape->SetFormat(format);
	shape->SetAltText(alt);
	if (content)
		_TextBoxFlow(content, shape);
	fPendingImages.push_back(shape);
}


// The text of a chart's c:tx or c:title: its cached string or its rich
// text.
static std::string
chart_text(pugi::xml_node node)
{
	pugi::xml_node cache = node.child("c:strRef").child("c:strCache");
	if (cache)
		return cache.child("c:pt").child_value("c:v");
	if (node.child("c:v"))
		return node.child_value("c:v");
	std::string text;
	for (pugi::xml_node paragraph = node.child("c:rich").child("a:p");
			paragraph; paragraph = paragraph.next_sibling("a:p")) {
		if (!text.empty())
			text += " ";
		for (pugi::xml_node run = paragraph.child("a:r"); run;
				run = run.next_sibling("a:r"))
			text += run.child_value("a:t");
	}
	return text;
}


// The points of a c:cat or c:val: their cache, or their literal values.
static pugi::xml_node
chart_points(pugi::xml_node node)
{
	const char* kSources[][2] = {
		{ "c:strRef", "c:strCache" }, { "c:numRef", "c:numCache" },
		{ "c:multiLvlStrRef", "c:multiLvlStrCache" }
	};
	for (size_t i = 0; i < sizeof(kSources) / sizeof(kSources[0]); i++) {
		pugi::xml_node cache = node.child(kSources[i][0])
			.child(kSources[i][1]);
		if (cache) {
			// Of several levels of labels, the innermost.
			if (cache.child("c:lvl"))
				return cache.child("c:lvl");
			return cache;
		}
	}
	if (node.child("c:strLit"))
		return node.child("c:strLit");
	return node.child("c:numLit");
}


/*!	A chart part (c:chart r:id): a bar, line or pie chart from its cached
	numbers. False when it is not one Writan can read.
*/
bool
Reader::_Chart(pugi::xml_node reference, float width, float height,
	const char* alt)
{
	Relationships::const_iterator relationship = fRelationships->find(
		reference.attribute("r:id").value());
	if (relationship == fRelationships->end()
		|| relationship->second.external)
		return false;
	pugi::xml_document xml;
	if (!_Load(relationship->second.target, xml))
		return false;
	pugi::xml_node chartNode = xml.child("c:chartSpace").child("c:chart");
	pugi::xml_node plot = chartNode.child("c:plotArea");
	pugi::xml_node group;
	int32 kind = B_CHART_BAR;
	for (pugi::xml_node child = plot.first_child(); child;
			child = child.next_sibling()) {
		const char* name = child.name();
		if (strcmp(name, "c:barChart") == 0
			|| strcmp(name, "c:bar3DChart") == 0)
			kind = B_CHART_BAR;
		else if (strcmp(name, "c:lineChart") == 0
			|| strcmp(name, "c:line3DChart") == 0
			|| strcmp(name, "c:areaChart") == 0)
			kind = B_CHART_LINE;
		else if (strcmp(name, "c:pieChart") == 0
			|| strcmp(name, "c:pie3DChart") == 0
			|| strcmp(name, "c:doughnutChart") == 0)
			kind = B_CHART_PIE;
		else
			continue;
		group = child;
		break;
	}
	if (!group || !group.child("c:ser"))
		return false;

	std::vector<pugi::xml_node> series;
	for (pugi::xml_node node = group.child("c:ser"); node;
			node = node.next_sibling("c:ser"))
		series.push_back(node);
	pugi::xml_node labels = chart_points(series[0].child("c:cat"));
	int32 rows = 0;
	for (size_t s = 0; s < series.size(); s++) {
		pugi::xml_node values = chart_points(series[s].child("c:val"));
		rows = std::max(rows, values.child("c:ptCount").attribute("val")
			.as_int(0));
	}
	rows = std::min(rows, BChartBlock::kMaxRows);
	int32 count = std::min(static_cast<int32>(series.size()), BChartBlock::kMaxSeries);
	if (rows < 1 || count < 1)
		return false;

	BChartBlock* chart = new(std::nothrow) BChartBlock;
	if (chart == NULL || chart->InitCheck() != B_OK
		|| chart->SetSize(rows, count) != B_OK) {
		delete chart;
		throw (status_t)B_NO_MEMORY;
	}
	for (int32 r = 0; r < rows; r++)
		chart->SetRowLabel(r, "");
	for (pugi::xml_node point = labels.child("c:pt"); point;
			point = point.next_sibling("c:pt")) {
		int32 index = point.attribute("idx").as_int(-1);
		if (index >= 0 && index < rows)
			chart->SetRowLabel(index, point.child_value("c:v"));
	}
	bool values = group.child("c:dLbls").child("c:showVal")
		.attribute("val").as_bool();
	for (int32 s = 0; s < count; s++) {
		chart->SetSeriesName(s, chart_text(series[s].child("c:tx")).c_str());
		pugi::xml_node points = chart_points(series[s].child("c:val"));
		for (pugi::xml_node point = points.child("c:pt"); point;
				point = point.next_sibling("c:pt")) {
			int32 index = point.attribute("idx").as_int(-1);
			if (index >= 0 && index < rows)
				chart->SetValue(index, s, strtod(point.child_value("c:v"),
					NULL));
		}
		pugi::xml_node labelsOn = series[s].child("c:dLbls");
		if (labelsOn && !labelsOn.child("c:delete").attribute("val")
				.as_bool() && labelsOn.child("c:showVal").attribute("val")
				.as_bool())
			values = true;
	}
	if (static_cast<int32>(series.size()) > count)
		_Lose("charts");

	chart_format format = chart->Format();
	format.kind = kind;
	format.width = width;
	format.height = height;
	format.flags = 0;
	if (chartNode.child("c:legend"))
		format.flags |= B_CHART_LEGEND;
	if (values)
		format.flags |= B_CHART_VALUES;
	chart->SetFormat(format);

	// A title without text is the name of the only series.
	std::string title;
	pugi::xml_node titleNode = chartNode.child("c:title");
	if (titleNode) {
		title = chart_text(titleNode.child("c:tx"));
		if (title.empty() && count == 1)
			title = chart->SeriesName(0);
	} else if (!chartNode.child("c:autoTitleDeleted").attribute("val")
			.as_bool() && count == 1)
		title = chart->SeriesName(0);
	chart->SetTitle(title.c_str());
	chart->SetAltText(alt);
	fPendingImages.push_back(chart);
	return true;
}


// #pragma mark - VML


// A VML length ("72pt", "1in", "2.5cm", "96px", "96"): points.
static float
vml_length(const std::string& value, float fallback)
{
	if (value.empty())
		return fallback;
	char* end = NULL;
	float number = strtof(value.c_str(), &end);
	if (end == value.c_str())
		return fallback;
	if (strncmp(end, "pt", 2) == 0)
		return number;
	if (strncmp(end, "in", 2) == 0)
		return number * 72.0f;
	if (strncmp(end, "cm", 2) == 0)
		return number * 72.0f / 2.54f;
	if (strncmp(end, "mm", 2) == 0)
		return number * 72.0f / 25.4f;
	if (strncmp(end, "em", 2) == 0)
		return number * 12.0f;
	// Pixels, also without a unit.
	return number * 0.75f;
}


// One property of a VML style attribute ("width:72pt;height:36pt").
static std::string
vml_style(const char* style, const char* property)
{
	std::string text = style;
	std::string key = std::string(property) + ":";
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find(';', start);
		if (end == std::string::npos)
			end = text.size();
		std::string part = text.substr(start, end - start);
		size_t first = part.find_first_not_of(" \t");
		if (first != std::string::npos
			&& part.compare(first, key.size(), key) == 0)
			return part.substr(first + key.size());
		start = end + 1;
	}
	return std::string();
}


// A VML colour: "#rrggbb", "#rgb" or a name, perhaps followed by
// " [64]".
static bool
vml_color(const char* value, rgb_color* color)
{
	std::string text = value;
	size_t space = text.find(' ');
	if (space != std::string::npos)
		text.erase(space);
	if (text.empty())
		return false;
	if (text[0] == '#') {
		text.erase(0, 1);
		if (text.size() == 3) {
			std::string wide;
			for (size_t i = 0; i < 3; i++)
				wide += std::string(2, text[i]);
			text = wide;
		}
		return hex_color(text.c_str(), color);
	}
	static const struct {
		const char*	name;
		uint32		value;
	} kNames[] = {
		{ "black", 0x000000 }, { "white", 0xffffff }, { "red", 0xff0000 },
		{ "green", 0x008000 }, { "blue", 0x0000ff }, { "yellow", 0xffff00 },
		{ "gray", 0x808080 }, { "silver", 0xc0c0c0 }, { "navy", 0x000080 },
		{ "maroon", 0x800000 }, { "lime", 0x00ff00 }, { "aqua", 0x00ffff },
		{ "fuchsia", 0xff00ff }, { "olive", 0x808000 },
		{ "purple", 0x800080 }, { "teal", 0x008080 }
	};
	for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++) {
		if (strcasecmp(text.c_str(), kNames[i].name) == 0) {
			*color = make_color((kNames[i].value >> 16) & 0xff,
				(kNames[i].value >> 8) & 0xff, kNames[i].value & 0xff, 255);
			return true;
		}
	}
	return false;
}


static bool
vml_false(pugi::xml_attribute attribute)
{
	const char* value = attribute.value();
	return strcmp(value, "f") == 0 || strcmp(value, "false") == 0;
}


/*!	Word's older drawings (w:pict, and the picture of an embedded object
	in w:object): pictures, rectangles, ellipses, lines and text boxes.
*/
void
Reader::_Vml(pugi::xml_node pict, bool object)
{
	if (object)
		_Lose("objects");
	for (pugi::xml_node node = pict.first_child(); node;
			node = node.next_sibling()) {
		if (node.type() != pugi::node_element)
			continue;
		const char* name = node.name();
		if (strcmp(name, "v:group") == 0) {
			_Lose("drawings");
			continue;
		}
		if (strcmp(name, "v:shape") == 0 && _Watermark(node))
			continue;
		bool line = strcmp(name, "v:line") == 0;
		if (strcmp(name, "v:shape") != 0 && strcmp(name, "v:rect") != 0
			&& strcmp(name, "v:roundrect") != 0
			&& strcmp(name, "v:oval") != 0 && !line
			&& strcmp(name, "v:image") != 0)
			continue;

		const char* style = node.attribute("style").value();
		float width = vml_length(vml_style(style, "width"), 144);
		float height = vml_length(vml_style(style, "height"), 108);
		const char* alt = node.attribute("alt").value();
		if (alt[0] == '\0')
			alt = node.attribute("o:title").value();

		pugi::xml_node imageData = node.child("v:imagedata");
		const char* id = imageData.attribute("r:id").value();
		if (id[0] == '\0')
			id = imageData.attribute("r:pict").value();
		if (id[0] == '\0')
			id = node.attribute("r:id").value();
		if (id[0] != '\0') {
			BImageBlock* image = _Picture(id);
			if (image == NULL)
				continue;
			image_format format = image->Format();
			format.width = std::max(1.0f, width);
			format.height = std::max(1.0f, height);
			format.wrap = B_IMAGE_WRAP_INLINE;
			image->SetFormat(format);
			image->SetAltText(alt);
			fPendingImages.push_back(image);
			continue;
		}

		pugi::xml_node content = node.child("v:textbox")
			.child("w:txbxContent");
		shape_kind kind;
		if (content)
			kind = B_SHAPE_TEXT_BOX;
		else if (line) {
			const char* head = node.child("v:stroke")
				.attribute("endarrow").value();
			const char* start = node.child("v:stroke")
				.attribute("startarrow").value();
			kind = (head[0] != '\0' && strcmp(head, "none") != 0)
					|| (start[0] != '\0' && strcmp(start, "none") != 0)
				? B_SHAPE_ARROW : B_SHAPE_LINE;
		} else if (strcmp(name, "v:oval") == 0)
			kind = B_SHAPE_ELLIPSE;
		else if (strcmp(name, "v:rect") == 0
			|| strcmp(name, "v:roundrect") == 0)
			kind = B_SHAPE_RECTANGLE;
		else {
			// A v:shape with a path of its own.
			_Lose("shapes");
			continue;
		}

		BShapeBlock* shape = new(std::nothrow) BShapeBlock(kind,
			fBaseText.attributes);
		if (shape == NULL || shape->InitCheck() != B_OK) {
			delete shape;
			throw (status_t)B_NO_MEMORY;
		}
		shape_format format = shape->Format();
		if (line && strcmp(name, "v:line") == 0) {
			// from="x,y" to="x,y"
			std::string from = node.attribute("from").value();
			std::string to = node.attribute("to").value();
			size_t a = from.find(',');
			size_t b = to.find(',');
			float x1 = vml_length(from.substr(0, a), 0);
			float y1 = a == std::string::npos ? 0
				: vml_length(from.substr(a + 1), 0);
			float x2 = vml_length(to.substr(0, b), 0);
			float y2 = b == std::string::npos ? 0
				: vml_length(to.substr(b + 1), 0);
			format.width = fabsf(x2 - x1);
			format.height = fabsf(y2 - y1);
			if ((x2 - x1) * (y2 - y1) < 0)
				format.flags |= B_SHAPE_FLIP_LINE;
		} else {
			format.width = width;
			format.height = line ? 0 : height;
		}
		// VML draws a white fill and a black line unless it says else.
		if (vml_false(node.attribute("filled")))
			format.fill_color.alpha = 0;
		else if (!vml_color(node.attribute("fillcolor").value(),
				&format.fill_color))
			format.fill_color = make_color(255, 255, 255, 255);
		if (vml_false(node.attribute("stroked")))
			format.line_color.alpha = 0;
		else {
			if (!vml_color(node.attribute("strokecolor").value(),
					&format.line_color))
				format.line_color = make_color(0, 0, 0, 255);
			format.line_width = vml_length(
				node.attribute("strokeweight").value(), 0.75f);
			if (format.line_width <= 0)
				format.line_width = 0.75f;
		}
		shape->SetFormat(format);
		shape->SetAltText(alt);
		if (content)
			_TextBoxFlow(content, shape);
		fPendingImages.push_back(shape);
	}
}


// #pragma mark - notes and contents


// #pragma mark - tracked changes and comments (round 6)


//! The seconds since 1970 of a UTC date (timegm() is not in every libc).
static time_t
utc_time(const struct tm& parts)
{
	int32 year = parts.tm_year + 1900;
	int32 month = parts.tm_mon + 1;
	year -= month <= 2 ? 1 : 0;
	int32 era = (year >= 0 ? year : year - 399) / 400;
	int32 yearOfEra = year - era * 400;
	int32 dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5
		+ parts.tm_mday - 1;
	int32 dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100
		+ dayOfYear;
	int64 days = static_cast<int64>(era) * 146097 + dayOfEra - 719468;
	return (time_t)(days * 86400 + parts.tm_hour * 3600 + parts.tm_min * 60
		+ parts.tm_sec);
}


//! "2026-12-04T10:20:00Z" as a time; 0 when it is not one.
static time_t
parse_time(const char* text)
{
	struct tm parts;
	memset(&parts, 0, sizeof(parts));
	if (sscanf(text, "%d-%d-%dT%d:%d:%d", &parts.tm_year, &parts.tm_mon,
			&parts.tm_mday, &parts.tm_hour, &parts.tm_min, &parts.tm_sec) < 3)
		return 0;
	parts.tm_year -= 1900;
	parts.tm_mon -= 1;
	return utc_time(parts);
}


//! A change for w:ins or w:del: the one before when it is of the same kind,
//! author and time.
int32
Reader::_Change(pugi::xml_node node, uint32 what)
{
	std::string author = node.attribute("w:author").value();
	std::string date = node.attribute("w:date").value();
	char kind[16];
	snprintf(kind, sizeof(kind), "%u\n", (unsigned)what);
	std::string key = kind + author + "\n" + date;
	if (fLastChange != 0 && key == fLastChangeKey)
		return fLastChange;
	fLastChange = fDocument.AddChange(what, author.c_str(),
		parse_time(date.c_str()));
	fLastChangeKey = key;
	return fLastChange;
}


//! A change of look (w:rPrChange, w:pPrChange) on text that may be inserted
//! or deleted too: a change of its own.
int32
Reader::_FormatChange(pugi::xml_node node, int32 change)
{
	uint32 what = 0;
	BString author = node.attribute("w:author").value();
	time_t when = parse_time(node.attribute("w:date").value());
	if (change != 0
		&& fDocument.GetChange(change, &what, &author, &when) != B_OK)
		what = 0;
	return fDocument.AddChange((what & (B_CHANGE_INSERT | B_CHANGE_DELETE))
		| B_CHANGE_FORMAT, author.String(), when);
}


//! comments.xml, with replies and resolved comments from
//! commentsExtended.xml (Word 2013).
void
Reader::_ReadComments()
{
	pugi::xml_document comments;
	if (!_Load(_Target(fDocumentRelationships, "/comments"), comments))
		return;
	struct Extended {
		std::string	parent;
		bool		done;
	};
	std::map<std::string, Extended> extended;
	pugi::xml_document extendedXML;
	if (_Load(_Target(fDocumentRelationships, "/commentsExtended"),
			extendedXML)) {
		pugi::xml_node root = extendedXML.child("w15:commentsEx");
		for (pugi::xml_node node = root.child("w15:commentEx"); node;
				node = node.next_sibling("w15:commentEx")) {
			Extended entry;
			entry.parent = node.attribute("w15:paraIdParent").value();
			entry.done = strcmp(node.attribute("w15:done").value(), "1") == 0;
			extended[node.attribute("w15:paraId").value()] = entry;
		}
	}
	std::map<std::string, int32> byParagraph;
	pugi::xml_node root = comments.child("w:comments");
	for (pugi::xml_node comment = root.child("w:comment"); comment;
			comment = comment.next_sibling("w:comment")) {
		// Its text: the paragraphs, one per line.
		std::string text;
		std::string paraID;
		for (pugi::xml_node p = comment.child("w:p"); p;
				p = p.next_sibling("w:p")) {
			if (!paraID.empty() || p.previous_sibling("w:p"))
				text += "\n";
			for_each_descendant(p, [&](pugi::xml_node piece) {
				if (strcmp(piece.name(), "w:t") == 0)
					text += piece.child_value();
				return true;
			});
			paraID = p.attribute("w14:paraId").value();
		}
		int32 parent = 0;
		bool done = false;
		std::map<std::string, Extended>::iterator found
			= extended.find(paraID);
		if (found != extended.end()) {
			done = found->second.done;
			std::map<std::string, int32>::iterator up
				= byParagraph.find(found->second.parent);
			if (up != byParagraph.end())
				parent = up->second;
		}
		int32 id = fDocument.AddComment(comment.attribute("w:author").value(),
			parse_time(comment.attribute("w:date").value()), text.c_str(),
			parent);
		if (id == 0)
			continue;
		if (done)
			fDocument.SetCommentResolved(id, true);
		if (parent != 0)
			fReplies.insert(id);
		if (!paraID.empty())
			byParagraph[paraID] = id;
		fComments[comment.attribute("w:id").value()] = id;
	}
}


//! The start or end of a comment in the text; a reply has none of its own.
void
Reader::_CommentMark(const char* wordID, const TextProperties& text,
	bool start)
{
	std::map<std::string, int32>::iterator found = fComments.find(wordID);
	if (found == fComments.end() || _InFieldCode())
		return;
	int32 id = found->second;
	if (fReplies.count(id) != 0)
		return;
	std::set<int32>& done = start ? fCommentsStarted : fCommentsEnded;
	if (done.count(id) != 0 || (!start && fCommentsStarted.count(id) == 0))
		return;
	done.insert(id);
	TextProperties mark = text;
	mark.attributes.field = start ? B_FIELD_COMMENT_START
		: B_FIELD_COMMENT_END;
	mark.attributes.field_target = id;
	mark.attributes.field_form = 0;
	mark.attributes.link = 0;
	mark.attributes.change = 0;
	_Append("\xef\xbf\xbc", 3, mark);
}


// #pragma mark - kept as read (format version 5)


struct MarkupWriter : pugi::xml_writer {
	std::string	text;

	virtual void write(const void* data, size_t size)
	{
		text.append(reinterpret_cast<const char*>(data), size);
	}
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/docx/src/read/embed.rs (HANDLED_RELS, keep_unmodelled,
// keep_part_tree, keep_part, rel_ids): what the package holds that Writan
// neither reads nor writes goes back as it was, with every part it
// reaches.

// Relationship types (their last part) that Writan reads into the document
// or writes itself, or that a part only names by ID: not kept as parts.
static const char* kHandledRelationships[] = {
	"officeDocument", "core-properties", "extended-properties", "styles",
	"numbering", "settings", "footnotes", "endnotes", "comments",
	"commentsExtended", "commentsIds", "commentsExtensible", "vbaProject",
	"vbaData", "keyMapCustomizations", "attachedToolbars", "header",
	"footer", "image", "hyperlink", "oleObject", "package", "chart",
	"chartEx", "chartUserShapes", "diagramData", "diagramDrawing",
	"diagramLayout", "diagramQuickStyle", "diagramColors", "video", "audio",
	"media", "control", "subDocument", "ink", "attachedTemplate", NULL
};


static std::string
relationship_tail(const std::string& type)
{
	size_t slash = type.rfind('/');
	return slash == std::string::npos ? type : type.substr(slash + 1);
}


static bool
handled_relationship(const std::string& type)
{
	std::string tail = relationship_tail(type);
	for (int32 i = 0; kHandledRelationships[i] != NULL; i++) {
		if (tail == kHandledRelationships[i])
			return true;
	}
	return false;
}


//! An attribute that holds a relationship ID: r:id, r:embed, r:link,
//! r:pict, r:dm and the others, and VML's o:relid.
static bool
is_relationship_attribute(const char* name)
{
	return strncmp(name, "r:", 2) == 0 || strcmp(name, "o:relid") == 0;
}


static void
relationship_ids(pugi::xml_node node, std::set<std::string>& ids,
	int32 depth)
{
	if (depth > kMaxNestingDepth)
		return;
	for (pugi::xml_attribute attribute = node.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		if (is_relationship_attribute(attribute.name()))
			ids.insert(attribute.value());
	}
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_element)
			relationship_ids(child, ids, depth + 1);
	}
}


void
Reader::_ReadContentTypes()
{
	pugi::xml_document xml;
	if (!_Load("[Content_Types].xml", xml))
		return;
	pugi::xml_node root = xml.child("Types");
	for (pugi::xml_node node = root.child("Default"); node;
			node = node.next_sibling("Default")) {
		fDefaultTypes[lower_case(node.attribute("Extension").value())]
			= node.attribute("ContentType").value();
	}
	for (pugi::xml_node node = root.child("Override"); node;
			node = node.next_sibling("Override")) {
		std::string name = node.attribute("PartName").value();
		if (!name.empty() && name[0] == '/')
			name.erase(0, 1);
		fOverrideTypes[lower_case(name)]
			= node.attribute("ContentType").value();
	}
}


std::string
Reader::_ContentType(const std::string& part) const
{
	std::string name = lower_case(part);
	std::map<std::string, std::string>::const_iterator found
		= fOverrideTypes.find(name);
	if (found != fOverrideTypes.end())
		return found->second;
	size_t dot = name.rfind('.');
	if (dot != std::string::npos && name.find('/', dot) == std::string::npos) {
		found = fDefaultTypes.find(name.substr(dot + 1));
		if (found != fDefaultTypes.end())
			return found->second;
	}
	return "application/octet-stream";
}


//! One part's bytes and content type, not its relationships. A part that
//! is kept already only takes `reference` when it had none.
bool
Reader::_KeepPart(const std::string& part, const char* reference)
{
	std::string name = lower_case(part);
	if (fKeptParts.count(name) != 0) {
		if (reference == NULL || reference[0] == '\0')
			return true;
		for (int32 i = 0; i < fDocument.CountKeptParts(); i++) {
			BString format;
			BString path;
			BString type;
			BString old;
			const void* data;
			size_t size;
			if (fDocument.GetKeptPart(i, &format, &path, &type, &old, &data,
					&size) != B_OK || format != "docx"
				|| lower_case(path.String()) != name || old.Length() > 0)
				continue;
			std::string copy(reinterpret_cast<const char*>(data), size);
			fDocument.AddKeptPart("docx", path.String(), type.String(),
				reference, copy.data(), copy.size());
			break;
		}
		return true;
	}
	if (part.empty() || part[0] == '/' || part.find("..") != std::string::npos
		|| name == "[content_types].xml" || name == lower_case(fMainPart))
		return false;
	std::string type = ends_with(name, ".rels") ? std::string()
		: _ContentType(part);
	status_t status;
	std::map<std::string, std::string>::iterator extracted
		= fExtracted.find(name);
	if (extracted != fExtracted.end()) {
		status = fDocument.AddKeptPart("docx", part.c_str(), type.c_str(),
			reference != NULL ? reference : "", extracted->second.data(),
			extracted->second.size());
		fExtracted.erase(extracted);
	} else {
		size_t size = 0;
		void* data = zip_extract(fZip, part.c_str(), &fZipBudget, false,
			&size);
		if (data == NULL)
			return false;
		status = fDocument.AddKeptPart("docx", part.c_str(), type.c_str(),
			reference != NULL ? reference : "", data, size);
		mz_free(data);
	}
	if (status != B_OK) {
		_Lose("parts");
		return false;
	}
	fKeptParts.insert(name);
	return true;
}


//! Part `root` and every part it reaches through its relationships, with
//! their relationship parts. False when `root` cannot be kept.
bool
Reader::_KeepPartTree(const std::string& root, const char* reference)
{
	if (ends_with(lower_case(root), ".rels"))
		return false;
	bool known = fKeptParts.count(lower_case(root)) != 0;
	if (!_KeepPart(root, reference))
		return false;
	if (known)
		return true;
	std::vector<std::string> todo(1, root);
	while (!todo.empty()) {
		std::string part = todo.back();
		todo.pop_back();
		Relationships relationships;
		_LoadRelationships(part, relationships);
		if (relationships.empty())
			continue;
		std::string folder = folder_of(part);
		_KeepPart(folder + "_rels/" + part.substr(folder.size()) + ".rels",
			"");
		for (Relationships::const_iterator i = relationships.begin();
				i != relationships.end(); i++) {
			if (i->second.external
				|| fKeptParts.count(lower_case(i->second.target)) != 0)
				continue;
			if (_KeepPart(i->second.target, ""))
				todo.push_back(i->second.target);
		}
	}
	return true;
}


/*!	The parts the package and the main document relate to that Writan does
	not read: web settings, the font table, the theme, custom XML, building
	blocks (the glossary), a thumbnail and others. A relationship the main
	document names by ID goes with that element, or not at all.
*/
void
Reader::_KeepUnread(pugi::xml_node main, const Relationships& package)
{
	std::set<std::string> referenced;
	relationship_ids(main, referenced, 0);
	struct Owner {
		const Relationships*	relationships;
		const char*				prefix;
	} owners[] = {
		{ &package, "P" },
		{ &fDocumentRelationships, "D" }
	};
	bool glossary = false;
	for (int32 o = 0; o < 2; o++) {
		const Relationships& relationships = *owners[o].relationships;
		for (Relationships::const_iterator i = relationships.begin();
				i != relationships.end(); i++) {
			const Relationship& relationship = i->second;
			if (relationship.external || handled_relationship(relationship.type)
				|| relationship.type.find_first_of("\t\r\n")
					!= std::string::npos
				|| (o == 1 && referenced.count(i->first) != 0))
				continue;
			if (relationship_tail(relationship.type) == "glossaryDocument") {
				if (glossary)
					continue;
				glossary = true;
			}
			std::string reference = std::string(owners[o].prefix) + "\t"
				+ relationship.type;
			_KeepPartTree(relationship.target, reference.c_str());
		}
	}
}
// SPDX-SnippetEnd


//! The settings part as read, which the writer merges its own settings
//! into, with the relationships of its own (an attached template, a mail
//! merge source) and the parts they reach.
void
Reader::_KeepSettings(const std::string& part)
{
	if (!part.empty())
		_KeepPartTree(part, "settings");
}


//! The sibling nodes `first` to `last` as read, with the namespaces of
//! their part, and the parts they refer to; the ID of the kept piece, or 0.
int32
Reader::_KeepMarkup(pugi::xml_node first, pugi::xml_node last,
	const char* text, uint32 flags, pugi::xml_node also)
{
	pugi::xml_document kept;
	pugi::xml_node root = kept.append_child("r5:kept");
	pugi::xml_node source = first.root().first_child();
	while (source && source.type() != pugi::node_element)
		source = source.next_sibling();
	for (pugi::xml_attribute attribute = source.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		if (strncmp(attribute.name(), "xmlns", 5) == 0
			|| strcmp(attribute.name(), "mc:Ignorable") == 0)
			root.append_copy(attribute);
	}
	for (pugi::xml_node node = first; node; node = node.next_sibling()) {
		root.append_copy(node);
		if (node == last)
			break;
	}
	// Review 4.20: a node kept with the range that is not next to it.
	if (also)
		root.append_copy(also);
	// Bookmarks and comments are Writan's to write.
	std::vector<pugi::xml_node> marks;
	struct Marks : pugi::xml_tree_walker {
		std::vector<pugi::xml_node>* marks;

		virtual bool for_each(pugi::xml_node& node)
		{
			const char* name = node.name();
			if (strcmp(name, "w:bookmarkStart") == 0
				|| strcmp(name, "w:bookmarkEnd") == 0
				|| strcmp(name, "w:commentRangeStart") == 0
				|| strcmp(name, "w:commentRangeEnd") == 0
				|| strcmp(name, "w:commentReference") == 0)
				marks->push_back(node);
			return true;
		}
	} walker;
	walker.marks = &marks;
	root.traverse(walker);
	for (size_t i = 0; i < marks.size(); i++)
		marks[i].parent().remove_child(marks[i]);

	// The parts it refers to, by the relationships of the part it is in.
	std::set<std::string> ids;
	relationship_ids(root, ids, 0);
	std::string links;
	for (std::set<std::string>::const_iterator i = ids.begin();
			i != ids.end(); i++) {
		Relationships::const_iterator found = fRelationships->find(*i);
		if (found == fRelationships->end()
			|| i->find_first_of("\t\r\n") != std::string::npos
			|| found->second.type.find_first_of("\t\r\n") != std::string::npos
			|| found->second.target.find_first_of("\t\r\n")
				!= std::string::npos)
			return 0;
		if (!found->second.external
			&& !_KeepPartTree(found->second.target, ""))
			return 0;
		links += *i + "\t" + found->second.type + "\t"
			+ found->second.target + "\t"
			+ (found->second.external ? "1" : "0") + "\n";
	}
	MarkupWriter writer;
	root.print(writer, "", pugi::format_raw, pugi::encoding_utf8);
	int32 id = fDocument.AddKept(text, flags);
	if (id == 0)
		return 0;
	if (fDocument.SetKeptMarkup(id, "docx", writer.text.c_str(),
			links.c_str()) != B_OK) {
		fDocument.RemoveKept(id);
		return 0;
	}
	return id;
}


void
Reader::_AppendKept(int32 id, int32 field, const TextProperties& text)
{
	TextProperties mark = text;
	mark.attributes.field = field;
	mark.attributes.field_target = id;
	mark.attributes.field_form = 0;
	mark.attributes.link = 0;
	_Append("\xef\xbf\xbc", 3, mark);
}


//! The text of every `element` in `node`, in order.
static void
element_text(pugi::xml_node node, const char* element, std::string& text,
	int32 depth)
{
	if (depth > kMaxNestingDepth)
		return;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		if (strcmp(child.name(), element) == 0)
			text += child.child_value();
		else
			element_text(child, element, text, depth + 1);
	}
}


// Fields that Writan reads into the document; any other is kept as read.
static bool
field_read(const std::string& instruction)
{
	std::vector<std::string> words = field_words(instruction);
	if (words.empty())
		return true;
	static const char* kRead[] = { "PAGE", "NUMPAGES", "SECTIONPAGES",
		"DATE", "TIME", "AUTHOR", "TITLE", "FILENAME", "HYPERLINK", "TOC",
		NULL };
	for (int32 i = 0; kRead[i] != NULL; i++) {
		if (strcasecmp(words[0].c_str(), kRead[i]) == 0)
			return true;
	}
	return (strcasecmp(words[0].c_str(), "REF") == 0
			|| strcasecmp(words[0].c_str(), "PAGEREF") == 0)
		&& words.size() > 1 && words[1][0] != '\\';
}


// What the runs of a field hold, from its w:fldChar begin.
struct FieldScan {
	int32			depth;
	bool			separated;
	bool			ended;
	std::string		instruction;
	std::string		result;

	FieldScan() : depth(0), separated(false), ended(false) {}

	void Scan(pugi::xml_node node, int32 level)
	{
		if (ended || level > kMaxNestingDepth)
			return;
		const char* name = node.name();
		if (strcmp(name, "w:fldChar") == 0) {
			const char* type = node.attribute("w:fldCharType").value();
			if (strcmp(type, "begin") == 0)
				depth++;
			else if (strcmp(type, "separate") == 0 && depth == 1)
				separated = true;
			else if (strcmp(type, "end") == 0 && --depth <= 0)
				ended = true;
			return;
		}
		if (strcmp(name, "w:instrText") == 0) {
			if (depth == 1 && !separated)
				instruction += node.child_value();
			return;
		}
		if (strcmp(name, "w:t") == 0) {
			if (depth >= 1 && separated)
				result += node.child_value();
			return;
		}
		for (pugi::xml_node child = node.first_child(); child && !ended;
				child = child.next_sibling()) {
			if (child.type() == pugi::node_element)
				Scan(child, level + 1);
		}
	}
};


/*!	A field that Writan does not read, from the run with its w:fldChar
	begin to the run with its end in the same paragraph: one piece that
	shows its result, a form field's value or a check box.
*/
bool
Reader::_KeepField(pugi::xml_node begin, pugi::xml_node* last,
	const TextProperties& text)
{
	FieldScan scan;
	pugi::xml_node end;
	int32 count = 0;
	for (pugi::xml_node node = begin; node && count < 10000;
			node = node.next_sibling(), count++) {
		if (node.type() != pugi::node_element)
			continue;
		scan.Scan(node, 0);
		if (scan.ended) {
			end = node;
			break;
		}
	}
	if (!end || field_read(scan.instruction))
		return false;
	std::vector<std::string> words = field_words(scan.instruction);
	std::string kind = words.empty() ? std::string() : words[0];
	uint32 flags = B_KEPT_FIELD;
	std::string shown = scan.result;
	pugi::xml_node form = begin.child("w:fldChar").child("w:ffData");
	if (strcasecmp(kind.c_str(), "FORMTEXT") == 0)
		flags = B_KEPT_FORM;
	else if (strcasecmp(kind.c_str(), "FORMCHECKBOX") == 0) {
		flags = B_KEPT_FORM;
		pugi::xml_node box = form.child("w:checkBox");
		pugi::xml_node checked = box.child("w:checked");
		if (!checked)
			checked = box.child("w:default");
		bool on = checked && (checked == box.child("w:checked")
			? is_on(checked) : checked.attribute("w:val").as_int(0) != 0);
		shown = on ? "\xe2\x98\x92" : "\xe2\x98\x90";
	} else if (strcasecmp(kind.c_str(), "FORMDROPDOWN") == 0) {
		flags = B_KEPT_FORM;
		pugi::xml_node list = form.child("w:ddList");
		int32 index = list.child("w:result")
			? list.child("w:result").attribute("w:val").as_int(0)
			: list.child("w:default").attribute("w:val").as_int(0);
		shown.clear();
		for (pugi::xml_node entry = list.child("w:listEntry"); entry;
				entry = entry.next_sibling("w:listEntry"), index--) {
			if (index == 0) {
				shown = entry.attribute("w:val").value();
				break;
			}
		}
	}
	TextProperties properties = text;
	TextProperties direct;
	_ReadText(begin.child("w:rPr"), direct);
	properties.Apply(direct);
	properties.attributes.direct |= direct.mask & B_CHARACTER_LOOK;
	int32 id = _KeepMarkup(begin, end, shown.c_str(), flags);
	if (id == 0)
		return false;
	_AppendKept(id, B_FIELD_KEPT, properties);
	*last = end;
	return true;
}


bool
Reader::_KeepSimpleField(pugi::xml_node field, const TextProperties& text)
{
	if (field_read(field.attribute("w:instr").value()))
		return false;
	std::string shown;
	element_text(field, "w:t", shown, 0);
	TextProperties properties = text;
	TextProperties direct;
	_ReadText(field.child("w:r").child("w:rPr"), direct);
	properties.Apply(direct);
	properties.attributes.direct |= direct.mask & B_CHARACTER_LOOK;
	int32 id = _KeepMarkup(field, field, shown.c_str(), B_KEPT_FIELD);
	if (id == 0)
		return false;
	_AppendKept(id, B_FIELD_KEPT, properties);
	return true;
}


//! An equation (Office Math, m:oMath or m:oMathPara), round 8: a
//! B_FIELD_EQUATION run. One the kit cannot read, and a display equation
//! of more than one line (an m:oMathPara with more m:oMath), is kept as
//! read.
void
Reader::_KeepEquation(pugi::xml_node node, const TextProperties& text)
{
	int32 lines = 0;
	if (strcmp(node.name(), "m:oMathPara") == 0) {
		for (pugi::xml_node child = node.first_child(); child;
				child = child.next_sibling()) {
			if (child.type() == pugi::node_element
				&& strcmp(child.name(), "m:oMathParaPr") != 0)
				lines++;
		}
	}
	MarkupWriter source;
	node.print(source, "", pugi::format_raw, pugi::encoding_utf8);
	BEquation equation;
	if (lines <= 1
		&& equation.SetTo(source.text.c_str(), B_EQUATION_OFFICE_MATH) == B_OK
		&& !equation.IsEmpty()) {
		// Check of round 8, N11: a matrix or nesting past the limits.
		if (equation.WasCut())
			_Lose("equation parts");
		int32 id = fDocument.AddEquation(equation);
		if (id != 0) {
			TextProperties mark = text;
			mark.attributes.field = B_FIELD_EQUATION;
			mark.attributes.field_target = id;
			mark.attributes.field_form = 0;
			mark.attributes.link = 0;
			_Append("\xef\xbf\xbc", 3, mark);
			return;
		}
	}
	std::string shown;
	element_text(node, "m:t", shown, 0);
	int32 id = _KeepMarkup(node, node, shown.c_str(), B_KEPT_EQUATION);
	if (id == 0) {
		_Lose("equations");
		return;
	}
	_AppendKept(id, B_FIELD_KEPT, text);
}


/*!	Review 4.20: w:sdtPr and w:sdtEndPr are kept, in their order, and
	nothing between them: a w:sdtEndPr after w:sdtContent (Word writes it
	before) does not take the content along. Sets `last` and `also` for
	_KeepMarkup().
*/
static void
control_properties(pugi::xml_node properties, pugi::xml_node end,
	pugi::xml_node* last, pugi::xml_node* also)
{
	*last = properties;
	*also = pugi::xml_node();
	if (!end)
		return;
	pugi::xml_node next = properties.next_sibling();
	while (next && next.type() != pugi::node_element)
		next = next.next_sibling();
	if (next == end)
		*last = end;
	else
		*also = end;
}


//! A content control in a paragraph: its properties are kept, its content
//! is read and stays editable.
void
Reader::_KeepControl(pugi::xml_node sdt, const TextProperties& text)
{
	pugi::xml_node content = sdt.child("w:sdtContent");
	pugi::xml_node properties = sdt.child("w:sdtPr");
	pugi::xml_node end = sdt.child("w:sdtEndPr");
	int32 id = 0;
	if (properties && !_InFieldCode()) {
		pugi::xml_node last;
		pugi::xml_node also;
		control_properties(properties, end, &last, &also);
		id = _KeepMarkup(properties, last, "", B_KEPT_CONTROL, also);
	}
	if (id != 0)
		_AppendKept(id, B_FIELD_KEPT_START, text);
	_Inline(content, text);
	if (id != 0)
		_AppendKept(id, B_FIELD_KEPT_END, text);
}


//! A content control around paragraphs; false when it does not start and
//! end with a paragraph, and its content is read as it was.
bool
Reader::_KeepBlockControl(pugi::xml_node sdt)
{
	pugi::xml_node content = sdt.child("w:sdtContent");
	pugi::xml_node properties = sdt.child("w:sdtPr");
	pugi::xml_node first;
	pugi::xml_node last;
	for (pugi::xml_node child = content.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		if (!first)
			first = child;
		last = child;
	}
	if (!properties || !first || strcmp(first.name(), "w:p") != 0
		|| strcmp(last.name(), "w:p") != 0 || !fFields.empty()
		|| fPendingKept != 0)
		return false;
	// A watermark is the document's, not a control.
	if (strcmp(properties.child("w:docPartObj").child("w:docPartGallery")
			.attribute("w:val").value(), "Watermarks") == 0)
		return false;
	pugi::xml_node end = sdt.child("w:sdtEndPr");
	pugi::xml_node endLast;
	pugi::xml_node also;
	control_properties(properties, end, &endLast, &also);
	int32 id = _KeepMarkup(properties, endLast, "",
		B_KEPT_CONTROL | B_KEPT_BLOCK, also);
	if (id == 0)
		return false;
	fPendingKept = id;
	_Body(content);
	if (fPendingKept == id) {
		fPendingKept = 0;
		return true;
	}
	BParagraph* paragraph = fParagraph;
	for (int32 b = fFlow->CountBlocks() - 1; paragraph == NULL && b >= 0;
			b--) {
		if (fFlow->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK)
			paragraph = static_cast<BParagraph*>(fFlow->BlockAt(b));
	}
	if (paragraph != NULL) {
		character_attributes mark = fBaseText.attributes;
		mark.field = B_FIELD_KEPT_END;
		mark.field_target = id;
		mark.field_form = 0;
		mark.link = 0;
		mark.change = 0;
		paragraph->InsertText(paragraph->Length(), "\xef\xbf\xbc", 3, mark);
	}
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/docx/src/read/story/vml.rs (vml_watermark): Word's
// watermark is a VML text shape in the header, named PowerPlusWaterMark-
// Object, or one placed absolutely in the middle of the margins.
bool
Reader::_Watermark(pugi::xml_node shape)
{
	pugi::xml_node path = shape.child("v:textpath");
	if (!path || vml_false(path.attribute("on")))
		return false;
	const char* style = shape.attribute("style").value();
	bool word = strncmp(shape.attribute("id").value(),
		"PowerPlusWaterMarkObject", 24) == 0;
	bool placed = strcasecmp(vml_style(style, "position").c_str(),
			"absolute") == 0
		&& strcasecmp(vml_style(style, "mso-position-horizontal").c_str(),
			"center") == 0
		&& strcasecmp(vml_style(style, "mso-position-vertical").c_str(),
			"center") == 0;
	if (!word && !placed)
		return false;
	std::string text = path.attribute("string").value();
	if (text.find_first_not_of(" \t\r\n") == std::string::npos)
		return false;
	watermark_format format;
	default_watermark_format(&format);
	std::string family = vml_style(path.attribute("style").value(),
		"font-family");
	if (family.size() >= 2 && (family[0] == '"' || family[0] == '\'')
		&& family[family.size() - 1] == family[0])
		family = family.substr(1, family.size() - 2);
	strlcpy(format.family, family.c_str(), sizeof(format.family));
	rgb_color color;
	if (vml_color(shape.attribute("fillcolor").value(), &color))
		format.color = color;
	float opacity = 1;
	std::string value = shape.child("v:fill").attribute("opacity").value();
	if (!value.empty()) {
		opacity = value[value.size() - 1] == 'f'
			? atof(value.c_str()) / 65536.0f : atof(value.c_str());
	}
	format.color.alpha = opacity < 1 ? 128 : 255;
	format.width = std::min(4000.0f, vml_length(vml_style(style, "width"), 0));
	format.height = std::min(4000.0f,
		vml_length(vml_style(style, "height"), 0));
	std::string rotation = vml_style(style, "rotation");
	format.flags = !rotation.empty() && atof(rotation.c_str()) != 0
		? B_WATERMARK_DIAGONAL : 0;
	fDocument.SetWatermark(text.substr(0, utf8_prefix(text.c_str(),
		text.size(), 800)).c_str(), &format);
	return true;
}
// SPDX-SnippetEnd


//! footnotes.xml or endnotes.xml, by w:id.
void
Reader::_ReadNotes(int32 kind)
{
	int32 index = kind == B_ENDNOTE ? 1 : 0;
	if (fNotesRead[index])
		return;
	fNotesRead[index] = true;
	std::string part = _Target(fDocumentRelationships,
		kind == B_ENDNOTE ? "/endnotes" : "/footnotes");
	if (!_Load(part, fNotesXML[index]))
		return;
	_LoadRelationships(part, fNoteRelationships[index]);
	pugi::xml_node root = fNotesXML[index].child(kind == B_ENDNOTE
		? "w:endnotes" : "w:footnotes");
	const char* element = kind == B_ENDNOTE ? "w:endnote" : "w:footnote";
	for (pugi::xml_node note = root.child(element); note;
			note = note.next_sibling(element)) {
		// The separator lines are the page's, not notes.
		const char* type = note.attribute("w:type").value();
		if (type[0] == '\0' || strcmp(type, "normal") == 0)
			fNoteNodes[index][note.attribute("w:id").value()] = note;
	}
}


//! A footnote or endnote: its text into a new note, its number here.
void
Reader::_Note(pugi::xml_node reference, const TextProperties& text,
	int32 kind)
{
	_ReadNotes(kind);
	int32 index = kind == B_ENDNOTE ? 1 : 0;
	std::map<std::string, pugi::xml_node>::iterator found
		= fNoteNodes[index].find(reference.attribute("w:id").value());
	if (found == fNoteNodes[index].end() || fDepth >= kMaxDepth)
		return;
	int32 id = fDocument.AddNote((note_kind)kind);
	BFlow* flow = fDocument.NoteAt(id);
	if (flow == NULL)
		return;

	// The note's paragraphs, read like a table cell with the note part's
	// relationships; a picture of the paragraph around it stays with that
	// paragraph.
	pugi::xml_node node = found->second;
	fNoteNodes[index].erase(found);
		// read once, also when the file names it twice
	std::vector<BBlock*> outer;
	outer.swap(fPendingImages);
	std::vector<Field> fields;
	fields.swap(fFields);
	const Relationships* relationships = fRelationships;
	fRelationships = &fNoteRelationships[index];
	try {
		_CellFlow(node, flow);
	} catch (...) {
		for (size_t i = 0; i < fPendingImages.size(); i++)
			delete fPendingImages[i];
		fPendingImages.swap(outer);
		fFields.swap(fields);
		fRelationships = relationships;
		throw;
	}
	// A note holds text only: a picture in it is named in r5:lost.
	if (!fPendingImages.empty())
		_Lose("pictures in notes");
	for (size_t i = 0; i < fPendingImages.size(); i++)
		delete fPendingImages[i];
	fPendingImages.swap(outer);
	fFields.swap(fields);
	fRelationships = relationships;
	// Word puts a space between the note's number and its text.
	if (flow->CountBlocks() > 0
		&& flow->BlockAt(0)->Kind() == B_PARAGRAPH_BLOCK) {
		BParagraph* first = static_cast<BParagraph*>(flow->BlockAt(0));
		if (first->Length() > 0 && first->Text()[0] == ' ')
			first->DeleteText(0, 1);
	}

	TextProperties field = text;
	field.attributes.field = B_FIELD_NOTE;
	field.attributes.field_target = id;
	field.attributes.field_form = 0;
	field.attributes.link = 0;
	_Append("\xef\xbf\xbc", 3, field);
}


/*!	A table of contents: the w:sdt Word puts around its TOC field. Writan
	makes the entries itself, so only the levels, the switches and the
	title are read. False when `sdt` is something else.
*/
static void
runs_field_parts(pugi::xml_node paragraph, std::vector<pugi::xml_node>* out)
{
	for (pugi::xml_node child = paragraph.first_child(); child;
			child = child.next_sibling()) {
		const char* name = child.name();
		if (strcmp(name, "w:fldSimple") == 0) {
			out->push_back(child);
			continue;
		}
		pugi::xml_node run = child;
		if (strcmp(name, "w:hyperlink") == 0 || strcmp(name, "w:ins") == 0
			|| strcmp(name, "w:sdt") == 0)
			run = child.child("w:r");
		else if (strcmp(name, "w:r") != 0)
			continue;
		for (; run; run = run.next_sibling("w:r")) {
			for (pugi::xml_node part = run.first_child(); part;
					part = part.next_sibling()) {
				if (strcmp(part.name(), "w:fldChar") == 0
					|| strcmp(part.name(), "w:instrText") == 0)
					out->push_back(part);
			}
			if (strcmp(name, "w:r") == 0)
				break;
		}
	}
}


bool
Reader::_Contents(pugi::xml_node sdt)
{
	if (fSection == NULL || fFlow != fSection->Flow(B_BODY_FLOW))
		return false;
	const char* gallery = sdt.child("w:sdtPr").child("w:docPartObj")
		.child("w:docPartGallery").attribute("w:val").value();
	if (strcmp(gallery, "Table of Contents") != 0)
		return false;
	pugi::xml_node content = sdt.child("w:sdtContent");

	// The TOC field's instruction.
	std::string instruction;
	for (pugi::xml_node paragraph = content.child("w:p"); paragraph;
			paragraph = paragraph.next_sibling("w:p")) {
		std::vector<pugi::xml_node> codes;
		runs_field_parts(paragraph, &codes);
		for (size_t i = 0; i < codes.size(); i++) {
			pugi::xml_node code = codes[i];
			instruction += strcmp(code.name(), "w:fldSimple") == 0
				? code.attribute("w:instr").value() : code.child_value();
		}
	}
	// The title: the paragraph in the TOC Heading style before the field.
	std::string title;
	for (pugi::xml_node paragraph = content.child("w:p"); paragraph;
			paragraph = paragraph.next_sibling("w:p")) {
		std::string style = paragraph.child("w:pPr").child("w:pStyle")
			.attribute("w:val").value();
		std::map<std::string, Style>::const_iterator found
			= fStyles.find(style);
		bool heading = style == "TOCHeading" || (found != fStyles.end()
			&& strcasecmp(found->second.name.c_str(), "TOC Heading") == 0);
		if (!heading)
			break;
		for (pugi::xml_node run = paragraph.child("w:r"); run;
				run = run.next_sibling("w:r")) {
			for (pugi::xml_node text = run.child("w:t"); text;
					text = text.next_sibling("w:t"))
				title += text.child_value();
		}
		break;
	}
	return _AddContents(instruction, content, title);
}


/*!	A TOC field without the w:sdt around it, which starts in `paragraph`:
	the last paragraph of the field, or an empty node when `paragraph`
	starts no TOC field.
*/
pugi::xml_node
Reader::_ContentsField(pugi::xml_node paragraph, std::string* instruction)
{
	if (fSection == NULL || fFlow != fSection->Flow(B_BODY_FLOW))
		return pugi::xml_node();
	// The first field of the paragraph and its instruction.
	std::vector<pugi::xml_node> codes;
	runs_field_parts(paragraph, &codes);
	size_t i = 0;
	if (codes.size() == 0 || strcmp(codes[0].name(), "w:fldChar") != 0
		|| strcmp(codes[0].attribute("w:fldCharType").value(), "begin") != 0)
		return pugi::xml_node();
	for (i = 1; i < codes.size()
			&& strcmp(codes[i].name(), "w:instrText") == 0; i++)
		*instruction += codes[i].child_value();
	std::vector<std::string> words = field_words(*instruction);
	if (words.empty() || strcasecmp(words[0].c_str(), "TOC") != 0)
		return pugi::xml_node();

	// The paragraph where the field ends. An unclosed field stops after
	// a bounded run of paragraphs, so a crafted file cannot scan the rest.
	int32 depth = 0;
	int32 looked = 0;
	for (pugi::xml_node node = paragraph; node; node = node.next_sibling()) {
		if (node.type() != pugi::node_element)
			continue;
		if (strcmp(node.name(), "w:p") == 0 && ++looked > kMaxTocParagraphs)
			return pugi::xml_node();
		std::vector<pugi::xml_node> marks;
		runs_field_parts(node, &marks);
		for (size_t m = 0; m < marks.size(); m++) {
			if (strcmp(marks[m].name(), "w:fldChar") != 0)
				continue;
			const char* type = marks[m].attribute("w:fldCharType").value();
			if (strcmp(type, "begin") == 0)
				depth++;
			else if (strcmp(type, "end") == 0 && --depth == 0)
				return node;
		}
	}
	return pugi::xml_node();
}


//! Removes the runs up to the field's end mark from  paragraph when text
//! follows that mark. Returns whether such text was left.
bool
Reader::_TrimFieldEnd(pugi::xml_node paragraph)
{
	pugi::xml_node endRun;
	for (pugi::xml_node node = paragraph.first_child(); node;
			node = node.next_sibling()) {
		bool mark = false;
		for_each_descendant(node, [&](pugi::xml_node inner) {
			mark = strcmp(inner.name(), "w:fldChar") == 0
				&& strcmp(inner.attribute("w:fldCharType").value(), "end")
					== 0;
			return !mark;
		});
		if (mark || strcmp(node.name(), "w:fldChar") == 0)
			endRun = node;
	}
	if (!endRun)
		return false;

	bool text = false;
	for (pugi::xml_node node = endRun.next_sibling(); node && !text;
			node = node.next_sibling()) {
		text = strcmp(node.name(), "w:t") == 0;
		for_each_descendant(node, [&](pugi::xml_node inner) {
			text = text || strcmp(inner.name(), "w:t") == 0;
			return !text;
		});
	}
	if (!text)
		return false;

	pugi::xml_node node = paragraph.first_child();
	while (node) {
		pugi::xml_node next = node.next_sibling();
		bool done = node == endRun;
		if (strcmp(node.name(), "w:pPr") != 0)
			paragraph.remove_child(node);
		if (done)
			break;
		node = next;
	}
	return true;
}


//! A contents block from a TOC field's instruction.
bool
Reader::_AddContents(const std::string& instruction, pugi::xml_node scope,
	const std::string& title)
{
	std::vector<std::string> words = field_words(instruction);
	size_t start = 0;
	while (start < words.size() && strcasecmp(words[start].c_str(), "TOC"))
		start++;
	if (start == words.size())
		return false;

	BContentsBlock* contents = new(std::nothrow) BContentsBlock;
	if (contents == NULL)
		throw (status_t)B_NO_MEMORY;
	contents_format format = contents->Format();
	format.levels = 3;
	format.flags = B_CONTENTS_PAGE_NUMBERS | B_CONTENTS_DOT_LEADERS;
	for (size_t i = start + 1; i < words.size(); i++) {
		if (words[i] == "\\o") {
			// "1-3"
			if (i + 1 < words.size() && words[i + 1][0] != '\\') {
				std::string range = words[++i];
				size_t dash = range.find('-');
				int32 last = atoi(dash == std::string::npos ? range.c_str()
					: range.c_str() + dash + 1);
				if (last > 0)
					format.levels = std::max(1, std::min(3, static_cast<int32>(last)));
			}
		} else if (words[i] == "\\h")
			format.flags |= B_CONTENTS_LINKS;
		else if (words[i] == "\\n")
			format.flags &= ~(B_CONTENTS_PAGE_NUMBERS
				| B_CONTENTS_DOT_LEADERS);
	}
	// Dot leaders: the first entry's tab, when the field's result has one.
	pugi::xml_node tab;
	for_each_descendant(scope, [&](pugi::xml_node node) {
		if (strcmp(node.name(), "w:tab") == 0
			&& strcmp(node.parent().name(), "w:tabs") == 0
			&& strcmp(node.parent().parent().name(), "w:pPr") == 0)
			tab = node;
		return !tab;
	});
	if (tab && (format.flags & B_CONTENTS_PAGE_NUMBERS) != 0) {
		const char* leader = tab.attribute("w:leader").value();
		if (leader[0] == '\0' || strcmp(leader, "none") == 0)
			format.flags &= ~B_CONTENTS_DOT_LEADERS;
	}
	contents->SetFormat(format);

	contents->SetTitle(title.c_str());
	_AddBlock(contents);
	return true;
}


//! The blocks of a table cell, read into `cell`.
void
Reader::_CellFlow(pugi::xml_node node, BFlow* cell)
{
	BFlow* flow = fFlow;
	BParagraph* paragraph = fParagraph;
	bool first = fFirstParagraph;
	BImageBlock* lastImage = fLastImage;
	uint32 pendingBreak = fBreak;

	fFlow = cell;
	cell->MakeEmpty();
	fFirstParagraph = false;
	fParagraph = NULL;
	fLastImage = NULL;
	fBreak = 0;
	_Body(node);
	bool hasParagraph = false;
	for (int32 b = 0; b < cell->CountBlocks(); b++)
		hasParagraph = hasParagraph
			|| cell->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK;
	if (!hasParagraph) {
		BParagraph* empty = new(std::nothrow) BParagraph(
			fBaseText.attributes);
		if (empty == NULL || cell->AddBlock(empty) != B_OK) {
			delete empty;
			throw (status_t)B_NO_MEMORY;
		}
	}

	fFlow = flow;
	fParagraph = paragraph;
	fFirstParagraph = first;
	fLastImage = lastImage;
	fBreak = pendingBreak;
}


static bool
border_on(pugi::xml_node border)
{
	if (!border)
		return false;
	const char* value = border.attribute("w:val").value();
	return value[0] != '\0' && strcmp(value, "nil") != 0
		&& strcmp(value, "none") != 0;
}


//! The w:tblBorders of the table, or of its style and the styles above.
pugi::xml_node
Reader::_TableBorders(pugi::xml_node table)
{
	pugi::xml_node borders = table.child("w:tblPr").child("w:tblBorders");
	if (borders)
		return borders;
	std::string id = table.child("w:tblPr").child("w:tblStyle")
		.attribute("w:val").value();
	for (int32 depth = 0; depth < 32 && !id.empty(); depth++) {
		StyleMap::iterator style = fStyles.find(id);
		if (style == fStyles.end())
			break;
		borders = style->second.node.child("w:tblPr").child("w:tblBorders");
		if (borders)
			return borders;
		id = style->second.basedOn;
	}
	return pugi::xml_node();
}


//! The base of the paragraphs in the table's cells, on `paragraph`. Word
//! does not use the spacing of w:docDefaults in a table: there the table's
//! style (or the default table style) comes in its place, and without one
//! a paragraph has no space after and single lines. Normal still wins.
void
Reader::_TableParagraph(pugi::xml_node table, ParagraphProperties* paragraph)
{
	const uint32 kSpacing = B_PARAGRAPH_SPACE_BEFORE | B_PARAGRAPH_SPACE_AFTER
		| B_PARAGRAPH_LINE_SPACING;
	ParagraphProperties normal;
	StyleMap::iterator found = fStyles.find(fDefaultParagraphStyle);
	if (found != fStyles.end())
		normal = found->second.paragraph;
	if ((normal.mask & B_PARAGRAPH_SPACE_BEFORE) == 0)
		paragraph->attributes.space_before = 0;
	if ((normal.mask & B_PARAGRAPH_SPACE_AFTER) == 0)
		paragraph->attributes.space_after = 0;
	if ((normal.mask & B_PARAGRAPH_LINE_SPACING) == 0) {
		paragraph->attributes.line_spacing = 1.0f;
		paragraph->lineHeightPoints = 0;
	}

	std::string id = table.child("w:tblPr").child("w:tblStyle")
		.attribute("w:val").value();
	if (id.empty()) {
		for (StyleMap::iterator i = fStyles.begin(); i != fStyles.end(); i++) {
			if (i->second.isDefault && i->second.type == "table") {
				id = i->first;
				break;
			}
		}
	}
	std::vector<const Style*> chain;
	for (int32 depth = 0; depth < 32 && !id.empty(); depth++) {
		StyleMap::iterator style = fStyles.find(id);
		if (style == fStyles.end())
			break;
		chain.push_back(&style->second);
		id = style->second.basedOn;
	}
	for (size_t i = chain.size(); i-- > 0;) {
		ParagraphProperties own = chain[i]->paragraph;
		// What Normal sets itself stays.
		own.mask &= ~(normal.mask & kSpacing);
		paragraph->Apply(own);
	}
}


namespace {

struct CellNode {
	pugi::xml_node	node;
	int32			column;
	int32			span;
	int32			merge;		// 0: none, 1: restart, 2: continue
};

}


void
Reader::_Table(pugi::xml_node node)
{
	static const int32 kMaxColumns = 64;
	static const int32 kMaxRows = 10000;

	// In Word the table style comes between the document's defaults and
	// the paragraph style: Table Grid takes the space after a paragraph
	// in a cell away.
	struct BaseParagraph {
		ParagraphProperties&	base;
		ParagraphProperties		saved;
		BaseParagraph(ParagraphProperties& base)
			: base(base), saved(base) {}
		~BaseParagraph() { base = saved; }
	} restore(fBaseParagraph);
	_TableParagraph(node, &fBaseParagraph);

	std::vector<float> widths;
	for (pugi::xml_node column = node.child("w:tblGrid").child("w:gridCol");
			column && static_cast<int32>(widths.size()) < kMaxColumns;
			column = column.next_sibling("w:gridCol"))
		widths.push_back(std::max(0.0f, twips(column.attribute("w:w"), 0)));

	// The rows and their cells on the grid.
	std::vector<std::vector<CellNode> > rows;
	int32 headerRows = 0;
	bool headerDone = false;
	int32 columns = static_cast<int32>(widths.size());
	std::vector<float> rowHeights;
	std::vector<bool> rowMayBreak;
	for (pugi::xml_node row = node.child("w:tr");
			row && static_cast<int32>(rows.size()) < kMaxRows;
			row = row.next_sibling("w:tr")) {
		pugi::xml_node rowProperties = row.child("w:trPr");
		if (!headerDone && rowProperties.child("w:tblHeader")
			&& is_on(rowProperties.child("w:tblHeader")))
			headerRows++;
		else
			headerDone = true;
		float rowHeight = 0;
		pugi::xml_node trHeight = rowProperties.child("w:trHeight");
		if (trHeight)
			rowHeight = std::max(0.0f, twips(trHeight.attribute("w:val"), 0));
		rowHeights.push_back(rowHeight);
		pugi::xml_node cantSplit = rowProperties.child("w:cantSplit");
		rowMayBreak.push_back(!(cantSplit && is_on(cantSplit)));
		int32 column = std::max(0, rowProperties.child("w:gridBefore")
			.attribute("w:val").as_int(0));
		std::vector<CellNode> cells;
		for (pugi::xml_node cell = row.first_child(); cell;
				cell = cell.next_sibling()) {
			pugi::xml_node content = cell;
			if (strcmp(cell.name(), "w:sdt") == 0)
				content = cell.child("w:sdtContent").child("w:tc");
			if (strcmp(content.name(), "w:tc") != 0)
				continue;
			pugi::xml_node properties = content.child("w:tcPr");
			CellNode entry;
			entry.node = content;
			entry.column = column;
			entry.span = std::max(1, std::min(kMaxColumns,
				properties.child("w:gridSpan").attribute("w:val").as_int(1)));
			entry.merge = 0;
			pugi::xml_node merge = properties.child("w:vMerge");
			if (merge) {
				entry.merge = strcmp(merge.attribute("w:val").value(),
					"restart") == 0 ? 1 : 2;
			}
			if (column >= kMaxColumns) {
				// Review 1.14: the cells past the limit are lost.
				_Lose("table rows");
				break;
			}
			entry.span = std::min(entry.span, kMaxColumns - column);
			cells.push_back(entry);
			column += entry.span;
		}
		columns = std::max(columns, column);
		rows.push_back(cells);
		if (static_cast<int32>(rows.size()) >= kMaxRows
			&& row.next_sibling("w:tr"))
			_Lose("table rows");
	}
	if (rows.empty())
		return;
	columns = std::min(std::max<int32>(columns, 1), kMaxColumns);

	float textWidth = std::max(72.0f, fSection != NULL
		? fSection->PageSetup().width - fSection->PageSetup().left_margin
			- fSection->PageSetup().right_margin : fPage.width
			- fPage.left_margin - fPage.right_margin);
	widths.resize(columns, 0);
	float known = 0;
	int32 unknown = 0;
	for (int32 c = 0; c < columns; c++) {
		if (widths[c] > 0)
			known += widths[c];
		else
			unknown++;
	}
	float tableWidth = known;
	pugi::xml_node width = node.child("w:tblPr").child("w:tblW");
	const char* widthType = width.attribute("w:type").value();
	if (strcmp(widthType, "dxa") == 0 && width.attribute("w:w").as_float(0) > 0)
		tableWidth = std::max(known, twips(width.attribute("w:w"), 0));
	else if (strcmp(widthType, "pct") == 0) {
		const char* value = width.attribute("w:w").value();
		float fraction = strchr(value, '%') != NULL ? strtof(value, NULL) / 100
			: strtof(value, NULL) / 5000;
		if (fraction > 0)
			tableWidth = std::max(known, textWidth * std::min(fraction, 1.0f));
	}
	if (tableWidth <= 0)
		tableWidth = textWidth;
	for (int32 c = 0; c < columns; c++) {
		if (widths[c] <= 0) {
			widths[c] = std::max(18.0f,
				(tableWidth - known) / std::max<int32>(1, unknown));
		}
	}

	if (columns > 0 && static_cast<int64>(rows.size()) * columns > kMaxTableCells) {
		int32 keep = static_cast<int32>(kMaxTableCells / columns);
		if (keep < 1)
			return;
		rows.resize(keep);
		_Lose("table rows");
	}
	if (!table_fits(static_cast<int32>(rows.size()), columns))
		return;
	std::unique_ptr<BTable> table(new(std::nothrow) BTable(static_cast<int32>(rows.size()),
		columns, tableWidth, fBaseText.attributes));
	if (!table || table->InitCheck() != B_OK)
		throw (status_t)B_NO_MEMORY;
	for (int32 c = 0; c < columns; c++)
		table->SetColumnWidth(c, widths[c]);

	// Merged cells first: a cell that goes on from the one above makes that
	// one a row longer.
	std::vector<std::vector<int32> > origin(rows.size(),
		std::vector<int32>(columns, -1));
	std::vector<std::vector<int32> > rowSpans(rows.size(),
		std::vector<int32>(columns, 1));
	for (size_t r = 0; r < rows.size(); r++) {
		for (size_t i = 0; i < rows[r].size(); i++) {
			CellNode& cell = rows[r][i];
			int32 c = cell.column;
			if (cell.merge == 2 && r > 0 && origin[r - 1][c] >= 0) {
				int32 top = origin[r - 1][c];
				rowSpans[top][c]++;
				origin[r][c] = top;
			} else {
				cell.merge = cell.merge == 2 ? 0 : cell.merge;
				origin[r][c] = static_cast<int32>(r);
			}
		}
	}

	pugi::xml_node borders = _TableBorders(node);
	std::vector<std::vector<rgb_color> > backgrounds(rows.size(),
		std::vector<rgb_color>(columns, make_color(0, 0, 0, 0)));
	for (size_t r = 0; r < rows.size(); r++) {
		for (size_t i = 0; i < rows[r].size(); i++) {
			const CellNode& cell = rows[r][i];
			int32 c = cell.column;
			if (origin[r][c] != static_cast<int32>(r))
				continue;
			pugi::xml_node properties = cell.node.child("w:tcPr");
			table_cell_format format;
			default_table_cell_format(&format);
			format.column_span = cell.span;
			format.row_span = rowSpans[r][c];
			const char* vertical = properties.child("w:vAlign")
				.attribute("w:val").value();
			if (strcmp(vertical, "center") == 0)
				format.vertical_alignment = B_CELL_ALIGN_MIDDLE;
			else if (strcmp(vertical, "bottom") == 0)
				format.vertical_alignment = B_CELL_ALIGN_BOTTOM;
			rgb_color background;
			if (hex_color(properties.child("w:shd").attribute("w:fill").value(),
					&background))
				backgrounds[r][c] = background;
			table->SetCellFormat(static_cast<int32>(r), c, format);
			_CellFlow(cell.node, table->CellAt(static_cast<int32>(r), c));
		}
	}

	table_format format = table->Format();
	format.header_rows = std::min(headerRows, static_cast<int32>(rows.size()));
	bool outside = border_on(borders.child("w:top"))
		|| border_on(borders.child("w:bottom"));
	if (border_on(borders.child("w:insideH"))
		&& border_on(borders.child("w:insideV")))
		format.borders = B_TABLE_ALL_BORDERS;
	else if (border_on(borders.child("w:insideH")))
		format.borders = B_TABLE_ROW_BORDERS;
	else if (outside && rows.size() == 1)
		format.borders = B_TABLE_ALL_BORDERS;
	else
		format.borders = B_TABLE_NO_BORDERS;
	pugi::xml_node sample = borders.child("w:insideH");
	if (!border_on(sample))
		sample = borders.child("w:top");
	if (border_on(sample)) {
		// w:sz is in eighths of a point.
		float size = sample.attribute("w:sz").as_float(4) / 8.0f;
		format.border_width = std::max(0.25f, std::min(6.0f, size));
		rgb_color color;
		if (hex_color(sample.attribute("w:color").value(), &color))
			format.border_color = color;
		else
			format.border_color = make_color(0, 0, 0, 255);
	}
	pugi::xml_node margins = node.child("w:tblPr").child("w:tblCellMar");
	if (margins.child("w:left"))
		format.cell_padding = twips(margins.child("w:left").attribute("w:w"),
			format.cell_padding);

	// One colour for all header rows is the header colour; every second
	// row of one colour, the others plain, is banded. Any other colour is
	// the cell's own.
	struct Same {
		static bool Color(const rgb_color& a, const rgb_color& b)
		{
			return a.red == b.red && a.green == b.green && a.blue == b.blue
				&& a.alpha == b.alpha;
		}
	};
	rgb_color none = make_color(0, 0, 0, 0);
	int32 header = format.header_rows;
	bool headerSame = header > 0 && backgrounds[0][0].alpha != 0;
	for (int32 r = 0; r < header && headerSame; r++) {
		for (int32 c = 0; c < columns && headerSame; c++) {
			headerSame = origin[r][c] != r
				|| Same::Color(backgrounds[r][c], backgrounds[0][0]);
		}
	}
	if (headerSame)
		format.header_color = backgrounds[0][0];
	else if (header > 0)
		format.header_color = make_color(255, 255, 255, 0);
	int32 bodyRows = static_cast<int32>(rows.size()) - header;
	bool banded = bodyRows >= 2 && backgrounds[header + 1][0].alpha != 0;
	rgb_color band = banded ? backgrounds[header + 1][0] : none;
	for (int32 r = header; r < static_cast<int32>(rows.size()) && banded; r++) {
		bool odd = (r - header) % 2 == 1;
		for (int32 c = 0; c < columns && banded; c++) {
			banded = origin[r][c] != r
				|| Same::Color(backgrounds[r][c], odd ? band : none);
		}
	}
	if (banded) {
		format.flags |= B_TABLE_BANDED;
		format.band_color = band;
	}
	table->SetFormat(format);
	for (int32 r = 0; r < table->CountRows() && r < static_cast<int32>(rowHeights.size());
			r++) {
		if (rowHeights[r] > 0)
			table->SetRowHeight(r, rowHeights[r]);
		if (!rowMayBreak[r])
			table->SetRowMayBreak(r, false);
	}
	for (int32 r = 0; r < static_cast<int32>(rows.size()); r++) {
		for (int32 c = 0; c < columns; c++) {
			if (backgrounds[r][c].alpha == 0
				|| (r < header && headerSame) || (r >= header && banded))
				continue;
			table_cell_format cell = table->CellFormat(r, c);
			cell.flags |= B_CELL_SHADED;
			cell.shading = backgrounds[r][c];
			table->SetCellFormat(r, c, cell);
		}
	}
	_AddBlock(table.release());
}


void
Reader::_Flow(pugi::xml_node node, BFlow* flow)
{
	// A header or footer: its paragraphs replace the empty one.
	fFlow = flow;
	flow->MakeEmpty();
	fFirstParagraph = false;
	fParagraph = NULL;
	fLastImage = NULL;
	fBreak = 0;
	_Body(node);
	if (flow->CountBlocks() == 0) {
		BParagraph* paragraph = new(std::nothrow) BParagraph(
			fBaseText.attributes);
		if (paragraph == NULL || flow->AddBlock(paragraph) != B_OK) {
			delete paragraph;
			throw (status_t)B_NO_MEMORY;
		}
	}
}


void
Reader::_Body(pugi::xml_node node)
{
	if (fDepth >= kMaxDepth) {
		fTooDeep = true;
		return;
	}
	fDepth++;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		const char* name = child.name();
		if (strcmp(name, "w:p") == 0) {
			// A TOC field over several paragraphs is one contents block.
			std::string instruction;
			pugi::xml_node last = fFields.empty()
				? _ContentsField(child, &instruction) : pugi::xml_node();
			if (!last || !_AddContents(instruction, child, std::string())) {
				_Paragraph(child);
				continue;
			}
			// Word often ends the field in the first paragraph after the
			// table, such as the first heading: that text is still read.
			bool tail = _TrimFieldEnd(last);
			for (pugi::xml_node skipped = child;; skipped = skipped
					.next_sibling()) {
				if (skipped == last && tail)
					break;
				pugi::xml_node sectPr = skipped.child("w:pPr")
					.child("w:sectPr");
				if (sectPr && fSection != NULL
					&& fFlow == fSection->Flow(B_BODY_FLOW))
					_EndSection(sectPr, false);
				if (skipped == last)
					break;
			}
			if (tail)
				_Paragraph(last);
			child = last;
		} else if (strcmp(name, "w:tbl") == 0)
			_Table(child);
		else if (strcmp(name, "w:sdt") == 0) {
			if (!_Contents(child) && !_KeepBlockControl(child))
				_Body(child.child("w:sdtContent"));
		} else if (strcmp(name, "w:customXml") == 0)
			_Body(child);
		else if (strcmp(name, "mc:AlternateContent") == 0)
			_Body(alternate_part(child));
	}
	fDepth--;
}


status_t
Reader::Read(const void* data, size_t size)
{
	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	if (!mz_zip_reader_init_mem(&zip, data, size, 0))
		return B_NO_TRANSLATOR;
	fZip = &zip;
	struct CloseZip {
		mz_zip_archive*	zip;
		Reader*			reader;
		~CloseZip()
		{
			mz_zip_reader_end(zip);
			reader->fZip = NULL;
		}
	} closeZip = { &zip, this };

	// The package: the main part and what it relates to.
	Relationships package;
	_LoadRelationships("", package);
	std::string main = _Target(package, "/officeDocument");
	if (main.empty())
		main = "word/document.xml";
	pugi::xml_document content;
	fZipBudget.SetMainPart(main.c_str());
	if (!_Load(main, content))
		return B_NO_TRANSLATOR;
	_LoadRelationships(main, fDocumentRelationships);
	fMainPart = main;
	_ReadContentTypes();

	_ReadTheme(_Target(fDocumentRelationships, "/theme"));
	pugi::xml_document styles;
	if (_Load(_Target(fDocumentRelationships, "/styles"), styles))
		_ReadStyles(styles.child("w:styles"));
	if (_Load(_Target(fDocumentRelationships, "/numbering"), fNumberingXML))
		_ReadNumbering(fNumberingXML.child("w:numbering"));
	_CreateStyles();
	// Hyphenation of the whole document (Spelling Kit, round 5).
	pugi::xml_document settings;
	if (_Load(_Target(fDocumentRelationships, "/settings"), settings,
			true)) {
		pugi::xml_node hyphenation = settings.child("w:settings")
			.child("w:autoHyphenation");
		fDocument.SetHyphenation(hyphenation && is_on(hyphenation));
		pugi::xml_node track = settings.child("w:settings")
			.child("w:trackRevisions");
		fDocument.SetTrackChanges(track && is_on(track));
		pugi::xml_node even = settings.child("w:settings")
			.child("w:evenAndOddHeaders");
		fEvenPages = even && is_on(even);
	}
	_ReadComments();
	pugi::xml_document core;
	std::string corePart = _Target(package, "/metadata/core-properties");
	if (_Load(corePart.empty() ? std::string("docProps/core.xml") : corePart,
			core, true))
		_ReadMeta(child_local(core, "coreProperties"));

	// Normal and the defaults set the document's default text.
	TextProperties defaults = fBaseText;
	_Resolve(fDefaultParagraphStyle, &defaults, NULL);
	defaults.attributes.style = 0;
	defaults.attributes.direct = 0;
	fDocument.SetDefaultAttributes(defaults.attributes);
	if (fDocument.Language()[0] == '\0' && defaults.attributes.language[0])
		fDocument.SetLanguage(defaults.attributes.language);
	fBaseText.attributes.style = 0;
	fBaseText.attributes.direct = 0;

	pugi::xml_node body = content.child("w:document").child("w:body");
	pugi::xml_node lastSection = body.child("w:sectPr");
	fPage = _PageSetup(lastSection);

	while (fDocument.CountSections() > 0)
		delete fDocument.RemoveSection(0);
	fSection = new(std::nothrow) BSection(fPage);
	fParagraph = new(std::nothrow) BParagraph(fBaseText.attributes);
	if (fSection == NULL || fParagraph == NULL
		|| fSection->AddBlock(fParagraph) != B_OK) {
		delete fSection;
		delete fParagraph;
		return B_NO_MEMORY;
	}
	fDocument.AddSection(fSection);
	fFlow = fSection->Flow(B_BODY_FLOW);

	try {
		_Body(body);
		_EndSection(lastSection, true);

		// The headers and footers, each with its own relationships for
		// its pictures. A part is read once; the sections after the
		// first that name it get a copy.
		std::map<std::string, BFlow> readParts;
		for (int32 s = 0; s < fDocument.CountSections(); s++) {
			BSection* section = fDocument.SectionAt(s);
			fSection = section;
			page_setup page = section->PageSetup();
			const SectionParts& parts = fSectionParts[std::min<size_t>(s,
				fSectionParts.size() - 1)];
			struct Part {
				const std::string*	id;
				const char*			root;
				int32				flow;
				uint32				flag;
			};
			Part kParts[] = {
				{ &parts.header, "w:hdr", B_HEADER_FLOW, B_PAGE_HEADER },
				{ &parts.footer, "w:ftr", B_FOOTER_FLOW, B_PAGE_FOOTER },
				{ &parts.headerFirst, "w:hdr", B_HEADER_FIRST_FLOW,
					B_PAGE_TITLE },
				{ &parts.footerFirst, "w:ftr", B_FOOTER_FIRST_FLOW,
					B_PAGE_TITLE },
				{ &parts.headerEven, "w:hdr", B_HEADER_EVEN_FLOW,
					B_PAGE_EVEN },
				{ &parts.footerEven, "w:ftr", B_FOOTER_EVEN_FLOW, B_PAGE_EVEN }
			};
			for (int32 i = 0; i < 6; i++) {
				if (kParts[i].id->empty())
					continue;
				Relationships::const_iterator relationship
					= fDocumentRelationships.find(*kParts[i].id);
				if (relationship == fDocumentRelationships.end()
					|| relationship->second.external)
					continue;
				const std::string& target = relationship->second.target;
				std::map<std::string, BFlow>::const_iterator done
					= readParts.find(target);
				if (done != readParts.end())
					*section->Flow(kParts[i].flow) = done->second;
				else {
					pugi::xml_document part;
					if (!_Load(target, part))
						continue;
					Relationships partRelationships;
					_LoadRelationships(target, partRelationships);
					fRelationships = &partRelationships;
					fFields.clear();
					_Flow(part.child(kParts[i].root),
						section->Flow(kParts[i].flow));
					fRelationships = &fDocumentRelationships;
					readParts[target] = *section->Flow(kParts[i].flow);
				}
				// An empty header or footer is no header or footer.
				BFlow* flow = section->Flow(kParts[i].flow);
				bool empty = flow->CountBlocks() == 1
					&& flow->BlockAt(0)->Kind() == B_PARAGRAPH_BLOCK
					&& static_cast<BParagraph*>(flow->BlockAt(0))->Length()
						== 0;
				// Review 4.6: a first or even page header is a header.
				if (!empty) {
					page.flags |= kParts[i].flag;
					page.flags |= kParts[i].flow == B_HEADER_FLOW
						|| kParts[i].flow == B_HEADER_FIRST_FLOW
						|| kParts[i].flow == B_HEADER_EVEN_FLOW
						? B_PAGE_HEADER : B_PAGE_FOOTER;
				}
			}
			if (fEvenPages)
				page.flags |= B_PAGE_EVEN;
			section->SetPageSetup(page);

			// The body ends with a paragraph, also after a table or
			// picture.
			BFlow* flow = section->Flow(B_BODY_FLOW);
			if (flow->CountBlocks() == 0 || flow->BlockAt(flow->CountBlocks()
					- 1)->Kind() != B_PARAGRAPH_BLOCK) {
				BParagraph* last = new(std::nothrow) BParagraph(
					fBaseText.attributes);
				if (last == NULL || flow->AddBlock(last) != B_OK) {
					delete last;
					throw (status_t)B_NO_MEMORY;
				}
			}
		}
	} catch (status_t status) {
		fRelationships = &fDocumentRelationships;
		for (size_t i = 0; i < fPendingImages.size(); i++)
			delete fPendingImages[i];
		fPendingImages.clear();
		return status;
	}
	if (fTooDeep)
		return B_BAD_DATA;

	// What Writan does not read goes back as it was when the document is
	// saved as a Word document again.
	_KeepUnread(content.document_element(), package);
	_KeepSettings(_Target(fDocumentRelationships, "/settings"));
	_KeepPart(corePart.empty() ? "docProps/core.xml" : corePart, "core");
	_KeepPart(_Target(package, "/extended-properties"), "app");
	return B_OK;
}


}	// namespace


status_t
docx_to_document(const void* data, size_t size, BDocument& document,
	BMessage* lost)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Reader reader(document);
	status_t status = reader.Read(data, size);
	if (status == B_OK && lost != NULL) {
		const std::set<std::string>& what = reader.Lost();
		for (std::set<std::string>::const_iterator i = what.begin();
				i != what.end(); i++)
			lost->AddString(DOCX_LOST_FIELD, i->c_str());
	}
	return status;
}
