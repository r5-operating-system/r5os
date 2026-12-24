/*
 * Copyright 2011, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Philippe Houdoin
 */
#ifndef _PRINTERS_TESTPAGEVIEW_H
#define _PRINTERS_TESTPAGEVIEW_H


#include <String.h>
#include <View.h>

class PrinterItem;

class TestPageView : public BView {
public:
							TestPageView(BRect rect, PrinterItem* printer);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
							// Without a PrinterItem: the Settings page, which
							// builds with R5_TEST_PAGE_NO_PRINTER_ITEM.
							// resolution: the printer's dots per inch.
							TestPageView(BRect rect, const char* name,
								const char* driver, const char* transport,
								const char* transportAddress,
								int32 resolution);
// SPDX-SnippetEnd

		void				AttachedToWindow();
		void				DrawAfterChildren(BRect rect);

private:
		PrinterItem*		fPrinter;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		BString				fName;
		BString				fDriver;
		BString				fTransport;
		BString				fTransportAddress;
		int32				fResolution;
// SPDX-SnippetEnd
};

#endif
