/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Writes a Document Kit document as OpenDocument text (ODF 1.3, parts 2
 * and 3): the package with "mimetype" first and stored, the manifest,
 * content.xml with an automatic style per distinct paragraph and text
 * look and a list style per list, styles.xml with the default style, the
 * document's named styles, the page layout and the header and footer, and
 * meta.xml.
 */


#include "ODT.h"

#include <String.h>

#include <document/Block.h>
#include <document/ChartBlock.h>
#include <document/ContentsBlock.h>
#include <document/Equation.h>
#include <document/DocumentLimits.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/ShapeBlock.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <algorithm>
#include <map>
#include <math.h>
#include <set>
#include <unordered_map>
#include <stdio.h>
#include <string.h>
#include <string>
#include <time.h>
#include <vector>

#include "Measure.h"
#include "ZipName.h"
#include "miniz.h"
#include "pugixml.hpp"


using namespace BDocumentKit;


namespace {


static const char* kOffice
	= "urn:oasis:names:tc:opendocument:xmlns:office:1.0";
static const char* kStyle = "urn:oasis:names:tc:opendocument:xmlns:style:1.0";
static const char* kText = "urn:oasis:names:tc:opendocument:xmlns:text:1.0";
static const char* kFo
	= "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0";
static const char* kSvg
	= "urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0";
static const char* kMeta = "urn:oasis:names:tc:opendocument:xmlns:meta:1.0";
static const char* kDc = "http://purl.org/dc/elements/1.1/";
static const char* kTable = "urn:oasis:names:tc:opendocument:xmlns:table:1.0";
static const char* kChart = "urn:oasis:names:tc:opendocument:xmlns:chart:1.0";
static const char* kChartType = "application/vnd.oasis.opendocument.chart";
static const char* kFormulaType
	= "application/vnd.oasis.opendocument.formula";
static const char* kDraw
	= "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0";
static const char* kXlink = "http://www.w3.org/1999/xlink";
static const char* kManifest
	= "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0";


static std::string
points(float value)
{
	// Review 2.18: never "nanpt" or "infpt".
	if (!isfinite(value))
		value = 0;
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.2fpt", value);
	// "12.00pt" -> "12pt"
	std::string text(buffer);
	size_t dot = text.find('.');
	if (dot != std::string::npos) {
		size_t end = text.size() - 2;
		while (end > dot + 1 && text[end - 1] == '0')
			end--;
		if (end == dot + 1)
			end = dot;
		text = text.substr(0, end) + "pt";
	}
	return text;
}


static std::string
color(const rgb_color& value)
{
	char buffer[8];
	snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", value.red, value.green,
		value.blue);
	return buffer;
}


static void
add_namespaces(pugi::xml_node root)
{
	root.append_attribute("xmlns:office") = kOffice;
	root.append_attribute("xmlns:style") = kStyle;
	root.append_attribute("xmlns:text") = kText;
	root.append_attribute("xmlns:fo") = kFo;
	root.append_attribute("xmlns:svg") = kSvg;
	root.append_attribute("xmlns:table") = kTable;
	root.append_attribute("xmlns:draw") = kDraw;
	root.append_attribute("xmlns:xlink") = kXlink;
	// Round 6: the author of a change or comment; LibreOffice's replies
	// and resolved comments.
	root.append_attribute("xmlns:dc") = kDc;
	root.append_attribute("xmlns:loext")
		= "urn:org:documentfoundation:names:experimental:office:xmlns:"
			"loext:1.0";
	root.append_attribute("office:version") = "1.3";
}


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
	// No control characters: XML 1.0 has no form of them.
	xml.save(writer, "", pugi::format_raw | pugi::format_skip_control_chars,
		pugi::encoding_utf8);
	return writer.text;
}


// LibreOffice's form of a style name: "Heading 1" is "Heading_20_1".
static std::string
encode_style_name(const char* name)
{
	std::string out;
	for (const unsigned char* c = reinterpret_cast<const unsigned char*>(name); *c != '\0';
			c++) {
		bool plain = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z')
			|| *c >= 0x80 || (!out.empty() && *c >= '0' && *c <= '9');
		if (plain)
			out += (char)*c;
		else {
			char escape[8];
			snprintf(escape, sizeof(escape), "_%x_", *c);
			out += escape;
		}
	}
	return out;
}


struct TextStyle {
	character_attributes	attributes;
	uint32					mask;
};


struct ParagraphStyle {
	paragraph_attributes	attributes;
	uint32					mask;
	std::string				master;		// a section starts: its master page
	std::vector<tab_stop>	tabs;
	bool					leader = false;	// dots before each tab stop
};


// A cell's look as an ODF cell style.
struct CellStyle {
	bool				shaded;
	rgb_color			background;
	std::string			top;			// fo:border-top, ... or "none"
	std::string			bottom;
	std::string			left;
	std::string			right;
	float				padding;
	int32				vertical;

	bool operator==(const CellStyle& other) const
	{
		return shaded == other.shaded
			&& (!shaded || (background.red == other.background.red
				&& background.green == other.background.green
				&& background.blue == other.background.blue))
			&& top == other.top && bottom == other.bottom
			&& left == other.left && right == other.right
			&& padding == other.padding && vertical == other.vertical;
	}
};


struct TableStyle {
	float				width;
	std::vector<float>	columns;
	std::string			master;
	std::vector<float>	rowHeights;		// 0: automatic
	std::vector<bool>	rowsMayBreak;
};


struct GraphicStyle {
	int32				wrap;
	// Round 7: a floating picture's place, as in its image_format.
	bool				picture;
	int32				side;
	int32				horizontal;
	int32				vertical;
	int32				alignment;
	uint32				flags;
	// Round 3b: a shape draws its line and fill; a text box frame its
	// border and background; an arrow ends in the "Arrow" marker.
	bool				shape;
	bool				frame;
	bool				arrow;
	bool				watermark;
	// Round 8: a formula, centred on the line of text.
	bool				formula;
	rgb_color			line;
	rgb_color			fill;
	float				lineWidth;

	GraphicStyle()
		:
		wrap(B_IMAGE_WRAP_INLINE),
		picture(false),
		side(B_IMAGE_SIDE_BOTH),
		horizontal(B_IMAGE_RELATIVE_PARAGRAPH),
		vertical(B_IMAGE_RELATIVE_PARAGRAPH),
		alignment(B_PARAGRAPH_ALIGN_LEFT),
		flags(0),
		shape(false),
		frame(false),
		arrow(false),
		watermark(false),
		formula(false),
		line(make_color(0, 0, 0, 0)),
		fill(make_color(0, 0, 0, 0)),
		lineWidth(0)
	{
	}
};


// The automatic styles of one file: content.xml, or styles.xml for the
// header and the footer.
struct AutomaticStyles {
	std::vector<TextStyle>		text;
	std::vector<ParagraphStyle>	paragraphs;
	std::vector<int32>			lists;
	std::vector<TableStyle>		tables;
	std::vector<CellStyle>		cells;
	std::vector<GraphicStyle>	graphics;
	// Review 5.11: the styles by a hash of some of their fields, so a
	// style is found without comparing it with all others.
	std::unordered_multimap<uint64, size_t> textIndex;
	std::unordered_multimap<uint64, size_t> paragraphIndex;
	std::unordered_multimap<uint64, size_t> cellIndex;
	std::set<int32>				listSet;
};


static uint64
hash_mix(uint64 hash, uint64 value)
{
	hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
	return hash;
}


static uint64
hash_text(uint64 hash, const char* text)
{
	for (; *text != '\0'; text++)
		hash = (hash ^ (uint8)*text) * 1099511628211ULL;
	return hash_mix(hash, 0xff);
}


// An embedded object of the package, such as a chart: "Object <n>/" with
// its content.xml.
struct EmbeddedObject {
	std::string			path;
	std::string			content;
	const char*			mimeType = kChartType;
};


// A picture of the package: Pictures/<name>.
struct Picture {
	std::string			path;
	const void*			data;
	size_t				size;
	std::string			mimeType;
};


static const char*
picture_extension(const char* mimeType)
{
	static const struct { const char* type; const char* extension; } kTypes[]
		= {
		{ "image/png", "png" },
		{ "image/jpeg", "jpg" },
		{ "image/gif", "gif" },
		{ "image/bmp", "bmp" },
		{ "image/x-bmp", "bmp" },
		{ "image/svg+xml", "svg" },
		{ "image/webp", "webp" },
		{ "image/tiff", "tif" }
	};
	for (size_t i = 0; i < sizeof(kTypes) / sizeof(kTypes[0]); i++) {
		if (strcmp(kTypes[i].type, mimeType) == 0)
			return kTypes[i].extension;
	}
	return "bin";
}


class Writer {
public:
								Writer(const BDocument& document);

			// The page numbers Writan laid out (R5_DOCUMENT_PAGES_*).
			void				SetPages(const BMessage* pages);
			status_t			Write(BPositionIO& target);

private:
			std::string			_Family(const character_attributes& a) const;
			void				_AddFamily(const std::string& family);
			std::string			_StyleName(int32 id) const;
			std::string			_TextStyle(const character_attributes& a,
									uint32 mask);
			std::string			_ParagraphStyle(
									const paragraph_attributes& a,
									uint32 mask,
									const std::string& master
										= std::string(),
									const std::vector<tab_stop>* tabs = NULL,
									bool leader = false);
			void				_Contents(pugi::xml_node parent,
									const BContentsBlock* contents);
			void				_Note(pugi::xml_node parent, int32 note);
			void				_PageLayout(pugi::xml_node automatic,
									const char* name,
									const page_setup& page);
			void				_TextProperties(pugi::xml_node style,
									const character_attributes& a,
									uint32 mask);
			void				_ParagraphProperties(pugi::xml_node style,
									const paragraph_attributes& a,
									uint32 mask);
			void				_FontFaces(pugi::xml_node faces);
			void				_Runs(pugi::xml_node paragraph,
									const BParagraph* source, bool styled);
			void				_Paragraph(pugi::xml_node parent,
									const BParagraph* paragraph);

			// Round 6: tracked changes and comments.
			std::string			_ChangeRegion(int32 change, uint32 what,
									pugi::xml_node* kind = NULL);
			void				_Annotation(pugi::xml_node parent,
									const character_attributes& a);
			void				_Flow(pugi::xml_node parent,
									const BFlow* flow);
			void				_Table(pugi::xml_node parent,
									const BTable* table);
			std::string			_CellStyle(const CellStyle& cell);
			void				_Image(pugi::xml_node parent,
									const BImageBlock* image);
			pugi::xml_node		_ObjectParagraph(pugi::xml_node parent,
									int32 alignment);
			void				_Shape(pugi::xml_node parent,
									const BShapeBlock* shape);
			void				_Formula(pugi::xml_node parent, int32 id,
									float size);
			void				_Chart(pugi::xml_node parent,
									const BChartBlock* chart);
			void				_ListStyle(pugi::xml_node automatic,
									int32 id);
			void				_AutomaticStyles(pugi::xml_node automatic);
			void				_NamedStyles(pugi::xml_node styles);

			// What Writan keeps as read, and the watermark.
			bool				_KeptMarkup(pugi::xml_node parent, int32 id);
			bool				_Taken(const std::string& path) const;
			void				_Watermark(pugi::xml_node header,
									const page_setup& page);

			std::string			_Content();
			std::string			_Styles();
			std::string			_Meta();
			std::string			_Manifest();
			// Review 4.20: the names Writan writes itself; a kept entry
			// with one of them is left out, of the package and of the
			// manifest alike.
			std::set<std::string> _OwnNames() const;

			const BDocument&	fDocument;
			AutomaticStyles		fAutomatic;
			std::string			fPrefix;
				// "" in content.xml, "M" in styles.xml
			std::map<int32, std::string> fStyleNames;
			std::set<int32>		fWrittenLists;
			std::vector<std::string> fFamilies;
			std::vector<Picture> fPictures;
			std::vector<EmbeddedObject> fObjects;
			int32				fTableCount;
			int32				fImageCount;
			int32				fShapeCount;
			std::string			fNextMaster;
				// the master page of the next paragraph: a section starts
			std::map<int32, std::string> fNoteCitations;
			int32				fNoteCounts[2];
			pugi::xml_document	fChangesXML;
				// text:tracked-changes, put first in office:text
			int32				fRegionCount;
			std::string			fPendingEnd;
			pugi::xml_node		fPendingStart;
				// an inserted paragraph end: its change ends in the next
				// paragraph
			int32				fContentsCount;
			std::set<std::string> fKeptNames;
				// the package entries kept as read
			pugi::xml_document	fKeptStyles;
				// the automatic styles kept markup names, for the file
				// being written
			int32				fWatermarkCount;
			std::map<std::pair<int32, int32>, int32> fHeadingPages;
				// section, block -> the page number shown there
			std::map<int32, int32> fBookmarkPages;
};


Writer::Writer(const BDocument& document)
	:
	fDocument(document),
	fTableCount(0),
	fImageCount(0),
	fShapeCount(0),
	fRegionCount(0),
	fWatermarkCount(0)
{
	fNoteCounts[0] = fNoteCounts[1] = 0;
	fKeptStyles.append_child("styles");
	for (int32 i = 0; i < document.CountKeptParts(); i++) {
		BString format;
		BString path;
		if (document.GetKeptPart(i, &format, &path, NULL, NULL, NULL, NULL)
				== B_OK && format == "odt")
			fKeptNames.insert(path.String());
	}
	fChangesXML.append_child("text:tracked-changes");
	fContentsCount = 0;
	fFamilies.push_back(_Family(document.DefaultAttributes()));

	// One unique encoded name per style; "Standard" stays the base style.
	std::set<std::string> used;
	used.insert("Standard");
	for (int32 i = 0; i < document.CountStyles(); i++) {
		const BStyle* style = document.StyleAt(i);
		std::string name = encode_style_name(style->Name());
		if (name.empty())
			name = "Style";
		if (used.count(name) != 0) {
			char suffix[16];
			snprintf(suffix, sizeof(suffix), "_%" B_PRId32, style->ID());
			name += suffix;
		}
		used.insert(name);
		fStyleNames[style->ID()] = name;
	}
}


std::string
Writer::_Family(const character_attributes& a) const
{
	return a.family[0] != '\0' ? a.family
		: fDocument.DefaultAttributes().family;
}


void
Writer::_AddFamily(const std::string& family)
{
	for (size_t i = 0; i < fFamilies.size(); i++) {
		if (fFamilies[i] == family)
			return;
	}
	fFamilies.push_back(family);
}


std::string
Writer::_StyleName(int32 id) const
{
	std::map<int32, std::string>::const_iterator found
		= fStyleNames.find(id);
	return found != fStyleNames.end() ? found->second : std::string();
}


std::string
Writer::_TextStyle(const character_attributes& a, uint32 mask)
{
	uint64 key = hash_text(14695981039346656037ULL, a.family);
	key = hash_mix(key, mask);
	key = hash_mix(key, a.face);
	key = hash_mix(key, (uint32)a.style);
	key = hash_mix(key, (uint32)a.field);
	key = hash_mix(key, (uint32)a.link);
	key = hash_mix(key, (uint32)a.change);
	key = hash_mix(key, a.flags);
	size_t index = fAutomatic.text.size();
	typedef std::unordered_multimap<uint64, size_t>::iterator Iterator;
	std::pair<Iterator, Iterator> range
		= fAutomatic.textIndex.equal_range(key);
	for (Iterator i = range.first; i != range.second; i++) {
		if (fAutomatic.text[i->second].mask == mask
			&& fAutomatic.text[i->second].attributes == a) {
			index = i->second;
			break;
		}
	}
	if (index == fAutomatic.text.size()) {
		TextStyle style = { a, mask };
		fAutomatic.text.push_back(style);
		fAutomatic.textIndex.insert(std::make_pair(key, index));
		if ((mask & B_CHARACTER_FAMILY) != 0)
			_AddFamily(_Family(a));
	}
	char name[16];
	snprintf(name, sizeof(name), "T%d", static_cast<int>(index) + 1);
	return fPrefix + name;
}


static bool
same_tabs(const std::vector<tab_stop>& a, const std::vector<tab_stop>& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); i++) {
		if (a[i].position != b[i].position || a[i].kind != b[i].kind)
			return false;
	}
	return true;
}


std::string
Writer::_ParagraphStyle(const paragraph_attributes& a, uint32 mask,
	const std::string& master, const std::vector<tab_stop>* tabs, bool leader)
{
	std::vector<tab_stop> stops;
	if (tabs != NULL)
		stops = *tabs;
	uint64 key = hash_text(14695981039346656037ULL, master.c_str());
	key = hash_mix(key, mask);
	key = hash_mix(key, (uint32)a.alignment);
	key = hash_mix(key, (uint32)a.style);
	key = hash_mix(key, (uint32)a.list);
	key = hash_mix(key, (uint32)a.list_level);
	key = hash_mix(key, a.flags);
	key = hash_mix(key, (uint32)a.change);
	key = hash_mix(key, stops.size());
	key = hash_mix(key, leader);
	size_t index = fAutomatic.paragraphs.size();
	typedef std::unordered_multimap<uint64, size_t>::iterator Iterator;
	std::pair<Iterator, Iterator> range
		= fAutomatic.paragraphIndex.equal_range(key);
	for (Iterator i = range.first; i != range.second; i++) {
		const ParagraphStyle& other = fAutomatic.paragraphs[i->second];
		if (other.mask == mask && other.attributes == a
			&& other.master == master && same_tabs(other.tabs, stops)
			&& other.leader == leader) {
			index = i->second;
			break;
		}
	}
	if (index == fAutomatic.paragraphs.size()) {
		fAutomatic.paragraphIndex.insert(std::make_pair(key, index));
		ParagraphStyle style;
		style.attributes = a;
		style.mask = mask;
		style.master = master;
		style.tabs = stops;
		style.leader = leader;
		fAutomatic.paragraphs.push_back(style);
	}
	char name[16];
	snprintf(name, sizeof(name), "P%d", static_cast<int>(index) + 1);
	return fPrefix + name;
}


void
Writer::_TextProperties(pugi::xml_node style, const character_attributes& a,
	uint32 mask)
{
	// One text-properties element: a paragraph style may have one already
	// for fo:hyphenate (_ParagraphProperties()).
	pugi::xml_node properties = style.child("style:text-properties");
	if (!properties)
		properties = style.append_child("style:text-properties");
	if ((mask & B_CHARACTER_FAMILY) != 0) {
		std::string family = _Family(a);
		properties.append_attribute("style:font-name") = family.c_str();
	}
	if ((mask & B_CHARACTER_SIZE) != 0) {
		float size = a.size > 0 ? a.size : fDocument.DefaultAttributes().size;
		properties.append_attribute("fo:font-size") = points(size).c_str();
	}
	if ((mask & B_CHARACTER_BOLD) != 0) {
		properties.append_attribute("fo:font-weight")
			= (a.face & B_BOLD_FACE) != 0 ? "bold" : "normal";
	}
	if ((mask & B_CHARACTER_ITALIC) != 0) {
		properties.append_attribute("fo:font-style")
			= (a.face & B_ITALIC_FACE) != 0 ? "italic" : "normal";
	}
	if ((mask & B_CHARACTER_UNDERLINE) != 0) {
		if ((a.face & B_UNDERSCORE_FACE) != 0) {
			properties.append_attribute("style:text-underline-style")
				= "solid";
			properties.append_attribute("style:text-underline-width")
				= "auto";
			properties.append_attribute("style:text-underline-color")
				= "font-color";
		} else {
			properties.append_attribute("style:text-underline-style")
				= "none";
		}
	}
	if ((mask & B_CHARACTER_STRIKEOUT) != 0) {
		if ((a.face & B_STRIKEOUT_FACE) != 0) {
			properties.append_attribute("style:text-line-through-style")
				= "solid";
			properties.append_attribute("style:text-line-through-type")
				= "single";
		} else {
			properties.append_attribute("style:text-line-through-style")
				= "none";
		}
	}
	if ((mask & B_CHARACTER_COLOR) != 0)
		properties.append_attribute("fo:color") = color(a.color).c_str();
	if ((mask & B_CHARACTER_HIGHLIGHT) != 0) {
		properties.append_attribute("fo:background-color")
			= a.highlight.alpha != 0 ? color(a.highlight).c_str()
				: "transparent";
	}
	if ((mask & B_CHARACTER_FLAGS) != 0) {
		if ((a.flags & B_CHAR_ALL_CAPS) != 0)
			properties.append_attribute("fo:text-transform") = "uppercase";
		if ((a.flags & B_CHAR_SMALL_CAPS) != 0)
			properties.append_attribute("fo:font-variant") = "small-caps";
		if ((a.flags & B_CHAR_HIDDEN) != 0)
			properties.append_attribute("text:display") = "none";
	}
	if ((mask & B_CHARACTER_SPACING) != 0) {
		properties.append_attribute("fo:letter-spacing")
			= points(a.spacing).c_str();
	}
	if ((mask & B_CHARACTER_POSITION) != 0 && a.size > 0) {
		char raised[32];
		snprintf(raised, sizeof(raised), "%.0f%%",
			a.position / a.size * 100.0f);
		properties.append_attribute("style:text-position") = raised;
	}
	if ((mask & B_CHARACTER_LANGUAGE) != 0 && a.language[0] != '\0') {
		std::string language(a.language);
		std::string country;
		size_t dash = language.find('-');
		if (dash != std::string::npos) {
			country = language.substr(dash + 1);
			language.erase(dash);
		}
		properties.append_attribute("fo:language") = language.c_str();
		if (!country.empty())
			properties.append_attribute("fo:country") = country.c_str();
	}
}


void
Writer::_ParagraphProperties(pugi::xml_node style,
	const paragraph_attributes& a, uint32 mask)
{
	static const char* kAlign[] = { "start", "center", "end", "justify" };
	pugi::xml_node properties
		= style.append_child("style:paragraph-properties");
	if ((mask & B_PARAGRAPH_ALIGNMENT) != 0) {
		int32 align = a.alignment >= 0 && a.alignment <= 3 ? a.alignment : 0;
		properties.append_attribute("fo:text-align") = kAlign[align];
	}
	if ((mask & B_PARAGRAPH_LEFT_INDENT) != 0) {
		properties.append_attribute("fo:margin-left")
			= points(a.left_indent).c_str();
	}
	if ((mask & B_PARAGRAPH_RIGHT_INDENT) != 0) {
		properties.append_attribute("fo:margin-right")
			= points(a.right_indent).c_str();
	}
	if ((mask & B_PARAGRAPH_FIRST_INDENT) != 0) {
		properties.append_attribute("fo:text-indent")
			= points(a.first_line_indent).c_str();
	}
	if ((mask & B_PARAGRAPH_SPACE_BEFORE) != 0) {
		properties.append_attribute("fo:margin-top")
			= points(a.space_before).c_str();
	}
	if ((mask & B_PARAGRAPH_SPACE_AFTER) != 0) {
		properties.append_attribute("fo:margin-bottom")
			= points(a.space_after).c_str();
	}
	if ((mask & B_PARAGRAPH_LINE_SPACING) != 0) {
		char percent[16];
		snprintf(percent, sizeof(percent), "%d%%",
			static_cast<int>(round_measure(a.line_spacing * 100)));
		properties.append_attribute("fo:line-height") = percent;
	}
	if ((mask & B_PARAGRAPH_FLAGS) != 0 && (a.flags & B_CONTEXTUAL_SPACING) != 0)
		properties.append_attribute("style:contextual-spacing") = "true";
	if ((mask & B_PARAGRAPH_FLAGS) != 0 && (a.flags & B_RIGHT_TO_LEFT) != 0)
		properties.append_attribute("style:writing-mode") = "rl-tb";
	if ((mask & B_PARAGRAPH_SHADING) != 0 && a.shading.alpha != 0) {
		properties.append_attribute("fo:background-color")
			= color(a.shading).c_str();
	}
	if ((mask & B_PARAGRAPH_BORDER) != 0 && a.border != 0) {
		float width = a.border_width > 0 ? a.border_width : 0.5f;
		rgb_color ink = a.border_color.alpha != 0
			? a.border_color : make_color(0, 0, 0, 255);
		std::string spec = points(width) + " solid " + color(ink);
		if (a.border == (B_BORDER_TOP | B_BORDER_LEFT | B_BORDER_BOTTOM
				| B_BORDER_RIGHT))
			properties.append_attribute("fo:border") = spec.c_str();
		else {
			if ((a.border & B_BORDER_TOP) != 0)
				properties.append_attribute("fo:border-top") = spec.c_str();
			if ((a.border & B_BORDER_LEFT) != 0)
				properties.append_attribute("fo:border-left") = spec.c_str();
			if ((a.border & B_BORDER_BOTTOM) != 0)
				properties.append_attribute("fo:border-bottom") = spec.c_str();
			if ((a.border & B_BORDER_RIGHT) != 0)
				properties.append_attribute("fo:border-right") = spec.c_str();
		}
	}
	if ((mask & B_PARAGRAPH_FLAGS) != 0) {
		if ((a.flags & B_PAGE_BREAK_BEFORE) != 0)
			properties.append_attribute("fo:break-before") = "page";
		else if ((a.flags & B_COLUMN_BREAK_BEFORE) != 0)
			properties.append_attribute("fo:break-before") = "column";
		if ((a.flags & B_KEEP_WITH_NEXT) != 0)
			properties.append_attribute("fo:keep-with-next") = "always";
		// Hyphenation is a text property in ODF.
		if ((a.flags & B_DONT_HYPHENATE) != 0
			&& fDocument.Hyphenation()) {
			pugi::xml_node text = style.child("style:text-properties");
			if (!text)
				text = style.append_child("style:text-properties");
			text.append_attribute("fo:hyphenate") = "false";
		}
	}
}


void
Writer::_FontFaces(pugi::xml_node faces)
{
	for (size_t i = 0; i < fFamilies.size(); i++) {
		pugi::xml_node face = faces.append_child("style:font-face");
		face.append_attribute("style:name") = fFamilies[i].c_str();
		std::string quoted = "'" + fFamilies[i] + "'";
		face.append_attribute("svg:font-family") = quoted.c_str();
	}
}


void
Writer::_Runs(pugi::xml_node paragraph, const BParagraph* source,
	bool styled)
{
	bool lastWasSpace = true;
		// a space at the start of a paragraph needs <text:s/>
	// Runs of one link go in one <text:a>.
	pugi::xml_node container = paragraph;
	int32 openLink = 0;
	// Round 6: an insertion or a change of look between its marks; deleted
	// text in its region, with a mark here. Not in styles.xml.
	bool tracking = fPrefix.empty();
	int32 openChange = 0;
	std::string openRegion;
	int32 deletedChange = 0;
	pugi::xml_node deletedParagraph;
	bool deletedSpace = true;
	for (int32 r = 0; r < source->CountRuns(); r++) {
		const BTextRun* run = source->RunAt(r);
		if (run->Length() == 0)
			continue;
		const character_attributes& attributes = run->Attributes();
		if (attributes.field == B_FIELD_COMMENT_START
			|| attributes.field == B_FIELD_COMMENT_END) {
			if (tracking)
				_Annotation(container, attributes);
			continue;
		}
		// A content control is Word's; its content is written as text.
		if (attributes.field == B_FIELD_KEPT_START
			|| attributes.field == B_FIELD_KEPT_END)
			continue;
		if (attributes.link != openLink) {
			const char* url = fDocument.LinkAt(attributes.link);
			openLink = url != NULL ? attributes.link : 0;
			container = paragraph;
			if (openLink != 0) {
				container = paragraph.append_child("text:a");
				container.append_attribute("xlink:type") = "simple";
				container.append_attribute("xlink:href") = url;
			}
		}
		uint32 what = 0;
		if (tracking && attributes.change != 0)
			fDocument.GetChange(attributes.change, &what, NULL, NULL);
		bool deleted = (what & B_CHANGE_DELETE) != 0
			&& attributes.field == B_FIELD_NONE;
		int32 marked = !deleted
			&& (what & (B_CHANGE_INSERT | B_CHANGE_FORMAT)) != 0
			? attributes.change : 0;
		if (marked != openChange) {
			if (openChange != 0) {
				container.append_child("text:change-end")
					.append_attribute("text:change-id") = openRegion.c_str();
			}
			if (marked != 0) {
				openRegion = _ChangeRegion(marked,
					(what & B_CHANGE_INSERT) != 0 ? B_CHANGE_INSERT
						: B_CHANGE_FORMAT);
				container.append_child("text:change-start")
					.append_attribute("text:change-id") = openRegion.c_str();
			}
			openChange = marked;
		}
		pugi::xml_node target = container;
		bool mainSpace = lastWasSpace;
		if (deleted) {
			if (deletedChange != attributes.change || !deletedParagraph) {
				pugi::xml_node deletion;
				std::string region = _ChangeRegion(attributes.change,
					B_CHANGE_DELETE, &deletion);
				container.append_child("text:change")
					.append_attribute("text:change-id") = region.c_str();
				deletedParagraph = deletion.append_child("text:p");
				deletedChange = attributes.change;
				deletedSpace = true;
			}
			target = deletedParagraph;
			lastWasSpace = deletedSpace;
		} else {
			deletedChange = 0;
			deletedParagraph = pugi::xml_node();
		}

		// In a styled paragraph a span holds only what was set by hand;
		// its style, if any, is the parent.
		bool characterStyle = !_StyleName(attributes.style).empty();
		uint32 mask = styled || characterStyle
			? attributes.direct & (B_CHARACTER_ALL | B_CHARACTER_FLAGS
				| B_CHARACTER_SPACING | B_CHARACTER_POSITION)
			: B_CHARACTER_ALL | B_CHARACTER_FLAGS | B_CHARACTER_SPACING
				| B_CHARACTER_POSITION;
		pugi::xml_node span = target.append_child("text:span");
		span.append_attribute("text:style-name")
			= _TextStyle(attributes, mask).c_str();

		if (attributes.field == B_FIELD_EQUATION) {
			_Formula(span, attributes.field_target, attributes.size);
			lastWasSpace = false;
			continue;
		}
		if (attributes.field == B_FIELD_KEPT) {
			// As read; from another format, the text it shows.
			BString shown;
			if (!_KeptMarkup(span, attributes.field_target)
				&& fDocument.GetKept(attributes.field_target, &shown, NULL)
					== B_OK) {
				span.append_child(pugi::node_pcdata).set_value(
					shown.String());
			}
			lastWasSpace = false;
			continue;
		}
		if (attributes.field == B_FIELD_PAGE_NUMBER) {
			pugi::xml_node field = span.append_child("text:page-number");
			field.append_attribute("text:select-page") = "current";
			field.text().set("1");
			lastWasSpace = false;
			continue;
		}
		if (attributes.field == B_FIELD_PAGE_COUNT
			|| attributes.field == B_FIELD_DATE
			|| attributes.field == B_FIELD_TIME
			|| attributes.field == B_FIELD_AUTHOR
			|| attributes.field == B_FIELD_TITLE
			|| attributes.field == B_FIELD_FILE_NAME) {
			const char* element = "text:page-count";
			if (attributes.field == B_FIELD_DATE)
				element = "text:date";
			else if (attributes.field == B_FIELD_TIME)
				element = "text:time";
			else if (attributes.field == B_FIELD_AUTHOR)
				element = "text:author-name";
			else if (attributes.field == B_FIELD_TITLE)
				element = "text:title";
			else if (attributes.field == B_FIELD_FILE_NAME)
				element = "text:file-name";
			// What the field shows now, for a reader that does not
			// update fields. The file name is not known here.
			std::string shown = "1";
			if (attributes.field == B_FIELD_DATE
				|| attributes.field == B_FIELD_TIME) {
				time_t now = time(NULL);
				struct tm parts;
				localtime_r(&now, &parts);
				char text[32];
				strftime(text, sizeof(text), attributes.field == B_FIELD_DATE
					? "%Y-%m-%d" : "%H:%M", &parts);
				shown = text;
			} else if (attributes.field == B_FIELD_AUTHOR)
				shown = fDocument.Author();
			else if (attributes.field == B_FIELD_TITLE)
				shown = fDocument.Title();
			else if (attributes.field == B_FIELD_FILE_NAME)
				shown.clear();
			span.append_child(element).text().set(shown.c_str());
			lastWasSpace = false;
			continue;
		}
		if (attributes.field == B_FIELD_BOOKMARK) {
			const char* name = fDocument.BookmarkName(attributes.field_target);
			if (name != NULL) {
				span.append_child("text:bookmark")
					.append_attribute("text:name") = name;
			}
			continue;
		}
		if (attributes.field == B_FIELD_REFERENCE) {
			static const char* kFormats[] = { "page", "text", "direction" };
			const char* name = fDocument.BookmarkName(attributes.field_target);
			int32 form = attributes.field_form >= 0
				&& attributes.field_form <= 2 ? attributes.field_form : 0;
			if (name != NULL) {
				pugi::xml_node reference
					= span.append_child("text:bookmark-ref");
				reference.append_attribute("text:reference-format")
					= kFormats[form];
				reference.append_attribute("text:ref-name") = name;
				// The page Writan laid out, else "?" until LibreOffice
				// updates the field (#4834).
				std::map<int32, int32>::const_iterator page
					= fBookmarkPages.find(attributes.field_target);
				if (form == B_REFERENCE_PAGE && page != fBookmarkPages.end())
					reference.text().set(static_cast<int>(page->second));
				else
					reference.text().set("?");
				lastWasSpace = false;
			}
			continue;
		}
		if (attributes.field == B_FIELD_NOTE) {
			if (fPrefix.empty() && fDocument.NoteAt(attributes.field_target))
				_Note(span, attributes.field_target);
			lastWasSpace = false;
			continue;
		}

		std::string text;
		int32 spaces = 0;
		const char* c = run->Text();
		int32 length = run->Length();
		for (int32 i = 0; i <= length; i++) {
			bool space = i < length && c[i] == ' ';
			if (space) {
				if (!lastWasSpace)
					text += ' ';
				else
					spaces++;
				lastWasSpace = true;
				continue;
			}
			if (spaces > 0) {
				if (!text.empty()) {
					span.append_child(pugi::node_pcdata).set_value(
						text.c_str());
					text.clear();
				}
				pugi::xml_node s = span.append_child("text:s");
				if (spaces > 1)
					s.append_attribute("text:c") = spaces;
				spaces = 0;
			}
			if (i == length)
				break;
			if (c[i] == '\t' || c[i] == '\n'
				|| strncmp(c + i, "\xe2\x80\xa8", 3) == 0) {
				if (!text.empty()) {
					span.append_child(pugi::node_pcdata).set_value(
						text.c_str());
					text.clear();
				}
				if (c[i] == '\t') {
					span.append_child("text:tab");
					lastWasSpace = false;
				} else {
					span.append_child("text:line-break");
					lastWasSpace = true;
					if (c[i] != '\n')
						i += 2;
				}
				continue;
			}
			text += c[i];
			lastWasSpace = false;
		}
		if (!text.empty())
			span.append_child(pugi::node_pcdata).set_value(text.c_str());
		if (deleted) {
			deletedSpace = lastWasSpace;
			lastWasSpace = mainSpace;
		}
	}
	if (openChange != 0) {
		container.append_child("text:change-end")
			.append_attribute("text:change-id") = openRegion.c_str();
	}
}


void
Writer::_Paragraph(pugi::xml_node parent, const BParagraph* paragraph)
{
	const paragraph_attributes& a = paragraph->Attributes();
	std::string styleName = _StyleName(a.style);
	bool styled = !styleName.empty();
	// A styled paragraph holds only what was set by hand. In a list the
	// list sets the indents.
	uint32 mask = styled ? a.direct & (B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS
			| B_PARAGRAPH_SHADING | B_PARAGRAPH_BORDER)
		: B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS | B_PARAGRAPH_SHADING
			| B_PARAGRAPH_BORDER;
	if (a.list != 0)
		mask &= ~(B_PARAGRAPH_LEFT_INDENT | B_PARAGRAPH_FIRST_INDENT);

	std::vector<tab_stop> tabs;
	for (int32 i = 0; i < paragraph->CountTabStops(); i++)
		tabs.push_back(paragraph->TabStopAt(i));
	pugi::xml_node p = parent.append_child("text:p");
	p.append_attribute("text:style-name")
		= _ParagraphStyle(a, mask, fNextMaster,
			tabs.empty() ? NULL : &tabs).c_str();
	fNextMaster.clear();
	// An inserted paragraph end before this paragraph: its change ends
	// here.
	if (!fPendingEnd.empty() && fPrefix.empty()) {
		p.append_child("text:change-end").append_attribute("text:change-id")
			= fPendingEnd.c_str();
		fPendingEnd.clear();
		fPendingStart = pugi::xml_node();
	}
	// Review 3.13: as the DOCX writer, only a paragraph with a run.
	if (paragraph->Length() == 0 && paragraph->CountRuns() > 0) {
		// The look of an empty paragraph is its run's; carry it in an
		// empty span so it comes back.
		const character_attributes& run = paragraph->RunAt(0)->Attributes();
		uint32 runMask = styled || !_StyleName(run.style).empty()
			? run.direct & (B_CHARACTER_ALL | B_CHARACTER_FLAGS
				| B_CHARACTER_SPACING | B_CHARACTER_POSITION)
			: B_CHARACTER_ALL | B_CHARACTER_FLAGS | B_CHARACTER_SPACING
				| B_CHARACTER_POSITION;
		p.append_child("text:span").append_attribute("text:style-name")
			= _TextStyle(run, runMask).c_str();
	} else
		_Runs(p, paragraph, styled);
	uint32 what = 0;
	if (fPrefix.empty() && a.change != 0
		&& fDocument.GetChange(a.change, &what, NULL, NULL) == B_OK
		&& (what & B_CHANGE_INSERT) != 0 && fPendingEnd.empty()) {
		fPendingEnd = _ChangeRegion(a.change, B_CHANGE_INSERT);
		fPendingStart = p.append_child("text:change-start");
		fPendingStart.append_attribute("text:change-id") = fPendingEnd.c_str();
	}
}


// Moves the frames of `from` to the start of `to`, in their order; false
// when `from` has none.
static bool
move_frames(pugi::xml_node from, pugi::xml_node to)
{
	std::vector<pugi::xml_node> frames;
	for (pugi::xml_node frame = from.child("draw:frame"); frame;
			frame = frame.next_sibling("draw:frame"))
		frames.push_back(frame);
	for (size_t i = frames.size(); i > 0; i--)
		to.prepend_move(frames[i - 1]);
	return !frames.empty();
}


void
Writer::_Flow(pugi::xml_node parent, const BFlow* flow)
{
	if (flow == NULL)
		return;

	// The open lists: open[k] is the list at level k and its last item.
	struct Open {
		pugi::xml_node	list;
		pugi::xml_node	item;
	};
	std::vector<Open> open;
	int32 openList = 0;
	// The paragraph that holds a floating picture just written; the
	// picture moves into the paragraph after it, as LibreOffice anchors
	// it, so that no empty paragraph is left.
	pugi::xml_node floatingHolder;

	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		BBlock* block = flow->BlockAt(b);
		pugi::xml_node holder = floatingHolder;
		floatingHolder = pugi::xml_node();
		if (block->Kind() == B_CONTENTS_BLOCK) {
			open.clear();
			openList = 0;
			_Contents(parent, static_cast<const BContentsBlock*>(block));
			continue;
		}
		if (block->Kind() == B_TABLE_BLOCK
			|| block->Kind() == B_IMAGE_BLOCK
			|| block->Kind() == B_SHAPE_BLOCK
			|| block->Kind() == B_CHART_BLOCK) {
			open.clear();
			openList = 0;
			if (block->Kind() == B_TABLE_BLOCK)
				_Table(parent, static_cast<const BTable*>(block));
			else if (block->Kind() == B_IMAGE_BLOCK) {
				const BImageBlock* image
					= static_cast<const BImageBlock*>(block);
				pugi::xml_node last = parent.last_child();
				_Image(parent, image);
				if (image->Format().wrap != B_IMAGE_WRAP_INLINE
					&& image->Caption()[0] == '\0'
					&& parent.last_child() != last) {
					floatingHolder = parent.last_child();
					// Floating pictures one after the other share it.
					if (holder && move_frames(holder, floatingHolder))
						parent.remove_child(holder);
				}
			}
			else if (block->Kind() == B_SHAPE_BLOCK)
				_Shape(parent, static_cast<const BShapeBlock*>(block));
			else
				_Chart(parent, static_cast<const BChartBlock*>(block));
			continue;
		}
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		const BParagraph* paragraph = static_cast<const BParagraph*>(block);
		const paragraph_attributes& a = paragraph->Attributes();
		if (a.list == 0 || a.list != openList) {
			open.clear();
			openList = 0;
		}
		if (a.list == 0) {
			pugi::xml_node last = parent.last_child();
			_Paragraph(parent, paragraph);
			pugi::xml_node written = parent.last_child();
			if (holder && written != last && written != holder
				&& (strcmp(written.name(), "text:p") == 0
					|| strcmp(written.name(), "text:h") == 0)
				&& move_frames(holder, written))
				parent.remove_child(holder);
			continue;
		}

		int32 level = a.list_level;
		if (level < 0)
			level = 0;
		if (level >= B_LIST_LEVELS)
			level = B_LIST_LEVELS - 1;
		if (static_cast<int32>(open.size()) > level + 1)
			open.resize(level + 1);
		while (static_cast<int32>(open.size()) < level + 1) {
			Open next;
			if (open.empty()) {
				next.list = parent.append_child("text:list");
				char name[16];
				snprintf(name, sizeof(name), "L%" B_PRId32, a.list);
				next.list.append_attribute("text:style-name")
					= (fPrefix + name).c_str();
				// The same list after other paragraphs goes on counting.
				if (fWrittenLists.count(a.list) != 0) {
					next.list.append_attribute("text:continue-numbering")
						= "true";
				}
				fWrittenLists.insert(a.list);
				if (fAutomatic.listSet.insert(a.list).second)
					fAutomatic.lists.push_back(a.list);
				openList = a.list;
			} else {
				// A deeper level without an item above it gets an item
				// with no paragraph.
				Open& above = open.back();
				if (!above.item)
					above.item = above.list.append_child("text:list-item");
				next.list = above.item.append_child("text:list");
			}
			open.push_back(next);
		}
		Open& current = open.back();
		current.item = current.list.append_child("text:list-item");
		_Paragraph(current.item, paragraph);
	}
}


std::string
Writer::_CellStyle(const CellStyle& cell)
{
	uint64 key = hash_text(14695981039346656037ULL, cell.top.c_str());
	key = hash_text(key, cell.bottom.c_str());
	key = hash_text(key, cell.left.c_str());
	key = hash_text(key, cell.right.c_str());
	key = hash_mix(key, cell.shaded);
	key = hash_mix(key, (uint32)cell.vertical);
	typedef std::unordered_multimap<uint64, size_t>::iterator Iterator;
	std::pair<Iterator, Iterator> range
		= fAutomatic.cellIndex.equal_range(key);
	for (Iterator i = range.first; i != range.second; i++) {
		if (fAutomatic.cells[i->second] == cell) {
			char name[16];
			snprintf(name, sizeof(name), "C%d",
				static_cast<int>(i->second) + 1);
			return fPrefix + name;
		}
	}
	fAutomatic.cellIndex.insert(std::make_pair(key, fAutomatic.cells.size()));
	fAutomatic.cells.push_back(cell);
	char name[16];
	snprintf(name, sizeof(name), "C%d", static_cast<int>(fAutomatic.cells.size()));
	return fPrefix + name;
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
	TableStyle style;
	style.width = table->Width();
	for (int32 c = 0; c < table->CountColumns(); c++)
		style.columns.push_back(table->ColumnWidth(c));
	for (int32 r = 0; r < table->CountRows(); r++) {
		style.rowHeights.push_back(table->RowHeight(r));
		style.rowsMayBreak.push_back(table->RowMayBreak(r));
	}
	std::string master;
	master.swap(fNextMaster);
	style.master = master;
	fAutomatic.tables.push_back(style);
	int32 index = static_cast<int32>(fAutomatic.tables.size());
	char name[32];
	snprintf(name, sizeof(name), "%sTable%d", fPrefix.c_str(), static_cast<int>(index));
	std::string tableStyle = name;

	pugi::xml_node node = parent.append_child("table:table");
	snprintf(name, sizeof(name), "Table%d", (int)++fTableCount);
	node.append_attribute("table:name") = name;
	node.append_attribute("table:style-name") = tableStyle.c_str();
	for (int32 c = 0; c < table->CountColumns(); c++) {
		snprintf(name, sizeof(name), "%s.C%d", tableStyle.c_str(),
			static_cast<int>(c) + 1);
		node.append_child("table:table-column")
			.append_attribute("table:style-name") = name;
	}

	char border[64];
	snprintf(border, sizeof(border), "%s solid %s",
		points(format.border_width > 0 ? format.border_width : 0.5f).c_str(),
		color(format.border_color).c_str());
	int32 rows = table->CountRows();
	pugi::xml_node header;
	if (format.header_rows > 0)
		header = node.append_child("table:table-header-rows");
	std::vector<int32> covers = covering_cells(table);
	int32 columns = table->CountColumns();
	for (int32 r = 0; r < rows; r++) {
		pugi::xml_node row = (r < format.header_rows ? header : node)
			.append_child("table:table-row");
		if (table->RowHeight(r) > 0 || !table->RowMayBreak(r)) {
			snprintf(name, sizeof(name), "%s.R%d", tableStyle.c_str(),
				static_cast<int>(r) + 1);
			row.append_attribute("table:style-name") = name;
		}
		for (int32 c = 0; c < table->CountColumns(); c++) {
			// A cell under another cell's span is covered.
			bool covered = covers[(size_t)r * columns + c] >= 0;
			if (covered) {
				row.append_child("table:covered-table-cell");
				continue;
			}
			const table_cell_format& cellFormat = table->CellFormat(r, c);
			CellStyle cell;
			cell.shaded = false;
			cell.background = make_color(255, 255, 255, 255);
			if ((cellFormat.flags & B_CELL_SHADED) != 0) {
				cell.shaded = true;
				cell.background = cellFormat.shading;
			} else if (r < format.header_rows) {
				cell.shaded = true;
				cell.background = format.header_color;
			} else if ((format.flags & B_TABLE_BANDED) != 0
				&& (r - format.header_rows) % 2 == 1) {
				cell.shaded = true;
				cell.background = format.band_color;
			}
			int32 lastRow = r + cellFormat.row_span - 1;
			cell.top = cell.bottom = cell.left = cell.right = "none";
			if (format.borders == B_TABLE_ALL_BORDERS)
				cell.top = cell.bottom = cell.left = cell.right = border;
			else if (format.borders == B_TABLE_ROW_BORDERS
				&& lastRow < rows - 1)
				cell.bottom = border;
			cell.padding = format.cell_padding;
			cell.vertical = cellFormat.vertical_alignment;

			pugi::xml_node cellNode = row.append_child("table:table-cell");
			cellNode.append_attribute("table:style-name")
				= _CellStyle(cell).c_str();
			cellNode.append_attribute("office:value-type") = "string";
			if (cellFormat.column_span > 1) {
				cellNode.append_attribute("table:number-columns-spanned")
					= static_cast<int>(cellFormat.column_span);
			}
			if (cellFormat.row_span > 1) {
				cellNode.append_attribute("table:number-rows-spanned")
					= static_cast<int>(cellFormat.row_span);
			}
			// A list in a cell is its own list there.
			std::set<int32> lists = fWrittenLists;
			_Flow(cellNode, table->CellAt(r, c));
			fWrittenLists = lists;
		}
	}
}


void
Writer::_Image(pugi::xml_node parent, const BImageBlock* image)
{
	const image_format& format = image->Format();
	if (image->DataSize() == 0)
		return;
	char path[64];
	do {
		snprintf(path, sizeof(path), "Pictures/image%d.%s",
			(int)++fImageCount, picture_extension(image->MimeType()));
	} while (_Taken(path));
	Picture picture;
	picture.path = path;
	picture.data = image->Data();
	picture.size = image->DataSize();
	picture.mimeType = image->MimeType();
	fPictures.push_back(picture);

	GraphicStyle graphic;
	graphic.wrap = format.wrap;
	graphic.picture = true;
	graphic.side = format.side;
	graphic.horizontal = format.horizontal;
	graphic.vertical = format.vertical;
	graphic.alignment = format.alignment;
	graphic.flags = format.flags;
	fAutomatic.graphics.push_back(graphic);
	char styleName[16];
	snprintf(styleName, sizeof(styleName), "fr%d",
		static_cast<int>(fAutomatic.graphics.size()));

	// An inline picture sits in a paragraph of its own, aligned as the
	// picture is; the others are anchored to that paragraph.
	paragraph_attributes a;
	default_paragraph_attributes(&a);
	a.alignment = format.alignment;
	a.space_before = 0;
	pugi::xml_node p = parent.append_child("text:p");
	p.append_attribute("text:style-name") = _ParagraphStyle(a,
		B_PARAGRAPH_ALIGNMENT | B_PARAGRAPH_SPACE_BEFORE).c_str();
	pugi::xml_node frame = p.append_child("draw:frame");
	frame.append_attribute("draw:style-name") = (fPrefix + styleName).c_str();
	char name[32];
	snprintf(name, sizeof(name), "Image%d", static_cast<int>(fImageCount));
	frame.append_attribute("draw:name") = name;
	frame.append_attribute("text:anchor-type")
		= format.wrap == B_IMAGE_WRAP_INLINE ? "as-char" : "paragraph";
	if (format.wrap != B_IMAGE_WRAP_INLINE
		&& (format.flags & B_IMAGE_POSITIONED) != 0) {
		if ((format.flags & B_IMAGE_ALIGNED) == 0)
			frame.append_attribute("svg:x") = points(format.x).c_str();
		frame.append_attribute("svg:y") = points(format.y).c_str();
	}
	frame.append_attribute("svg:width") = points(format.width).c_str();
	frame.append_attribute("svg:height") = points(format.height).c_str();
	pugi::xml_node picture_node = frame.append_child("draw:image");
	picture_node.append_attribute("xlink:href") = path;
	picture_node.append_attribute("xlink:type") = "simple";
	picture_node.append_attribute("xlink:show") = "embed";
	picture_node.append_attribute("xlink:actuate") = "onLoad";
	picture_node.append_attribute("draw:mime-type") = image->MimeType();
	if (image->AltText()[0] != '\0')
		frame.append_child("svg:desc").text() = image->AltText();

	// The caption is the paragraph after it, in the Caption style.
	if (image->Caption()[0] != '\0') {
		const BStyle* captionStyle = fDocument.FindStyle("Caption",
			B_PARAGRAPH_STYLE_KIND);
		paragraph_attributes c;
		default_paragraph_attributes(&c);
		c.style = captionStyle != NULL ? captionStyle->ID() : 0;
		c.alignment = format.alignment;
		pugi::xml_node caption = parent.append_child("text:p");
		caption.append_attribute("text:style-name") = _ParagraphStyle(c,
			captionStyle != NULL ? B_PARAGRAPH_ALIGNMENT
				: B_PARAGRAPH_ALL).c_str();
		caption.text() = image->Caption();
	}
}



//! The paragraph of its own that holds a shape or a chart, aligned as it is.
pugi::xml_node
Writer::_ObjectParagraph(pugi::xml_node parent, int32 alignment)
{
	paragraph_attributes a;
	default_paragraph_attributes(&a);
	a.alignment = alignment;
	a.space_before = 0;
	pugi::xml_node p = parent.append_child("text:p");
	p.append_attribute("text:style-name") = _ParagraphStyle(a,
		B_PARAGRAPH_ALIGNMENT | B_PARAGRAPH_SPACE_BEFORE).c_str();
	return p;
}


void
Writer::_Shape(pugi::xml_node parent, const BShapeBlock* shape)
{
	const shape_format& format = shape->Format();
	shape_kind kind = shape->ShapeKind();
	GraphicStyle graphic;
	graphic.shape = true;
	graphic.frame = kind == B_SHAPE_TEXT_BOX;
	graphic.arrow = kind == B_SHAPE_ARROW;
	graphic.line = format.line_color;
	graphic.fill = format.fill_color;
	graphic.lineWidth = format.line_width;
	fAutomatic.graphics.push_back(graphic);
	char styleName[16];
	snprintf(styleName, sizeof(styleName), "fr%d",
		static_cast<int>(fAutomatic.graphics.size()));

	pugi::xml_node p = _ObjectParagraph(parent, format.alignment);
	pugi::xml_node node;
	switch (kind) {
		case B_SHAPE_TEXT_BOX:
			node = p.append_child("draw:frame");
			break;
		case B_SHAPE_ELLIPSE:
			node = p.append_child("draw:ellipse");
			break;
		case B_SHAPE_LINE:
		case B_SHAPE_ARROW:
			node = p.append_child("draw:line");
			break;
		default:
			node = p.append_child("draw:rect");
			break;
	}
	node.append_attribute("draw:style-name") = (fPrefix + styleName).c_str();
	char name[32];
	snprintf(name, sizeof(name), "Shape%d", (int)++fShapeCount);
	node.append_attribute("draw:name") = name;
	node.append_attribute("text:anchor-type") = "as-char";
	if (kind == B_SHAPE_LINE || kind == B_SHAPE_ARROW) {
		bool flip = (format.flags & B_SHAPE_FLIP_LINE) != 0;
		node.append_attribute("svg:x1") = points(0).c_str();
		node.append_attribute("svg:y1")
			= points(flip ? format.height : 0).c_str();
		node.append_attribute("svg:x2") = points(format.width).c_str();
		node.append_attribute("svg:y2")
			= points(flip ? 0 : format.height).c_str();
	} else {
		node.append_attribute("svg:width") = points(format.width).c_str();
		node.append_attribute("svg:height") = points(format.height).c_str();
	}
	if (kind == B_SHAPE_TEXT_BOX) {
		pugi::xml_node box = node.append_child("draw:text-box");
		// The text in the box does not start the next section.
		std::string master;
		master.swap(fNextMaster);
		_Flow(box, shape->Flow());
		fNextMaster.swap(master);
	}
	if (shape->AltText()[0] != '\0')
		node.append_child("svg:desc").text() = shape->AltText();
}


//! The colour of series (or pie slice) `index`, as Writan draws it.
static rgb_color
chart_palette(int32 index)
{
	static const rgb_color kColors[] = {
		{ 0x1f, 0x6f, 0xd1, 255 }, { 0xf0, 0x8c, 0x1a, 255 },
		{ 0x2a, 0x9d, 0x6a, 255 }, { 0xc8, 0x3e, 0x4d, 255 },
		{ 0x7b, 0x52, 0xc7, 255 }, { 0x8a, 0x6a, 0x3c, 255 },
		{ 0xd9, 0x6c, 0xb5, 255 }, { 0x6b, 0x7a, 0x8f, 255 }
	};
	int32 count = sizeof(kColors) / sizeof(kColors[0]);
	return kColors[(index % count + count) % count];
}


static std::string
cell_address(int32 column, int32 row)
{
	// Column 0 is A; a chart has at most 13 columns.
	char text[32];
	snprintf(text, sizeof(text), "$%c$%d", static_cast<char>('A' + column),
		static_cast<int>(row) + 1);
	return text;
}


static std::string
cell_range(int32 firstColumn, int32 firstRow, int32 lastColumn,
	int32 lastRow)
{
	return "local-table." + cell_address(firstColumn, firstRow) + ":."
		+ cell_address(lastColumn, lastRow);
}


/*!	The content.xml of an ODF chart object: the chart and its own table of
	numbers (row labels in column A, series names in row 1), as LibreOffice
	reads and draws it.
*/
static std::string
chart_object(const BChartBlock& chart)
{
	const chart_format& format = chart.Format();
	int32 rows = chart.CountRows();
	int32 series = chart.CountSeries();
	bool pie = format.kind == B_CHART_PIE;
	bool values = (format.flags & B_CHART_VALUES) != 0;

	pugi::xml_document xml;
	pugi::xml_node root = xml.append_child("office:document-content");
	add_namespaces(root);
	root.append_attribute("xmlns:chart") = kChart;
	pugi::xml_node automatic = root.append_child("office:automatic-styles");
	int32 styleCount = pie ? rows : series;
	for (int32 i = 0; i < styleCount; i++) {
		pugi::xml_node style = automatic.append_child("style:style");
		char name[16];
		snprintf(name, sizeof(name), "ch%d", static_cast<int>(i) + 1);
		style.append_attribute("style:name") = name;
		style.append_attribute("style:family") = "chart";
		if (values) {
			style.append_child("style:chart-properties")
				.append_attribute("chart:data-label-number") = "value";
		}
		pugi::xml_node graphic = style.append_child(
			"style:graphic-properties");
		std::string colour = color(chart_palette(i));
		graphic.append_attribute("draw:fill") = "solid";
		graphic.append_attribute("draw:fill-color") = colour.c_str();
		graphic.append_attribute("svg:stroke-color") = colour.c_str();
		if (format.kind == B_CHART_LINE)
			graphic.append_attribute("svg:stroke-width") = "2pt";
	}

	pugi::xml_node body = root.append_child("office:body")
		.append_child("office:chart");
	pugi::xml_node node = body.append_child("chart:chart");
	node.append_attribute("svg:width") = points(format.width).c_str();
	node.append_attribute("svg:height") = points(format.height).c_str();
	node.append_attribute("chart:class") = pie ? "chart:circle"
		: format.kind == B_CHART_LINE ? "chart:line" : "chart:bar";
	if (chart.Title()[0] != '\0') {
		node.append_child("chart:title").append_child("text:p").text()
			= chart.Title();
	}
	if ((format.flags & B_CHART_LEGEND) != 0) {
		node.append_child("chart:legend")
			.append_attribute("chart:legend-position") = "bottom";
	}
	pugi::xml_node plot = node.append_child("chart:plot-area");
	plot.append_attribute("table:cell-range-address")
		= cell_range(0, 0, series, rows).c_str();
	plot.append_attribute("chart:data-source-has-labels") = "both";
	if (!pie) {
		pugi::xml_node x = plot.append_child("chart:axis");
		x.append_attribute("chart:dimension") = "x";
		x.append_attribute("chart:name") = "primary-x";
		x.append_child("chart:categories")
			.append_attribute("table:cell-range-address")
				= cell_range(0, 1, 0, rows).c_str();
		pugi::xml_node y = plot.append_child("chart:axis");
		y.append_attribute("chart:dimension") = "y";
		y.append_attribute("chart:name") = "primary-y";
		y.append_child("chart:grid").append_attribute("chart:class")
			= "major";
	}
	for (int32 s = 0; s < (pie ? 1 : series); s++) {
		pugi::xml_node line = plot.append_child("chart:series");
		line.append_attribute("chart:values-cell-range-address")
			= cell_range(s + 1, 1, s + 1, rows).c_str();
		line.append_attribute("chart:label-cell-address")
			= ("local-table." + cell_address(s + 1, 0)).c_str();
		if (!pie) {
			char name[16];
			snprintf(name, sizeof(name), "ch%d", static_cast<int>(s) + 1);
			line.append_attribute("chart:style-name") = name;
		} else {
			for (int32 r = 0; r < rows; r++) {
				char name[16];
				snprintf(name, sizeof(name), "ch%d", static_cast<int>(r) + 1);
				line.append_child("chart:data-point")
					.append_attribute("chart:style-name") = name;
			}
		}
	}

	pugi::xml_node table = node.append_child("table:table");
	table.append_attribute("table:name") = "local-table";
	table.append_child("table:table-header-columns")
		.append_child("table:table-column");
	table.append_child("table:table-columns")
		.append_child("table:table-column")
		.append_attribute("table:number-columns-repeated") = static_cast<int>(series);
	pugi::xml_node header = table.append_child("table:table-header-rows")
		.append_child("table:table-row");
	header.append_child("table:table-cell").append_child("text:p");
	for (int32 s = 0; s < series; s++) {
		pugi::xml_node cell = header.append_child("table:table-cell");
		cell.append_attribute("office:value-type") = "string";
		cell.append_child("text:p").text() = chart.SeriesName(s);
	}
	pugi::xml_node body_rows = table.append_child("table:table-rows");
	for (int32 r = 0; r < rows; r++) {
		pugi::xml_node row = body_rows.append_child("table:table-row");
		pugi::xml_node label = row.append_child("table:table-cell");
		label.append_attribute("office:value-type") = "string";
		label.append_child("text:p").text() = chart.RowLabel(r);
		for (int32 s = 0; s < series; s++) {
			pugi::xml_node cell = row.append_child("table:table-cell");
			char number[32];
			snprintf(number, sizeof(number), "%.15g", chart.Value(r, s));
			cell.append_attribute("office:value-type") = "float";
			cell.append_attribute("office:value") = number;
			cell.append_child("text:p").text() = number;
		}
	}
	return save(xml);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/odf/src/text/writer/drawing.rs (formula), round 8: an
// equation is a formula object (ODF 1.3 part 3, 10.4.6.2) with its MathML,
// in a frame anchored as a character, with its linear text as svg:desc.
void
Writer::_Formula(pugi::xml_node parent, int32 id, float size)
{
	BEquation equation;
	BString mathML;
	BString linear;
	if (fDocument.GetEquation(id, &equation) != B_OK
		|| equation.GetText(&mathML, B_EQUATION_MATHML) != B_OK
		|| equation.GetText(&linear, B_EQUATION_LINEAR) != B_OK)
		return;

	size_t style = 0;
	while (style < fAutomatic.graphics.size()
		&& !fAutomatic.graphics[style].formula)
		style++;
	if (style == fAutomatic.graphics.size()) {
		GraphicStyle graphic;
		graphic.formula = true;
		fAutomatic.graphics.push_back(graphic);
	}
	char styleName[16];
	snprintf(styleName, sizeof(styleName), "fr%d",
		static_cast<int>(style) + 1);

	EmbeddedObject object;
	char path[32];
	int32 index = static_cast<int32>(fObjects.size());
	do {
		snprintf(path, sizeof(path), "Object %d", (int)++index);
	} while (_Taken(path));
	object.path = path;
	object.content = std::string(
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n")
		+ mathML.String() + "\n";
	object.mimeType = kFormulaType;
	fObjects.push_back(object);

	float width;
	float height;
	equation.GetFrameSize(size, &width, &height);
	pugi::xml_node frame = parent.append_child("draw:frame");
	char name[32];
	snprintf(name, sizeof(name), "%sFormula%d", fPrefix.c_str(),
		static_cast<int>(fObjects.size()));
	frame.append_attribute("draw:name") = name;
	frame.append_attribute("draw:style-name") = (fPrefix + styleName).c_str();
	frame.append_attribute("text:anchor-type") = "as-char";
	frame.append_attribute("svg:width") = points(width).c_str();
	frame.append_attribute("svg:height") = points(height).c_str();
	frame.append_attribute("draw:z-index") = "0";
	pugi::xml_node node = frame.append_child("draw:object");
	node.append_attribute("xlink:href") = ("./" + object.path).c_str();
	node.append_attribute("xlink:type") = "simple";
	node.append_attribute("xlink:show") = "embed";
	node.append_attribute("xlink:actuate") = "onLoad";
	frame.append_child("svg:desc").text() = linear.String();
}
// SPDX-SnippetEnd


void
Writer::_Chart(pugi::xml_node parent, const BChartBlock* chart)
{
	const chart_format& format = chart->Format();
	GraphicStyle graphic;
	fAutomatic.graphics.push_back(graphic);
	char styleName[16];
	snprintf(styleName, sizeof(styleName), "fr%d",
		static_cast<int>(fAutomatic.graphics.size()));

	EmbeddedObject object;
	char path[32];
	int32 index = static_cast<int32>(fObjects.size());
	do {
		snprintf(path, sizeof(path), "Object %d", (int)++index);
	} while (_Taken(path));
	object.path = path;
	object.content = chart_object(*chart);
	fObjects.push_back(object);

	pugi::xml_node p = _ObjectParagraph(parent, format.alignment);
	pugi::xml_node frame = p.append_child("draw:frame");
	frame.append_attribute("draw:style-name") = (fPrefix + styleName).c_str();
	char name[32];
	snprintf(name, sizeof(name), "Chart%d", static_cast<int>(fObjects.size()));
	frame.append_attribute("draw:name") = name;
	frame.append_attribute("text:anchor-type") = "as-char";
	frame.append_attribute("svg:width") = points(format.width).c_str();
	frame.append_attribute("svg:height") = points(format.height).c_str();
	pugi::xml_node node = frame.append_child("draw:object");
	node.append_attribute("xlink:href") = ("./" + object.path).c_str();
	node.append_attribute("xlink:type") = "simple";
	node.append_attribute("xlink:show") = "embed";
	node.append_attribute("xlink:actuate") = "onLoad";
	if (chart->AltText()[0] != '\0')
		frame.append_child("svg:desc").text() = chart->AltText();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/odf/src/text/writer.rs (list styles): a label of more
// than one number is text:display-levels with the prefix and suffix of its
// own level; ODF puts a "." between the numbers. A pattern of the kit such
// as "%1.%2." at the second level is two levels, no prefix, "." after.
static bool
pattern_levels(const char* pattern, int32 level, std::string* prefix,
	std::string* suffix, int32* shown)
{
	const char* p = pattern;
	while (*p != '\0' && !(p[0] == '%' && p[1] >= '1' && p[1] <= '9'))
		p++;
	if (*p == '\0')
		return false;
	prefix->assign(pattern, p - pattern);
	int32 first = p[1] - '1';
	int32 last = first;
	p += 2;
	while (p[0] == '.' && p[1] == '%' && p[2] - '1' == last + 1) {
		last++;
		p += 3;
	}
	if (last != level)
		return false;
	suffix->assign(p);
	*shown = last - first + 1;
	return true;
}
// SPDX-SnippetEnd


void
Writer::_ListStyle(pugi::xml_node automatic, int32 id)
{
	// The last is LibreOffice's name for 01, 02 (B_NUMBER_DECIMAL_ZERO);
	// ODF leaves formats past the five to the program.
	static const char* kFormats[] = { "1", "a", "A", "i", "I",
		"01, 02, 03, ..." };
	list_format levels[B_LIST_LEVELS];
	if (fDocument.GetList(id, levels) != B_OK)
		return;
	pugi::xml_node style = automatic.append_child("text:list-style");
	char name[16];
	snprintf(name, sizeof(name), "L%" B_PRId32, id);
	style.append_attribute("style:name") = (fPrefix + name).c_str();
	for (int32 i = 0; i < B_LIST_LEVELS; i++) {
		const list_format& level = levels[i];
		pugi::xml_node node;
		if (level.kind == B_NUMBERED_LIST) {
			node = style.append_child("text:list-level-style-number");
			node.append_attribute("text:level") = static_cast<int>(i) + 1;
			int32 format = level.number_style >= 0
				&& level.number_style <= B_NUMBER_DECIMAL_ZERO
				? level.number_style : 0;
			node.append_attribute("style:num-format") = kFormats[format];
			std::string prefix;
			std::string suffix;
			int32 shown = 1;
			if (level.pattern[0] != '\0'
				&& pattern_levels(level.pattern, i, &prefix, &suffix, &shown)) {
				if (!prefix.empty())
					node.append_attribute("style:num-prefix") = prefix.c_str();
				node.append_attribute("style:num-suffix") = suffix.c_str();
				if (shown > 1)
					node.append_attribute("text:display-levels") = static_cast<int>(shown);
			} else
				node.append_attribute("style:num-suffix") = level.text;
			if (level.start != 1)
				node.append_attribute("text:start-value") = static_cast<int>(level.start);
		} else {
			node = style.append_child("text:list-level-style-bullet");
			node.append_attribute("text:level") = static_cast<int>(i) + 1;
			node.append_attribute("text:bullet-char") = level.text;
		}
		pugi::xml_node properties
			= node.append_child("style:list-level-properties");
		properties.append_attribute("text:list-level-position-and-space-mode")
			= "label-alignment";
		pugi::xml_node alignment
			= properties.append_child("style:list-level-label-alignment");
		alignment.append_attribute("text:label-followed-by") = "listtab";
		alignment.append_attribute("text:list-tab-stop-position")
			= points(level.indent).c_str();
		alignment.append_attribute("fo:text-indent")
			= points(-level.hanging).c_str();
		alignment.append_attribute("fo:margin-left")
			= points(level.indent).c_str();
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// A floating picture's wrap and place in its graphic style (round 7;
// craft-libs odf/src/text/frames.rs, frame_of()).
static void
floating_picture(pugi::xml_node properties, const GraphicStyle& graphic)
{
	static const char* kSides[] = { "parallel", "left", "right", "dynamic" };
	const char* wrap = kSides[graphic.side >= 0 && graphic.side <= 3
		? graphic.side : 0];
	if (graphic.wrap == B_IMAGE_WRAP_TOP_BOTTOM)
		wrap = "none";
	else if (graphic.wrap == B_IMAGE_WRAP_BEHIND
		|| graphic.wrap == B_IMAGE_WRAP_IN_FRONT)
		wrap = "run-through";
	properties.append_attribute("style:wrap") = wrap;
	if (graphic.wrap == B_IMAGE_WRAP_BEHIND)
		properties.append_attribute("style:run-through") = "background";
	else if (graphic.wrap == B_IMAGE_WRAP_IN_FRONT)
		properties.append_attribute("style:run-through") = "foreground";
	else if (graphic.wrap == B_IMAGE_WRAP_TIGHT) {
		properties.append_attribute("style:wrap-contour") = "true";
		properties.append_attribute("style:wrap-contour-mode") = "outside";
	}

	static const char* kAcross[] = { "paragraph-content", "page-content",
		"page" };
	static const char* kDown[] = { "paragraph", "page-content", "page" };
	static const char* kAlignments[] = { "left", "center", "right" };
	bool positioned = (graphic.flags & B_IMAGE_POSITIONED) != 0;
	bool aligned = !positioned || (graphic.flags & B_IMAGE_ALIGNED) != 0;
	int32 alignment = graphic.alignment >= 0 && graphic.alignment <= 2
		? graphic.alignment : 0;
	properties.append_attribute("style:horizontal-pos")
		= aligned ? kAlignments[alignment] : "from-left";
	properties.append_attribute("style:horizontal-rel")
		= kAcross[positioned ? graphic.horizontal : 0];
	properties.append_attribute("style:vertical-pos")
		= positioned ? "from-top" : "top";
	properties.append_attribute("style:vertical-rel")
		= kDown[positioned ? graphic.vertical : 0];
	// Word's distance from the text beside it.
	if (graphic.wrap != B_IMAGE_WRAP_BEHIND
		&& graphic.wrap != B_IMAGE_WRAP_IN_FRONT) {
		properties.append_attribute("fo:margin-left") = "9pt";
		properties.append_attribute("fo:margin-right") = "9pt";
	}
	if ((graphic.flags & B_IMAGE_MOVES_WITH_TEXT) == 0)
		properties.append_attribute("style:flow-with-text") = "false";
}
// SPDX-SnippetEnd


void
Writer::_AutomaticStyles(pugi::xml_node automatic)
{
	for (size_t i = 0; i < fAutomatic.paragraphs.size(); i++) {
		const ParagraphStyle& paragraph = fAutomatic.paragraphs[i];
		pugi::xml_node style = automatic.append_child("style:style");
		char name[16];
		snprintf(name, sizeof(name), "P%d", static_cast<int>(i) + 1);
		style.append_attribute("style:name") = (fPrefix + name).c_str();
		style.append_attribute("style:family") = "paragraph";
		std::string parent = _StyleName(paragraph.attributes.style);
		style.append_attribute("style:parent-style-name")
			= parent.empty() ? "Standard" : parent.c_str();
		if (!paragraph.master.empty()) {
			style.append_attribute("style:master-page-name")
				= paragraph.master.c_str();
		}
		_ParagraphProperties(style, paragraph.attributes, paragraph.mask);
		if (!paragraph.tabs.empty()) {
			pugi::xml_node stops = style.child("style:paragraph-properties")
				.append_child("style:tab-stops");
			static const char* kKind[] = { "left", "center", "right", "char" };
			for (size_t t = 0; t < paragraph.tabs.size(); t++) {
				pugi::xml_node stop = stops.append_child("style:tab-stop");
				stop.append_attribute("style:position")
					= points(paragraph.tabs[t].position).c_str();
				int32 kind = paragraph.tabs[t].kind;
				if (kind < 0 || kind > 3)
					kind = 0;
				stop.append_attribute("style:type") = kKind[kind];
				if (kind == B_TAB_STOP_DECIMAL)
					stop.append_attribute("style:char") = ".";
				if (paragraph.leader) {
					stop.append_attribute("style:leader-style") = "dotted";
					stop.append_attribute("style:leader-text") = ".";
				}
			}
		}
	}
	for (size_t i = 0; i < fAutomatic.text.size(); i++) {
		const TextStyle& text = fAutomatic.text[i];
		pugi::xml_node style = automatic.append_child("style:style");
		char name[16];
		snprintf(name, sizeof(name), "T%d", static_cast<int>(i) + 1);
		style.append_attribute("style:name") = (fPrefix + name).c_str();
		style.append_attribute("style:family") = "text";
		std::string parent = _StyleName(text.attributes.style);
		if (!parent.empty())
			style.append_attribute("style:parent-style-name") = parent.c_str();
		_TextProperties(style, text.attributes, text.mask);
	}
	for (size_t i = 0; i < fAutomatic.lists.size(); i++)
		_ListStyle(automatic, fAutomatic.lists[i]);

	static const char* kVertical[] = { "top", "middle", "bottom" };
	for (size_t i = 0; i < fAutomatic.tables.size(); i++) {
		const TableStyle& table = fAutomatic.tables[i];
		char name[32];
		snprintf(name, sizeof(name), "%sTable%d", fPrefix.c_str(),
			static_cast<int>(i) + 1);
		pugi::xml_node style = automatic.append_child("style:style");
		style.append_attribute("style:name") = name;
		style.append_attribute("style:family") = "table";
		if (!table.master.empty())
			style.append_attribute("style:master-page-name")
				= table.master.c_str();
		pugi::xml_node properties
			= style.append_child("style:table-properties");
		properties.append_attribute("style:width")
			= points(table.width).c_str();
		properties.append_attribute("table:align") = "left";
		for (size_t c = 0; c < table.columns.size(); c++) {
			char column[48];
			snprintf(column, sizeof(column), "%s.C%d", name, static_cast<int>(c) + 1);
			pugi::xml_node columnStyle = automatic.append_child("style:style");
			columnStyle.append_attribute("style:name") = column;
			columnStyle.append_attribute("style:family") = "table-column";
			columnStyle.append_child("style:table-column-properties")
				.append_attribute("style:column-width")
					= points(table.columns[c]).c_str();
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
		// craft-libs crates/odf/src/text/writer/tables.rs: a row of a set
		// height and a row that does not break across pages. The kit's
		// height is a least height (style:min-row-height).
		for (size_t r = 0; r < table.rowHeights.size(); r++) {
			bool mayBreak = r >= table.rowsMayBreak.size()
				|| table.rowsMayBreak[r];
			if (table.rowHeights[r] <= 0 && mayBreak)
				continue;
			char row[48];
			snprintf(row, sizeof(row), "%s.R%d", name, static_cast<int>(r) + 1);
			pugi::xml_node rowStyle = automatic.append_child("style:style");
			rowStyle.append_attribute("style:name") = row;
			rowStyle.append_attribute("style:family") = "table-row";
			pugi::xml_node properties
				= rowStyle.append_child("style:table-row-properties");
			if (table.rowHeights[r] > 0) {
				properties.append_attribute("style:min-row-height")
					= points(table.rowHeights[r]).c_str();
			}
			if (!mayBreak)
				properties.append_attribute("fo:keep-together") = "always";
		}
// SPDX-SnippetEnd
	}
	for (size_t i = 0; i < fAutomatic.cells.size(); i++) {
		const CellStyle& cell = fAutomatic.cells[i];
		char name[16];
		snprintf(name, sizeof(name), "C%d", static_cast<int>(i) + 1);
		pugi::xml_node style = automatic.append_child("style:style");
		style.append_attribute("style:name") = (fPrefix + name).c_str();
		style.append_attribute("style:family") = "table-cell";
		pugi::xml_node properties
			= style.append_child("style:table-cell-properties");
		properties.append_attribute("fo:background-color")
			= cell.shaded ? color(cell.background).c_str() : "transparent";
		properties.append_attribute("fo:padding")
			= points(cell.padding).c_str();
		properties.append_attribute("fo:border-top") = cell.top.c_str();
		properties.append_attribute("fo:border-bottom") = cell.bottom.c_str();
		properties.append_attribute("fo:border-left") = cell.left.c_str();
		properties.append_attribute("fo:border-right") = cell.right.c_str();
		int32 vertical = cell.vertical >= 0 && cell.vertical <= 2
			? cell.vertical : 0;
		properties.append_attribute("style:vertical-align")
			= kVertical[vertical];
	}
	for (size_t i = 0; i < fAutomatic.graphics.size(); i++) {
		const GraphicStyle& graphic = fAutomatic.graphics[i];
		char name[16];
		snprintf(name, sizeof(name), "fr%d", static_cast<int>(i) + 1);
		pugi::xml_node style = automatic.append_child("style:style");
		style.append_attribute("style:name") = (fPrefix + name).c_str();
		style.append_attribute("style:family") = "graphic";
		pugi::xml_node properties
			= style.append_child("style:graphic-properties");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
		if (graphic.watermark) {
			// craft-libs crates/odf/src/text/writer/drawing.rs
			// (watermark): behind the text, in the middle of the page.
			properties.append_attribute("draw:stroke") = "none";
			properties.append_attribute("draw:fill") = "solid";
			properties.append_attribute("draw:fill-color")
				= color(graphic.fill).c_str();
			if (graphic.fill.alpha < 255)
				properties.append_attribute("draw:opacity") = "50%";
			properties.append_attribute("style:run-through") = "background";
			properties.append_attribute("style:wrap") = "run-through";
			properties.append_attribute("style:horizontal-pos") = "center";
			properties.append_attribute("style:horizontal-rel")
				= "page-content";
			properties.append_attribute("style:vertical-pos") = "middle";
			properties.append_attribute("style:vertical-rel")
				= "page-content";
			properties.append_attribute("style:flow-with-text") = "false";
			properties.append_attribute("draw:auto-grow-height") = "false";
			properties.append_attribute("draw:auto-grow-width") = "false";
			continue;
		}
		if (graphic.formula) {
			// craft-libs crates/odf/src/text/writer/drawing.rs (formula):
			// centred on the line, as LibreOffice sets its own formulas.
			properties.append_attribute("style:vertical-pos") = "middle";
			properties.append_attribute("style:vertical-rel") = "text";
			continue;
		}
// SPDX-SnippetEnd
		if (graphic.picture && graphic.wrap != B_IMAGE_WRAP_INLINE
			&& graphic.wrap != B_IMAGE_WRAP_SQUARE_LEFT
			&& graphic.wrap != B_IMAGE_WRAP_SQUARE_RIGHT) {
			floating_picture(properties, graphic);
			continue;
		}
		// style:wrap says where the text goes: beside a picture at the
		// left the text is at its right.
		const char* wrap = "none";
		const char* position = "center";
		if (graphic.wrap == B_IMAGE_WRAP_SQUARE_LEFT) {
			wrap = "right";
			position = "left";
		} else if (graphic.wrap == B_IMAGE_WRAP_SQUARE_RIGHT) {
			wrap = "left";
			position = "right";
		}
		properties.append_attribute("style:wrap") = wrap;
		properties.append_attribute("style:vertical-pos") = "top";
		properties.append_attribute("style:vertical-rel")
			= graphic.wrap == B_IMAGE_WRAP_INLINE ? "baseline" : "paragraph";
		properties.append_attribute("style:horizontal-pos") = position;
		properties.append_attribute("style:horizontal-rel") = "paragraph";
		if (!graphic.shape)
			continue;
		std::string line = color(graphic.line);
		std::string fill = color(graphic.fill);
		if (graphic.frame) {
			// A text box: a frame with a border and a background.
			std::string border = graphic.line.alpha != 0
				&& graphic.lineWidth > 0
				? points(graphic.lineWidth) + " solid " + line : "none";
			properties.append_attribute("fo:border") = border.c_str();
			properties.append_attribute("fo:padding") = "6pt";
			properties.append_attribute("fo:background-color")
				= graphic.fill.alpha != 0 ? fill.c_str() : "transparent";
			properties.append_attribute("draw:fill")
				= graphic.fill.alpha != 0 ? "solid" : "none";
			if (graphic.fill.alpha != 0)
				properties.append_attribute("draw:fill-color") = fill.c_str();
			continue;
		}
		bool stroke = graphic.line.alpha != 0 && graphic.lineWidth > 0;
		properties.append_attribute("draw:stroke") = stroke ? "solid" : "none";
		if (stroke) {
			properties.append_attribute("svg:stroke-color") = line.c_str();
			properties.append_attribute("svg:stroke-width")
				= points(graphic.lineWidth).c_str();
		}
		properties.append_attribute("draw:fill")
			= graphic.fill.alpha != 0 ? "solid" : "none";
		if (graphic.fill.alpha != 0)
			properties.append_attribute("draw:fill-color") = fill.c_str();
		if (graphic.arrow) {
			properties.append_attribute("draw:marker-end") = "Arrow";
			properties.append_attribute("draw:marker-end-width")
				= points(std::max(6.0f, graphic.lineWidth * 4)).c_str();
		}
	}
	// Those kept markup in this file names.
	pugi::xml_node kept = fKeptStyles.document_element();
	for (pugi::xml_node style = kept.first_child(); style;
			style = style.next_sibling())
		automatic.append_copy(style);
	fKeptStyles.reset();
	fKeptStyles.append_child("styles");
}


// #pragma mark - kept as read


//! Whether a package entry or folder of that name is kept or written.
bool
Writer::_Taken(const std::string& path) const
{
	std::string folder = path + "/";
	std::set<std::string>::const_iterator kept
		= fKeptNames.lower_bound(path);
	for (; kept != fKeptNames.end() && kept->compare(0, path.size(), path)
			== 0; kept++) {
		if (*kept == path || kept->compare(0, folder.size(), folder) == 0)
			return true;
	}
	for (size_t i = 0; i < fObjects.size(); i++) {
		if (fObjects[i].path == path)
			return true;
	}
	for (size_t i = 0; i < fPictures.size(); i++) {
		if (fPictures[i].path == path)
			return true;
	}
	return false;
}


static bool
ends_with(const char* text, const char* end)
{
	size_t length = strlen(text);
	size_t endLength = strlen(end);
	return length >= endLength
		&& strcmp(text + length - endLength, end) == 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/odf/src/text/kept.rs: kept markup goes back with the
// automatic styles it names, under names of their own so that they cannot
// meet the writer's.

//! Gives every attribute that names a style in `renamed` its new name.
static void
rename_styles(pugi::xml_node node, const std::map<std::string,
	std::string>& renamed, int32 depth)
{
	if (depth > kMaxNestingDepth)
		return;
	for (pugi::xml_attribute attribute = node.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		const char* name = attribute.name();
		if (!ends_with(name, "style-name") && strcmp(name, "style:name") != 0)
			continue;
		std::map<std::string, std::string>::const_iterator found
			= renamed.find(attribute.value());
		if (found != renamed.end())
			attribute = found->second.c_str();
	}
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_element)
			rename_styles(child, renamed, depth + 1);
	}
}


/*!	A kept piece's OpenDocument markup, as read, into `parent`, and its
	automatic styles into the file being written. False when it has none
	(it came from another format).
*/
bool
Writer::_KeptMarkup(pugi::xml_node parent, int32 id)
{
	BString markup;
	if (!fDocument.GetKeptMarkup(id, "odt", &markup, NULL))
		return false;
	pugi::xml_document xml;
	if (!xml.load_buffer(markup.String(), markup.Length(),
			pugi::parse_default | pugi::parse_ws_pcdata,
			pugi::encoding_utf8))
		return false;
	pugi::xml_node kept = xml.document_element();
	if (!kept)
		return false;

	char prefix[32];
	snprintf(prefix, sizeof(prefix), "%sK%d_", fPrefix.c_str(), static_cast<int>(id));
	std::map<std::string, std::string> renamed;
	pugi::xml_node styles = kept.child("r5:styles");
	for (pugi::xml_node style = styles.first_child(); style;
			style = style.next_sibling()) {
		const char* name = style.attribute("style:name").value();
		if (name[0] != '\0')
			renamed[name] = prefix + std::string(name);
	}
	rename_styles(kept, renamed, 0);

	// The namespaces it was read with, on the root of the file.
	pugi::xml_node root = parent.root().first_child();
	while (root && root.type() != pugi::node_element)
		root = root.next_sibling();
	for (pugi::xml_attribute attribute = kept.first_attribute(); attribute;
			attribute = attribute.next_attribute()) {
		if (strncmp(attribute.name(), "xmlns", 5) == 0
			&& !root.attribute(attribute.name()))
			root.append_attribute(attribute.name()) = attribute.value();
	}
	pugi::xml_node into = fKeptStyles.document_element();
	for (pugi::xml_node style = styles.first_child(); style;
			style = style.next_sibling()) {
		bool known = false;
		const char* name = style.attribute("style:name").value();
		for (pugi::xml_node other = into.first_child(); other && !known;
				other = other.next_sibling())
			known = strcmp(other.attribute("style:name").value(), name) == 0;
		if (!known)
			into.append_copy(style);
	}
	for (pugi::xml_node child = kept.first_child(); child;
			child = child.next_sibling()) {
		if (child != styles)
			parent.append_copy(child);
	}
	return true;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// craft-libs crates/odf/src/text/writer/drawing.rs (watermark),
// crates/odf/src/text/frames.rs (transform_attr) and
// crates/wordmodel/src/settings.rs (Watermark::frame): the watermark is a
// fontwork shape in the header, behind the text and centred on the page's
// text area, turned 45 degrees when diagonal; its text is stretched to it.
void
Writer::_Watermark(pugi::xml_node header, const page_setup& page)
{
	watermark_format format;
	std::string text = fDocument.Watermark(&format);
	if (text.find_first_not_of(" \t") == std::string::npos)
		return;
	int32 characters = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if ((text[i] & 0xc0) != 0x80)
			characters++;
	}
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
	float areaWidth = page.width - page.left_margin - page.right_margin;
	float areaHeight = page.height - page.top_margin - page.bottom_margin;
	if (areaWidth <= 0)
		areaWidth = width;
	if (areaHeight <= 0)
		areaHeight = height;
	float x = (areaWidth - width) / 2;
	float y = (areaHeight - height) / 2;

	GraphicStyle graphic;
	graphic.watermark = true;
	graphic.fill = format.color;
	fAutomatic.graphics.push_back(graphic);
	char styleName[16];
	snprintf(styleName, sizeof(styleName), "fr%d",
		static_cast<int>(fAutomatic.graphics.size()));

	pugi::xml_node paragraph = header.child("text:p");
	if (!paragraph)
		paragraph = header.prepend_child("text:p");
	pugi::xml_node shape = paragraph.prepend_child("draw:custom-shape");
	shape.append_attribute("text:anchor-type") = "char";
	shape.append_attribute("draw:z-index") = "0";
	char name[48];
	snprintf(name, sizeof(name), "PowerPlusWaterMarkObject%d",
		(int)++fWatermarkCount);
	shape.append_attribute("draw:name") = name;
	shape.append_attribute("draw:style-name") = (fPrefix + styleName).c_str();
	shape.append_attribute("svg:width") = points(width).c_str();
	shape.append_attribute("svg:height") = points(height).c_str();
	if (diagonal) {
		// The corner that ends up where the centre stays put.
		float angle = static_cast<float>(M_PI) / 4;
		float halfWidth = width / 2;
		float halfHeight = height / 2;
		float tx = x + halfWidth - (cosf(angle) * halfWidth
			+ sinf(angle) * halfHeight);
		float ty = y + halfHeight - (-sinf(angle) * halfWidth
			+ cosf(angle) * halfHeight);
		char transform[128];
		snprintf(transform, sizeof(transform),
			"rotate (%.6f) translate (%s %s)", angle, points(tx).c_str(),
			points(ty).c_str());
		shape.append_attribute("draw:transform") = transform;
	} else {
		shape.append_attribute("svg:x") = points(x).c_str();
		shape.append_attribute("svg:y") = points(y).c_str();
	}
	pugi::xml_node line = shape.append_child("text:p");
	character_attributes look = fDocument.DefaultAttributes();
	uint32 mask = B_CHARACTER_COLOR;
	look.color = format.color;
	look.color.alpha = 255;
	if (format.family[0] != '\0') {
		strlcpy(look.family, format.family, sizeof(look.family));
		mask |= B_CHARACTER_FAMILY;
	}
	pugi::xml_node span = line.append_child("text:span");
	span.append_attribute("text:style-name") = _TextStyle(look, mask).c_str();
	span.text() = text.c_str();
	pugi::xml_node geometry = shape.append_child("draw:enhanced-geometry");
	geometry.append_attribute("svg:viewBox") = "0 0 21600 21600";
	geometry.append_attribute("draw:text-areas") = "0 0 21600 21600";
	geometry.append_attribute("draw:text-path") = "true";
	geometry.append_attribute("draw:type") = "fontwork-plain-text";
	geometry.append_attribute("draw:enhanced-path")
		= "M 0 0 L 21600 0 N M 0 21600 L 21600 21600 N";
}
// SPDX-SnippetEnd


void
Writer::_NamedStyles(pugi::xml_node styles)
{
	for (int32 i = 0; i < fDocument.CountStyles(); i++) {
		const BStyle* source = fDocument.StyleAt(i);
		bool paragraph = source->Kind() == B_PARAGRAPH_STYLE_KIND;
		pugi::xml_node style = styles.append_child("style:style");
		style.append_attribute("style:name")
			= _StyleName(source->ID()).c_str();
		style.append_attribute("style:display-name") = source->Name();
		style.append_attribute("style:family")
			= paragraph ? "paragraph" : "text";
		std::string parent = _StyleName(source->BasedOn());
		if (!parent.empty())
			style.append_attribute("style:parent-style-name") = parent.c_str();
		else if (paragraph)
			style.append_attribute("style:parent-style-name") = "Standard";
		std::string next = _StyleName(source->Next());
		if (paragraph && !next.empty())
			style.append_attribute("style:next-style-name") = next.c_str();
		if (paragraph) {
			style.append_attribute("style:class") = "text";
			_ParagraphProperties(style, source->ParagraphAttributes(),
				source->ParagraphMask());
		}
		if ((source->CharacterMask() & B_CHARACTER_FAMILY) != 0)
			_AddFamily(_Family(source->CharacterAttributes()));
		_TextProperties(style, source->CharacterAttributes(),
			source->CharacterMask());
	}
}


void
Writer::_PageLayout(pugi::xml_node automatic, const char* name,
	const page_setup& page)
{
	pugi::xml_node layout = automatic.append_child("style:page-layout");
	layout.append_attribute("style:name") = name;
	pugi::xml_node properties
		= layout.append_child("style:page-layout-properties");
	properties.append_attribute("fo:page-width") = points(page.width).c_str();
	properties.append_attribute("fo:page-height")
		= points(page.height).c_str();
	properties.append_attribute("style:print-orientation")
		= page.orientation == B_PAGE_LANDSCAPE ? "landscape" : "portrait";
	properties.append_attribute("fo:margin-top")
		= points(page.top_margin).c_str();
	properties.append_attribute("fo:margin-bottom")
		= points(page.bottom_margin).c_str();
	properties.append_attribute("fo:margin-left")
		= points(page.left_margin).c_str();
	properties.append_attribute("fo:margin-right")
		= points(page.right_margin).c_str();
	if (page.columns > 1) {
		pugi::xml_node columns = properties.append_child("style:columns");
		columns.append_attribute("fo:column-count") = static_cast<int>(page.columns);
		columns.append_attribute("fo:column-gap")
			= points(page.column_spacing).c_str();
	}
}


void
Writer::_Note(pugi::xml_node parent, int32 id)
{
	bool endnote = fDocument.NoteKind(id) == B_ENDNOTE;
	std::map<int32, std::string>::iterator found = fNoteCitations.find(id);
	std::string citation;
	if (found != fNoteCitations.end())
		citation = found->second;
	else {
		int32 number = ++fNoteCounts[endnote ? 1 : 0];
		static const char* kDigits[] = { "m", "cm", "d", "cd", "c", "xc",
			"l", "xl", "x", "ix", "v", "iv", "i" };
		static const int32 kValues[] = { 1000, 900, 500, 400, 100, 90, 50,
			40, 10, 9, 5, 4, 1 };
		if (endnote) {
			for (int32 i = 0; i < 13; i++) {
				while (number >= kValues[i]) {
					citation += kDigits[i];
					number -= kValues[i];
				}
			}
		} else
			citation = std::to_string(number);
		fNoteCitations[id] = citation;
	}
	pugi::xml_node note = parent.append_child("text:note");
	char name[32];
	snprintf(name, sizeof(name), "%s%d", endnote ? "edn" : "ftn", static_cast<int>(id));
	note.append_attribute("text:id") = name;
	note.append_attribute("text:note-class") = endnote ? "endnote"
		: "footnote";
	note.append_child("text:note-citation").text().set(citation.c_str());
	_Flow(note.append_child("text:note-body"), fDocument.NoteAt(id));
}


void
Writer::_Contents(pugi::xml_node parent, const BContentsBlock* contents)
{
	// With the headings it lists, so a program that does not make the
	// table again shows it too.
	char name[32];
	snprintf(name, sizeof(name), "Table of Contents%d",
		(int)++fContentsCount);
	const contents_format& format = contents->Format();
	pugi::xml_node table = parent.append_child("text:table-of-content");
	table.append_attribute("text:name") = name;
	table.append_attribute("text:protected") = "true";
	pugi::xml_node source = table.append_child("text:table-of-content-source");
	source.append_attribute("text:outline-level") = static_cast<int>(format.levels);
	source.append_attribute("text:use-index-source-styles") = "true";
	if ((format.flags & B_CONTENTS_LINKS) == 0)
		source.append_attribute("text:use-outline-level") = "false";
	source.append_child("text:index-title-template").text().set(
		contents->Title());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
	// An entry per level as LibreOffice makes it: the text, a right tab
	// with dots and the page number (the entry template of craft-libs
	// odf/src/text/writer/indexes.rs).
	bool numbers = (format.flags & B_CONTENTS_PAGE_NUMBERS) != 0;
	bool dots = (format.flags & B_CONTENTS_DOT_LEADERS) != 0;
	const page_setup& page = fDocument.SectionAt(0)->PageSetup();
	float width = page.width - page.left_margin - page.right_margin;
	std::vector<std::string> levelStyles;
	for (int32 level = 1; level <= format.levels; level++) {
		paragraph_attributes indent;
		default_paragraph_attributes(&indent);
		indent.left_indent = (level - 1) * 18.0f;
		std::vector<tab_stop> stops;
		if (numbers) {
			// LibreOffice counts a tab from the indent.
			tab_stop stop = { width - indent.left_indent, B_TAB_STOP_RIGHT };
			stops.push_back(stop);
		}
		levelStyles.push_back(_ParagraphStyle(indent, B_PARAGRAPH_LEFT_INDENT,
			std::string(), &stops, dots));
		pugi::xml_node entryTemplate = source.append_child(
			"text:table-of-content-entry-template");
		entryTemplate.append_attribute("text:outline-level") = static_cast<int>(level);
		entryTemplate.append_attribute("text:style-name")
			= levelStyles.back().c_str();
		entryTemplate.append_child("text:index-entry-text");
		if (numbers) {
			pugi::xml_node tab = entryTemplate.append_child(
				"text:index-entry-tab-stop");
			tab.append_attribute("style:type") = "right";
			if (dots)
				tab.append_attribute("style:leader-char") = ".";
			entryTemplate.append_child("text:index-entry-page-number");
		}
	}
// SPDX-SnippetEnd
	for (int32 level = 1; level <= format.levels; level++) {
		char headingName[16];
		snprintf(headingName, sizeof(headingName), "Heading %d", static_cast<int>(level));
		const BStyle* style = fDocument.FindStyle(headingName,
			B_PARAGRAPH_STYLE_KIND);
		if (style == NULL)
			continue;
		pugi::xml_node styles = source.append_child(
			"text:index-source-styles");
		styles.append_attribute("text:outline-level") = static_cast<int>(level);
		styles.append_child("text:index-source-style")
			.append_attribute("text:style-name")
				= _StyleName(style->ID()).c_str();
	}
	pugi::xml_node body = table.append_child("text:index-body");
	if (contents->Title()[0] != '\0') {
		pugi::xml_node title = body.append_child("text:index-title");
		title.append_attribute("text:name") = (std::string(name) + "_Head")
			.c_str();
		title.append_child("text:p").text().set(contents->Title());
	}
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
			std::string text(heading->Text());
			for (size_t at; (at = text.find("\xef\xbf\xbc"))
					!= std::string::npos;)
				text.erase(at, 3);
			pugi::xml_node entry = body.append_child("text:p");
			entry.append_attribute("text:style-name")
				= levelStyles[level - 1].c_str();
			entry.append_child(pugi::node_pcdata).set_value(text.c_str());
			std::map<std::pair<int32, int32>, int32>::const_iterator shown
				= fHeadingPages.find(std::make_pair(s, b));
			if (numbers && shown != fHeadingPages.end()) {
				// The page Writan laid out (#4834).
				entry.append_child("text:tab");
				entry.append_child(pugi::node_pcdata).set_value(
					std::to_string(shown->second).c_str());
			}
		}
	}
}


// #pragma mark - tracked changes and comments (round 6)


static std::string
odf_time(time_t when)
{
	if (when <= 0)
		when = time(NULL);
	struct tm parts;
	gmtime_r(&when, &parts);
	char text[32];
	strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S", &parts);
	return text;
}


//! A text:changed-region for `change`; its ID. `kind` is the insertion,
//! deletion or format change in it.
std::string
Writer::_ChangeRegion(int32 change, uint32 what, pugi::xml_node* kind)
{
	char id[16];
	snprintf(id, sizeof(id), "ct%d", (int)++fRegionCount);
	BString author;
	time_t when = 0;
	fDocument.GetChange(change, NULL, &author, &when);
	pugi::xml_node region = fChangesXML.document_element()
		.append_child("text:changed-region");
	region.append_attribute("xml:id") = id;
	region.append_attribute("text:id") = id;
	pugi::xml_node node = region.append_child(what == B_CHANGE_DELETE
		? "text:deletion" : what == B_CHANGE_INSERT ? "text:insertion"
			: "text:format-change");
	pugi::xml_node info = node.append_child("office:change-info");
	info.append_child("dc:creator").text().set(author.String());
	info.append_child("dc:date").text().set(odf_time(when).c_str());
	if (kind != NULL)
		*kind = node;
	return id;
}


static void
annotation_content(pugi::xml_node annotation, const BString& author,
	time_t when, const BString& text)
{
	annotation.append_child("dc:creator").text().set(author.String());
	annotation.append_child("dc:date").text().set(odf_time(when).c_str());
	std::string all = text.String();
	size_t start = 0;
	do {
		size_t end = all.find('\n', start);
		if (end == std::string::npos)
			end = all.size();
		annotation.append_child("text:p").text().set(
			all.substr(start, end - start).c_str());
		start = end + 1;
	} while (start <= all.size());
}


/*!	A comment as office:annotation with its replies after it
	(loext:parent-name), and its end.
*/
void
Writer::_Annotation(pugi::xml_node parent, const character_attributes& a)
{
	BString author;
	BString text;
	time_t when = 0;
	bool resolved = false;
	if (fDocument.GetComment(a.field_target, &author, &when, &text, NULL,
			&resolved) != B_OK)
		return;
	char name[32];
	snprintf(name, sizeof(name), "__Annotation__%d", static_cast<int>(a.field_target));
	if (a.field == B_FIELD_COMMENT_END) {
		parent.append_child("office:annotation-end")
			.append_attribute("office:name") = name;
		return;
	}
	pugi::xml_node annotation = parent.append_child("office:annotation");
	annotation.append_attribute("office:name") = name;
	if (resolved)
		annotation.append_attribute("loext:resolved") = "true";
	annotation_content(annotation, author, when, text);
	for (int32 i = 0; i < fDocument.CountComments(); i++) {
		int32 reply = fDocument.CommentIDAt(i);
		int32 replyParent = 0;
		BString replyAuthor;
		BString replyText;
		time_t replyWhen = 0;
		if (fDocument.GetComment(reply, &replyAuthor, &replyWhen, &replyText,
				&replyParent, NULL) != B_OK || replyParent != a.field_target)
			continue;
		char replyName[32];
		snprintf(replyName, sizeof(replyName), "__Annotation__%d",
			static_cast<int>(reply));
		pugi::xml_node node = parent.append_child("office:annotation");
		node.append_attribute("office:name") = replyName;
		node.append_attribute("loext:parent-name") = name;
		annotation_content(node, replyAuthor, replyWhen, replyText);
	}
}


//! The master page of section `index`'s first page.
static std::string
first_master_name(int32 index)
{
	if (index == 0)
		return "First_20_Page";
	char name[16];
	snprintf(name, sizeof(name), "S%dF", static_cast<int>(index) + 1);
	return name;
}


std::string
Writer::_Content()
{
	pugi::xml_document xml;
	pugi::xml_node root = xml.append_child("office:document-content");
	add_namespaces(root);

	// The declarations and styles come before the body, but the body
	// collects them: fill them in after it.
	pugi::xml_node faces = root.append_child("office:font-face-decls");
	pugi::xml_node automatic = root.append_child("office:automatic-styles");
	pugi::xml_node body = root.append_child("office:body")
		.append_child("office:text");
	for (int32 s = 0; s < fDocument.CountSections(); s++) {
		// A section after the first starts on its own master page; one
		// with a different first page on its first-page master.
		if ((fDocument.SectionAt(s)->PageSetup().flags & B_PAGE_TITLE) != 0)
			fNextMaster = first_master_name(s);
		else if (s > 0) {
			char master[16];
			snprintf(master, sizeof(master), "S%d", static_cast<int>(s) + 1);
			fNextMaster = master;
		}
		_Flow(body, fDocument.FlowAt(s, B_BODY_FLOW));
	}
	fNextMaster.clear();
	// An inserted paragraph end at the end of the text has no paragraph to
	// end in.
	if (!fPendingEnd.empty() && fPendingStart)
		fPendingStart.parent().remove_child(fPendingStart);
	fPendingEnd.clear();
	pugi::xml_node changes = fChangesXML.document_element();
	if (fDocument.TrackChanges() || changes.first_child()) {
		changes.append_attribute("text:track-changes")
			= fDocument.TrackChanges() ? "true" : "false";
		body.prepend_copy(changes);
	}

	_FontFaces(faces);
	_AutomaticStyles(automatic);
	return save(xml);
}


std::string
Writer::_Styles()
{
	pugi::xml_document xml;
	pugi::xml_node root = xml.append_child("office:document-styles");
	add_namespaces(root);
	pugi::xml_node faces = root.append_child("office:font-face-decls");

	pugi::xml_node styles = root.append_child("office:styles");
	pugi::xml_node defaults = styles.append_child("style:default-style");
	defaults.append_attribute("style:family") = "paragraph";
	const character_attributes& text = fDocument.DefaultAttributes();
	// The Document Kit's default paragraph (1.15 lines, 8 pt after) is the
	// base of every style, so it is the default style here too.
	paragraph_attributes paragraphDefaults;
	default_paragraph_attributes(&paragraphDefaults);
	_ParagraphProperties(defaults, paragraphDefaults, B_PARAGRAPH_ALL);
	_TextProperties(defaults, text, text.highlight.alpha != 0
		? B_CHARACTER_ALL : B_CHARACTER_ALL & ~B_CHARACTER_HIGHLIGHT);
	// The document's hyphenation is the default of every paragraph.
	if (fDocument.Hyphenation()) {
		defaults.child("style:text-properties")
			.append_attribute("fo:hyphenate") = "true";
	}
	pugi::xml_node standard = styles.append_child("style:style");
	standard.append_attribute("style:name") = "Standard";
	standard.append_attribute("style:family") = "paragraph";
	standard.append_attribute("style:class") = "text";
	// The head of an arrow (draw:marker-end="Arrow").
	pugi::xml_node marker = styles.append_child("draw:marker");
	marker.append_attribute("draw:name") = "Arrow";
	marker.append_attribute("svg:viewBox") = "0 0 20 30";
	marker.append_attribute("svg:d") = "M10 0l-10 30h20z";
	_NamedStyles(styles);

	page_setup page;
	default_page_setup(&page, false);
	if (fDocument.CountSections() > 0)
		page = fDocument.SectionAt(0)->PageSetup();
	pugi::xml_node automatic = root.append_child("office:automatic-styles");
	pugi::xml_node masters = root.append_child("office:master-styles");

	// A page layout and a master page for each section, the first one
	// "Standard"; the headers and footers with their own automatic styles
	// in this file.
	AutomaticStyles content = fAutomatic;
	fAutomatic = AutomaticStyles();
	fPrefix = "M";
	int32 sections = std::max<int32>(1, fDocument.CountSections());
	for (int32 s = 0; s < sections; s++) {
		page_setup sectionPage = page;
		if (s < fDocument.CountSections())
			sectionPage = fDocument.SectionAt(s)->PageSetup();
		char layoutName[16];
		snprintf(layoutName, sizeof(layoutName), "pm%d", static_cast<int>(s) + 1);
		_PageLayout(automatic, layoutName, sectionPage);
		char masterName[16];
		snprintf(masterName, sizeof(masterName), "S%d", static_cast<int>(s) + 1);
		pugi::xml_node master = masters.append_child("style:master-page");
		master.append_attribute("style:name") = s == 0 ? "Standard"
			: masterName;
		master.append_attribute("style:page-layout-name") = layoutName;
		if (s >= fDocument.CountSections())
			continue;
		// A watermark is in the headers: every page gets one.
		bool watermark = fDocument.Watermark()[0] != '\0';
		if ((sectionPage.flags & B_PAGE_HEADER) != 0 || watermark) {
			pugi::xml_node header = master.append_child("style:header");
			if ((sectionPage.flags & B_PAGE_HEADER) != 0)
				_Flow(header, fDocument.FlowAt(s, B_HEADER_FLOW));
			_Watermark(header, sectionPage);
		}
		if ((sectionPage.flags & B_PAGE_FOOTER) != 0)
			_Flow(master.append_child("style:footer"),
				fDocument.FlowAt(s, B_FOOTER_FLOW));
		if ((sectionPage.flags & B_PAGE_EVEN) != 0) {
			pugi::xml_node header = master.append_child("style:header-left");
			_Flow(header, fDocument.FlowAt(s, B_HEADER_EVEN_FLOW));
			_Watermark(header, sectionPage);
			_Flow(master.append_child("style:footer-left"),
				fDocument.FlowAt(s, B_FOOTER_EVEN_FLOW));
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
		// craft-libs crates/odf/src/text/import.rs (first_pages) reads a
		// master page followed by another as a different first page. Word
		// refuses the file with style:header-first (ODF 1.3) and reads this.
		if ((sectionPage.flags & B_PAGE_TITLE) != 0) {
			std::string firstName = first_master_name(s);
			pugi::xml_node first = masters.append_child("style:master-page");
			first.append_attribute("style:name") = firstName.c_str();
			if (s == 0)
				first.append_attribute("style:display-name") = "First Page";
			first.append_attribute("style:page-layout-name") = layoutName;
			first.append_attribute("style:next-style-name")
				= master.attribute("style:name").value();
			pugi::xml_node header = first.append_child("style:header");
			_Flow(header, fDocument.FlowAt(s, B_HEADER_FIRST_FLOW));
			_Watermark(header, sectionPage);
			_Flow(first.append_child("style:footer"),
				fDocument.FlowAt(s, B_FOOTER_FIRST_FLOW));
		}
// SPDX-SnippetEnd
	}
	_AutomaticStyles(automatic);
	fPrefix = "";
	fAutomatic = content;

	_FontFaces(faces);
	return save(xml);
}


std::string
Writer::_Meta()
{
	pugi::xml_document xml;
	pugi::xml_node root = xml.append_child("office:document-meta");
	root.append_attribute("xmlns:office") = kOffice;
	root.append_attribute("xmlns:meta") = kMeta;
	root.append_attribute("xmlns:dc") = kDc;
	root.append_attribute("office:version") = "1.3";
	pugi::xml_node meta = root.append_child("office:meta");
	meta.append_child("meta:generator").text().set("R5 Writan");
	if (fDocument.Title()[0] != '\0')
		meta.append_child("dc:title").text().set(fDocument.Title());
	if (fDocument.Author()[0] != '\0') {
		meta.append_child("meta:initial-creator").text().set(
			fDocument.Author());
		meta.append_child("dc:creator").text().set(fDocument.Author());
	}
	if (fDocument.Language()[0] != '\0')
		meta.append_child("dc:language").text().set(fDocument.Language());
	if (fDocument.Subject()[0] != '\0')
		meta.append_child("dc:subject").text().set(fDocument.Subject());
	if (fDocument.Keywords()[0] != '\0') {
		BString words(fDocument.Keywords());
		int32 start = 0;
		while (start < words.Length()) {
			int32 comma = words.FindFirst(',', start);
			if (comma < 0)
				comma = words.Length();
			BString word;
			words.CopyInto(word, start, comma - start);
			word.Trim();
			if (word.Length() > 0)
				meta.append_child("meta:keyword").text().set(word.String());
			start = comma + 1;
		}
	}
	return save(xml);
}


std::set<std::string>
Writer::_OwnNames() const
{
	std::set<std::string> taken;
	taken.insert("mimetype");
	taken.insert("content.xml");
	taken.insert("styles.xml");
	taken.insert("meta.xml");
	taken.insert("META-INF/manifest.xml");
	for (size_t i = 0; i < fPictures.size(); i++)
		taken.insert(fPictures[i].path);
	for (size_t i = 0; i < fObjects.size(); i++)
		taken.insert(fObjects[i].path + "/content.xml");
	return taken;
}


std::string
Writer::_Manifest()
{
	pugi::xml_document xml;
	pugi::xml_node root = xml.append_child("manifest:manifest");
	root.append_attribute("xmlns:manifest") = kManifest;
	root.append_attribute("manifest:version") = "1.3";
	struct { const char* path; const char* type; } kEntries[] = {
		{ "/", ODT_MIME_TYPE },
		{ "content.xml", "text/xml" },
		{ "styles.xml", "text/xml" },
		{ "meta.xml", "text/xml" }
	};
	for (size_t i = 0; i < sizeof(kEntries) / sizeof(kEntries[0]); i++) {
		pugi::xml_node entry = root.append_child("manifest:file-entry");
		entry.append_attribute("manifest:full-path") = kEntries[i].path;
		entry.append_attribute("manifest:media-type") = kEntries[i].type;
		if (i == 0)
			entry.append_attribute("manifest:version") = "1.3";
	}
	for (size_t i = 0; i < fPictures.size(); i++) {
		pugi::xml_node entry = root.append_child("manifest:file-entry");
		entry.append_attribute("manifest:full-path")
			= fPictures[i].path.c_str();
		entry.append_attribute("manifest:media-type")
			= fPictures[i].mimeType.c_str();
	}
	for (size_t i = 0; i < fObjects.size(); i++) {
		pugi::xml_node entry = root.append_child("manifest:file-entry");
		entry.append_attribute("manifest:full-path")
			= (fObjects[i].path + "/").c_str();
		entry.append_attribute("manifest:media-type") = fObjects[i].mimeType;
		entry.append_attribute("manifest:version") = "1.3";
		entry = root.append_child("manifest:file-entry");
		entry.append_attribute("manifest:full-path")
			= (fObjects[i].path + "/content.xml").c_str();
		entry.append_attribute("manifest:media-type") = "text/xml";
	}
	// Review 4.20: a kept entry is listed only when it is written.
	std::set<std::string> taken = _OwnNames();
	for (int32 i = 0; i < fDocument.CountKeptParts(); i++) {
		BString format;
		BString path;
		BString type;
		if (fDocument.GetKeptPart(i, &format, &path, &type, NULL, NULL, NULL)
				!= B_OK || format != "odt" || type.Length() == 0)
			continue;
		bool folder = path.ByteAt(path.Length() - 1) == '/';
		BString name(path);
		if (folder)
			name.Truncate(name.Length() - 1);
		if (!is_safe_part_name(name.String())
			|| !taken.insert(path.String()).second)
			continue;
		pugi::xml_node entry = root.append_child("manifest:file-entry");
		entry.append_attribute("manifest:full-path") = path.String();
		entry.append_attribute("manifest:media-type") = type.String();
	}
	return save(xml);
}


status_t
Writer::Write(BPositionIO& target)
{
	// content.xml first: it collects the families styles.xml declares.
	std::string content = _Content();
	std::string styles = _Styles();
	std::string meta = _Meta();
	std::string manifest = _Manifest();

	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	if (!mz_zip_writer_init_heap(&zip, 0, 64 * 1024))
		return B_NO_MEMORY;
	// "mimetype" first and stored, so the type is readable at a fixed
	// place (ODF 1.3 part 2, 3.3). Every name here is ASCII. The local
	// header carries the real sizes. Word refuses a stored entry whose
	// version-needed field is 0; miniz now writes 20.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
	// SPDX-License-Identifier: MIT
	// WordCraft crates/validate/tests/common/raw_zip.rs writes a stored
	// entry at version 20 with the sizes in the local header.
	const mz_uint packed = MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE
		| MZ_ZIP_FLAG_ASCII_FILENAME;
	bool ok = mz_zip_writer_add_mem_ex_v2(&zip, "mimetype", ODT_MIME_TYPE,
			strlen(ODT_MIME_TYPE), NULL, 0, MZ_NO_COMPRESSION | packed,
			0, 0, NULL, NULL, 0, NULL, 0)
		&& mz_zip_writer_add_mem_ex_v2(&zip, "content.xml", content.data(),
			content.size(), NULL, 0, MZ_DEFAULT_LEVEL | packed,
			0, 0, NULL, NULL, 0, NULL, 0)
		&& mz_zip_writer_add_mem_ex_v2(&zip, "styles.xml", styles.data(),
			styles.size(), NULL, 0, MZ_DEFAULT_LEVEL | packed,
			0, 0, NULL, NULL, 0, NULL, 0)
		&& mz_zip_writer_add_mem_ex_v2(&zip, "meta.xml", meta.data(),
			meta.size(), NULL, 0, MZ_DEFAULT_LEVEL | packed,
			0, 0, NULL, NULL, 0, NULL, 0)
		&& mz_zip_writer_add_mem_ex_v2(&zip, "META-INF/manifest.xml",
			manifest.data(), manifest.size(), NULL, 0,
			MZ_DEFAULT_LEVEL | packed, 0, 0, NULL, NULL, 0, NULL, 0);
	// Pictures are mostly compressed already.
	for (size_t i = 0; ok && i < fPictures.size(); i++) {
		ok = mz_zip_writer_add_mem_ex_v2(&zip, fPictures[i].path.c_str(),
			fPictures[i].data, fPictures[i].size, NULL, 0,
			MZ_NO_COMPRESSION | packed, 0, 0, NULL, NULL, 0, NULL, 0);
	}
	for (size_t i = 0; ok && i < fObjects.size(); i++) {
		std::string path = fObjects[i].path + "/content.xml";
		ok = mz_zip_writer_add_mem_ex_v2(&zip, path.c_str(),
			fObjects[i].content.data(), fObjects[i].content.size(), NULL, 0,
			MZ_DEFAULT_LEVEL | packed, 0, 0, NULL, NULL, 0, NULL, 0);
	}
	// SPDX-SnippetEnd
	// The entries kept as read; a folder only has its manifest line. A
	// name that leaves the package, or one already written, is left out.
	std::set<std::string> taken = _OwnNames();
	for (int32 i = 0; ok && i < fDocument.CountKeptParts(); i++) {
		BString format;
		BString path;
		const void* data;
		size_t size;
		if (fDocument.GetKeptPart(i, &format, &path, NULL, NULL, &data,
				&size) != B_OK || format != "odt"
			|| path.ByteAt(path.Length() - 1) == '/'
			|| !is_safe_part_name(path.String())
			|| !taken.insert(path.String()).second)
			continue;
		mz_uint flags = packed;
		for (int32 c = 0; c < path.Length(); c++) {
			if (static_cast<uint8>(path.ByteAt(c)) >= 0x80)
				flags &= ~MZ_ZIP_FLAG_ASCII_FILENAME;
		}
		ok = mz_zip_writer_add_mem_ex_v2(&zip, path.String(),
			data != NULL ? data : "", size, NULL, 0,
			MZ_DEFAULT_LEVEL | flags, 0, 0, NULL, NULL, 0, NULL, 0);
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

}	// namespace


status_t
document_to_odt(const BDocument& document, BPositionIO& target,
	const BMessage* pages)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Writer writer(document);
	writer.SetPages(pages);
	return writer.Write(target);
}
