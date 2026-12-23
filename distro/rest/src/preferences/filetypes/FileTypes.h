/*
 * Copyright 2006, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef FILE_TYPES_H
#define FILE_TYPES_H


#include <Alert.h>

class BFile;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class BWindow;
// SPDX-SnippetEnd


extern const char* kSignature;

static const uint32 kMsgOpenFilePanel = 'opFp';

static const uint32 kMsgOpenTypesWindow = 'opTw';
static const uint32 kMsgTypesWindowClosed = 'clTw';

static const uint32 kMsgOpenApplicationTypesWindow = 'opAw';
static const uint32 kMsgApplicationTypesWindowClosed = 'clAw';

static const uint32 kMsgTypeWindowClosed = 'cltw';
static const uint32 kMsgWindowClosed = 'WiCl';

static const uint32 kMsgSettingsChanged = 'SeCh';


// exported functions

extern bool is_application(BFile& file);
extern bool is_resource(BFile& file);
extern void error_alert(const char* message, status_t status = B_OK,
	alert_type type = B_WARNING_ALERT);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Centers a dialog of FileTypes over the window it belongs to (R5 #5677:
// also over the Settings window that shows the File types page).
extern void place_sub_window(BWindow* window, BWindow* over);
// SPDX-SnippetEnd

#endif	// FILE_TYPES_H
