/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 * Copyright 2008-2011, Michael Lotz <mmlr@mlotz.ch>
 * Distributed under the terms of the MIT license.
 */


//!	Driver for I2C Human Interface Devices.


#include "Driver.h"
#include "HIDDevice.h"
#include "HIDReport.h"
#include "HIDReportItem.h"
#include "HIDWriter.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
// SPDX-License-Identifier: MIT
#include "InputReadyLine.h"
// SPDX-SnippetEnd
#include "ProtocolHandler.h"

#include <usb/USB_hid.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/AutoLock.h>
// SPDX-SnippetEnd

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <new>


// As specified in https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchscreen-required-hid-top-level-collections
#define HID_USAGE_MICROSOFT_THQA_CERTIFICATE 0xC5

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
// SPDX-License-Identifier: MIT
// Poll interval of the input ready line while no report is ready.
static const bigtime_t kInputReadyPollInterval = 1000;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Adaptive back-off while idle so polling does not hold laptops at 1000 Hz
// wakeups (GPIO interrupts are the longer-term replacement).
static const bigtime_t kInputReadyWarmInterval = 4000;
static const bigtime_t kInputReadyIdleInterval = 16000;
static const bigtime_t kInputWarmThreshold = 200000;
static const bigtime_t kInputIdleThreshold = 1000000;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Start-up of an I2C HID device (HID over I2C protocol, section 7).
static const uint16 kDescriptorLength = 30;
static const uint16 kDescriptorVersion = 0x0100;
static const uint16 kMaxReportDescriptorLength = 4096;
static const uint16 kVendorALPS = 0x044e;
static const uint16 kVendorELAN = 0x04f3;
static const uint16 kNoInputData = 0xffff;
static const uint16 kInputLengthSize = 2;
static const bigtime_t kCommandRetryDelay = 450;
static const bigtime_t kPowerOnDelay = 60000;
static const bigtime_t kResetAckTimeout = 1000000;
static const bigtime_t kResetAckPoll = 1000;
static const bigtime_t kResetFixedWait = 100000;
static const bigtime_t kResetRetryDelay = 1000000;
static const int32 kResetAttempts = 4;
static const int32 kMaxLoggedDrops = 20;

// Reads that bring nothing: the pause after each doubles, up to this.
static const bigtime_t kBadReadPause = 1000;
static const bigtime_t kLongestFailedReadPause = 250000;
static const bigtime_t kLongestEmptyReadPause = 16000;
static const int32 kMaxLoggedBadReads = 5;

static const uint16 kVendorSynaptics = 0x06cb;
static const uint16 kProductSynaptics2393 = 0x7a13;
static const uint16 kVendorCirque = 0x0488;
static const uint16 kProductCirque1063 = 0x1063;
// SPDX-SnippetEnd


HIDDevice::HIDDevice(uint16 descriptorAddress, i2c_device_interface* i2c,
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-License-Identifier: MIT
	i2c_device i2cCookie, InputReadyLine* inputReady)
	// SPDX-SnippetEnd
	:	fStatus(B_NO_INIT),
		fTransferLastschedule(0),
		fTransferScheduled(0),
		fTransferBufferSize(0),
		fTransferBuffer(NULL),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
		// SPDX-License-Identifier: MIT
		fInputReady(inputReady),
		// SPDX-SnippetEnd
		fOpenCount(0),
		fRemoved(false),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fLoggedInputs(0),
		// SPDX-SnippetEnd
		fParser(this),
		fProtocolHandlerCount(0),
		fProtocolHandlerList(NULL),
		fDescriptorAddress(descriptorAddress),
		fI2C(i2c),
		fI2CCookie(i2cCookie)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fLoggedDrops = 0;
	mutex_init(&fSetUpLock, "i2c hid set up");
	fBadReads = 0;
	fSentReports = NULL;

	// Is anything at this address?
	fStatus = _Probe();
	if (fStatus != B_OK) {
		ERROR("no device answers at 0x%02x\n", fDescriptorAddress);
		return;
	}
	// SPDX-SnippetEnd

	// fetch HID descriptor
	fStatus = _FetchBuffer((uint8*)&fDescriptorAddress,
		sizeof(fDescriptorAddress), &fDescriptor, sizeof(fDescriptor));
	if (fStatus != B_OK) {
		ERROR("failed to fetch HID descriptor\n");
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fStatus = _CheckDescriptor();
	if (fStatus != B_OK)
		return;

	// The device answers the reset with an empty input report. It must be
	// read before the report descriptor. A device that does not take the
	// reset is still used as it is, as before the reset was added.
	if (_Reset(kResetAttempts) != B_OK) {
		ERROR("%04x:%04x: reset failed, using the device as it is\n",
			fDescriptor.wVendorID, fDescriptor.wProductID);
	}
	// SPDX-SnippetEnd

	// fetch HID Report descriptor

	HIDWriter descriptorWriter;

	uint16 descriptorLength = fDescriptor.wReportDescLength;
	fReportDescriptor = (uint8 *)malloc(descriptorLength);
	if (fReportDescriptor == NULL) {
		ERROR("failed to allocate buffer for report descriptor\n");
		fStatus = B_NO_MEMORY;
		return;
	}

	uint16 reportDescRegister = fDescriptor.wReportDescRegister;
	fStatus = _FetchBuffer((uint8*)&reportDescRegister,
		sizeof(reportDescRegister), fReportDescriptor,
		descriptorLength);
	if (fStatus != B_OK) {
		ERROR("failed tot get report descriptor\n");
		free(fReportDescriptor);
		return;
	}

#if 1
	// save report descriptor for troubleshooting
	char outputFile[128];
	sprintf(outputFile, "/tmp/i2c_hid_report_descriptor_%04x_%04x.bin",
		fDescriptor.wVendorID, fDescriptor.wProductID);
	int fd = open(outputFile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		write(fd, fReportDescriptor, descriptorLength);
		close(fd);
	}
#endif

	status_t result = fParser.ParseReportDescriptor(fReportDescriptor,
		descriptorLength);
	free(fReportDescriptor);

	if (result != B_OK) {
		ERROR("parsing the report descriptor failed\n");
		fStatus = result;
		return;
	}

// enable for debugging hid reports
#if 0
	for (uint32 i = 0; i < fParser.CountReports(HID_REPORT_TYPE_ANY); i++)
		fParser.ReportAt(HID_REPORT_TYPE_ANY, i)->PrintToStream();
#endif

	fTransferBufferSize = fParser.MaxReportSize();
	if (fTransferBufferSize == 0) {
		TRACE_ALWAYS("report claims a report size of 0\n");
		return;
	}

	// We pad the allocation size so that we can always read 32 bits at a time
	// (as done in HIDReportItem) without the need for an additional boundary
	// check. We don't increase the transfer buffer size though as to not expose
	// this implementation detail onto the device when scheduling transfers.
	fTransferBuffer = (uint8 *)malloc(fDescriptor.wMaxInputLength + 3);
	if (fTransferBuffer == NULL) {
		TRACE_ALWAYS("failed to allocate transfer buffer\n");
		fStatus = B_NO_MEMORY;
		return;
	}

	for (uint32 i = 0; i < fParser.CountReports(HID_REPORT_TYPE_FEATURE); i++) {
		HIDReport *report = fParser.ReportAt(HID_REPORT_TYPE_FEATURE, i);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The input mode is set when the touchpad handler is opened. Reading
		// it here timed out on the 5625U (4 bytes, TX abort) and the pad
		// never left its boot mode.
		// SPDX-SnippetEnd

		// we do nothing with this value other than debugging
		// perhaps we can get rid of this in a future patch
		HIDReportItem *latencyMode = report->FindItem(B_HID_USAGE_PAGE_DIGITIZER,
			B_HID_UID_DIG_LATENCY_MODE);

		if (latencyMode) {
			status_t result = MaybeScheduleTransfer(report);
			if (result != B_OK)
				continue;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (latencyMode->Extract() == B_OK && latencyMode->Valid()) {
			// SPDX-SnippetEnd
				uint32 value = latencyMode->Data();
				TRACE_ALWAYS("Current latency mode:%d\n", value);
				report->DoneProcessing();
			}
		}

		// Some trackpads expects this blob to be fetched before running
		// https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchpad-windows-precision-touchpad-collection#device-certification-status-feature-report
		// https://patchwork.kernel.org/project/linux-input/patch/1457344958-9987-1-git-send-email-benjamin.tissoires@redhat.com/
		HIDReportItem *win8Blob = report->FindItem(B_HID_USAGE_PAGE_MICROSOFT,
			HID_USAGE_MICROSOFT_THQA_CERTIFICATE);

		if (win8Blob != NULL) {

			status_t result = MaybeScheduleTransfer(report);

			if (result != B_OK)
				continue;

			report->DoneProcessing();
			TRACE_ALWAYS("Fetched a Win8 trackpad blob\n");
		}
	}

	ProtocolHandler::AddHandlers(*this, fProtocolHandlerList,
		fProtocolHandlerCount);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Which device is which, for the input lines below.
	TRACE_ALWAYS("%04x:%04x at 0x%02x: %" B_PRIu32 " handlers\n",
		fDescriptor.wVendorID, fDescriptor.wProductID, fDescriptorAddress,
		fProtocolHandlerCount);
	// SPDX-SnippetEnd
	fStatus = B_OK;
}


HIDDevice::~HIDDevice()
{
	ProtocolHandler *handler = fProtocolHandlerList;
	while (handler != NULL) {
		ProtocolHandler *next = handler->NextHandler();
		delete handler;
		handler = next;
	}

	free(fTransferBuffer);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-License-Identifier: MIT
	delete fInputReady;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	while (fSentReports != NULL) {
		sent_report* report = fSentReports;
		fSentReports = report->next;
		free(report);
	}
	mutex_destroy(&fSetUpLock);
	// SPDX-SnippetEnd
}


status_t
HIDDevice::Open(ProtocolHandler *handler, uint32 flags)
{
	atomic_add(&fOpenCount, 1);

	return B_OK;
}


status_t
HIDDevice::Close(ProtocolHandler *handler)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The device stays powered, as on Linux. A touch screen is published
	// as several devices (finger and pen); closing one of them put the
	// whole screen to sleep while the others stayed open, and Open()
	// never woke it again. Some devices also do not wake from a SET_POWER
	// sleep the way the specification says.
	// SPDX-SnippetEnd
	atomic_add(&fOpenCount, -1);

	return B_OK;
}


void
HIDDevice::Removed()
{
	fRemoved = true;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	WakeListeners();
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Lets the listeners look whether they were closed. The last report stays. */
void
HIDDevice::WakeListeners()
{
	const uint8 count = fParser.CountReports(HID_REPORT_TYPE_INPUT);
	for (uint8 i = 0; i < count; i++)
		fParser.ReportAt(HID_REPORT_TYPE_INPUT, i)->WakeListeners();
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
HIDDevice::MaybeScheduleTransfer(HIDReport* report, int32* value, int32 mask,
	int32 expected)
// SPDX-SnippetEnd
{
	if (fRemoved)
		return ENODEV;

	if (atomic_get_and_set(&fTransferScheduled, 1) != 0) {
		// someone else already caused a transfer to be scheduled
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SetUpAfterSleep();
	if (fInputReady != NULL && report->Type() == HID_REPORT_TYPE_INPUT) {
		// Read the input register only when the device has a report ready.
		// Some devices return their last report again otherwise, and a
		// pointer then continues to move after the finger is lifted.
		while (!_IsInputReady()) {
			// The others wait for this thread. When it leaves, one of them has
			// to take over.
			if (fRemoved || atomic_get(&fOpenCount) == 0) {
				atomic_set(&fTransferScheduled, 0);
				WakeListeners();
				return B_DEV_NOT_READY;
			}
			if (value != NULL && (atomic_get(value) & mask) != expected) {
				atomic_set(&fTransferScheduled, 0);
				WakeListeners();
				return B_BUSY;
			}

			bigtime_t idleTime = system_time() - fTransferLastschedule;
			bigtime_t interval = kInputReadyPollInterval;
			if (idleTime > kInputIdleThreshold)
				interval = kInputReadyIdleInterval;
			else if (idleTime > kInputWarmThreshold)
				interval = kInputReadyWarmInterval;

			status_t status = snooze_etc(interval,
				B_SYSTEM_TIMEBASE, B_RELATIVE_TIMEOUT | B_CAN_INTERRUPT);
			if (status == B_INTERRUPTED) {
				atomic_set(&fTransferScheduled, 0);
				WakeListeners();
				return status;
			}
		}
		fTransferLastschedule = system_time();
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// With a ready line the report is a plain read, as the HID over I2C
	// specification asks. Without one the input register is read on each
	// poll.
	status_t status;
	if (fInputReady != NULL && report->Type() == HID_REPORT_TYPE_INPUT) {
		status = _ExecCommand(I2C_OP_READ_STOP, NULL, 0, fTransferBuffer,
			fDescriptor.wMaxInputLength);
	} else {
		status = _FetchBuffer((uint8*)&fDescriptor.wInputRegister,
			sizeof(fDescriptor.wInputRegister), fTransferBuffer,
			fDescriptor.wMaxInputLength);
	}
	if (status != B_OK) {
		if (fBadReads < kMaxLoggedBadReads) {
			ERROR("%04x:%04x: failed to fetch HID report: %s%s\n",
				fDescriptor.wVendorID, fDescriptor.wProductID, strerror(status),
				fBadReads == kMaxLoggedBadReads - 1
					? " (no more lines until it works)" : "");
		}
		// The reader tries again at once, and for ever.
		status = _PauseAfterBadRead(kLongestFailedReadPause);
		atomic_set(&fTransferScheduled, 0);
		WakeListeners();
		return status;
	}

	uint16 length = fTransferBuffer[0] | (fTransferBuffer[1] << 8);
	uint16 actualLength = 0;
	if (length == 0) {
		// A reset completed; there is no report.
	} else if (length == kNoInputData
		&& fDescriptor.wVendorID == kVendorELAN) {
		// An interrupt without data.
	} else if (length > fDescriptor.wMaxInputLength
		|| length < kInputLengthSize) {
		if (atomic_add(&fLoggedDrops, 1) < kMaxLoggedDrops) {
			TRACE_ALWAYS("%04x:%04x: incomplete report (length %u), "
				"dropped\n", fDescriptor.wVendorID, fDescriptor.wProductID,
				length);
		}
	} else
		actualLength = length - kInputLengthSize;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The first input reports of each device go to the syslog, so a boot
	// shows whether a device (a touch screen) sends anything at all.
	if (actualLength > 0 && report->Type() == HID_REPORT_TYPE_INPUT
		&& atomic_add(&fLoggedInputs, 1) < 20) {
		uint16 readable = fDescriptor.wMaxInputLength > 2
			? fDescriptor.wMaxInputLength - 2 : 0;
		uint16 count = min_c(min_c(actualLength, readable), 8);
		char bytes[3 * 8 + 1] = "";
		for (uint16 i = 0; i < count; i++)
			snprintf(bytes + 3 * i, 4, " %02x", fTransferBuffer[2 + i]);
		TRACE_ALWAYS("%04x:%04x: input of %u bytes:%s\n",
			fDescriptor.wVendorID, fDescriptor.wProductID, actualLength,
			bytes);
	}

	// A ready line that stays on, or no line: here the reader is at once back
	// as well.
	if (actualLength > 0)
		fBadReads = 0;
	else if (_PauseAfterBadRead(kLongestEmptyReadPause) == B_INTERRUPTED) {
		atomic_set(&fTransferScheduled, 0);
		WakeListeners();
		return B_INTERRUPTED;
	}
	// SPDX-SnippetEnd

	atomic_set(&fTransferScheduled, 0);

	fParser.SetReport(status,
		(uint8*)((addr_t)fTransferBuffer + 2), actualLength);

	return B_OK;

}


status_t
HIDDevice::SendReport(HIDReport *report)
{
	uint8 reportType = 0;

	switch (report->Type()) {
		case HID_REPORT_TYPE_INPUT:
			reportType = 1;
			break;

		case HID_REPORT_TYPE_OUTPUT:
			reportType = 2;
			break;

		case HID_REPORT_TYPE_FEATURE:
			reportType = 3;
			break;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SetUpAfterSleep();
	status_t status = _WriteReport(reportType, report->ID(),
		report->CurrentReport(), report->ReportSize());
	if (status == B_OK) {
		_KeepSentReport(reportType, report->ID(), report->CurrentReport(),
			report->ReportSize());
	}
	return status;
	// SPDX-SnippetEnd
}


ProtocolHandler *
HIDDevice::ProtocolHandlerAt(uint32 index) const
{
	ProtocolHandler *handler = fProtocolHandlerList;
	while (handler != NULL) {
		if (index == 0)
			return handler;

		handler = handler->NextHandler();
		index--;
	}

	return NULL;
}

// current implementation polls input buffer, maybe in the future
// we can move to something more asynchronous as we already do in usb hid
#if 0
void
HIDDevice::_UnstallCallback(void *cookie, status_t status, void *data,
	size_t actualLength)
{
	HIDDevice *device = (HIDDevice *)cookie;
	if (status != B_OK) {
		TRACE_ALWAYS("Unable to unstall device: %s\n", strerror(status));
	}

	// Now report the original failure, since we're ready to retry
	_TransferCallback(cookie, B_ERROR, device->fTransferBuffer, 0);
}


void
HIDDevice::_TransferCallback(void *cookie, status_t status, void *data,
	size_t actualLength)
{
	HIDDevice *device = (HIDDevice *)cookie;

	atomic_set(&device->fTransferScheduled, 0);
	device->fParser.SetReport(status, device->fTransferBuffer, actualLength);
}
#endif


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Reads one byte. A second try follows a short wait: a device can still
	be waking up.
*/
status_t
HIDDevice::_Probe()
{
	uint8 byte;
	status_t status = _ExecCommand(I2C_OP_READ_STOP, NULL, 0, &byte,
		sizeof(byte));
	if (status != B_OK) {
		snooze(kCommandRetryDelay);
		status = _ExecCommand(I2C_OP_READ_STOP, NULL, 0, &byte,
			sizeof(byte));
	}
	return status;
}


status_t
HIDDevice::_CheckDescriptor() const
{
	if (fDescriptor.wHIDDescLength != kDescriptorLength
		|| fDescriptor.bcdVersion != kDescriptorVersion) {
		ERROR("unexpected HID descriptor: length %u, version 0x%04x\n",
			fDescriptor.wHIDDescLength, fDescriptor.bcdVersion);
		return B_BAD_DATA;
	}
	if (fDescriptor.wMaxInputLength < kInputLengthSize) {
		ERROR("max input length %u not valid\n",
			fDescriptor.wMaxInputLength);
		return B_BAD_DATA;
	}
	if (fDescriptor.wReportDescLength == 0
		|| fDescriptor.wReportDescLength > kMaxReportDescriptorLength) {
		ERROR("report descriptor length %u not valid\n",
			fDescriptor.wReportDescLength);
		return B_BAD_DATA;
	}
	return B_OK;
}


//!	SET_POWER ON, sent twice if needed, then the wait the device needs.
status_t
HIDDevice::_PowerOn()
{
	status_t status = _SetPower(I2C_HID_POWER_ON);
	if (status != B_OK) {
		snooze(kCommandRetryDelay);
		status = _SetPower(I2C_HID_POWER_ON);
	}
	if (status != B_OK) {
		ERROR("%04x:%04x: failed to change power setting\n",
			fDescriptor.wVendorID, fDescriptor.wProductID);
		return status;
	}

	snooze(kPowerOnDelay);
	return B_OK;
}


/*!	Waits until the device answers the reset: an input report of length
	0, read when the ready line is asserted. Without a ready line there is
	no way to see it, and a fixed time is waited.
*/
bool
HIDDevice::_WaitForResetAck()
{
	if (fInputReady == NULL) {
		snooze(kResetFixedWait);
		TRACE_ALWAYS("%04x:%04x: no input ready line, waited %" B_PRIdBIGTIME
			" ms after the reset\n", fDescriptor.wVendorID,
			fDescriptor.wProductID, kResetFixedWait / 1000);
		return false;
	}

	uint16 readLength = fDescriptor.wMaxInputLength;
	if (readLength < kInputLengthSize)
		readLength = kInputLengthSize;
	uint8* buffer = (uint8*)malloc(readLength);
	if (buffer == NULL)
		return false;

	bigtime_t start = system_time();
	bool acknowledged = false;
	while (system_time() - start < kResetAckTimeout) {
		if (!fInputReady->IsAsserted()) {
			snooze(kResetAckPoll);
			continue;
		}
		if (_ExecCommand(I2C_OP_READ_STOP, NULL, 0, buffer, readLength)
				!= B_OK) {
			snooze(kResetAckPoll);
			continue;
		}
		if ((buffer[0] | (buffer[1] << 8)) == 0) {
			acknowledged = true;
			break;
		}
	}
	free(buffer);

	if (acknowledged) {
		TRACE_ALWAYS("%04x:%04x: reset acknowledged after %" B_PRIdBIGTIME
			" ms\n", fDescriptor.wVendorID, fDescriptor.wProductID,
			(system_time() - start) / 1000);
	} else {
		TRACE_ALWAYS("%04x:%04x: device did not ack reset within %"
			B_PRIdBIGTIME " ms\n", fDescriptor.wVendorID,
			fDescriptor.wProductID, kResetAckTimeout / 1000);
	}
	return acknowledged;
}


/*!	Powers the device on and resets it, the way the HID over I2C
	specification describes.
*/
status_t
HIDDevice::_Reset(int32 attempts)
{
	CALLED();
	status_t status = B_ERROR;
	for (int32 attempt = 0; attempt < attempts; attempt++) {
		if (attempt > 0)
			snooze(kResetRetryDelay);

		status = _PowerOn();
		if (status != B_OK)
			continue;

		uint8 cmd[] = {
			(uint8)(fDescriptor.wCommandRegister & 0xff),
			(uint8)(fDescriptor.wCommandRegister >> 8),
			0,
			I2C_HID_CMD_RESET,
		};
		status = _ExecCommand(I2C_OP_WRITE_STOP, cmd, sizeof(cmd), NULL, 0);
		if (status != B_OK) {
			ERROR("%04x:%04x: reset command failed: %s\n",
				fDescriptor.wVendorID, fDescriptor.wProductID,
				strerror(status));
			_SetPower(I2C_HID_POWER_OFF);
			continue;
		}

		_WaitForResetAck();

		// A second power on breaks ELAN touch screens.
		if (fDescriptor.wVendorID != kVendorELAN) {
			status = _PowerOn();
			if (status != B_OK)
				continue;
		}

		TRACE_ALWAYS("%04x:%04x: reset done (attempt %" B_PRId32 ")\n",
			fDescriptor.wVendorID, fDescriptor.wProductID, attempt + 1);
		return B_OK;
	}

	return status;
}


//	#pragma mark - sleep


/*!	The bus still works here, and stops after this. Whoever reads goes on
	looking at the ready line, or waits in front of the bus.
*/
void
HIDDevice::Suspend()
{
	// Linux leaves this one on, too.
	const bool staysOn = fDescriptor.wVendorID == kVendorCirque
		&& fDescriptor.wProductID == kProductCirque1063;
	if (!staysOn && _SetPower(I2C_HID_POWER_OFF) != B_OK) {
		// No reason to stay awake: it is set up again in any case.
		TRACE_ALWAYS("%04x:%04x: did not take the sleep command\n",
			fDescriptor.wVendorID, fDescriptor.wProductID);
	}
	if (fInputReady != NULL)
		fInputReady->Suspend();
}


/*!	The device itself has to wait: some need a second and more to answer, and
	the whole computer would wait for them. The first who reads or sends
	something sets it up.
*/
void
HIDDevice::Resume()
{
	if (fInputReady != NULL)
		fInputReady->Resume();
	fWakeSetUp.Slept();
}


bool
HIDDevice::_IsInputReady()
{
	_SetUpAfterSleep();
	return fInputReady->IsAsserted();
}


/*!	As Linux does it: the device is switched on and told its settings again. A
	reset only follows when that fails, because some touch screens (Raydium,
	SIS) send nothing any more after one. ALPS touchpads and one of Synaptics
	need it always. One attempt at a time: the program that reads can only be
	stopped between them.
*/
void
HIDDevice::_SetUpAfterSleep()
{
	if (!fWakeSetUp.IsNeeded())
		return;

	// Whoever comes second waits until it is done.
	MutexLocker locker(fSetUpLock);
	if (!fWakeSetUp.Begin())
		return;

	status_t status = B_ERROR;
	const bool needsReset = fDescriptor.wVendorID == kVendorALPS
		|| (fDescriptor.wVendorID == kVendorSynaptics
			&& fDescriptor.wProductID == kProductSynaptics2393);
	if (!needsReset) {
		status = _PowerOn();
		if (status == B_OK)
			status = _SendKeptReports();
	}
	const bool reset = status != B_OK;
	if (reset) {
		status = _Reset(1);
		if (status == B_OK)
			status = _SendKeptReports();
	}

	TRACE_ALWAYS("%04x:%04x: %s after the sleep: %s\n", fDescriptor.wVendorID,
		fDescriptor.wProductID, reset ? "reset" : "switched on",
		strerror(status));
	fWakeSetUp.End(status == B_OK);
}


/*!	Remembers what the device was told, such as the mode in which a touchpad
	reports its fingers, or the lights of a keyboard.
*/
void
HIDDevice::_KeepSentReport(uint8 type, uint8 id, const void* data, size_t size)
{
	MutexLocker locker(fSetUpLock);

	sent_report** link = &fSentReports;
	while (*link != NULL && ((*link)->type != type || (*link)->id != id
			|| (*link)->size != size)) {
		link = &(*link)->next;
	}

	if (*link == NULL) {
		sent_report* report = (sent_report*)malloc(sizeof(sent_report) + size);
		if (report == NULL)
			return;
		report->next = NULL;
		report->type = type;
		report->id = id;
		report->size = size;
		*link = report;
	}
	memcpy((*link)->data, data, size);
}


/*!	Called with the lock held. One that is refused does not keep the others from
	the device. Returns the first error.
*/
status_t
HIDDevice::_SendKeptReports()
{
	status_t result = B_OK;
	for (sent_report* report = fSentReports; report != NULL;
			report = report->next) {
		status_t status = _WriteReport(report->type, report->id, report->data,
			report->size);
		if (result == B_OK)
			result = status;
	}
	return result;
}


/*!	Called after a read that failed or brought nothing, by who scheduled the
	transfer. Each in a row waits longer. A signal ends the wait. Otherwise the
	answer is "busy", and the reader tries again.
*/
status_t
HIDDevice::_PauseAfterBadRead(bigtime_t longest)
{
	bigtime_t pause = longest;
	if (fBadReads < 16)
		pause = min_c(kBadReadPause << fBadReads, longest);
	fBadReads++;

	status_t status = snooze_etc(pause, B_SYSTEM_TIMEBASE,
		B_RELATIVE_TIMEOUT | B_CAN_INTERRUPT);
	return status == B_INTERRUPTED ? B_INTERRUPTED : B_BUSY;
}
// SPDX-SnippetEnd


status_t
HIDDevice::_SetPower(uint8 power)
{
	CALLED();
	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		power,
		I2C_HID_CMD_SET_POWER
	};

	return _ExecCommand(I2C_OP_WRITE_STOP, cmd, sizeof(cmd), NULL, 0);
}


status_t
HIDDevice::_WriteReport(uint8 type, uint8 id, void *data, size_t reportSize)
{
	uint8 reportId = id > 15 ? 15 : id;
	size_t cmdLength = 6;
	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		(uint8)(reportId | (type << 4)),
		I2C_HID_CMD_SET_REPORT,
		0, 0, 0,
	};

	int dataOffset = 4;
	int reportIdLength = 1;
	if (reportId == 15) {
		cmd[dataOffset++] = id;
		cmdLength++;
		reportIdLength++;
	}

	cmd[dataOffset++] = fDescriptor.wDataRegister & 0xff;
	cmd[dataOffset++] = fDescriptor.wDataRegister >> 8;

	size_t bufferLength = reportSize + 1 + 2;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Not the transfer buffer: another thread can be reading an input report
	// into that, and it is only as large as an input report.
	uint8* buffer = (uint8*)malloc(bufferLength);
	if (buffer == NULL)
		return B_NO_MEMORY;

	buffer[0] = bufferLength & 0x00ff;
	buffer[1] = (bufferLength & 0xff00) >> 8;
	buffer[2] = id;

	memcpy(buffer + 3, data, reportSize);

	status_t status = _ExecCommand(I2C_OP_WRITE_STOP, cmd, cmdLength,
		buffer, bufferLength);

	free(buffer);
	return status;
	// SPDX-SnippetEnd
}


status_t
HIDDevice::_FetchReport(uint8 type, uint8 id, size_t reportSize)
{
	uint8 reportId = id > 15 ? 15 : id;
	size_t cmdLength = 6;
	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		(uint8)(reportId | (type << 4)),
		I2C_HID_CMD_GET_REPORT,
		0, 0, 0,
	};

	int dataOffset = 4;
	int reportIdLength = 1;
	if (reportId == 15) {
		cmd[dataOffset++] = id;
		cmdLength++;
		reportIdLength++;
	}
	cmd[dataOffset++] = fDescriptor.wDataRegister & 0xff;
	cmd[dataOffset++] = fDescriptor.wDataRegister >> 8;

	size_t bufferLength = reportSize + reportIdLength + 2;

	status_t status = _FetchBuffer(cmd, cmdLength, fTransferBuffer,
		bufferLength);
	if (status != B_OK) {
		atomic_set(&fTransferScheduled, 0);
		return status;
	}

	uint16 actualLength = fTransferBuffer[0] | (fTransferBuffer[1] << 8);
	TRACE("_FetchReport %" B_PRIuSIZE " %" B_PRIu16 "\n", reportSize,
		actualLength);
	if (actualLength <= 2 || actualLength == 0xffff || bufferLength == 0)
		actualLength = 0;
	else
		actualLength -= 2;

	atomic_set(&fTransferScheduled, 0);

	fParser.SetReport(status,
		(uint8*)((addr_t)fTransferBuffer + 2), actualLength);
	return B_OK;
}


status_t
HIDDevice::_FetchBuffer(uint8* cmd, size_t cmdLength, void* buffer,
	size_t bufferLength)
{
	return _ExecCommand(I2C_OP_READ_STOP, cmd, cmdLength,
		buffer, bufferLength);
}


status_t
HIDDevice::_ExecCommand(i2c_op op, uint8* cmd, size_t cmdLength, void* buffer,
	size_t bufferLength)
{
	status_t status = fI2C->acquire_bus(fI2CCookie);
	if (status != B_OK)
		return status;
	status = fI2C->exec_command(fI2CCookie, op, cmd, cmdLength, buffer, bufferLength);
	fI2C->release_bus(fI2CCookie);
	return status;
}
