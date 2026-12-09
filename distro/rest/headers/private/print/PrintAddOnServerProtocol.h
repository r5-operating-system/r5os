/*
 * Copyright 2010 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Pfeiffer
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef PRINT_ADD_ON_SERVER_PROTOCOL_H
#define PRINT_ADD_ON_SERVER_PROTOCOL_H

extern const char* kPrintAddOnServerApplicationSignature;

extern const char* kPrintAddOnServerStatusAttribute;
extern const char* kPrinterDriverAttribute;
extern const char* kPrinterNameAttribute;
extern const char* kPrinterFolderAttribute;
extern const char* kPrintJobFileAttribute;
extern const char* kPrintSettingsAttribute;

enum {
	// message constants for the five corresponding
	// printer driver add-on hook functions
	kMessageAddPrinter = 'PSad',
		// Request:
		// 		BString kPrinterDriverAttribute
		// 		BString kPrinterNameAttribute
		// Reply:
		// 		int32 kPrintAddOnServerStatusAttribute

	kMessageConfigPage = 'PScp',
		// Request:
		// 		BString kPrinterDriverAttribute
		// 		BString kPrinterFolderAttribute
		// 		BMessage kPrintSettingsAttribute
		// Reply:
		// 		int32 kPrintAddOnServerStatusAttribute
		// 		BMessage kPrintSettingsAttribute (if status is B_OK)

	kMessageConfigJob = 'PScj',
		// Request:
		// 		BString kPrinterDriverAttribute
		// 		BString kPrinterFolderAttribute
		// 		BMessage kPrintSettingsAttribute
		// Reply:
		// 		int32 kPrintAddOnServerStatusAttribute
		// 		BMessage kPrintSettingsAttribute (if status is B_OK)

	kMessageDefaultSettings = 'PSds',
		// Request:
		// 		BString kPrinterDriverAttribute
		// 		BString kPrinterFolderAttribute
		// Reply:
		// 		int32 kPrintAddOnServerStatusAttribute
		// 		BMessage kPrintSettingsAttribute (if status is B_OK)

	kMessageTakeJob = 'PStj',
		// Request:
		// 		BString kPrinterDriverAttribute
		// 		BString kPrintJobFileAttribute
		// 		BString kPrinterFolderAttribute
		// Reply:
		// 		int32 kPrintAddOnServerStatusAttribute
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

	// R5 (docs/PRINTERS.md, "Who runs what"): everything a person sees
	// while printing runs as that person. BPrintJob, in the person's own
	// program, starts its own print_addon_server for these messages, so
	// that print_addon_server has the person's uid, home and desktop.
	// print_server never sends them.

	kMessageR5PageSetup = 'R5ps',
	kMessageR5PrintSetup = 'R5js',
		// The Page setup or Print setup window, with the driver's dialogs.
		// Request:
		// 		BString R5_PRINT_ADDON_PRINTER (empty: no printer is set up)
		// 		BMessage kPrintSettingsAttribute (the program's settings,
		// 			may be empty)
		// Reply:
		// 		the settings ('okok'), with PSRV_FIELD_CURRENT_PRINTER, or
		// 		int32 kPrintAddOnServerStatusAttribute: B_CANCELED, or
		// 		B_ENTRY_NOT_FOUND when there is no printer

	kMessageR5CommitJob = 'R5cj',
		// A spooled job of the sender's own, in its own spool folder
		// (~/config/cache/print-spool). With R5_PRINT_ADDON_PREVIEW the
		// preview is shown first; Cancel removes the job. Then a printer
		// whose transport is "Print To File" prints it here, as the
		// person, and the spool file is removed. Any other printer gets
		// the job from print_server (PSRV_PRINT_SPOOLED_JOB).
		// print_addon_server quits afterwards.
		// Request:
		// 		BString kPrintJobFileAttribute
		// 		BString R5_PRINT_ADDON_PRINTER
		// 		BString R5_PRINT_ADDON_JOB_NAME
		// 		bool R5_PRINT_ADDON_PREVIEW
		// No reply.
// SPDX-SnippetEnd
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Field names of the R5 messages. Plain strings, so that libbe can use
// them without libprintutils.a.
#define R5_PRINT_ADDON_SIGNATURE	"application/x-vnd.haiku-print-addon-server"
#define R5_PRINT_ADDON_STATUS		"status"
#define R5_PRINT_ADDON_SETTINGS		"settings"
#define R5_PRINT_ADDON_JOB			"job"
#define R5_PRINT_ADDON_PRINTER		"printer"
#define R5_PRINT_ADDON_JOB_NAME		"job name"
#define R5_PRINT_ADDON_PREVIEW		"preview"
// The transport of a printer that writes into a file the person picks.
#define R5_PRINT_TO_FILE_TRANSPORT	"Print To File"
// libprint's job setting "Show preview before printing" (JobData).
#define R5_PRINT_SHOW_PREVIEW_FIELD	"JJJJ_showPreview"
// SPDX-SnippetEnd

#endif
