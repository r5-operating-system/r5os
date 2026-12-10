/*
 * Copyright 2003-2015, Haiku, Inc. All Rights Reserved.
 * Copyright (c) 2004 Daniel Furrer <assimil8or@users.sourceforge.net>
 * Copyright (c) 2003-4 Kian Duffy <myob@users.sourceforge.net>
 * Copyright (c) 1998,99 Kazuho Okui and Takashi Murai.
 *
 * Distributed unter the terms of the MIT License.
 *
 * Authors:
 *		Kian Duffy, myob@users.sourceforge.net
 *		Daniel Furrer, assimil8or@users.sourceforge.net
 *		Simon South, simon@simonsouth.net
 *		Siarzhuk Zharski, zharik@gmx.li
 */


#include "PrefHandler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <AutoDeleter.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Font.h>
#include <GraphicsDefs.h>
#include <Locale.h>
#include <Message.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PathFinder.h>

#include "Colors.h"
#include "Globals.h"
#include "TermConst.h"

#include <iostream>

/*
 * Startup preference settings.
 */
static const pref_defaults kTermDefaults[] = {
	{ PREF_COLS,				"80" },
	{ PREF_ROWS,				"25" },

//	No need for PREF_HALF_FONT_FAMILY/_STYLE/_SIZE defaults here,
//	these entries will be filled with corresponding params
//	of the current system fixed font if they are not
//	available in the settings file

	{ PREF_TEXT_FORE_COLOR,		"  0,   0,   0" },
	{ PREF_TEXT_BACK_COLOR,		"255, 255, 255" },
	{ PREF_CURSOR_FORE_COLOR,	"255, 255, 255" },
	{ PREF_CURSOR_BACK_COLOR,	"  0,   0,   0" },
	{ PREF_SELECT_FORE_COLOR,	"255, 255, 255" },
	{ PREF_SELECT_BACK_COLOR,	"  0,   0,   0" },

	{ PREF_IM_FORE_COLOR,		"  0,   0,   0" },
	{ PREF_IM_BACK_COLOR,		"152, 203, 255" },
	{ PREF_IM_SELECT_COLOR,		"255, 152, 152" },

	{ PREF_ANSI_BLACK_COLOR,	" 40,  40,  40" },
	{ PREF_ANSI_RED_COLOR,		"204,   0,   0" },
	{ PREF_ANSI_GREEN_COLOR,	" 78, 154,   6" },
	{ PREF_ANSI_YELLOW_COLOR,	"218, 168,   0" },
	{ PREF_ANSI_BLUE_COLOR,		" 51, 102, 152" },
	{ PREF_ANSI_MAGENTA_COLOR,	"115,  68, 123" },
	{ PREF_ANSI_CYAN_COLOR,		"  6, 152, 154" },
	{ PREF_ANSI_WHITE_COLOR,	"245, 245, 245" },

	{ PREF_ANSI_BLACK_HCOLOR,	"128, 128, 128" },
	{ PREF_ANSI_RED_HCOLOR,		"255,   0,   0" },
	{ PREF_ANSI_GREEN_HCOLOR,	"  0, 255,   0" },
	{ PREF_ANSI_YELLOW_HCOLOR,	"255, 255,   0" },
	{ PREF_ANSI_BLUE_HCOLOR,	"  0,   0, 255" },
	{ PREF_ANSI_MAGENTA_HCOLOR,	"255,   0, 255" },
	{ PREF_ANSI_CYAN_HCOLOR,	"  0, 255, 255" },
	{ PREF_ANSI_WHITE_HCOLOR,	"255, 255, 255" },

	{ PREF_HISTORY_SIZE,		"10000" },

	{ PREF_TEXT_ENCODING,		"UTF-8" },

	{ PREF_IM_AWARE,			"0"},

	{ PREF_TAB_TITLE,			"%1d: %p%e" },
	{ PREF_WINDOW_TITLE,		"%T% i: %t" },
	{ PREF_BLINK_CURSOR,		PREF_TRUE },
	{ PREF_USE_OPTION_AS_META,	PREF_FALSE },
	{ PREF_WARN_ON_EXIT,		PREF_TRUE },
	{ PREF_CURSOR_STYLE,		PREF_BLOCK_CURSOR },
	{ PREF_BOLD_STYLE,			PREF_BOLD_USE_FONT },
	{ PREF_BRIGHTEN_ANSI,		PREF_TRUE },

	{ PREF_ALTERNATE_SCROLL,	PREF_FALSE },

	{ NULL, NULL},
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Haiku's Default scheme follows the light or dark mode (issue #5207).
// While the scheme colours are exactly the Default scheme (black on white,
// kTermDefaults), getRGB() returns the document colours of the current mode
// in dark mode, with the cursor and selection inverted as in Default, and the
// ANSI colours of Haiku's own Relaxed scheme, made for a dark background and
// read from its theme file (data/Terminal/Themes/Relaxed); without that file
// the ANSI colours stay Default's.
// The settings keep the Default colours, so the colour scheme menu still says
// Default. Any other scheme, or a colour the person picked, stays as chosen.

enum {
	kR5DocumentText,
	kR5DocumentBackground
};

struct r5_document_color {
	const char*	key;
	int32		source;
};

static const r5_document_color kR5DocumentColors[] = {
	{ PREF_TEXT_FORE_COLOR,		kR5DocumentText },
	{ PREF_TEXT_BACK_COLOR,		kR5DocumentBackground },
	{ PREF_CURSOR_FORE_COLOR,	kR5DocumentBackground },
	{ PREF_CURSOR_BACK_COLOR,	kR5DocumentText },
	{ PREF_SELECT_FORE_COLOR,	kR5DocumentBackground },
	{ PREF_SELECT_BACK_COLOR,	kR5DocumentText },
};

static const int32 kR5DocumentColorCount
	= sizeof(kR5DocumentColors) / sizeof(kR5DocumentColors[0]);

static const char* const kR5ANSIKeys[kANSIColorCount] = {
	PREF_ANSI_BLACK_COLOR,
	PREF_ANSI_RED_COLOR,
	PREF_ANSI_GREEN_COLOR,
	PREF_ANSI_YELLOW_COLOR,
	PREF_ANSI_BLUE_COLOR,
	PREF_ANSI_MAGENTA_COLOR,
	PREF_ANSI_CYAN_COLOR,
	PREF_ANSI_WHITE_COLOR,
	PREF_ANSI_BLACK_HCOLOR,
	PREF_ANSI_RED_HCOLOR,
	PREF_ANSI_GREEN_HCOLOR,
	PREF_ANSI_YELLOW_HCOLOR,
	PREF_ANSI_BLUE_HCOLOR,
	PREF_ANSI_MAGENTA_HCOLOR,
	PREF_ANSI_CYAN_HCOLOR,
	PREF_ANSI_WHITE_HCOLOR
};

static const int32 kR5DarkColorCount = kR5DocumentColorCount
	+ kANSIColorCount;

static const char* const kR5DarkANSIScheme = "Terminal/Themes/Relaxed";


struct r5_ansi_colors {
	rgb_color	colors[kANSIColorCount];
};


static rgb_color
r5_parse_rgb(const char* value)
{
	int red = 0;
	int green = 0;
	int blue = 0;
	if (value != NULL)
		sscanf(value, "%d, %d, %d", &red, &green, &blue);
	return make_color(red, green, blue);
}


static const char*
r5_default_value(const char* key)
{
	for (const pref_defaults* item = kTermDefaults; item->key != NULL;
			item++) {
		if (strcmp(item->key, key) == 0)
			return item->item;
	}
	return NULL;
}


//! The key of scheme colour \a index: the document colours, then ANSI 0 - 15.
static const char*
r5_dark_key(int32 index)
{
	if (index < kR5DocumentColorCount)
		return kR5DocumentColors[index].key;
	return kR5ANSIKeys[index - kR5DocumentColorCount];
}


static int32
r5_dark_color_index(const char* key)
{
	for (int32 i = 0; i < kR5DarkColorCount; i++) {
		if (strcmp(r5_dark_key(i), key) == 0)
			return i;
	}
	return -1;
}


/*!	Reads the ANSI colours of the Relaxed scheme from its theme file, the way
	LoadThemes() reads every scheme. Without the file they are Default's.
*/
static r5_ansi_colors
r5_load_dark_ansi_colors()
{
	r5_ansi_colors result;
	for (uint i = 0; i < kANSIColorCount; i++)
		result.colors[i] = r5_parse_rgb(r5_default_value(kR5ANSIKeys[i]));

	BStringList paths;
	if (BPathFinder::FindPaths(B_FIND_PATH_DATA_DIRECTORY, kR5DarkANSIScheme,
			B_FIND_PATH_EXISTING_ONLY, paths) != B_OK || paths.IsEmpty()) {
		return result;
	}

	PrefHandler theme(false);
	if (theme.OpenText(paths.StringAt(0).String()) != B_OK)
		return result;

	color_scheme scheme;
	theme.LoadColorScheme(&scheme);
	const ansi_color_scheme& normal = scheme.ansi_colors;
	const ansi_color_scheme& bright = scheme.ansi_colors_h;
	const rgb_color loaded[kANSIColorCount] = {
		normal.black, normal.red, normal.green, normal.yellow,
		normal.blue, normal.magenta, normal.cyan, normal.white,
		bright.black, bright.red, bright.green, bright.yellow,
		bright.blue, bright.magenta, bright.cyan, bright.white
	};
	for (uint i = 0; i < kANSIColorCount; i++)
		result.colors[i] = loaded[i];
	return result;
}


static const r5_ansi_colors&
r5_dark_ansi_colors()
{
	// Read once per Terminal, on first use in dark mode.
	static const r5_ansi_colors sColors = r5_load_dark_ansi_colors();
	return sColors;
}


static bool
r5_dark_mode()
{
	return ui_color(B_PANEL_BACKGROUND_COLOR).IsDark();
}


//! True while every scheme colour is still Haiku's Default scheme.
static bool
r5_follows_mode(const BMessage& container)
{
	for (int32 i = 0; i < kR5DarkColorCount; i++) {
		const char* stored = container.FindString(r5_dark_key(i));
		const char* defaultValue = r5_default_value(r5_dark_key(i));
		if (stored == NULL || defaultValue == NULL)
			return false;
		if (r5_parse_rgb(stored) != r5_parse_rgb(defaultValue))
			return false;
	}
	return true;
}


static rgb_color
r5_dark_color(int32 index)
{
	if (index >= kR5DocumentColorCount)
		return r5_dark_ansi_colors().colors[index - kR5DocumentColorCount];

	if (kR5DocumentColors[index].source == kR5DocumentText)
		return ui_color(B_DOCUMENT_TEXT_COLOR);
	return ui_color(B_DOCUMENT_BACKGROUND_COLOR);
}
// SPDX-SnippetEnd


PrefHandler *PrefHandler::sPrefHandler = NULL;


PrefHandler::PrefHandler(bool loadSettings)
	:
	fContainer('Pref')
{
	_LoadFromDefault(kTermDefaults);

	if (loadSettings) {
		BPath path;
		GetDefaultPath(path);
		OpenText(path.Path());

		// Add the builtin schemes
		if (gColorSchemes == NULL) {
			LoadThemes();
		}
	}

	// TODO: If no fixed font is available, be_fixed_font
	// points to a proportional font.
	if (IsFontUsable(be_fixed_font))
		_ConfirmFont(be_fixed_font);
	else {
		int32 numFamilies = count_font_families();
		for (int32 i = 0; i < numFamilies; i++) {
			font_family family;
			uint32 flags;
			if (get_font_family(i, &family, &flags) == B_OK) {
				font_style style;
				int32 numStyles = count_font_styles(family);
				for (int32 j = 0; j < numStyles; j++) {
					if (get_font_style(family, j, &style) == B_OK) {
						BFont fallBackFont;
						fallBackFont.SetFamilyAndStyle(family, style);
						if (IsFontUsable(fallBackFont)) {
							_ConfirmFont(&fallBackFont);
							return;
						}
					}
				}
			}
		}
	}
}


PrefHandler::PrefHandler(const PrefHandler* p)
{
	fContainer = p->fContainer;
}


PrefHandler::~PrefHandler()
{
}


/* static */
PrefHandler *
PrefHandler::Default()
{
	if (sPrefHandler == NULL)
		sPrefHandler = new PrefHandler();
	return sPrefHandler;
}


/* static */
void
PrefHandler::DeleteDefault()
{
	delete sPrefHandler;
	sPrefHandler = NULL;
}


/* static */
void
PrefHandler::SetDefault(PrefHandler *prefHandler)
{
	DeleteDefault();
	sPrefHandler = prefHandler;
}


/* static */
status_t
PrefHandler::GetDefaultPath(BPath& path)
{
	status_t status;
	status = find_directory(B_USER_SETTINGS_DIRECTORY, &path, true);
	if (status != B_OK)
		return status;

	status = path.Append("Terminal");
	if (status != B_OK)
		return status;

	// Just create the directory. Harmless if already there
	status = create_directory(path.Path(), 0755);
	if (status != B_OK)
		return status;

	return path.Append("Default");
}


status_t
PrefHandler::OpenText(const char *path)
{
	return _LoadFromTextFile(path);
}


void
PrefHandler::SaveDefaultAsText()
{
	BPath path;
	if (GetDefaultPath(path) == B_OK)
		SaveAsText(path.Path(), PREFFILE_MIMETYPE);
}


void
PrefHandler::SaveAsText(const char *path, const char *mimetype,
	const char *signature)
{
	// make sure the target path exists
#if 0
	BPath directoryPath(path);
	if (directoryPath.GetParent(&directoryPath) == B_OK)
		create_directory(directoryPath.Path(), 0755);
#endif

	BFile file(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	char buffer[512];
	type_code type;
	const char *key;

	for (int32 i = 0;
#ifdef B_BEOS_VERSION_DANO
			fContainer.GetInfo(B_STRING_TYPE, i, &key, &type) == B_OK;
#else
			fContainer.GetInfo(B_STRING_TYPE, i, (char**)&key, &type) == B_OK;
#endif
			i++) {
		int len = snprintf(buffer, sizeof(buffer), "\"%s\" , \"%s\"\n",
				key, getString(key));
		file.Write(buffer, len);
	}

	if (mimetype != NULL) {
		BNodeInfo info(&file);
		info.SetType(mimetype);
		info.SetPreferredApp(signature);
	}
}


static int
SortByName(const color_scheme *lhs, const color_scheme *rhs)
{
	return strcmp(lhs->name, rhs->name);
}


void
PrefHandler::LoadThemes()
{
	gColorSchemes = new BObjectList<const color_scheme, true>(10);

	BStringList paths;

	if (BPathFinder::FindPaths(B_FIND_PATH_DATA_DIRECTORY,
			"Terminal/Themes/", B_FIND_PATH_EXISTING_ONLY, paths) == B_OK)
		paths.DoForEach(PrefHandler::_LoadThemesFromDirectory);

	if (BPathFinder::FindPaths(B_FIND_PATH_SETTINGS_DIRECTORY,
			"Terminal/Themes/", B_FIND_PATH_EXISTING_ONLY, paths) == B_OK)
		paths.DoForEach(PrefHandler::_LoadThemesFromDirectory);

	gColorSchemes->SortItems(SortByName);
}


void
PrefHandler::LoadColorScheme(color_scheme* scheme)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A scheme is what is stored, not what the dark mode shows, so the
	// Default scheme is still recognized as Default in dark mode.
	auto getRGB = [this](const char* key) {
		return r5_parse_rgb(fContainer.FindString(key));
	};
	// SPDX-SnippetEnd

	scheme->text_fore_color = getRGB(PREF_TEXT_FORE_COLOR);
	scheme->text_back_color = getRGB(PREF_TEXT_BACK_COLOR);
	scheme->select_fore_color = getRGB(PREF_SELECT_FORE_COLOR);
	scheme->select_back_color = getRGB(PREF_SELECT_BACK_COLOR);
	scheme->cursor_fore_color = getRGB(PREF_CURSOR_FORE_COLOR);
	scheme->cursor_back_color = getRGB(PREF_CURSOR_BACK_COLOR);
	scheme->ansi_colors.black = getRGB(PREF_ANSI_BLACK_COLOR);
	scheme->ansi_colors.red = getRGB(PREF_ANSI_RED_COLOR);
	scheme->ansi_colors.green = getRGB(PREF_ANSI_GREEN_COLOR);
	scheme->ansi_colors.yellow = getRGB(PREF_ANSI_YELLOW_COLOR);
	scheme->ansi_colors.blue = getRGB(PREF_ANSI_BLUE_COLOR);
	scheme->ansi_colors.magenta = getRGB(PREF_ANSI_MAGENTA_COLOR);
	scheme->ansi_colors.cyan = getRGB(PREF_ANSI_CYAN_COLOR);
	scheme->ansi_colors.white = getRGB(PREF_ANSI_WHITE_COLOR);
	scheme->ansi_colors_h.black = getRGB(PREF_ANSI_BLACK_HCOLOR);
	scheme->ansi_colors_h.red = getRGB(PREF_ANSI_RED_HCOLOR);
	scheme->ansi_colors_h.green = getRGB(PREF_ANSI_GREEN_HCOLOR);
	scheme->ansi_colors_h.yellow = getRGB(PREF_ANSI_YELLOW_HCOLOR);
	scheme->ansi_colors_h.blue = getRGB(PREF_ANSI_BLUE_HCOLOR);
	scheme->ansi_colors_h.magenta = getRGB(PREF_ANSI_MAGENTA_HCOLOR);
	scheme->ansi_colors_h.cyan = getRGB(PREF_ANSI_CYAN_HCOLOR);
	scheme->ansi_colors_h.white = getRGB(PREF_ANSI_WHITE_HCOLOR);
}


int32
PrefHandler::getInt32(const char *key)
{
	const char *value = fContainer.FindString(key);
	if (value == NULL)
		return 0;

	return atoi(value);
}


float
PrefHandler::getFloat(const char *key)
{
	const char *value = fContainer.FindString(key);
	if (value == NULL)
		return 0;

	return atof(value);
}


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Terminal getString"

const char*
PrefHandler::getString(const char *key)
{
	const char *buffer;
	if (fContainer.FindString(key, &buffer) != B_OK)
		buffer = B_TRANSLATE("Error!");

	//printf("%x GET %s: %s\n", this, key, buf);
	return buffer;
}


bool
PrefHandler::getBool(const char *key)
{
	const char *value = fContainer.FindString(key);
	if (value == NULL)
		return false;

	return strcmp(value, PREF_TRUE) == 0;
}


int
PrefHandler::getCursor(const char *key)
{
	const char *value = fContainer.FindString(key);
	if (value != NULL && strcmp(value, PREF_BLOCK_CURSOR) != 0) {
		if (strcmp(value, PREF_UNDERLINE_CURSOR) == 0)
			return UNDERLINE_CURSOR;
		if (strcmp(value, PREF_IBEAM_CURSOR) == 0)
			return IBEAM_CURSOR;
	}
	return BLOCK_CURSOR;
}


int
PrefHandler::getBoldStyle(const char* key)
{
	const char* value = fContainer.FindString(key);
	if (value != NULL && strcmp(value, PREF_BOLD_USE_FONT) != 0) {
		if (strcmp(value, PREF_BOLD_SIMULATED) == 0)
			return BOLD_SIMULATED;
		if (strcmp(value, PREF_BOLD_NONE) == 0)
			return BOLD_NONE;
	}
	return BOLD_USE_FONT;
}


void
PrefHandler::setBoldStyle(const char* key, int data)
{
	switch (data) {
		case BOLD_USE_FONT:
			setString(key, PREF_BOLD_USE_FONT);
			break;
		case BOLD_SIMULATED:
			setString(key, PREF_BOLD_SIMULATED);
			break;
		case BOLD_NONE:
			setString(key, PREF_BOLD_NONE);
			break;
	}
}


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Terminal getRGB"

/** Returns RGB data from given key. */

rgb_color
PrefHandler::getRGB(const char *key)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32 darkIndex = r5_dark_color_index(key);
	if (darkIndex >= 0 && r5_dark_mode() && r5_follows_mode(fContainer))
		return r5_dark_color(darkIndex);
	// SPDX-SnippetEnd

	rgb_color col;
	int r, g, b;

	if (const char *s = fContainer.FindString(key)) {
		sscanf(s, "%d, %d, %d", &r, &g, &b);
	} else {
		fprintf(stderr,
			"PrefHandler::getRGB(%s) - key not found\n", key);
		r = g = b = 0;
	}

	col.red = r;
	col.green = g;
	col.blue = b;
	col.alpha = 255;
	return col;
}


/** Setting Int32 data with key. */

void
PrefHandler::setInt32(const char *key, int32 data)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%d", (int)data);
	setString(key, buffer);
}


/** Setting Float data with key */

void
PrefHandler::setFloat(const char *key, float data)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%g", data);
	setString(key, buffer);
}


/** Setting Bool data with key */

void
PrefHandler::setBool(const char *key, bool data)
{
	if (data)
		setString(key, PREF_TRUE);
	else
		setString(key, PREF_FALSE);
}


/** Setting CString data with key */

void
PrefHandler::setString(const char *key, const char *data)
{
	//printf("%x SET %s: %s\n", this, key, data);
	fContainer.RemoveName(key);
	fContainer.AddString(key, data);
}


/** Setting RGB data with key */

void
PrefHandler::setRGB(const char *key, const rgb_color data)
{
	char buffer[32];

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A colour changed while Default shows the dark mode: keep the dark
	// colours the person sees, and change only this one on top of them.
	// Setting the colour that is already shown (the colour list does that
	// when a row is selected) changes nothing, so Default stays Default.
	int32 darkIndex = r5_dark_color_index(key);
	if (darkIndex >= 0 && r5_dark_mode() && r5_follows_mode(fContainer)) {
		rgb_color shown = r5_dark_color(darkIndex);
		if (shown.red == data.red && shown.green == data.green
			&& shown.blue == data.blue) {
			return;
		}

		for (int32 i = 0; i < kR5DarkColorCount; i++) {
			rgb_color dark = r5_dark_color(i);
			snprintf(buffer, sizeof(buffer), "%d, %d, %d", dark.red,
				dark.green, dark.blue);
			setString(r5_dark_key(i), buffer);
		}
	}
	// SPDX-SnippetEnd

	snprintf(buffer, sizeof(buffer), "%d, %d, %d", data.red, data.green, data.blue);
	setString(key, buffer);
}


/** Check any peference stored or not. */

bool
PrefHandler::IsEmpty() const
{
	return fContainer.IsEmpty();
}


void
PrefHandler::_ConfirmFont(const BFont *fallbackFont)
{
	font_family family;
	font_style style;

	const char *prefFamily = getString(PREF_HALF_FONT_FAMILY);
	int32 familiesCount = (prefFamily != NULL) ? count_font_families() : 0;

	for (int32 i = 0; i < familiesCount; i++) {
		if (get_font_family(i, &family) != B_OK
			|| strcmp(family, prefFamily) != 0)
			continue;

		const char *prefStyle = getString(PREF_HALF_FONT_STYLE);
		int32 stylesCount = (prefStyle != NULL) ? count_font_styles(family) : 0;

		for (int32 j = 0; j < stylesCount; j++) {
			// check style if we can safely use this font
			if (get_font_style(family, j, &style) == B_OK
				&& strcmp(style, prefStyle) == 0)
				return;
		}
	}

	// use fall-back font
	fallbackFont->GetFamilyAndStyle(&family, &style);
	setString(PREF_HALF_FONT_FAMILY, family);
	setString(PREF_HALF_FONT_STYLE, style);
	setInt32(PREF_HALF_FONT_SIZE, fallbackFont->Size());
}


status_t
PrefHandler::_LoadFromDefault(const pref_defaults* defaults)
{
	if (defaults == NULL)
		return B_ERROR;

	while (defaults->key) {
		setString(defaults->key, defaults->item);
		++defaults;
	}

	return B_OK;
}


/**	Text is "key","Content"
 *	Comment : Start with '#'
 */

status_t
PrefHandler::_LoadFromTextFile(const char * path)
{
	char buffer[1024];
	char key[B_FIELD_NAME_LENGTH], data[512];
	int n;
	FILE *file;

	file = fopen(path, "r");
	if (file == NULL)
		return B_ENTRY_NOT_FOUND;

	while (fgets(buffer, sizeof(buffer), file) != NULL) {
		if (*buffer == '#')
			continue;

		n = sscanf(buffer, "%*[\"]%[^\"]%*[\"]%*[^\"]%*[\"]%[^\"]", key, data);
		if (n == 2)
			setString(key, data);
	}

	fclose(file);
	return B_OK;
}


bool
PrefHandler::_LoadThemesFromDirectory(const BString &directory)
{
	BDirectory *themes = new BDirectory(directory.String());
	if (themes == NULL)
		return false;

	BEntry entry;
	BPath path;
	FindColorSchemeByName comparator;
	while (themes->GetNextEntry(&entry) == B_OK)
	{
		if (entry.GetPath(&path) != B_OK)
			continue;

		PrefHandler *themeHandler = new PrefHandler(false);
		ObjectDeleter<PrefHandler> themeHandlerDeleter(themeHandler);
		themeHandler->_LoadFromTextFile(path.Path());

		const char *name = themeHandler->fContainer.GetString(PREF_THEME_NAME, NULL);

		if (name == NULL || strlen(name) == 0)
			continue;

		comparator.scheme_name = name;

		const color_scheme *scheme = gColorSchemes->FindIf(comparator);

		if (scheme != NULL) {
			// Scheme with this name exists, replace with this version instead
			gColorSchemes->RemoveItem(scheme);
		}

		color_scheme *newScheme = new color_scheme();
		newScheme->name = strdup(name);
		themeHandler->LoadColorScheme(newScheme);
		gColorSchemes->AddItem(newScheme);
	}

	return false;
}
