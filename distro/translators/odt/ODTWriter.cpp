/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Writes a Document Kit document as OpenDocument text (ODF 1.3, parts 2
 * and 3): the package with "mimetype" first and stored, the manifest,
 * content.xml with an automatic style per distinct paragraph and text
 * look, styles.xml with the default style and the page layout, and
 * meta.xml.
 */


#include "ODT.h"

#include <String.h>

#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/TextRun.h>

#include <map>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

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
static const char* kManifest
	= "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0";


static std::string
points(float value)
{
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
	root.append_attribute("office:version") = "1.3";
}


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
	xml.save(writer, "", pugi::format_raw, pugi::encoding_utf8);
	return writer.text;
}


static bool
same_text(const character_attributes& a, const character_attributes& b)
{
	return a == b;
}


static bool
same_paragraph(const paragraph_attributes& a, const paragraph_attributes& b)
{
	return a == b;
}


class Writer {
public:
								Writer(const BDocument& document);

			status_t			Write(BPositionIO& target);

private:
			std::string			_Family(const character_attributes& a) const;
			int32				_TextStyle(const character_attributes& a);
			int32				_ParagraphStyle(const paragraph_attributes& a);
			void				_TextProperties(pugi::xml_node style,
									const character_attributes& a,
									bool all);
			void				_FontFaces(pugi::xml_node faces);
			void				_Runs(pugi::xml_node paragraph,
									const BParagraph* source);

			std::string			_Content();
			std::string			_Styles();
			std::string			_Meta();
			std::string			_Manifest();

			const BDocument&	fDocument;
			std::vector<character_attributes> fTextStyles;
			std::vector<paragraph_attributes> fParagraphStyles;
			std::vector<std::string> fFamilies;
};


Writer::Writer(const BDocument& document)
	:
	fDocument(document)
{
	fFamilies.push_back(_Family(document.DefaultAttributes()));
}


std::string
Writer::_Family(const character_attributes& a) const
{
	return a.family[0] != '\0' ? a.family
		: fDocument.DefaultAttributes().family;
}


int32
Writer::_TextStyle(const character_attributes& a)
{
	for (size_t i = 0; i < fTextStyles.size(); i++) {
		if (same_text(fTextStyles[i], a))
			return i + 1;
	}
	fTextStyles.push_back(a);
	std::string family = _Family(a);
	bool known = false;
	for (size_t i = 0; i < fFamilies.size() && !known; i++)
		known = fFamilies[i] == family;
	if (!known)
		fFamilies.push_back(family);
	return fTextStyles.size();
}


int32
Writer::_ParagraphStyle(const paragraph_attributes& a)
{
	for (size_t i = 0; i < fParagraphStyles.size(); i++) {
		if (same_paragraph(fParagraphStyles[i], a))
			return i + 1;
	}
	fParagraphStyles.push_back(a);
	return fParagraphStyles.size();
}


void
Writer::_TextProperties(pugi::xml_node style, const character_attributes& a,
	bool all)
{
	pugi::xml_node properties = style.append_child("style:text-properties");
	std::string family = _Family(a);
	properties.append_attribute("style:font-name") = family.c_str();
	float size = a.size > 0 ? a.size : fDocument.DefaultAttributes().size;
	properties.append_attribute("fo:font-size") = points(size).c_str();
	properties.append_attribute("fo:font-weight")
		= (a.face & B_BOLD_FACE) != 0 ? "bold" : "normal";
	properties.append_attribute("fo:font-style")
		= (a.face & B_ITALIC_FACE) != 0 ? "italic" : "normal";
	if ((a.face & B_UNDERSCORE_FACE) != 0) {
		properties.append_attribute("style:text-underline-style") = "solid";
		properties.append_attribute("style:text-underline-width") = "auto";
		properties.append_attribute("style:text-underline-color")
			= "font-color";
	} else
		properties.append_attribute("style:text-underline-style") = "none";
	if ((a.face & B_STRIKEOUT_FACE) != 0) {
		properties.append_attribute("style:text-line-through-style")
			= "solid";
		properties.append_attribute("style:text-line-through-type")
			= "single";
	} else
		properties.append_attribute("style:text-line-through-style") = "none";
	properties.append_attribute("fo:color") = color(a.color).c_str();
	if (a.highlight.alpha != 0) {
		properties.append_attribute("fo:background-color")
			= color(a.highlight).c_str();
	} else if (!all)
		properties.append_attribute("fo:background-color") = "transparent";
	if (a.language[0] != '\0') {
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
Writer::_Runs(pugi::xml_node paragraph, const BParagraph* source)
{
	bool lastWasSpace = true;
		// a space at the start of a paragraph needs <text:s/>
	for (int32 r = 0; r < source->CountRuns(); r++) {
		const BTextRun* run = source->RunAt(r);
		if (run->Length() == 0)
			continue;
		pugi::xml_node span = paragraph.append_child("text:span");
		char name[16];
		snprintf(name, sizeof(name), "T%" B_PRId32,
			_TextStyle(run->Attributes()));
		span.append_attribute("text:style-name") = name;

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
	}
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
		BSection* section = fDocument.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			BParagraph* paragraph = fDocument.ParagraphAt(s, b);
			if (paragraph == NULL)
				continue;
			pugi::xml_node p = body.append_child("text:p");
			char name[16];
			snprintf(name, sizeof(name), "P%" B_PRId32,
				_ParagraphStyle(paragraph->Attributes()));
			p.append_attribute("text:style-name") = name;
			if (paragraph->Length() == 0) {
				// The look of an empty paragraph is its run's; carry it in
				// an empty span so it comes back.
				snprintf(name, sizeof(name), "T%" B_PRId32,
					_TextStyle(paragraph->RunAt(0)->Attributes()));
				p.append_child("text:span").append_attribute(
					"text:style-name") = name;
			} else
				_Runs(p, paragraph);
		}
	}

	_FontFaces(faces);
	static const char* kAlign[] = { "start", "center", "end", "justify" };
	for (size_t i = 0; i < fParagraphStyles.size(); i++) {
		const paragraph_attributes& a = fParagraphStyles[i];
		pugi::xml_node style = automatic.append_child("style:style");
		char name[16];
		snprintf(name, sizeof(name), "P%d", (int)i + 1);
		style.append_attribute("style:name") = name;
		style.append_attribute("style:family") = "paragraph";
		style.append_attribute("style:parent-style-name") = "Standard";
		pugi::xml_node properties
			= style.append_child("style:paragraph-properties");
		int32 align = a.alignment >= 0 && a.alignment <= 3 ? a.alignment : 0;
		properties.append_attribute("fo:text-align") = kAlign[align];
		properties.append_attribute("fo:margin-left")
			= points(a.left_indent).c_str();
		properties.append_attribute("fo:margin-right")
			= points(a.right_indent).c_str();
		properties.append_attribute("fo:text-indent")
			= points(a.first_line_indent).c_str();
		properties.append_attribute("fo:margin-top")
			= points(a.space_before).c_str();
		properties.append_attribute("fo:margin-bottom")
			= points(a.space_after).c_str();
		char percent[16];
		snprintf(percent, sizeof(percent), "%d%%",
			(int)lroundf(a.line_spacing * 100));
		properties.append_attribute("fo:line-height") = percent;
	}
	for (size_t i = 0; i < fTextStyles.size(); i++) {
		pugi::xml_node style = automatic.append_child("style:style");
		char name[16];
		snprintf(name, sizeof(name), "T%d", (int)i + 1);
		style.append_attribute("style:name") = name;
		style.append_attribute("style:family") = "text";
		_TextProperties(style, fTextStyles[i], false);
	}
	return save(xml);
}


std::string
Writer::_Styles()
{
	pugi::xml_document xml;
	pugi::xml_node root = xml.append_child("office:document-styles");
	add_namespaces(root);
	_FontFaces(root.append_child("office:font-face-decls"));

	pugi::xml_node styles = root.append_child("office:styles");
	pugi::xml_node defaults = styles.append_child("style:default-style");
	defaults.append_attribute("style:family") = "paragraph";
	_TextProperties(defaults, fDocument.DefaultAttributes(), true);
	pugi::xml_node standard = styles.append_child("style:style");
	standard.append_attribute("style:name") = "Standard";
	standard.append_attribute("style:family") = "paragraph";
	standard.append_attribute("style:class") = "text";

	page_setup page;
	default_page_setup(&page, false);
	if (fDocument.CountSections() > 0)
		page = fDocument.SectionAt(0)->PageSetup();
	pugi::xml_node automatic = root.append_child("office:automatic-styles");
	pugi::xml_node layout = automatic.append_child("style:page-layout");
	layout.append_attribute("style:name") = "pm1";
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

	pugi::xml_node master = root.append_child("office:master-styles")
		.append_child("style:master-page");
	master.append_attribute("style:name") = "Standard";
	master.append_attribute("style:page-layout-name") = "pm1";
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
	meta.append_child("meta:generator").text().set("R5 Quill");
	if (fDocument.Title()[0] != '\0')
		meta.append_child("dc:title").text().set(fDocument.Title());
	if (fDocument.Author()[0] != '\0') {
		meta.append_child("meta:initial-creator").text().set(
			fDocument.Author());
		meta.append_child("dc:creator").text().set(fDocument.Author());
	}
	if (fDocument.Language()[0] != '\0')
		meta.append_child("dc:language").text().set(fDocument.Language());
	return save(xml);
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
	// place (ODF 1.3 part 2, 3.3).
	bool ok = mz_zip_writer_add_mem(&zip, "mimetype", ODT_MIME_TYPE,
			strlen(ODT_MIME_TYPE), MZ_NO_COMPRESSION)
		&& mz_zip_writer_add_mem(&zip, "content.xml", content.data(),
			content.size(), MZ_DEFAULT_COMPRESSION)
		&& mz_zip_writer_add_mem(&zip, "styles.xml", styles.data(),
			styles.size(), MZ_DEFAULT_COMPRESSION)
		&& mz_zip_writer_add_mem(&zip, "meta.xml", meta.data(),
			meta.size(), MZ_DEFAULT_COMPRESSION)
		&& mz_zip_writer_add_mem(&zip, "META-INF/manifest.xml",
			manifest.data(), manifest.size(), MZ_DEFAULT_COMPRESSION);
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
document_to_odt(const BDocument& document, BPositionIO& target)
{
	if (document.InitCheck() != B_OK)
		return document.InitCheck();
	Writer writer(document);
	return writer.Write(target);
}
