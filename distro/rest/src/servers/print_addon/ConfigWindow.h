/*
 * Copyright 2002-2008, Haiku. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Pfeiffer
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 *
 * R5: this window was print_server's (uid 0). It now runs in a
 * print_addon_server that the person's own program started, as that person
 * (docs/PRINTERS.md, "Who runs what"). It reads the printers from the
 * printer folder and calls the driver add-on in this team.
 */
#ifndef _CONFIG_WINDOW_H
#define _CONFIG_WINDOW_H


#include <InterfaceKit.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Path.h>
#include <String.h>
// SPDX-SnippetEnd
#include <Window.h>


enum config_setup_kind {
	kPageSetup,
	kJobSetup,
};


class ConfigWindow : public BWindow {
	enum {
		MSG_PAGE_SETUP       = 'cwps',
		MSG_JOB_SETUP        = 'cwjs',
		MSG_PRINTER_SELECTED = 'cwpr',
		MSG_OK               = 'cwok',
		MSG_CANCEL           = 'cwcl',
	};

public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// "request" is the message to answer; the window takes
					// it. "printer" is the printer the person's program
					// chose (its own default, fixed or last used).
					ConfigWindow(config_setup_kind kind, const char* printer,
						BMessage* request);
// SPDX-SnippetEnd
					~ConfigWindow();
			void	 Go();

			void	MessageReceived(BMessage* m);
			void	AboutRequested();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool	QuitRequested();
// SPDX-SnippetEnd

private:
			BButton* AddPictureButton(BView* panel, const char* name,
								const char* picture, uint32 what);
			void	PrinterForMimeType();
			void	SetupPrintersMenu(BMenu* menu);
			void	UpdateSettings(bool read);
			void	UpdateUI();
			void	Setup(config_setup_kind);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void	UseDriverDefaults(bool bringToFront);
			bool	PrinterFolder(const char* name, BPath* folder,
						BString* driver) const;
			status_t GetDefaultSettings(BMessage& settings);
			void	Reply(BMessage* reply);
			void	ReplyStatus(status_t status);
// SPDX-SnippetEnd

			config_setup_kind fKind;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BMessage*		fRequest;
			BMessage		fProgramSettings;
			BString			fDocumentPaper;
			BString			fChosenPrinter;
			bool			fHasPrinter;
			BPath			fPrinterFolder;
			BString			fDriver;
// SPDX-SnippetEnd

			BString			fPrinterName;
			BMessage		fPageSettings;
			BMessage		fJobSettings;

			BMenuField*		fPrinters;
			BButton*		fPageSetup;
			BButton*		fJobSetup;
			BButton*		fOk;
			BStringView*	fPageFormatText;
			BStringView*	fJobSetupText;
};


#endif
