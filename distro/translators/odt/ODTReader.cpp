/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads OpenDocument text (ODF 1.3, part 3) into a Document Kit document:
 * paragraphs and headings, spans, spaces, tabs and line breaks, the text
 * and paragraph properties of automatic, named and default styles with
 * their parents, the font face declarations, the page layout of the first
 * master page, and the title, author and language. Lists and tables come in
 * later rounds; their paragraphs are read as plain paragraphs.
 */


#include "ODT.h"

#include <String.h>

#include <document/Paragraph.h>
#include <document/Section.h>

#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "miniz.h"
#include "pugixml.hpp"


using namespace BDocumentKit;


static const char* kMimeEntry = "mimetype";


bool
is_odt(const void* data, size_t size)
{
	// The local file header is 30 bytes, then the name, then the data.
	const uint8* bytes = (const uint8*)data;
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
	return memcmp(bytes + start, ODT_MIME_TYPE, mimeLength) == 0;
}


namespace {


// #pragma mark - values


static float
parse_length(const char* value, float fallback = 0)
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

	TextProperties() : attributes(), mask(0) {}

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
		mask |= other.mask;
	}
};


struct ParagraphProperties {
	paragraph_attributes	attributes;
	uint32					mask;
	float					lineHeightPoints;
		// fo:line-height as a length, made a multiple once the size is
		// known

	ParagraphProperties() : attributes(), mask(0), lineHeightPoints(0) {}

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
		mask |= other.mask;
	}
};


struct Style {
	std::string				parent;
	TextProperties			text;
	ParagraphProperties		paragraph;
};


typedef std::map<std::string, Style> StyleMap;


class Reader {
public:
								Reader(BDocument& document);

			status_t			Read(const void* data, size_t size);

private:
			bool				_Load(mz_zip_archive* zip, const char* name,
									pugi::xml_document& xml);
			void				_ReadFonts(pugi::xml_node declarations);
			void				_ReadStyles(pugi::xml_node container,
									StyleMap& styles);
			void				_ReadStyle(pugi::xml_node node, Style& style);
			void				_ReadPage(pugi::xml_node styles,
									pugi::xml_node automatic);
			void				_ReadMeta(pugi::xml_node meta);

			void				_Resolve(const std::string& name,
									TextProperties* text,
									ParagraphProperties* paragraph,
									int32 depth = 0);
			void				_Body(pugi::xml_node node);
			void				_Paragraph(pugi::xml_node node);
			void				_Inline(pugi::xml_node node,
									const TextProperties& text);
			void				_Append(const std::string& text,
									const TextProperties& properties);
			void				_AppendSpace(const TextProperties& properties,
									int32 count);

			BDocument&			fDocument;
			BSection*			fSection;
			BParagraph*			fParagraph;
			bool				fFirstParagraph;
			bool				fLastWasSpace;
			std::map<std::string, std::string> fFonts;
			StyleMap			fStyles;
				// named styles (styles.xml) and automatic styles of both
				// files; automatic names do not clash with named ones
			Style				fDefaultParagraph;
			TextProperties		fBaseText;
			page_setup			fPage;
};


Reader::Reader(BDocument& document)
	:
	fDocument(document),
	fSection(NULL),
	fParagraph(NULL),
	fFirstParagraph(true),
	fLastWasSpace(true)
{
	fBaseText.attributes = document.DefaultAttributes();
	fBaseText.mask = B_CHARACTER_ALL;
	default_page_setup(&fPage, false);
}


bool
Reader::_Load(mz_zip_archive* zip, const char* name, pugi::xml_document& xml)
{
	size_t size = 0;
	void* data = mz_zip_reader_extract_file_to_heap(zip, name, &size, 0);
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
			if (a.size > 0)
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
	}
}


void
Reader::_ReadStyles(pugi::xml_node container, StyleMap& styles)
{
	for (pugi::xml_node node = container.first_child(); node;
			node = node.next_sibling()) {
		if (strcmp(node.name(), "style:style") == 0) {
			Style style;
			_ReadStyle(node, style);
			styles[node.attribute("style:name").value()] = style;
		} else if (strcmp(node.name(), "style:default-style") == 0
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


void
Reader::_AppendSpace(const TextProperties& properties, int32 count)
{
	if (count <= 0)
		return;
	_Append(std::string(count, ' '), properties);
}


void
Reader::_Append(const std::string& text, const TextProperties& properties)
{
	if (text.empty() || fParagraph == NULL)
		return;
	fParagraph->InsertText(fParagraph->Length(), text.c_str(), text.size(),
		properties.attributes);
}


void
Reader::_Inline(pugi::xml_node node, const TextProperties& text)
{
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
			_AppendSpace(text, count < 1 ? 1 : count);
			fLastWasSpace = false;
		} else if (strcmp(name, "text:tab") == 0) {
			_Append("\t", text);
			fLastWasSpace = false;
		} else if (strcmp(name, "text:line-break") == 0) {
			_Append("\xe2\x80\xa8", text);
			fLastWasSpace = true;
		} else if (strcmp(name, "text:span") == 0) {
			TextProperties span = text;
			_Resolve(child.attribute("text:style-name").value(), &span, NULL);
			_Inline(child, span);
		} else if (strcmp(name, "text:note") == 0
			|| strcmp(name, "office:annotation") == 0
			|| strcmp(name, "text:bookmark-ref") == 0
			|| strcmp(name, "draw:frame") == 0) {
			// Notes, comments and frames come in later rounds.
		} else
			_Inline(child, text);
				// links, fields, bookmarks: their text
	}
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
		fSection->AddBlock(paragraph);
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
	if (paragraph.lineHeightPoints > 0) {
		float size = text.attributes.size > 0 ? text.attributes.size : 12.0f;
		paragraph.attributes.line_spacing
			= paragraph.lineHeightPoints / (size * 1.2f);
	}
	fParagraph->SetAttributes(paragraph.attributes);

	fLastWasSpace = true;
	_Inline(node, text);
	// The empty paragraph keeps the look its first character would have.
	if (fParagraph->Length() == 0) {
		fParagraph->SetCharacterAttributes(0, 0, text.attributes,
			B_CHARACTER_ALL);
	}
}


void
Reader::_Body(pugi::xml_node node)
{
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() != pugi::node_element)
			continue;
		const char* name = child.name();
		if (strcmp(name, "text:p") == 0 || strcmp(name, "text:h") == 0)
			_Paragraph(child);
		else if (strcmp(name, "text:list") == 0
			|| strcmp(name, "text:list-item") == 0
			|| strcmp(name, "text:list-header") == 0
			|| strcmp(name, "text:section") == 0
			|| strcmp(name, "table:table") == 0
			|| strcmp(name, "table:table-header-rows") == 0
			|| strcmp(name, "table:table-rows") == 0
			|| strcmp(name, "table:table-row") == 0
			|| strcmp(name, "table:table-cell") == 0) {
			// Lists and tables come in later rounds: their paragraphs.
			_Body(child);
		}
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
	bool hasContent = _Load(&zip, "content.xml", content);
	bool hasStyles = _Load(&zip, "styles.xml", styles);
	bool hasMeta = _Load(&zip, "meta.xml", meta);
	mz_zip_reader_end(&zip);
	if (!hasContent)
		return B_NO_TRANSLATOR;

	pugi::xml_node contentRoot = content.child("office:document-content");
	pugi::xml_node stylesRoot = styles.child("office:document-styles");
	if (hasStyles) {
		_ReadFonts(stylesRoot.child("office:font-face-decls"));
		_ReadStyles(stylesRoot.child("office:styles"), fStyles);
		_ReadStyles(stylesRoot.child("office:automatic-styles"), fStyles);
		_ReadPage(stylesRoot, stylesRoot.child("office:automatic-styles"));
	}
	_ReadFonts(contentRoot.child("office:font-face-decls"));
	_ReadStyles(contentRoot.child("office:automatic-styles"), fStyles);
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
		return B_NO_MEMORY;
	}
	fSection->AddBlock(fParagraph);
	fDocument.AddSection(fSection);

	try {
		_Body(contentRoot.child("office:body").child("office:text"));
	} catch (status_t status) {
		return status;
	}
	return B_OK;
}


}	// namespace


status_t
odt_to_document(const void* data, size_t size, BDocument& document)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Reader reader(document);
	return reader.Read(data, size);
}
