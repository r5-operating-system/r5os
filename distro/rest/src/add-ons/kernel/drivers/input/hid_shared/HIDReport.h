/*
 * Copyright 2009, Michael Lotz, mmlr@mlotz.ch.
 * Distributed under the terms of the MIT License.
 */
#ifndef HID_REPORT_H
#define HID_REPORT_H

#include "HIDParser.h"
#include "util/Vector.h"


#ifndef USERLAND_HID
#include <condition_variable.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <KernelExport.h>
// SPDX-SnippetEnd
#endif

#define HID_REPORT_TYPE_INPUT		0x01
#define HID_REPORT_TYPE_OUTPUT		0x02
#define HID_REPORT_TYPE_FEATURE		0x04
#define HID_REPORT_TYPE_ANY			0x07

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// The largest report a descriptor may describe, 16 KiB as in Linux
// (HID_MAX_BUFFER_SIZE): whatever works there fits.
const uint32 kMaxReportBits = 16384 * 8;
// SPDX-SnippetEnd

class HIDCollection;
class HIDReportItem;

class HIDReport {
public:
								HIDReport(HIDParser *parser, uint8 type,
									uint8 id);
								~HIDReport();

		uint8					Type() { return fType; };
		uint8					ID() { return fReportID; };
		size_t					ReportSize() { return (fReportSize + 7) / 8; };

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		HIDParser *				Parser() { return fParser; };
		HIDDevice *				Device() { return fParser->Device(); };

		status_t				AddMainItem(global_item_state& globalState,
									local_item_state &localState,
									main_item_data &mainData,
									HIDCollection *collection);
		// SPDX-SnippetEnd

		void					SetReport(status_t status, uint8 *report,
									size_t length);
		uint8 *					CurrentReport() { return fCurrentReport; };

#ifndef USERLAND_HID
		status_t				SendReport();
#endif

		uint32					CountItems() { return fItems.Count(); };
		HIDReportItem *			ItemAt(uint32 index);
		HIDReportItem *			FindItem(uint16 usagePage, uint16 usageID);

		uint32 *				Usages();
		uint32					CountUsages() { return fUsages.Count(); };

#ifndef USERLAND_HID
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// With "value" it only waits while that has "expected" in the bits of
		// "mask", and returns B_CANCELED otherwise. Whoever changes the value
		// calls WakeListeners() after it.
		status_t				WaitForReport(bigtime_t timeout,
									int32* value = NULL, int32 mask = 0,
									int32 expected = 0);
		// SPDX-SnippetEnd
		void					DoneProcessing();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Keeps reports that come in while nobody waits, the newest
		// "count" of them. For a device where a report that is lost does
		// harm: the one that says the finger was lifted, or a part of a
		// frame that takes several reports.
		status_t				KeepReports(uint32 count);
		void					ForgetReports();
		void					WakeListeners();
		// SPDX-SnippetEnd
#endif

		void					PrintToStream();

private:
		void					_SignExtend(uint32 &minimum, uint32 &maximum);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef USERLAND_HID
		void					_KeepReport(const uint8* report);
		bool					_TakeReport();
#endif
// SPDX-SnippetEnd

		HIDParser *				fParser;

		uint8					fType;
		uint8					fReportID;
		uint32					fReportSize;

		Vector<HIDReportItem *>	fItems;

		status_t				fReportStatus;
		uint8 *					fCurrentReport;
		int32					fBusyCount;

		Vector<uint32>			fUsages;

#ifndef USERLAND_HID
		ConditionVariable		fConditionVariable;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		spinlock				fKeptLock;
		uint8 *					fKept;
			// fKeptSize reports, then the one that is being read
		uint32					fKeptSize;
		uint32					fKeptFirst;
		uint32					fKeptCount;
		uint32					fKeepers;
		// SPDX-SnippetEnd
#endif
};

#endif // HID_REPORT_H
