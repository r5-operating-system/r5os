/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads OpenDocument text (ODF 1.3, part 3) into a Document Kit document:
 * paragraphs and headings, spans, spaces, tabs and line breaks, the text
 * and paragraph properties of automatic, named and default styles with
 * their parents, the font face declarations, the page layout of the first
 * master page with its header and footer, page number fields, lists with
 * their list styles, named styles as document styles, and the title, author
 * and language. Tables come in a later round; their paragraphs are read as
 * plain paragraphs.
 */


#include "ODT.h"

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
#include <map>
#include <memory>
#include <set>
#include <math.h>
#include <new>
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
#include "pugixml.hpp"


using namespace BDocumentKit;


static const char* kMimeEntry = "mimetype";


bool
is_odt(const void* data, size_t size)
{
	// The local file header is 30 bytes, then the name, then the data.
	const uint8* bytes = reinterpret_cast<const uint8*>(data);
	size_t mimeLength = strlen(ODT_MIME_TYPE);
	if (size < 30 + 8 + mimeLength)
		return false;
	if (bytes[0] != 'P' || bytes[1] != 'K' || bytes[2] != 3 || bytes[3] != 4)
		return false;
	uint16 nameLength = bytes[26] | (bytes[27] << 8);
	uint16 extraLength = bytes[28] | (bytes[29] << 8);
	if (nameLength != 8 || memcmp(bytes + 30, kMimeEntry, 8) != 0)
		return false;
	size_t start = 30 + nameLength + extraLength;
	if (size < start + mimeLength)
		return false;
	// Review 4.20: the mimetype is stored, and is the text one, not a
	// longer one that starts the same ("...text-template", an .ott, or
	// "...text-master", an .odm).
	uint16 method = bytes[8] | (bytes[9] << 8);
	if (method != 0)
		return false;
	uint16 flags = bytes[6] | (bytes[7] << 8);
	uint32 storedSize = bytes[18] | (bytes[19] << 8) | (bytes[20] << 16)
		| ((uint32)bytes[21] << 24);
	if ((flags & 0x0008) == 0) {
		if (storedSize != mimeLength)
			return false;
	} else if (size >= start + mimeLength + 1
		&& bytes[start + mimeLength] == '-') {
		// The size is in a descriptor after the data; the name goes on.
		return false;
	}
	return memcmp(bytes + start, ODT_MIME_TYPE, mimeLength) == 0;
}


namespace {


// #pragma mark - values


static float parse_length_value(const char* value, float fallback);


// `fallback` too for a length that is not finite or past the largest page.
static float
parse_length(const char* value, float fallback = 0)
{
	return finite_measure(parse_length_value(value, fallback), fallback);
}


static float
parse_length_value(const char* value, float fallback)
{
	if (value == NULL || value[0] == '\0')
		return fallback;
	char* end = NULL;
	float number = strtof(value, &end);
	if (end == value)
		return fallback;
	while (*end == ' ')
		end++;
	if (strncmp(end, "pt", 2) == 0)
		return number;
	if (strncmp(end, "cm", 2) == 0)
		return number * 72.0f / 2.54f;
	if (strncmp(end, "mm", 2) == 0)
		return number * 72.0f / 25.4f;
	if (strncmp(end, "in", 2) == 0)
		return number * 72.0f;
	if (strncmp(end, "pc", 2) == 0)
		return number * 12.0f;
	if (strncmp(end, "px", 2) == 0)
		return number * 0.75f;
	return number;
}


static bool
parse_color(const char* value, rgb_color* color)
{
	if (value == NULL || value[0] != '#' || strlen(value) != 7)
		return false;
	unsigned long number = strtoul(value + 1, NULL, 16);
	*color = make_color((number >> 16) & 0xff, (number >> 8) & 0xff,
		number & 0xff, 255);
	return true;
}


//! Whether a node shows something: text or a frame (review 1.14). Empty
//! cells repeated to the edge of the sheet are not a loss.
static bool
has_content(pugi::xml_node node)
{
	return node.find_node([](pugi::xml_node each) {
		if (each.type() == pugi::node_pcdata) {
			for (const char* c = each.value(); *c != '\0'; c++) {
				if (*c != ' ' && *c != '\t' && *c != '\n' && *c != '\r')
					return true;
			}
			return false;
		}
		return each.type() == pugi::node_element
			&& strcmp(each.name(), "draw:frame") == 0;
	});
}


//! The colour of a border, "0.5pt solid #cc0000" (review 1.13).
static bool
border_color(const char* value, rgb_color* color)
{
	const char* hash = value != NULL ? strchr(value, '#') : NULL;
	if (hash == NULL || strlen(hash) < 7)
		return false;
	char code[8];
	memcpy(code, hash, 7);
	code[7] = '\0';
	return parse_color(code, color);
}


static std::string
unquote(const char* value)
{
	std::string text(value != NULL ? value : "");
	// A font family may be a list; take the first.
	size_t comma = text.find(',');
	if (comma != std::string::npos)
		text.erase(comma);
	while (!text.empty() && (text[0] == '\'' || text[0] == '"'
		|| text[0] == ' '))
		text.erase(0, 1);
	while (!text.empty() && (text[text.size() - 1] == '\''
		|| text[text.size() - 1] == '"' || text[text.size() - 1] == ' '))
		text.erase(text.size() - 1);
	return text;
}


// #pragma mark - styles


struct TextProperties {
	character_attributes	attributes;
	uint32					mask;
	// Review 4.19: the B_CHAR_* flags this style sets or turns off; the
	// others come from its parent.
	uint32					flagMask;

	TextProperties() : attributes(), mask(0), flagMask(0) {}

	void Apply(const TextProperties& other)
	{
		const character_attributes& o = other.attributes;
		character_attributes& a = attributes;
		if (other.mask & B_CHARACTER_FAMILY)
			strlcpy(a.family, o.family, sizeof(a.family));
		if (other.mask & B_CHARACTER_BOLD)
			a.face = (a.face & ~B_BOLD_FACE) | (o.face & B_BOLD_FACE);
		if (other.mask & B_CHARACTER_ITALIC)
			a.face = (a.face & ~B_ITALIC_FACE) | (o.face & B_ITALIC_FACE);
		if (other.mask & B_CHARACTER_UNDERLINE) {
			a.face = (a.face & ~B_UNDERSCORE_FACE)
				| (o.face & B_UNDERSCORE_FACE);
		}
		if (other.mask & B_CHARACTER_STRIKEOUT) {
			a.face = (a.face & ~B_STRIKEOUT_FACE)
				| (o.face & B_STRIKEOUT_FACE);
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


struct ParagraphProperties {
	paragraph_attributes	attributes;
	uint32					mask;
	float					lineHeightPoints;
		// fo:line-height as a length, made a multiple once the size is
		// known
	std::vector<tab_stop>	tabs;
	bool					hasTabs;
	// Review 4.19: as TextProperties::flagMask, for the paragraph flags.
	uint32					flagMask;

	ParagraphProperties()
		:
		attributes(),
		mask(0),
		lineHeightPoints(0),
		hasTabs(false),
		flagMask(0)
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
		if (other.mask & B_PARAGRAPH_FLAGS) {
			a.flags = (a.flags & ~other.flagMask)
				| (o.flags & other.flagMask);
			flagMask |= other.flagMask;
		}
		if (other.mask & B_PARAGRAPH_SHADING)
			a.shading = o.shading;
		if (other.mask & B_PARAGRAPH_BORDER) {
			a.border = o.border;
			a.border_color = o.border_color;
			a.border_width = o.border_width;
		}
		if (other.hasTabs) {
			tabs = other.tabs;
			hasTabs = true;
		}
		mask |= other.mask;
	}
};


struct Style {
	std::string				parent;
	std::string				next;
	std::string				displayName;
	std::string				family;
	bool					named;
	TextProperties			text;
	ParagraphProperties		paragraph;
	int32					hyphenate;		// fo:hyphenate: -1 not set

	Style() : named(false), hyphenate(-1) {}
};


typedef std::map<std::string, Style> StyleMap;


class Reader {
public:
								Reader(BDocument& document);

			status_t			Read(const void* data, size_t size);
			const std::set<std::string>& Lost() const
			{
				if (fZipBudget.SkippedImage())
					fLost.insert("pictures");
				if (fZipBudget.SkippedPart())
					fLost.insert("parts");
				return fLost;
			}

private:
			void				_Lose(const char* what)
									{ fLost.insert(what); }
			bool				_Load(mz_zip_archive* zip, const char* name,
									pugi::xml_document& xml);
			void				_ReadFonts(pugi::xml_node declarations);
			void				_ReadStyles(pugi::xml_node container,
									StyleMap& styles, bool named);
			void				_CreateStyles();
			int32				_NamedStyle(const std::string& name,
									uint32* direct, bool paragraph,
									int32 depth = 0);
			int32				_CreateList(const std::string& styleName);
			void				_Flow(pugi::xml_node node, BFlow* flow);
			void				_ReadStyle(pugi::xml_node node, Style& style);
			void				_ReadPage(pugi::xml_node styles,
									pugi::xml_node automatic);
			page_setup			_PageLayout(const std::string& name) const;
			void				_Note(pugi::xml_node node,
									const TextProperties& text);
			void				_Contents(pugi::xml_node node);
			int32				_Bookmark(const char* name);
			void				_ReadMeta(pugi::xml_node meta);

			void				_Resolve(const std::string& name,
									TextProperties* text,
									ParagraphProperties* paragraph,
									int32 depth = 0);
			int32				_Hyphenate(const std::string& name,
									int32 depth = 0);
			void				_Body(pugi::xml_node node);
			void				_AddBlock(BBlock* block);
			void				_Table(pugi::xml_node node);
			void				_CellFlow(pugi::xml_node node, BFlow* cell);
			void				_Image(pugi::xml_node frame);
			void				_Frame(pugi::xml_node frame);
			void				_Shape(pugi::xml_node node, int32 kind);
			void				_TextBox(pugi::xml_node frame);
			bool				_Chart(pugi::xml_node frame);
			pugi::xml_node		_GraphicProperties(pugi::xml_node node);
			void				_Paragraph(pugi::xml_node node);
			void				_Inline(pugi::xml_node node,
									const TextProperties& text);
			void				_Append(const std::string& text,
									const TextProperties& properties);
			void				_AppendSpace(const TextProperties& properties,
									int32 count);

			// Round 6: tracked changes and comments.
			void				_ReadChanges(pugi::xml_node changes);
			int32				_RegionChange(const char* id);
			void				_Annotation(pugi::xml_node node,
									const TextProperties& text);
			void				_CommentMark(int32 id,
									const TextProperties& text, bool start);

			// What Writan keeps as read, and the watermark.
			void				_ReadManifest();
			void				_ReadAutomatic(pugi::xml_node container);
			bool				_KeepEntry(const std::string& path);
			void				_KeepTree(const std::string& folder);
			void				_KeepUnread();
			int32				_KeepMarkup(pugi::xml_node node,
									const char* text, uint32 flags);
			void				_AppendKept(int32 id,
									const TextProperties& text);
			bool				_KeepEquation(pugi::xml_node frame,
									const TextProperties& text);
			bool				_KeepField(pugi::xml_node node,
									const TextProperties& text);
			bool				_Watermark(pugi::xml_node shape);

			BDocument&			fDocument;
			BSection*			fSection;
			BFlow*				fFlow;
			BParagraph*			fParagraph;
			bool				fFirstParagraph;
			bool				fLastWasSpace;
			std::map<std::string, int32> fStyleIDs;
				// named ODF style -> document style
			std::map<std::string, pugi::xml_node> fListStyles;
			std::map<std::string, int32> fLastList;
				// list style -> its last list, for continue-numbering
			int32				fList;
			std::string			fListStyle;
			int32				fListLevel;
			int32				fDepth;
				// of _Body() and _Inline(), against a stack overflow
			bool				fTooDeep;
			bool				fListHeader;
			pugi::xml_node		fMaster;
			std::map<std::string, pugi::xml_node> fMasters;
			pugi::xml_node		fLayouts;
				// styles.xml's automatic styles: the page layouts
			std::vector<std::string> fSectionMasters;
			mz_zip_archive*		fZip;
			ZipBudget			fZipBudget;
			mutable std::set<std::string> fLost;
			std::map<std::string, pugi::xml_node> fStyleNodes;
				// every style:style by name, for tables and pictures
			std::vector<BBlock*> fPendingImages;
				// the pictures, shapes and charts of the paragraph being
				// read
			BImageBlock*		fLastImage;
				// the block before the paragraph being read, for its
				// caption
			std::map<std::string, std::string> fFonts;
			StyleMap			fStyles;
				// named styles (styles.xml) and automatic styles of both
				// files; automatic names do not clash with named ones
			Style				fDefaultParagraph;
			TextProperties		fBaseText;
			page_setup			fPage;
			std::map<std::string, pugi::xml_node> fRegions;
			// Review 2.3: each deleted region is read once.
			std::set<std::string> fReadRegions;
				// text:changed-region by its ID
			std::map<std::string, int32> fRegionChanges;
			std::vector<std::string> fOpenRegions;
				// between text:change-start and text:change-end
			std::map<std::string, int32> fAnnotations;
				// office:name -> document comment
			std::map<std::string, std::string> fManifest;
				// full path -> media type
			std::set<std::string> fKeptEntries;
			std::map<std::string, pugi::xml_node> fAutomaticNodes;
				// the automatic styles and data styles by name
};


Reader::Reader(BDocument& document)
	:
	fDocument(document),
	fSection(NULL),
	fFlow(NULL),
	fParagraph(NULL),
	fFirstParagraph(true),
	fLastWasSpace(true),
	fList(0),
	fListLevel(-1),
	fDepth(0),
	fTooDeep(false),
	fListHeader(false),
	fZip(NULL),
	fLastImage(NULL)
{
	fBaseText.attributes = document.DefaultAttributes();
	fBaseText.mask = B_CHARACTER_ALL;
	default_page_setup(&fPage, false);
}


bool
Reader::_Load(mz_zip_archive* zip, const char* name, pugi::xml_document& xml)
{
	size_t size = 0;
	void* data = zip_extract(zip, name, &fZipBudget, false, &size);
	if (data == NULL)
		return false;
	pugi::xml_parse_result result = xml.load_buffer(data, size,
		pugi::parse_default | pugi::parse_ws_pcdata);
	mz_free(data);
	return result;
}


void
Reader::_ReadFonts(pugi::xml_node declarations)
{
	for (pugi::xml_node face = declarations.child("style:font-face"); face;
			face = face.next_sibling("style:font-face")) {
		fFonts[face.attribute("style:name").value()]
			= unquote(face.attribute("svg:font-family").value());
	}
}


void
Reader::_ReadStyle(pugi::xml_node node, Style& style)
{
	style.parent = node.attribute("style:parent-style-name").value();

	pugi::xml_node text = node.child("style:text-properties");
	const char* hyphenate = text.attribute("fo:hyphenate").value();
	if (hyphenate[0] != '\0')
		style.hyphenate = strcmp(hyphenate, "true") == 0 ? 1 : 0;
	if (text) {
		character_attributes& a = style.text.attributes;
		uint32& mask = style.text.mask;
		const char* value;
		value = text.attribute("style:font-name").value();
		if (value[0] != '\0') {
			std::map<std::string, std::string>::iterator font
				= fFonts.find(value);
			std::string family = font != fFonts.end() ? font->second
				: unquote(value);
			strlcpy(a.family, family.c_str(), sizeof(a.family));
			mask |= B_CHARACTER_FAMILY;
		}
		value = text.attribute("fo:font-family").value();
		if (value[0] != '\0') {
			strlcpy(a.family, unquote(value).c_str(), sizeof(a.family));
			mask |= B_CHARACTER_FAMILY;
		}
		value = text.attribute("fo:font-weight").value();
		if (value[0] != '\0') {
			int weight = atoi(value);
			if (strcmp(value, "bold") == 0 || weight >= 600)
				a.face |= B_BOLD_FACE;
			mask |= B_CHARACTER_BOLD;
		}
		value = text.attribute("fo:font-style").value();
		if (value[0] != '\0') {
			if (strcmp(value, "italic") == 0 || strcmp(value, "oblique") == 0)
				a.face |= B_ITALIC_FACE;
			mask |= B_CHARACTER_ITALIC;
		}
		value = text.attribute("style:text-underline-style").value();
		if (value[0] != '\0') {
			if (strcmp(value, "none") != 0)
				a.face |= B_UNDERSCORE_FACE;
			mask |= B_CHARACTER_UNDERLINE;
		}
		value = text.attribute("style:text-line-through-style").value();
		if (value[0] != '\0') {
			if (strcmp(value, "none") != 0)
				a.face |= B_STRIKEOUT_FACE;
			mask |= B_CHARACTER_STRIKEOUT;
		}
		value = text.attribute("fo:font-size").value();
		if (value[0] != '\0' && strchr(value, '%') == NULL) {
			a.size = parse_length(value, 0);
			if (a.size > 0 && a.size <= 1638)
				mask |= B_CHARACTER_SIZE;
		}
		if (parse_color(text.attribute("fo:color").value(), &a.color))
			mask |= B_CHARACTER_COLOR;
		value = text.attribute("fo:background-color").value();
		if (value[0] != '\0') {
			if (!parse_color(value, &a.highlight))
				a.highlight = make_color(255, 255, 255, 0);
			mask |= B_CHARACTER_HIGHLIGHT;
		}
		value = text.attribute("fo:language").value();
		if (value[0] != '\0' && strcmp(value, "zxx") != 0) {
			std::string language(value);
			const char* country = text.attribute("fo:country").value();
			if (country[0] != '\0' && strcmp(country, "none") != 0)
				language += std::string("-") + country;
			strlcpy(a.language, language.c_str(), sizeof(a.language));
			mask |= B_CHARACTER_LANGUAGE;
		}
		value = text.attribute("fo:letter-spacing").value();
		if (value[0] != '\0' && strcmp(value, "normal") != 0) {
			a.spacing = parse_length(value, 0);
			mask |= B_CHARACTER_SPACING;
		}
		// Review 4.19: each flag on its own; another value ("none",
		// "normal", "true") turns one a parent style set off again.
		static const struct {
			const char*	name;
			const char*	on;
			uint32		flag;
		} kTextFlags[] = {
			{ "fo:text-transform", "uppercase", B_CHAR_ALL_CAPS },
			{ "fo:font-variant", "small-caps", B_CHAR_SMALL_CAPS },
			{ "text:display", "none", B_CHAR_HIDDEN }
		};
		for (size_t i = 0; i < sizeof(kTextFlags) / sizeof(kTextFlags[0]);
				i++) {
			value = text.attribute(kTextFlags[i].name).value();
			if (value[0] == '\0')
				continue;
			if (strcmp(value, kTextFlags[i].on) == 0)
				a.flags |= kTextFlags[i].flag;
			else
				a.flags &= ~kTextFlags[i].flag;
			style.text.flagMask |= kTextFlags[i].flag;
			mask |= B_CHARACTER_FLAGS;
		}
		value = text.attribute("style:text-position").value();
		if (value[0] != '\0' && strchr(value, '%') != NULL) {
			a.position = a.size > 0 ? a.size * static_cast<float>(atof(value)) / 100.0f
				: static_cast<float>(atof(value)) / 100.0f * 12.0f;
			mask |= B_CHARACTER_POSITION;
		}
	}

	pugi::xml_node paragraph = node.child("style:paragraph-properties");
	if (paragraph) {
		paragraph_attributes& a = style.paragraph.attributes;
		uint32& mask = style.paragraph.mask;
		const char* value = paragraph.attribute("fo:text-align").value();
		if (value[0] != '\0') {
			if (strcmp(value, "center") == 0)
				a.alignment = B_PARAGRAPH_ALIGN_CENTER;
			else if (strcmp(value, "end") == 0 || strcmp(value, "right") == 0)
				a.alignment = B_PARAGRAPH_ALIGN_RIGHT;
			else if (strcmp(value, "justify") == 0)
				a.alignment = B_PARAGRAPH_ALIGN_JUSTIFY;
			else
				a.alignment = B_PARAGRAPH_ALIGN_LEFT;
			mask |= B_PARAGRAPH_ALIGNMENT;
		}
		struct { const char* name; float* field; uint32 bit; } kLengths[] = {
			{ "fo:margin-left", &a.left_indent, B_PARAGRAPH_LEFT_INDENT },
			{ "fo:margin-right", &a.right_indent, B_PARAGRAPH_RIGHT_INDENT },
			{ "fo:text-indent", &a.first_line_indent,
				B_PARAGRAPH_FIRST_INDENT },
			{ "fo:margin-top", &a.space_before, B_PARAGRAPH_SPACE_BEFORE },
			{ "fo:margin-bottom", &a.space_after, B_PARAGRAPH_SPACE_AFTER }
		};
		for (size_t i = 0; i < sizeof(kLengths) / sizeof(kLengths[0]); i++) {
			value = paragraph.attribute(kLengths[i].name).value();
			if (value[0] != '\0' && strchr(value, '%') == NULL) {
				*kLengths[i].field = parse_length(value);
				mask |= kLengths[i].bit;
			}
		}
		// Review 4.19: "false" turns it off again.
		value = paragraph.attribute("style:contextual-spacing").value();
		if (value[0] != '\0') {
			if (strcmp(value, "true") == 0)
				a.flags |= B_CONTEXTUAL_SPACING;
			else
				a.flags &= ~B_CONTEXTUAL_SPACING;
			style.paragraph.flagMask |= B_CONTEXTUAL_SPACING;
			mask |= B_PARAGRAPH_FLAGS;
		}
		// A paragraph from right to left ("rl-tb", or "rl"); "lr-tb" or
		// "lr" from left to right; "page" as the page, which is not read.
		value = paragraph.attribute("style:writing-mode").value();
		if (strncmp(value, "rl", 2) == 0 || strncmp(value, "lr", 2) == 0) {
			if (value[0] == 'r')
				a.flags |= B_RIGHT_TO_LEFT;
			else
				a.flags &= ~B_RIGHT_TO_LEFT;
			style.paragraph.flagMask |= B_RIGHT_TO_LEFT;
			mask |= B_PARAGRAPH_FLAGS;
		}
		value = paragraph.attribute("fo:background-color").value();
		if (value[0] != '\0' && strcmp(value, "transparent") != 0
			&& parse_color(value, &a.shading))
			mask |= B_PARAGRAPH_SHADING;
		static const struct {
			const char*	name;
			uint32		bit;
		} kSides[] = {
			{ "fo:border-top", B_BORDER_TOP },
			{ "fo:border-left", B_BORDER_LEFT },
			{ "fo:border-bottom", B_BORDER_BOTTOM },
			{ "fo:border-right", B_BORDER_RIGHT }
		};
		const char* box = paragraph.attribute("fo:border").value();
		if (box[0] != '\0' && strcmp(box, "none") != 0) {
			a.border = B_BORDER_TOP | B_BORDER_LEFT | B_BORDER_BOTTOM
				| B_BORDER_RIGHT;
			a.border_width = parse_length(box, 0.5f);
			border_color(box, &a.border_color);
			mask |= B_PARAGRAPH_BORDER;
		}
		for (size_t i = 0; i < sizeof(kSides) / sizeof(kSides[0]); i++) {
			const char* side = paragraph.attribute(kSides[i].name).value();
			if (side[0] == '\0' || strcmp(side, "none") == 0)
				continue;
			a.border |= kSides[i].bit;
			if (a.border_width <= 0)
				a.border_width = parse_length(side, 0.5f);
			if (a.border_color.alpha == 0)
				border_color(side, &a.border_color);
			mask |= B_PARAGRAPH_BORDER;
		}
		if (a.border != 0 && a.border_color.alpha == 0)
			a.border_color = make_color(0, 0, 0, 255);
		pugi::xml_node stops = paragraph.child("style:tab-stops");
		if (stops) {
			style.paragraph.tabs.clear();
			style.paragraph.hasTabs = true;
			for (pugi::xml_node stop = stops.child("style:tab-stop"); stop
					&& static_cast<int32>(style.paragraph.tabs.size()) < kMaxTabStops;
					stop = stop.next_sibling("style:tab-stop")) {
				tab_stop tab;
				tab.position = parse_length(
					stop.attribute("style:position").value(), 0);
				if (!finite_in(tab.position, -1440, 14400))
					continue;
				const char* type = stop.attribute("style:type").value();
				tab.kind = B_TAB_STOP_LEFT;
				if (strcmp(type, "center") == 0)
					tab.kind = B_TAB_STOP_CENTER;
				else if (strcmp(type, "right") == 0)
					tab.kind = B_TAB_STOP_RIGHT;
				else if (strcmp(type, "char") == 0)
					tab.kind = B_TAB_STOP_DECIMAL;
				style.paragraph.tabs.push_back(tab);
			}
		}
		value = paragraph.attribute("fo:line-height").value();
		if (value[0] != '\0') {
			if (strchr(value, '%') != NULL) {
				a.line_spacing = atof(value) / 100.0f;
				style.paragraph.lineHeightPoints = 0;
			} else if (strcmp(value, "normal") == 0) {
				a.line_spacing = 1.0f;
				style.paragraph.lineHeightPoints = 0;
			} else
				style.paragraph.lineHeightPoints = parse_length(value);
			mask |= B_PARAGRAPH_LINE_SPACING;
		}
		const char* breakBefore = paragraph.attribute("fo:break-before")
			.value();
		const char* keep = paragraph.attribute("fo:keep-with-next").value();
		// Review 4.19: "auto" turns a break or keep of a parent off.
		if (breakBefore[0] != '\0') {
			a.flags &= ~(B_PAGE_BREAK_BEFORE | B_COLUMN_BREAK_BEFORE);
			if (strcmp(breakBefore, "page") == 0)
				a.flags |= B_PAGE_BREAK_BEFORE;
			else if (strcmp(breakBefore, "column") == 0)
				a.flags |= B_COLUMN_BREAK_BEFORE;
			style.paragraph.flagMask
				|= B_PAGE_BREAK_BEFORE | B_COLUMN_BREAK_BEFORE;
			mask |= B_PARAGRAPH_FLAGS;
		}
		if (keep[0] != '\0') {
			if (strcmp(keep, "always") == 0)
				a.flags |= B_KEEP_WITH_NEXT;
			else
				a.flags &= ~B_KEEP_WITH_NEXT;
			style.paragraph.flagMask |= B_KEEP_WITH_NEXT;
			mask |= B_PARAGRAPH_FLAGS;
		}
	}
}


void
Reader::_ReadStyles(pugi::xml_node container, StyleMap& styles, bool named)
{
	for (pugi::xml_node node = container.first_child(); node;
			node = node.next_sibling()) {
		if (strcmp(node.name(), "style:style") == 0) {
			fStyleNodes[node.attribute("style:name").value()] = node;
			Style style;
			_ReadStyle(node, style);
			style.named = named;
			style.family = node.attribute("style:family").value();
			style.next = node.attribute("style:next-style-name").value();
			style.displayName = node.attribute("style:display-name").value();
			if (style.displayName.empty())
				style.displayName = node.attribute("style:name").value();
			styles[node.attribute("style:name").value()] = style;
		} else if (strcmp(node.name(), "text:list-style") == 0)
			fListStyles[node.attribute("style:name").value()] = node;
		else if (strcmp(node.name(), "style:default-style") == 0
			&& strcmp(node.attribute("style:family").value(), "paragraph")
				== 0) {
			_ReadStyle(node, fDefaultParagraph);
		}
	}
}


void
Reader::_ReadPage(pugi::xml_node styles, pugi::xml_node automatic)
{
	// The page layout of the first master page ("Standard" in practice).
	std::string layoutName;
	pugi::xml_node master = styles.child("office:master-styles")
		.child("style:master-page");
	if (master)
		layoutName = master.attribute("style:page-layout-name").value();
	fMaster = master;
	fLayouts = automatic;
	for (pugi::xml_node node = styles.child("office:master-styles")
			.child("style:master-page"); node;
			node = node.next_sibling("style:master-page"))
		fMasters[node.attribute("style:name").value()] = node;
	pugi::xml_node layout;
	for (pugi::xml_node node = automatic.child("style:page-layout"); node;
			node = node.next_sibling("style:page-layout")) {
		if (layoutName.empty() || layoutName
				== node.attribute("style:name").value()) {
			layout = node;
			break;
		}
	}
	pugi::xml_node properties = layout.child("style:page-layout-properties");
	if (!properties)
		return;
	fPage.width = parse_length(properties.attribute("fo:page-width").value(),
		fPage.width);
	fPage.height = parse_length(
		properties.attribute("fo:page-height").value(), fPage.height);
	fPage.top_margin = parse_length(
		properties.attribute("fo:margin-top").value(), fPage.top_margin);
	fPage.bottom_margin = parse_length(
		properties.attribute("fo:margin-bottom").value(), fPage.bottom_margin);
	fPage.left_margin = parse_length(
		properties.attribute("fo:margin-left").value(), fPage.left_margin);
	fPage.right_margin = parse_length(
		properties.attribute("fo:margin-right").value(), fPage.right_margin);
	fPage.orientation = strcmp(
		properties.attribute("style:print-orientation").value(), "landscape")
		== 0 ? B_PAGE_LANDSCAPE : B_PAGE_PORTRAIT;
	pugi::xml_node columns = properties.child("style:columns");
	if (columns) {
		fPage.columns = std::max(1, std::min(4,
			columns.attribute("fo:column-count").as_int(1)));
		fPage.column_spacing = parse_length(
			columns.attribute("fo:column-gap").value(),
			fPage.column_spacing);
	}
}


//! The page setup of a master page: fPage with its page layout.
page_setup
Reader::_PageLayout(const std::string& masterName) const
{
	page_setup page = fPage;
	std::map<std::string, pugi::xml_node>::const_iterator master
		= fMasters.find(masterName);
	if (master == fMasters.end())
		return page;
	std::string layoutName
		= master->second.attribute("style:page-layout-name").value();
	pugi::xml_node properties;
	for (pugi::xml_node node = fLayouts.child("style:page-layout"); node;
			node = node.next_sibling("style:page-layout")) {
		if (layoutName == node.attribute("style:name").value()) {
			properties = node.child("style:page-layout-properties");
			break;
		}
	}
	if (!properties)
		return page;
	page.width = parse_length(properties.attribute("fo:page-width").value(),
		page.width);
	page.height = parse_length(properties.attribute("fo:page-height").value(),
		page.height);
	page.top_margin = parse_length(
		properties.attribute("fo:margin-top").value(), page.top_margin);
	page.bottom_margin = parse_length(
		properties.attribute("fo:margin-bottom").value(), page.bottom_margin);
	page.left_margin = parse_length(
		properties.attribute("fo:margin-left").value(), page.left_margin);
	page.right_margin = parse_length(
		properties.attribute("fo:margin-right").value(), page.right_margin);
	page.orientation = strcmp(
		properties.attribute("style:print-orientation").value(), "landscape")
		== 0 ? B_PAGE_LANDSCAPE : B_PAGE_PORTRAIT;
	pugi::xml_node columns = properties.child("style:columns");
	page.columns = std::max(1, std::min(4,
		columns.attribute("fo:column-count").as_int(1)));
	if (columns) {
		page.column_spacing = parse_length(
			columns.attribute("fo:column-gap").value(), page.column_spacing);
	}
	page.flags = 0;
	page.first_page_number = 0;
	return page;
}


int32
Reader::_Bookmark(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return 0;
	int32 id = fDocument.FindBookmark(name);
	return id != 0 ? id : fDocument.AddBookmark(name);
}


void
Reader::_Note(pugi::xml_node node, const TextProperties& text)
{
	int32 id = fDocument.AddNote(strcmp(
		node.attribute("text:note-class").value(), "endnote") == 0
			? B_ENDNOTE : B_FOOTNOTE);
	BFlow* flow = fDocument.NoteAt(id);
	if (flow == NULL)
		return;
	// The note's paragraphs, read like a table cell; a picture of the
	// paragraph around it stays with that paragraph.
	std::vector<BBlock*> outerImages;
	outerImages.swap(fPendingImages);
	try {
		_CellFlow(node.child("text:note-body"), flow);
	} catch (...) {
		// Review 3.7: the note's pictures go, the paragraph's stay.
		for (size_t i = 0; i < fPendingImages.size(); i++)
			delete fPendingImages[i];
		fPendingImages.swap(outerImages);
		throw;
	}
	// Review 1.14: a picture in a note is not kept; the note says so.
	if (!fPendingImages.empty())
		_Lose("pictures");
	for (size_t i = 0; i < fPendingImages.size(); i++)
		delete fPendingImages[i];
	fPendingImages.swap(outerImages);

	TextProperties field = text;
	field.attributes.field = B_FIELD_NOTE;
	field.attributes.field_target = id;
	field.attributes.link = 0;
	_Append("\xef\xbf\xbc", field);
	fLastWasSpace = false;
}


void
Reader::_Contents(pugi::xml_node node)
{
	BContentsBlock* contents = new(std::nothrow) BContentsBlock;
	if (contents == NULL)
		throw (status_t)B_NO_MEMORY;
	pugi::xml_node source = node.child("text:table-of-content-source");
	contents_format format = contents->Format();
	format.levels = std::max(1, std::min(3,
		source.attribute("text:outline-level").as_int(3)));
	// The first level's entry template says whether the entries have page
	// numbers and dots before them; without a template, the defaults.
	pugi::xml_node entry = source.child("text:table-of-content-entry-template");
	if (entry) {
		pugi::xml_node tab = entry.child("text:index-entry-tab-stop");
		format.flags &= ~(B_CONTENTS_PAGE_NUMBERS | B_CONTENTS_DOT_LEADERS);
		if (entry.child("text:index-entry-page-number"))
			format.flags |= B_CONTENTS_PAGE_NUMBERS;
		const char* leader = tab.attribute("style:leader-char").value();
		if (tab && leader[0] != '\0' && strcmp(leader, " ") != 0)
			format.flags |= B_CONTENTS_DOT_LEADERS;
	}
	contents->SetFormat(format);
	std::string title = source.child("text:index-title-template")
		.child_value();
	if (title.empty()) {
		pugi::xml_node heading = node.child("text:index-body")
			.child("text:index-title").child("text:p");
		title = heading.text().get();
	}
	contents->SetTitle(title.c_str());
	_AddBlock(contents);
}


void
Reader::_ReadMeta(pugi::xml_node meta)
{
	if (!meta)
		return;
	const char* title = meta.child("dc:title").text().get();
	if (title[0] != '\0')
		fDocument.SetTitle(title);
	const char* author = meta.child("dc:creator").text().get();
	if (author[0] == '\0')
		author = meta.child("meta:initial-creator").text().get();
	if (author[0] != '\0')
		fDocument.SetAuthor(author);
	const char* language = meta.child("dc:language").text().get();
	if (language[0] != '\0')
		fDocument.SetLanguage(language);
	const char* subject = meta.child("dc:subject").text().get();
	if (subject[0] != '\0')
		fDocument.SetSubject(subject);
	BString keywords;
	for (pugi::xml_node keyword = meta.child("meta:keyword"); keyword;
			keyword = keyword.next_sibling("meta:keyword")) {
		const char* word = keyword.text().get();
		if (word[0] == '\0')
			continue;
		if (keywords.Length() > 0)
			keywords << ", ";
		keywords << word;
	}
	if (keywords.Length() > 0)
		fDocument.SetKeywords(keywords.String());
}


void
Reader::_Resolve(const std::string& name, TextProperties* text,
	ParagraphProperties* paragraph, int32 depth)
{
	if (name.empty() || depth > 32)
		return;
	StyleMap::iterator style = fStyles.find(name);
	if (style == fStyles.end())
		return;
	_Resolve(style->second.parent, text, paragraph, depth + 1);
	if (text != NULL)
		text->Apply(style->second.text);
	if (paragraph != NULL)
		paragraph->Apply(style->second.paragraph);
}


// fo:hyphenate of a paragraph style, from its parents and the default
// paragraph: 1 true, 0 false, -1 not set.
int32
Reader::_Hyphenate(const std::string& name, int32 depth)
{
	if (name.empty() || depth > 32)
		return fDefaultParagraph.hyphenate;
	StyleMap::iterator style = fStyles.find(name);
	if (style == fStyles.end())
		return fDefaultParagraph.hyphenate;
	if (style->second.hyphenate >= 0)
		return style->second.hyphenate;
	return _Hyphenate(style->second.parent, depth + 1);
}


// The document style a style is, or the first one above an automatic style;
// `direct` collects what the automatic styles on the way set themselves.
int32
Reader::_NamedStyle(const std::string& name, uint32* direct, bool paragraph,
	int32 depth)
{
	if (name.empty() || depth > 32)
		return 0;
	std::map<std::string, int32>::iterator id = fStyleIDs.find(name);
	if (id != fStyleIDs.end())
		return id->second;
	StyleMap::iterator style = fStyles.find(name);
	if (style == fStyles.end() || style->second.named)
		return 0;
	*direct |= paragraph ? style->second.paragraph.mask
		: style->second.text.mask;
	return _NamedStyle(style->second.parent, direct, paragraph, depth + 1);
}


void
Reader::_CreateStyles()
{
	// A style of the same name and kind is the file's from now on; the
	// rest are added. First all of them, then what they are based on.
	fDocument.AddStandardStyles();
	for (StyleMap::iterator i = fStyles.begin(); i != fStyles.end(); i++) {
		const Style& source = i->second;
		if (!source.named || i->first == "Standard")
			continue;
		style_kind kind;
		if (source.family == "paragraph")
			kind = B_PARAGRAPH_STYLE_KIND;
		else if (source.family == "text")
			kind = B_CHARACTER_STYLE_KIND;
		else
			continue;
		const BStyle* existing = fDocument.FindStyle(
			source.displayName.c_str(), kind);
		int32 id = existing != NULL ? existing->ID()
			: fDocument.AddStyle(BStyle(kind, source.displayName.c_str()));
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
		style.SetCharacterAttributes(source.text.attributes,
			source.text.mask);
		if (style.Kind() == B_PARAGRAPH_STYLE_KIND) {
			uint32 mask = source.paragraph.mask;
			paragraph_attributes attributes = source.paragraph.attributes;
			if (source.paragraph.lineHeightPoints > 0)
				mask &= ~B_PARAGRAPH_LINE_SPACING;
			// Round 8: a heading keeps with the next paragraph unless its
			// styles say otherwise, as LibreOffice's own Heading style
			// does; Word otherwise ends a page on a heading.
			if (strncmp(source.displayName.c_str(), "Heading ", 8) == 0) {
				// Check of round 8, N37: only fo:keep-with-next counts
				// (flagMask), not any other paragraph flag; the flags the
				// styles above set are kept with it.
				bool said = false;
				std::vector<const ParagraphProperties*> chain;
				std::string name = i->first;
				for (int32 depth = 0; depth < 32 && !name.empty(); depth++) {
					StyleMap::const_iterator found = fStyles.find(name);
					if (found == fStyles.end())
						break;
					const ParagraphProperties& properties
						= found->second.paragraph;
					if ((properties.mask & B_PARAGRAPH_FLAGS) != 0
						&& (properties.flagMask & B_KEEP_WITH_NEXT) != 0)
						said = true;
					chain.push_back(&properties);
					name = found->second.parent;
				}
				if (!said) {
					uint32 flags = 0;
					for (size_t c = chain.size(); c-- > 0;) {
						if ((chain[c]->mask & B_PARAGRAPH_FLAGS) == 0)
							continue;
						flags = (flags & ~chain[c]->flagMask)
							| (chain[c]->attributes.flags
								& chain[c]->flagMask);
					}
					attributes.flags = flags | B_KEEP_WITH_NEXT;
					mask |= B_PARAGRAPH_FLAGS;
				}
			}
			style.SetParagraphAttributes(attributes, mask);
		}
		std::map<std::string, int32>::iterator parent
			= fStyleIDs.find(source.parent);
		style.SetBasedOn(parent != fStyleIDs.end() ? parent->second : 0);
		std::map<std::string, int32>::iterator next
			= fStyleIDs.find(source.next);
		style.SetNext(next != fStyleIDs.end() ? next->second : 0);
		fDocument.SetStyle(style);
	}
}


int32
Reader::_CreateList(const std::string& styleName)
{
	list_format levels[B_LIST_LEVELS];
	default_list_format(levels, B_BULLET_LIST);
	std::map<std::string, pugi::xml_node>::iterator found
		= fListStyles.find(styleName);
	if (found == fListStyles.end())
		return fDocument.AddList(levels, B_LIST_LEVELS);

	list_format numbers[B_LIST_LEVELS];
	default_list_format(numbers, B_NUMBERED_LIST);
	for (pugi::xml_node node = found->second.first_child(); node;
			node = node.next_sibling()) {
		int32 level = node.attribute("text:level").as_int(0) - 1;
		if (level < 0 || level >= B_LIST_LEVELS)
			continue;
		list_format& format = levels[level];
		if (strcmp(node.name(), "text:list-level-style-number") == 0) {
			format = numbers[level];
			switch (node.attribute("style:num-format").value()[0]) {
				case 'a':
					format.number_style = B_NUMBER_LOWER_ALPHA;
					break;
				case 'A':
					format.number_style = B_NUMBER_UPPER_ALPHA;
					break;
				case 'i':
					format.number_style = B_NUMBER_LOWER_ROMAN;
					break;
				case 'I':
					format.number_style = B_NUMBER_UPPER_ROMAN;
					break;
				case '0':
					// LibreOffice's "01, 02, 03, ...".
					format.number_style = B_NUMBER_DECIMAL_ZERO;
					break;
				default:
					format.number_style = B_NUMBER_DECIMAL;
					break;
			}
			strlcpy(format.text, node.attribute("style:num-suffix").value(),
				sizeof(format.text));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
			// craft-libs crates/odf/src/text/styles.rs (list_level): the
			// levels shown, and the text before the number. "1.1." is two
			// levels with "." after; ODF puts "." between the numbers.
			int32 shown = std::max(1, std::min(level + 1,
				node.attribute("text:display-levels").as_int(1)));
			const char* prefix = node.attribute("style:num-prefix").value();
			if (shown > 1 || prefix[0] != '\0') {
				std::string pattern = prefix;
				for (int32 l = level + 1 - shown; l <= level; l++) {
					if (l > level + 1 - shown)
						pattern += ".";
					pattern += "%";
					pattern += static_cast<char>('1' + l);
				}
				pattern += format.text;
				strlcpy(format.pattern, pattern.c_str(),
					sizeof(format.pattern));
			}
// SPDX-SnippetEnd
			format.start = std::max(0, std::min(999999,
				node.attribute("text:start-value").as_int(1)));
		} else if (strcmp(node.name(), "text:list-level-style-bullet") == 0) {
			const char* bullet = node.attribute("text:bullet-char").value();
			if (bullet[0] != '\0')
				strlcpy(format.text, bullet, sizeof(format.text));
		} else
			continue;

		pugi::xml_node properties = node.child("style:list-level-properties");
		pugi::xml_node alignment
			= properties.child("style:list-level-label-alignment");
		if (alignment) {
			float margin = parse_length(
				alignment.attribute("fo:margin-left").value(), -1);
			if (margin >= 0) {
				format.indent = margin;
				format.hanging = -parse_length(
					alignment.attribute("fo:text-indent").value(),
					-format.hanging);
			}
		} else if (properties) {
			// The older ODF 1.1 form.
			float before = parse_length(
				properties.attribute("text:space-before").value(), -1);
			float width = parse_length(
				properties.attribute("text:min-label-width").value(), 0);
			if (before >= 0) {
				format.indent = before + width;
				format.hanging = width;
			}
		}
		if (format.hanging < 0)
			format.hanging = 0;
	}
	return fDocument.AddList(levels, B_LIST_LEVELS);
}


void
Reader::_AppendSpace(const TextProperties& properties, int32 count)
{
	count = clamp_count(count, kMaxSpaceRun);
	if (count <= 0 || fParagraph == NULL)
		return;
	int32 room = kMaxParagraphChars - fParagraph->Length();
	if (count > room)
		count = room;
	if (count <= 0)
		return;
	_Append(std::string(count, ' '), properties);
}


void
Reader::_Append(const std::string& text, const TextProperties& properties)
{
	if (text.empty() || fParagraph == NULL)
		return;
	int32 room = kMaxParagraphChars - fParagraph->Length();
	if (room <= 0)
		return;
	int32 length = static_cast<int32>(text.size());
	if (length > room)
		length = utf8_prefix(text.c_str(), length, room);
	if (length <= 0)
		return;
	character_attributes attributes = properties.attributes;
	if (attributes.change == 0 && !fOpenRegions.empty())
		attributes.change = _RegionChange(fOpenRegions.back().c_str());
	fParagraph->InsertText(fParagraph->Length(), text.c_str(), length,
		attributes);
}


// Elements in elements deeper than this make the file unreadable: real
// documents stay far below it.
static const int32 kMaxDepth = kMaxNestingDepth;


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
		if (child.type() == pugi::node_pcdata
			|| child.type() == pugi::node_cdata) {
			// White space collapses to one space, and none at the start of
			// the paragraph (ODF 1.3 part 3, 6.1.2).
			std::string out;
			for (const char* c = child.value(); *c != '\0'; c++) {
				if (*c == ' ' || *c == '\t' || *c == '\n' || *c == '\r') {
					if (!fLastWasSpace)
						out += ' ';
					fLastWasSpace = true;
				} else {
					out += *c;
					fLastWasSpace = false;
				}
			}
			_Append(out, text);
			continue;
		}
		if (child.type() != pugi::node_element)
			continue;
		const char* name = child.name();
		if (strcmp(name, "text:s") == 0) {
			int32 count = child.attribute("text:c").as_int(1);
			if (count < 1)
				count = 1;
			_AppendSpace(text, count);
			fLastWasSpace = false;
		} else if (strcmp(name, "text:tab") == 0) {
			_Append("\t", text);
			fLastWasSpace = false;
		} else if (strcmp(name, "text:line-break") == 0) {
			_Append("\xe2\x80\xa8", text);
			fLastWasSpace = true;
		} else if (strcmp(name, "text:span") == 0) {
			TextProperties span = text;
			std::string spanStyle = child.attribute("text:style-name").value();
			_Resolve(spanStyle, &span, NULL);
			uint32 direct = 0;
			int32 id = _NamedStyle(spanStyle, &direct, false);
			if (id != 0)
				span.attributes.style = id;
			span.attributes.direct |= direct & B_CHARACTER_LOOK;
			_Inline(child, span);
		} else if (strcmp(name, "text:page-number") == 0
			|| strcmp(name, "text:page-count") == 0
			|| strcmp(name, "text:date") == 0
			|| strcmp(name, "text:time") == 0
			|| strcmp(name, "text:author-name") == 0
			|| strcmp(name, "text:title") == 0
			|| strcmp(name, "text:file-name") == 0) {
			TextProperties field = text;
			if (strcmp(name, "text:page-number") == 0)
				field.attributes.field = B_FIELD_PAGE_NUMBER;
			else if (strcmp(name, "text:page-count") == 0)
				field.attributes.field = B_FIELD_PAGE_COUNT;
			else if (strcmp(name, "text:date") == 0)
				field.attributes.field = B_FIELD_DATE;
			else if (strcmp(name, "text:time") == 0)
				field.attributes.field = B_FIELD_TIME;
			else if (strcmp(name, "text:author-name") == 0)
				field.attributes.field = B_FIELD_AUTHOR;
			else if (strcmp(name, "text:title") == 0)
				field.attributes.field = B_FIELD_TITLE;
			else
				field.attributes.field = B_FIELD_FILE_NAME;
			_Append("\xef\xbf\xbc", field);
			fLastWasSpace = false;
		} else if (strcmp(name, "text:a") == 0) {
			TextProperties linked = text;
			const char* href = child.attribute("xlink:href").value();
			linked.attributes.link = href[0] != '\0'
				? fDocument.AddLink(href) : 0;
			_Inline(child, linked);
		} else if (strcmp(name, "text:bookmark") == 0
			|| strcmp(name, "text:bookmark-start") == 0) {
			int32 id = _Bookmark(child.attribute("text:name").value());
			document_location place;
			if (id != 0
				&& fDocument.GetBookmarkLocation(id, &place) != B_OK) {
				TextProperties field = text;
				field.attributes.field = B_FIELD_BOOKMARK;
				field.attributes.field_target = id;
				field.attributes.link = 0;
				_Append("\xef\xbf\xbc", field);
			}
		} else if (strcmp(name, "text:bookmark-ref") == 0) {
			int32 id = _Bookmark(child.attribute("text:ref-name").value());
			const char* format
				= child.attribute("text:reference-format").value();
			if (id != 0) {
				TextProperties field = text;
				field.attributes.field = B_FIELD_REFERENCE;
				field.attributes.field_target = id;
				field.attributes.field_form = strcmp(format, "text") == 0
					? B_REFERENCE_TEXT : strcmp(format, "direction") == 0
						? B_REFERENCE_DIRECTION : B_REFERENCE_PAGE;
				_Append("\xef\xbf\xbc", field);
				fLastWasSpace = false;
			}
		} else if (strcmp(name, "text:note") == 0)
			_Note(child, text);
		else if (strcmp(name, "office:annotation") == 0)
			_Annotation(child, text);
		else if (strcmp(name, "office:annotation-end") == 0) {
			std::map<std::string, int32>::iterator found
				= fAnnotations.find(child.attribute("office:name").value());
			if (found != fAnnotations.end())
				_CommentMark(found->second, text, false);
		} else if (strcmp(name, "text:change-start") == 0) {
			std::string id = child.attribute("text:change-id").value();
			if (_RegionChange(id.c_str()) != 0)
				fOpenRegions.push_back(id);
		} else if (strcmp(name, "text:change-end") == 0) {
			std::string id = child.attribute("text:change-id").value();
			std::vector<std::string>::iterator open = std::find(
				fOpenRegions.begin(), fOpenRegions.end(), id);
			if (open != fOpenRegions.end())
				fOpenRegions.erase(open);
		} else if (strcmp(name, "text:change") == 0) {
			// Text that was taken out: it is in its region. A paragraph
			// break in it is not kept.
			const char* id = child.attribute("text:change-id").value();
			int32 change = _RegionChange(id);
			std::map<std::string, pugi::xml_node>::iterator region
				= fRegions.find(id);
			if (change != 0 && region != fRegions.end()
				&& fReadRegions.insert(id).second) {
				TextProperties deleted = text;
				deleted.attributes.change = change;
				pugi::xml_node deletion = region->second.child("text:deletion");
				for (pugi::xml_node part = deletion.first_child(); part;
						part = part.next_sibling()) {
					if (strcmp(part.name(), "text:p") == 0
						|| strcmp(part.name(), "text:h") == 0)
						_Inline(part, deleted);
				}
			}
		} else if (strcmp(name, "draw:frame") == 0) {
			if (!_KeepEquation(child, text))
				_Frame(child);
		} else if (_KeepField(child, text)) {
			// a field Writan does not read, kept as read
		} else if (strcmp(name, "draw:custom-shape") == 0
			&& _Watermark(child)) {
			// the document's watermark
		} else if (strcmp(name, "draw:rect") == 0)
			_Shape(child, B_SHAPE_RECTANGLE);
		else if (strcmp(name, "draw:ellipse") == 0
			|| strcmp(name, "draw:circle") == 0)
			_Shape(child, B_SHAPE_ELLIPSE);
		else if (strcmp(name, "draw:line") == 0)
			_Shape(child, B_SHAPE_LINE);
		else if (strcmp(name, "draw:custom-shape") == 0) {
			// LibreOffice's own rectangles and ellipses; other figures
			// are left out.
			const char* type = child.child("draw:enhanced-geometry")
				.attribute("draw:type").value();
			if (strcmp(type, "rectangle") == 0
				|| strcmp(type, "round-rectangle") == 0)
				_Shape(child, B_SHAPE_RECTANGLE);
			else if (strcmp(type, "ellipse") == 0
				|| strcmp(type, "circle") == 0)
				_Shape(child, B_SHAPE_ELLIPSE);
			else
				_Lose("shapes");
		} else
			_Inline(child, text);
				// links, fields, bookmarks: their text
	}
	fDepth--;
}


void
Reader::_Paragraph(pugi::xml_node node)
{
	// A paragraph in the body whose style names a master page starts a
	// section with that page.
	std::map<std::string, pugi::xml_node>::iterator styleNode
		= fStyleNodes.find(node.attribute("text:style-name").value());
	const char* masterName = styleNode != fStyleNodes.end()
		? styleNode->second.attribute("style:master-page-name").value() : "";
	bool tooMany = fDocument.CountSections() >= kMaxSections;
	if (masterName[0] != '\0' && fSection != NULL
		&& fFlow == fSection->Flow(B_BODY_FLOW) && fList == 0
		&& !(fFlow->CountBlocks() == 1 && fFirstParagraph) && tooMany) {
		// The rest goes on in the last section.
		_Lose("sections");
	} else if (masterName[0] != '\0' && fSection != NULL
		&& fFlow == fSection->Flow(B_BODY_FLOW) && fList == 0
		&& !(fFlow->CountBlocks() == 1 && fFirstParagraph)) {
		BSection* section = new(std::nothrow) BSection(
			_PageLayout(masterName));
		BParagraph* first = new(std::nothrow) BParagraph(
			fBaseText.attributes);
		if (section == NULL || first == NULL
			|| section->AddBlock(first) != B_OK) {
			delete section;
			delete first;
			throw (status_t)B_NO_MEMORY;
		}
		fDocument.AddSection(section);
		fSection = section;
		fSectionMasters.push_back(masterName);
		fFlow = section->Flow(B_BODY_FLOW);
		fParagraph = first;
		fFirstParagraph = true;
		fLastImage = NULL;
	} else if (masterName[0] != '\0' && fFirstParagraph && fSection != NULL
		&& fDocument.CountSections() == 1 && !fSectionMasters.empty()
		&& fFlow == fSection->Flow(B_BODY_FLOW)) {
		// The first paragraph names the master page of the first section.
		fSection->SetPageSetup(_PageLayout(masterName));
		fSectionMasters[0] = masterName;
	}
	if (fFirstParagraph)
		fFirstParagraph = false;
	else {
		BParagraph* paragraph = new(std::nothrow) BParagraph(
			fBaseText.attributes);
		// Review 3.7: a paragraph the flow did not take is not the one
		// being read.
		if (paragraph == NULL || fFlow->AddBlock(paragraph) != B_OK) {
			delete paragraph;
			throw (status_t)B_NO_MEMORY;
		}
		fParagraph = paragraph;
	}

	std::string styleName = node.attribute("text:style-name").value();
	TextProperties text = fBaseText;
	text.Apply(fDefaultParagraph.text);
	ParagraphProperties paragraph;
	paragraph.attributes.alignment = B_PARAGRAPH_ALIGN_LEFT;
	paragraph.attributes.line_spacing = 1.0f;
	paragraph.Apply(fDefaultParagraph.paragraph);
	_Resolve(styleName, &text, &paragraph);
	// fo:hyphenate="false" in a document that is hyphenated.
	if (fDocument.Hyphenation() && _Hyphenate(styleName) == 0)
		paragraph.attributes.flags |= B_DONT_HYPHENATE;
	if (paragraph.lineHeightPoints > 0) {
		float size = text.attributes.size > 0 ? text.attributes.size : 12.0f;
		paragraph.attributes.line_spacing
			= paragraph.lineHeightPoints / (size * 1.2f);
	}

	// The document style, and what the automatic style sets by hand.
	uint32 paragraphDirect = 0;
	uint32 textDirect = 0;
	paragraph.attributes.style = _NamedStyle(styleName, &paragraphDirect,
		true);
	_NamedStyle(styleName, &textDirect, false);
	paragraph.attributes.direct = paragraphDirect
		& B_PARAGRAPH_LOOK;
	text.attributes.style = 0;
	text.attributes.direct = textDirect & B_CHARACTER_LOOK;
	text.attributes.field = B_FIELD_NONE;
	if (fList != 0 && !fListHeader) {
		paragraph.attributes.list = fList;
		paragraph.attributes.list_level = fListLevel < B_LIST_LEVELS
			? fListLevel : B_LIST_LEVELS - 1;
	}
	fParagraph->SetAttributes(paragraph.attributes, B_PARAGRAPH_ALL
		| B_PARAGRAPH_STYLE | B_PARAGRAPH_DIRECT | B_PARAGRAPH_LIST
		| B_PARAGRAPH_FLAGS | B_PARAGRAPH_SHADING | B_PARAGRAPH_BORDER);
	if (paragraph.hasTabs && !paragraph.tabs.empty()) {
		fParagraph->SetTabStops(&paragraph.tabs[0],
			static_cast<int32>(paragraph.tabs.size()));
	}

	BImageBlock* before = fLastImage;
	fLastImage = NULL;
	fLastWasSpace = true;
	_Inline(node, text);
	for (size_t i = fOpenRegions.size(); i-- > 0;) {
		std::map<std::string, pugi::xml_node>::iterator region
			= fRegions.find(fOpenRegions[i]);
		if (region != fRegions.end()
			&& region->second.child("text:insertion")) {
			paragraph_attributes attributes = fParagraph->Attributes();
			attributes.change = _RegionChange(fOpenRegions[i].c_str());
			fParagraph->SetAttributes(attributes, B_PARAGRAPH_CHANGE);
			break;
		}
	}
	// The empty paragraph keeps the look its first character would have.
	if (fParagraph->Length() == 0) {
		fParagraph->SetCharacterAttributes(0, 0, text.attributes,
			B_CHARACTER_LOOK | B_CHARACTER_STYLE | B_CHARACTER_DIRECT);
	}

	// A paragraph in the Caption style right after a picture is its
	// caption.
	const BStyle* style = fDocument.FindStyle(paragraph.attributes.style);
	if (before != NULL && fPendingImages.empty() && style != NULL
		&& strcmp(style->Name(), "Caption") == 0 && fFlow->CountBlocks() > 1
		&& fFlow->BlockAt(fFlow->CountBlocks() - 1) == fParagraph
		&& fFlow->BlockAt(fFlow->CountBlocks() - 2) == before
		&& before->Caption()[0] == '\0') {
		before->SetCaption(fParagraph->Text());
		delete fFlow->RemoveBlock(fFlow->CountBlocks() - 1);
		fParagraph = NULL;
		return;
	}

	// Inline pictures in the paragraph follow it; floating ones go before
	// it, so its text runs beside them, measured from its top. A
	// paragraph that held only pictures goes.
	if (!fPendingImages.empty()) {
		int32 alignment = paragraph.attributes.alignment;
		int32 paragraphIndex = -1;
		if (fFlow->CountBlocks() > 0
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
			if (floating && paragraphIndex >= 0) {
				if (fFlow->AddBlock(block, paragraphIndex) != B_OK)
					delete block;
				else
					paragraphIndex++;
				continue;
			}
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
			if (fFlow->AddBlock(block) != B_OK)
				delete block;
			else
				fLastImage = image;
		}
		fPendingImages.clear();
	}
}


void
Reader::_AddBlock(BBlock* block)
{
	// The empty paragraph a new body starts with goes when a table or a
	// picture comes first.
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


static const char*
mime_from_name(const char* path)
{
	const char* dot = strrchr(path, '.');
	if (dot == NULL)
		return "";
	static const struct { const char* extension; const char* type; } kTypes[]
		= {
		{ ".png", "image/png" },
		{ ".jpg", "image/jpeg" },
		{ ".jpeg", "image/jpeg" },
		{ ".gif", "image/gif" },
		{ ".bmp", "image/bmp" },
		{ ".svg", "image/svg+xml" },
		{ ".webp", "image/webp" },
		{ ".tif", "image/tiff" },
		{ ".tiff", "image/tiff" }
	};
	for (size_t i = 0; i < sizeof(kTypes) / sizeof(kTypes[0]); i++) {
		if (strcasecmp(dot, kTypes[i].extension) == 0)
			return kTypes[i].type;
	}
	return "";
}


void
Reader::_Image(pugi::xml_node frame)
{
	pugi::xml_node picture = frame.child("draw:image");
	const char* path = picture.attribute("xlink:href").value();
	if (!picture || path[0] == '\0' || fZip == NULL)
		return;
	if (strncmp(path, "./", 2) == 0)
		path += 2;
	// A picture that is only linked, not in the package, is left out.
	size_t size = 0;
	void* data = zip_extract(fZip, path, &fZipBudget, true, &size);
	if (data == NULL)
		return;
	BImageBlock* image = new(std::nothrow) BImageBlock;
	const char* mimeType = picture.attribute("draw:mime-type").value();
	if (mimeType[0] == '\0')
		mimeType = mime_from_name(path);
	if (image == NULL || image->SetData(data, size, mimeType) != B_OK) {
		mz_free(data);
		delete image;
		return;
	}
	mz_free(data);

	image_format format = image->Format();
	format.width = parse_length(frame.attribute("svg:width").value(), 144);
	format.height = parse_length(frame.attribute("svg:height").value(), 108);
	format.wrap = B_IMAGE_WRAP_INLINE;
	const char* anchor = frame.attribute("text:anchor-type").value();
	if (anchor[0] != '\0' && strcmp(anchor, "as-char") != 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
		// SPDX-License-Identifier: MIT
		// The wrap and the place (craft-libs odf/src/text/frames.rs,
		// float_of()).
		pugi::xml_node properties;
		std::map<std::string, pugi::xml_node>::iterator found
			= fStyleNodes.find(frame.attribute("draw:style-name").value());
		if (found != fStyleNodes.end())
			properties = found->second.child("style:graphic-properties");
		const char* wrap = properties.attribute("style:wrap").value();
		bool page = strcmp(anchor, "page") == 0;
		format.wrap = B_IMAGE_WRAP_SQUARE;
		format.side = B_IMAGE_SIDE_BOTH;
		if (strcmp(wrap, "left") == 0)
			format.side = B_IMAGE_SIDE_LEFT;
		else if (strcmp(wrap, "right") == 0)
			format.side = B_IMAGE_SIDE_RIGHT;
		else if (strcmp(wrap, "dynamic") == 0
			|| strcmp(wrap, "biggest") == 0)
			format.side = B_IMAGE_SIDE_LARGEST;
		else if (strcmp(wrap, "run-through") == 0) {
			format.wrap = strcmp(properties.attribute("style:run-through")
				.value(), "background") == 0
				? B_IMAGE_WRAP_BEHIND : B_IMAGE_WRAP_IN_FRONT;
		} else if (strcmp(wrap, "none") == 0)
			format.wrap = B_IMAGE_WRAP_TOP_BOTTOM;
		if (format.wrap == B_IMAGE_WRAP_SQUARE
			&& strcmp(properties.attribute("style:wrap-contour").value(),
				"true") == 0)
			format.wrap = B_IMAGE_WRAP_TIGHT;

		const char* across = properties.attribute("style:horizontal-rel")
			.value();
		if (strcmp(across, "page") == 0
			|| (page && across[0] == '\0'))
			format.horizontal = B_IMAGE_RELATIVE_PAGE;
		else if (strncmp(across, "page", 4) == 0 || page)
			format.horizontal = B_IMAGE_RELATIVE_MARGIN;
		const char* down = properties.attribute("style:vertical-rel").value();
		if (strcmp(down, "page") == 0 || (page && down[0] == '\0'))
			format.vertical = B_IMAGE_RELATIVE_PAGE;
		else if (strcmp(down, "page-content") == 0 || page)
			format.vertical = B_IMAGE_RELATIVE_MARGIN;
		if (format.vertical == B_IMAGE_RELATIVE_PAGE)
			format.flags &= ~B_IMAGE_MOVES_WITH_TEXT;

		format.flags |= B_IMAGE_POSITIONED;
		const char* x = frame.attribute("svg:x").value();
		if (x[0] == '\0')
			x = properties.attribute("svg:x").value();
		const char* y = frame.attribute("svg:y").value();
		if (y[0] == '\0')
			y = properties.attribute("svg:y").value();
		const char* position = properties.attribute("style:horizontal-pos")
			.value();
		if (position[0] != '\0' && strcmp(position, "from-left") != 0) {
			format.flags |= B_IMAGE_ALIGNED;
			if (strcmp(position, "center") == 0)
				format.alignment = B_PARAGRAPH_ALIGN_CENTER;
			else if (strcmp(position, "right") == 0
				|| strcmp(position, "outside") == 0)
				format.alignment = B_PARAGRAPH_ALIGN_RIGHT;
			else
				format.alignment = B_PARAGRAPH_ALIGN_LEFT;
		} else
			format.x = parse_length(x, 0);
		const char* vertical = properties.attribute("style:vertical-pos")
			.value();
		if (vertical[0] == '\0' || strcmp(vertical, "from-top") == 0)
			format.y = parse_length(y, 0);
		else if (strcmp(vertical, "top") != 0)
			_Lose("picture positions");
		// SPDX-SnippetEnd
	}
	image->SetFormat(format);
	const char* alt = frame.child("svg:desc").child_value();
	if (alt[0] == '\0')
		alt = frame.child("svg:title").child_value();
	image->SetAltText(alt);
	fPendingImages.push_back(image);
}


//! A frame: a text box, a chart, or a picture.
void
Reader::_Frame(pugi::xml_node frame)
{
	if (frame.child("draw:text-box")) {
		_TextBox(frame);
		return;
	}
	// A chart Writan can't read keeps its picture, when it has one.
	if (frame.child("draw:object") && _Chart(frame))
		return;
	// Review 1.14: an object Writan can't read, without a picture.
	if (frame.child("draw:object") && !frame.child("draw:image")) {
		_Lose("objects");
		return;
	}
	_Image(frame);
}


//! The graphic properties of the style of `node`, or an empty node.
pugi::xml_node
Reader::_GraphicProperties(pugi::xml_node node)
{
	std::map<std::string, pugi::xml_node>::iterator found
		= fStyleNodes.find(node.attribute("draw:style-name").value());
	if (found == fStyleNodes.end())
		return pugi::xml_node();
	return found->second.child("style:graphic-properties");
}


static void
shape_look(pugi::xml_node properties, shape_format* format)
{
	if (!properties)
		return;
	const char* stroke = properties.attribute("draw:stroke").value();
	if (strcmp(stroke, "none") == 0)
		format->line_color.alpha = 0;
	else {
		parse_color(properties.attribute("svg:stroke-color").value(),
			&format->line_color);
		format->line_width = parse_length(
			properties.attribute("svg:stroke-width").value(),
			format->line_width);
		// A hairline is drawn one pixel wide.
		if (format->line_width <= 0)
			format->line_width = 0.75f;
	}
	const char* fill = properties.attribute("draw:fill").value();
	if (strcmp(fill, "none") == 0)
		format->fill_color.alpha = 0;
	else if (strcmp(fill, "solid") == 0)
		parse_color(properties.attribute("draw:fill-color").value(),
			&format->fill_color);
}


void
Reader::_Shape(pugi::xml_node node, int32 kind)
{
	character_attributes text = fBaseText.attributes;
	shape_format format;
	default_shape_format((shape_kind)kind, &format);
	pugi::xml_node properties = _GraphicProperties(node);
	if (kind == B_SHAPE_LINE) {
		float x1 = parse_length(node.attribute("svg:x1").value());
		float y1 = parse_length(node.attribute("svg:y1").value());
		float x2 = parse_length(node.attribute("svg:x2").value());
		float y2 = parse_length(node.attribute("svg:y2").value());
		format.width = fabsf(x2 - x1);
		format.height = fabsf(y2 - y1);
		// From the left bottom to the right top.
		if ((x2 - x1) * (y2 - y1) < 0)
			format.flags |= B_SHAPE_FLIP_LINE;
		if (properties
			&& properties.attribute("draw:marker-end").value()[0] != '\0')
			kind = B_SHAPE_ARROW;
	} else {
		format.width = parse_length(node.attribute("svg:width").value(),
			format.width);
		format.height = parse_length(node.attribute("svg:height").value(),
			format.height);
	}
	BShapeBlock* shape = new(std::nothrow) BShapeBlock((shape_kind)kind,
		text);
	if (shape == NULL || shape->InitCheck() != B_OK) {
		delete shape;
		throw (status_t)B_NO_MEMORY;
	}
	shape_look(properties, &format);
	shape->SetFormat(format);
	const char* alt = node.child("svg:desc").child_value();
	if (alt[0] == '\0')
		alt = node.child("svg:title").child_value();
	shape->SetAltText(alt);
	fPendingImages.push_back(shape);
}


void
Reader::_TextBox(pugi::xml_node frame)
{
	BShapeBlock* shape = new(std::nothrow) BShapeBlock(B_SHAPE_TEXT_BOX,
		fBaseText.attributes);
	if (shape == NULL || shape->InitCheck() != B_OK) {
		delete shape;
		throw (status_t)B_NO_MEMORY;
	}
	shape_format format = shape->Format();
	pugi::xml_node box = frame.child("draw:text-box");
	format.width = parse_length(frame.attribute("svg:width").value(),
		format.width);
	format.height = parse_length(frame.attribute("svg:height").value(),
		parse_length(box.attribute("fo:min-height").value(), format.height));
	pugi::xml_node properties = _GraphicProperties(frame);
	if (properties) {
		// The border: "0.75pt solid #333333", or "none".
		std::string border = properties.attribute("fo:border").value();
		if (border == "none")
			format.line_color.alpha = 0;
		else if (!border.empty()) {
			format.line_width = parse_length(border.c_str(),
				format.line_width);
			size_t hash = border.find('#');
			if (hash != std::string::npos)
				parse_color(border.substr(hash, 7).c_str(),
					&format.line_color);
		}
		const char* fill = properties.attribute("draw:fill").value();
		const char* background
			= properties.attribute("fo:background-color").value();
		if (strcmp(fill, "solid") == 0)
			parse_color(properties.attribute("draw:fill-color").value(),
				&format.fill_color);
		else if (strcmp(fill, "none") == 0
			|| strcmp(background, "transparent") == 0)
			format.fill_color.alpha = 0;
		else
			parse_color(background, &format.fill_color);
	}
	shape->SetFormat(format);
	const char* alt = frame.child("svg:desc").child_value();
	shape->SetAltText(alt);

	// The text of the box: its pictures stay in it, the paragraph around
	// it keeps its own.
	std::vector<BBlock*> outer;
	outer.swap(fPendingImages);
	try {
		_CellFlow(box, shape->Flow());
	} catch (...) {
		// Review 3.7: the box's pictures go with it.
		for (size_t i = 0; i < fPendingImages.size(); i++)
			delete fPendingImages[i];
		fPendingImages.swap(outer);
		delete shape;
		throw;
	}
	// Review 1.14: a picture in a text box is not kept; the note says so.
	if (!fPendingImages.empty())
		_Lose("pictures");
	for (size_t i = 0; i < fPendingImages.size(); i++)
		delete fPendingImages[i];
	fPendingImages.swap(outer);
	fPendingImages.push_back(shape);
}


/*!	An ODF chart object: its class, title, legend and its own table of
	numbers (labels in the first column, series names in the first row).
	False when the object is not a chart Writan can read.
*/
bool
Reader::_Chart(pugi::xml_node frame)
{
	std::string path = frame.child("draw:object").attribute("xlink:href")
		.value();
	if (path.compare(0, 2, "./") == 0)
		path.erase(0, 2);
	while (!path.empty() && path[path.size() - 1] == '/')
		path.erase(path.size() - 1);
	pugi::xml_document xml;
	if (path.empty() || fZip == NULL
		|| !_Load(fZip, (path + "/content.xml").c_str(), xml))
		return false;
	pugi::xml_node root = xml.child("office:document-content");
	pugi::xml_node node = root.child("office:body").child("office:chart")
		.child("chart:chart");
	pugi::xml_node table = node.child("table:table");
	if (!node || !table)
		return false;

	// The rows of the table, the header row first.
	std::vector<pugi::xml_node> rows;
	const char* kGroups[] = { "table:table-header-rows", "table:table-rows" };
	for (int32 g = 0; g < 2; g++) {
		for (pugi::xml_node row = table.child(kGroups[g])
				.child("table:table-row"); row;
				row = row.next_sibling("table:table-row"))
			rows.push_back(row);
	}
	for (pugi::xml_node row = table.child("table:table-row"); row;
			row = row.next_sibling("table:table-row"))
		rows.push_back(row);
	if (rows.size() < 2)
		return false;
	std::vector<std::vector<pugi::xml_node> > cells(rows.size());
	for (size_t r = 0; r < rows.size(); r++) {
		for (pugi::xml_node cell = rows[r].child("table:table-cell"); cell;
				cell = cell.next_sibling("table:table-cell"))
			cells[r].push_back(cell);
	}
	int32 series = static_cast<int32>(cells[0].size()) - 1;
	int32 count = static_cast<int32>(rows.size()) - 1;
	series = std::min(series, BChartBlock::kMaxSeries);
	count = std::min(count, BChartBlock::kMaxRows);
	if (series < 1 || count < 1)
		return false;

	BChartBlock* chart = new(std::nothrow) BChartBlock;
	if (chart == NULL || chart->InitCheck() != B_OK
		|| chart->SetSize(count, series) != B_OK) {
		delete chart;
		throw (status_t)B_NO_MEMORY;
	}
	for (int32 s = 0; s < series; s++) {
		chart->SetSeriesName(s, cells[0][s + 1].child("text:p")
			.child_value());
	}
	for (int32 r = 0; r < count; r++) {
		const std::vector<pugi::xml_node>& row = cells[r + 1];
		if (!row.empty())
			chart->SetRowLabel(r, row[0].child("text:p").child_value());
		for (int32 s = 0; s < series; s++) {
			if (static_cast<size_t>(s) + 1 < row.size()) {
				chart->SetValue(r, s, row[s + 1]
					.attribute("office:value").as_double(0));
			}
		}
	}

	chart_format format = chart->Format();
	const char* kind = node.attribute("chart:class").value();
	format.kind = strcmp(kind, "chart:line") == 0 ? B_CHART_LINE
		: strcmp(kind, "chart:circle") == 0 || strcmp(kind, "chart:ring") == 0
			? B_CHART_PIE : B_CHART_BAR;
	format.width = parse_length(frame.attribute("svg:width").value(),
		format.width);
	format.height = parse_length(frame.attribute("svg:height").value(),
		format.height);
	format.flags = 0;
	if (node.child("chart:legend"))
		format.flags |= B_CHART_LEGEND;
	// Numbers on the chart: a series whose style labels its values.
	std::map<std::string, pugi::xml_node> styles;
	for (pugi::xml_node style = root.child("office:automatic-styles")
			.child("style:style"); style;
			style = style.next_sibling("style:style"))
		styles[style.attribute("style:name").value()] = style;
	for (pugi::xml_node line = node.child("chart:plot-area")
			.child("chart:series"); line;
			line = line.next_sibling("chart:series")) {
		std::map<std::string, pugi::xml_node>::iterator found
			= styles.find(line.attribute("chart:style-name").value());
		const char* label = found != styles.end()
			? found->second.child("style:chart-properties")
				.attribute("chart:data-label-number").value() : "";
		if (strcmp(label, "value") == 0)
			format.flags |= B_CHART_VALUES;
	}
	chart->SetFormat(format);
	chart->SetTitle(node.child("chart:title").child("text:p").child_value());
	const char* alt = frame.child("svg:desc").child_value();
	if (alt[0] == '\0')
		alt = frame.child("svg:title").child_value();
	chart->SetAltText(alt);
	fPendingImages.push_back(chart);
	return true;
}


//! The blocks of a table cell, read into `cell`.
void
Reader::_CellFlow(pugi::xml_node node, BFlow* cell)
{
	BFlow* flow = fFlow;
	BParagraph* paragraph = fParagraph;
	bool first = fFirstParagraph;
	int32 list = fList;
	int32 level = fListLevel;
	bool header = fListHeader;
	BImageBlock* lastImage = fLastImage;

	fFlow = cell;
	cell->MakeEmpty();
	fFirstParagraph = false;
	fParagraph = NULL;
	fList = 0;
	fListLevel = -1;
	fListHeader = false;
	fLastImage = NULL;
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
	fList = list;
	fListLevel = level;
	fListHeader = header;
	fLastImage = lastImage;
}


namespace {

struct CellNode {
	pugi::xml_node	node;
	bool			covered;
};

struct BorderInfo {
	bool			top;
	bool			bottom;
	bool			left;
	bool			right;
	std::string		spec;
};

}


static bool
border_side(pugi::xml_node properties, const char* side, std::string* spec)
{
	const char* value = properties.attribute(side).value();
	if (value[0] == '\0')
		value = properties.attribute("fo:border").value();
	if (value[0] == '\0' || strcmp(value, "none") == 0
		|| strncmp(value, "0pt", 3) == 0 || strncmp(value, "0cm", 3) == 0
		|| strncmp(value, "0in", 3) == 0)
		return false;
	if (spec->empty())
		*spec = value;
	return true;
}


void
Reader::_Table(pugi::xml_node node)
{
	// ODF keeps the master page on the table's style. Writan used to write
	// it on the table element; that still counts.
	const char* masterName = "";
	const char* styleName = node.attribute("table:style-name").value();
	if (styleName[0] != '\0') {
		std::map<std::string, pugi::xml_node>::const_iterator styleNode
			= fStyleNodes.find(styleName);
		if (styleNode != fStyleNodes.end())
			masterName = styleNode->second.attribute(
				"style:master-page-name").value();
	}
	if (masterName[0] == '\0')
		masterName = node.attribute("style:master-page-name").value();
	if (masterName[0] != '\0' && fSection != NULL && fFlow != NULL
		&& fFlow == fSection->Flow(B_BODY_FLOW)) {
		// A table that starts a section carries the master page. The same
		// rule as a paragraph: the first one sets this section, a later
		// one starts the next.
		if (!(fFlow->CountBlocks() == 1 && fFirstParagraph)
			&& fDocument.CountSections() >= kMaxSections) {
			// The rest goes on in the last section.
			_Lose("sections");
		} else if (!(fFlow->CountBlocks() == 1 && fFirstParagraph)) {
			BSection* section = new(std::nothrow) BSection(
				_PageLayout(masterName));
			BParagraph* first = new(std::nothrow) BParagraph(
				fBaseText.attributes);
			if (section == NULL || first == NULL
				|| section->AddBlock(first) != B_OK) {
				delete section;
				delete first;
				throw (status_t)B_NO_MEMORY;
			}
			fDocument.AddSection(section);
			fSection = section;
			fSectionMasters.push_back(masterName);
			fFlow = section->Flow(B_BODY_FLOW);
			fParagraph = first;
			fFirstParagraph = true;
		} else if (fDocument.CountSections() == 1) {
			fSection->SetPageSetup(_PageLayout(masterName));
			if (!fSectionMasters.empty())
				fSectionMasters[0] = masterName;
		}
	}
	static const int32 kMaxColumns = kMaxTableColumns;
	static const int32 kMaxRows = kMaxTableRows;
	std::vector<float> widths;
	std::vector<std::vector<CellNode> > rows;
	int32 headerRows = 0;

	struct Collect {
		Reader*								reader;
		std::vector<float>*					widths;
		std::vector<std::vector<CellNode> >* rows;
		std::vector<pugi::xml_node>*		rowNodes;
		bool								lost;

		void Columns(pugi::xml_node container, int32 depth)
		{
			if (depth > kMaxDepth) {
				reader->fTooDeep = true;
				return;
			}
			for (pugi::xml_node child = container.first_child(); child;
					child = child.next_sibling()) {
				const char* name = child.name();
				if (strcmp(name, "table:table-columns") == 0
					|| strcmp(name, "table:table-header-columns") == 0
					|| strcmp(name, "table:table-column-group") == 0) {
					Columns(child, depth + 1);
					continue;
				}
				if (strcmp(name, "table:table-column") != 0)
					continue;
				float width = 0;
				std::map<std::string, pugi::xml_node>::iterator found
					= reader->fStyleNodes.find(
						child.attribute("table:style-name").value());
				if (found != reader->fStyleNodes.end()) {
					width = parse_length(found->second
						.child("style:table-column-properties")
						.attribute("style:column-width").value(), 0);
				}
				int32 repeat = child.attribute(
					"table:number-columns-repeated").as_int(1);
				for (int32 i = 0; i < std::max<int32>(1, repeat)
						&& static_cast<int32>(widths->size()) < kMaxColumns; i++)
					widths->push_back(width);
			}
		}

		void Row(pugi::xml_node row)
		{
			std::vector<CellNode> cells;
			for (pugi::xml_node child = row.first_child(); child;
					child = child.next_sibling()) {
				bool covered = strcmp(child.name(),
					"table:covered-table-cell") == 0;
				if (!covered && strcmp(child.name(), "table:table-cell") != 0)
					continue;
				int32 repeat = child.attribute(
					"table:number-columns-repeated").as_int(1);
				int32 i = 0;
				for (; i < std::max<int32>(1, repeat)
						&& static_cast<int32>(cells.size()) < kMaxColumns; i++) {
					CellNode cell;
					cell.node = child;
					cell.covered = covered;
					cells.push_back(cell);
				}
				if (i < std::max<int32>(1, repeat) && has_content(child))
					lost = true;
			}
			int32 repeat = row.attribute("table:number-rows-repeated")
				.as_int(1);
			repeat = std::max<int32>(1, repeat);
			int32 i = 0;
			for (; i < repeat && static_cast<int32>(rows->size()) < kMaxRows;
					i++) {
				int64 cellsAfter = static_cast<int64>(rows->size() + 1)
					* std::max<int64>(1, (int64)cells.size());
				if (cellsAfter > kMaxTableCells)
					break;
				rows->push_back(cells);
				rowNodes->push_back(row);
			}
			if (i < repeat && has_content(row))
				lost = true;
		}

		void Rows(pugi::xml_node container, int32 depth)
		{
			if (depth > kMaxDepth) {
				reader->fTooDeep = true;
				return;
			}
			for (pugi::xml_node child = container.first_child(); child;
					child = child.next_sibling()) {
				const char* name = child.name();
				if (strcmp(name, "table:table-row") == 0)
					Row(child);
				else if (strcmp(name, "table:table-rows") == 0
					|| strcmp(name, "table:table-row-group") == 0)
					Rows(child, depth + 1);
			}
		}
	};
	std::vector<pugi::xml_node> rowNodes;
	Collect collect = { this, &widths, &rows, &rowNodes, false };
	collect.Columns(node, 0);
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		const char* name = child.name();
		if (strcmp(name, "table:table-header-rows") == 0) {
			size_t before = rows.size();
			collect.Rows(child, 1);
			headerRows += static_cast<int32>(rows.size() - before);
		} else if (strcmp(name, "table:table-row") == 0)
			collect.Row(child);
		else if (strcmp(name, "table:table-rows") == 0
			|| strcmp(name, "table:table-row-group") == 0)
			collect.Rows(child, 1);
	}
	if (collect.lost)
		_Lose("table rows");
	if (rows.empty())
		return;
	int32 columns = static_cast<int32>(widths.size());
	for (size_t r = 0; r < rows.size(); r++)
		columns = std::max(columns, static_cast<int32>(rows[r].size()));
	columns = std::min(std::max<int32>(columns, 1), kMaxColumns);

	// Columns without a width share what the table has left.
	float tableWidth = 0;
	std::map<std::string, pugi::xml_node>::iterator tableStyle
		= fStyleNodes.find(node.attribute("table:style-name").value());
	if (tableStyle != fStyleNodes.end()) {
		tableWidth = parse_length(tableStyle->second
			.child("style:table-properties").attribute("style:width")
			.value(), 0);
	}
	if (tableWidth <= 0) {
		tableWidth = std::max(72.0f, fPage.width - fPage.left_margin
			- fPage.right_margin);
	}
	widths.resize(columns, 0);
	float known = 0;
	int32 unknown = 0;
	for (int32 c = 0; c < columns; c++) {
		if (widths[c] > 0)
			known += widths[c];
		else
			unknown++;
	}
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
		// Review 2.5: the heading rows are rows of the table.
		headerRows = std::min(headerRows, keep);
	}
	if (!table_fits(static_cast<int32>(rows.size()), columns))
		return;
	std::unique_ptr<BTable> table(new(std::nothrow) BTable(static_cast<int32>(rows.size()),
		columns, tableWidth, fBaseText.attributes));
	if (!table || table->InitCheck() != B_OK)
		throw (status_t)B_NO_MEMORY;
	for (int32 c = 0; c < columns; c++)
		table->SetColumnWidth(c, widths[c]);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
	// craft-libs crates/odf/src/text/styles.rs (table-row-properties): a
	// row's height, exact or at least, and a row kept on one page. The kit
	// holds a least height, as Word's "at least".
	for (size_t r = 0; r < rows.size() && r < rowNodes.size(); r++) {
		std::map<std::string, pugi::xml_node>::iterator found
			= fStyleNodes.find(rowNodes[r].attribute("table:style-name")
				.value());
		if (found == fStyleNodes.end())
			continue;
		pugi::xml_node properties
			= found->second.child("style:table-row-properties");
		float height = parse_length(
			properties.attribute("style:row-height").value(), 0);
		if (height <= 0) {
			height = parse_length(
				properties.attribute("style:min-row-height").value(), 0);
		}
		if (height > 0 && height < 5000)
			table->SetRowHeight(static_cast<int32>(r), height);
		if (strcmp(properties.attribute("fo:keep-together").value(),
				"always") == 0)
			table->SetRowMayBreak(static_cast<int32>(r), false);
	}
// SPDX-SnippetEnd

	// The cells, and what their styles say about the whole table.
	int32 cellCount = 0;
	int32 allSides = 0;
	int32 bottomSide = 0;
	std::string borderSpec;
	std::vector<std::vector<rgb_color> > backgrounds(rows.size(),
		std::vector<rgb_color>(columns, make_color(0, 0, 0, 0)));
	for (size_t r = 0; r < rows.size(); r++) {
		for (int32 c = 0; c < columns && c < static_cast<int32>(rows[r].size()); c++) {
			const CellNode& cell = rows[r][c];
			if (cell.covered)
				continue;
			table_cell_format format;
			default_table_cell_format(&format);
			format.column_span = cell.node.attribute(
				"table:number-columns-spanned").as_int(1);
			format.row_span = cell.node.attribute(
				"table:number-rows-spanned").as_int(1);
			std::map<std::string, pugi::xml_node>::iterator found
				= fStyleNodes.find(
					cell.node.attribute("table:style-name").value());
			if (found != fStyleNodes.end()) {
				pugi::xml_node properties
					= found->second.child("style:table-cell-properties");
				rgb_color background;
				if (parse_color(properties.attribute("fo:background-color")
						.value(), &background))
					backgrounds[r][c] = background;
				const char* vertical
					= properties.attribute("style:vertical-align").value();
				if (strcmp(vertical, "middle") == 0)
					format.vertical_alignment = B_CELL_ALIGN_MIDDLE;
				else if (strcmp(vertical, "bottom") == 0)
					format.vertical_alignment = B_CELL_ALIGN_BOTTOM;
				BorderInfo border;
				border.top = border_side(properties, "fo:border-top",
					&borderSpec);
				border.bottom = border_side(properties, "fo:border-bottom",
					&borderSpec);
				border.left = border_side(properties, "fo:border-left",
					&borderSpec);
				border.right = border_side(properties, "fo:border-right",
					&borderSpec);
				if (border.top && border.bottom && border.left
					&& border.right)
					allSides++;
				if (border.bottom)
					bottomSide++;
			}
			cellCount++;
			table->SetCellFormat(static_cast<int32>(r), c, format);
			_CellFlow(cell.node, table->CellAt(static_cast<int32>(r), c));
		}
	}

	table_format format = table->Format();
	format.header_rows = headerRows;
	if (cellCount > 0 && allSides * 2 >= cellCount)
		format.borders = B_TABLE_ALL_BORDERS;
	else if (bottomSide > 0)
		format.borders = B_TABLE_ROW_BORDERS;
	else
		format.borders = B_TABLE_NO_BORDERS;
	if (!borderSpec.empty()) {
		// "0.5pt solid #999999"
		format.border_width = parse_length(borderSpec.c_str(), 0.5f);
		size_t hash = borderSpec.find('#');
		if (hash != std::string::npos)
			parse_color(borderSpec.substr(hash, 7).c_str(),
				&format.border_color);
	}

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
	bool headerSame = headerRows > 0 && backgrounds[0][0].alpha != 0;
	for (int32 r = 0; r < headerRows && headerSame; r++) {
		for (int32 c = 0; c < columns && headerSame; c++)
			headerSame = Same::Color(backgrounds[r][c], backgrounds[0][0]);
	}
	if (headerSame)
		format.header_color = backgrounds[0][0];
	int32 bodyRows = static_cast<int32>(rows.size()) - headerRows;
	bool banded = bodyRows >= 2
		&& backgrounds[headerRows + 1][0].alpha != 0;
	rgb_color band = banded ? backgrounds[headerRows + 1][0] : none;
	for (int32 r = headerRows; r < static_cast<int32>(rows.size()) && banded; r++) {
		bool odd = (r - headerRows) % 2 == 1;
		for (int32 c = 0; c < columns && banded; c++)
			banded = Same::Color(backgrounds[r][c], odd ? band : none);
	}
	if (banded) {
		format.flags |= B_TABLE_BANDED;
		format.band_color = band;
	}
	table->SetFormat(format);
	for (int32 r = 0; r < static_cast<int32>(rows.size()); r++) {
		for (int32 c = 0; c < columns; c++) {
			if (backgrounds[r][c].alpha == 0
				|| (r < headerRows && headerSame) || (r >= headerRows
					&& banded))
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
		if (strcmp(name, "text:p") == 0 || strcmp(name, "text:h") == 0)
			_Paragraph(child);
		else if (strcmp(name, "text:list") == 0) {
			// A list at the top starts a document list, or goes on with
			// the last one of its style. A list in a list is the next
			// level; with a list style of its own it is a list of its own
			// at that level.
			int32 outer = fList;
			std::string outerStyle = fListStyle;
			std::string style = child.attribute("text:style-name").value();
			if (fListLevel < 0 || (!style.empty() && style != fListStyle)) {
				std::map<std::string, int32>::iterator last
					= fLastList.find(style);
				if (last != fLastList.end() && strcmp(child.attribute(
						"text:continue-numbering").value(), "true") == 0)
					fList = last->second;
				else
					fList = _CreateList(style);
				fLastList[style] = fList;
				fListStyle = style;
			}
			fListLevel++;
			_Body(child);
			fListLevel--;
			fList = outer;
			fListStyle = outerStyle;
		} else if (strcmp(name, "text:list-header") == 0) {
			// Paragraphs in a list without a label.
			bool outer = fListHeader;
			fListHeader = true;
			_Body(child);
			fListHeader = outer;
		} else if (strcmp(name, "table:table") == 0)
			_Table(child);
		else if (strcmp(name, "text:table-of-content") == 0) {
			if (fFlow != NULL && fSection != NULL
				&& fFlow == fSection->Flow(B_BODY_FLOW))
				_Contents(child);
		}
		else if (strcmp(name, "text:list-item") == 0
			|| strcmp(name, "text:section") == 0) {
			_Body(child);
		}
	}
	fDepth--;
}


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


//! "2026-12-04T10:20:00" as a time; 0 when it is not one.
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


//! The text of the paragraphs in `node`, one per line.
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
paragraph_text(pugi::xml_node node)
{
	std::string text;
	bool first = true;
	std::vector<pugi::xml_node> paragraphs;
	for_each_descendant(node, [&](pugi::xml_node inner) {
		if (strcmp(inner.name(), "text:p") == 0)
			paragraphs.push_back(inner);
		return true;
	});
	for (size_t i = 0; i < paragraphs.size(); i++) {
		if (!first)
			text += "\n";
		first = false;
		pugi::xml_node p = paragraphs[i];
		for (pugi::xml_node piece = p.first_child(); piece;
				piece = piece.next_sibling()) {
			if (piece.type() == pugi::node_pcdata)
				text += piece.value();
			else if (strcmp(piece.name(), "text:s") == 0) {
				// Review 2.4: as many spaces as a paragraph takes.
				text.append(std::max<int32>(1, clamp_count(
					piece.attribute("text:c").as_int(1), kMaxSpaceRun)), ' ');
			} else if (strcmp(piece.name(), "text:tab") == 0)
				text += "\t";
			else if (strcmp(piece.name(), "text:line-break") == 0)
				text += "\n";
			else
				text += piece.text().get();
			if (text.size() > (size_t)kMaxParagraphChars) {
				text.resize(utf8_prefix(text.c_str(), kMaxParagraphChars + 1,
					kMaxParagraphChars));
				return text;
			}
		}
	}
	return text;
}


// #pragma mark - kept as read


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/odf/src/text/kept.rs (defs: the automatic styles kept
// markup names) and crates/wordmodel/src/kept.rs: what the package and the
// text hold that Writan does not read goes back as it was when the document
// is saved as OpenDocument again.

void
Reader::_ReadManifest()
{
	pugi::xml_document xml;
	if (fZip == NULL || !_Load(fZip, "META-INF/manifest.xml", xml))
		return;
	for (pugi::xml_node entry = xml.document_element()
				.child("manifest:file-entry"); entry;
			entry = entry.next_sibling("manifest:file-entry")) {
		const char* path = entry.attribute("manifest:full-path").value();
		const char* type = entry.attribute("manifest:media-type").value();
		if (path[0] != '\0' && strpbrk(type, "\t\r\n") == NULL)
			fManifest[path] = type;
	}
}


void
Reader::_ReadAutomatic(pugi::xml_node container)
{
	for (pugi::xml_node node = container.first_child(); node;
			node = node.next_sibling()) {
		const char* name = node.attribute("style:name").value();
		if (name[0] != '\0' && fAutomaticNodes.count(name) == 0)
			fAutomaticNodes[name] = node;
	}
}


//! One entry of the package as it is, with its media type; a folder only
//! has its manifest line.
bool
Reader::_KeepEntry(const std::string& path)
{
	if (fKeptEntries.count(path) != 0)
		return true;
	if (path.empty() || path[0] == '/' || path.find("..") != std::string::npos
		|| strpbrk(path.c_str(), "\t\r\n") != NULL || fZip == NULL)
		return false;
	std::map<std::string, std::string>::const_iterator type
		= fManifest.find(path);
	std::string mediaType = type != fManifest.end() ? type->second
		: std::string();
	status_t status;
	if (path[path.size() - 1] == '/') {
		if (type == fManifest.end())
			return false;
		status = fDocument.AddKeptPart("odt", path.c_str(),
			mediaType.c_str(), "", NULL, 0);
	} else {
		size_t size = 0;
		void* data = zip_extract(fZip, path.c_str(), &fZipBudget, false,
			&size);
		if (data == NULL)
			return false;
		status = fDocument.AddKeptPart("odt", path.c_str(),
			mediaType.c_str(), "", data, size);
		mz_free(data);
	}
	if (status != B_OK) {
		_Lose("parts");
		return false;
	}
	fKeptEntries.insert(path);
	return true;
}


//! Every entry under `folder` ("Object 1/"), and the folder.
void
Reader::_KeepTree(const std::string& folder)
{
	_KeepEntry(folder);
	mz_uint count = mz_zip_reader_get_num_files(fZip);
	for (mz_uint i = 0; i < count; i++) {
		char name[512];
		if (mz_zip_reader_get_filename(fZip, i, name, sizeof(name)) == 0
			|| mz_zip_reader_is_file_a_directory(fZip, i)
			|| strncmp(name, folder.c_str(), folder.size()) != 0)
			continue;
		_KeepEntry(name);
	}
}


/*!	The entries Writan neither reads nor writes: the settings, the
	toolbars, the RDF metadata, macros and others. Pictures and objects go
	with the element that shows them; a thumbnail and a signature would no
	longer match the text.
*/
void
Reader::_KeepUnread()
{
	if (fZip == NULL)
		return;
	static const char* kOwn[] = { "mimetype", "content.xml", "styles.xml",
		"meta.xml", NULL };
	static const char* kLeft[] = { "Pictures/", "Thumbnails/",
		"ObjectReplacements/", "Object ", "META-INF/", NULL };
	mz_uint count = mz_zip_reader_get_num_files(fZip);
	for (mz_uint i = 0; i < count; i++) {
		char name[512];
		if (mz_zip_reader_get_filename(fZip, i, name, sizeof(name)) == 0
			|| mz_zip_reader_is_file_a_directory(fZip, i))
			continue;
		bool skip = false;
		for (int32 k = 0; kOwn[k] != NULL && !skip; k++)
			skip = strcmp(name, kOwn[k]) == 0;
		for (int32 k = 0; kLeft[k] != NULL && !skip; k++)
			skip = strncmp(name, kLeft[k], strlen(kLeft[k])) == 0;
		if (!skip)
			_KeepEntry(name);
	}
	// The manifest lines of the folders they are in.
	for (std::map<std::string, std::string>::const_iterator i
			= fManifest.begin(); i != fManifest.end(); i++) {
		const std::string& folder = i->first;
		if (folder.size() < 2 || folder[folder.size() - 1] != '/')
			continue;
		for (std::set<std::string>::const_iterator kept
				= fKeptEntries.begin(); kept != fKeptEntries.end(); kept++) {
			if (kept->size() > folder.size()
				&& kept->compare(0, folder.size(), folder) == 0) {
				_KeepEntry(folder);
				break;
			}
		}
	}
}


static bool
ends_with(const char* text, const char* end)
{
	size_t length = strlen(text);
	size_t endLength = strlen(end);
	return length >= endLength
		&& strcmp(text + length - endLength, end) == 0;
}


//! The names of the styles `node` and what is under it name.
static void
style_names(pugi::xml_node node, std::set<std::string>& names, int32 depth)
{
	if (depth > kMaxNestingDepth)
		return;
	for (pugi::xml_attribute attribute = node.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		if (ends_with(attribute.name(), "style-name")
			|| strcmp(attribute.name(), "style:list-style-name") == 0)
			names.insert(attribute.value());
	}
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_element)
			style_names(child, names, depth + 1);
	}
}


struct KeptWriter : pugi::xml_writer {
	std::string	text;

	virtual void write(const void* data, size_t size)
	{
		text.append(reinterpret_cast<const char*>(data), size);
	}
};


/*!	`node` as read, with the namespaces of its file and the automatic
	styles it names (in r5:styles); the ID of the kept piece, or 0.
*/
int32
Reader::_KeepMarkup(pugi::xml_node node, const char* text, uint32 flags)
{
	pugi::xml_document kept;
	pugi::xml_node root = kept.append_child("r5:kept");
	pugi::xml_node source = node.root().first_child();
	while (source && source.type() != pugi::node_element)
		source = source.next_sibling();
	for (pugi::xml_attribute attribute = source.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		if (strncmp(attribute.name(), "xmlns", 5) == 0)
			root.append_copy(attribute);
	}
	root.append_copy(node);

	// The automatic styles it names, and those they name in turn.
	std::set<std::string> names;
	std::set<std::string> copied;
	style_names(node, names, 0);
	pugi::xml_node styles;
	while (!names.empty()) {
		std::string name = *names.begin();
		names.erase(names.begin());
		std::map<std::string, pugi::xml_node>::const_iterator found
			= fAutomaticNodes.find(name);
		if (found == fAutomaticNodes.end() || copied.count(name) != 0)
			continue;
		copied.insert(name);
		if (!styles)
			styles = root.append_child("r5:styles");
		styles.append_copy(found->second);
		std::set<std::string> more;
		style_names(found->second, more, 0);
		for (std::set<std::string>::const_iterator i = more.begin();
				i != more.end(); i++) {
			if (copied.count(*i) == 0)
				names.insert(*i);
		}
	}

	// The package entries it shows.
	// SPDX-SnippetEnd
	std::vector<std::string> links;
	if (pugi::xml_attribute own = node.attribute("xlink:href"))
		links.push_back(own.value());
	for_each_descendant(node, [&](pugi::xml_node inner) {
		if (pugi::xml_attribute link = inner.attribute("xlink:href"))
			links.push_back(link.value());
		return true;
	});
	for (size_t i = 0; i < links.size(); i++) {
		std::string path = links[i];
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
	// SPDX-License-Identifier: MIT
	// craft-libs crates/odf/src/text/kept.rs (continued).
		if (path.compare(0, 2, "./") == 0)
			path.erase(0, 2);
		if (path.empty() || path.find(':') != std::string::npos
			|| path[0] == '#')
			continue;
		if (path[path.size() - 1] == '/')
			path.erase(path.size() - 1);
		if (!_KeepEntry(path))
			_KeepTree(path + "/");
	}

	KeptWriter writer;
	root.print(writer, "", pugi::format_raw, pugi::encoding_utf8);
	int32 id = fDocument.AddKept(text, flags);
	if (id == 0)
		return 0;
	if (fDocument.SetKeptMarkup(id, "odt", writer.text.c_str(), "") != B_OK) {
		fDocument.RemoveKept(id);
		return 0;
	}
	return id;
}


void
Reader::_AppendKept(int32 id, const TextProperties& text)
{
	TextProperties mark = text;
	mark.attributes.field = B_FIELD_KEPT;
	mark.attributes.field_target = id;
	mark.attributes.field_form = 0;
	_Append("\xef\xbf\xbc", mark);
	fLastWasSpace = false;
}


//! The local name of an element: "math" of "math:math" and of "math".
static const char*
local_name(pugi::xml_node node)
{
	const char* colon = strchr(node.name(), ':');
	return colon != NULL ? colon + 1 : node.name();
}


//! The text of a formula: its StarMath annotation, else its MathML text.
static void
formula_text(pugi::xml_node node, std::string& text, int32 depth)
{
	if (depth > kMaxNestingDepth)
		return;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_pcdata)
			text += child.value();
		else if (child.type() == pugi::node_element
			&& strcmp(local_name(child), "annotation") != 0)
			formula_text(child, text, depth + 1);
	}
}


//! A formula (an embedded MathML object) in a frame. Round 8: a
//! B_FIELD_EQUATION run; one the kit cannot read is kept, shown as its
//! text.
bool
Reader::_KeepEquation(pugi::xml_node frame, const TextProperties& text)
{
	pugi::xml_node object = frame.child("draw:object");
	if (!object || fZip == NULL)
		return false;
	std::string path = object.attribute("xlink:href").value();
	if (path.compare(0, 2, "./") == 0)
		path.erase(0, 2);
	if (!path.empty() && path[path.size() - 1] == '/')
		path.erase(path.size() - 1);
	if (path.empty() || path[0] == '/' || path.find("..") != std::string::npos)
		return false;
	pugi::xml_document xml;
	if (!_Load(fZip, (path + "/content.xml").c_str(), xml))
		return false;
	pugi::xml_node math = xml.document_element();
	if (strcmp(local_name(math), "math") != 0)
		return false;
	{
		KeptWriter source;
		math.print(source, "", pugi::format_raw, pugi::encoding_utf8);
		BEquation equation;
		int32 id = 0;
		if (equation.SetTo(source.text.c_str(), B_EQUATION_MATHML) == B_OK
			&& !equation.IsEmpty()) {
			// Check of round 8, N11: a table or nesting past the limits.
			if (equation.WasCut())
				_Lose("equation parts");
			id = fDocument.AddEquation(equation);
		}
		if (id != 0) {
			TextProperties mark = text;
			mark.attributes.field = B_FIELD_EQUATION;
			mark.attributes.field_target = id;
			mark.attributes.field_form = 0;
			_Append("\xef\xbf\xbc", mark);
			fLastWasSpace = false;
			return true;
		}
	}
	std::string shown;
	pugi::xml_node semantics = math.first_element_by_path(
		strchr(math.name(), ':') != NULL ? "math:semantics" : "semantics");
	for (pugi::xml_node child = semantics.first_child(); child;
			child = child.next_sibling()) {
		if (strcmp(local_name(child), "annotation") == 0)
			shown = child.child_value();
	}
	if (shown.empty())
		formula_text(math, shown, 0);
	int32 id = _KeepMarkup(frame, shown.c_str(), B_KEPT_EQUATION);
	if (id == 0) {
		_Lose("equations");
		return false;
	}
	_AppendKept(id, text);
	return true;
}


//! A field Writan does not read (ODF 1.3 part 3, 7.3 to 7.9): kept as read,
//! showing its text. A text input and a list are a form's.
bool
Reader::_KeepField(pugi::xml_node node, const TextProperties& text)
{
	static const char* kFields[] = { "text:sequence", "text:sequence-ref",
		"text:variable-get", "text:variable-set", "text:variable-input",
		"text:user-field-get", "text:user-field-input", "text:user-defined",
		"text:expression", "text:chapter", "text:subject", "text:keywords",
		"text:description", "text:initial-creator", "text:creation-date",
		"text:creation-time", "text:editing-cycles", "text:editing-duration",
		"text:print-date", "text:print-time", "text:printed-by",
		"text:modification-date", "text:modification-time", "text:creator",
		"text:author-initials", "text:sender-firstname",
		"text:sender-lastname", "text:sender-initials", "text:sender-title",
		"text:sender-position", "text:sender-email", "text:sender-company",
		"text:conditional-text", "text:hidden-text", "text:placeholder",
		"text:database-display", "text:database-name",
		"text:database-row-number", "text:reference-ref", "text:note-ref",
		"text:bibliography-mark", "text:table-formula", "text:word-count",
		"text:character-count", "text:paragraph-count",
		"text:page-count-range", "text:table-count", "text:image-count",
		"text:object-count", "text:page-variable-get",
		"text:page-variable-set", "text:page-continuation",
		"text:template-name", "text:sheet-name", "text:dde-connection",
		"text:measure", "text:execute-macro", "text:script", NULL };
	static const char* kForms[] = { "text:text-input", "text:drop-down",
		NULL };
	const char* name = node.name();
	uint32 flags = 0;
	for (int32 i = 0; kFields[i] != NULL && flags == 0; i++) {
		if (strcmp(name, kFields[i]) == 0)
			flags = B_KEPT_FIELD;
	}
	for (int32 i = 0; kForms[i] != NULL && flags == 0; i++) {
		if (strcmp(name, kForms[i]) == 0)
			flags = B_KEPT_FORM;
	}
	if (flags == 0)
		return false;
	std::string shown;
	formula_text(node, shown, 0);
	int32 id = _KeepMarkup(node, shown.c_str(), flags);
	if (id == 0)
		return false;
	_AppendKept(id, text);
	return true;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/odf/src/text/body/drawing.rs (start_shape,
// take_watermark) and crates/odf/src/text/frames.rs (watermark_look):
// LibreOffice's and Word's watermark is a fontwork shape named
// PowerPlusWaterMarkObject in the header; its text, font, fill, size and
// turn are the document's watermark.
bool
Reader::_Watermark(pugi::xml_node shape)
{
	if (strncmp(shape.attribute("draw:name").value(),
			"PowerPlusWaterMarkObject", 24) != 0)
		return false;
	std::string text = paragraph_text(shape);
	size_t first = text.find_first_not_of(" \t\n");
	if (first == std::string::npos)
		return false;
	text = text.substr(first, text.find_last_not_of(" \t\n") - first + 1);

	watermark_format format;
	default_watermark_format(&format);
	pugi::xml_node span = shape.child("text:p").child("text:span");
	if (span) {
		TextProperties look;
		look.mask = 0;
		_Resolve(span.attribute("text:style-name").value(), &look, NULL);
		if ((look.mask & B_CHARACTER_FAMILY) != 0) {
			strlcpy(format.family, look.attributes.family,
				sizeof(format.family));
		}
	}
	pugi::xml_node properties = _GraphicProperties(shape);
	rgb_color fill;
	if (parse_color(properties.attribute("draw:fill-color").value(), &fill))
		format.color = fill;
	const char* opacity = properties.attribute("draw:opacity").value();
	format.color.alpha = opacity[0] != '\0' && atof(opacity) < 100
		? 128 : 255;
	format.width = std::min(4000.0f,
		parse_length(shape.attribute("svg:width").value(), 0));
	format.height = std::min(4000.0f,
		parse_length(shape.attribute("svg:height").value(), 0));
	const char* transform = shape.attribute("draw:transform").value();
	const char* rotate = strstr(transform, "rotate");
	float angle = 0;
	if (rotate != NULL) {
		rotate = strchr(rotate, '(');
		if (rotate != NULL)
			angle = fmodf(fabsf(atof(rotate + 1)), 2 * static_cast<float>(M_PI));
	}
	format.flags = angle > 0.02f && angle < 2 * static_cast<float>(M_PI) - 0.02f
		? B_WATERMARK_DIAGONAL : 0;
	fDocument.SetWatermark(text.c_str(), &format);
	return true;
}
// SPDX-SnippetEnd


void
Reader::_ReadChanges(pugi::xml_node changes)
{
	if (!changes)
		return;
	fDocument.SetTrackChanges(strcmp(changes.attribute(
		"text:track-changes").value(), "false") != 0);
	for (pugi::xml_node region = changes.child("text:changed-region");
			region; region = region.next_sibling("text:changed-region")) {
		const char* id = region.attribute("text:id").value();
		if (id[0] == '\0')
			id = region.attribute("xml:id").value();
		if (id[0] != '\0')
			fRegions[id] = region;
	}
}


//! The change of a region, made when it is first used.
int32
Reader::_RegionChange(const char* id)
{
	std::map<std::string, int32>::iterator found = fRegionChanges.find(id);
	if (found != fRegionChanges.end())
		return found->second;
	std::map<std::string, pugi::xml_node>::iterator region
		= fRegions.find(id);
	if (region == fRegions.end())
		return 0;
	uint32 what = 0;
	pugi::xml_node kind;
	if ((kind = region->second.child("text:insertion")))
		what = B_CHANGE_INSERT;
	else if ((kind = region->second.child("text:deletion")))
		what = B_CHANGE_DELETE;
	else if ((kind = region->second.child("text:format-change")))
		what = B_CHANGE_FORMAT;
	else
		return 0;
	pugi::xml_node info = kind.child("office:change-info");
	int32 change = fDocument.AddChange(what,
		info.child_value("dc:creator"),
		parse_time(info.child_value("dc:date")));
	fRegionChanges[id] = change;
	return change;
}


/*!	A comment; LibreOffice marks a reply with loext:parent-name and a
	resolved comment with loext:resolved.
*/
void
Reader::_Annotation(pugi::xml_node node, const TextProperties& text)
{
	int32 parent = 0;
	const char* parentName = node.attribute("loext:parent-name").value();
	if (parentName[0] != '\0') {
		std::map<std::string, int32>::iterator found
			= fAnnotations.find(parentName);
		if (found != fAnnotations.end())
			parent = found->second;
	}
	int32 id = fDocument.AddComment(node.child_value("dc:creator"),
		parse_time(node.child_value("dc:date")),
		paragraph_text(node).c_str(), parent);
	if (id == 0)
		return;
	if (strcmp(node.attribute("loext:resolved").value(), "true") == 0)
		fDocument.SetCommentResolved(id, true);
	const char* name = node.attribute("office:name").value();
	if (name[0] != '\0')
		fAnnotations[name] = id;
	if (parent != 0)
		return;
	_CommentMark(id, text, true);
	// Without a name there is no end: a comment at one place.
	if (name[0] == '\0')
		_CommentMark(id, text, false);
}


void
Reader::_CommentMark(int32 id, const TextProperties& text, bool start)
{
	TextProperties mark = text;
	mark.attributes.field = start ? B_FIELD_COMMENT_START
		: B_FIELD_COMMENT_END;
	mark.attributes.field_target = id;
	mark.attributes.field_form = 0;
	mark.attributes.link = 0;
	mark.attributes.change = 0;
	if (fParagraph != NULL) {
		// Not part of a change that is open.
		fParagraph->InsertText(fParagraph->Length(), "\xef\xbf\xbc", 3,
			mark.attributes);
	}
}


status_t
Reader::Read(const void* data, size_t size)
{
	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	if (!mz_zip_reader_init_mem(&zip, data, size, 0))
		return B_NO_TRANSLATOR;

	pugi::xml_document content;
	pugi::xml_document styles;
	pugi::xml_document meta;
	fZipBudget.SetMainPart("content.xml");
	bool hasContent = _Load(&zip, "content.xml", content);
	bool hasStyles = _Load(&zip, "styles.xml", styles);
	bool hasMeta = _Load(&zip, "meta.xml", meta);
	if (!hasContent) {
		mz_zip_reader_end(&zip);
		return B_NO_TRANSLATOR;
	}
	// Open while the body is read, for its pictures.
	fZip = &zip;
	struct CloseZip {
		mz_zip_archive*	zip;
		~CloseZip() { mz_zip_reader_end(zip); }
	} closeZip = { &zip };

	pugi::xml_node contentRoot = content.child("office:document-content");
	pugi::xml_node stylesRoot = styles.child("office:document-styles");
	_ReadManifest();
	_ReadAutomatic(contentRoot.child("office:automatic-styles"));
	_ReadAutomatic(stylesRoot.child("office:automatic-styles"));
	if (hasStyles) {
		_ReadFonts(stylesRoot.child("office:font-face-decls"));
		_ReadStyles(stylesRoot.child("office:styles"), fStyles, true);
		_ReadStyles(stylesRoot.child("office:automatic-styles"), fStyles,
			false);
		_ReadPage(stylesRoot, stylesRoot.child("office:automatic-styles"));
	}
	_ReadFonts(contentRoot.child("office:font-face-decls"));
	_ReadStyles(contentRoot.child("office:automatic-styles"), fStyles, false);
	// Hyphenation of the whole document: the default paragraph's, else the
	// Standard style's.
	int32 hyphenate = fDefaultParagraph.hyphenate;
	StyleMap::iterator standard = fStyles.find("Standard");
	if (standard != fStyles.end() && standard->second.hyphenate >= 0)
		hyphenate = standard->second.hyphenate;
	fDocument.SetHyphenation(hyphenate == 1);
	_CreateStyles();
	if (hasMeta) {
		_ReadMeta(meta.child("office:document-meta").child("office:meta"));
	}

	// The default paragraph style sets the document's default text.
	TextProperties defaults = fBaseText;
	defaults.Apply(fDefaultParagraph.text);
	fDocument.SetDefaultAttributes(defaults.attributes);
	fBaseText = defaults;

	while (fDocument.CountSections() > 0)
		delete fDocument.RemoveSection(0);
	fSection = new(std::nothrow) BSection(fPage);
	fParagraph = new(std::nothrow) BParagraph(fBaseText.attributes);
	if (fSection == NULL || fParagraph == NULL) {
		delete fSection;
		delete fParagraph;
		fZip = NULL;
		return B_NO_MEMORY;
	}
	if (fSection->AddBlock(fParagraph) != B_OK) {
		delete fSection;
		delete fParagraph;
		fZip = NULL;
		return B_NO_MEMORY;
	}
	fDocument.AddSection(fSection);
	fFlow = fSection->Flow(B_BODY_FLOW);
	fSectionMasters.push_back(std::string());

	try {
		_ReadChanges(contentRoot.child("office:body").child("office:text")
			.child("text:tracked-changes"));
		_Body(contentRoot.child("office:body").child("office:text"));

		// The header and footer of the first master page.
		static const struct {
			const char*	name;
			int32		flow;
			uint32		flag;
		} kParts[] = {
			{ "style:header", B_HEADER_FLOW, B_PAGE_HEADER },
			{ "style:footer", B_FOOTER_FLOW, B_PAGE_FOOTER },
			{ "style:header-first", B_HEADER_FIRST_FLOW, B_PAGE_TITLE },
			{ "style:footer-first", B_FOOTER_FIRST_FLOW, B_PAGE_TITLE },
			{ "style:header-left", B_HEADER_EVEN_FLOW, B_PAGE_EVEN },
			{ "style:footer-left", B_FOOTER_EVEN_FLOW, B_PAGE_EVEN }
		};
		// A header or footer is read once; the sections after the first
		// with the same master page get a copy.
		std::map<pugi::xml_node_struct*, BFlow> readParts;
		auto readPart = [&](pugi::xml_node part, BFlow* flow) {
			std::map<pugi::xml_node_struct*, BFlow>::const_iterator done
				= readParts.find(part.internal_object());
			if (done != readParts.end()) {
				*flow = done->second;
				return;
			}
			_Flow(part, flow);
			readParts[part.internal_object()] = *flow;
		};
		for (int32 s = 0; s < fDocument.CountSections(); s++) {
			BSection* section = fDocument.SectionAt(s);
			pugi::xml_node master = fMaster;
			if (s < static_cast<int32>(fSectionMasters.size())
				&& !fSectionMasters[s].empty())
				master = fMasters[fSectionMasters[s]];
			page_setup page = section->PageSetup();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
			// craft-libs crates/odf/src/text/import.rs (first_pages): a
			// master page whose next one is another holds the first page's
			// header and footer; the next one holds the others.
			pugi::xml_node first;
			const char* next = master.attribute("style:next-style-name")
				.value();
			if (next[0] != '\0'
				&& strcmp(next, master.attribute("style:name").value()) != 0) {
				std::map<std::string, pugi::xml_node>::const_iterator found
					= fMasters.find(next);
				if (found != fMasters.end()) {
					first = master;
					master = found->second;
				}
			}
// SPDX-SnippetEnd
			for (size_t i = 0; i < sizeof(kParts) / sizeof(kParts[0]); i++) {
				pugi::xml_node part = master.child(kParts[i].name);
				if (!part || strcmp(part.attribute("style:display").value(),
						"false") == 0)
					continue;
				page.flags |= kParts[i].flag;
				// Review 4.6: a first or even page header is a header.
				page.flags |= kParts[i].flow == B_HEADER_FLOW
					|| kParts[i].flow == B_HEADER_FIRST_FLOW
					|| kParts[i].flow == B_HEADER_EVEN_FLOW
					? B_PAGE_HEADER : B_PAGE_FOOTER;
				readPart(part, section->Flow(kParts[i].flow));
			}
			if (first) {
				page.flags |= B_PAGE_TITLE;
				static const struct {
					const char*	name;
					int32		flow;
				} kFirst[] = {
					{ "style:header", B_HEADER_FIRST_FLOW },
					{ "style:footer", B_FOOTER_FIRST_FLOW }
				};
				for (size_t i = 0; i < sizeof(kFirst) / sizeof(kFirst[0]);
						i++) {
					pugi::xml_node part = first.child(kFirst[i].name);
					if (!part || strcmp(part.attribute("style:display")
							.value(), "false") == 0)
						continue;
					page.flags |= kFirst[i].flow == B_HEADER_FIRST_FLOW
						? B_PAGE_HEADER : B_PAGE_FOOTER;
					readPart(part, section->Flow(kFirst[i].flow));
				}
			}
			section->SetPageSetup(page);

			// The body ends with a paragraph, also after a table or
			// picture.
			BFlow* body = section->Flow(B_BODY_FLOW);
			if (body->CountBlocks() == 0 || body->BlockAt(body->CountBlocks()
					- 1)->Kind() != B_PARAGRAPH_BLOCK) {
				BParagraph* last = new(std::nothrow) BParagraph(
					fBaseText.attributes);
				if (last == NULL || body->AddBlock(last) != B_OK) {
					delete last;
					throw (status_t)B_NO_MEMORY;
				}
			}
		}
	} catch (status_t status) {
		for (size_t i = 0; i < fPendingImages.size(); i++)
			delete fPendingImages[i];
		fPendingImages.clear();
		fZip = NULL;
		return status;
	}
	_KeepUnread();
	fZip = NULL;
	if (fTooDeep)
		return B_BAD_DATA;
	return B_OK;
}


}	// namespace


status_t
odt_to_document(const void* data, size_t size, BDocument& document)
{
	return odt_to_document(data, size, document, NULL);
}


status_t
odt_to_document(const void* data, size_t size, BDocument& document,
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
			lost->AddString("r5:lost", i->c_str());
	}
	return status;
}
