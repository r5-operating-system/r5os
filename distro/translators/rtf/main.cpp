/*
 * Copyright 2004-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include <stdio.h>
#include <string.h>
#include <syslog.h>

#include <Application.h>
#include <Catalog.h>
#include <FileIO.h>
#include <TranslatorRoster.h>

#include "TranslatorWindow.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <document/Document.h>

#include "DocumentRTF.h"
// SPDX-SnippetEnd
#include "RTF.h"
#include "RTFTranslator.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "main"


int
main(int argc, char** argv)
{
	if (argc > 1) {
		// Convert input files to plain text directly
		BFileIO output(stdout);
		int result = 0;

		for (int i = 1; i < argc; i++) {
			BFile input;
			status_t status = input.SetTo(argv[i], B_READ_ONLY);
			if (status != B_OK) {
				syslog(LOG_ERR,
						"RTFTranslator:Could not open file \"%s\": %s\n",
											argv[i], strerror(status));
				result = 1;
				continue;
			}

			RTF::Parser parser(input);
			RTF::Header header;

			status = parser.Parse(header);
			if (status != B_OK) {
				syslog(LOG_ERR,
						"RTFTranslator:Could not convert file \"%s\": %s\n", 
											argv[i], strerror(status));
				result = 1;
				continue;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// R5: through a Document Kit document, as the translator does.
			BDocumentKit::page_setup setup;
			BDocumentKit::default_page_setup(&setup, false);
			BDocumentKit::character_attributes attributes;
			BDocumentKit::default_character_attributes(&attributes);
			BDocumentKit::BDocument document(setup, attributes);
			// Review 6.5: the document and the write are checked.
			status = document.InitCheck();
			if (status == B_OK)
				status = rtf_to_document(header, document);
			if (status != B_OK) {
				result = 1;
				continue;
			}
			BDocumentKit::document_extent range;
			range.start = document.StartLocation();
			range.end = document.EndLocation();
			BString text;
			document.GetText(range, &text);
			text.ReplaceAll("\xe2\x80\xa8", "\n");
			text << '\n';
			if (output.Write(text.String(), text.Length()) != text.Length())
				result = 1;
			// SPDX-SnippetEnd
		}

		return result;
	}

	BApplication app("application/x-vnd.Haiku-RTFTranslator");

	status_t result;
	result = LaunchTranslatorWindow(new RTFTranslator, 
		B_TRANSLATE("RTF Settings"), BRect(0, 0, 225, 175));
	if (result != B_OK)
		return 1;

	app.Run();
	return 0;
}

