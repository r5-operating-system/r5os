/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md).
#ifndef NET_HOST_PARTS_H
#define NET_HOST_PARTS_H


#include <SupportDefs.h>


// Set by the test: the port of the made-up server, and what happens when a
// program opens an address in the browser.
extern uint16 gServerPort;
extern void (*gBrowser)(const char* url);


#endif	// NET_HOST_PARTS_H
