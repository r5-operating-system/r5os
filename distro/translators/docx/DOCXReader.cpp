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
 * tables of contents, shapes and charts come in round 4b; their text is read
 * as plain text.
 */


#include "DOCX.h"

#include <String.h>

#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>

#include <algorithm>
#include <ctype.h>
#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <vector>

#include "miniz.h"
#include "pugixml.hpp"


using namespace BDocumentKit;


// #pragma mark - identify


static size_t
read_at(void* opaque, mz_uint64 offset, void* buffer, size_t size)
{
	BPositionIO* source = (BPositionIO*)opaque;
	ssize_t read = source->ReadAt((off_t)offset, buffer, size);
	return read < 0 ? 0 : (size_t)read;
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
	if (!mz_zip_reader_init(&zip, (mz_uint64)size, 0))
		return false;
	bool result = false;
	int index = mz_zip_reader_locate_file(&zip, "[Content_Types].xml", NULL, 0);
	mz_zip_archive_file_stat stat;
	if (index >= 0 && mz_zip_reader_file_stat(&zip, index, &stat)
		&& stat.m_uncomp_size < 1024 * 1024) {
		size_t length = 0;
		void* types = mz_zip_reader_extract_to_heap(&zip, index, &length, 0);
		if (types != NULL) {
			result = names_word_main_part((const char*)types, length);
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


// A measure in twentieths of a point.
static float
twips(pugi::xml_attribute attribute, float fallback)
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
	return (float)(strtod(value, NULL) / 12700.0);
}


static bool
hex_color(const char* value, rgb_color* color)
{
	if (value == NULL || strlen(value) != 6)
		return false;
	for (int i = 0; i < 6; i++) {
		if (!isxdigit((unsigned char)value[i]))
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

	TextProperties() : attributes(), mask(0) {}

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
};


// The header and footer a section names (w:headerReference, default).
struct SectionParts {
	std::string				header;		// relationship IDs, "" for none
	std::string				footer;
	bool					headerSet;
	bool					footerSet;
};


class Reader {
public:
								Reader(BDocument& document);

			status_t			Read(const void* data, size_t size);

private:
			bool				_Load(const std::string& name,
									pugi::xml_document& xml);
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
			int32				_FieldKind(const std::string& instruction)
									const;
			void				_EmitField(int32 kind,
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

			BDocument&			fDocument;
			mz_zip_archive*		fZip;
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
	fLastImage(NULL)
{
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


bool
Reader::_Load(const std::string& name, pugi::xml_document& xml)
{
	if (fZip == NULL || name.empty())
		return false;
	size_t size = 0;
	void* data = mz_zip_reader_extract_file_to_heap(fZip, name.c_str(), &size,
		0);
	if (data == NULL)
		return false;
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
		if (halfPoints > 0) {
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
		{ "w:keepNext", B_KEEP_WITH_NEXT }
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
	if (!result.empty() && islower((unsigned char)result[0]))
		result[0] = toupper((unsigned char)result[0]);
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
	const unsigned char* c = (const unsigned char*)text;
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
			else
				format.number_style = B_NUMBER_DECIMAL;
			// "%1." -> "."; what comes before the last number is left out.
			const char* suffix = text;
			for (const char* c = text; *c != '\0'; c++) {
				if (c[0] == '%' && isdigit((unsigned char)c[1]))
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
	for (pugi::xml_node node = sectPr.first_child(); node;
			node = node.next_sibling()) {
		bool header = strcmp(node.name(), "w:headerReference") == 0;
		bool footer = strcmp(node.name(), "w:footerReference") == 0;
		const char* type = node.attribute("w:type").value();
		if ((!header && !footer)
			|| (type[0] != '\0' && strcmp(type, "default") != 0))
			continue;
		if (header) {
			parts.header = node.attribute("r:id").value();
			parts.headerSet = true;
		} else {
			parts.footer = node.attribute("r:id").value();
			parts.footerSet = true;
		}
	}
	// A section without its own header or footer has the one before.
	if (!fSectionParts.empty()) {
		if (!parts.headerSet)
			parts.header = fSectionParts.back().header;
		if (!parts.footerSet)
			parts.footer = fSectionParts.back().footer;
	}
	fSectionParts.push_back(parts);
	if (last)
		return;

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
	// After a page or column break in the middle of a paragraph the rest
	// is a paragraph of its own that starts on the next page or column.
	if (fBreak != 0 && fParagraph->Length() > 0 && fFlow != NULL) {
		paragraph_attributes attributes = fParagraph->Attributes();
		attributes.flags |= fBreak;
		BParagraph* rest = new(std::nothrow) BParagraph(fBaseText.attributes);
		if (rest == NULL)
			throw (status_t)B_NO_MEMORY;
		rest->SetAttributes(attributes, B_PARAGRAPH_ALL | B_PARAGRAPH_STYLE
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


int32
Reader::_FieldKind(const std::string& instruction) const
{
	size_t start = instruction.find_first_not_of(" \t");
	if (start == std::string::npos)
		return B_FIELD_NONE;
	size_t end = instruction.find_first_of(" \t\\", start);
	std::string name = instruction.substr(start, end == std::string::npos
		? std::string::npos : end - start);
	if (strcasecmp(name.c_str(), "PAGE") == 0)
		return B_FIELD_PAGE_NUMBER;
	if (strcasecmp(name.c_str(), "NUMPAGES") == 0
		|| strcasecmp(name.c_str(), "SECTIONPAGES") == 0)
		return B_FIELD_PAGE_COUNT;
	return B_FIELD_NONE;
}


void
Reader::_EmitField(int32 kind, const TextProperties& text)
{
	TextProperties field = text;
	field.attributes.field = kind;
	field.attributes.field_target = 0;
	field.attributes.field_form = 0;
	_Append("\xef\xbf\xbc", 3, field);
}


void
Reader::_FieldChar(pugi::xml_node node, const TextProperties& text)
{
	const char* type = node.attribute("w:fldCharType").value();
	if (strcmp(type, "begin") == 0) {
		Field field;
		field.kind = B_FIELD_NONE;
		field.result = false;
		fFields.push_back(field);
		return;
	}
	if (fFields.empty())
		return;
	Field& field = fFields.back();
	if (strcmp(type, "separate") == 0 || strcmp(type, "end") == 0) {
		bool wasResult = field.result;
		if (!field.result) {
			field.kind = _FieldKind(field.instruction);
			field.result = true;
		}
		// Only a field whose outer fields show their results is shown.
		bool shown = true;
		for (size_t i = 0; i + 1 < fFields.size(); i++)
			shown = shown && fFields[i].result
				&& fFields[i].kind == B_FIELD_NONE;
		if (!wasResult && shown && field.kind != B_FIELD_NONE)
			_EmitField(field.kind, text);
		if (strcmp(type, "end") == 0)
			fFields.pop_back();
	}
}


void
Reader::_RunContent(pugi::xml_node node, const TextProperties& text,
	bool hidden)
{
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
		if (hidden || _InFieldCode())
			continue;
		if (strcmp(name, "w:t") == 0) {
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
		else if (strcmp(name, "w:drawing") == 0)
			_Drawing(child);
		else if (strcmp(name, "mc:AlternateContent") == 0) {
			// Word's own form comes first; the fallback is for older
			// programs.
			pugi::xml_node choice = child.child("mc:Choice");
			_RunContent(choice ? choice : child.child("mc:Fallback"), text,
				hidden);
		}
		// w:pict and w:object (VML), notes and comments: round 4b.
	}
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
	properties.attributes.direct |= direct.mask & B_CHARACTER_ALL;
	bool hidden = rPr.child("w:vanish") && is_on(rPr.child("w:vanish"));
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
		if (strcmp(name, "w:r") == 0)
			_Run(child, text);
		else if (strcmp(name, "w:fldSimple") == 0) {
			int32 kind = _FieldKind(child.attribute("w:instr").value());
			if (kind != B_FIELD_NONE) {
				if (!_InFieldCode()) {
					TextProperties properties = text;
					TextProperties direct;
					_ReadText(child.child("w:r").child("w:rPr"), direct);
					properties.Apply(direct);
					properties.attributes.direct |= direct.mask
						& B_CHARACTER_ALL;
					_EmitField(kind, properties);
				}
			} else
				_Inline(child, text);
		} else if (strcmp(name, "w:sdt") == 0)
			_Inline(child.child("w:sdtContent"), text);
		else if (strcmp(name, "mc:AlternateContent") == 0) {
			pugi::xml_node choice = child.child("mc:Choice");
			_Inline(choice ? choice : child.child("mc:Fallback"), text);
		} else if (strcmp(name, "w:hyperlink") == 0
			|| strcmp(name, "w:smartTag") == 0
			|| strcmp(name, "w:ins") == 0
			|| strcmp(name, "w:moveTo") == 0
			|| strcmp(name, "w:customXml") == 0
			|| strcmp(name, "w:dir") == 0
			|| strcmp(name, "w:bdo") == 0)
			_Inline(child, text);
		// w:del and w:moveFrom are text that was taken out.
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
	uint32 directMask = direct.mask & (B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS);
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
	fParagraph->SetAttributes(paragraph.attributes, B_PARAGRAPH_ALL
		| B_PARAGRAPH_STYLE | B_PARAGRAPH_DIRECT | B_PARAGRAPH_LIST
		| B_PARAGRAPH_FLAGS);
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
		fParagraph->SetTabStops(&stops[0], (int32)stops.size());
	}

	BImageBlock* before = fLastImage;
	fLastImage = NULL;
	_Inline(node, text);
	// The empty paragraph keeps the look of its paragraph mark.
	if (fParagraph != NULL && fParagraph->Length() == 0) {
		TextProperties mark;
		_ReadText(pPr.child("w:rPr"), mark);
		TextProperties look = text;
		look.Apply(mark);
		look.attributes.direct = mark.mask & B_CHARACTER_ALL;
		fParagraph->SetCharacterAttributes(0, 0, look.attributes,
			B_CHARACTER_ALL | B_CHARACTER_STYLE | B_CHARACTER_DIRECT);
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
			BImageBlock* image = static_cast<BImageBlock*>(fPendingImages[i]);
			bool floating = image->Format().wrap != B_IMAGE_WRAP_INLINE;
			if (!floating) {
				image_format format = image->Format();
				format.alignment = alignment;
				image->SetFormat(format);
			}
			if (floating && paragraphIndex >= 0) {
				if (fFlow->AddBlock(image, paragraphIndex) != B_OK)
					delete image;
				else
					paragraphIndex++;
			} else if (fFlow->AddBlock(image) != B_OK)
				delete image;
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


void
Reader::_Drawing(pugi::xml_node drawing)
{
	pugi::xml_node frame = drawing.child("wp:inline");
	bool inlined = !frame.empty();
	if (!frame)
		frame = drawing.child("wp:anchor");
	if (!frame)
		return;
	pugi::xml_node picture = frame.child("a:graphic").child("a:graphicData")
		.child("pic:pic");
	if (!picture)
		return;
		// Shapes, text boxes and charts: round 4b.
	const char* id = picture.child("pic:blipFill").child("a:blip")
		.attribute("r:embed").value();
	Relationships::const_iterator relationship = fRelationships->find(id);
	// A picture that is only linked, not in the package, is left out.
	if (id[0] == '\0' || relationship == fRelationships->end()
		|| relationship->second.external || fZip == NULL)
		return;
	const std::string& path = relationship->second.target;
	size_t size = 0;
	void* data = mz_zip_reader_extract_file_to_heap(fZip, path.c_str(), &size,
		0);
	if (data == NULL)
		return;
	BImageBlock* image = new(std::nothrow) BImageBlock;
	if (image == NULL || image->SetData(data, size, mime_from_name(path))
			!= B_OK) {
		mz_free(data);
		delete image;
		return;
	}
	mz_free(data);

	image_format format = image->Format();
	pugi::xml_node extent = frame.child("wp:extent");
	format.width = std::max(1.0f, emu(extent.attribute("cx"), 144));
	format.height = std::max(1.0f, emu(extent.attribute("cy"), 108));
	format.wrap = B_IMAGE_WRAP_INLINE;
	if (!inlined) {
		const char* align = frame.child("wp:positionH").child_value("wp:align");
		if (frame.child("wp:wrapTopAndBottom"))
			format.wrap = B_IMAGE_WRAP_TOP_BOTTOM;
		else if (frame.child("wp:wrapNone"))
			format.wrap = B_IMAGE_WRAP_TOP_BOTTOM;
		else {
			const char* side = frame.child("wp:wrapSquare")
				.attribute("wrapText").value();
			if (side[0] == '\0') {
				side = frame.child("wp:wrapTight").attribute("wrapText")
					.value();
			}
			if (side[0] == '\0') {
				side = frame.child("wp:wrapThrough").attribute("wrapText")
					.value();
			}
			// Text at the left only: the picture is at the right.
			if (strcmp(side, "left") == 0 || strcmp(align, "right") == 0)
				format.wrap = B_IMAGE_WRAP_SQUARE_RIGHT;
			else
				format.wrap = B_IMAGE_WRAP_SQUARE_LEFT;
		}
		if (strcmp(align, "center") == 0)
			format.alignment = B_PARAGRAPH_ALIGN_CENTER;
		else if (strcmp(align, "right") == 0)
			format.alignment = B_PARAGRAPH_ALIGN_RIGHT;
	}
	image->SetFormat(format);
	pugi::xml_node properties = frame.child("wp:docPr");
	const char* alt = properties.attribute("descr").value();
	if (alt[0] == '\0')
		alt = properties.attribute("title").value();
	image->SetAltText(alt);
	fPendingImages.push_back(image);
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
			column && (int32)widths.size() < kMaxColumns;
			column = column.next_sibling("w:gridCol"))
		widths.push_back(std::max(0.0f, twips(column.attribute("w:w"), 0)));

	// The rows and their cells on the grid.
	std::vector<std::vector<CellNode> > rows;
	int32 headerRows = 0;
	bool headerDone = false;
	int32 columns = (int32)widths.size();
	for (pugi::xml_node row = node.child("w:tr");
			row && (int32)rows.size() < kMaxRows;
			row = row.next_sibling("w:tr")) {
		pugi::xml_node rowProperties = row.child("w:trPr");
		if (!headerDone && rowProperties.child("w:tblHeader")
			&& is_on(rowProperties.child("w:tblHeader")))
			headerRows++;
		else
			headerDone = true;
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
			if (column >= kMaxColumns)
				break;
			entry.span = std::min(entry.span, kMaxColumns - column);
			cells.push_back(entry);
			column += entry.span;
		}
		columns = std::max(columns, column);
		rows.push_back(cells);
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

	BTable* table = new(std::nothrow) BTable((int32)rows.size(), columns,
		tableWidth, fBaseText.attributes);
	if (table == NULL || table->InitCheck() != B_OK) {
		delete table;
		throw (status_t)B_NO_MEMORY;
	}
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
				origin[r][c] = (int32)r;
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
			if (origin[r][c] != (int32)r)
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
			table->SetCellFormat((int32)r, c, format);
			_CellFlow(cell.node, table->CellAt((int32)r, c));
		}
	}

	table_format format = table->Format();
	format.header_rows = std::min(headerRows, (int32)rows.size());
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
	int32 bodyRows = (int32)rows.size() - header;
	bool banded = bodyRows >= 2 && backgrounds[header + 1][0].alpha != 0;
	rgb_color band = banded ? backgrounds[header + 1][0] : none;
	for (int32 r = header; r < (int32)rows.size() && banded; r++) {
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
	for (int32 r = 0; r < (int32)rows.size(); r++) {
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
	_AddBlock(table);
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
		if (strcmp(name, "w:p") == 0)
			_Paragraph(child);
		else if (strcmp(name, "w:tbl") == 0)
			_Table(child);
		else if (strcmp(name, "w:sdt") == 0)
			_Body(child.child("w:sdtContent"));
		else if (strcmp(name, "w:customXml") == 0)
			_Body(child);
		else if (strcmp(name, "mc:AlternateContent") == 0) {
			pugi::xml_node choice = child.child("mc:Choice");
			_Body(choice ? choice : child.child("mc:Fallback"));
		}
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
	if (!_Load(main, content))
		return B_NO_TRANSLATOR;
	_LoadRelationships(main, fDocumentRelationships);

	_ReadTheme(_Target(fDocumentRelationships, "/theme"));
	pugi::xml_document styles;
	if (_Load(_Target(fDocumentRelationships, "/styles"), styles))
		_ReadStyles(styles.child("w:styles"));
	if (_Load(_Target(fDocumentRelationships, "/numbering"), fNumberingXML))
		_ReadNumbering(fNumberingXML.child("w:numbering"));
	_CreateStyles();
	pugi::xml_document core;
	std::string corePart = _Target(package, "/metadata/core-properties");
	if (_Load(corePart.empty() ? std::string("docProps/core.xml") : corePart,
			core))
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
		// its pictures.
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
				{ &parts.footer, "w:ftr", B_FOOTER_FLOW, B_PAGE_FOOTER }
			};
			for (int32 i = 0; i < 2; i++) {
				if (kParts[i].id->empty())
					continue;
				Relationships::const_iterator relationship
					= fDocumentRelationships.find(*kParts[i].id);
				if (relationship == fDocumentRelationships.end()
					|| relationship->second.external)
					continue;
				pugi::xml_document part;
				if (!_Load(relationship->second.target, part))
					continue;
				Relationships partRelationships;
				_LoadRelationships(relationship->second.target,
					partRelationships);
				fRelationships = &partRelationships;
				fFields.clear();
				_Flow(part.child(kParts[i].root),
					section->Flow(kParts[i].flow));
				fRelationships = &fDocumentRelationships;
				// An empty header or footer is no header or footer.
				BFlow* flow = section->Flow(kParts[i].flow);
				bool empty = flow->CountBlocks() == 1
					&& flow->BlockAt(0)->Kind() == B_PARAGRAPH_BLOCK
					&& static_cast<BParagraph*>(flow->BlockAt(0))->Length()
						== 0;
				if (!empty)
					page.flags |= kParts[i].flag;
			}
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
	return B_OK;
}


}	// namespace


status_t
docx_to_document(const void* data, size_t size, BDocument& document)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Reader reader(document);
	return reader.Read(data, size);
}
