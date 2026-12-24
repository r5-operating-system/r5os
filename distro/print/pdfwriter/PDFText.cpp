/*
 * Copyright 2001-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Philippe Houdoin
 *		Simon Gauvin
 *		Michael Pfeiffer
 */
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <syslog.h>

#include <Debug.h>
#include <StorageKit.h>
#include <TranslationKit.h>
#include <support/UTF8.h>

#include "PDFWriter.h"
#include "Link.h"
#include "Bookmark.h"
#include "DrawShape.h"
#include "XReferences.h"
#include "Log.h"
#include "Report.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "PDFlibHaru.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5: libharu takes the text as UTF-8 with an embedded TrueType font
// (PDFlibHaru.h), so the Adobe Glyph List, the CJK tables and the 8-bit
// encodings PDFlib needed are gone.
// SPDX-SnippetEnd


void
PDFWriter::MakeUserDefinedEncoding(uint16 unicode, uint8 &enc, uint8 &index)
{
	if (fUserDefinedEncodings.Get(unicode, enc, index)) {
		BString s("user");
		s << (int)enc;
		PDF_encoding_set_char(fPdf, s.String(), (int)index, NULL, (int)unicode);
	}
}


void
PDFWriter::RecordFont(const char* family, const char* style, float size)
{
	const int32 n = fUsedFonts.CountItems();
	for (int32 i = 0; i < n; i ++) {
		if (fUsedFonts.ItemAt(i)->Equals(family, style, size)) return;
	}

	UsedFont* font;
	font = new UsedFont(family, style, size);
	fUsedFonts.AddItem(font);

	REPORT(kInfo, -1, "Used font: \"%s\" \"%s\" %f", family, style, size);
}


void
PDFWriter::GetFontName(BFont *font, char *fontname)
{
	font_family family;
	font_style  style;

	font->GetFamilyAndStyle(&family, &style);
	strcat(strcat(strcpy(fontname, family), "-"), style);

	RecordFont(family, style, font->Size());
}


void
PDFWriter::GetFontName(BFont *font, char *fontname, bool &embed,
	font_encoding encoding)
{
	GetFontName(font, fontname);

	switch (encoding) {
		case japanese_encoding:
			strcpy(fontname, "HeiseiMin-W3"); return;
		case chinese_cns1_encoding:
			strcpy(fontname, "MHei-Medium"); return;
		case chinese_gb1_encoding:
			strcpy(fontname, "STSong-Light"); return;
		case korean_encoding:
			strcpy(fontname, "HYGoThic-Medium"); return;
		default:;
	}
}


int
PDFWriter::FindFont(char* fontName, bool embed, font_encoding encoding)
{
	static Font* cache = NULL;
	if (cache && cache->encoding == encoding
		&& strcmp(cache->name.String(), fontName) == 0)
		return cache->font;

	REPORT(kDebug, fPage, "FindFont %s", fontName);
	Font *f = NULL;
	const int n = fFontCache.CountItems();
	for (int i = 0; i < n; i++) {
		f = fFontCache.ItemAt(i);
		if (f->encoding == encoding && strcmp(f->name.String(), fontName) == 0) {
			cache = f;
			return f->font;
		}
	}

	if (embed) embed = EmbedFont(fontName);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	const char* encoding_name = "UTF-8";
// SPDX-SnippetEnd
	REPORT(kDebug, fPage, "Create new font, %sembed, encoding %s",
		embed ? "" : "do not ", encoding_name);
	int font = PDF_findfont(fPdf, fontName, encoding_name, embed);
	REPORT(kDebug, fPage, "%s", font != -1 ? "font created" : "font is outlines");
	cache = new Font(fontName, font, encoding);
	fFontCache.AddItem(cache);
	return font;
}


void
PDFWriter::ToUtf8(uint32 encoding, const char *string, BString &utf8)
{
	int32 len = strlen(string);
	int32 srcLen = len, destLen = 255;
	int32 state = 0;
	char buffer[256];
	int32 srcStart = 0;

	do {
		convert_to_utf8(encoding, &string[srcStart], &srcLen, buffer, &destLen,
			&state);
		srcStart += srcLen;
		len -= srcLen;
		srcLen = len;

		utf8.Append(buffer, destLen);
		destLen = 255;
	} while (len > 0);
};


void
PDFWriter::ToUnicode(const char *string, BString &unicode)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// convert_from_utf8 faulted in print_addon_server (utf8_mbtowc) while
	// saving a page that mixes scripts (QEMU, 1 Dec 2026). Decode UTF-8 to
	// big-endian UCS-2 here. A byte that is not UTF-8 becomes U+FFFD.
	// Use LockBuffer/UnlockBuffer(outLen) because BString::Append(const char*,
	// int32) stops at NUL bytes, which dropped every code point < 0x100.
	unicode = "";
	if (string == NULL || *string == '\0')
		return;
	int32 maxBytes = (int32)strlen(string) * 2;
	char* out = unicode.LockBuffer(maxBytes);
	if (out == NULL)
		return;
	int32 outLen = 0;
	const unsigned char* s = (const unsigned char*)string;
	while (*s != 0) {
		uint32 code = 0xFFFD;
		int32 advance = 1;
		if (*s < 0x80) {
			code = *s;
		} else if ((*s & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
			code = ((uint32)(*s & 0x1F) << 6) | (s[1] & 0x3F);
			advance = 2;
		} else if ((*s & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80
			&& (s[2] & 0xC0) == 0x80) {
			code = ((uint32)(*s & 0x0F) << 12) | ((uint32)(s[1] & 0x3F) << 6)
				| (s[2] & 0x3F);
			advance = 3;
		} else if ((*s & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80
			&& (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
			code = ((uint32)(*s & 0x07) << 18) | ((uint32)(s[1] & 0x3F) << 12)
				| ((uint32)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
			advance = 4;
		}
		s += advance;
		if (code > 0xFFFF)
			code = 0xFFFD;
		out[outLen++] = (char)(code >> 8);
		out[outLen++] = (char)code;
	}
	unicode.UnlockBuffer(outLen);
// SPDX-SnippetEnd
}


void
PDFWriter::ToPDFUnicode(const char *string, BString &unicode)
{
	// PDFlib requires BOM at begin and two 0 at end of string
	BString s;
	ToUnicode(string, s);
	unicode << "\xfe\xff";
	int32 len = s.Length()+2;
	char* buf = unicode.LockBuffer(len + 2);
		// reserve space for two additional '\0'
	memcpy(&buf[2], s.String(), s.Length());
	buf[len] = buf[len+1] = 0;
	unicode.UnlockBuffer(len + 2);
}


uint16
PDFWriter::CodePointSize(const char* s)
{
	uint16 i = 1;
	for (s++; *s != 0 && !BeginsChar(*s); s++)
		i++;
	return i;
}


void
PDFWriter::RecordDests(const char* s)
{
	::RecordDests record(fXRefDests, &fTextLine, fPage);
	fXRefs->Matches(s, &record, true);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The same order as the screen (distro/app_server/skia/SkiaText.cpp): the
// font that was asked for, then the first fallback that has the character.
static const char* kScreenFallbacks[] = {
	"Noto Sans", "Noto Sans Thai", "Noto Sans CJK JP",
	"Noto Sans Symbols", "Noto Sans Symbols2", "Noto Color Emoji", NULL
};
// SPDX-SnippetEnd


bool
PDFWriter::PaintCharacter(BFont& face, const char* utf8, int16 size,
	bool requireGlyph)
{
	bool has = false;
	face.GetHasGlyphs(utf8, 1, &has, false);
	if (requireGlyph && !has)
		return false;

	char fontName[B_FONT_FAMILY_LENGTH + B_FONT_STYLE_LENGTH + 2];
	GetFontName(&face, fontName);
	int font = FindFont(fontName, true, macroman_encoding);

	if (font >= 0) {
		fState->font = font;
		uint16 flags = fState->beFont.Face();
		PDF_set_parameter(fPdf, "underline", (flags & B_UNDERSCORE_FACE) != 0
			? "true" : "false");
		PDF_set_parameter(fPdf, "strikeout", (flags & B_STRIKEOUT_FACE) != 0
			? "true" : "false");
		PDF_set_value(fPdf, "textrendering",
			(flags & B_OUTLINED_FACE) != 0 ? 1 : 0);
		PDF_setfont(fPdf, font, scale(face.Size()));

		const float x = tx(fState->penX);
		const float y = ty(fState->penY);
		const float rotation = fState->beFont.Rotation();
		if (rotation != 0.0) {
			PDF_save(fPdf);
			PDF_translate(fPdf, x, y);
			PDF_rotate(fPdf, rotation);
			PDF_set_text_pos(fPdf, 0, 0);
		} else
			PDF_set_text_pos(fPdf, x, y);
		PDF_show2(fPdf, utf8, size);
		if (rotation != 0.0)
			PDF_restore(fPdf);
		return true;
	}

	// libharu cannot embed this face (OpenType CFF, or Type 1). The
	// outlines are the same face the screen drew; wrap them in an
	// /ActualText span with invisible text so the text layer is preserved.
	BShape glyph;
	BShape* shapes[1] = { &glyph };
	face.GetGlyphShapes(utf8, 1, shapes);
	if (!glyph.Bounds().IsValid())
		return true;
	PDF_begin_actual_text(fPdf, utf8, size, tx(fState->penX), ty(fState->penY),
		scale(face.Size()));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	DrawShapeAtPen(&glyph, false);
	// SPDX-SnippetEnd
	PDF_end_actual_text(fPdf);
	return true;
}


void
PDFWriter::DrawChar(uint16 unicode, const char* utf8, int16 size)
{
	if (!MakesPDF())
		return;

	BFont face = fState->beFont;
	if (PaintCharacter(face, utf8, size, true))
		return;

	font_family family;
	font_style style;
	fState->beFont.GetFamilyAndStyle(&family, &style);
	for (int i = 0; kScreenFallbacks[i] != NULL; i++) {
		if (strcmp(kScreenFallbacks[i], family) == 0)
			continue;
		BFont trial(fState->beFont);
		if (trial.SetFamilyAndStyle(kScreenFallbacks[i], style) != B_OK
			&& trial.SetFamilyAndStyle(kScreenFallbacks[i], "Regular") != B_OK)
			continue;
		trial.SetSize(fState->beFont.Size());
		if (PaintCharacter(trial, utf8, size, true))
			return;
	}

	if (fFonts->Length() == 0) {
		syslog(LOG_INFO, "PDF Writer: no font is installed, so U+%04X uses "
			"Helvetica", unicode);
		char fontName[8];
		strcpy(fontName, "Helvetica");
		int font = PDF_findfont(fPdf, "Helvetica", "WinAnsiEncoding", 0);
		if (font < 0)
			return;
		fState->font = font;
		PDF_setfont(fPdf, font, scale(fState->beFont.Size()));
		PDF_set_text_pos(fPdf, tx(fState->penX), ty(fState->penY));
		PDF_show2(fPdf, utf8, size);
		return;
	}

	// Nothing has this character. The screen draws the font's own
	// missing glyph, not a question mark.
	PaintCharacter(face, utf8, size, false);
}


void
PDFWriter::ClipChar(BFont* font, const char* unicode, const char* utf8,
	int16 size, float width)
{
	BShape glyph;
	bool hasGlyph[1];
	font->GetHasGlyphs(utf8, 1, hasGlyph);
	if (hasGlyph[0]) {
		BShape *glyphs[1];
		glyphs[0] = &glyph;
		font->GetGlyphShapes(utf8, 1, glyphs);
	} else {
		REPORT(kWarning, fPage, "glyph for %*.*s not found!", size, size, utf8);
		// create a rectangle instead
		font_height height;
		fState->beFont.GetHeight(&height);
		BRect r(0, 0, width, height.ascent);
		float w = r.Width() < r.Height() ? r.Width()*0.1 : r.Height()*0.1;
		BRect o = r; o.InsetBy(w, w);
		w *= 2.0;
		BRect i = r; i.InsetBy(w, w);

		o.OffsetBy(0, -height.ascent);
		i.OffsetBy(0, -height.ascent);

		glyph.MoveTo(BPoint(o.left,  o.top));
		glyph.LineTo(BPoint(o.right, o.top));
		glyph.LineTo(BPoint(o.right, o.bottom));
		glyph.LineTo(BPoint(o.left,  o.bottom));
		glyph.Close();

		glyph.MoveTo(BPoint(i.left,  i.top));
		glyph.LineTo(BPoint(i.left,  i.bottom));
		glyph.LineTo(BPoint(i.right, i.bottom));
		glyph.LineTo(BPoint(i.right, i.top));
		glyph.Close();
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	DrawShapeAtPen(&glyph, false);
	// SPDX-SnippetEnd
}


void
PDFWriter::DrawString(char *string, float escapementNoSpace,
	float escapementSpace)
{
	REPORT(kDebug, fPage, "DrawString string=\"%s\", escapementNoSpace=%f, "
		"escapementSpace=%f, at %f, %f", string, escapementNoSpace,
		escapementSpace, fState->penX, fState->penY);

	if (IsDrawing()) {
		// text color is always the high color and not the pattern!
		SetColor(fState->foregroundColor);
	}
	// convert string to UTF8
	BString utf8;
	if (fState->beFont.Encoding() == B_UNICODE_UTF8) {
		utf8 = string;
	} else {
		ToUtf8(fState->beFont.Encoding()-1, string, utf8);
	}

	// convert string in UTF8 to unicode UCS2
	BString unicode;
	ToUnicode(utf8.String(), unicode);
	// need font object to calculate width of utf8 code point
	BFont font = fState->beFont;
	font.SetEncoding(B_UNICODE_UTF8);
	// constants to calculate position of next character
	const double rotation = DEGREE2RAD(fState->beFont.Rotation());
	const bool rotate = rotation != 0.0;
	const double cos1 = rotate ? cos(rotation) : 1;
	const double sin1 = rotate ? -sin(rotation) : 0;

	BPoint start(fState->penX, fState->penY);

	BeginTransparency();
	// If !MakesPDF() all the effort below just for the bounding box!
	// draw each character
	const char *c = utf8.String();
	const unsigned char *u = (unsigned char*)unicode.String();
	for (int i = 0; i < unicode.Length(); i += 2) {
		int s = CodePointSize((char*)c);

		float w = font.StringWidth(c, s);

		if (MakesPDF() && IsClipping()) {
			ClipChar(&font, (char*)u, c, s, w);
		} else {
			DrawChar(u[0]*256+u[1], c, s);
		}

		// position of next character
		if (*(unsigned char*)c <= 0x20) { // should test if c is a white-space!
			w += escapementSpace;
		} else {
			w += escapementNoSpace;
		}

		fState->penX += w * cos1;
		fState->penY += w * sin1;

		// next character
		c += s; u += 2;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Underline and strikeout, where the screen draws them
	// (distro/app_server/skia/SkiaText.cpp, _DrawTextLines(), from
	// AGGTextRenderer): size / 12 wide, the underline 2.5 under the
	// baseline, the strikeout a quarter of ascent plus descent above it.
	// From the pen at the start to the pen at the end of the string.
	const uint16 face = fState->beFont.Face();
	if (MakesPDF() && !IsClipping()
		&& (face & (B_UNDERSCORE_FACE | B_STRIKEOUT_FACE)) != 0
		&& unicode.Length() > 0) {
		font_height lineHeight;
		font.GetHeight(&lineHeight);
		// Down from the baseline, in view coordinates, turned with the text.
		const double downX = -sin1;
		const double downY = cos1;
		PDF_setlinewidth(fPdf, scale(fState->beFont.Size() / 12.0f));
		PDF_setlinecap(fPdf, 0);
		if ((face & B_UNDERSCORE_FACE) != 0) {
			const double d = 2.5;
			PDF_moveto(fPdf, tx(start.x + downX * d), ty(start.y + downY * d));
			PDF_lineto(fPdf, tx(fState->penX + downX * d),
				ty(fState->penY + downY * d));
			PDF_stroke(fPdf);
		}
		if ((face & B_STRIKEOUT_FACE) != 0) {
			const double d = -(lineHeight.ascent + lineHeight.descent) / 4.0
				+ 0.5;
			PDF_moveto(fPdf, tx(start.x + downX * d), ty(start.y + downY * d));
			PDF_lineto(fPdf, tx(fState->penX + downX * d),
				ty(fState->penY + downY * d));
			PDF_stroke(fPdf);
		}
	}
	// SPDX-SnippetEnd
	EndTransparency();

	// text line processing (for non rotated text only!)
	BPoint end(fState->penX, fState->penY);
	BRect bounds;
	font_height height;

	font.GetHeight(&height);

	bounds.left = start.x;
	bounds.right = end.x;
	bounds.top = start.y - height.ascent;
	bounds.bottom = end.y   + height.descent;

	TextSegment* segment = new TextSegment(utf8.String(), start, escapementSpace,
		escapementNoSpace, &bounds, &font, pdfSystem());

	fTextLine.Add(segment);
}


bool
PDFWriter::EmbedFont(const char* name)
{
	static FontFile* cache = NULL;
	if (cache && strcmp(cache->Name(), name) == 0) return cache->Embed();

	const int n = fFonts->Length();
	for (int i = 0; i < n; i++) {
		FontFile* f = fFonts->At(i);
		if (strcmp(f->Name(), name) == 0) {
			cache = f;
			return f->Embed();
		}
	}
	return false;
}
