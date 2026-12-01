/*
 * Exports.h
 * Copyright 1999-2000 Y.Takagi. All Rights Reserved.
 */

#ifndef __EXPORTS_H
#define __EXPORTS_H

#include <BeBuild.h>

class BNode;
class BMessage;
class BFile;

extern "C" {
	_EXPORT char *add_printer(char *printer_name);
	_EXPORT BMessage *config_page(BNode *node, BMessage *msg);
	_EXPORT BMessage *config_job(BNode *node, BMessage *msg);
	_EXPORT BMessage *take_job(BFile *spool_file, BNode *node, BMessage *msg);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// R5: libprint drivers had no default_settings, so print_server could
	// not give a program their settings without a dialog.
	_EXPORT BMessage *default_settings(BNode *node);
// SPDX-SnippetEnd
}

#endif	// __EXPORTS_H
