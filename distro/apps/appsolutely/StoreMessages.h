/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_MESSAGES_H
#define STORE_MESSAGES_H


#include <SupportDefs.h>


// What the pages ask the store window. "name" is a package name, "depot"
// a source name (empty: the store's pick), "code" a category code.
enum {
	MSG_STORE_SHOW_APP			= 'SApp',
	MSG_STORE_SHOW_CATEGORY		= 'SCat',
	MSG_STORE_INSTALL			= 'SIns',
	MSG_STORE_REMOVE			= 'SRem',
	MSG_STORE_OPEN				= 'SOpn',
	MSG_STORE_STOP				= 'SStp',
	MSG_STORE_UPDATE			= 'SUpd',
	MSG_STORE_UPDATE_ALL		= 'SUpA',
	MSG_STORE_SWITCH_TO_R5		= 'SSw5',
	MSG_STORE_NOT_NOW			= 'SNot',
	MSG_STORE_SHOW_IN_TRACKER	= 'STrk',
	MSG_STORE_OTHER_VERSIONS	= 'SOth',
	MSG_STORE_WANT_SCREENSHOTS	= 'SWsh',
		// a list's rows were drawn without their screenshots
	MSG_STORE_SEE_ALL			= 'SSee',
		// "See all": "code" a category, or "r5" true for R5's own

	MSG_STORE_BACK				= 'SBck',
		// from an app's page to where it was opened
	MSG_STORE_PAGE_DISCOVER		= 'SPdi',
	MSG_STORE_PAGE_CATEGORIES	= 'SPca',
	MSG_STORE_PAGE_INSTALLED	= 'SPin',
	MSG_STORE_PAGE_UPDATES		= 'SPup',
	MSG_STORE_SEARCH			= 'SSrc',
	MSG_STORE_SEARCH_OPEN		= 'SSop',
		// Return in the search field: open the chosen (or first) result
	MSG_STORE_SOURCES			= 'SSou',
	MSG_STORE_REFRESH			= 'SRef',

	// Reviews on R5's review server, only while there is one.
	MSG_STORE_WRITE_REVIEW		= 'SRwr',
		// a new one or the person's own again
	MSG_STORE_REMOVE_REVIEW		= 'SRrm',
	MSG_STORE_REPORT_REVIEW		= 'SRrp',
		// "code" the review's, "nickname" who wrote it
	MSG_STORE_REVIEW_CHANGED	= 'SRch',
	MSG_STORE_ACCOUNT			= 'SAcc',
	MSG_STORE_SIGN_IN			= 'SAsi',
	MSG_STORE_SIGNED_IN			= 'SAin',
	MSG_STORE_SIGNED_OUT		= 'SAou',
	MSG_STORE_SHOW_TERMS		= 'SAte'
};


#define STORE_KEY_NAME		"name"
#define STORE_KEY_DEPOT		"depot"
#define STORE_KEY_CODE		"code"


#endif // STORE_MESSAGES_H
