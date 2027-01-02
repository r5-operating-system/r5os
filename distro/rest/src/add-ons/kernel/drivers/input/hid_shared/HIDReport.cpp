/*
 * Copyright 2009, Michael Lotz, mmlr@mlotz.ch.
 * Distributed under the terms of the MIT License.
 */

#ifndef USERLAND_HID
#include "Driver.h"
#else
#include "UserlandHID.h"
#endif

#include "HIDCollection.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef USERLAND_HID
#	include "HIDDevice.h"
#endif
// SPDX-SnippetEnd
#include "HIDReport.h"
#include "HIDReportItem.h"

#include <new>
#include <stdlib.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef USERLAND_HID
#	include <util/AutoLock.h>
#endif
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const size_t kMaxKeptSize = 64 * 1024;
// SPDX-SnippetEnd


HIDReport::HIDReport(HIDParser *parser, uint8 type, uint8 id)
	:	fParser(parser),
		fType(type),
		fReportID(id),
		fReportSize(0),
		fReportStatus(B_NO_INIT),
		fCurrentReport(NULL),
		fBusyCount(0)
{
#ifndef USERLAND_HID
	fConditionVariable.Init(this, "hid report");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	B_INITIALIZE_SPINLOCK(&fKeptLock);
	fKept = NULL;
	fKeptSize = 0;
	fKeptFirst = 0;
	fKeptCount = 0;
	fKeepers = 0;
	// SPDX-SnippetEnd
#endif
}


HIDReport::~HIDReport()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// the collections only refer to the items
	for (int32 i = 0; i < fItems.Count(); i++)
		delete fItems[i];
	// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef USERLAND_HID
	free(fKept);
#endif
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
status_t
// SPDX-SnippetEnd
HIDReport::AddMainItem(global_item_state &globalState,
	local_item_state &localState, main_item_data &mainData,
	HIDCollection *collection)
{
	TRACE("adding main item to report of type 0x%02x with id 0x%02x\n",
		fType, fReportID);
	TRACE("\tmain data:\n");
	TRACE("\t\t%s\n", mainData.data_constant ? "constant" : "data");
	TRACE("\t\t%s\n", mainData.array_variable ? "variable" : "array");
	TRACE("\t\t%s\n", mainData.relative ? "relative" : "absolute");
	TRACE("\t\t%swrap\n", mainData.wrap ? "" : "no-");
	TRACE("\t\t%slinear\n", mainData.non_linear ? "non-" : "");
	TRACE("\t\t%spreferred state\n", mainData.no_preferred ? "no " : "");
	TRACE("\t\t%s null\n", mainData.null_state ? "has" : "no");
	TRACE("\t\t%svolatile\n", mainData.is_volatile ? "" : "non-");
	TRACE("\t\t%s\n", mainData.bits_bytes ? "bit array" : "buffered bytes");

	uint32 logicalMinimum = globalState.logical_minimum;
	uint32 logicalMaximum = globalState.logical_maximum;
	if (logicalMinimum > logicalMaximum)
		_SignExtend(logicalMinimum, logicalMaximum);

	uint32 physicalMinimum = globalState.physical_minimum;
	uint32 physicalMaximum = globalState.physical_maximum;
	if (physicalMinimum > physicalMaximum)
		_SignExtend(physicalMinimum, physicalMaximum);

	TRACE("\tglobal state:\n");
	TRACE("\t\tusage_page: 0x%x\n", globalState.usage_page);
	TRACE("\t\tlogical_minimum: %" B_PRId32 "\n", logicalMinimum);
	TRACE("\t\tlogical_maximum: %" B_PRId32 "\n", logicalMaximum);
	TRACE("\t\tphysical_minimum: %" B_PRId32 "\n", physicalMinimum);
	TRACE("\t\tphysical_maximum: %" B_PRId32 "\n", physicalMaximum);
	TRACE("\t\tunit_exponent: %d\n", globalState.unit_exponent);
	TRACE("\t\tunit: %d\n", globalState.unit);
	TRACE("\t\treport_size: %" B_PRIu32 "\n", globalState.report_size);
	TRACE("\t\treport_count: %" B_PRIu32 "\n", globalState.report_count);
	TRACE("\t\treport_id: %u\n", globalState.report_id);

	TRACE("\tlocal state:\n");
	TRACE("\t\tusage stack (%" B_PRIu32 ")\n", localState.usage_stack_used);
	for (uint32 i = 0; i < localState.usage_stack_used; i++) {
		TRACE("\t\t\t0x%08" B_PRIx32 "\n",
			localState.usage_stack[i].u.extended);
	}

	TRACE("\t\tusage_minimum: 0x%08" B_PRIx32 "\n",
		localState.usage_minimum.u.extended);
	TRACE("\t\tusage_maximum: 0x%08" B_PRIu32 "\n",
		localState.usage_maximum.u.extended);
	TRACE("\t\tdesignator_index: %" B_PRIu32 "\n",
		localState.designator_index);
	TRACE("\t\tdesignator_minimum: %" B_PRIu32 "\n",
		localState.designator_minimum);
	TRACE("\t\tdesignator_maximum: %" B_PRIu32 "\n",
		localState.designator_maximum);
	TRACE("\t\tstring_index: %u\n", localState.string_index);
	TRACE("\t\tstring_minimum: %u\n", localState.string_minimum);
	TRACE("\t\tstring_maximum: %u\n", localState.string_maximum);

	for (uint32 n = 0; n <localState.usage_stack_used; n++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (!fParser->ReserveUsage()) {
			// these are only kept to be looked up, and none that far in
			break;
		}
		// SPDX-SnippetEnd

		if (fUsages.PushBack(localState.usage_stack[n].u.extended) != B_OK) {
			TRACE_ALWAYS("no memory allocating usages\n");
			break;
		}
	}

	usage_value page;

	if (localState.usage_stack_used > 0) {
		page = localState.usage_stack[0];
		page.u.s.usage_id = 0;
	}

	uint32 usage = page.u.extended;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// The size and the count are the device's, and nothing in the descriptor
	// format bounds them: limit the report, and with it everything that is
	// sized by it (the transfer buffers, the items).
	uint64 bits = (uint64)globalState.report_size * globalState.report_count;
	if (bits > kMaxReportBits - fReportSize) {
		TRACE_ALWAYS("report 0x%02x: %" B_PRIu32 " fields of %" B_PRIu32
			" bits do not fit in a report\n", fReportID,
			globalState.report_count, globalState.report_size);
		return B_BAD_DATA;
	}

	if (globalState.report_size == 0 || globalState.report_size > 32) {
		// An item's value is 32 bits: a wider field (vendor data, a sensor's
		// 64 bit values) cannot be one, and an empty one has no value. They
		// take their room in the report like padding.
		if (globalState.report_size != 0 && mainData.data_constant == 0) {
			TRACE("report 0x%02x: ignoring %" B_PRIu32 " fields of %" B_PRIu32
				" bits\n", fReportID, globalState.report_count,
				globalState.report_size);
		}

		fReportSize += bits;
		return B_OK;
	}

	if (!fParser->ReserveItems(globalState.report_count)) {
		TRACE_ALWAYS("report 0x%02x: too many fields\n", fReportID);
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd

	for (uint32 i = 0; i < globalState.report_count; i++) {
		if (mainData.array_variable == 1) {
			if (i < localState.usage_stack_used)
				usage = localState.usage_stack[i].u.extended;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// The lists hold no NULL entries: their users do not expect any.
		// SPDX-SnippetEnd
		HIDReportItem *item = new(std::nothrow) HIDReportItem(this,
			fReportSize, globalState.report_size, mainData.data_constant == 0,
			mainData.array_variable == 0, mainData.relative != 0,
			logicalMinimum, logicalMaximum, usage);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (item == NULL) {
			TRACE_ALWAYS("no memory when creating report item\n");
			return B_NO_MEMORY;
		}
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		item->SetPhysicalRange(physicalMinimum, physicalMaximum,
			globalState.unit, globalState.unit_exponent);
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (fItems.PushBack(item) != B_OK) {
			TRACE_ALWAYS("no memory when growing report item list\n");
			delete item;
			return B_NO_MEMORY;
		}
		// SPDX-SnippetEnd

		if (collection != NULL)
			collection->AddItem(item);
		else
			TRACE_ALWAYS("main item not part of a collection\n");

		fReportSize += globalState.report_size;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	return B_OK;
	// SPDX-SnippetEnd
}


void
HIDReport::SetReport(status_t status, uint8 *report, size_t length)
{
	fReportStatus = status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
#ifndef USERLAND_HID
	if (fKept == NULL)
#endif
		fCurrentReport = report;
	// SPDX-SnippetEnd
	if (status == B_OK && length * 8 < fReportSize) {
		TRACE_ALWAYS("report of %lu bits too small, expected %" B_PRIu32
			" bits\n", length * 8, fReportSize);
		fReportStatus = B_ERROR;
	}

#ifndef USERLAND_HID
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fKept != NULL && fReportStatus == B_OK)
		_KeepReport(report);
	// SPDX-SnippetEnd
	fConditionVariable.NotifyAll();
#endif
}


#ifndef USERLAND_HID
status_t
HIDReport::SendReport()
{
	size_t reportSize = ReportSize();
	uint8 *report = (uint8 *)malloc(reportSize);
	if (report == NULL)
		return B_NO_MEMORY;

	fCurrentReport = report;
	memset(fCurrentReport, 0, reportSize);

	for (int32 i = 0; i < fItems.Count(); i++) {
		HIDReportItem *item = fItems[i];
		if (item == NULL)
			continue;

		item->Insert();
	}

	status_t result = fParser->Device()->SendReport(this);

	fCurrentReport = NULL;
	free(report);
	return result;
}
#endif // !USERLAND_HID


HIDReportItem *
HIDReport::ItemAt(uint32 index)
{
	int32 count = fItems.Count();
	if (count < 0 || index >= (uint32)count)
		return NULL;
	return fItems[index];
}


HIDReportItem *
HIDReport::FindItem(uint16 usagePage, uint16 usageID)
{
	for (int32 i = 0; i < fItems.Count(); i++) {
		if (fItems[i]->UsagePage() == usagePage
			&& fItems[i]->UsageID() == usageID)
			return fItems[i];
	}

	return NULL;
}


uint32 *
HIDReport::Usages()
{
	if (fUsages.Count() > 0)
		return &fUsages[0];

	return NULL;
}


#ifndef USERLAND_HID
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
HIDReport::WaitForReport(bigtime_t timeout, int32* value, int32 mask,
	int32 expected)
// SPDX-SnippetEnd
{
	while (atomic_get(&fBusyCount) != 0)
		snooze(1000);

	ConditionVariableEntry conditionVariableEntry;
	fConditionVariable.Add(&conditionVariableEntry);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only now: a wakeup that comes after this look ends the wait below, and
	// what was changed before it is seen here.
	if (value != NULL && (atomic_get(value) & mask) != expected)
		return B_CANCELED;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// What is there already does not wait for the next report: with i2c_hid
	// that comes before MaybeScheduleTransfer() returns.
	if (_TakeReport())
		return B_OK;

	status_t result = fParser->Device()->MaybeScheduleTransfer(this, value,
		mask, expected);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The entry was added first: a report that comes in after this look
	// ends the wait below.
	if (_TakeReport())
		return B_OK;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (result != B_OK) {
		// "busy": the device says itself why, and the reader tries again
		if (result != B_BUSY && result != B_INTERRUPTED)
			TRACE_ALWAYS("scheduling transfer failed\n");
		return result;
	}
	// SPDX-SnippetEnd

	result = conditionVariableEntry.Wait(B_RELATIVE_TIMEOUT | B_CAN_INTERRUPT, timeout);
	TRACE("waiting for report returned with result: %s\n", strerror(result));
	if (result != B_OK)
		return result;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The status is the one of the last report on this input, which can be
	// one for another handler by now; what is kept is ours.
	if (fKept != NULL)
		return _TakeReport() ? B_OK : fReportStatus == B_OK ? B_BUSY : fReportStatus;
	// SPDX-SnippetEnd

	if (fReportStatus != B_OK)
		return fReportStatus;

	atomic_add(&fBusyCount, 1);
	return B_OK;
}


void
HIDReport::DoneProcessing()
{
	atomic_add(&fBusyCount, -1);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Only for the handler of the report, before anybody can read. A report that
	is kept goes to one reader. When a second handler wants to read the same
	one, nothing is kept, and both see what comes in while they wait.
*/
status_t
HIDReport::KeepReports(uint32 count)
{
	size_t size = ReportSize();
	if (fKeepers++ > 0) {
		free(fKept);
		fKept = NULL;
		return B_BUSY;
	}
	if (count == 0 || size == 0)
		return B_BAD_VALUE;
	// (a device says itself how large its reports are)
	count = min_c(count, max_c(kMaxKeptSize / size, (size_t)1));

	uint8* kept = (uint8*)malloc(size * (count + 1));
	if (kept == NULL)
		return B_NO_MEMORY;

	InterruptsSpinLocker locker(fKeptLock);
	fKeptSize = count;
	fKept = kept;
	return B_OK;
}


/*!	Ends the waits with B_CANCELED. The last report stays as it is. */
void
HIDReport::WakeListeners()
{
	fConditionVariable.NotifyAll(B_CANCELED);
}


void
HIDReport::ForgetReports()
{
	InterruptsSpinLocker locker(fKeptLock);
	fKeptFirst = 0;
	fKeptCount = 0;
}


void
HIDReport::_KeepReport(const uint8* report)
{
	InterruptsSpinLocker locker(fKeptLock);
	if (fKeptCount == fKeptSize) {
		// The oldest one goes: the last state is the one that counts.
		fKeptFirst = (fKeptFirst + 1) % fKeptSize;
		fKeptCount--;
	}

	uint32 slot = (fKeptFirst + fKeptCount) % fKeptSize;
	memcpy(fKept + slot * ReportSize(), report, ReportSize());
	fKeptCount++;
}


/*!	Makes the oldest kept report the current one. Like the device's own
	buffer it is in use until DoneProcessing().
*/
bool
HIDReport::_TakeReport()
{
	if (fKept == NULL)
		return false;

	InterruptsSpinLocker locker(fKeptLock);
	if (fKeptCount == 0 || atomic_test_and_set(&fBusyCount, 1, 0) != 0)
		return false;

	uint8* current = fKept + fKeptSize * ReportSize();
	memcpy(current, fKept + fKeptFirst * ReportSize(), ReportSize());
	fKeptFirst = (fKeptFirst + 1) % fKeptSize;
	fKeptCount--;
	fCurrentReport = current;
	return true;
}
// SPDX-SnippetEnd
#endif // !USERLAND_HID


void
HIDReport::PrintToStream()
{
	TRACE_ALWAYS("HIDReport %p\n", this);

	const char *typeName = "unknown";
	switch (fType) {
		case HID_REPORT_TYPE_INPUT:
			typeName = "input";
			break;
		case HID_REPORT_TYPE_OUTPUT:
			typeName = "output";
			break;
		case HID_REPORT_TYPE_FEATURE:
			typeName = "feature";
			break;
	}

	TRACE_ALWAYS("\ttype: %u %s\n", fType, typeName);
	TRACE_ALWAYS("\treport id: %u\n", fReportID);
	TRACE_ALWAYS("\treport size: %" B_PRIu32 " bits = %" B_PRIu32 " bytes\n",
		fReportSize, (fReportSize + 7) / 8);

	TRACE_ALWAYS("\titem count: %" B_PRIu32 "\n", fItems.Count());
	for (int32 i = 0; i < fItems.Count(); i++) {
		HIDReportItem *item = fItems[i];
		if (item != NULL)
			item->PrintToStream(1);
	}
}


void
HIDReport::_SignExtend(uint32 &minimum, uint32 &maximum)
{
	uint32 mask = 0x80000000;
	for (uint8 i = 0; i < 4; i++) {
		if (minimum & mask) {
			minimum |= mask;
			if (maximum & mask)
				maximum |= mask;
			return;
		}

		mask >>= 8;
		mask |= 0xff000000;
	}
}
