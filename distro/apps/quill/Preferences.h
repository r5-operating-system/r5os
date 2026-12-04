/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef QUILL_PREFERENCES_H
#define QUILL_PREFERENCES_H


#include <Rect.h>
#include <String.h>


enum quill_units {
	QUILL_UNITS_CENTIMETERS	= 0,
	QUILL_UNITS_INCHES		= 1,
	QUILL_UNITS_POINTS		= 2
};


// Quill's settings, a flattened BMessage in
// ~/config/settings/Quill/Quill_settings.
struct QuillPreferences {
	bool			letter;			// A4 when false
	int32			units;			// quill_units
	BString			fontFamily;
	float			fontSize;
	bool			autosave;
	BRect			windowFrame;
	bool			showPanel;
	bool			showRuler;
	bool			checkSpelling;	// Tools > Check spelling as you type
	int32			zoom;			// percent
	int32			typesVersion;	// the file types Quill set up
	// Round 6: the name on tracked changes and comments ("": the full name
	// of the account), and the comment margin (Review > Show comments).
	BString			author;
	bool			showComments;

					QuillPreferences();

	void			SetDefaults();
	status_t		Load();
	status_t		Save() const;

	bool			operator==(const QuillPreferences& other) const;
	bool			operator!=(const QuillPreferences& other) const
						{ return !(*this == other); }
};


// The settings of the running Quill, shared by its windows (each in its
// own thread). Setting them saves them.
QuillPreferences quill_preferences();
void quill_set_preferences(const QuillPreferences& preferences);

// The folder of Quill's settings and recovery copies; created.
status_t quill_settings_directory(BString* path, const char* sub = NULL);

// A length in points as text in `units`, and back. Back returns false for
// text that is not a number.
BString quill_format_length(float points, int32 units);
bool quill_parse_length(const char* text, int32 units, float* points);
const char* quill_unit_label(int32 units);

// The name on new changes and comments: the setting, else the full name of
// the signed-in account, else its login name.
BString quill_account_name();
BString quill_author();


#endif	// QUILL_PREFERENCES_H
