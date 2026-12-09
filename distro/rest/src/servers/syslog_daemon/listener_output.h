/*
 * Copyright 2003-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef _LISTENER_OUTPUT_H_
#define _LISTENER_OUTPUT_H_


#include <Messenger.h>

#include "SyslogDaemon.h"


void init_listener_output(SyslogDaemon* daemon);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t add_listener(BMessenger* messenger);
// SPDX-SnippetEnd
void remove_listener(BMessenger* messenger);


#endif	/* _LISTENER_OUTPUT_H_ */
