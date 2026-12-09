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
#ifndef PRINT_ADD_ON_SERVER_H
#define PRINT_ADD_ON_SERVER_H

#include <Application.h>
#include <Directory.h>
#include <File.h>
#include <Message.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Path.h>
#include <String.h>
// SPDX-SnippetEnd
#include <SupportDefs.h>

#include <PrintAddOnServerProtocol.h>


class PrintAddOnServerApplication : public BApplication
{
public:
					PrintAddOnServerApplication(const char* signature);
			void	MessageReceived(BMessage* message);

private:
			void		AddPrinter(BMessage* message);
			status_t	AddPrinter(const char* driver,
							const char* spoolFolderName);

			void		ConfigPage(BMessage* message);
			status_t	ConfigPage(const char* driver,
							BDirectory* spoolFolder,
							BMessage* settings);

			void		ConfigJob(BMessage* message);
			status_t	ConfigJob(const char* driver,
							BDirectory* spoolFolder,
							BMessage* settings);

			void		DefaultSettings(BMessage* message);
			status_t	DefaultSettings(const char* driver,
							BDirectory* spoolFolder,
							BMessage* settings);

			void		TakeJob(BMessage* message);
			status_t	TakeJob(const char* driver,
							const char* spoolFile,
							BDirectory* spoolFolder);

			void		SendReply(BMessage* message, status_t status);
			void		SendReply(BMessage* message, BMessage* reply);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void		R5ShowSetup(BMessage* message);
			void		R5CommitJob(BMessage* message);
			bool		R5OwnSpoolFile(const char* path) const;
			status_t	R5PrinterFolder(const char* name, BPath* folder,
							BString* driver, BString* transport) const;
			bool		R5RootRequestAllowed(BMessage* message) const;
// SPDX-SnippetEnd
};

#endif
