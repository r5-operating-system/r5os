/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_DEFS_H
#define WRITAN_DEFS_H


#include <SupportDefs.h>


#define WRITAN_SIGNATURE		"application/x-vnd.R5-Writan"
#define WRITAN_SETTINGS_DIR	"Writan"
#define WRITAN_SETTINGS_FILE	"Writan_settings"
#define WRITAN_RECOVERY_DIR	"recovery"

// The ODT translator's type and MIME type (distro/translators/odt/ODT.h).
#define WRITAN_ODT_FORMAT	'ODT '
#define WRITAN_ODT_MIME		"application/vnd.oasis.opendocument.text"
#define WRITAN_RTF_FORMAT	'RTF '
// The DOCX translator's type and MIME type (distro/translators/docx/DOCX.h).
#define WRITAN_DOCX_FORMAT	'DOCX'
#define WRITAN_DOCX_MIME		"application/vnd.openxmlformats-officedocument." \
	"wordprocessingml.document"


enum {
	// File
	MSG_NEW					= 'qnew',
	MSG_NEW_FROM_TEMPLATE	= 'qntp',	// shows the template chooser
	MSG_TEMPLATE_CHOSEN		= 'qtch',	// int32 "template" or ref "refs"
	MSG_SAVE_AS_TEMPLATE	= 'qsat',	// asks the name
	MSG_TEMPLATE_NAME		= 'qtpn',	// string "name"
	MSG_OPEN				= 'qopn',
	MSG_SAVE				= 'qsav',
	MSG_SAVE_AS				= 'qsas',
	MSG_SAVE_AS_PDF			= 'qpdf',
	MSG_PAGE_SETUP			= 'qpgs',
	MSG_PRINT				= 'qprt',
	MSG_CLOSE				= 'qcls',

	// Edit
	MSG_UNDO				= 'qund',
	MSG_REDO				= 'qred',
	MSG_SELECT_ALL			= 'qsla',

	// View
	MSG_TOGGLE_PANEL		= 'qpnl',
	MSG_TOGGLE_RULER		= 'qrul',
	MSG_ZOOM_IN				= 'qzin',
	MSG_ZOOM_OUT			= 'qzot',
	MSG_ZOOM_ACTUAL			= 'qz10',
	MSG_ZOOM_SET			= 'qzst',	// int32 "zoom", percent

	// Insert
	MSG_LINE_BREAK			= 'qlbr',
	MSG_INSERT_TABLE		= 'qitb',	// asks the size
	MSG_INSERT_TABLE_SIZE	= 'qits',	// int32 "rows", "columns",
										// bool "header"
	MSG_INSERT_IMAGE		= 'qiim',	// asks the file
	MSG_IMAGE_FILE			= 'qiif',	// "refs"; bool "replace"
	MSG_INSERT_LINK			= 'qilk',	// asks the address
	MSG_SET_LINK			= 'qslk',	// string "url", "" removes it
	MSG_INSERT_BOOKMARK		= 'qibm',	// asks the name
	MSG_BOOKMARK_NAME		= 'qbmn',	// string "name"
	MSG_INSERT_REFERENCE	= 'qirf',	// asks the bookmark
	MSG_REFERENCE			= 'qref',	// int32 "bookmark", "form"
	MSG_INSERT_CONTENTS		= 'qitc',
	MSG_INSERT_FOOTNOTE		= 'qifn',
	MSG_INSERT_ENDNOTE		= 'qien',
	MSG_SECTION_BREAK		= 'qsbr',
	MSG_COLUMN_BREAK		= 'qcbr',
	MSG_INSERT_TEXT_BOX		= 'qitx',
	MSG_INSERT_SHAPE		= 'qish',	// int32 "shape" (shape_kind)
	MSG_INSERT_CHART		= 'qich',	// from the table the caret is in

	// Table: the table the caret is in
	MSG_TABLE_ROW			= 'qtrw',	// int32 "where": 0 above, 1 below;
										// bool "tab": the caret goes there
	MSG_TABLE_COLUMN		= 'qtcl',	// int32 "where": 0 left, 1 right
	MSG_TABLE_DELETE_ROW	= 'qtdr',
	MSG_TABLE_DELETE_COLUMN	= 'qtdc',
	MSG_TABLE_DELETE		= 'qtdt',
	MSG_TABLE_MERGE			= 'qtmg',
	MSG_TABLE_SPLIT			= 'qtsp',
	MSG_TABLE_FORMAT		= 'qtfm',	// any of int32 "rows", "columns",
										// "borders"; bool "header",
										// "banded"; rgb "shading"
	MSG_CELL_ALIGN			= 'qcal',	// int32 "align", "vertical"

	// Image: the chosen image
	MSG_IMAGE_FORMAT		= 'qifm',	// any of float "width", "height";
										// bool "keep";
										// int32 "wrap"; string "caption",
										// "alt"
	MSG_IMAGE_RESET_SIZE	= 'qirs',
	MSG_IMAGE_REPLACE		= 'qirp',

	// Shape: the chosen shape, or the text box the caret is in
	MSG_SHAPE_FORMAT		= 'qsfm',	// any of float "width", "height",
										// "line width"; rgb "line", "fill"
										// (alpha 0 for none); int32
										// "align", "shape"; bool "flip";
										// string "alt"
	// Chart: the chosen chart
	MSG_CHART_FORMAT		= 'qcfm',	// any of float "width", "height";
										// int32 "kind", "align"; bool
										// "legend", "values"; string
										// "title", "alt"
	MSG_CHART_DATA			= 'qcdt',	// shows the grid of numbers
	MSG_CHART_DATA_SET		= 'qcds',	// message "chart": its archive

	// Format
	MSG_BOLD				= 'qbld',
	MSG_ITALIC				= 'qitl',
	MSG_UNDERLINE			= 'qudl',
	MSG_STRIKEOUT			= 'qstk',
	MSG_FONT_FAMILY			= 'qfam',	// string "family"
	MSG_FONT_SIZE			= 'qsiz',	// float "size"
	MSG_BIGGER				= 'qbig',
	MSG_SMALLER				= 'qsml',
	MSG_TEXT_COLOR			= 'qcol',	// rgb "color"
	MSG_HIGHLIGHT			= 'qhil',	// rgb "color", alpha 0 for none
	MSG_ALIGN				= 'qaln',	// int32 "align"; or "be:value"
	MSG_LINE_SPACING		= 'qlsp',	// float "spacing"
	MSG_PARAGRAPH			= 'qpar',	// paragraph fields, "mask"
	MSG_INDENT_MORE			= 'qinm',
	MSG_INDENT_LESS			= 'qinl',
	MSG_TAB_STOPS			= 'qtab',	// float "tab" (repeated)
	MSG_PAGE				= 'qpag',	// page fields
	MSG_PAGE_NUMBERS		= 'qpnm',	// "kind": 0 none, 1 "1",
										// 2 "Page 1", 3 "Page 1 of 3"
	MSG_PARAGRAPH_STYLE		= 'qpst',	// int32 "style"
	MSG_CHARACTER_STYLE		= 'qcst',	// int32 "style", 0 for none
	MSG_NEW_STYLE			= 'qnst',
	MSG_MATCH_STYLE			= 'qmst',	// int32 "style"
	MSG_BULLETS				= 'qbul',
	MSG_NUMBERS				= 'qnum',
	MSG_LIST_FORMAT			= 'qlfm',	// int32 "kind" (-1 none), "number"
	MSG_LIST_LEVEL			= 'qlvl',	// int32 "delta"
	MSG_FIND				= 'qfnd',
	MSG_FIND_NEXT			= 'qfnx',
	MSG_FIND_PREVIOUS		= 'qfpv',
	MSG_FIND_CHANGED		= 'qfch',
	MSG_REPLACE				= 'qrep',
	MSG_REPLACE_ALL			= 'qrpa',
	MSG_FIND_CLOSE			= 'qfcl',

	// Tools, Help
	MSG_WORD_COUNT			= 'qwrd',
	MSG_CHECK_SPELLING		= 'qspl',	// Check spelling as you type
	MSG_NEXT_MISSPELLING	= 'qspn',
	MSG_SET_LANGUAGE		= 'qlng',	// string "language", "" the
										// document's, "zxx" not checked
	MSG_LANGUAGE_MENU		= 'qlgm',	// point "where" (screen)
	MSG_HYPHENATION			= 'qhyp',	// the document's hyphenation
	MSG_SPELL_REPLACE		= 'qsrp',	// string "text"
	MSG_CONTEXT_MENU		= 'qctx',	// point "where" (screen)
	MSG_SETTINGS			= 'qset',
	MSG_ABOUT				= 'qabt',

	// Notices
	MSG_SELECTION_CHANGED	= 'qslc',
	MSG_DOCUMENT_CHANGED	= 'qdch',
	MSG_SETTINGS_CHANGED	= 'qstc',
	MSG_AUTOSAVE			= 'qats',
	MSG_RECOUNT				= 'qrcw',
	MSG_PANEL_TAB			= 'qptb',
	MSG_CARET_BLINK			= 'qblk',
	MSG_AUTO_SCROLL			= 'qasc',

	// Round 6: Review.
	MSG_TRACK_CHANGES		= 'qtrk',
	MSG_ACCEPT_CHANGE		= 'qacc',
	MSG_REJECT_CHANGE		= 'qrej',
	MSG_ACCEPT_ALL			= 'qaca',
	MSG_REJECT_ALL			= 'qrja',
	MSG_NEXT_CHANGE			= 'qnch',
	MSG_PREVIOUS_CHANGE		= 'qpch',
	MSG_NEW_COMMENT			= 'qncm',
	MSG_DELETE_COMMENT		= 'qdcm',	// int32 "id", else the current one
	MSG_NEXT_COMMENT		= 'qnxc',
	MSG_PREVIOUS_COMMENT	= 'qpvc',
	MSG_SHOW_COMMENTS		= 'qshc',
	MSG_EDIT_COMMENT		= 'qecm',	// int32 "id"
	MSG_REPLY_COMMENT		= 'qrcm',	// int32 "id"
	MSG_RESOLVE_COMMENT		= 'qrsc',	// int32 "id", bool "resolved"
	MSG_COMMENT_DONE		= 'qcmd',
	MSG_COMMENT_CANCEL		= 'qcmc',
	// Round 7
	MSG_CHANGE_CASE			= 'qcas',	// int32 "case", writan_case
	MSG_INSERT_SYMBOL		= 'qsym',	// opens the symbol window
	MSG_SYMBOL				= 'qsyc',	// string "text": put it at the caret
	MSG_COLUMNS				= 'qclm',	// int32 "columns" of the current section
	// Round 8: equations.
	MSG_INSERT_EQUATION		= 'qieq',	// string "linear": a ready-made one
	MSG_EQUATION_STRUCTURE	= 'qeqs',	// string "id": a gallery template
	MSG_EQUATION_ACTION		= 'qeqa',	// int32 "level", string "action"
	MSG_EQUATION_FORM		= 'qeqf',	// bool "linear"
	MSG_EQUATION_NORMAL		= 'qeqn'	// bool "normal": Normal text
};


#endif	// WRITAN_DEFS_H
