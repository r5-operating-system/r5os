/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_PREFERENCES_H
#define WRITAN_PREFERENCES_H


#include <Rect.h>
#include <String.h>

#include <functional>
#include <utility>
#include <vector>


enum writan_units {
	WRITAN_UNITS_CENTIMETERS	= 0,
	WRITAN_UNITS_INCHES		= 1,
	WRITAN_UNITS_POINTS		= 2
};


// Writan's settings, a flattened BMessage in
// ~/config/settings/Writan/Writan_settings.
struct WritanPreferences {
	bool			letter;			// A4 when false
	int32			units;			// writan_units
	BString			fontFamily;
	float			fontSize;
	bool			autosave;
	BRect			windowFrame;
	bool			showPanel;
	bool			showRuler;
	bool			checkSpelling;	// Tools > Check spelling as you type
	int32			zoom;			// percent
	int32			typesVersion;	// the file types Writan set up
	// Round 6: the name on tracked changes and comments ("": the full name
	// of the account), and the comment margin (Review > Show comments).
	BString			author;
	bool			showComments;
	// Round 7: Insert, Symbol: the symbols used last, newest first (UTF-8,
	// at most 16).
	BString			recentSymbols;
	// Round 7: Tools, AutoCorrect options. The person's own entries
	// (added, or in place of a built-in one) and the built-in ones they
	// deleted.
	bool			replaceText;
	bool			smartQuotes;
	std::vector<std::pair<BString, BString> > autoCorrectEntries;
	std::vector<BString> autoCorrectRemoved;
	// Save as: the format chosen last in the save panel's Format menu (a
	// translator type, or R5_DOCUMENT_FORMAT); ODT at first.
	int32			saveFormat;

					WritanPreferences();

	void			SetDefaults();
	status_t		Load();
	status_t		Save() const;

	// Review 4.1: all fields, so every change is saved. SettingsEqual()
	// compares only what the settings window shows.
	bool			SettingsEqual(const WritanPreferences& other) const;
	bool			operator==(const WritanPreferences& other) const;
	bool			operator!=(const WritanPreferences& other) const
						{ return !(*this == other); }
};


// The settings of the running Writan, shared by its windows (each in its
// own thread). Setting them saves them.
WritanPreferences writan_preferences();
void writan_set_preferences(const WritanPreferences& preferences);
// Changes the settings under their lock and saves them; returns the result.
// Use it to change some fields: a window that set the whole struct would
// undo what another window changed meanwhile.
WritanPreferences writan_change_preferences(
	const std::function<void(WritanPreferences&)>& change);

// The folder of Writan's settings and recovery copies; created.
status_t writan_settings_directory(BString* path, const char* sub = NULL);

// A length in points as text in `units`, and back. Back returns false for
// text that is not a number.
BString writan_format_length(float points, int32 units);
bool writan_parse_length(const char* text, int32 units, float* points);
const char* writan_unit_label(int32 units);
// A font size as the person's language writes numbers ("10,5" in Dutch),
// with " pt" after it when `withUnit`.
BString writan_format_point_size(float size, bool withUnit);

// The name on new changes and comments: the setting, else the full name of
// the signed-in account, else its login name.
BString writan_account_name();
BString writan_author();


#endif	// WRITAN_PREFERENCES_H
