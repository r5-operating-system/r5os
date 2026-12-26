/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the three programs of Pogger share.
 */
#ifndef POGGER_H
#define POGGER_H


#include <String.h>
#include <SupportDefs.h>


class BMessage;


// Pogger's own signatures. The updater has that of Pogger's old daemon.
extern const char* const kSignature;
extern const char* const kUpdaterSignature;
extern const char* const kDeskbarSignature;

extern const char* const kDeskbarFile;
	// the name of the Deskbar item's file, beside the program

enum {
	// to Pogger
	kMsgShowWindow = 'pgsw',
	kMsgAddFeed = 'pgaf',
		// "address": string, optional
	kMsgSettings = 'pgst',
	kMsgAbout = 'pgab',

	// to the updater
	kMsgUpdate = 'pgup',
		// "messenger": who wants to hear how it goes, optional
	kMsgSubscribe = 'pgsb',
		// "address": string, "messenger": BMessenger

	// from the updater
	kMsgProgress = 'pgpr',
		// "name": string, "number" and "total": int32
	kMsgDone = 'pgdn',
		// "added": int32, "failed": string, once for each
	kMsgSubscribed = 'pgsd'
		// "result": int32, "name": string
};

enum subscribe_result {
	kSubscribed = 0,
	kNotReachable,
	kNoFeedThere,
	kAlreadySubscribed,
	kCannotSave
};


// ~/config/settings/Pogger/Settings, with the names that Pogger 0.0.1 used.
struct Settings {
								Settings();
			// What the file does not have keeps its standard value.
			void				Load();
			status_t			Save() const;

			BString				folder;
				// of the articles
			bool				notifyNew;
			bool				notifyFailure;
			int32				interval;
				// 0 is never, 1 is half an hour, n is n - 1 hours
};


status_t	settings_folder(BString* path);
	// ~/config/settings/Pogger, which it makes when it is not there

int32		interval_minutes(int32 interval);
	// 0 when it is never

// When the last update began. In a file of its own: the updater writes it,
// and Pogger the settings.
int64		last_update();
void		set_last_update(int64 when);


#endif	// POGGER_H
