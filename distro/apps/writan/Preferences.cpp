/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Preferences.h"

#include <Autolock.h>
#include <Catalog.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FormattingConventions.h>
#include <FindDirectory.h>
#include <Locale.h>
#include <Locker.h>
#include <Message.h>
#include <NumberFormat.h>
#include <Path.h>

#include <R5UI.h>

#include <math.h>
#include <pwd.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>

#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Preferences"


WritanPreferences::WritanPreferences()
{
	SetDefaults();
}


void
WritanPreferences::SetDefaults()
{
	// Letter and inches where the locale's country uses them.
	BString country;
	BFormattingConventions conventions;
	if (BLocale::Default()->GetFormattingConventions(&conventions) == B_OK)
		country = conventions.CountryCode();
	letter = country == "US" || country == "CA" || country == "MX"
		|| country == "PH" || country == "CL" || country == "CO";
	units = letter ? WRITAN_UNITS_INCHES : WRITAN_UNITS_CENTIMETERS;
	fontFamily = "Noto Serif";
	fontSize = 11;
	autosave = true;
	windowFrame = BRect(80, 60, 80 + 1100, 60 + 760);
	showPanel = true;
	showRuler = true;
	checkSpelling = true;
	zoom = 100;
	typesVersion = 0;
	author = "";
	showComments = true;
	recentSymbols = "";
	replaceText = true;
	smartQuotes = true;
	autoCorrectEntries.clear();
	autoCorrectRemoved.clear();
	saveFormat = WRITAN_ODT_FORMAT;
}


static BLocker sLock("Writan settings");
static WritanPreferences* sPreferences = NULL;


WritanPreferences
writan_preferences()
{
	BAutolock _(sLock);
	if (sPreferences == NULL) {
		sPreferences = new WritanPreferences;
		sPreferences->Load();
	}
	return *sPreferences;
}


void
writan_set_preferences(const WritanPreferences& preferences)
{
	BAutolock _(sLock);
	if (sPreferences == NULL)
		sPreferences = new WritanPreferences;
	*sPreferences = preferences;
	sPreferences->Save();
}


WritanPreferences
writan_change_preferences(
	const std::function<void(WritanPreferences&)>& change)
{
	BAutolock _(sLock);
	if (sPreferences == NULL) {
		sPreferences = new WritanPreferences;
		sPreferences->Load();
	}
	WritanPreferences changed = *sPreferences;
	change(changed);
	if (changed != *sPreferences) {
		*sPreferences = changed;
		sPreferences->Save();
	}
	return changed;
}


status_t
writan_settings_directory(BString* _path, const char* sub)
{
	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path, true);
	if (status != B_OK)
		return status;
	path.Append(WRITAN_SETTINGS_DIR);
	if (sub != NULL)
		path.Append(sub);
	status = create_directory(path.Path(), 0700);
	if (status != B_OK)
		return status;
	*_path = path.Path();
	return B_OK;
}


status_t
WritanPreferences::Load()
{
	BString directory;
	status_t status = writan_settings_directory(&directory);
	if (status != B_OK)
		return status;
	BPath path(directory.String(), WRITAN_SETTINGS_FILE);
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	status = file.InitCheck();
	if (status == B_OK)
		status = settings.Unflatten(&file);
	if (status != B_OK)
		return status;

	letter = settings.GetBool("letter", letter);
	units = settings.GetInt32("units", units);
	if (units < WRITAN_UNITS_CENTIMETERS || units > WRITAN_UNITS_POINTS)
		units = WRITAN_UNITS_CENTIMETERS;
	fontFamily = settings.GetString("font family", fontFamily.String());
	fontSize = settings.GetFloat("font size", fontSize);
	if (fontSize < 4 || fontSize > 400)
		fontSize = 11;
	autosave = settings.GetBool("autosave", autosave);
	windowFrame = settings.GetRect("window frame", windowFrame);
	showPanel = settings.GetBool("show panel", showPanel);
	showRuler = settings.GetBool("show ruler", showRuler);
	checkSpelling = settings.GetBool("check spelling", checkSpelling);
	typesVersion = settings.GetInt32("types version", typesVersion);
	author = settings.GetString("author", author.String());
	showComments = settings.GetBool("show comments", showComments);
	recentSymbols = settings.GetString("recent symbols",
		recentSymbols.String());
	replaceText = settings.GetBool("replace text", replaceText);
	smartQuotes = settings.GetBool("smart quotes", smartQuotes);
	autoCorrectEntries.clear();
	const char* from;
	const char* to;
	for (int32 i = 0; settings.FindString("autocorrect from", i, &from) == B_OK
			&& settings.FindString("autocorrect to", i, &to) == B_OK
			&& i < 10000; i++) {
		if (from[0] != 0)
			autoCorrectEntries.push_back(std::make_pair(BString(from),
				BString(to)));
	}
	autoCorrectRemoved.clear();
	for (int32 i = 0; settings.FindString("autocorrect removed", i, &from)
			== B_OK && i < 10000; i++)
		autoCorrectRemoved.push_back(from);
	saveFormat = settings.GetInt32("save format", saveFormat);
	zoom = settings.GetInt32("zoom", zoom);
	if (zoom < 25 || zoom > 400)
		zoom = 100;
	return B_OK;
}


status_t
WritanPreferences::Save() const
{
	BString directory;
	status_t status = writan_settings_directory(&directory);
	if (status != B_OK)
		return status;
	BMessage settings;
	settings.AddBool("letter", letter);
	settings.AddInt32("units", units);
	settings.AddString("font family", fontFamily);
	settings.AddFloat("font size", fontSize);
	settings.AddBool("autosave", autosave);
	settings.AddRect("window frame", windowFrame);
	settings.AddBool("show panel", showPanel);
	settings.AddBool("show ruler", showRuler);
	settings.AddBool("check spelling", checkSpelling);
	settings.AddInt32("zoom", zoom);
	settings.AddInt32("types version", typesVersion);
	settings.AddString("author", author);
	settings.AddBool("show comments", showComments);
	settings.AddString("recent symbols", recentSymbols);
	settings.AddBool("replace text", replaceText);
	settings.AddBool("smart quotes", smartQuotes);
	settings.AddInt32("save format", saveFormat);
	for (size_t i = 0; i < autoCorrectEntries.size(); i++) {
		settings.AddString("autocorrect from", autoCorrectEntries[i].first);
		settings.AddString("autocorrect to", autoCorrectEntries[i].second);
	}
	for (size_t i = 0; i < autoCorrectRemoved.size(); i++)
		settings.AddString("autocorrect removed", autoCorrectRemoved[i]);

	BPath path(directory.String(), WRITAN_SETTINGS_FILE);
	BMallocIO buffer;
	status = settings.Flatten(&buffer);
	if (status != B_OK)
		return status;
	return r5_replace_file(path.Path(), buffer.Buffer(),
		buffer.BufferLength());
}


bool
WritanPreferences::operator==(const WritanPreferences& other) const
{
	return SettingsEqual(other) && windowFrame == other.windowFrame
		&& showPanel == other.showPanel && showRuler == other.showRuler
		&& checkSpelling == other.checkSpelling && zoom == other.zoom
		&& typesVersion == other.typesVersion
		&& showComments == other.showComments
		&& recentSymbols == other.recentSymbols
		&& saveFormat == other.saveFormat;
}


bool
WritanPreferences::SettingsEqual(const WritanPreferences& other) const
{
	// The settings window compares only what it shows.
	return letter == other.letter && units == other.units
		&& fontFamily == other.fontFamily && fontSize == other.fontSize
		&& autosave == other.autosave && author == other.author
		&& replaceText == other.replaceText
		&& smartQuotes == other.smartQuotes
		&& autoCorrectEntries == other.autoCorrectEntries
		&& autoCorrectRemoved == other.autoCorrectRemoved;
}


BString
writan_account_name()
{
	struct passwd* account = getpwuid(geteuid());
	if (account == NULL)
		return BString();
	// The full name is the first part of the comment field.
	BString name = account->pw_gecos != NULL ? account->pw_gecos : "";
	int32 comma = name.FindFirst(',');
	if (comma >= 0)
		name.Truncate(comma);
	name.Trim();
	if (name.IsEmpty())
		name = account->pw_name;
	return name;
}


BString
writan_author()
{
	BString author = writan_preferences().author;
	author.Trim();
	return author.IsEmpty() ? writan_account_name() : author;
}


static float
points_per_unit(int32 units)
{
	switch (units) {
		case WRITAN_UNITS_INCHES:
			return 72.0f;
		case WRITAN_UNITS_POINTS:
			return 1.0f;
		default:
			return 72.0f / 2.54f;
	}
}


const char*
writan_unit_label(int32 units)
{
	switch (units) {
		case WRITAN_UNITS_INCHES:
			return B_TRANSLATE_COMMENT("in", "Short for inches");
		case WRITAN_UNITS_POINTS:
			return B_TRANSLATE_COMMENT("pt", "Short for points");
		default:
			return B_TRANSLATE_COMMENT("cm", "Short for centimeters");
	}
}


BString
writan_format_point_size(float size, bool withUnit)
{
	BString text;
	if (BNumberFormat().Format(text, (double)size) != B_OK) {
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%g", size);
		text = buffer;
	}
	if (withUnit)
		text << " " << writan_unit_label(WRITAN_UNITS_POINTS);
	return text;
}


static BString
decimal_separator()
{
	const BString decimal = BNumberFormat().GetSeparator(B_DECIMAL_SEPARATOR);
	return decimal.IsEmpty() ? BString(".") : decimal;
}


BString
writan_format_length(float points, int32 units)
{
	float value = points / points_per_unit(units);
	char buffer[32];
	if (units == WRITAN_UNITS_POINTS)
		snprintf(buffer, sizeof(buffer), "%g", roundf(value * 10) / 10);
	else
		snprintf(buffer, sizeof(buffer), "%g", roundf(value * 100) / 100);
	BString text(buffer);
	// Not BNumberFormat::Format(): it also groups the digits, and
	// writan_parse_length() has to read this again.
	const BString decimal = decimal_separator();
	if (decimal != ".")
		text.ReplaceFirst(".", decimal);
	text << " " << writan_unit_label(units);
	return text;
}


bool
writan_parse_length(const char* text, int32 units, float* points)
{
	if (text == NULL)
		return false;
	BString value(text);
	value.ReplaceAll(decimal_separator(), ".");
	value.ReplaceAll(",", ".");
	char* end = NULL;
	float number = strtof(value.String(), &end);
	if (end == value.String() || !isfinite(number))
		return false;
	// A unit typed after the number wins.
	BString rest(end);
	rest.Trim();
	if (rest == "cm")
		units = WRITAN_UNITS_CENTIMETERS;
	else if (rest == "in" || rest == "\"")
		units = WRITAN_UNITS_INCHES;
	else if (rest == "pt")
		units = WRITAN_UNITS_POINTS;
	else if (rest == "mm") {
		*points = number * 72.0f / 25.4f;
		return isfinite(*points);
	}
	*points = number * points_per_unit(units);
	return isfinite(*points);
}
