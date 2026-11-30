/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PDFlibHaru.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include <hpdf.h>


struct LocalLink {
	HPDF_Page	page;
	HPDF_Rect	rect;
	int			destPage;
	float		left;
	float		top;
	bool		fixed;
};

struct FontEntry {
	HPDF_Font	font;
	bool		utf8;
		// else WinAnsi (Helvetica, the last fallback)
};

struct PDF_s {
	HPDF_Doc						doc;
	HPDF_Page						page;
	std::vector<HPDF_Page>			pages;
	PDF_errorhandler				errorHandler;
	PDF_writeproc					writeProc;
	void*							opaque;
	std::string						error;

	std::vector<HPDF_Image>			images;
	std::vector<HPDF_ExtGState>		gstates;
	std::vector<FontEntry>			fonts;
	std::vector<HPDF_Outline>		outlines;
	std::vector<LocalLink>			links;
	std::map<std::string, std::string>	fontFiles;
	std::map<std::string, int>		loadedFonts;
	std::map<std::string, std::vector<char> >	virtualFiles;

	int								font;
	float							fontSize;
	int								textRendering;
	float							textX;
	float							textY;
	bool							hasPoint;
	float							startX;
	float							startY;
	float							borderWidth;
	bool							bookmarkFixed;
	float							bookmarkLeft;
	float							bookmarkTop;
};


static void
haru_error(HPDF_STATUS error, HPDF_STATUS detail, void* data)
{
	PDF* p = (PDF*)data;
	char text[128];
	snprintf(text, sizeof(text), "libharu error 0x%04X, detail %u",
		(unsigned)error, (unsigned)detail);
	p->error = text;
	if (p->errorHandler != NULL)
		p->errorHandler(p, 0, text);
	HPDF_ResetError(p->doc);
}


static bool
has_page(PDF* p)
{
	return p != NULL && p->page != NULL;
}


/*!	PDF Writer hands Unicode strings over as UTF-16 big endian with a byte
	order mark (ToPDFUnicode()); libharu wants UTF-8.
*/
static std::string
to_utf8(const char* text)
{
	const unsigned char* s = (const unsigned char*)text;
	if (s == NULL)
		return std::string();
	if (s[0] != 0xFE || s[1] != 0xFF)
		return std::string(text);

	std::string out;
	for (size_t i = 2; s[i] != 0 || s[i + 1] != 0; i += 2) {
		unsigned int c = (s[i] << 8) | s[i + 1];
		if (c >= 0xD800 && c <= 0xDBFF && (s[i + 2] != 0 || s[i + 3] != 0)) {
			unsigned int low = (s[i + 2] << 8) | s[i + 3];
			c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
			i += 2;
		}
		if (c < 0x80)
			out += (char)c;
		else if (c < 0x800) {
			out += (char)(0xC0 | (c >> 6));
			out += (char)(0x80 | (c & 0x3F));
		} else if (c < 0x10000) {
			out += (char)(0xE0 | (c >> 12));
			out += (char)(0x80 | ((c >> 6) & 0x3F));
			out += (char)(0x80 | (c & 0x3F));
		} else {
			out += (char)(0xF0 | (c >> 18));
			out += (char)(0x80 | ((c >> 12) & 0x3F));
			out += (char)(0x80 | ((c >> 6) & 0x3F));
			out += (char)(0x80 | (c & 0x3F));
		}
	}
	return out;
}


/*!	UTF-8 to WinAnsi for Helvetica: Latin-1 as is, anything else '?'. */
static std::string
to_win_ansi(const char* text, int length)
{
	std::string out;
	const unsigned char* s = (const unsigned char*)text;
	for (int i = 0; i < length;) {
		unsigned int c = s[i];
		int size = 1;
		if (c >= 0xF0)
			size = 4;
		else if (c >= 0xE0)
			size = 3;
		else if (c >= 0xC0)
			size = 2;
		if (size == 2 && i + 1 < length)
			c = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F);
		else if (size > 2)
			c = '?';
		out += c < 0x100 ? (char)c : '?';
		i += size;
	}
	return out;
}


/*!	"key=value key2=value2" -> the value of \a key, or \a fallback. */
static float
option_value(const char* options, const char* key, float fallback)
{
	if (options == NULL)
		return fallback;
	std::string pattern = std::string(key) + "=";
	const char* found = strstr(options, pattern.c_str());
	if (found == NULL)
		return fallback;
	return (float)atof(found + pattern.size());
}


static bool
option_is(const char* options, const char* key, const char* value)
{
	if (options == NULL)
		return false;
	std::string pattern = std::string(key) + "=" + value;
	return strstr(options, pattern.c_str()) != NULL;
}


void
PDF_boot()
{
}


void
PDF_shutdown()
{
}


PDF*
PDF_new2(PDF_errorhandler errorHandler, void*, void*, void*, void* opaque)
{
	PDF* p = new PDF_s;
	p->errorHandler = errorHandler;
	p->writeProc = NULL;
	p->opaque = opaque;
	p->page = NULL;
	p->font = -1;
	p->fontSize = 12;
	p->textRendering = 0;
	p->textX = p->textY = 0;
	p->hasPoint = false;
	p->startX = p->startY = 0;
	p->borderWidth = 0;
	p->bookmarkFixed = false;
	p->bookmarkLeft = p->bookmarkTop = 0;

	p->doc = HPDF_New(&haru_error, p);
	if (p->doc == NULL) {
		delete p;
		return NULL;
	}
	HPDF_UseUTFEncodings(p->doc);
	HPDF_SetCurrentEncoder(p->doc, "UTF-8");
	HPDF_SetCompressionMode(p->doc, HPDF_COMP_ALL);
	HPDF_SetInfoAttr(p->doc, HPDF_INFO_PRODUCER,
		"R5 Operating System, PDF Writer with libharu");
	return p;
}


void
PDF_delete(PDF* p)
{
	if (p == NULL)
		return;
	HPDF_Free(p->doc);
	delete p;
}


void*
PDF_get_opaque(PDF* p)
{
	return p->opaque;
}


const char*
PDF_get_errmsg(PDF* p)
{
	return p->error.c_str();
}


int
PDF_open_mem(PDF* p, PDF_writeproc writeProc)
{
	p->writeProc = writeProc;
	return 1;
}


void
PDF_close(PDF* p)
{
	// Links to other pages: every page exists now.
	for (size_t i = 0; i < p->links.size(); i++) {
		const LocalLink& link = p->links[i];
		if (link.destPage < 1 || link.destPage > (int)p->pages.size())
			continue;
		HPDF_Destination dest = HPDF_Page_CreateDestination(
			p->pages[link.destPage - 1]);
		if (link.fixed)
			HPDF_Destination_SetXYZ(dest, link.left, link.top, 0);
		else
			HPDF_Destination_SetFit(dest);
		HPDF_Annotation annot = HPDF_Page_CreateLinkAnnot(link.page,
			link.rect, dest);
		HPDF_LinkAnnot_SetBorderStyle(annot, p->borderWidth, 0, 0);
	}

	if (HPDF_SaveToStream(p->doc) != HPDF_OK || p->writeProc == NULL)
		return;
	HPDF_ResetStream(p->doc);
	for (;;) {
		HPDF_BYTE buffer[16384];
		HPDF_UINT32 size = sizeof(buffer);
		HPDF_STATUS status = HPDF_ReadFromStream(p->doc, buffer, &size);
		if (size > 0)
			p->writeProc(p, buffer, size);
		if (status != HPDF_OK)
			break;
	}
}


void
PDF_set_parameter(PDF* p, const char* key, const char* value)
{
	if (key == NULL || value == NULL)
		return;

	// "FontOutline", "FontAFM", "FontPFM": "<name>==<file>". Only the
	// outline matters to libharu (TrueType).
	if (strcmp(key, "FontOutline") == 0) {
		const char* separator = strstr(value, "==");
		if (separator != NULL) {
			std::string name(value, separator - value);
			p->fontFiles[name] = separator + 2;
		}
		return;
	}

	if (strcmp(key, "bookmarkdest") == 0) {
		p->bookmarkFixed = option_is(value, "type", "fixed");
		p->bookmarkLeft = option_value(value, "left", 0);
		p->bookmarkTop = option_value(value, "top", 0);
	}
	// "compatibility", "flush", "warning", "fontwarning", "native-unicode",
	// "underline", "strikeout", "Encoding", passwords: see the header.
}


void
PDF_set_value(PDF* p, const char* key, float value)
{
	if (strcmp(key, "compress") == 0) {
		HPDF_SetCompressionMode(p->doc,
			value > 0 ? HPDF_COMP_ALL : HPDF_COMP_NONE);
	} else if (strcmp(key, "textrendering") == 0)
		p->textRendering = (int)value;
}


void
PDF_set_info(PDF* p, const char* key, const char* value)
{
	HPDF_InfoType type;
	if (strcmp(key, "Title") == 0)
		type = HPDF_INFO_TITLE;
	else if (strcmp(key, "Author") == 0)
		type = HPDF_INFO_AUTHOR;
	else if (strcmp(key, "Subject") == 0)
		type = HPDF_INFO_SUBJECT;
	else if (strcmp(key, "Keywords") == 0)
		type = HPDF_INFO_KEYWORDS;
	else if (strcmp(key, "Creator") == 0)
		type = HPDF_INFO_CREATOR;
	else
		return;
	HPDF_SetInfoAttr(p->doc, type, to_utf8(value).c_str());
}


void
PDF_begin_page(PDF* p, float width, float height)
{
	p->page = HPDF_AddPage(p->doc);
	HPDF_Page_SetWidth(p->page, width);
	HPDF_Page_SetHeight(p->page, height);
	p->pages.push_back(p->page);
	p->hasPoint = false;
}


void
PDF_end_page(PDF* p)
{
	p->page = NULL;
}


void
PDF_initgraphics(PDF*)
{
	// A new page starts with the default state already.
}


void
PDF_save(PDF* p)
{
	if (has_page(p))
		HPDF_Page_GSave(p->page);
}


void
PDF_restore(PDF* p)
{
	if (has_page(p))
		HPDF_Page_GRestore(p->page);
}


void
PDF_translate(PDF* p, float x, float y)
{
	if (has_page(p))
		HPDF_Page_Concat(p->page, 1, 0, 0, 1, x, y);
}


void
PDF_scale(PDF* p, float sx, float sy)
{
	if (has_page(p))
		HPDF_Page_Concat(p->page, sx, 0, 0, sy, 0, 0);
}


void
PDF_rotate(PDF* p, float degrees)
{
	if (!has_page(p))
		return;
	double r = degrees * M_PI / 180.0;
	HPDF_Page_Concat(p->page, cos(r), sin(r), -sin(r), cos(r), 0, 0);
}


void
PDF_setlinewidth(PDF* p, float width)
{
	if (has_page(p))
		HPDF_Page_SetLineWidth(p->page, width);
}


void
PDF_setlinecap(PDF* p, int cap)
{
	if (has_page(p))
		HPDF_Page_SetLineCap(p->page, (HPDF_LineCap)cap);
}


void
PDF_setlinejoin(PDF* p, int join)
{
	if (has_page(p))
		HPDF_Page_SetLineJoin(p->page, (HPDF_LineJoin)join);
}


void
PDF_setmiterlimit(PDF* p, float limit)
{
	if (has_page(p))
		HPDF_Page_SetMiterLimit(p->page, limit < 1 ? 1 : limit);
}


void
PDF_setcolor(PDF* p, const char* fillOrStroke, const char* colorSpace,
	float c1, float c2, float c3, float)
{
	if (!has_page(p) || strcmp(colorSpace, "rgb") != 0)
		return;
	bool fill = strcmp(fillOrStroke, "fill") == 0
		|| strcmp(fillOrStroke, "both") == 0;
	bool stroke = strcmp(fillOrStroke, "stroke") == 0
		|| strcmp(fillOrStroke, "both") == 0;
	if (fill)
		HPDF_Page_SetRGBFill(p->page, c1, c2, c3);
	if (stroke)
		HPDF_Page_SetRGBStroke(p->page, c1, c2, c3);
}


int
PDF_create_gstate(PDF* p, const char* optionList)
{
	HPDF_ExtGState state = HPDF_CreateExtGState(p->doc);
	if (state == NULL)
		return -1;
	HPDF_ExtGState_SetAlphaFill(state,
		option_value(optionList, "opacityfill", 1));
	HPDF_ExtGState_SetAlphaStroke(state,
		option_value(optionList, "opacitystroke", 1));
	p->gstates.push_back(state);
	return (int)p->gstates.size() - 1;
}


void
PDF_set_gstate(PDF* p, int gstate)
{
	if (has_page(p) && gstate >= 0 && gstate < (int)p->gstates.size())
		HPDF_Page_SetExtGState(p->page, p->gstates[gstate]);
}


int
PDF_begin_pattern(PDF*, float, float, float, float, int)
{
	return -1;
}


void
PDF_end_pattern(PDF*)
{
}


void
PDF_moveto(PDF* p, float x, float y)
{
	if (!has_page(p))
		return;
	HPDF_Page_MoveTo(p->page, x, y);
	p->hasPoint = true;
	p->startX = x;
	p->startY = y;
}


void
PDF_lineto(PDF* p, float x, float y)
{
	if (!has_page(p))
		return;
	if (!p->hasPoint) {
		PDF_moveto(p, x, y);
		return;
	}
	HPDF_Page_LineTo(p->page, x, y);
}


void
PDF_curveto(PDF* p, float x1, float y1, float x2, float y2, float x3,
	float y3)
{
	if (has_page(p) && p->hasPoint)
		HPDF_Page_CurveTo(p->page, x1, y1, x2, y2, x3, y3);
}


void
PDF_closepath(PDF* p)
{
	if (has_page(p) && p->hasPoint)
		HPDF_Page_ClosePath(p->page);
}


void
PDF_rect(PDF* p, float x, float y, float width, float height)
{
	if (!has_page(p))
		return;
	HPDF_Page_Rectangle(p->page, x, y, width, height);
	p->hasPoint = true;
}


/*!	PDFlib's arc: counter-clockwise from \a alpha to \a beta degrees, 0 on
	the x axis. A line joins the current point, if there is one. Drawn with
	cubic curves, at most 90 degrees each.
*/
void
PDF_arc(PDF* p, float x, float y, float r, float alpha, float beta)
{
	if (!has_page(p))
		return;
	while (beta < alpha)
		beta += 360;

	double a = alpha * M_PI / 180.0;
	double startX = x + r * cos(a);
	double startY = y + r * sin(a);
	if (p->hasPoint)
		HPDF_Page_LineTo(p->page, startX, startY);
	else
		PDF_moveto(p, startX, startY);

	double end = beta * M_PI / 180.0;
	while (a < end - 1e-6) {
		double step = end - a;
		if (step > M_PI / 2)
			step = M_PI / 2;
		double k = 4.0 / 3.0 * tan(step / 4.0);
		double b = a + step;
		HPDF_Page_CurveTo(p->page,
			x + r * (cos(a) - k * sin(a)), y + r * (sin(a) + k * cos(a)),
			x + r * (cos(b) + k * sin(b)), y + r * (sin(b) - k * cos(b)),
			x + r * cos(b), y + r * sin(b));
		a = b;
	}
}


void
PDF_fill(PDF* p)
{
	if (has_page(p) && p->hasPoint)
		HPDF_Page_Fill(p->page);
	p->hasPoint = false;
}


void
PDF_stroke(PDF* p)
{
	if (has_page(p) && p->hasPoint)
		HPDF_Page_Stroke(p->page);
	p->hasPoint = false;
}


void
PDF_clip(PDF* p)
{
	if (has_page(p) && p->hasPoint) {
		HPDF_Page_Clip(p->page);
		HPDF_Page_EndPath(p->page);
	}
	p->hasPoint = false;
}


void
PDF_create_pvf(PDF* p, const char* name, int, const void* data, size_t size,
	const char*)
{
	const char* bytes = (const char*)data;
	p->virtualFiles[name] = std::vector<char>(bytes, bytes + size);
}


int
PDF_delete_pvf(PDF* p, const char* name, int)
{
	p->virtualFiles.erase(name);
	return 1;
}


/*!	A mask from a virtual file: "width <w> height <h> components 1 bpc <b>".
	One bit per pixel is a stencil mask, eight a soft mask.
*/
int
PDF_load_image(PDF* p, const char*, const char* name, int,
	const char* optionList)
{
	std::map<std::string, std::vector<char> >::iterator found
		= p->virtualFiles.find(name);
	if (found == p->virtualFiles.end() || found->second.empty())
		return -1;

	int width = 0, height = 0, components = 1, bpc = 8;
	const char* s = optionList;
	char key[32];
	int value;
	int used;
	while (s != NULL && sscanf(s, "%31s %d%n", key, &value, &used) == 2) {
		if (strcmp(key, "width") == 0)
			width = value;
		else if (strcmp(key, "height") == 0)
			height = value;
		else if (strcmp(key, "components") == 0)
			components = value;
		else if (strcmp(key, "bpc") == 0)
			bpc = value;
		s += used;
	}
	if (width <= 0 || height <= 0 || components != 1
		|| (bpc != 1 && bpc != 8)) {
		return -1;
	}

	HPDF_Image image = HPDF_LoadRawImageFromMem(p->doc,
		(const HPDF_BYTE*)&found->second[0], width, height,
		HPDF_CS_DEVICE_GRAY, bpc);
	if (image == NULL)
		return -1;
	p->images.push_back(image);
	return (int)p->images.size() - 1;
}


int
PDF_open_image_file(PDF* p, const char* type, const char* fileName,
	const char* stringParam, int intParam)
{
	HPDF_Image image = NULL;
	if (strcmp(type, "png") == 0)
		image = HPDF_LoadPngImageFromFile(p->doc, fileName);
	else if (strcmp(type, "jpeg") == 0)
		image = HPDF_LoadJpegImageFromFile(p->doc, fileName);
	if (image == NULL)
		return -1;

	if (stringParam != NULL && strcmp(stringParam, "masked") == 0
		&& intParam >= 0 && intParam < (int)p->images.size()) {
		HPDF_Image mask = p->images[intParam];
		if (HPDF_Image_GetBitsPerComponent(mask) == 1)
			HPDF_Image_SetMaskImage(image, mask);
		else
			HPDF_Image_AddSMask(image, mask);
	}
	p->images.push_back(image);
	return (int)p->images.size() - 1;
}


void
PDF_place_image(PDF* p, int image, float x, float y, float scale)
{
	if (!has_page(p) || image < 0 || image >= (int)p->images.size())
		return;
	HPDF_Image img = p->images[image];
	HPDF_Page_DrawImage(p->page, img, x, y,
		HPDF_Image_GetWidth(img) * scale, HPDF_Image_GetHeight(img) * scale);
}


void
PDF_close_image(PDF*, int)
{
	// libharu keeps every image until the document is freed.
}


static int
add_font(PDF* p, HPDF_Font font, bool utf8)
{
	FontEntry entry = { font, utf8 };
	p->fonts.push_back(entry);
	return (int)p->fonts.size() - 1;
}


static HPDF_Font
load_truetype(PDF* p, const std::string& file)
{
	size_t length = file.size();
	if (length < 4)
		return NULL;
	std::string extension = file.substr(length - 4);
	for (size_t i = 0; i < extension.size(); i++)
		extension[i] = tolower(extension[i]);

	const char* name = NULL;
	if (extension == ".ttf")
		name = HPDF_LoadTTFontFromFile(p->doc, file.c_str(), HPDF_TRUE);
	else if (extension == ".ttc")
		name = HPDF_LoadTTFontFromFile2(p->doc, file.c_str(), 0, HPDF_TRUE);
	if (name == NULL)
		return NULL;
	return HPDF_GetFont(p->doc, name, "UTF-8");
}


/*!	The font named \a fontName ("Family-Style", registered with
	"FontOutline"), embedded with UTF-8. When libharu cannot use that file,
	the first TrueType font that loads, then Helvetica.
*/
int
PDF_findfont(PDF* p, const char* fontName, const char*, int)
{
	std::map<std::string, int>::iterator loaded
		= p->loadedFonts.find(fontName);
	if (loaded != p->loadedFonts.end())
		return loaded->second;

	HPDF_Font font = NULL;
	std::map<std::string, std::string>::iterator file
		= p->fontFiles.find(fontName);
	if (file != p->fontFiles.end())
		font = load_truetype(p, file->second);

	int handle;
	if (font != NULL)
		handle = add_font(p, font, true);
	else {
		// One fallback for every font that did not load.
		std::map<std::string, int>::iterator fallback
			= p->loadedFonts.find("\x01" "fallback");
		if (fallback != p->loadedFonts.end())
			handle = fallback->second;
		else {
			const char* preferred[] = { "Noto Sans-Regular",
				"DejaVu Sans-Book", "Manrope-Regular" };
			for (size_t i = 0; font == NULL
					&& i < sizeof(preferred) / sizeof(preferred[0]); i++) {
				file = p->fontFiles.find(preferred[i]);
				if (file != p->fontFiles.end())
					font = load_truetype(p, file->second);
			}
			for (file = p->fontFiles.begin(); font == NULL
					&& file != p->fontFiles.end(); file++) {
				font = load_truetype(p, file->second);
			}
			if (font != NULL)
				handle = add_font(p, font, true);
			else {
				font = HPDF_GetFont(p->doc, "Helvetica", "WinAnsiEncoding");
				if (font == NULL)
					return -1;
				handle = add_font(p, font, false);
			}
			p->loadedFonts["\x01" "fallback"] = handle;
		}
	}
	p->loadedFonts[fontName] = handle;
	return handle;
}


void
PDF_setfont(PDF* p, int font, float size)
{
	p->font = font;
	p->fontSize = size;
}


void
PDF_encoding_set_char(PDF*, const char*, int, const char*, int)
{
	// Text is UTF-8; there are no user encodings.
}


void
PDF_set_text_pos(PDF* p, float x, float y)
{
	p->textX = x;
	p->textY = y;
}


void
PDF_show2(PDF* p, const char* text, int length)
{
	if (!has_page(p) || p->font < 0 || p->font >= (int)p->fonts.size()
		|| length <= 0) {
		return;
	}
	const FontEntry& font = p->fonts[p->font];
	std::string string = font.utf8 ? std::string(text, length)
		: to_win_ansi(text, length);

	HPDF_Page_BeginText(p->page);
	HPDF_Page_SetFontAndSize(p->page, font.font, p->fontSize);
	HPDF_Page_SetTextRenderingMode(p->page,
		p->textRendering == 1 ? HPDF_STROKE : HPDF_FILL);
	HPDF_Page_MoveTextPos(p->page, p->textX, p->textY);
	HPDF_Page_ShowText(p->page, string.c_str());
	HPDF_Point position = HPDF_Page_GetCurrentTextPos(p->page);
	HPDF_Page_EndText(p->page);
	p->textX = position.x;
	p->textY = position.y;
}


int
PDF_add_bookmark(PDF* p, const char* text, int parent, int open)
{
	if (!has_page(p))
		return -1;
	HPDF_Outline parentOutline = NULL;
	if (parent > 0 && parent <= (int)p->outlines.size())
		parentOutline = p->outlines[parent - 1];

	HPDF_Outline outline = HPDF_CreateOutline(p->doc, parentOutline,
		to_utf8(text).c_str(), HPDF_GetEncoder(p->doc, "UTF-8"));
	if (outline == NULL)
		return -1;
	HPDF_Outline_SetOpened(outline, open != 0);
	HPDF_Destination dest = HPDF_Page_CreateDestination(p->page);
	if (p->bookmarkFixed)
		HPDF_Destination_SetXYZ(dest, p->bookmarkLeft, p->bookmarkTop, 0);
	else
		HPDF_Destination_SetFit(dest);
	HPDF_Outline_SetDestination(outline, dest);

	p->outlines.push_back(outline);
	return (int)p->outlines.size();
		// 0 means "no parent" to PDFlib, so handles start at 1
}


void
PDF_add_weblink(PDF* p, float llx, float lly, float urx, float ury,
	const char* url)
{
	if (!has_page(p))
		return;
	HPDF_Rect rect = { llx, lly, urx, ury };
	HPDF_Annotation annot = HPDF_Page_CreateURILinkAnnot(p->page, rect, url);
	if (annot != NULL)
		HPDF_LinkAnnot_SetBorderStyle(annot, p->borderWidth, 0, 0);
}


void
PDF_add_locallink(PDF* p, float llx, float lly, float urx, float ury,
	int page, const char* optionList)
{
	if (!has_page(p))
		return;
	LocalLink link;
	link.page = p->page;
	HPDF_Rect rect = { llx, lly, urx, ury };
	link.rect = rect;
	link.destPage = page;
	link.fixed = option_is(optionList, "type", "fixed");
	link.left = option_value(optionList, "left", 0);
	link.top = option_value(optionList, "top", 0);
	p->links.push_back(link);
}


void
PDF_set_border_style(PDF* p, const char*, float width)
{
	p->borderWidth = width;
}
