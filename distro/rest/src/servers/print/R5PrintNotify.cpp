/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5PrintNotify.h"

#include <Catalog.h>
#include <String.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrintServerApp"


static const char* kSettingsSignature = "application/x-vnd.R5OS-Settings";


void
r5_print_notify(notification_type type, const char* title, const char* text,
	const char* id, const char* printer, const char* addTransport,
	const char* addPort)
{
	BNotification notification(type);
	notification.SetGroup(B_TRANSLATE("Printers"));
	notification.SetTitle(title);
	notification.SetContent(text);
	if (id != NULL)
		notification.SetMessageID(id);

	notification.SetOnClickApp(kSettingsSignature);
	notification.AddOnClickArg("--page");
	notification.AddOnClickArg("printers");
	if (printer != NULL && printer[0] != '\0') {
		notification.AddOnClickArg("--printer");
		notification.AddOnClickArg(printer);
	}
	if (addPort != NULL && addPort[0] != '\0') {
		notification.AddOnClickArg("--add");
		notification.AddOnClickArg(addTransport != NULL ? addTransport : "");
		notification.AddOnClickArg(addPort);
	}

	notification.Send(5000000);
}
