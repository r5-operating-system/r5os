/*
 * Copyright 2003-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jonas Sundström, jonas@kirilla.com
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef ZIPOMATIC_MISC_H
#define ZIPOMATIC_MISC_H


#define ZIPOMATIC_APP_SIG		"application/x-vnd.haiku.zip-o-matic"

#define ZIPPO_WINDOW_QUIT		'winq'
#define ZIPPO_QUIT_OR_CONTINUE	'alrt'
#define ZIPPO_THREAD_EXIT		'exit'
#define ZIPPO_THREAD_EXIT_ERROR	'exrr'
#define ZIPPO_TASK_DESCRIPTION	'strt'
#define ZIPPO_LINE_OF_STDOUT	'outp'
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define ZIPPO_ENTRY_ADDED		'addd'	// "path": one file or link written
#define ZIPPO_FORMAT_CHOSEN		'frmt'	// "format": an Archive Kit format name
#define ZIPPO_COMPRESS			'cmpr'	// the Compress button
// SPDX-SnippetEnd


#endif	// ZIPOMATIC_MISC_H

