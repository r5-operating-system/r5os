/*
 * Copyright 2001-2008, Haiku. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ithamar R. Adema
 *		Michael Pfeiffer
 */
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#include "PrintServerApp.h"

#include "pr_server.h"
#include "Printer.h"

	// BeOS API
#include <Alert.h>
#include <Autolock.h>
#include <Catalog.h>
#include <Locale.h>
#include <PrintJob.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrintServerApp"


struct AsyncThreadParams {
	PrintServerApp* app;
	Printer* printer;
	BMessage* message;

	AsyncThreadParams(PrintServerApp* app, Printer* p, BMessage* m)
		: app(app)
		, printer(p)
		, message(m)
	{
		app->Acquire();
		if (printer) printer->Acquire();
	}

	~AsyncThreadParams() {
		if (printer) printer->Release();
		delete message;
		app->Release();
	}

	BMessage* AcquireMessage() {
		BMessage* m = message; message = NULL; return m;
	}
};


status_t 
PrintServerApp::async_thread(void* data)
{
	AsyncThreadParams* p = (AsyncThreadParams*)data;

	Printer* printer = p->printer;
	BMessage* msg = p->AcquireMessage();
	{
		AutoReply sender(msg, 'stop');
		switch (msg->what) {
			// Handle showing the config dialog
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			case PSRV_SHOW_PAGE_SETUP:
			case PSRV_SHOW_PRINT_SETUP: {
			// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// R5 (docs/PRINTERS.md, "Who runs what"): the Page setup and
				// Print setup windows, the driver's dialogs and "set up a
				// printer now?" run as the person who prints, in a
				// print_addon_server that the person's own BPrintJob starts.
				// print_server is uid 0 and shows none of them: here they
				// ran as root, and the question opened Settings as root.
				BMessage refusal(B_REPLY);
				refusal.AddInt32("error", B_NOT_ALLOWED);
				sender.SetReply(&refusal);
// SPDX-SnippetEnd
			}	break;

			// Retrieve default configuration message from printer add-on
			case PSRV_GET_DEFAULT_SETTINGS: {
				if (printer) {
					BMessage reply;
					if (printer->GetDefaultSettings(reply) == B_OK) {
						sender.SetReply(&reply);
						break;
					}
				}
			}	break;

			// Create a new printer
			case PSRV_MAKE_PRINTER: {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// R5: a printer is for the whole computer, so it is added
				// through the admin port (R5_PSRV_ADD_PRINTER), where the
				// kernel names the sender. This message does not say who
				// sent it.
				BMessage refusal(B_REPLY);
				refusal.AddInt32("error", B_PERMISSION_DENIED);
				sender.SetReply(&refusal);
				break;
// SPDX-SnippetEnd
				BString driverName;
				BString printerName;
				BString transportName;
				BString transportPath;
				if (msg->FindString("driver", &driverName) == B_OK
					&& msg->FindString("transport", &transportName) == B_OK
					&& msg->FindString("transport path", &transportPath) == B_OK
					&& msg->FindString("printer name", &printerName) == B_OK) {
					BString connection;
					if (msg->FindString("connection", &connection) != B_OK)
						connection = "Local";

					// then create the actual printer
					if (p->app->CreatePrinter(printerName.String(),
						driverName.String(), connection.String(),
						transportName.String(),
						transportPath.String()) == B_OK) {
						// If printer was created ok,
						// ask if it needs to be the default
						BString text(B_TRANSLATE("Would you like to make @ "
							"the default printer?"));
						text.ReplaceFirst("@", printerName.String());
						BAlert* alert = new BAlert("", text.String(),
							B_TRANSLATE("No"), B_TRANSLATE("Yes"));
						alert->SetShortcut(0, B_ESCAPE);
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// SPDX-License-Identifier: MIT
						// Only the person at the screen answers (#5155).
						if (r5_admin_guard_alert(alert) != B_OK) {
							alert->Lock();
							alert->Quit();
							break;
						}
						// SPDX-SnippetEnd
						if (alert->Go() == 1)
							p->app->SelectPrinter(printerName.String());
					}
				}
			}	break;
		}
	}
	delete p;
	return B_OK;
}


// Async. processing of received message
void 
PrintServerApp::AsyncHandleMessage(BMessage* msg)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The sender's own default printer (R5: each account has its own).
	AsyncThreadParams* data = new AsyncThreadParams(this, R5PrinterFor(msg),
		msg);
// SPDX-SnippetEnd


	thread_id tid = spawn_thread(async_thread, "async", B_NORMAL_PRIORITY,
		(void*)data);

	if (tid > 0) {
		resume_thread(tid);
	} else {
		delete data;
	}
}


void 
PrintServerApp::Handle_BeOSR5_Message(BMessage* msg)
{
	switch(msg->what) {
			// Get currently selected printer
		case PSRV_GET_ACTIVE_PRINTER: {
				BMessage reply('okok');
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// The sender's own default printer: fixed, or the one it
				// used last. It replaces the printer per application,
				// which was one choice for every account.
				BString printerName;
				Printer* printer = R5PrinterFor(msg);
				if (printer != NULL)
					printerName = printer->Name();
// SPDX-SnippetEnd
				reply.AddString("printer_name", printerName);
				// BeOS knows not if color or not, so always color
				reply.AddInt32("color", BPrintJob::B_COLOR_PRINTER);
				msg->SendReply(&reply);
			}
			break;

			//make printer active (currently always quietly :))
		case PSRV_MAKE_PRINTER_ACTIVE_QUIETLY:
			//make printer active quietly
		case PSRV_MAKE_PRINTER_ACTIVE: {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// The sender's own default (R5); the default for everyone is
				// an administrator's R5_PSRV_SET_SYSTEM_DEFAULT.
				BString newActivePrinter;
				if (msg->FindString("printer", &newActivePrinter) == B_OK)
					R5SetDefaultFor(msg, newActivePrinter.String());
// SPDX-SnippetEnd

			}
			break;

		case PSRV_SHOW_PAGE_SETUP:
		case PSRV_SHOW_PRINT_SETUP:
		case PSRV_GET_DEFAULT_SETTINGS:
		case PSRV_MAKE_PRINTER:
			AsyncHandleMessage(DetachCurrentMessage());
			break;

			// Tell printer addon to print a spooled job
		case PSRV_PRINT_SPOOLED_JOB:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			R5AdoptSpoolFile(msg);
// SPDX-SnippetEnd
			HandleSpooledJobs();
			break;
	}
}

