/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The part of the PDFlib API that PDF Writer uses, on top of libharu
 * (Zlib license, distro/print/libharu). PDFlib Lite is not open source;
 * this lets PDF Writer keep its drawing code while the PDF is made by
 * libharu (docs/PRINTERS.md, "Save as PDF").
 *
 * What PDFlib did and libharu does not, and what is left out on purpose:
 * - patterns: PDF_begin_pattern() returns -1, so PDF Writer paints with the
 *   plain colour;
 * - the "underline" and "strikeout" parameters are ignored: PDF Writer
 *   draws both lines itself, where the screen does (PDFText.cpp);
 * - text is UTF-8 with an embedded TrueType font. A font libharu cannot
 *   embed (Type 1, OpenType CFF) is drawn as glyph outlines. Helvetica is
 *   only used when no font is installed, and then only Latin-1;
 * - encryption and the PDF version are ignored (PDF Writer had them
 *   switched off).
 */
#ifndef PDFLIB_HARU_H
#define PDFLIB_HARU_H


#include <stddef.h>
#include <stdio.h>


typedef struct PDF_s PDF;

// PDFlib's page sizes, in points.
static const float a0_width = 2380.0f, a0_height = 3368.0f;
static const float a1_width = 1684.0f, a1_height = 2380.0f;
static const float a2_width = 1190.0f, a2_height = 1684.0f;
static const float a3_width = 842.0f, a3_height = 1190.0f;
static const float a4_width = 595.0f, a4_height = 842.0f;
static const float a5_width = 421.0f, a5_height = 595.0f;
static const float a6_width = 297.0f, a6_height = 421.0f;
static const float b5_width = 501.0f, b5_height = 709.0f;
static const float letter_width = 612.0f, letter_height = 792.0f;
static const float legal_width = 612.0f, legal_height = 1008.0f;
static const float ledger_width = 1224.0f, ledger_height = 792.0f;
static const float p11x17_width = 792.0f, p11x17_height = 1224.0f;

typedef void (*PDF_errorhandler)(PDF* p, int type, const char* message);
typedef size_t (*PDF_writeproc)(PDF* p, void* data, size_t size);

// PDFlib's exceptions; libharu reports through the error handler instead.
#define PDF_TRY(p)		if (true)
#define PDF_CATCH(p)	else

void		PDF_boot();
void		PDF_shutdown();
PDF*		PDF_new2(PDF_errorhandler errorHandler, void* allocProc,
				void* reallocProc, void* freeProc, void* opaque);
void		PDF_delete(PDF* p);
void*		PDF_get_opaque(PDF* p);
const char*	PDF_get_errmsg(PDF* p);

int			PDF_open_mem(PDF* p, PDF_writeproc writeProc);
void		PDF_close(PDF* p);

void		PDF_set_parameter(PDF* p, const char* key, const char* value);
void		PDF_set_value(PDF* p, const char* key, float value);
void		PDF_set_info(PDF* p, const char* key, const char* value);

void		PDF_begin_page(PDF* p, float width, float height);
void		PDF_end_page(PDF* p);
void		PDF_initgraphics(PDF* p);

void		PDF_save(PDF* p);
void		PDF_restore(PDF* p);
void		PDF_translate(PDF* p, float x, float y);
void		PDF_scale(PDF* p, float sx, float sy);
void		PDF_rotate(PDF* p, float degrees);

void		PDF_setlinewidth(PDF* p, float width);
void		PDF_setlinecap(PDF* p, int cap);
void		PDF_setlinejoin(PDF* p, int join);
void		PDF_setmiterlimit(PDF* p, float limit);
void		PDF_setcolor(PDF* p, const char* fillOrStroke,
				const char* colorSpace, float c1, float c2, float c3,
				float c4);

int			PDF_create_gstate(PDF* p, const char* optionList);
void		PDF_set_gstate(PDF* p, int gstate);

int			PDF_begin_pattern(PDF* p, float width, float height,
				float xStep, float yStep, int paintType);
void		PDF_end_pattern(PDF* p);

void		PDF_moveto(PDF* p, float x, float y);
void		PDF_lineto(PDF* p, float x, float y);
void		PDF_curveto(PDF* p, float x1, float y1, float x2, float y2,
				float x3, float y3);
void		PDF_closepath(PDF* p);
void		PDF_rect(PDF* p, float x, float y, float width, float height);
void		PDF_arc(PDF* p, float x, float y, float r, float alpha,
				float beta);
void		PDF_fill(PDF* p);
void		PDF_stroke(PDF* p);
void		PDF_clip(PDF* p);

void		PDF_create_pvf(PDF* p, const char* name, int length,
				const void* data, size_t size, const char* optionList);
int			PDF_delete_pvf(PDF* p, const char* name, int length);
int			PDF_load_image(PDF* p, const char* type, const char* name,
				int length, const char* optionList);
int			PDF_open_image_file(PDF* p, const char* type,
				const char* fileName, const char* stringParam,
				int intParam);
void		PDF_place_image(PDF* p, int image, float x, float y,
				float scale);
void		PDF_close_image(PDF* p, int image);

int			PDF_findfont(PDF* p, const char* fontName,
				const char* encoding, int embed);
void		PDF_setfont(PDF* p, int font, float size);
void		PDF_encoding_set_char(PDF* p, const char* encoding, int slot,
				const char* glyphName, int unicode);
void		PDF_set_text_pos(PDF* p, float x, float y);
void		PDF_show2(PDF* p, const char* text, int length);
void		PDF_begin_actual_text(PDF* p, const char* utf8, int length,
				float x, float y, float fontSize);
void		PDF_end_actual_text(PDF* p);

int			PDF_add_bookmark(PDF* p, const char* text, int parent,
				int open);
void		PDF_add_weblink(PDF* p, float llx, float lly, float urx,
				float ury, const char* url);
void		PDF_add_locallink(PDF* p, float llx, float lly, float urx,
				float ury, int page, const char* optionList);
void		PDF_set_border_style(PDF* p, const char* style, float width);


#endif	// PDFLIB_HARU_H
