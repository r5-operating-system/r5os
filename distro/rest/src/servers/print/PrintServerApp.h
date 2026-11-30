/*
 * Copyright 2001-2015, Haiku, Inc. All rights reserved.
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
#ifndef _PRINT_SERVER_APP_H
#define _PRINT_SERVER_APP_H


#include <Bitmap.h>
#include <Catalog.h>
#include <OS.h>
#include <Server.h>
#include <String.h>

#include "FolderWatcher.h"
#include "ResourceManager.h"
#include "Settings.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

#include <R5Admin.h>

class R5PrinterStatus;
class R5UsbPrinters;

// Printer::PrintThread() -> PrintServerApp: a job is done ("printer",
// "job", "pages", "ok").
const uint32 kMsgR5JobDone = 'r5jd';
// SPDX-SnippetEnd


class Printer;
class Transport;


// The global BLocker for synchronisation.
extern BLocker *gLock;


// The print_server application.
class PrintServerApp : public BServer, public FolderListener {
private:
		typedef BServer Inherited;

public:
								PrintServerApp(status_t* error);
								~PrintServerApp();

			void				Acquire();
			void				Release();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* msg);
			void				NotifyPrinterDeletion(Printer* printer);

	// Scripting support, see PrintServerApp.Scripting.cpp
	virtual	status_t			GetSupportedSuites(BMessage* msg);
			void				HandleScriptingCommand(BMessage* msg);
			Printer*			GetPrinterFromSpecifier(BMessage* msg);
			Transport*			GetTransportFromSpecifier(BMessage* msg);
	virtual	BHandler*			ResolveSpecifier(BMessage* msg, int32 index,
									BMessage* specifier, int32 form,
									const char* property);

private:
			bool				OpenSettings(BFile& file, const char* name,
									bool forReading);
			void				LoadSettings();
			void				SaveSettings();

			status_t			SetupPrinterList();

			void				HandleSpooledJobs();

			status_t			SelectPrinter(const char* printerName);
			status_t			CreatePrinter(const char* printerName,
									const char* driverName,
									const char* connection,
									const char* transportName,
									const char* transportPath);

			void				RegisterPrinter(BDirectory* node);
			void				UnregisterPrinter(Printer* printer);

	// FolderListener
			void				EntryCreated(node_ref* node, entry_ref* entry);
			void				EntryRemoved(node_ref* node);
			void				AttributeChanged(node_ref* node);

			status_t			StoreDefaultPrinter();
			status_t			RetrieveDefaultPrinter();

			status_t			FindPrinterNode(const char* name, BNode& node);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// R5, see PrintServerApp.R5OS.cpp
			void				R5Start();
			void				R5Stop();
			bool				R5MessageReceived(BMessage* message);
			BString				R5EffectivePrinter(uid_t uid);
			Printer*			R5PrinterFor(BMessage* message);
			void				R5SetDefaultFor(BMessage* message,
									const char* printer);
			void				R5AdoptSpoolFile(BMessage* message);
			void				_R5JobDone(BMessage* message);
			void				_R5EnsureSaveAsPdf();
	static	void				_R5AdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* cookie);
			status_t			_R5HandleAdmin(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);
			status_t			_R5AddPrinter(BMessage* request);
			status_t			_R5RemovePrinter(const BString& name);
			status_t			_R5RenamePrinter(const BString& name,
									const BString& newName);
			status_t			_R5CancelJob(BMessage* request,
									const r5_admin_sender& sender,
									bool admin);
			status_t			_R5RestartJob(BMessage* request,
									const r5_admin_sender& sender,
									bool admin);
			status_t			_R5CancelAll(BMessage* request,
									const r5_admin_sender& sender,
									bool admin, BMessage* reply);
			status_t			_R5PausePrinter(const BString& name,
									bool paused);
			void				_R5UpdateTray();

// SPDX-SnippetEnd
		// "Classic" BeOS R5 support, see PrintServerApp.R5.cpp
	static	status_t			async_thread(void* data);
			void				AsyncHandleMessage(BMessage* msg);
			void				Handle_BeOSR5_Message(BMessage* msg);

private:
			ResourceManager		fResourceManager;
			Printer*			fDefaultPrinter;
			size_t				fIconSize;
			uint8*				fSelectedIcon;
			int32				fReferences;
			sem_id				fHasReferences;
			Settings*			fSettings;
			bool				fUseConfigWindow;
			FolderWatcher*		fFolder;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			port_id				fR5AdminPort;
			R5PrinterStatus*	fR5Status;
			R5UsbPrinters*		fR5Usb;
// SPDX-SnippetEnd
};


#endif	// _PRINT_SERVER_APP_H
