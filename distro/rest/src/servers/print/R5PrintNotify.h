/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * print_server's notifications (docs/PRINTERS.md, "Notifications"). They
 * go to the person who is signed in (the registrar sends a uid 0 sender's
 * notification there). A click opens the Printers page in Settings.
 */
#ifndef R5_PRINT_NOTIFY_H
#define R5_PRINT_NOTIFY_H


#include <Notification.h>


// "printer" selects that printer on the page; "addPort" (with
// "addTransport") opens Add a printer on that port. Both may be NULL.
// "id" replaces an earlier notification with the same id.
void	r5_print_notify(notification_type type, const char* title,
			const char* text, const char* id, const char* printer = NULL,
			const char* addTransport = NULL, const char* addPort = NULL);


#endif	// R5_PRINT_NOTIFY_H
