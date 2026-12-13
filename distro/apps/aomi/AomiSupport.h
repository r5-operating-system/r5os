/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef AOMI_SUPPORT_H
#define AOMI_SUPPORT_H


#include <String.h>

#include <vector>


class BMenu;


struct AomiPrefs {
	int32		start;
		// 0 new tab, 1 home, 2 last session
	BString		home;
	BString		search;
	bool		showHome;
	bool		showBookmarks;
	bool		zoomText;
	BString		downloadPath;
	bool		askDownload;
	bool		showMenuBar;
	// Since 27 Nov 2026.
	int32		pageColors;
		// 0 follow R5's light or dark mode, 1 always light, 2 always dark
	int32		zoom;
		// the zoom of a new tab, in percent
	// Since 13 Dec 2026.
	bool		blockContent;
		// block ads and trackers (EasyList and EasyPrivacy)
	bool		userScripts;
		// run the scripts and styles in the user scripts folder
};


struct AomiSearchEngine {
	const char*	name;
	const char*	address;
		// "%s" is what was typed
};

// The search engines the settings offer. The last entry is { NULL, NULL }.
extern const AomiSearchEngine kAomiSearchEngines[];
// The index in kAomiSearchEngines of an address, or -1 (Other).
int32							aomi_search_engine_index(const char* address);


AomiPrefs						aomi_prefs();
void							aomi_prefs_save(const AomiPrefs& prefs);
void							aomi_prefs_defaults(AomiPrefs* prefs);

status_t						aomi_bookmark_add(const char* url,
									const char* title);
bool							aomi_bookmark_has(const char* url);
void							aomi_fill_bookmarks(BMenu* menu, uint32 what);
void							aomi_open_bookmarks();

void							aomi_history_add(const char* url);
status_t						aomi_history_clear();
void							aomi_fill_history(BMenu* menu, uint32 what);
int32							aomi_history_match(const char* text,
									BString* urls, int32 max);

// Empty when the text should not be loaded (another app took the scheme,
// or the field was empty).
BString							aomi_smart_url(const BString& text,
									const BString& search);

// The bookmarks in the "Bookmark bar" folder (WebPositive's), by name.
void							aomi_bookmark_bar(std::vector<BString>* titles,
									std::vector<BString>* urls);

// Hands an address that is not a web page (mailto:, tel:) to the program
// that takes its scheme. B_NAME_NOT_FOUND when none does, B_NOT_ALLOWED for
// a scheme other than mailto: and tel: (a web page may not start programs).
status_t						aomi_open_external(const char* url);
// Since 13 Dec 2026. For an address aomi_open_external() does not open by
// itself: the name of the program that would, to ask the person first.
// B_NAME_NOT_FOUND when none does, B_NOT_ALLOWED for a scheme that never
// leaves a web page (file:, sh:, query:, telnet:, ssh:, ...) and for every
// scheme urlwrapper takes, which turns links into commands.
status_t						aomi_external_program(const char* url,
									BString* name);
// Opens it with that program after the person said yes; the same schemes
// stay refused.
status_t						aomi_open_external_confirmed(const char* url);

// Sites that open links of a kind in Aomi (navigator.
// registerProtocolHandler()), stored with the profile; a private window
// adds none. url has "%s" where the link goes.
status_t						aomi_handler_add(const char* scheme,
									const char* url);
status_t						aomi_handler_remove(const char* scheme,
									const char* url);
// The address to load for a link, or B_NAME_NOT_FOUND. The latest site
// that asked wins.
status_t						aomi_handler_target(const char* link,
									BString* target);
int32							aomi_handler_count();
status_t						aomi_handlers_clear();

// The content blocker and the person's own scripts, for the whole program.
// Called at start and when the setting changes. The blocker reads the
// lists it downloaded before and fetches them again when they are older
// than four days, in a thread of its own.
void							aomi_content_blocker_apply(bool on);
// The user scripts folder (made on first use).
status_t						aomi_user_scripts_folder(BString* path);
void							aomi_user_scripts_apply(bool on);

// The open pages of the last window that closed ("Last session").
void							aomi_session_save(
									const std::vector<BString>& urls);
void							aomi_session_load(std::vector<BString>* urls);


#endif
